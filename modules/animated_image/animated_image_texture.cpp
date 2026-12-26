/**************************************************************************/
/*  animated_image_texture.cpp                                            */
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

#include "animated_image_texture.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "servers/rendering/rendering_server.h"

// Draws the smaller versions of the picture anew, or takes them away.
static void apply_mipmaps(const Ref<Image> &p_picture, bool p_mipmaps) {
	if (p_mipmaps) {
		p_picture->generate_mipmaps();
	} else {
		p_picture->clear_mipmaps();
	}
}

// Brings the next canvas to this frame. Needs the lock or runs in the task, and prints nothing.
Error AnimatedImageTexture::_read_frame(int p_frame) const {
	if (next_cursor.frame == p_frame) {
		return OK;
	}
	if (p_frame < next_cursor.frame) {
		next_cursor.frame = -1;
	}
	while (next_cursor.frame < p_frame) {
		const int32_t next_frame = next_cursor.frame + 1;
		const Error error = animated_image->read_next_frame(next_cursor);
		if (error != OK) {
			return error;
		}
		if (next_cursor.frame != next_frame) {
			return ERR_INVALID_DATA; // The image got other data in the meantime.
		}
	}
	apply_mipmaps(next_cursor.canvas, mipmaps);
	return OK;
}

// Makes this frame the shown canvas. Without an image there is none. Needs the lock, no task may run, and prints nothing.
Error AnimatedImageTexture::_read_canvas(int p_frame) const {
	if (animated_image.is_null() || animated_image->get_frame_count() == 0) {
		return OK;
	}
	const Error error = _read_frame(p_frame);
	if (error != OK) {
		return error;
	}
	// The pixels are shared until the next frame is drawn, so there are never more than two canvases.
	canvas.instantiate();
	canvas->copy_internals_from(next_cursor.canvas);
	return OK;
}

// Without a picture it is one transparent pixel, so that nothing is seen.
RID AnimatedImageTexture::_create_texture(Error &r_error) const {
	if (canvas.is_null()) {
		r_error = _read_canvas(current_frame);
	}
	return RenderingServer::get_singleton()->texture_2d_create(canvas.is_valid() ? canvas : Image::create_empty(1, 1, false, Image::FORMAT_RGBA8));
}

// The task of the worker thread.
void AnimatedImageTexture::_read_ahead(int p_frame) {
	read_error = _read_frame(p_frame);
}

// After it `next_cursor` can be used. Needs the lock.
void AnimatedImageTexture::_wait_for_task() {
	if (read_task == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	// A thread of the pool must not wait for an older task, it can only look again.
	while (WorkerThreadPool::get_singleton()->wait_for_task_completion(read_task) == ERR_BUSY) {
		OS::get_singleton()->delay_usec(100);
	}
	read_task = WorkerThreadPool::INVALID_TASK_ID;
}

// Never waits: if the frame is not there yet, a task reads it. Also true if it cannot be read, see `read_error`.
bool AnimatedImageTexture::_is_frame_ready(int p_frame) {
	MutexLock lock(mutex);
	if (read_task == WorkerThreadPool::INVALID_TASK_ID) {
		if (canvas.is_null()) {
			return true; // Not even the shown frame could be read.
		}
		if (next_cursor.frame == p_frame || read_error != OK) {
			return true;
		}
		// Without threads, as on the web, this reads the frame at once.
		read_task = WorkerThreadPool::get_singleton()->add_template_task(this, &AnimatedImageTexture::_read_ahead, p_frame, true, "AnimatedImageTexture");
	}
	if (!WorkerThreadPool::get_singleton()->is_task_completed(read_task)) {
		return false;
	}
	_wait_for_task();
	return true;
}

// If the frame cannot be read, it prints an error and the old one stays.
bool AnimatedImageTexture::_show_frame(int p_frame) {
	Error error = OK;
	{
		MutexLock lock(mutex);
		_wait_for_task();
		if (p_frame != current_frame || canvas.is_null()) {
			error = _read_canvas(p_frame);
			if (error == OK) {
				current_frame = p_frame;
				if (texture.is_valid()) {
					RenderingServer::get_singleton()->texture_2d_update(texture, canvas);
				}
			}
		}
		read_error = OK;
	}
	ERR_FAIL_COND_V_MSG(error != OK, false, vformat("AnimatedImageTexture: frame %d cannot be read.", p_frame));
	return true;
}

void AnimatedImageTexture::_start_clock() {
	const TimeServer *server = TimeServer::get_singleton();
	if (used_clock.is_empty() || !server->has_clock(used_clock)) {
		used_clock = clock;
		if (!server->has_clock(clock)) {
			WARN_PRINT(vformat("AnimatedImageTexture: no clock named \"%s\". The clock \"game\" is used.", clock));
			used_clock = SNAME("game");
		}
	}
	clock_time = server->clock_get_time(used_clock);
}

// Looks at the clock in every game frame, but only while the frames go on.
void AnimatedImageTexture::_update_processing() {
	if (!used) {
		return;
	}
	if (!Thread::is_main_thread()) {
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &AnimatedImageTexture::_update_processing));
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (tree == nullptr || TimeServer::get_singleton() == nullptr) {
		return;
	}

	const Callable process_frame = callable_mp(this, &AnimatedImageTexture::_process_frame);
	const bool processing = tree->is_connected(SNAME("process_frame"), process_frame);
	if (is_playing() && !processing) {
		_start_clock();
		tree->connect(SNAME("process_frame"), process_frame);
	} else if (!is_playing() && processing) {
		tree->disconnect(SNAME("process_frame"), process_frame);
	}
}

