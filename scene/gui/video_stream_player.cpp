/**************************************************************************/
/*  video_stream_player.cpp                                               */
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

#include "video_stream_player.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/blit_material.h"
#include "scene/resources/image_texture.h"
#include "servers/audio/audio_server.h"
#include "servers/display/accessibility_server.h"
#include "servers/rendering/rendering_server.h"
#include "servers/subtitle/subtitle.h"

// Largest side of a drawable texture that every renderer accepts.
static constexpr int TARGET_MAX_SIZE = 16383;
// Size of a target texture before any film is chosen.
static constexpr int TARGET_EMPTY_SIZE = 64;

Mutex VideoStreamPlayer::target_mutex;
LocalVector<VideoStreamPlayer::VideoTargetWriter> VideoStreamPlayer::target_writers;
Ref<BlitMaterial> VideoStreamPlayer::target_material;
int VideoStreamPlayer::target_count = 0;

int VideoStreamPlayer::sp_get_channel_count() const {
	if (playback.is_null()) {
		return 0;
	}

	return playback->get_channels();
}

bool VideoStreamPlayer::mix(AudioFrame *p_buffer, int p_frames) {
	// Check the amount resampler can really handle.
	// If it cannot, wait "wait_resampler_phase_limit" times.
	// This mechanism contributes to smoother pause/unpause operation.
	if (p_frames <= resampler.get_num_of_ready_frames() ||
			wait_resampler_limit <= wait_resampler) {
		wait_resampler = 0;
		return resampler.mix(p_buffer, p_frames);
	}
	wait_resampler++;
	return false;
}

// Called from main thread (e.g. VideoStreamPlaybackTheora::update).
int VideoStreamPlayer::_audio_mix_callback(void *p_udata, const float *p_data, int p_frames) {
	ERR_FAIL_NULL_V(p_udata, 0);
	ERR_FAIL_NULL_V(p_data, 0);

	VideoStreamPlayer *vp = static_cast<VideoStreamPlayer *>(p_udata);

	int todo = MIN(vp->resampler.get_writer_space(), p_frames);

	float *wb = vp->resampler.get_write_buffer();
	int c = vp->resampler.get_channel_count();

	for (int i = 0; i < todo * c; i++) {
		wb[i] = p_data[i];
	}
	// Short, nothing is decoded here. When the buffer runs empty, the audio thread reads the frames that are written now.
	AudioServer::get_singleton()->lock();
	vp->resampler.write(todo);
	AudioServer::get_singleton()->unlock();

	return todo;
}

void VideoStreamPlayer::_mix_audios(void *p_self) {
	ERR_FAIL_NULL(p_self);
	static_cast<VideoStreamPlayer *>(p_self)->_mix_audio();
}

// Called from audio thread
void VideoStreamPlayer::_mix_audio() {
	// Not the playback itself: the main thread changes it without a lock.
	if (!mixing.is_set()) {
		return;
	}

	AudioFrame *buffer = mix_buffer.ptrw();
	int buffer_size = mix_buffer.size();

	// Resample
	if (!mix(buffer, buffer_size)) {
		return;
	}

	AudioFrame vol = AudioFrame(volume, volume);

	int cc = AudioServer::get_singleton()->get_channel_count();

	if (cc == 1) {
		AudioFrame *target = AudioServer::get_singleton()->thread_get_channel_mix_buffer(bus_index, 0);
		ERR_FAIL_NULL(target);

		for (int j = 0; j < buffer_size; j++) {
			target[j] += buffer[j] * vol;
		}

	} else {
		AudioFrame *targets[4];

		for (int k = 0; k < cc; k++) {
			targets[k] = AudioServer::get_singleton()->thread_get_channel_mix_buffer(bus_index, k);
			ERR_FAIL_NULL(targets[k]);
		}

		for (int j = 0; j < buffer_size; j++) {
			AudioFrame frame = buffer[j] * vol;
			for (int k = 0; k < cc; k++) {
				targets[k][j] += frame;
			}
		}
	}
}

