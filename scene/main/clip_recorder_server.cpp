/**************************************************************************/
/*  clip_recorder_server.cpp                                              */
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

#include "clip_recorder_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "scene/main/scene_tree.h"
#include "scene/main/screenshot_server.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"

static_assert(int(ClipWriter::FORMAT_WEBM) == int(ClipRecordingOptions::FORMAT_WEBM));
static_assert(int(ClipWriter::FORMAT_GIF) == int(ClipRecordingOptions::FORMAT_GIF));
static_assert(int(ClipWriter::FORMAT_MAX) == int(ClipRecordingOptions::FORMAT_MAX));

ClipRecorderServer *ClipRecorderServer::singleton = nullptr;
ClipRecorderServer::CreatePlatformRecorderFunc ClipRecorderServer::create_platform_recorder = nullptr;

// By `ClipRecordingOptions::Format`, also for a format that this build cannot write.
static constexpr const char *CLIP_EXTENSIONS[] = { "webm", "gif" };
static_assert(std_size(CLIP_EXTENSIONS) == ClipRecordingOptions::FORMAT_MAX);

static constexpr int MAX_GIF_FRAMES_PER_SECOND = 50; // Browsers slow down pictures shorter than 0.02 s.
#ifdef WEB_ENABLED
// Smaller, because the game itself writes it, between two frames.
static constexpr int GIF_FRAMES_PER_SECOND = 10;
static constexpr int GIF_MAX_HEIGHT = 270;
#else
static constexpr int GIF_FRAMES_PER_SECOND = 15;
static constexpr int GIF_MAX_HEIGHT = 480;
#endif

// A view with HDR 2D holds linear colors, a clip needs those of the screen.
static constexpr const char *CLIP_VIEW_SHADER = R"(
shader_type canvas_item;

void fragment() {
	vec3 color = clamp(COLOR.rgb, vec3(0.0), vec3(1.0));
	COLOR.rgb = mix(pow(color, vec3(1.0 / 2.4)) * 1.055 - 0.055, color * 12.92, lessThan(color, vec3(0.0031308)));
}
)";

static ClipRecordingOptions::Format find_clip_format(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	for (int i = 0; i < ClipRecordingOptions::FORMAT_MAX; i++) {
		if (extension == CLIP_EXTENSIONS[i]) {
			return ClipRecordingOptions::Format(i);
		}
	}
	return ClipRecordingOptions::FORMAT_MAX;
}

static int get_clip_frames_per_second(ClipRecordingOptions::Format p_format, int p_wanted) {
	if (p_format == ClipRecordingOptions::FORMAT_GIF) {
		return p_wanted == 0 ? GIF_FRAMES_PER_SECOND : MIN(p_wanted, MAX_GIF_FRAMES_PER_SECOND);
	}
	return p_wanted == 0 ? 30 : p_wanted;
}

// The size of the picture in pixels, not the 2D size of the content.
static Size2i get_clip_source_size(const Viewport *p_viewport) {
	if (p_viewport->is_sub_viewport()) {
		return p_viewport->get_texture()->get_size();
	}
	return (p_viewport->get_visible_rect().size * p_viewport->get_stretch_transform().get_scale()).round();
}

Size2i ClipRecorderServer::get_clip_size(const Size2i &p_source, ClipRecordingOptions::Format p_format, int p_max_height) {
	if (p_source.width <= 0 || p_source.height <= 0) {
		return Size2i();
	}
	const int max_height = p_max_height > 0 ? p_max_height : (p_format == ClipRecordingOptions::FORMAT_GIF ? GIF_MAX_HEIGHT : 720);
	const int height = MIN(p_source.height, max_height);
	const int width = Math::round(double(p_source.width) * height / p_source.height);
	return Size2i(width & ~1, height & ~1).maxi(2);
}

static void make_clip_folder(const String &p_path) {
	const String directory = p_path.get_base_dir();
	if (!directory.is_empty() && !DirAccess::exists(directory)) {
		DirAccess::make_dir_recursive_absolute(directory);
	}
}

// Forward+ and Mobile. The web has only Compatibility.
static bool has_rendering_device() {
#ifdef RD_ENABLED
	return RenderingServer::get_singleton()->get_rendering_device() != nullptr;
#else
	return false;
#endif
}

ClipRecorderServer *ClipRecorderServer::get_singleton() {
	return singleton;
}

int ClipRecorderServer::get_sound_mix_rate(ClipRecordingOptions::Format p_format, bool p_record_audio) {
	const bool has_sound = p_format == ClipRecordingOptions::FORMAT_WEBM && p_record_audio && AudioServer::get_singleton();
	return has_sound ? int(AudioServer::get_singleton()->get_mix_rate()) : 0;
}

uint64_t ClipRecorderServer::_get_running_usec() const {
	return MIN(Time::get_singleton()->get_ticks_usec() - clip.start_usec, clip.max_length_usec);
}

void ClipRecorderServer::_set_state(State p_state) {
	{
		MutexLock lock(mutex);
		clip.state = p_state;
	}
	emit_signal(SNAME("state_changed"), p_state);
}