// Whether the animation ends after the shown frame.
bool AnimatedImageTexture::_is_last_frame() const {
	if (current_frame + 1 < animated_image->get_frame_count() || loop_mode == LOOP_FOREVER) {
		return false;
	}
	const uint32_t plays = loop_mode == LOOP_ONCE ? 1 : uint32_t(animated_image->get_loop_count());
	return plays > 0 && plays_done + 1 >= plays;
}

void AnimatedImageTexture::_process_frame() {
	const TimeServer *server = TimeServer::get_singleton();
	if (server == nullptr || !is_playing()) {
		return;
	}
	const bool last_frame = _is_last_frame();
	const int next_frame = (current_frame + 1) % animated_image->get_frame_count();
	const bool ready = last_frame || _is_frame_ready(next_frame);
	if (used_clock.is_empty() || !server->has_clock(used_clock)) {
		_start_clock(); // Another clock, or the old one was removed.
		return;
	}

	const double now = server->clock_get_time(used_clock);
	const double step = (now - clock_time) * speed_scale;
	clock_time = now;
	if (!(step > 0.0)) {
		return; // The clock stands still or was set back.
	}
	time_in_frame += step;
	const double duration = animated_image->get_frame_duration(current_frame);
	if (time_in_frame < duration || !ready) {
		return; // A frame that is not ready yet comes later, the game does not wait for it.
	}

	if (last_frame) {
		const Ref<AnimatedImageTexture> self(this); // The signal can drop the last reference.
		plays_done++;
		ended = true;
		_update_processing();
		emit_signal(SNAME("finished"));
		return;
	}
	if (read_error != OK) {
		ended = true; // One error, not one per game frame.
		_update_processing();
		ERR_FAIL_MSG(vformat("AnimatedImageTexture: frame %d cannot be read.", next_frame));
	}
	if (!_show_frame(next_frame)) {
		ended = true;
		_update_processing();
		return;
	}
	if (next_frame == 0) {
		plays_done++;
	}
	// At most one new frame per game frame. The time left counts for it, but a slow device never has to catch up.
	time_in_frame = MIN(time_in_frame - duration, double(animated_image->get_frame_duration(next_frame)));
	if (!_is_last_frame()) {
		_is_frame_ready((next_frame + 1) % animated_image->get_frame_count()); // Starts to read the one after it.
	}
}

// Another image, or other data in the same one.
void AnimatedImageTexture::_image_changed() {
	Error error = OK;
	{
		MutexLock lock(mutex);
		_wait_for_task();
		next_cursor = AnimatedImage::Cursor();
		read_error = OK;
		canvas.unref();
		current_frame = 0;
		time_in_frame = 0.0;
		plays_done = 0;
		ended = false;
		if (texture.is_valid()) {
			const RID new_texture = _create_texture(error);
			RenderingServer::get_singleton()->texture_replace(texture, new_texture);
		}
	}
	if (error != OK) {
		ERR_PRINT("AnimatedImageTexture: frame 0 cannot be read.");
	}
	_update_processing();
	emit_changed();
}

Ref<AnimatedImageTexture> AnimatedImageTexture::create_from_animated_image(const Ref<AnimatedImage> &p_animated_image) {
	ERR_FAIL_COND_V_MSG(p_animated_image.is_null() || p_animated_image->get_frame_count() == 0, Ref<AnimatedImageTexture>(), "AnimatedImageTexture: the animated image is null or empty.");

	Ref<AnimatedImageTexture> animated_texture;
	animated_texture.instantiate();
	animated_texture->set_animated_image(p_animated_image);
	return animated_texture;
}