// Tells the audio thread whether there is sound to mix. To be called after each change of the playback.
void VideoStreamPlayer::_update_mixing() {
	mixing.set_to(playback.is_valid() && playback->is_playing() && !playback->is_paused());
}

void VideoStreamPlayer::_flush_sound() {
	AudioServer::get_singleton()->lock();
	resampler.flush();
	AudioServer::get_singleton()->unlock();
}

void VideoStreamPlayer::_notification(int p_notification) {
	switch (p_notification) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_role(ae, AccessibilityServerEnums::AccessibilityRole::ROLE_VIDEO);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			AudioServer::get_singleton()->add_mix_callback(_mix_audios, this);

			if (stream.is_valid() && autoplay && !Engine::get_singleton()->is_editor_hint()) {
				play();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			stop();
			// After this lock, the audio thread does not use the player any more, so it can be freed.
			AudioServer::get_singleton()->lock();
			AudioServer::get_singleton()->remove_mix_callback(_mix_audios, this);
			AudioServer::get_singleton()->unlock();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			const int new_bus_index = MAX(AudioServer::get_singleton()->get_bus_index(bus), 0);
			if (bus_index != new_bus_index) {
				AudioServer::get_singleton()->lock();
				bus_index = new_bus_index;
				AudioServer::get_singleton()->unlock();
			}

			if (stream.is_null() || paused || playback.is_null() || !playback->is_playing()) {
				return;
			}

			double delta = first_frame ? 0 : get_process_delta_time();
			first_frame = false;

			const double playback_speed = Engine::get_singleton()->get_effective_time_scale() * speed_scale;
			if (resampler.get_playback_speed() != playback_speed) {
				AudioServer::get_singleton()->lock();
				resampler.set_playback_speed(playback_speed);
				AudioServer::get_singleton()->unlock();
			}

			playback->update(delta * speed_scale); // playback->is_playing() returns false in the last video frame
			_update_mixing();
			_write_unreported_picture();

			if (!playback->is_playing()) {
				_flush_sound();
				if (loop) {
					_play(false); // Not a new start: another player with the same target stays visible.
					return;
				}
				_update_playing_state();
				emit_signal(SceneStringName(finished));
			}
		} break;

		case NOTIFICATION_DRAW: {
			if (texture.is_null() || !_is_drawing_itself()) {
				return;
			}
			if (texture->get_width() == 0) {
				return;
			}

			Size2 s = expand ? get_size() : texture_size;
			draw_texture_rect(texture, Rect2(Point2(), s), false);
		} break;

		case NOTIFICATION_SUSPENDED:
		case NOTIFICATION_PAUSED: {
			if (is_playing() && !is_paused()) {
				paused_from_tree = true;
				if (playback.is_valid()) {
					playback->set_paused(true);
					_update_mixing();
					set_process_internal(false);
				}
			}
		} break;

		case NOTIFICATION_UNSUSPENDED: {
			if (get_tree()->is_paused()) {
				break;
			}
			[[fallthrough]];
		}

		case NOTIFICATION_UNPAUSED: {
			if (paused_from_tree) {
				paused_from_tree = false;
				if (playback.is_valid()) {
					playback->set_paused(false);
					_update_mixing();
					set_process_internal(true);
				}
			}
		} break;
	}
}

void VideoStreamPlayer::texture_changed(const Ref<Texture2D> &p_texture) {
	const Size2 new_texture_size = p_texture.is_valid() ? p_texture->get_size() : Size2();
	const bool size_changed = new_texture_size != texture_size;

	texture_size = new_texture_size;
	if (size_changed) {
		_update_target_error();
	}
	_write_new_picture();

	if (!size_changed) {
		return;
	}

	queue_redraw();

	if (!expand) {
		update_minimum_size();
	}
}