// The connections stay: without a clip, both calls do nothing.
void ClipRecorderServer::_watch_tree(SceneTree *p_tree) {
	const Callable process_callable = callable_mp(this, &ClipRecorderServer::process);
	if (!p_tree->is_connected(SNAME("process_frame"), process_callable)) {
		p_tree->connect(SNAME("process_frame"), process_callable);
		p_tree->get_root()->connect(SceneStringName(tree_exiting), callable_mp(this, &ClipRecorderServer::finish));
	}
}

bool ClipRecorderServer::_uses_platform(ClipRecordingOptions::Format p_format) const {
	return platform_recorder && p_format == ClipRecordingOptions::FORMAT_WEBM;
}

String ClipRecorderServer::_get_extension(ClipRecordingOptions::Format p_format) const {
	const String extension = _uses_platform(p_format) ? platform_recorder->get_extension() : String();
	return extension.is_empty() ? String(CLIP_EXTENSIONS[p_format]) : extension;
}

bool ClipRecorderServer::is_drawn_with_hdr_2d(const Viewport *p_viewport) {
	return RenderingServer::get_singleton()->viewport_is_using_hdr_2d(p_viewport->get_viewport_rid());
}

// Right before every picture is drawn, because a game can switch HDR while it records, also in the same frame.
void ClipRecorderServer::_update_view_colors() {
	const Viewport *viewport = ObjectDB::get_instance<Viewport>(clip.viewport);
	ERR_FAIL_NULL(viewport);
	RenderingServer *rs = RenderingServer::get_singleton();
	// In Compatibility the colors are those of the screen, also with HDR 2D.
	const bool is_linear = has_rendering_device() && is_drawn_with_hdr_2d(viewport);
	if (is_linear && !view_material.is_valid()) {
		view_shader = rs->shader_create_from_code(CLIP_VIEW_SHADER);
		view_material = rs->material_create();
		rs->material_set_shader(view_material, view_shader);
	}
	rs->canvas_item_set_material(view_item, is_linear ? view_material : RID());
}

void ClipRecorderServer::_create_view(Viewport *p_viewport) {
	RenderingServer *rs = RenderingServer::get_singleton();
	view = rs->viewport_create();
	rs->viewport_set_size(view, clip.size.width, clip.size.height);
	rs->viewport_set_disable_3d(view, true);
	rs->viewport_set_update_mode(view, RSE::VIEWPORT_UPDATE_DISABLED);
	rs->viewport_set_active(view, true);
	view_canvas = rs->canvas_create();
	rs->viewport_attach_canvas(view, view_canvas);
	view_item = rs->canvas_item_create();
	rs->canvas_item_set_parent(view_item, view_canvas);
	rs->canvas_item_set_default_texture_filter(view_item, RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR);

	clip.viewport = p_viewport->get_instance_id();
	p_viewport->connect(SceneStringName(tree_exiting), callable_mp(this, &ClipRecorderServer::_viewport_exiting));

	// A view that was never drawn has no picture yet, so the first one is read after the next frame.
	_await_view(false);
}

void ClipRecorderServer::_free_view() {
	Viewport *viewport = ObjectDB::get_instance<Viewport>(clip.viewport);
	if (viewport) {
		viewport->disconnect(SceneStringName(tree_exiting), callable_mp(this, &ClipRecorderServer::_viewport_exiting));
	}
	clip.viewport = ObjectID();
	is_view_busy = false;
	for (RID *rid : { &view_item, &view_canvas, &view, &view_material, &view_shader }) {
		if (rid->is_valid()) {
			RenderingServer::get_singleton()->free_rid(*rid);
			*rid = RID();
		}
	}
}

// Lets the view draw the recorded one in the next frame. `false` if there is nothing to draw.
bool ClipRecorderServer::_update_view() {
	const Viewport *viewport = ObjectDB::get_instance<Viewport>(clip.viewport);
	ERR_FAIL_NULL_V(viewport, false);
	// The window may have another shape by now: cut the picture, do not stretch it.
	const Size2 source_size = get_clip_source_size(viewport);
	if (source_size.width <= 0 || source_size.height <= 0) {
		return false;
	}
	const Size2 clip_size = clip.size;
	const Size2 cut_size = clip_size * MIN(source_size.width / clip_size.width, source_size.height / clip_size.height);
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->canvas_item_clear(view_item);
	rs->canvas_item_add_texture_rect_region(view_item, Rect2(Point2(), clip_size), rs->viewport_get_texture(viewport->get_viewport_rid()), Rect2((source_size - cut_size) / 2, cut_size));
	rs->viewport_set_update_mode(view, RSE::VIEWPORT_UPDATE_ONCE);
	return true;
}

void ClipRecorderServer::_request_picture(uint64_t p_time_usec) {
	if (is_view_busy || p_time_usec < clip.next_picture_usec) {
		return;
	}
	clip.next_picture_usec += clip.picture_interval_usec;
	if (clip.next_picture_usec <= p_time_usec) {
		clip.next_picture_usec = p_time_usec + clip.picture_interval_usec; // The game is slower than the clip.
	}
	{
		MutexLock lock(mutex);
		if (clip.waiting_count == MAX_WAITING_PICTURES) {
			clip.picture_count++;
			clip.dropped_picture_count++;
			return; // Reading it would be for nothing.
		}
	}

	if (_update_view()) {
		_await_view(true);
	}
}