void AnimatedImageTexture::set_animated_image(const Ref<AnimatedImage> &p_animated_image) {
	const Callable image_changed = callable_mp(this, &AnimatedImageTexture::_image_changed);
	if (animated_image.is_valid()) {
		animated_image->disconnect_changed(image_changed);
	}
	{
		MutexLock lock(mutex);
		_wait_for_task();
		animated_image = p_animated_image;
	}
	if (animated_image.is_valid()) {
		animated_image->connect_changed(image_changed);
	}
	_image_changed();
}

Ref<AnimatedImage> AnimatedImageTexture::get_animated_image() const {
	return animated_image;
}

void AnimatedImageTexture::set_clock(const StringName &p_clock) {
	clock = p_clock;
	used_clock = StringName();
}

StringName AnimatedImageTexture::get_clock() const {
	return clock;
}

void AnimatedImageTexture::set_current_frame(int p_frame) {
	const int frame_count = animated_image.is_valid() ? animated_image->get_frame_count() : 0;
	if (frame_count == 0 && p_frame == 0) {
		return; // It is 0 already.
	}
	ERR_FAIL_INDEX_MSG(p_frame, frame_count, vformat("AnimatedImageTexture: there is no frame %d, the image has %d frames.", p_frame, frame_count));
	if (_show_frame(p_frame)) {
		time_in_frame = 0.0;
	}
}

int AnimatedImageTexture::get_current_frame() const {
	return current_frame;
}

void AnimatedImageTexture::set_loop_mode(LoopMode p_loop_mode) {
	ERR_FAIL_INDEX(int(p_loop_mode), int(LOOP_MODE_MAX));
	loop_mode = p_loop_mode;
}

AnimatedImageTexture::LoopMode AnimatedImageTexture::get_loop_mode() const {
	return LoopMode(loop_mode);
}

void AnimatedImageTexture::set_mipmaps(bool p_mipmaps) {
	if (mipmaps == p_mipmaps) {
		return;
	}
	MutexLock lock(mutex);
	_wait_for_task();
	mipmaps = p_mipmaps;
	if (canvas.is_null()) {
		return; // Nothing was read yet.
	}

	apply_mipmaps(next_cursor.canvas, mipmaps);
	const Ref<Image> old_canvas = canvas;
	canvas.instantiate();
	canvas->copy_internals_from(old_canvas);
	apply_mipmaps(canvas, mipmaps);
	if (texture.is_valid()) {
		RenderingServer::get_singleton()->texture_replace(texture, RenderingServer::get_singleton()->texture_2d_create(canvas));
	}
}

bool AnimatedImageTexture::has_mipmaps() const {
	return mipmaps;
}

void AnimatedImageTexture::set_paused(bool p_paused) {
	paused = p_paused;
	_update_processing();
}

bool AnimatedImageTexture::is_paused() const {
	return paused;
}

void AnimatedImageTexture::set_speed_scale(float p_speed_scale) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_speed_scale) || p_speed_scale < 0.0f, "AnimatedImageTexture: the speed scale must be 0 or more.");
	speed_scale = p_speed_scale;
}

float AnimatedImageTexture::get_speed_scale() const {
	return speed_scale;
}

bool AnimatedImageTexture::is_playing() const {
	return used && !paused && !ended && animated_image.is_valid() && animated_image->get_frame_count() > 1;
}

void AnimatedImageTexture::restart() {
	if (animated_image.is_null() || animated_image->get_frame_count() == 0 || !_show_frame(0)) {
		return;
	}
	time_in_frame = 0.0;
	plays_done = 0;
	ended = false;
	_update_processing();
}

void AnimatedImageTexture::wait_for_next_frame() {
	MutexLock lock(mutex);
	_wait_for_task();
}

int AnimatedImageTexture::get_width() const {
	return animated_image.is_valid() ? animated_image->get_size().x : 0;
}

int AnimatedImageTexture::get_height() const {
	return animated_image.is_valid() ? animated_image->get_size().y : 0;
}

// The first call starts the animation.
RID AnimatedImageTexture::get_rid() const {
	Error error = OK;
	bool first_use = false;
	RID rid;
	{
		MutexLock lock(mutex);
		if (texture.is_null()) {
			texture = _create_texture(error);
		}
		first_use = !used;
		used = true;
		rid = texture;
	}
	if (error != OK) {
		ERR_PRINT(vformat("AnimatedImageTexture: frame %d cannot be read.", current_frame));
	}
	if (first_use) {
		const_cast<AnimatedImageTexture *>(this)->_update_processing();
	}
	return rid;
}