Size2 VideoStreamPlayer::get_minimum_size() const {
	if (!expand && texture.is_valid() && _is_drawing_itself()) {
		return texture_size;
	} else {
		return Size2();
	}
}

void VideoStreamPlayer::set_expand(bool p_expand) {
	if (expand == p_expand) {
		return;
	}

	expand = p_expand;
	queue_redraw();
	update_minimum_size();
}

bool VideoStreamPlayer::has_expand() const {
	return expand;
}

void VideoStreamPlayer::set_loop(bool p_loop) {
	loop = p_loop;
}

bool VideoStreamPlayer::has_loop() const {
	return loop;
}

void VideoStreamPlayer::_remove_texture() {
	if (texture.is_valid()) {
		texture->disconnect_changed(callable_mp(this, &VideoStreamPlayer::texture_changed));
		texture.unref();
	}
}

void VideoStreamPlayer::set_stream(const Ref<VideoStream> &p_stream) {
	const bool stream_changed = stream != p_stream;

	// Before the old film stops, because its empty picture must not reach the target texture.
	_remove_texture();
	stop();
	_remove_texture(); // A listener of `playing_changed` may have set another film.

	// Make sure to handle stream changes seamlessly, e.g. when done via
	// translation remapping.
	if (stream.is_valid()) {
		stream->disconnect_changed(callable_mp(this, &VideoStreamPlayer::set_stream));
	}

	AudioServer::get_singleton()->lock();
	mixing.clear(); // Until the resampler is ready for the new film.
	mix_buffer.resize(AudioServer::get_singleton()->thread_get_mix_buffer_size());
	stream = p_stream;
	if (stream.is_valid()) {
		stream->set_audio_track(audio_track);
		playback = stream->instantiate_playback();
	} else {
		playback = Ref<VideoStreamPlayback>();
	}
	AudioServer::get_singleton()->unlock();

	if (stream.is_valid()) {
		stream->connect_changed(callable_mp(this, &VideoStreamPlayer::set_stream).bind(stream));
	}

	if (playback.is_valid()) {
		playback->set_paused(paused);
		texture = playback->get_texture();

		if (texture.is_valid()) {
			texture_size = texture->get_size();
			texture->connect_changed(callable_mp(this, &VideoStreamPlayer::texture_changed).bind(texture));
		}

		const int channels = playback->get_channels();

		AudioServer::get_singleton()->lock();
		if (channels > 0) {
			resampler.setup(channels, playback->get_mix_rate(), AudioServer::get_singleton()->get_mix_rate(), buffering_ms, 0);
		} else {
			resampler.clear();
		}
		AudioServer::get_singleton()->unlock();

		if (channels > 0) {
			playback->set_mix_callback(_audio_mix_callback, this);
		}
		_update_mixing();

	} else {
		texture.unref();
		AudioServer::get_singleton()->lock();
		resampler.clear();
		AudioServer::get_singleton()->unlock();
	}

	_update_target_error();
	_refresh_target();

	queue_redraw();

	if (!expand) {
		update_minimum_size();
	}
	if (stream_changed) {
		emit_signal(SNAME("stream_changed"), stream);
	}
}

Ref<VideoStream> VideoStreamPlayer::get_stream() const {
	return stream;
}

void VideoStreamPlayer::set_subtitle_path(const String &p_subtitle_path) {
	subtitle_path = p_subtitle_path;
}

String VideoStreamPlayer::get_subtitle_path() const {
	return subtitle_path;
}

void VideoStreamPlayer::_update_playing_state() {
	// Playing and not paused; emitted on changes only.
	const bool now = is_playing() && !paused;
	if (now != playing_state) {
		playing_state = now;
		emit_signal(SNAME("playing_changed"), now);
	}
}

void VideoStreamPlayer::play() {
	_play(true);
}

