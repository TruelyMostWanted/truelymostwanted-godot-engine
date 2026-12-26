/**************************************************************************/
/*  audio_spectrum_texture.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "audio_spectrum_texture.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_internal.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"
#include "servers/rendering/rendering_server.h"

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

// The mixer runs in steps, and a drawn frame can fall between two of them. After this time without samples the output sleeps.
static constexpr double SILENCE_AFTER = 0.25;
// Free steps of the mixer in the buffer, so that it never writes where the texture reads.
static constexpr uint32_t FREE_STEPS = 4;

Mutex AudioSpectrumTexture::mutex;
LocalVector<AudioSpectrumTexture *> AudioSpectrumTexture::textures;

AudioSpectrumTexture::AudioSpectrumTexture() {
	bus = SceneStringName(Master);
	_clear_levels();

	if (Engine::get_singleton()->is_editor_hint() && AudioServer::get_singleton()) {
		// The inspector lists the buses.
		AudioServer::get_singleton()->connect("bus_layout_changed", callable_mp((Object *)this, &Object::notify_property_list_changed));
		AudioServer::get_singleton()->connect("bus_renamed", callable_mp((Object *)this, &Object::notify_property_list_changed).unbind(3));
	}

	// Last: from here on the main thread can update this texture.
	MutexLock lock(mutex);
	textures.push_back(this);
	const Callable update_frame = callable_mp_static(&AudioSpectrumTexture::_update_frame);
	if (RenderingServer::get_singleton() && !RS::get_singleton()->is_connected("frame_pre_draw", update_frame)) {
		RS::get_singleton()->connect("frame_pre_draw", update_frame);
	}
}

AudioSpectrumTexture::~AudioSpectrumTexture() {
	{
		// First: waits for an update that runs right now, the next one does not know this texture.
		MutexLock lock(mutex);
		textures.erase_unordered(this);
		if (textures.is_empty()) {
			textures.reset();
			const Callable update_frame = callable_mp_static(&AudioSpectrumTexture::_update_frame);
			if (RenderingServer::get_singleton() && RS::get_singleton()->is_connected("frame_pre_draw", update_frame)) {
				RS::get_singleton()->disconnect("frame_pre_draw", update_frame);
			}
		}
	}

	if (!tap.samples.is_empty() && AudioServer::get_singleton()) {
		AudioServer::get_singleton()->remove_tap(&tap);
	}
	if (texture.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RS::get_singleton()->free_rid(texture);
	}
}

void AudioSpectrumTexture::_clear_levels() {
	const uint16_t silence = Math::make_half_float(mode == MODE_WAVEFORM ? 0.5f : 0.0f);
	const uint16_t opaque = Math::make_half_float(1.0f);
	levels.resize(width);
	for (AudioSpectrumPixel &pixel : levels) {
		pixel.both = silence;
		pixel.left = silence;
		pixel.right = silence;
		pixel.alpha = opaque;
	}
	bands.clear();
	bands.resize_initialized(width);

	if (texture.is_valid()) {
		RID new_texture = RS::get_singleton()->texture_2d_create(get_image());
		RS::get_singleton()->texture_replace(texture, new_texture);
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
}

void AudioSpectrumTexture::_update_frame() {
	if (AudioServer::get_singleton()) {
		_update_pictures(textures, Engine::get_singleton()->get_process_step());
	}
}

void AudioSpectrumTexture::_update_pictures(const LocalVector<AudioSpectrumTexture *> &p_textures, double p_delta) {
	LocalVector<String> warnings;
	{
		MutexLock lock(mutex);
		for (uint32_t i = 0; i < p_textures.size(); i++) {
			p_textures[i]->_update_picture(p_delta, warnings);
		}
	}
	for (const String &warning : warnings) {
		WARN_PRINT(warning);
	}
}

void AudioSpectrumTexture::_update_picture(double p_delta, LocalVector<String> &r_warnings) {
	const SourceState state = get_source_state();
	if (state == SOURCE_UNKNOWN_BUS && !source_reported) {
		source_reported = true;
		r_warnings.push_back(vformat("AudioSpectrumTexture: There is no audio bus with the name \"%s\". The texture stays silent until the bus exists.", bus));
	}
	// Without sound the editor draws no further frames, so there the picture does not fall slowly.
	// No player yet: also the texture inside a scene file, which every copy of the scene duplicates.
	const bool in_editor = Engine::get_singleton()->is_editor_hint();
	if ((in_editor && state != SOURCE_LIVE) || (!_is_bus_shown() && player_id.is_null())) {
		_show_still_picture(in_editor && state == SOURCE_EXAMPLE);
		return;
	}

	_update_tap(r_warnings);

	const uint64_t written = tap.written.get();
	time_without_samples = written == last_written ? time_without_samples + p_delta : 0.0;
	const bool silent = time_without_samples > SILENCE_AFTER;

	bool new_picture = false;
	if (mode == MODE_SPECTRUM) {
		_update_bands(written, silent, p_delta);
		for (int i = 0; i < width; i++) {
			const Vector2 &band = bands[i];
			new_picture = _set_level(i, MAX(band.x, band.y), band.x, band.y) || new_picture;
		}
	} else {
		const uint32_t frames = MAX(1, int(Math::round(waveform_length * mix_rate)));
		_read_latest(silent ? source_start : written, frames);
		for (int i = 0; i < width; i++) {
			// Evenly spread over the samples, the last pixel is the newest one.
			const float position = width > 1 ? float(double(frames - 1) * i / (width - 1)) : float(frames - 1);
			const uint32_t before = MIN(uint32_t(position), frames - 1);
			const AudioFrame &from = latest[before];
			const AudioFrame &to = latest[MIN(before + 1, frames - 1)];
			const float weight = position - before;
			const float left = Math::lerp(from.left, to.left, weight);
			const float right = Math::lerp(from.right, to.right, weight);
			new_picture = _set_level(i, 0.5f + 0.25f * (left + right), 0.5f + 0.5f * left, 0.5f + 0.5f * right) || new_picture;
		}
	}
	last_written = written;

	// An idle texture uploads nothing.
	if (new_picture && texture.is_valid()) {
		RS::get_singleton()->texture_2d_update(texture, get_image());
	}
}

// Tells the mixer the source. Makes the buffer larger when a setting or the output device needs it.
void AudioSpectrumTexture::_update_tap(LocalVector<String> &r_warnings) {
	AudioServer *audio_server = AudioServer::get_singleton();
	const float current_mix_rate = audio_server->get_mix_rate();
	const uint32_t fft_frames = 2 * (256 << int(fft_size));
	const uint32_t waveform_frames = uint32_t(Math::ceil(waveform_length * current_mix_rate)) + 1;
	const uint32_t frames = MAX(fft_frames, waveform_frames) + FREE_STEPS * audio_server->thread_get_mix_buffer_size();

	if (tap.samples.size() < frames || mix_rate != current_mix_rate) {
		if (!tap.samples.is_empty()) {
			audio_server->remove_tap(&tap);
		}
		tap.resize(frames);
		audio_server->add_tap(&tap);
		mix_rate = current_mix_rate;
		source_changed = true;
	}

	if (source_changed) {
		source_changed = false;
		analyzer.unref();
		playbacks.clear();
		if (_is_bus_shown()) {
			audio_server->set_tap_bus(&tap, bus);
		} else {
			audio_server->set_tap_playbacks(&tap, Vector<Ref<AudioStreamPlayback>>());
		}
		source_start = tap.written.get();
	}

	if (!_is_bus_shown()) {
		_update_playbacks();
	}

	if (!sample_reported && (_is_bus_shown() ? audio_server->is_source_sampled(bus) : audio_server->is_source_sampled(playbacks))) {
		sample_reported = true;
		const Node *player = get_player();
		const String source = player ? vformat("\"%s\"", player->get_name()) : vformat("the bus \"%s\"", bus);
		r_warnings.push_back(vformat("AudioSpectrumTexture: The sound of %s is played as a sample and gives no data. Set playback_type of the player to Stream.", source));
	}
}

// Tells the mixer when the player has started or ended a sound.
void AudioSpectrumTexture::_update_playbacks() {
	const Vector<Ref<AudioStreamPlayback>> current = _get_playbacks();
	bool same = uint32_t(current.size()) == playbacks.size();
	for (int i = 0; same && i < current.size(); i++) {
		same = current[i]->get_instance_id() == playbacks[i];
	}
	if (same) {
		return;
	}

	playbacks.clear();
	for (const Ref<AudioStreamPlayback> &playback : current) {
		playbacks.push_back(playback->get_instance_id());
	}
	AudioServer::get_singleton()->set_tap_playbacks(&tap, current);
}

// Silence at once, or the example of the editor for writing a shader without sound.
void AudioSpectrumTexture::_show_still_picture(bool p_example) {
	bool new_picture = false;
	for (int i = 0; i < width; i++) {
		const float x = (i + 0.5f) / width;
		float level = mode == MODE_WAVEFORM ? 0.5f : 0.0f;
		if (p_example && mode == MODE_WAVEFORM) {
			level += 0.2f * Math::sin(x * 14.0f) + 0.12f * Math::sin(x * 47.0f + 2.0f);
		} else if (p_example) {
			level = 0.82f - 0.45f * x + 0.1f * Math::sin(x * 19.0f) + 0.07f * Math::sin(x * 53.0f + 1.0f);
		}
		bands[i] = Vector2(); // Real sound starts at 0.
		new_picture = _set_level(i, level, level, level) || new_picture;
	}
	if (new_picture && texture.is_valid()) {
		RS::get_singleton()->texture_2d_update(texture, get_image());
	}
}

AudioStreamPlayerInternal *AudioSpectrumTexture::_get_player_internal(Node *p_player) {
	if (AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(p_player)) {
		return player->internal;
	}
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(p_player)) {
		return player_2d->internal;
	}
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(p_player)) {
		return player_3d->internal;
	}
#endif // _3D_DISABLED
	return nullptr;
}

// All sounds of the player, also those that a crossfade fades out.
Vector<Ref<AudioStreamPlayback>> AudioSpectrumTexture::_get_playbacks() const {
	const AudioStreamPlayerInternal *internal = _get_player_internal(get_player());
	if (!internal) {
		return Vector<Ref<AudioStreamPlayback>>();
	}
	Vector<Ref<AudioStreamPlayback>> all = internal->stream_playbacks;
	for (const AudioStreamPlayerInternal::FadingPlayback &fading : internal->fading_out) {
		all.push_back(fading.playback);
	}
	return all;
}

AudioSpectrumTexture::SourceState AudioSpectrumTexture::get_source_state() const {
	MutexLock lock(mutex);
	AudioServer *audio_server = AudioServer::get_singleton();
	if (!audio_server) {
		return SOURCE_EXAMPLE;
	}
	if (_is_bus_shown()) {
		const int bus_index = audio_server->get_bus_index(bus);
		if (bus_index < 0) {
			return SOURCE_UNKNOWN_BUS;
		}
		return audio_server->is_bus_channel_active(bus_index, 0) ? SOURCE_LIVE : SOURCE_EXAMPLE;
	}
	if (wrong_node) {
		return SOURCE_WRONG_NODE;
	}
	for (const Ref<AudioStreamPlayback> &playback : _get_playbacks()) {
		if (audio_server->is_playback_active(playback)) {
			return SOURCE_LIVE;
		}
	}
	return SOURCE_EXAMPLE;
}

void AudioSpectrumTexture::_set_player_id(ObjectID p_player_id) {
	MutexLock lock(mutex);
	player_id = p_player_id;
	wrong_node = false;
	source_changed = true;
	sample_reported = false;
}

// Follows the path from the root of the scene, as soon as the scene is ready.
void AudioSpectrumTexture::_find_player() {
	if (player_path.is_empty() || player_from_code) {
		return;
	}
	Node *scene = get_local_scene();
	if (!scene) {
		return;
	}
	if (!scene->is_ready()) {
		const Callable find_player = callable_mp(this, &AudioSpectrumTexture::_find_player);
		if (!scene->is_connected(SceneStringName(ready), find_player)) {
			scene->connect(SceneStringName(ready), find_player, CONNECT_ONE_SHOT);
		}
		return;
	}

	Node *node = scene->get_node_or_null(player_path);
	if (_get_player_internal(node)) {
		_set_player_id(node->get_instance_id());
		return;
	}

	bool report = false;
	{
		MutexLock lock(mutex);
		_set_player_id(ObjectID());
		wrong_node = true;
		report = !source_reported;
		source_reported = true;
	}
	if (report) {
		if (node) {
			ERR_PRINT(vformat("AudioSpectrumTexture: The node at the path \"%s\" is not an AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D.", player_path));
		} else {
			ERR_PRINT(vformat("AudioSpectrumTexture: There is no node at the path \"%s\".", player_path));
		}
	}
}

void AudioSpectrumTexture::setup_local_to_scene() {
	Texture2D::setup_local_to_scene();
	_find_player();
}

void AudioSpectrumTexture::reset_local_to_scene() {
	Texture2D::reset_local_to_scene();
	if (!player_from_code) {
		_set_player_id(ObjectID());
	}
}

void AudioSpectrumTexture::set_player_path(const NodePath &p_path) {
	if (player_path == p_path) {
		return;
	}
	{
		MutexLock lock(mutex);
		player_path = p_path;
		source_reported = false;
		if (!player_from_code) {
			_set_player_id(ObjectID());
		}
	}
	if (!p_path.is_empty()) {
		set_local_to_scene(true); // Every copy of the scene shows its own player.
	}
	// While a file is loaded, its scene does not exist yet. In the editor, `get_local_scene()` would be the open scene.
	if (!ResourceLoader::is_within_load()) {
		_find_player();
	}
	emit_changed();
}

NodePath AudioSpectrumTexture::get_player_path() const {
	MutexLock lock(mutex);
	return player_path;
}

void AudioSpectrumTexture::set_player(Node *p_player) {
	ERR_FAIL_COND_MSG(p_player && !_get_player_internal(p_player), "The player must be an AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D.");
	const bool from_code = p_player != nullptr;
	if (from_code ? (player_from_code && player_id == p_player->get_instance_id()) : !player_from_code) {
		return;
	}
	player_from_code = from_code;
	_set_player_id(from_code ? p_player->get_instance_id() : ObjectID());
	_find_player();
	emit_changed();
}

Node *AudioSpectrumTexture::get_player() const {
	return player_id.is_valid() ? ObjectDB::get_instance<Node>(player_id) : nullptr;
}

void AudioSpectrumTexture::_read_latest(uint64_t p_written, uint32_t p_frames) {
	latest.resize(p_frames);
	_copy_latest(p_written);
	if (p_written == source_start) {
		return; // Silence, nothing was read.
	}

	// The mixer goes on meanwhile. If this frame was held up for so long that the mixer came around to these samples,
	// take the newest ones, and let the mixer wait for that.
	AudioServer *audio_server = AudioServer::get_singleton();
	const uint64_t written = tap.written.add(0); // Unlike `get()`, it is never done before the samples are read.
	const uint64_t next_step_end = written + audio_server->thread_get_mix_buffer_size();
	if (next_step_end - p_written + p_frames > tap.samples.size()) {
		audio_server->lock();
		_copy_latest(tap.written.get());
		audio_server->unlock();
	}
}

void AudioSpectrumTexture::_copy_latest(uint64_t p_written) {
	const uint32_t mask = tap.samples.size() - 1;
	const uint64_t available = p_written - source_start;
	const uint32_t frames = latest.size();
	for (uint32_t i = 0; i < frames; i++) {
		const uint32_t back = frames - i;
		latest[i] = back <= available ? tap.samples[uint32_t(p_written - back) & mask] : AudioFrame(0, 0);
	}
}

// The magnitude between two steps of the analyzer. Without the blend, narrow bands next to each other would be equal.
Vector2 AudioSpectrumTexture::_get_magnitude_at(float p_position) const {
	const int last_step = (256 << int(fft_size)) - 1;
	const float step_width = mix_rate * 0.5f / float(last_step + 1);
	const float position = MIN(p_position, float(last_step));
	const int step = int(position);
	const float before = (step + 0.5f) * step_width;
	const float after = (MIN(step + 1, last_step) + 0.5f) * step_width;
	return analyzer->get_magnitude_for_frequency_range(before, before).lerp(analyzer->get_magnitude_for_frequency_range(after, after), position - step);
}

// Decibels from the smaller to the larger limit become 0 to 1.
Vector2 AudioSpectrumTexture::_get_loudness(const Vector2 &p_magnitude) const {
	const float from = MIN(min_db, max_db);
	const float to = MAX(min_db, max_db);
	Vector2 loudness;
	for (int i = 0; i < 2; i++) {
		const float db = Math::linear_to_db(float(p_magnitude[i]));
		loudness[i] = from == to ? (db >= from ? 1.0f : 0.0f) : CLAMP((db - from) / (to - from), 0.0f, 1.0f);
	}
	return loudness;
}

void AudioSpectrumTexture::_update_bands(uint64_t p_written, bool p_silent, double p_delta) {
	const int steps = 256 << int(fft_size);
	if (analyzer.is_null() || p_written != last_written) {
		if (analyzer.is_null()) {
			Ref<AudioEffectSpectrumAnalyzer> effect;
			effect.instantiate();
			effect->set_buffer_length(0.1f);
			effect->set_fft_size(fft_size);
			analyzer = effect->instantiate();
		}
		// Exactly the samples of one run.
		_read_latest(p_written, 2 * steps);
		analyzer->process(latest.ptr(), latest.ptr(), latest.size());
	}

	const float step_width = mix_rate * 0.5f / float(steps);
	const float first_frequency = MIN(min_frequency, max_frequency);
	const float range = MAX(min_frequency, max_frequency) / first_frequency;
	// Both ends of a band, in steps of the analyzer.
	float begin = first_frequency / step_width;
	Vector2 begin_magnitude = _get_magnitude_at(begin);
	for (int i = 0; i < width; i++) {
		const float end = first_frequency * Math::pow(range, float(i + 1) / width) / step_width;
		const Vector2 end_magnitude = _get_magnitude_at(end);

		Vector2 target;
		if (!p_silent && begin < steps) { // Nothing is above half the mix rate.
			Vector2 magnitude = begin_magnitude.max(end_magnitude);
			const int first_step = int(Math::ceil(begin));
			const int last_step = int(MIN(end, float(steps - 1)));
			if (first_step <= last_step) {
				magnitude = magnitude.max(analyzer->get_magnitude_for_frequency_range((first_step + 0.5f) * step_width, (last_step + 0.5f) * step_width));
			}
			target = _get_loudness(magnitude);
		}

		Vector2 &band = bands[i];
		for (int side = 0; side < 2; side++) {
			const float time = target[side] > band[side] ? rise_time : fall_time;
			band[side] = time > 0.0f ? Math::move_toward(float(band[side]), float(target[side]), float(p_delta / time)) : float(target[side]);
		}

		begin = end;
		begin_magnitude = end_magnitude;
	}
}

// Returns true if the pixel is not the same as before.
bool AudioSpectrumTexture::_set_level(uint32_t p_index, float p_both, float p_left, float p_right) {
	AudioSpectrumPixel &pixel = levels[p_index];
	const uint16_t both = Math::make_half_float(CLAMP(p_both, 0.0f, 1.0f));
	const uint16_t left = Math::make_half_float(CLAMP(p_left, 0.0f, 1.0f));
	const uint16_t right = Math::make_half_float(CLAMP(p_right, 0.0f, 1.0f));
	const bool changed = pixel.both != both || pixel.left != left || pixel.right != right;
	pixel.both = both;
	pixel.left = left;
	pixel.right = right;
	return changed;
}

void AudioSpectrumTexture::set_bus(const StringName &p_bus) {
	if (bus == p_bus) {
		return;
	}
	{
		MutexLock lock(mutex);
		bus = p_bus;
		source_changed = true;
		source_reported = source_reported && !_is_bus_shown();
		sample_reported = sample_reported && !_is_bus_shown();
	}
	emit_changed();
}

StringName AudioSpectrumTexture::get_bus() const {
	MutexLock lock(mutex);
	return bus;
}

void AudioSpectrumTexture::set_mode(DataMode p_mode) {
	ERR_FAIL_COND_MSG(p_mode != MODE_SPECTRUM && p_mode != MODE_WAVEFORM, "The mode must be MODE_SPECTRUM or MODE_WAVEFORM.");
	if (mode == p_mode) {
		return;
	}
	{
		MutexLock lock(mutex);
		mode = p_mode;
		_clear_levels();
	}
	notify_property_list_changed();
	emit_changed();
}

AudioSpectrumTexture::DataMode AudioSpectrumTexture::get_mode() const {
	return mode;
}

void AudioSpectrumTexture::set_width(int p_width) {
	ERR_FAIL_COND_MSG(p_width < 1 || p_width > 4096, "The width must be between 1 and 4096.");
	if (width == p_width) {
		return;
	}
	{
		MutexLock lock(mutex);
		width = p_width;
		_clear_levels();
	}
	emit_changed();
}

int AudioSpectrumTexture::get_width() const {
	return width;
}

void AudioSpectrumTexture::set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize p_fft_size) {
	ERR_FAIL_INDEX_MSG(int(p_fft_size), int(AudioEffectSpectrumAnalyzer::FFT_SIZE_MAX), "The FFT size must be a value from FFT_SIZE_256 to FFT_SIZE_4096.");
	if (fft_size == p_fft_size) {
		return;
	}
	{
		MutexLock lock(mutex);
		fft_size = p_fft_size;
		analyzer.unref();
	}
	emit_changed();
}

AudioEffectSpectrumAnalyzer::FFTSize AudioSpectrumTexture::get_fft_size() const {
	return fft_size;
}

void AudioSpectrumTexture::set_min_frequency(float p_frequency) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_frequency) || p_frequency < 1.0f, "The minimum frequency must be 1 or more.");
	if (min_frequency == p_frequency) {
		return;
	}
	{
		MutexLock lock(mutex);
		min_frequency = p_frequency;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_min_frequency() const {
	return min_frequency;
}

void AudioSpectrumTexture::set_max_frequency(float p_frequency) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_frequency) || p_frequency < 1.0f, "The maximum frequency must be 1 or more.");
	if (max_frequency == p_frequency) {
		return;
	}
	{
		MutexLock lock(mutex);
		max_frequency = p_frequency;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_max_frequency() const {
	return max_frequency;
}

void AudioSpectrumTexture::set_min_db(float p_db) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_db), "The minimum loudness must be a number.");
	if (min_db == p_db) {
		return;
	}
	{
		MutexLock lock(mutex);
		min_db = p_db;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_min_db() const {
	return min_db;
}

void AudioSpectrumTexture::set_max_db(float p_db) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_db), "The maximum loudness must be a number.");
	if (max_db == p_db) {
		return;
	}
	{
		MutexLock lock(mutex);
		max_db = p_db;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_max_db() const {
	return max_db;
}

void AudioSpectrumTexture::set_rise_time(float p_time) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_time) || p_time < 0.0f, "The rise time must be 0 or more.");
	if (rise_time == p_time) {
		return;
	}
	{
		MutexLock lock(mutex);
		rise_time = p_time;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_rise_time() const {
	return rise_time;
}

void AudioSpectrumTexture::set_fall_time(float p_time) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_time) || p_time < 0.0f, "The fall time must be 0 or more.");
	if (fall_time == p_time) {
		return;
	}
	{
		MutexLock lock(mutex);
		fall_time = p_time;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_fall_time() const {
	return fall_time;
}

void AudioSpectrumTexture::set_waveform_length(float p_length) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_length) || p_length < 0.001f || p_length > 0.2f, "The waveform length must be between 0.001 and 0.2.");
	if (waveform_length == p_length) {
		return;
	}
	{
		MutexLock lock(mutex);
		waveform_length = p_length;
	}
	emit_changed();
}

float AudioSpectrumTexture::get_waveform_length() const {
	return waveform_length;
}

RID AudioSpectrumTexture::get_rid() const {
	MutexLock lock(mutex);
	if (!texture.is_valid()) {
		texture = RS::get_singleton()->texture_2d_create(get_image());
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
	return texture;
}

Ref<Image> AudioSpectrumTexture::get_image() const {
	MutexLock lock(mutex);
	Vector<uint8_t> pixels;
	pixels.resize(levels.size() * sizeof(AudioSpectrumPixel));
	memcpy(pixels.ptrw(), levels.ptr(), pixels.size());
	return Image::create_from_data(width, 1, false, Image::FORMAT_RGBAH, pixels);
}

void AudioSpectrumTexture::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "bus") {
		const AudioServer *audio_server = AudioServer::get_singleton();
		String options;
		for (int i = 0; audio_server && i < audio_server->get_bus_count(); i++) {
			if (i > 0) {
				options += ",";
			}
			options += audio_server->get_bus_name(i);
		}
		p_property.hint_string = options;
	} else if (p_property.name == "waveform_length") {
		if (mode != MODE_WAVEFORM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	} else if (p_property.name == "fft_size" || p_property.name == "min_frequency" || p_property.name == "max_frequency" || p_property.name == "min_db" || p_property.name == "max_db" || p_property.name == "rise_time" || p_property.name == "fall_time") {
		if (mode != MODE_SPECTRUM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	}
}

void AudioSpectrumTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus", "value"), &AudioSpectrumTexture::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioSpectrumTexture::get_bus);
	ClassDB::bind_method(D_METHOD("set_player_path", "value"), &AudioSpectrumTexture::set_player_path);
	ClassDB::bind_method(D_METHOD("get_player_path"), &AudioSpectrumTexture::get_player_path);
	ClassDB::bind_method(D_METHOD("set_player", "player"), &AudioSpectrumTexture::set_player);
	ClassDB::bind_method(D_METHOD("get_player"), &AudioSpectrumTexture::get_player);
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &AudioSpectrumTexture::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &AudioSpectrumTexture::get_mode);
	ClassDB::bind_method(D_METHOD("set_width", "value"), &AudioSpectrumTexture::set_width);
	// The `get_width()` method is already exposed by the parent class Texture2D.
	ClassDB::bind_method(D_METHOD("set_fft_size", "value"), &AudioSpectrumTexture::set_fft_size);
	ClassDB::bind_method(D_METHOD("get_fft_size"), &AudioSpectrumTexture::get_fft_size);
	ClassDB::bind_method(D_METHOD("set_min_frequency", "value"), &AudioSpectrumTexture::set_min_frequency);
	ClassDB::bind_method(D_METHOD("get_min_frequency"), &AudioSpectrumTexture::get_min_frequency);
	ClassDB::bind_method(D_METHOD("set_max_frequency", "value"), &AudioSpectrumTexture::set_max_frequency);
	ClassDB::bind_method(D_METHOD("get_max_frequency"), &AudioSpectrumTexture::get_max_frequency);
	ClassDB::bind_method(D_METHOD("set_min_db", "value"), &AudioSpectrumTexture::set_min_db);
	ClassDB::bind_method(D_METHOD("get_min_db"), &AudioSpectrumTexture::get_min_db);
	ClassDB::bind_method(D_METHOD("set_max_db", "value"), &AudioSpectrumTexture::set_max_db);
	ClassDB::bind_method(D_METHOD("get_max_db"), &AudioSpectrumTexture::get_max_db);
	ClassDB::bind_method(D_METHOD("set_rise_time", "value"), &AudioSpectrumTexture::set_rise_time);
	ClassDB::bind_method(D_METHOD("get_rise_time"), &AudioSpectrumTexture::get_rise_time);
	ClassDB::bind_method(D_METHOD("set_fall_time", "value"), &AudioSpectrumTexture::set_fall_time);
	ClassDB::bind_method(D_METHOD("get_fall_time"), &AudioSpectrumTexture::get_fall_time);
	ClassDB::bind_method(D_METHOD("set_waveform_length", "value"), &AudioSpectrumTexture::set_waveform_length);
	ClassDB::bind_method(D_METHOD("get_waveform_length"), &AudioSpectrumTexture::get_waveform_length);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Spectrum,Waveform"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_ENUM, ""), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "player_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NODE_PATH_FROM_SCENE_ROOT), "set_player_path", "get_player_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "width", PROPERTY_HINT_RANGE, "1,4096,1,suffix:px"), "set_width", "get_width");

	ADD_GROUP("Spectrum", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fft_size", PROPERTY_HINT_ENUM, "256,512,1024,2048,4096"), "set_fft_size", "get_fft_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_frequency", PROPERTY_HINT_RANGE, "1,24000,1,or_greater,exp,suffix:Hz"), "set_min_frequency", "get_min_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_frequency", PROPERTY_HINT_RANGE, "1,24000,1,or_greater,exp,suffix:Hz"), "set_max_frequency", "get_max_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_db", PROPERTY_HINT_RANGE, "-100,0,0.1,or_less,or_greater,suffix:dB"), "set_min_db", "get_min_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_db", PROPERTY_HINT_RANGE, "-100,0,0.1,or_less,or_greater,suffix:dB"), "set_max_db", "get_max_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rise_time", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:s"), "set_rise_time", "get_rise_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fall_time", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:s"), "set_fall_time", "get_fall_time");

	ADD_GROUP("Waveform", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "waveform_length", PROPERTY_HINT_RANGE, "0.001,0.2,0.001,suffix:s"), "set_waveform_length", "get_waveform_length");

	BIND_ENUM_CONSTANT(MODE_SPECTRUM);
	BIND_ENUM_CONSTANT(MODE_WAVEFORM);
}