Image::Format AnimatedImageTexture::get_format() const {
	return get_width() > 0 ? Image::FORMAT_RGBA8 : Image::FORMAT_MAX; // Without an image there is no format, as in Texture2D.
}

int AnimatedImageTexture::get_mipmap_count() const {
	return mipmaps && get_width() > 0 ? Image::get_image_required_mipmaps(get_width(), get_height(), Image::FORMAT_RGBA8) : 0;
}

bool AnimatedImageTexture::has_alpha() const {
	return true; // Every frame is RGBA8.
}

// Looks at the shown frame. A frame that cannot be read is transparent. Drawing it prints the error, so this does not.
bool AnimatedImageTexture::is_pixel_opaque(int p_x, int p_y) const {
	MutexLock lock(mutex);
	if (canvas.is_null() && _read_canvas(current_frame) != OK) {
		return false;
	}
	if (canvas.is_null() || p_x < 0 || p_y < 0 || p_x >= canvas->get_width() || p_y >= canvas->get_height()) {
		return false;
	}
	return canvas->get_pixel(p_x, p_y).a > 0.1f; // The same limit as in ImageTexture.
}

Ref<Image> AnimatedImageTexture::get_image() const {
	Error error = OK;
	Ref<Image> picture;
	{
		MutexLock lock(mutex);
		if (canvas.is_null()) {
			error = _read_canvas(current_frame);
		}
		if (canvas.is_valid()) {
			picture.instantiate(); // An own one, so nobody can change the canvas.
			picture->copy_internals_from(canvas);
		}
	}
	ERR_FAIL_COND_V_MSG(error != OK, Ref<Image>(), vformat("AnimatedImageTexture: frame %d cannot be read.", current_frame));
	return picture;
}

void AnimatedImageTexture::_bind_methods() {
	ClassDB::bind_static_method("AnimatedImageTexture", D_METHOD("create_from_animated_image", "animated_image"), &AnimatedImageTexture::create_from_animated_image);

	ClassDB::bind_method(D_METHOD("set_animated_image", "value"), &AnimatedImageTexture::set_animated_image);
	ClassDB::bind_method(D_METHOD("get_animated_image"), &AnimatedImageTexture::get_animated_image);
	ClassDB::bind_method(D_METHOD("set_clock", "value"), &AnimatedImageTexture::set_clock);
	ClassDB::bind_method(D_METHOD("get_clock"), &AnimatedImageTexture::get_clock);
	ClassDB::bind_method(D_METHOD("set_current_frame", "value"), &AnimatedImageTexture::set_current_frame);
	ClassDB::bind_method(D_METHOD("get_current_frame"), &AnimatedImageTexture::get_current_frame);
	ClassDB::bind_method(D_METHOD("set_loop_mode", "value"), &AnimatedImageTexture::set_loop_mode);
	ClassDB::bind_method(D_METHOD("get_loop_mode"), &AnimatedImageTexture::get_loop_mode);
	ClassDB::bind_method(D_METHOD("set_mipmaps", "value"), &AnimatedImageTexture::set_mipmaps);
	ClassDB::bind_method(D_METHOD("set_paused", "value"), &AnimatedImageTexture::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &AnimatedImageTexture::is_paused);
	ClassDB::bind_method(D_METHOD("set_speed_scale", "value"), &AnimatedImageTexture::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &AnimatedImageTexture::get_speed_scale);

	ClassDB::bind_method(D_METHOD("is_playing"), &AnimatedImageTexture::is_playing);
	ClassDB::bind_method(D_METHOD("restart"), &AnimatedImageTexture::restart);

	// The Inspector shows the rows in this order.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "animated_image", PROPERTY_HINT_RESOURCE_TYPE, AnimatedImage::get_class_static()), "set_animated_image", "get_animated_image");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "current_frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_current_frame", "get_current_frame");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "loop_mode", PROPERTY_HINT_ENUM, "From File,Forever,Once"), "set_loop_mode", "get_loop_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater,hide_control"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock"), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused"), "set_paused", "is_paused");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mipmaps"), "set_mipmaps", "has_mipmaps"); // Texture2D binds the getter.

	ADD_SIGNAL(MethodInfo("finished"));

	BIND_ENUM_CONSTANT(LOOP_FROM_FILE);
	BIND_ENUM_CONSTANT(LOOP_FOREVER);
	BIND_ENUM_CONSTANT(LOOP_ONCE);
}

AnimatedImageTexture::~AnimatedImageTexture() {
	_wait_for_task();
	if (texture.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RenderingServer::get_singleton()->free_rid(texture);
	}
}