void VideoStreamPlayer::_play(bool p_new_start) {
	ERR_FAIL_COND(!is_inside_tree());
	if (playback.is_null()) {
		return;
	}
	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	playback->play();
	_update_mixing();
	set_process_internal(true);
	first_frame = true;

	if (p_new_start && target_texture.is_valid() && target_error == TARGET_ERROR_NONE && _get_target_writer() != this) {
		// The player that was started last is visible.
		if (_has_picture()) {
			_write_target(true);
		} else {
			_set_target_writer();
		}
	}

	if (!can_process()) {
		_notification(NOTIFICATION_PAUSED);
	}
	_update_playing_state();
}

void VideoStreamPlayer::stop() {
	if (!is_inside_tree()) {
		return;
	}
	if (playback.is_null()) {
		return;
	}

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, false);
	playback->stop();
	_update_mixing();
	_flush_sound();
	set_process_internal(false);
	_write_unreported_picture();
	_update_playing_state();
}

bool VideoStreamPlayer::is_playing() const {
	if (playback.is_null()) {
		return false;
	}

	return playback->is_playing();
}

void VideoStreamPlayer::set_paused(bool p_paused) {
	if (paused == p_paused) {
		return;
	}

	paused = p_paused;
	_update_playing_state();
	if (!p_paused && !can_process()) {
		paused_from_tree = true;
		return;
	} else if (p_paused && paused_from_tree) {
		paused_from_tree = false;
		return;
	}

	if (playback.is_valid()) {
		playback->set_paused(p_paused);
		_update_mixing();
		set_process_internal(!p_paused);
	}
}

bool VideoStreamPlayer::is_paused() const {
	return paused;
}

void VideoStreamPlayer::set_buffering_msec(int p_msec) {
	buffering_ms = p_msec;
}

int VideoStreamPlayer::get_buffering_msec() const {
	return buffering_ms;
}

void VideoStreamPlayer::set_audio_track(int p_track) {
	audio_track = p_track;
	if (stream.is_valid()) {
		stream->set_audio_track(audio_track);
	}
	if (playback.is_valid()) {
		playback->set_audio_track(audio_track);
	}
}

int VideoStreamPlayer::get_audio_track() const {
	return audio_track;
}

void VideoStreamPlayer::set_volume(float p_vol) {
	if (volume == p_vol) {
		return;
	}
	AudioServer::get_singleton()->lock();
	volume = p_vol;
	AudioServer::get_singleton()->unlock();
}

float VideoStreamPlayer::get_volume() const {
	return volume;
}

void VideoStreamPlayer::set_volume_db(float p_db) {
	if (p_db < -79) {
		set_volume(0);
	} else {
		set_volume(Math::db_to_linear(p_db));
	}
}

float VideoStreamPlayer::get_volume_db() const {
	if (volume == 0) {
		return -80;
	} else {
		return Math::linear_to_db(volume);
	}
}

void VideoStreamPlayer::set_speed_scale(float p_speed_scale) {
	ERR_FAIL_COND(p_speed_scale < 0.0);
	speed_scale = p_speed_scale;
}

float VideoStreamPlayer::get_speed_scale() const {
	return speed_scale;
}

String VideoStreamPlayer::get_stream_name() const {
	if (stream.is_null()) {
		return "<No Stream>";
	}
	return stream->get_name();
}

double VideoStreamPlayer::get_stream_length() const {
	if (playback.is_null()) {
		return 0;
	}
	return playback->get_length();
}

double VideoStreamPlayer::get_stream_position() const {
	if (playback.is_null()) {
		return 0;
	}
	return playback->get_playback_position();
}

void VideoStreamPlayer::set_stream_position(double p_position) {
	if (playback.is_valid()) {
		_flush_sound();
		playback->seek(p_position);
		_update_mixing();
		first_frame = true;
		_write_unreported_picture();
	}
}

Ref<Texture2D> VideoStreamPlayer::get_video_texture() const {
	if (playback.is_valid()) {
		return playback->get_texture();
	}

	return Ref<Texture2D>();
}