// Calls `_view_drawn()` after the next frame. With a render thread, the end of the frame before may still be on its way to
// the main thread. It would take a callback asked for now along, so that is asked for when the next frame starts.
void ClipRecorderServer::_await_view(bool p_read) {
	is_view_busy = true;
	is_view_read = p_read;
	const Callable starting_callable = callable_mp(this, &ClipRecorderServer::_view_frame_starting);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs->is_connected(SNAME("frame_pre_draw"), starting_callable)) { // A canceled clip may have left it.
		rs->connect(SNAME("frame_pre_draw"), starting_callable, CONNECT_ONE_SHOT);
	}
}

void ClipRecorderServer::_view_frame_starting() {
	if (is_view_busy) {
		_update_view_colors();
		RenderingServer::get_singleton()->request_frame_drawn_callback(callable_mp(this, &ClipRecorderServer::_view_drawn).bind(clip.id, is_view_read));
	}
}

void ClipRecorderServer::_view_drawn(uint32_t p_clip_id, bool p_read) {
	if (p_clip_id != clip.id || !view.is_valid()) {
		return;
	}
	is_view_busy = false;
	if (!p_read) {
		return;
	}
	const uint64_t time_usec = clip.state == STATE_RECORDING ? _get_running_usec() : clip.length_usec;
	expect_picture();
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID texture = rs->viewport_get_texture(view);
	if (has_rendering_device()) {
		rs->call_on_render_thread(callable_mp_static(&ClipRecorderServer::_read_on_render_thread).bind(texture, clip.size, clip.id, time_usec));
		return;
	}
	// Compatibility has to wait for the graphics card, but only for a small picture.
	ClipPicture picture;
	picture.image = rs->texture_2d_get(texture);
	picture.time_usec = time_usec;
	_add_picture(clip.id, picture);
}

void ClipRecorderServer::_read_on_render_thread(RID p_texture, const Size2i &p_size, uint32_t p_clip_id, uint64_t p_time_usec) {
#ifdef RD_ENABLED
	const RID texture = RenderingServer::get_singleton()->texture_get_rd_texture(p_texture);
	const Error error = RenderingDevice::get_singleton()->texture_get_data_async(texture, 0, callable_mp_static(&ClipRecorderServer::_picture_read).bind(p_size, p_clip_id, p_time_usec));
	if (error != OK && singleton) {
		singleton->_fail_picture(p_clip_id, error); // Nothing comes.
	}
#endif
}

// Comes some frames later, on the render thread. Static, because at the end of the game it may come after the server.
void ClipRecorderServer::_picture_read(const PackedByteArray &p_data, const Size2i &p_size, uint32_t p_clip_id, uint64_t p_time_usec) {
	if (!singleton) {
		return;
	}
	ClipPicture picture;
	picture.image = Image::create_from_data(p_size.width, p_size.height, false, Image::FORMAT_RGBA8, p_data);
	picture.time_usec = p_time_usec;
	singleton->_add_picture(p_clip_id, picture);
}

void ClipRecorderServer::_add_picture(uint32_t p_clip_id, const ClipPicture &p_picture) {
	if (p_picture.image.is_null() || p_picture.image->is_empty()) {
		_fail_picture(p_clip_id, ERR_INVALID_DATA);
		return;
	}
	MutexLock lock(mutex);
	if (p_clip_id != clip.id || clip.state == STATE_IDLE) {
		return;
	}
	if (clip.expected_picture_count > 0) {
		clip.expected_picture_count--;
	} else if (clip.state != STATE_RECORDING) {
		return; // Too late.
	}
	clip.picture_count++;
	if (clip.waiting_count == MAX_WAITING_PICTURES || p_picture.time_usec < clip.last_taken_usec) {
		clip.dropped_picture_count++;
		return;
	}
	// The graphics card may give a newer picture first, but the writer needs them in the order of their times.
	uint32_t place = clip.waiting_count;
	for (; place > 0; place--) {
		ClipPicture &before = clip.waiting_pictures[(clip.first_waiting + place - 1) % MAX_WAITING_PICTURES];
		if (before.time_usec <= p_picture.time_usec) {
			break;
		}
		SWAP(before, clip.waiting_pictures[(clip.first_waiting + place) % MAX_WAITING_PICTURES]);
	}
	clip.waiting_pictures[(clip.first_waiting + place) % MAX_WAITING_PICTURES] = p_picture;
	clip.waiting_count++;
	writer_wakeup.notify_one();
}

void ClipRecorderServer::_fail_picture(uint32_t p_clip_id, Error p_error) {
	MutexLock lock(mutex);
	if (p_clip_id == clip.id && clip.state != STATE_IDLE && clip.picture_error == OK) {
		clip.picture_error = p_error;
		writer_wakeup.notify_one();
	}
}

uint32_t ClipRecorderServer::_get_clip_id() const {
	MutexLock lock(mutex);
	return clip.id;
}

void ClipRecorderServer::expect_picture() {
	MutexLock lock(mutex);
	clip.expected_picture_count++;
}

