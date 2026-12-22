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
#include "core/os/thread.h"
#include "scene/main/scene_tree.h"
#include "scene/main/time_server.h"
#include "servers/rendering/rendering_server.h"

// Brings the canvas to this frame. Needs the lock and prints nothing.
Error AnimatedImageTexture::_read_frame(int p_frame) const {
	if (p_frame < cursor.frame) {
		cursor.frame = -1;
	}
	while (cursor.frame < p_frame) {
		const int32_t next_frame = cursor.frame + 1;
		const Error error = animated_image->read_next_frame(cursor);
		if (error != OK) {
			return error;
		}
		if (cursor.frame != next_frame) {
			return ERR_INVALID_DATA; // The image got other data in the meantime.
		}
	}
	return OK;
}

// The picture of the current frame, null without an image. Needs the lock and prints nothing.
Ref<Image> AnimatedImageTexture::_get_picture(Error &r_error) const {
	r_error = OK;
	if (animated_image.is_null() || animated_image->get_frame_count() == 0) {
		return Ref<Image>();
	}
	r_error = _read_frame(current_frame);
	if (r_error != OK) {
		return Ref<Image>();
	}

	// The pixels are shared until the next frame is drawn, so a render thread can still read them.
	Ref<Image> picture;
	picture.instantiate();
	picture->copy_internals_from(cursor.canvas);
	return picture;
}

// Without a picture it is one transparent pixel, so that nothing is seen.
RID AnimatedImageTexture::_create_texture(Error &r_error) const {
	Ref<Image> picture = _get_picture(r_error);
	if (picture.is_null()) {
		picture = Image::create_empty(1, 1, false, Image::FORMAT_RGBA8);
	}
	return RenderingServer::get_singleton()->texture_2d_create(picture);
}

// If the frame cannot be read, it prints an error and the old one stays.
bool AnimatedImageTexture::_show_frame(int p_frame) {
	Error error = OK;
	{
		MutexLock lock(mutex);
		const int32_t old_frame = current_frame;
		current_frame = p_frame;
		const Ref<Image> picture = _get_picture(error);
		if (picture.is_null()) {
			current_frame = old_frame;
		} else if (texture.is_valid()) {
			RenderingServer::get_singleton()->texture_2d_update(texture, picture);
		}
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

void AnimatedImageTexture::_process_frame() {
	const TimeServer *server = TimeServer::get_singleton();
	if (server == nullptr || !is_playing()) {
		return;
	}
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
	if (time_in_frame < duration) {
		return;
	}

	int next_frame = current_frame + 1;
	if (next_frame >= animated_image->get_frame_count()) {
		next_frame = 0;
		plays_done++;
		uint32_t plays = 0; // Forever.
		if (loop_mode == LOOP_ONCE) {
			plays = 1;
		} else if (loop_mode == LOOP_FROM_FILE) {
			plays = uint32_t(animated_image->get_loop_count());
		}
		if (plays > 0 && plays_done >= plays) {
			const Ref<AnimatedImageTexture> self(this); // The signal can drop the last reference.
			ended = true;
			_update_processing();
			emit_signal(SNAME("finished"));
			return;
		}
	}

	if (!_show_frame(next_frame)) {
		ended = true; // One error, not one per game frame.
		_update_processing();
		return;
	}
	// At most one new frame per game frame. The time left counts for it, but a slow device never has to catch up.
	time_in_frame = MIN(time_in_frame - duration, double(animated_image->get_frame_duration(next_frame)));
}

// Another image, or other data in the same one.
void AnimatedImageTexture::_image_changed() {
	Error error = OK;
	{
		MutexLock lock(mutex);
		cursor = AnimatedImage::Cursor();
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

bool AnimatedImageTexture::has_alpha() const {
	return true; // Every frame is RGBA8.
}

Ref<Image> AnimatedImageTexture::get_image() const {
	Error error = OK;
	Ref<Image> picture;
	{
		MutexLock lock(mutex);
		picture = _get_picture(error);
	}
	ERR_FAIL_COND_V_MSG(error != OK, Ref<Image>(), vformat("AnimatedImageTexture: frame %d cannot be read.", current_frame));
	return picture;
}

void AnimatedImageTexture::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "clock") {
		p_property.hint_string = TimeServer::get_clock_suggestions();
	}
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
	ClassDB::bind_method(D_METHOD("set_paused", "value"), &AnimatedImageTexture::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &AnimatedImageTexture::is_paused);
	ClassDB::bind_method(D_METHOD("set_speed_scale", "value"), &AnimatedImageTexture::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &AnimatedImageTexture::get_speed_scale);

	ClassDB::bind_method(D_METHOD("is_playing"), &AnimatedImageTexture::is_playing);
	ClassDB::bind_method(D_METHOD("restart"), &AnimatedImageTexture::restart);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "animated_image", PROPERTY_HINT_RESOURCE_TYPE, AnimatedImage::get_class_static()), "set_animated_image", "get_animated_image");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "current_frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR), "set_current_frame", "get_current_frame");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "loop_mode", PROPERTY_HINT_ENUM, "From File,Forever,Once"), "set_loop_mode", "get_loop_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused"), "set_paused", "is_paused");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_speed_scale", "get_speed_scale");

	ADD_SIGNAL(MethodInfo("finished"));

	BIND_ENUM_CONSTANT(LOOP_FROM_FILE);
	BIND_ENUM_CONSTANT(LOOP_FOREVER);
	BIND_ENUM_CONSTANT(LOOP_ONCE);
}

AnimatedImageTexture::~AnimatedImageTexture() {
	if (texture.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RenderingServer::get_singleton()->free_rid(texture);
	}
}