void VideoStreamPlayer::set_autoplay(bool p_enable) {
	autoplay = p_enable;
}

bool VideoStreamPlayer::has_autoplay() const {
	return autoplay;
}

void VideoStreamPlayer::set_bus(const StringName &p_bus) {
	// If audio is active, must lock this.
	AudioServer::get_singleton()->lock();
	bus = p_bus;
	AudioServer::get_singleton()->unlock();
}

StringName VideoStreamPlayer::get_bus() const {
	for (int i = 0; i < AudioServer::get_singleton()->get_bus_count(); i++) {
		if (AudioServer::get_singleton()->get_bus_name(i) == bus) {
			return bus;
		}
	}
	return SceneStringName(Master);
}

void VideoStreamPlayer::set_target_texture(const Ref<DrawableTexture2D> &p_texture) {
	if (target_texture == p_texture) {
		return;
	}
	if (target_texture.is_valid()) {
		_unlink_target();
	}
	target_texture = p_texture;
	target_error = TARGET_ERROR_NONE;
	if (target_texture.is_valid()) {
		_link_target();
		_update_target_error();
		_refresh_target();
	}
	_update_drawing_itself();
}

Ref<DrawableTexture2D> VideoStreamPlayer::get_target_texture() const {
	return target_texture;
}

void VideoStreamPlayer::set_output_mode(OutputMode p_mode) {
	ERR_FAIL_COND_MSG((int)p_mode < (int)OUTPUT_MODE_AUTO || (int)p_mode > (int)OUTPUT_MODE_TEXTURE_ONLY, vformat("Invalid output mode: %d.", (int)p_mode));
	if (output_mode == p_mode) {
		return;
	}
	output_mode = p_mode;
	_update_drawing_itself();
}

VideoStreamPlayer::OutputMode VideoStreamPlayer::get_output_mode() const {
	return output_mode;
}

PackedStringArray VideoStreamPlayer::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();
	if (output_mode == OUTPUT_MODE_TEXTURE_ONLY && target_texture.is_null()) {
		warnings.push_back(RTR("Nobody sees the video: \"Output Mode\" is \"Texture Only\", but \"Target Texture\" is empty."));
	}
	if (target_error == TARGET_ERROR_PAINTED) {
		warnings.push_back(RTR("\"Target Texture\" is a painted texture. The video is not written into it. Use a new DrawableTexture2D."));
	}
	return warnings;
}

bool VideoStreamPlayer::_is_drawing_itself() const {
	if (output_mode == OUTPUT_MODE_AUTO) {
		return target_texture.is_null() || target_error != TARGET_ERROR_NONE;
	}
	return output_mode == OUTPUT_MODE_DIRECT_AND_TEXTURE;
}

void VideoStreamPlayer::_update_drawing_itself() {
	queue_redraw();
	update_minimum_size();
	update_configuration_warnings();
}

bool VideoStreamPlayer::_has_picture() const {
	return texture.is_valid() && texture_size.width >= 1 && texture_size.height >= 1;
}

VideoStreamPlayer *VideoStreamPlayer::_get_target_writer() const {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (const VideoTargetWriter &writer : target_writers) {
		if (writer.texture == texture_id) {
			return ObjectDB::get_instance<VideoStreamPlayer>(writer.player);
		}
	}
	return nullptr;
}

void VideoStreamPlayer::_set_target_writer() {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (VideoTargetWriter &writer : target_writers) {
		if (writer.texture == texture_id) {
			writer.player = get_instance_id();
			return;
		}
	}
	target_writers.push_back({ texture_id, get_instance_id() });
}

void VideoStreamPlayer::_remove_target_writer() {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (uint32_t i = 0; i < target_writers.size(); i++) {
		if (target_writers[i].texture == texture_id && target_writers[i].player == get_instance_id()) {
			target_writers.remove_at_unordered(i);
			break;
		}
	}
	if (target_writers.is_empty()) {
		target_writers.reset();
	}
}