void ClipRecorderServer::add_picture(const ClipPicture &p_picture) {
	_add_picture(_get_clip_id(), p_picture);
}

void ClipRecorderServer::fail_picture(Error p_error) {
	_fail_picture(_get_clip_id(), p_error);
}

void ClipRecorderServer::_look_for_pictures(bool &r_expected, bool &r_arrived) const {
	MutexLock lock(mutex);
	r_expected = clip.expected_picture_count > 0;
	r_arrived = clip.picture_count > 0;
}

// The clip has stopped. Ends it when all its pictures have arrived. They come with the next frames.
void ClipRecorderServer::_wait_for_last_pictures() {
	if (clip.ending) {
		return;
	}
	bool is_expecting;
	bool has_picture;
	_look_for_pictures(is_expecting, has_picture);
	if (!is_expecting && !is_view_busy && (has_picture || !view.is_valid())) {
		_end_pictures();
	} else if (Time::get_singleton()->get_ticks_usec() - clip.start_usec >= clip.length_usec + MAX_PICTURE_WAIT_USEC) {
		_fetch_last_pictures(); // No frame is drawn, as in a minimized window.
	} else if (!is_expecting && !is_view_busy) {
		_request_picture(clip.length_usec); // Stopped before the first one.
	}
}

// Gets the last pictures now, without another frame of the game.
void ClipRecorderServer::_fetch_last_pictures() {
	if (view.is_valid()) {
		bool is_expecting;
		bool has_picture;
		_look_for_pictures(is_expecting, has_picture);
		RenderingServer *rs = RenderingServer::get_singleton();
		if (is_expecting) {
			if (has_rendering_device()) {
				rs->texture_2d_get(rs->viewport_get_texture(view)); // Waits for the graphics card, so those asked for before arrive too.
			}
		} else if (!has_picture && _update_view()) {
			_update_view_colors();
			rs->draw(false, 0.0);
			ClipPicture picture;
			picture.image = rs->texture_2d_get(rs->viewport_get_texture(view));
			picture.time_usec = clip.length_usec;
			expect_picture();
			_add_picture(clip.id, picture);
		}
	}
	_end_pictures();
}

// The writer thread writes what waits, then it closes the file.
void ClipRecorderServer::_end_pictures() {
	_free_view();
	{
		MutexLock lock(mutex);
		clip.expected_picture_count = 0;
		clip.ending = true;
	}
	writer_wakeup.notify_one();
}

// The recorded viewport leaves the tree, so no further frame can show it.
void ClipRecorderServer::_viewport_exiting() {
	stop_recording();
	if (clip.state == STATE_SAVING && !clip.ending) {
		const Viewport *viewport = ObjectDB::get_instance<Viewport>(clip.viewport);
		if (viewport) {
			// Its children are gone already. If it is not drawn again, it still holds its last picture.
			RenderingServer::get_singleton()->viewport_set_active(viewport->get_viewport_rid(), false);
		}
		_fetch_last_pictures();
	}
}

// With 0 the clip has no sound, and the audio thread is left alone.
void ClipRecorderServer::_start_sound(int p_mix_rate) {
	sound.written_count.set(0);
	sound.read_count.set(0);
	sound.start_usec = clip.start_usec;
	sound.next_frame = 0;
	sound.in_step_usec = 0;
	sound.rate_rest = 0;
	sound.driver_mix_rate = p_mix_rate;
	sound.has_started = false;
	sound.last_frame = AudioFrame(0, 0);
	sound.mix_rate = p_mix_rate;
	if (p_mix_rate == 0) {
		return;
	}
	sound.blocks.resize(MAX_WAITING_SOUND_BLOCKS);
	if (AudioServer::get_singleton()) {
		AudioServer::get_singleton()->set_mixed_callback(_sound_mixed, this);
	}
}

// The writer thread may still read what has arrived.
void ClipRecorderServer::_stop_sound() {
	if (!sound.blocks.is_empty() && AudioServer::get_singleton()) {
		AudioServer::get_singleton()->set_mixed_callback(nullptr, nullptr);
	}
}

// On the audio thread: no lock, no memory, no output.
void ClipRecorderServer::_sound_mixed(void *p_server, const AudioFrame *p_frames, int p_frame_count) {
	ClipRecorderServer *server = static_cast<ClipRecorderServer *>(p_server);
	const uint64_t time_usec = Time::get_singleton()->get_ticks_usec() - server->sound.start_usec;
	server->add_sound(p_frames, p_frame_count, time_usec, int(AudioServer::get_singleton()->get_mix_rate()));
}