void VideoStreamPlayer::_link_target() {
	{
		MutexLock lock(target_mutex);
		target_count++;
	}
	target_texture->connect_changed(callable_mp(this, &VideoStreamPlayer::_target_changed));
}

void VideoStreamPlayer::_unlink_target() {
	target_texture->disconnect_changed(callable_mp(this, &VideoStreamPlayer::_target_changed));
	_remove_target_writer();

	MutexLock lock(target_mutex);
	target_count--;
	if (target_count == 0) {
		target_material.unref();
	}
}

void VideoStreamPlayer::_update_target_error() {
	if (target_texture.is_null()) {
		return;
	}

	TargetError error = TARGET_ERROR_NONE;
	// By name, because the property comes with the paint tool (#940).
	if (target_texture->get(SNAME("picture")).get_validated_object() != nullptr) {
		error = TARGET_ERROR_PAINTED;
	} else if (target_texture->get_drawable_format() != DrawableTexture2D::DRAWABLE_FORMAT_RGBA8) {
		error = TARGET_ERROR_FORMAT;
	} else if (_has_picture() && (texture_size.width > TARGET_MAX_SIZE || texture_size.height > TARGET_MAX_SIZE)) {
		error = TARGET_ERROR_TOO_LARGE;
	}
	if (error == target_error) {
		return;
	}
	target_error = error;

	switch (error) {
		case TARGET_ERROR_NONE:
			break;
		case TARGET_ERROR_PAINTED:
			ERR_PRINT("\"Target Texture\" is a painted texture. The video is not written into it. Use a new DrawableTexture2D.");
			break;
		case TARGET_ERROR_FORMAT:
			ERR_PRINT("The video needs a DrawableTexture2D with the format RGBA8.");
			break;
		case TARGET_ERROR_TOO_LARGE:
			_remove_target_writer(); // Other players can still write.
			ERR_PRINT(vformat("The video has %d x %d pixels. A DrawableTexture2D has at most %d per side.", (int)texture_size.width, (int)texture_size.height, TARGET_MAX_SIZE));
			break;
	}
	_update_drawing_itself();
}

// The settings of the target texture changed, for example by `setup()` or `set_use_mipmaps()`.
void VideoStreamPlayer::_target_changed() {
	if (target_texture.is_null()) {
		return;
	}
	const TargetError previous_error = target_error;
	_update_target_error();
	if (target_texture->is_set_up_for_video() && target_error == previous_error) {
		return; // The signal comes from the setup by a player.
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer == nullptr || writer == this) {
		_refresh_target();
	}
}

// Sets the target texture up and shows the current picture, unless another player has the texture.
void VideoStreamPlayer::_refresh_target() {
	if (target_texture.is_null()) {
		return;
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer != nullptr && writer != this && (writer->is_playing() || !is_playing())) {
		return;
	}
	if (!_has_picture() && (writer != nullptr || target_texture->is_set_up_for_video())) {
		return; // Without a film, the last picture stays.
	}
	_write_target(true);
}

void VideoStreamPlayer::_write_new_picture() {
	if (target_texture.is_null() || !_has_picture()) {
		return;
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer != nullptr && writer != this && writer->is_playing()) {
		return;
	}
	_write_target(false);
}

// An ImageTexture reports every new picture with `changed`. The texture of a plugin may not.
void VideoStreamPlayer::_write_unreported_picture() {
	if (target_texture.is_null() || texture.is_null() || Object::cast_to<ImageTexture>(texture.ptr()) != nullptr) {
		return;
	}
	const Ref<Texture2D> current_texture = texture;
	texture_changed(current_texture);
}