void ClipRecorderServer::add_sound(const AudioFrame *p_frames, int p_frame_count, uint64_t p_time_usec, int p_mix_rate) {
	ClipSound &ring = sound;
	if (p_mix_rate <= 0) {
		return;
	}
	if (p_mix_rate != ring.driver_mix_rate) {
		ring.driver_mix_rate = p_mix_rate;
		ring.rate_rest = 0;
	}

	// A driver mixes several blocks at once and then waits, so they follow each other. Only if they leave the clock behind
	// (a driver that slept) or stay ahead of it, the clock decides.
	const uint64_t now_frame = ring.usec_to_frames(p_time_usec);
	const uint64_t max_shift = ring.usec_to_frames(MAX_SOUND_SHIFT_USEC);
	if (!ring.has_started || now_frame > ring.next_frame + max_shift) {
		ring.next_frame = now_frame;
		ring.has_started = true;
	}
	if (ring.next_frame <= now_frame + max_shift) {
		ring.in_step_usec = p_time_usec;
	} else if (p_time_usec - ring.in_step_usec > MAX_SOUND_AHEAD_USEC) {
		return;
	}

	for (int from = 0; from < p_frame_count; from += SOUND_BLOCK_FRAMES) {
		const int frame_count = MIN(p_frame_count - from, SOUND_BLOCK_FRAMES);
		const uint64_t scaled_count = uint64_t(frame_count) * ring.mix_rate + ring.rate_rest;
		const int clip_frame_count = int(scaled_count / p_mix_rate);
		ring.rate_rest = scaled_count % p_mix_rate;
		if (ring.get_waiting_count() < MAX_WAITING_SOUND_BLOCKS) {
			const uint32_t written_count = ring.written_count.get();
			SoundBlock &block = ring.blocks[written_count % MAX_WAITING_SOUND_BLOCKS];
			block.first_frame = ring.next_frame;
			block.frame_count = frame_count;
			block.clip_frame_count = clip_frame_count;
			memcpy(block.frames, p_frames + from, frame_count * sizeof(AudioFrame));
			ring.written_count.set(written_count + 1);
		} // Else the writer is too slow, and this part stays silent.
		ring.next_frame += clip_frame_count;
	}

	// Usually a picture takes the sound along. Without the lock the writer may miss this, then the next block wakes it.
	if (ring.get_waiting_count() >= MAX_WAITING_SOUND_BLOCKS / 4) {
		writer_wakeup.notify_one();
	}
}

Error ClipRecorderServer::_write_silence(uint64_t p_end_frame) {
	static constexpr AudioFrame silence[SOUND_BLOCK_FRAMES] = {};
	while (clip.audio_frame_count < p_end_frame) {
		const int frame_count = int(MIN(p_end_frame - clip.audio_frame_count, uint64_t(SOUND_BLOCK_FRAMES)));
		const Error error = writer->add_audio(silence, frame_count);
		if (error != OK) {
			return error;
		}
		clip.audio_frame_count += frame_count;
	}
	return OK;
}

// Writes the rest of a block, up to `p_end_frame`. Changes its rate if the driver has another one than the clip.
Error ClipRecorderServer::_write_block(const SoundBlock &p_block, uint64_t p_end_frame) {
	int from = int(clip.audio_frame_count - p_block.first_frame);
	const int end = int(p_end_frame - p_block.first_frame);
	clip.audio_frame_count = p_end_frame;
	if (p_block.clip_frame_count == p_block.frame_count) {
		return writer->add_audio(p_block.frames + from, end - from);
	}
	AudioFrame changed[SOUND_BLOCK_FRAMES];
	while (from < end) {
		const int count = MIN(end - from, SOUND_BLOCK_FRAMES);
		for (int i = 0; i < count; i++) {
			// The last new frame is the last one of the block, so the blocks join without a click.
			const double position = double(from + i + 1) * p_block.frame_count / p_block.clip_frame_count - 1.0;
			const int left = int(Math::floor(position));
			const AudioFrame &left_frame = left < 0 ? sound.last_frame : p_block.frames[left];
			const AudioFrame &right_frame = p_block.frames[MIN(left + 1, p_block.frame_count - 1)];
			changed[i] = left_frame + (right_frame - left_frame) * float(position - left);
		}
		const Error error = writer->add_audio(changed, count);
		if (error != OK) {
			return error;
		}
		from += count;
	}
	return OK;
}

// Writes the sound that has arrived, but nothing from `p_end_frame` on. Then fills up with silence to `p_filled_frame`.
Error ClipRecorderServer::_write_sound(uint64_t p_filled_frame, uint64_t p_end_frame) {
	const uint32_t written_count = sound.written_count.get();
	for (uint32_t i = sound.read_count.get(); i != written_count; i++) {
		const SoundBlock &block = sound.blocks[i % MAX_WAITING_SOUND_BLOCKS];
		Error error = _write_silence(MIN(block.first_frame, p_end_frame));
		const uint64_t end_frame = MIN(block.first_frame + block.clip_frame_count, p_end_frame);
		if (error == OK && clip.audio_frame_count < end_frame) {
			error = _write_block(block, end_frame);
		}
		if (error != OK) {
			return error;
		}
		sound.last_frame = block.frames[block.frame_count - 1];
		sound.read_count.set(i + 1);
	}
	return _write_silence(p_filled_frame);
}

// Under the lock.
bool ClipRecorderServer::_has_work() const {
	return clip.waiting_count > 0 || clip.ending || clip.picture_error != OK || sound.get_waiting_count() >= MAX_WAITING_SOUND_BLOCKS / 4;
}

void ClipRecorderServer::_writer_thread_func(void *p_server) {
	static_cast<ClipRecorderServer *>(p_server)->_write_clip();
}

// Waits for the next picture and writes it, with the sound up to it. Returns `false` when nothing more comes.
bool ClipRecorderServer::_write_next(Error &r_error) {
	ClipPicture picture;
	uint64_t end_frame = UINT64_MAX;
	{
		MutexLock lock(mutex);
		while (!_has_work()) {
			writer_wakeup.wait(lock);
		}
		if (clip.canceled) {
			return false;
		}
		if (clip.picture_error != OK) {
			r_error = clip.picture_error;
			return false;
		}
		if (clip.waiting_count == 0 && clip.ending) {
			return false;
		}
		if (clip.state == STATE_SAVING) {
			end_frame = sound.usec_to_frames(clip.length_usec);
		}
		if (clip.waiting_count > 0) {
			SWAP(picture, clip.waiting_pictures[clip.first_waiting]);
			clip.first_waiting = (clip.first_waiting + 1) % MAX_WAITING_PICTURES;
			clip.waiting_count--;
			clip.last_taken_usec = picture.time_usec;
		}
	}

	// Sound from before the picture is here by now, or it does not come: a driver may sleep. The writer needs it, because it
	// stores both in the order of their times.
	const uint64_t filled_usec = picture.time_usec - MIN(picture.time_usec, MAX_SOUND_SHIFT_USEC);
	r_error = _write_sound(MIN(sound.usec_to_frames(filled_usec), end_frame), end_frame);
	if (r_error == OK && picture.image.is_valid()) {
		r_error = writer->add_picture(picture);
	}
	return r_error == OK;
}

void ClipRecorderServer::_write_clip() {
	Error error = OK;
	while (_write_next(error)) {
	}
	_close_clip(error);
}

void ClipRecorderServer::_close_clip(Error p_error) {
	Error error = p_error;
	bool canceled;
	uint64_t length_usec;
	{
		MutexLock lock(mutex);
		canceled = clip.canceled;
		length_usec = clip.length_usec;
	}
	if (canceled) {
		writer->cancel();
		error = ERR_SKIP;
	} else if (error == OK) {
		const uint64_t end_frame = sound.usec_to_frames(length_usec);
		error = _write_sound(end_frame, end_frame);
		if (error == OK) {
			error = writer->close(length_usec);
		}
	} else {
		writer->cancel(); // Its own errors have removed the file already, that of a picture has not.
	}

	MutexLock lock(mutex);
	clip.error = error;
	clip.written = true;
}

// Without threads, the game writes one picture per frame.
void ClipRecorderServer::_write_between_frames() {
#ifndef THREADS_ENABLED
	Error error = OK;
	if (writer && !clip.written && _has_work() && !_write_next(error)) {
		_close_clip(error);
	}
#endif
}

// Waits until everything is written.
void ClipRecorderServer::_free_writer() {
#ifdef THREADS_ENABLED
	writer_thread.wait_to_finish();
#else
	if (!clip.written) {
		_write_clip();
	}
#endif
	memdelete(writer);
	writer = nullptr;
	sound.blocks.reset();
}

// Waits for the writer, then tells how it went.
void ClipRecorderServer::_finish_clip() {
	_stop_sound();
	if (clip.uses_platform) {
		clip.error = platform_recorder->finish();
	} else {
		_free_writer();
	}
	if (clip.state == STATE_RECORDING) {
		clip.length_usec = _get_running_usec(); // An error ended it.
	}
	_free_view();

	// A new clip may start in the signals.
	const String path = clip.path;
	const Error error = clip.error;
	Error picture_error;
	{
		MutexLock lock(mutex); // A picture may still come.
		picture_error = clip.picture_error;
	}
	if (error != OK && error == picture_error) {
		ERR_PRINT(vformat("ClipRecorderServer: Cannot read a picture from the graphics card (%s). The clip \"%s\" was removed.", error_names[error], path));
	} else if (error != OK) {
		ERR_PRINT(vformat("ClipRecorderServer: Cannot write \"%s\" (%s). The clip was removed.", path, error_names[error]));
	} else if (clip.dropped_picture_count > 0) {
		WARN_PRINT(vformat("ClipRecorderServer: %d of %d pictures were left out, because writing was too slow or because they arrived after a newer one was written. If it happens often, use a smaller max_height.", clip.dropped_picture_count, clip.picture_count));
	}
	_set_state(STATE_IDLE);
	if (error != OK) {
		emit_signal(SNAME("recording_failed"), path, error);
	} else {
		emit_signal(SNAME("recording_saved"), path);
	}
}

void ClipRecorderServer::_reset_clip(const String &p_path, int p_frames_per_second, double p_max_length) {
	MutexLock lock(mutex);
	const uint32_t id = clip.id + 1;
	clip = ClipRecording();
	clip.id = id;
	clip.path = p_path;
	clip.start_usec = Time::get_singleton()->get_ticks_usec();
	clip.max_length_usec = uint64_t(p_max_length * 1000000.0);
	clip.picture_interval_usec = 1000000 / MAX(p_frames_per_second, 1);
}