Rect2i VideoStreamPlayer::get_fitted_rect(const Size2i &p_video_size, const Size2i &p_target_size) {
	const double fit = MIN((double)p_target_size.width / p_video_size.width, (double)p_target_size.height / p_video_size.height);
	const Size2i fitted_size = Size2i(Math::round(p_video_size.width * fit), Math::round(p_video_size.height * fit)).clamp(Size2i(1, 1), p_target_size);
	return Rect2i((p_target_size - fitted_size) / 2, fitted_size);
}

void VideoStreamPlayer::_write_target(bool p_setup) {
	if (target_error != TARGET_ERROR_NONE) {
		return;
	}

	const Ref<DrawableTexture2D> target = target_texture;
	const bool has_picture = _has_picture();
	const Size2i video_size = has_picture ? Size2i(texture_size) : Size2i(TARGET_EMPTY_SIZE, TARGET_EMPTY_SIZE);

	if (has_picture && _get_target_writer() != this) {
		_set_target_writer();
		p_setup = true;
	}
	if (p_setup || (!target->is_own_size() && Size2i(target->get_size()) != video_size)) {
		target->setup_for_video(video_size);
	}
	if (!has_picture) {
		return;
	}

	RID copy_material;
	{
		MutexLock lock(target_mutex);
		if (target_material.is_null()) {
			target_material.instantiate();
			target_material->set_blend_mode(BlitMaterial::BLEND_MODE_DISABLED);
		}
		copy_material = target_material->get_rid();
	}

	const Rect2i target_rect = Rect2i(Point2i(), target->get_size());
	const Rect2i video_rect = get_fitted_rect(video_size, target_rect.size);

	// Not `blit_rect()`: it rebuilds the inspector for every picture.
	RenderingServer *rs = RenderingServer::get_singleton();
	const TypedArray<RID> targets = { target->get_rid() };
	// The video replaces every pixel below it, also with half transparent colors. Only bars next to it need the clear.
	if (video_rect != target_rect) {
		const TypedArray<RID> white = { RID() }; // The renderer takes white for an empty source.
		rs->texture_drawable_blit_rect(targets, target_rect, copy_material, Color(0, 0, 0, 0), white);
	}
	const TypedArray<RID> video = { texture->get_rid() };
	rs->texture_drawable_blit_rect(targets, video_rect, copy_material, Color(1, 1, 1, 1), video);
	if (target->get_use_mipmaps()) {
		target->generate_mipmaps();
	}
}

void VideoStreamPlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &VideoStreamPlayer::set_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &VideoStreamPlayer::get_stream);
	ClassDB::bind_method(D_METHOD("set_subtitle_path", "subtitle_path"), &VideoStreamPlayer::set_subtitle_path);
	ClassDB::bind_method(D_METHOD("get_subtitle_path"), &VideoStreamPlayer::get_subtitle_path);

	ClassDB::bind_method(D_METHOD("play"), &VideoStreamPlayer::play);
	ClassDB::bind_method(D_METHOD("stop"), &VideoStreamPlayer::stop);

	ClassDB::bind_method(D_METHOD("is_playing"), &VideoStreamPlayer::is_playing);

	ClassDB::bind_method(D_METHOD("set_paused", "paused"), &VideoStreamPlayer::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &VideoStreamPlayer::is_paused);

	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &VideoStreamPlayer::set_loop);
	ClassDB::bind_method(D_METHOD("has_loop"), &VideoStreamPlayer::has_loop);

	ClassDB::bind_method(D_METHOD("set_volume", "volume"), &VideoStreamPlayer::set_volume);
	ClassDB::bind_method(D_METHOD("get_volume"), &VideoStreamPlayer::get_volume);

	ClassDB::bind_method(D_METHOD("set_volume_db", "db"), &VideoStreamPlayer::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &VideoStreamPlayer::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_speed_scale", "speed_scale"), &VideoStreamPlayer::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &VideoStreamPlayer::get_speed_scale);

	ClassDB::bind_method(D_METHOD("set_audio_track", "track"), &VideoStreamPlayer::set_audio_track);
	ClassDB::bind_method(D_METHOD("get_audio_track"), &VideoStreamPlayer::get_audio_track);

	ClassDB::bind_method(D_METHOD("get_stream_name"), &VideoStreamPlayer::get_stream_name);
	ClassDB::bind_method(D_METHOD("get_stream_length"), &VideoStreamPlayer::get_stream_length);

	ClassDB::bind_method(D_METHOD("set_stream_position", "position"), &VideoStreamPlayer::set_stream_position);
	ClassDB::bind_method(D_METHOD("get_stream_position"), &VideoStreamPlayer::get_stream_position);

	ClassDB::bind_method(D_METHOD("set_autoplay", "enabled"), &VideoStreamPlayer::set_autoplay);
	ClassDB::bind_method(D_METHOD("has_autoplay"), &VideoStreamPlayer::has_autoplay);

	ClassDB::bind_method(D_METHOD("set_expand", "enable"), &VideoStreamPlayer::set_expand);
	ClassDB::bind_method(D_METHOD("has_expand"), &VideoStreamPlayer::has_expand);

	ClassDB::bind_method(D_METHOD("set_buffering_msec", "msec"), &VideoStreamPlayer::set_buffering_msec);
	ClassDB::bind_method(D_METHOD("get_buffering_msec"), &VideoStreamPlayer::get_buffering_msec);

	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &VideoStreamPlayer::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &VideoStreamPlayer::get_bus);

	ClassDB::bind_method(D_METHOD("get_video_texture"), &VideoStreamPlayer::get_video_texture);

	ClassDB::bind_method(D_METHOD("set_target_texture", "texture"), &VideoStreamPlayer::set_target_texture);
	ClassDB::bind_method(D_METHOD("get_target_texture"), &VideoStreamPlayer::get_target_texture);

	ClassDB::bind_method(D_METHOD("set_output_mode", "mode"), &VideoStreamPlayer::set_output_mode);
	ClassDB::bind_method(D_METHOD("get_output_mode"), &VideoStreamPlayer::get_output_mode);

	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("stream_changed", PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static())));
	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::BOOL, "playing")));

	ADD_PROPERTY(PropertyInfo(Variant::INT, "audio_track", PROPERTY_HINT_RANGE, "0,128,1"), "set_audio_track", "get_audio_track");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static()), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "subtitle_path", PROPERTY_HINT_FILE, SUBTITLE_PATH_HINT), "set_subtitle_path", "get_subtitle_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.01,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_RANGE, "0,15,0.01,exp", PROPERTY_USAGE_NONE), "set_volume", "get_volume");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.001,or_greater"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "has_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused"), "set_paused", "is_paused");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "expand"), "set_expand", "has_expand");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "has_loop");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "buffering_msec", PROPERTY_HINT_RANGE, "10,1000,suffix:ms"), "set_buffering_msec", "get_buffering_msec");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_position", PROPERTY_HINT_RANGE, "0,1280000,0.1", PROPERTY_USAGE_NONE), "set_stream_position", "get_stream_position");

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");

	ADD_GROUP("Video Output", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target_texture", PROPERTY_HINT_RESOURCE_TYPE, DrawableTexture2D::get_class_static()), "set_target_texture", "get_target_texture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "output_mode", PROPERTY_HINT_ENUM, "Auto,Direct And Texture,Texture Only"), "set_output_mode", "get_output_mode");

	BIND_ENUM_CONSTANT(OUTPUT_MODE_AUTO);
	BIND_ENUM_CONSTANT(OUTPUT_MODE_DIRECT_AND_TEXTURE);
	BIND_ENUM_CONSTANT(OUTPUT_MODE_TEXTURE_ONLY);
}

VideoStreamPlayer::~VideoStreamPlayer() {
	if (target_texture.is_valid()) {
		_unlink_target();
	}
	resampler.clear(); // Not necessary here, but make in consistent with other "stream_player" classes.
}