Error ClipRecorderServer::_start_platform_clip(const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length, SceneTree *p_tree) {
	make_clip_folder(p_path);
	const Error error = platform_recorder->start(p_path, p_settings, p_frames_per_second, p_max_length);
	ERR_FAIL_COND_V_MSG(error == ERR_UNAVAILABLE, error, "Cannot record a clip: the recorder of the platform did not start.");
	ERR_FAIL_COND_V_MSG(error != OK, ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\" (%s).", p_path, error_names[error]));

	_reset_clip(p_path, p_frames_per_second, p_max_length);
	clip.uses_platform = true;
	_watch_tree(p_tree);
	_set_state(STATE_RECORDING);
	return OK;
}

Error ClipRecorderServer::start_clip(ClipWriter *p_writer, const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length, Viewport *p_viewport) {
	ERR_FAIL_NULL_V(p_writer, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(clip.state != STATE_IDLE, ERR_BUSY);

	make_clip_folder(p_path);
	const Error error = p_writer->open(p_path, p_settings);
	if (error != OK) {
		memdelete(p_writer);
		ERR_FAIL_V_MSG(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\" (%s).", p_path, error_names[error]));
	}

	_reset_clip(p_path, p_frames_per_second, p_max_length);
	clip.size = p_settings.size;
	if (p_viewport) {
		_create_view(p_viewport);
		_watch_tree(p_viewport->get_tree());
	}
	writer = p_writer;
	_start_sound(p_settings.mix_rate);
	writer_thread.start(_writer_thread_func, this);
	_set_state(STATE_RECORDING);
	return OK;
}

Error ClipRecorderServer::start_recording(Viewport *p_viewport, const Ref<ClipRecordingOptions> &p_options, const String &p_path) {
	ERR_FAIL_COND_V_MSG(clip.state == STATE_RECORDING, ERR_BUSY, "A recording is running already. Call stop_recording() first.");
	ERR_FAIL_COND_V_MSG(clip.state == STATE_SAVING, ERR_BUSY, "The last recording is still being saved. Wait for recording_saved or recording_failed.");

	const Ref<ClipRecordingOptions> options = p_options.is_valid() ? p_options : ClipRecordingOptions::create_from_project_settings();
	const ClipRecordingOptions::Format format = p_path.is_empty() ? options->get_format() : find_clip_format(p_path);
	ERR_FAIL_COND_V_MSG(format == ClipRecordingOptions::FORMAT_MAX, ERR_FILE_UNRECOGNIZED, vformat("Cannot record \"%s\". Use .webm or .gif.", p_path));
	ERR_FAIL_COND_V_MSG(!is_format_supported(format), ERR_UNAVAILABLE, vformat("Cannot record a .%s file: this build or platform has no writer for it.", CLIP_EXTENSIONS[format]));
	ERR_FAIL_COND_V_MSG(!Engine::get_singleton()->get_write_movie_path().is_empty(), ERR_UNAVAILABLE, "Cannot record a clip while Movie Maker writes a movie.");

	Viewport *viewport = p_viewport;
	if (!viewport && SceneTree::get_singleton()) {
		viewport = SceneTree::get_singleton()->get_root();
	}
	ERR_FAIL_COND_V_MSG(!viewport || !viewport->is_inside_tree(), ERR_UNAVAILABLE, "Cannot record a viewport that is not in the scene tree.");
	ERR_FAIL_COND_V_MSG(DisplayServer::get_singleton()->get_name() == "headless", ERR_UNAVAILABLE, "Cannot record a clip: the headless display server renders no picture.");

	const bool uses_platform = _uses_platform(format);
	Window *main_window = viewport->get_tree()->get_root();
	ERR_FAIL_COND_V_MSG(uses_platform && viewport != main_window, ERR_UNAVAILABLE, "Cannot record a SubViewport as WebM on this platform: its recorder takes the whole game. Record the main window, or use .gif.");

	ClipWriter::Settings settings;
	settings.size = uses_platform ? main_window->get_size() : get_clip_size(get_clip_source_size(viewport), format, options->get_max_height());
	ERR_FAIL_COND_V_MSG(!uses_platform && settings.size == Size2i(), ERR_UNAVAILABLE, "Cannot record a viewport without a size, such as that of a minimized window.");
	settings.quality = options->get_quality();
	settings.mix_rate = get_sound_mix_rate(format, options->is_record_audio());
	const int frames_per_second = get_clip_frames_per_second(format, options->get_frames_per_second());
	String path = p_path.is_empty() ? make_recording_path(format) : p_path;
	if (uses_platform) {
		const String extension = _get_extension(format);
		if (path.get_extension().to_lower() != extension) {
			path = path.get_basename() + "." + extension;
		}
		return _start_platform_clip(path, settings, frames_per_second, options->get_max_length(), viewport->get_tree());
	}
	return start_clip(ClipWriter::create(ClipWriter::Format(format)), path, settings, frames_per_second, options->get_max_length(), viewport);
}

void ClipRecorderServer::stop_recording() {
	if (clip.state != STATE_RECORDING) {
		return;
	}
	_stop_sound();
	{
		MutexLock lock(mutex);
		clip.length_usec = _get_running_usec();
		clip.state = STATE_SAVING; // From here on only expected pictures count.
	}
	if (clip.uses_platform) {
		platform_recorder->stop();
	}
	_wait_for_last_pictures();
	_set_state(STATE_SAVING);
}

void ClipRecorderServer::cancel_recording() {
	if (clip.state == STATE_IDLE) {
		return;
	}
	_free_view();
	_stop_sound();
	{
		MutexLock lock(mutex);
		if (clip.state == STATE_RECORDING) {
			clip.length_usec = _get_running_usec();
		}
		clip.ending = true;
		clip.canceled = true;
	}
	writer_wakeup.notify_one();
	if (clip.uses_platform) {
		platform_recorder->cancel();
	} else {
		_free_writer();
		if (clip.error == OK) {
			DirAccess::remove_absolute(clip.path); // It was saved a moment ago.
		}
	}
	_set_state(STATE_IDLE);
}

void ClipRecorderServer::process() {
	if (clip.state == STATE_IDLE) {
		return;
	}
	_write_between_frames();
	bool written;
	{
		MutexLock lock(mutex);
		written = clip.written;
	}
	if (clip.uses_platform) {
		if (clip.state == STATE_RECORDING && (platform_recorder->is_done() || _get_running_usec() >= clip.max_length_usec)) {
			stop_recording(); // Also if the recorder ended the clip by itself, so every clip is in the state of saving once.
		}
		written = clip.uses_platform && clip.state == STATE_SAVING && platform_recorder->is_done();
	}
	if (written) {
		_finish_clip();
	} else if (clip.state == STATE_SAVING) {
		_wait_for_last_pictures();
	} else if (clip.state == STATE_RECORDING) {
		const uint64_t time_usec = _get_running_usec();
		if (time_usec >= clip.max_length_usec) {
			stop_recording();
		} else if (view.is_valid()) {
			_request_picture(time_usec);
		}
	}
}

void ClipRecorderServer::finish() {
	stop_recording();
	if (clip.state == STATE_SAVING) {
		if (!clip.ending) {
			_fetch_last_pictures();
		}
		_finish_clip();
	}
}

ClipRecorderServer::State ClipRecorderServer::get_state() const {
	return clip.state;
}

bool ClipRecorderServer::is_recording() const {
	return clip.state == STATE_RECORDING;
}

double ClipRecorderServer::get_recording_length() const {
	return (is_recording() ? _get_running_usec() : clip.length_usec) / 1000000.0;
}

int ClipRecorderServer::get_dropped_frame_count() const {
	MutexLock lock(mutex);
	return clip.dropped_picture_count;
}

bool ClipRecorderServer::is_format_supported(ClipRecordingOptions::Format p_format) const {
	if (int(p_format) < 0 || p_format >= ClipRecordingOptions::FORMAT_MAX) {
		return false;
	}
	return _uses_platform(p_format) ? !platform_recorder->get_extension().is_empty() : ClipWriter::has_format(ClipWriter::Format(p_format));
}

String ClipRecorderServer::make_recording_path(ClipRecordingOptions::Format p_format) const {
	ERR_FAIL_INDEX_V_MSG(int(p_format), int(ClipRecordingOptions::FORMAT_MAX), String(), "The format of a clip must be FORMAT_WEBM or FORMAT_GIF.");
	const String pattern = GLOBAL_GET("display/clips/file_name");
	return ScreenshotServer::make_file_path(pattern.strip_edges().is_empty() ? String("Clip") : pattern, _get_extension(p_format));
}

void ClipRecorderServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("start_recording", "viewport", "options", "path"), &ClipRecorderServer::start_recording, DEFVAL(Variant()), DEFVAL(Ref<ClipRecordingOptions>()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("stop_recording"), &ClipRecorderServer::stop_recording);
	ClassDB::bind_method(D_METHOD("cancel_recording"), &ClipRecorderServer::cancel_recording);
	ClassDB::bind_method(D_METHOD("get_state"), &ClipRecorderServer::get_state);
	ClassDB::bind_method(D_METHOD("is_recording"), &ClipRecorderServer::is_recording);
	ClassDB::bind_method(D_METHOD("get_recording_length"), &ClipRecorderServer::get_recording_length);
	ClassDB::bind_method(D_METHOD("get_dropped_frame_count"), &ClipRecorderServer::get_dropped_frame_count);
	ClassDB::bind_method(D_METHOD("is_format_supported", "format"), &ClipRecorderServer::is_format_supported);
	ClassDB::bind_method(D_METHOD("make_recording_path", "format"), &ClipRecorderServer::make_recording_path);

	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "state", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "ClipRecorderServer.State")));
	ADD_SIGNAL(MethodInfo("recording_saved", PropertyInfo(Variant::STRING, "path")));
	ADD_SIGNAL(MethodInfo("recording_failed", PropertyInfo(Variant::STRING, "path"), PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error")));

	BIND_ENUM_CONSTANT(STATE_IDLE);
	BIND_ENUM_CONSTANT(STATE_RECORDING);
	BIND_ENUM_CONSTANT(STATE_SAVING);
	BIND_ENUM_CONSTANT(STATE_MAX);
}

ClipRecorderServer::ClipRecorderServer() {
	if (!singleton) {
		singleton = this;
	}
	if (create_platform_recorder) {
		platform_recorder = create_platform_recorder();
	}
}

ClipRecorderServer::~ClipRecorderServer() {
	finish();
	if (platform_recorder) {
		memdelete(platform_recorder);
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}
