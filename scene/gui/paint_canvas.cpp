/**************************************************************************/
/*  paint_canvas.cpp                                                      */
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

#include "paint_canvas.h"

#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/paint_step.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/rendering/rendering_server.h"

static constexpr float ZOOM_STEP = 1.2f; // Of one turn of the wheel or one key press.

// Every setting ends here, by the player or by a script. Listeners may change everything in it, so it comes last.
void PaintCanvas::_settings_changed() {
	queue_redraw();
	queue_accessibility_update();
	emit_signal(SNAME("settings_changed"));
}

// Layers can disappear by the panel, by a script or by undo.
void PaintCanvas::_layers_changed() {
	if (painting && stroke_layer.is_valid() && (!picture->get_layers().has(stroke_layer) || !stroke_layer->is_visible())) {
		cancel_stroke(); // Nobody would see it.
		if (picture.is_null()) {
			return; // Taken away by a listener.
		}
	}
	const int highest_layer = MAX(0, picture->get_layer_count() - 1);
	if (active_layer < picture->get_layer_count() && picture->get_layer(active_layer)->is_visible()) {
		_set_hidden_message_time(0.0);
	}
	queue_redraw();
	if (active_layer > highest_layer) {
		active_layer = highest_layer;
		_settings_changed();
	}
}

// Pixels arrive without a new drawing. This is about another size.
void PaintCanvas::_texture_changed() {
	if (picture.is_valid() && picture->get_size() != shown_picture_size) {
		shown_picture_size = picture->get_size();
		show_whole_picture();
	}
	queue_redraw();
}

void PaintCanvas::_update_checker_texture() {
	const int side = MAX(1, int(Math::round(8 * get_theme_default_base_scale())));
	Ref<Image> image = Image::create_empty(side * 2, side * 2, false, Image::FORMAT_RGBA8);
	image->fill(theme_cache.checker_light_color);
	image->fill_rect(Rect2i(side, 0, side, side), theme_cache.checker_dark_color);
	image->fill_rect(Rect2i(0, side, side, side), theme_cache.checker_dark_color);
	checker_texture = ImageTexture::create_from_image(image);
}

// A part of the picture always stays inside, so it cannot get lost.
void PaintCanvas::_set_view(float p_zoom, const Point2 &p_offset) {
	const float old_zoom = zoom;
	zoom = CLAMP(p_zoom, MIN_ZOOM, MAX_ZOOM);
	if (picture.is_valid()) {
		const Size2 drawn_size = Size2(picture->get_size()) * zoom;
		const Size2 kept_size = drawn_size.min(get_size() * 0.5).min(Size2(32, 32));
		picture_offset = p_offset.clamp(kept_size - drawn_size, (get_size() - kept_size).max(kept_size - drawn_size)).round();
	}
	queue_redraw();
	if (zoom != old_zoom) {
		_settings_changed();
	}
}

// The pixel at the position stays where it is.
void PaintCanvas::_zoom_at(float p_factor, const Point2 &p_canvas_position) {
	const float new_zoom = CLAMP(zoom * p_factor, MIN_ZOOM, MAX_ZOOM);
	whole_picture_shown = false;
	_set_view(new_zoom, p_canvas_position - (p_canvas_position - picture_offset) * (new_zoom / zoom));
}

void PaintCanvas::_move_view(const Vector2 &p_distance) {
	whole_picture_shown = false;
	_set_view(zoom, picture_offset + p_distance);
}

Vector2 PaintCanvas::_get_picture_point(const Vector2 &p_canvas_position) const {
	return (p_canvas_position - picture_offset) / zoom;
}

// The point is in pixels of the picture, with a fraction.
void PaintCanvas::_begin_stroke(const Vector2 &p_point, bool p_shift) {
	if (picture.is_null() || !editable || painting) {
		return;
	}
	stroke_tool = tool;
	stroke_start = p_point;
	stroke_end = p_point;
	stroke_even = p_shift;
	if (stroke_tool == TOOL_PICK_COLOR) {
		painting = true;
		_pick_color(p_point);
		return;
	}

	if (active_layer >= picture->get_layer_count()) {
		return; // The picture was emptied, for example by a damaged file.
	}
	const Ref<PaintLayer> layer = picture->get_layer(active_layer);
	if (!layer->is_visible()) {
		_set_hidden_message_time(2.0);
		return;
	}
	const Ref<Image> image_before = layer->get_image();
	if (image_before.is_null()) {
		return;
	}
	painting = true;
	stroke_layer = layer;
	stroke_image_before = image_before;
	stroke_region = Rect2i();
	stroke_layer->connect(SNAME("region_changed"), callable_mp(this, &PaintCanvas::_stroke_region_changed));

	if (stroke_tool == TOOL_FILL) {
		const Vector2i pixel = Vector2i(p_point.floor());
		if (Rect2i(Point2i(), picture->get_size()).has_point(pixel)) {
			layer->fill_area(pixel, color, fill_tolerance);
		}
		_finish_stroke(); // A click is enough.
		return;
	}
	stroke_straight = p_shift || (stroke_tool != TOOL_BRUSH && stroke_tool != TOOL_ERASER);
	if (stroke_straight) {
		_update_straight_stroke();
		return;
	}
	growing_stroke = memnew(PaintStroke);
	if (!growing_stroke->start(layer, p_point, color, brush, stroke_tool == TOOL_ERASER)) {
		_clear_stroke();
	}
}

void PaintCanvas::_move_stroke(const Vector2 &p_point, bool p_shift) {
	if (!painting) {
		return;
	}
	stroke_end = p_point;
	stroke_even = p_shift;
	if (stroke_tool == TOOL_PICK_COLOR) {
		_pick_color(p_point);
	} else if (growing_stroke) {
		growing_stroke->add_point(p_point);
	} else {
		_update_straight_stroke();
	}
}

void PaintCanvas::_finish_stroke() {
	if (!painting) {
		return;
	}
	if (growing_stroke) {
		growing_stroke->finish();
	}
	Ref<PaintStep> step;
	if (stroke_layer.is_valid()) {
		String action_name;
		switch (stroke_tool) {
			case TOOL_ERASER:
				action_name = ETR("Eraser Stroke");
				break;
			case TOOL_LINE:
				action_name = ETR("Line");
				break;
			case TOOL_RECTANGLE:
				action_name = ETR("Rectangle");
				break;
			case TOOL_ELLIPSE:
				action_name = ETR("Ellipse");
				break;
			case TOOL_FILL:
				action_name = ETR("Fill");
				break;
			default:
				action_name = ETR("Brush Stroke");
				break;
		}
		step = PaintStep::create_from_pixels(picture, stroke_layer, action_name, stroke_image_before, stroke_region);
	}
	_clear_stroke();
	if (step.is_valid()) {
		emit_signal(SNAME("step_finished"), step);
	}
}

void PaintCanvas::_clear_stroke() {
	painting = false;
	stroke_by_keys = false;
	if (growing_stroke) {
		memdelete(growing_stroke);
		growing_stroke = nullptr;
	}
	if (stroke_layer.is_valid()) {
		stroke_layer->disconnect(SNAME("region_changed"), callable_mp(this, &PaintCanvas::_stroke_region_changed));
		stroke_layer.unref();
	}
	stroke_image_before.unref();
	queue_redraw();
}

void PaintCanvas::_stroke_region_changed(const Rect2i &p_region) {
	stroke_region = stroke_region.has_area() ? stroke_region.merge(p_region) : p_region;
}

// Takes the shape of the last move back and draws the new one.
void PaintCanvas::_update_straight_stroke() {
	const Ref<PaintLayer> layer = stroke_layer; // Listeners may end the stroke at every change.
	if (stroke_region.has_area()) {
		layer->restore_region(stroke_image_before, stroke_region);
		if (!painting) {
			return;
		}
		stroke_region = Rect2i();
	}

	Vector2 end = stroke_end;
	if (stroke_tool == TOOL_RECTANGLE || stroke_tool == TOOL_ELLIPSE) {
		const Vector2i first_pixel = Vector2i(stroke_start.floor());
		Vector2i distance = Vector2i(end.floor()) - first_pixel;
		if (stroke_even) {
			const int side = MAX(Math::abs(distance.x), Math::abs(distance.y));
			distance = Vector2i(distance.x < 0 ? -side : side, distance.y < 0 ? -side : side);
		}
		// Both corners belong to the shape.
		const Rect2i rect = Rect2i(first_pixel.min(first_pixel + distance), distance.abs() + Size2i(1, 1));
		if (stroke_tool == TOOL_RECTANGLE) {
			if (shapes_filled) {
				layer->fill_rectangle(rect, color);
			} else {
				layer->draw_rectangle(rect, color, brush);
			}
		} else if (shapes_filled) {
			layer->fill_ellipse(rect, color);
		} else {
			layer->draw_ellipse(rect, color, brush);
		}
		return;
	}

	if (stroke_tool == TOOL_LINE && stroke_even) {
		// The nearest of eight directions.
		const Vector2 distance = end - stroke_start;
		end = stroke_start + Vector2(distance.length(), 0).rotated(Math::snapped(distance.angle(), Math::PI / 4));
	}
	PackedVector2Array points;
	points.push_back(stroke_start);
	points.push_back(end);
	if (stroke_tool == TOOL_ERASER) {
		layer->erase_stroke(points, brush);
	} else {
		layer->draw_stroke(points, color, brush);
	}
}

void PaintCanvas::_pick_color(const Vector2 &p_point) {
	const Ref<Image> pixel = picture->get_region_image(Rect2i(Vector2i(p_point.floor()), Size2i(1, 1)));
	if (pixel->is_empty()) {
		return; // Next to the picture.
	}
	const Color picked_color = pixel->get_pixel(0, 0);
	if (picked_color.a > 0.0f) {
		set_color(picked_color);
	}
}

void PaintCanvas::cancel_stroke() {
	if (!painting) {
		return;
	}
	const Ref<PaintLayer> layer = stroke_layer;
	const Ref<Image> image_before = stroke_image_before;
	_clear_stroke(); // First, because a listener of the restored pixels may cancel again.
	if (layer.is_null()) {
		return;
	}
	// Not only `stroke_region`: called by a listener, the newest change is not in it yet.
	const Ref<Image> image = layer->get_image();
	if (image.is_valid() && image->get_size() == image_before->get_size()) {
		layer->set_image(image_before);
	}
}

void PaintCanvas::_set_hidden_message_time(double p_time) {
	if (hidden_message_time == p_time) {
		return;
	}
	hidden_message_time = p_time;
	_update_processing();
	queue_redraw();
}

// Returns whether the event was used, as all functions for one kind of input.
bool PaintCanvas::_mouse_input(const Ref<InputEventMouse> &p_event) {
	if (p_event->get_device() == InputEvent::DEVICE_ID_EMULATION) {
		return true; // Comes from a finger, which is read as a touch.
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() || input_kind == INPUT_TOUCH) {
		input_kind = INPUT_POINTER;
	}
	pointer_position = p_event->get_position();
	queue_redraw();
	if (motion.is_valid()) {
		if (moving_view) {
			_move_view(motion->get_relative());
		} else if (painting && !stroke_by_keys) {
			_move_stroke(_get_picture_point(pointer_position), motion->is_shift_pressed());
		}
		return moving_view || painting;
	}

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null()) {
		return false;
	}
	switch (button->get_button_index()) {
		case MouseButton::WHEEL_UP:
		case MouseButton::WHEEL_DOWN: {
			if (button->is_pressed()) {
				const float amount = button->get_factor() > 0.0f ? button->get_factor() : 1.0f;
				_zoom_at(Math::pow(ZOOM_STEP, button->get_button_index() == MouseButton::WHEEL_UP ? amount : -amount), pointer_position);
			}
			return true;
		}
		case MouseButton::MIDDLE: {
			moving_view = button->is_pressed();
			return true;
		}
		case MouseButton::LEFT: {
			if (button->is_canceled()) {
				moving_view = false;
				cancel_stroke();
			} else if (!button->is_pressed()) {
				moving_view = false;
				if (!stroke_by_keys) {
					_finish_stroke();
				}
			} else if (Input::get_singleton()->is_key_pressed(Key::SPACE)) {
				moving_view = true; // Asked here, because Space may belong to a button that was clicked before.
			} else {
				_begin_stroke(_get_picture_point(pointer_position), button->is_shift_pressed());
			}
			return true;
		}
		default:
			return false;
	}
}

bool PaintCanvas::_touch_pressed(const Ref<InputEventScreenTouch> &p_event) {
	if (p_event->get_device() == InputEvent::DEVICE_ID_EMULATION) {
		return false; // Comes from the mouse.
	}
	input_kind = INPUT_TOUCH;
	const Vector2 point = _get_picture_point(p_event->get_position());
	if (p_event->is_pressed()) {
		touches[p_event->get_index()] = p_event->get_position();
		if (touches.size() > 1) {
			touch_blocked = true;
			touch_click = false;
			cancel_stroke();
		} else if (tool == TOOL_FILL || tool == TOOL_PICK_COLOR) {
			touch_click = true;
		} else {
			_begin_stroke(point, false);
		}
		return true;
	}

	touches.erase(p_event->get_index());
	if (p_event->is_canceled()) {
		cancel_stroke();
	} else if (touch_click) {
		_begin_stroke(point, false);
		_finish_stroke();
	} else if (!touch_blocked && !stroke_by_keys) {
		_finish_stroke();
	}
	touch_click = false;
	touch_blocked = !touches.is_empty();
	return true;
}

bool PaintCanvas::_touch_dragged(const Ref<InputEventScreenDrag> &p_event) {
	Point2 *finger = touches.getptr(p_event->get_index());
	if (p_event->get_device() == InputEvent::DEVICE_ID_EMULATION || !finger) {
		return false;
	}
	if (touches.size() < 2) {
		*finger = p_event->get_position();
		if (!touch_blocked && !stroke_by_keys) {
			_move_stroke(_get_picture_point(*finger), false);
		}
		return true;
	}

	// The first two fingers hold the picture, more are ignored.
	HashMap<int, Point2>::Iterator first = touches.begin();
	HashMap<int, Point2>::Iterator second = first;
	++second;
	const Point2 old_middle = (first->value + second->value) * 0.5;
	const float old_distance = first->value.distance_to(second->value);
	*finger = p_event->get_position();
	const Point2 new_middle = (first->value + second->value) * 0.5;
	const float new_distance = first->value.distance_to(second->value);
	_move_view(new_middle - old_middle);
	if (old_distance > 1.0f && new_distance > 1.0f) {
		_zoom_at(new_distance / old_distance, new_middle);
	}
	return true;
}

// Two fingers on a touchpad.
bool PaintCanvas::_gesture_input(const Ref<InputEventGesture> &p_event) {
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	if (magnify.is_valid()) {
		_zoom_at(magnify->get_factor(), magnify->get_position());
		return true;
	}
	const Ref<InputEventPanGesture> pan = p_event;
	if (pan.is_valid()) {
		_move_view(-pan->get_delta() * 16);
		return true;
	}
	return false;
}

bool PaintCanvas::_stick_input(const Ref<InputEventJoypadMotion> &p_event) {
	constexpr float DEAD_ZONE = 0.2f;

	const float value = Math::abs(p_event->get_axis_value()) < DEAD_ZONE ? 0.0f : p_event->get_axis_value();
	switch (p_event->get_axis()) {
		case JoyAxis::LEFT_X:
			left_stick.x = value;
			break;
		case JoyAxis::LEFT_Y:
			left_stick.y = value;
			break;
		case JoyAxis::RIGHT_X:
			right_stick.x = value;
			break;
		case JoyAxis::RIGHT_Y:
			right_stick.y = value;
			break;
		default:
			return false;
	}
	if (value != 0.0f) {
		_use_keys();
	}
	_update_processing();
	return true;
}

// Keys and the buttons of a gamepad.
bool PaintCanvas::_button_input(const Ref<InputEvent> &p_event) {
	static const StringName directions[4] = { "ui_left", "ui_right", "ui_up", "ui_down" };
	static const Vector2 direction_vectors[4] = { Vector2(-1, 0), Vector2(1, 0), Vector2(0, -1), Vector2(0, 1) };

	const Ref<InputEventKey> key = p_event;
	const Ref<InputEventJoypadButton> joy_button = p_event;
	const bool has_command = key.is_valid() && (key->is_ctrl_pressed() || key->is_meta_pressed());
	const bool has_shift = key.is_valid() && key->is_shift_pressed();
	// By default, `ui_accept` and `ui_cancel` have no button of a gamepad. If a game swaps A and B, its actions count.
	const JoyButton button_index = joy_button.is_valid() ? joy_button->get_button_index() : JoyButton::INVALID;
	const bool is_accept = p_event->is_action("ui_accept") || (button_index == JoyButton::A && !p_event->is_action("ui_cancel"));
	const bool is_cancel = p_event->is_action("ui_cancel") || (button_index == JoyButton::B && !p_event->is_action("ui_accept"));

	if (key.is_valid() && key->get_keycode() == Key::SPACE) {
		return true; // For moving with the mouse, not for painting.
	}
	for (int i = 0; i < 4; i++) {
		if (!p_event->is_action(directions[i])) {
			continue;
		}
		if (!p_event->is_pressed()) {
			held_directions[i] = false;
		} else if (!p_event->is_echo()) {
			// The first press is one exact step, holding goes on in _process_keys().
			_use_keys();
			held_directions[i] = true;
			held_directions_move_view = has_command;
			held_time = 0.0;
			if (has_command) {
				_move_view(-direction_vectors[i] * 16);
			} else {
				_move_crosshair(direction_vectors[i] * MAX(1.0f, Math::ceil(1.0f / zoom)));
			}
		}
		_update_processing();
		return true;
	}
	if (is_accept) {
		if (!editable) {
			return false;
		}
		if (!p_event->is_pressed()) {
			if (stroke_by_keys) {
				_finish_stroke();
			}
		} else if (!p_event->is_echo() && !painting) {
			_use_keys();
			stroke_by_keys = true;
			_begin_stroke(crosshair, has_shift);
			stroke_by_keys = painting; // A fill is done already.
		}
		return true;
	}
	if (!p_event->is_pressed()) {
		return false;
	}
	if (is_cancel) {
		if (painting) {
			cancel_stroke();
			return true;
		}
		Control *previous = joy_button.is_valid() ? find_prev_valid_focus() : nullptr;
		if (!previous || previous == this) {
			return false; // Escape may close a window.
		}
		previous->grab_focus();
		return true;
	}

	int zoom_direction = 0;
	if (joy_button.is_valid()) {
		zoom_direction = int(joy_button->get_button_index() == JoyButton::RIGHT_SHOULDER) - int(joy_button->get_button_index() == JoyButton::LEFT_SHOULDER);
	} else if (key.is_valid() && !has_command && !key->is_alt_pressed()) {
		const char32_t character = key->get_unicode();
		zoom_direction = int(character == '+' || key->get_keycode() == Key::PLUS || key->get_keycode() == Key::KP_ADD) - int(character == '-' || key->get_keycode() == Key::MINUS || key->get_keycode() == Key::KP_SUBTRACT);
	}
	if (zoom_direction != 0) {
		_zoom_at(Math::pow(ZOOM_STEP, float(zoom_direction)), get_size() * 0.5);
		return true;
	}
	return false;
}

void PaintCanvas::_release_keys() {
	if (stroke_by_keys) {
		cancel_stroke(); // The end of the key press goes somewhere else.
	}
	for (bool &held_direction : held_directions) {
		held_direction = false;
	}
	left_stick = Vector2();
	right_stick = Vector2();
	_update_processing();
}

void PaintCanvas::_update_processing() {
	bool has_held_direction = false;
	for (const bool held_direction : held_directions) {
		has_held_direction = has_held_direction || held_direction;
	}
	set_process_internal(hidden_message_time > 0.0 || has_held_direction || left_stick != Vector2() || right_stick != Vector2());
}

// Speeds are pixels of the screen per second, so they feel the same at every zoom.
void PaintCanvas::_process_keys(double p_delta) {
	constexpr double DELAY = 0.25; // Before a held key goes on.

	if (picture.is_null()) {
		return;
	}
	const float scale = get_theme_default_base_scale();
	const Vector2 held_direction = Vector2(int(held_directions[1]) - int(held_directions[0]), int(held_directions[3]) - int(held_directions[2])).normalized();
	Vector2 crosshair_distance = left_stick * left_stick.length() * 400 * scale * p_delta;
	Vector2 view_distance = right_stick * right_stick.length() * 600 * scale * p_delta;
	if (held_direction != Vector2()) {
		held_time += p_delta;
		if (held_time > DELAY) {
			const Vector2 distance = held_direction * (80 + 400 * MIN(held_time - DELAY, 1.0)) * scale * p_delta;
			if (held_directions_move_view) {
				view_distance += distance;
			} else {
				crosshair_distance += distance;
			}
		}
	}
	if (view_distance != Vector2()) {
		_move_view(-view_distance);
	}
	if (crosshair_distance != Vector2()) {
		_move_crosshair(crosshair_distance / zoom);
	}
}

// The middle of what is visible.
void PaintCanvas::_center_crosshair() {
	crosshair = (_get_picture_point(get_size() * 0.5).floor() + Vector2(0.5, 0.5)).clamp(Vector2(0.5, 0.5), Vector2(picture->get_size()) - Vector2(0.5, 0.5));
	crosshair_centered = true;
}

// From now on, the crosshair is shown. It begins in the middle.
void PaintCanvas::_use_keys() {
	input_kind = INPUT_KEYS;
	queue_redraw();
	if (picture.is_null()) {
		return;
	}
	const bool is_visible = Rect2(Point2(), get_size()).has_point(picture_offset + crosshair * zoom);
	if (crosshair.x < 0 || (!is_visible && !painting)) {
		_center_crosshair();
	}
	queue_accessibility_update();
}

void PaintCanvas::_move_crosshair(const Vector2 &p_distance) {
	crosshair_centered = false;
	crosshair = (crosshair + p_distance).clamp(Vector2(0.5, 0.5), Vector2(picture->get_size()) - Vector2(0.5, 0.5));
	// The view follows.
	const Point2 position = picture_offset + crosshair * zoom;
	const Point2 margin = (get_size() * 0.25).min(Size2(32, 32));
	const Vector2 missing = position.clamp(margin, get_size() - margin) - position;
	if (missing != Vector2()) {
		_move_view(missing);
	}
	if (stroke_by_keys) {
		_move_stroke(crosshair, Input::get_singleton()->is_key_pressed(Key::SHIFT));
	}
	queue_redraw();
	queue_accessibility_update();
}

void PaintCanvas::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	Control::gui_input(p_event);
	if (picture.is_null()) {
		return;
	}

	bool is_used = false;
	if (Ref<InputEventMouse>(p_event).is_valid()) {
		is_used = _mouse_input(p_event);
	} else if (Ref<InputEventScreenTouch>(p_event).is_valid()) {
		is_used = _touch_pressed(p_event);
	} else if (Ref<InputEventScreenDrag>(p_event).is_valid()) {
		is_used = _touch_dragged(p_event);
	} else if (Ref<InputEventGesture>(p_event).is_valid()) {
		is_used = _gesture_input(p_event);
	} else if (Ref<InputEventJoypadMotion>(p_event).is_valid()) {
		is_used = _stick_input(p_event);
	} else {
		is_used = _button_input(p_event);
	}
	if (is_used && is_inside_tree()) { // A listener may have taken the canvas away.
		accept_event();
	}
}

void PaintCanvas::_draw_message(const String &p_text, bool p_box) {
	if (theme_cache.font.is_null()) {
		return;
	}
	const Size2 text_size = theme_cache.font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size);
	const Point2 corner = ((get_size() - text_size) * 0.5).round();
	Color text_color = theme_cache.outline_color;
	if (p_box) {
		Color box_color = theme_cache.outline_shadow_color;
		box_color.a *= 0.7f;
		RS::get_singleton()->canvas_item_add_rect(overlay_item, Rect2(corner, text_size).grow(theme_cache.font_size * 0.6), box_color);
	} else {
		text_color.a *= 0.5f;
	}
	theme_cache.font->draw_string(overlay_item, corner + Point2(0, theme_cache.font->get_ascent(theme_cache.font_size)), p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size, text_color);
}

// Black and white, so it is visible on every picture.
void PaintCanvas::_draw_ring(const Point2 &p_center, float p_radius) {
	constexpr int POINT_COUNT = 64;
	Vector<Point2> points;
	points.resize(POINT_COUNT + 1);
	Point2 *write = points.ptrw();
	for (int i = 0; i <= POINT_COUNT; i++) {
		write[i] = p_center + Vector2(MAX(p_radius, 1.0f), 0).rotated(Math::TAU * (i % POINT_COUNT) / POINT_COUNT);
	}
	Vector<Color> colors;
	colors.push_back(theme_cache.outline_shadow_color);
	RS::get_singleton()->canvas_item_add_polyline(overlay_item, points, colors, 3.0, true);
	colors.write[0] = theme_cache.outline_color;
	RS::get_singleton()->canvas_item_add_polyline(overlay_item, points, colors, 1.0, true);
}

void PaintCanvas::_draw_crosshair() {
	const float scale = get_theme_default_base_scale();
	const float length = 64 * scale;
	const float width = MAX(1.0f, Math::round(scale));
	const Point2 center = (picture_offset + crosshair * zoom).floor();
	const Rect2 horizontal = Rect2(center - Vector2(length, 0), Size2(length * 2 + width, width));
	const Rect2 vertical = Rect2(center - Vector2(0, length), Size2(width, length * 2 + width));
	RS::get_singleton()->canvas_item_add_rect(overlay_item, horizontal.grow(width), theme_cache.outline_shadow_color);
	RS::get_singleton()->canvas_item_add_rect(overlay_item, vertical.grow(width), theme_cache.outline_shadow_color);
	RS::get_singleton()->canvas_item_add_rect(overlay_item, horizontal, theme_cache.outline_color);
	RS::get_singleton()->canvas_item_add_rect(overlay_item, vertical, theme_cache.outline_color);
}

// For a screen reader: the tool, the position of the crosshair and the visible color there.
String PaintCanvas::_get_state_text() const {
	if (picture.is_null()) {
		return atr(ETR("No picture"));
	}
	if (hidden_message_time > 0.0) {
		return atr(ETR("This layer is hidden."));
	}
	const String tool_name = atr(get_tool_name(tool));
	if (crosshair.x < 0) {
		return tool_name;
	}
	const Vector2i pixel = Vector2i(crosshair.floor());
	const Ref<Image> image = picture->get_region_image(Rect2i(pixel, Size2i(1, 1)));
	const Color pixel_color = image->is_empty() ? Color(0, 0, 0, 0) : image->get_pixel(0, 0);
	const String color_text = pixel_color.a > 0.0f ? "#" + pixel_color.to_html(pixel_color.a < 1.0f) : atr(ETR("Transparent"));
	return vformat("%s, %d, %d, %s", tool_name, pixel.x, pixel.y, color_text);
}

void PaintCanvas::_draw_overlay() {
	RS::get_singleton()->canvas_item_clear(overlay_item);
	if (picture.is_null()) {
		_draw_message(atr(ETR("No picture")), false);
	} else {
		const bool has_outline = tool <= TOOL_LINE || (tool <= TOOL_ELLIPSE && !shapes_filled);
		if (input_kind == INPUT_KEYS && crosshair.x >= 0 && has_focus()) {
			_draw_crosshair();
		} else if (input_kind == INPUT_POINTER && pointer_inside && !moving_view && editable && has_outline && !(painting && stroke_straight)) {
			_draw_ring(pointer_position, brush->get_size() * 0.5f * zoom);
		}
		if (hidden_message_time > 0.0) {
			_draw_message(atr(ETR("This layer is hidden.")), true);
		}
	}
	if (has_focus(true)) {
		// Many styles draw around their rectangle, but the canvas is cut off at its edge. So the frame moves inwards.
		const Rect2 canvas_rect = Rect2(Point2(), get_size());
		const Rect2 drawn_rect = theme_cache.focus_style->get_draw_rect(canvas_rect);
		const Vector2 begin_margin = (canvas_rect.position - drawn_rect.position).maxf(0);
		const Vector2 end_margin = (drawn_rect.get_end() - canvas_rect.get_end()).maxf(0);
		theme_cache.focus_style->draw(overlay_item, canvas_rect.grow_individual(-begin_margin.x, -begin_margin.y, -end_margin.x, -end_margin.y));
	}
}

void PaintCanvas::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_checker_texture();
			if (whole_picture_shown) {
				show_whole_picture(); // The margins of the panel can be others.
			}
		} break;

		case NOTIFICATION_RESIZED: {
			const Size2 old_size = shown_size;
			shown_size = get_size();
			if (whole_picture_shown) {
				show_whole_picture();
				if (crosshair_centered && !painting) {
					_center_crosshair(); // A new window takes the focus before its controls have their size.
				}
			} else {
				_set_view(zoom, picture_offset + (shown_size - old_size) * 0.5);
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			_set_hidden_message_time(MAX(0.0, hidden_message_time - get_process_delta_time()));
			_process_keys(get_process_delta_time());
		} break;

		case NOTIFICATION_MOUSE_ENTER:
		case NOTIFICATION_MOUSE_EXIT: {
			pointer_inside = p_what == NOTIFICATION_MOUSE_ENTER;
			queue_redraw();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				break;
			}
			[[fallthrough]];
		}
		case NOTIFICATION_EXIT_TREE: {
			cancel_stroke();
			_release_keys();
			moving_view = false;
			touches.clear();
			touch_click = false;
			touch_blocked = false;
		} break;

		case NOTIFICATION_FOCUS_ENTER: {
			if (has_focus(true)) {
				_use_keys(); // Reached with keys, not with a click.
			}
			queue_redraw();
		} break;

		case NOTIFICATION_FOCUS_EXIT:
		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			_release_keys();
			queue_redraw();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			queue_redraw();
		} break;

		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_role(ae, AccessibilityServerEnums::AccessibilityRole::ROLE_IMAGE);
			AccessibilityServer::get_singleton()->update_set_value(ae, _get_state_text());
			AccessibilityServer::get_singleton()->update_set_live(ae, AccessibilityServerEnums::AccessibilityLiveMode::LIVE_POLITE);
		} break;

		case NOTIFICATION_DRAW: {
			draw_style_box(theme_cache.panel_style, Rect2(Point2(), get_size()));
			RS::get_singleton()->canvas_item_clear(picture_item);
			if (picture.is_valid()) {
				const Rect2 picture_rect = Rect2(picture_offset, Size2(picture->get_size()) * zoom);
				draw_texture_rect(checker_texture, picture_rect, true);
				RS::get_singleton()->canvas_item_set_default_texture_filter(picture_item, zoom >= 1.0f ? RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST : RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR);
				texture->draw_rect(picture_item, picture_rect);
			}
			_draw_overlay();
		} break;
	}
}

// The zoom of a picture that is shown as a whole comes from the size of the control, a scene must not fix it.
void PaintCanvas::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "zoom" && whole_picture_shown) {
		p_property.usage &= ~PROPERTY_USAGE_STORAGE;
	}
}

void PaintCanvas::set_picture(const Ref<PaintPicture> &p_picture) {
	Ref<PaintPicture> new_picture = p_picture;
	if (new_picture.is_valid() && new_picture->get_layer_count() == 0) {
		ERR_PRINT("The picture of a canvas has no layer, so none is shown. Use PaintPicture.create() to make a picture.");
		new_picture.unref();
	}
	if (picture == new_picture) {
		return;
	}
	cancel_stroke();
	_set_hidden_message_time(0.0);
	crosshair = Vector2(-1, -1);
	crosshair_centered = false;
	if (picture.is_valid()) {
		picture->disconnect(SNAME("layers_changed"), callable_mp(this, &PaintCanvas::_layers_changed));
	}
	picture = new_picture;
	texture->set_picture(picture);
	if (picture.is_valid()) {
		picture->connect(SNAME("layers_changed"), callable_mp(this, &PaintCanvas::_layers_changed));
		shown_picture_size = picture->get_size();
		active_layer = MIN(active_layer, picture->get_layer_count() - 1);
		show_whole_picture();
	} else {
		active_layer = 0;
		whole_picture_shown = false;
	}
	_settings_changed();
}

void PaintCanvas::set_brush(const Ref<PaintBrush> &p_brush) {
	if (brush == p_brush && brush.is_valid()) {
		return;
	}
	if (brush.is_valid()) {
		brush->disconnect_changed(callable_mp(this, &PaintCanvas::_settings_changed));
	}
	brush = p_brush;
	if (brush.is_null()) {
		brush.instantiate();
	}
	brush->connect_changed(callable_mp(this, &PaintCanvas::_settings_changed));
	_settings_changed();
}

void PaintCanvas::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	_settings_changed();
}

void PaintCanvas::set_tool(Tool p_tool) {
	ERR_FAIL_INDEX(int(p_tool), int(TOOL_MAX));
	if (tool == p_tool) {
		return;
	}
	tool = p_tool;
	_settings_changed();
}

void PaintCanvas::set_active_layer(int p_active_layer) {
	ERR_FAIL_INDEX_MSG(p_active_layer, picture.is_valid() ? picture->get_layer_count() : 1, vformat("The picture of the canvas has no layer %d.", p_active_layer));
	if (active_layer == p_active_layer) {
		return;
	}
	active_layer = p_active_layer;
	_set_hidden_message_time(0.0);
	_settings_changed();
}

void PaintCanvas::set_fill_tolerance(float p_fill_tolerance) {
	// Written so that NAN fails the comparison.
	ERR_FAIL_COND_MSG(!(p_fill_tolerance >= 0.0f && p_fill_tolerance <= 1.0f), vformat("The tolerance of a fill must be from 0 to 1, got %f.", p_fill_tolerance));
	if (fill_tolerance == p_fill_tolerance) {
		return;
	}
	fill_tolerance = p_fill_tolerance;
	_settings_changed();
}

void PaintCanvas::set_shapes_filled(bool p_shapes_filled) {
	if (shapes_filled == p_shapes_filled) {
		return;
	}
	shapes_filled = p_shapes_filled;
	_settings_changed();
}

void PaintCanvas::set_editable(bool p_editable) {
	if (editable == p_editable) {
		return;
	}
	editable = p_editable;
	if (!editable) {
		cancel_stroke();
	}
	_settings_changed();
}

void PaintCanvas::set_zoom(float p_zoom) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_zoom), "The zoom of a canvas must be a number.");
	const float new_zoom = CLAMP(p_zoom, MIN_ZOOM, MAX_ZOOM);
	whole_picture_shown = false;
	const Point2 middle = get_size() * 0.5;
	_set_view(new_zoom, middle - (middle - picture_offset) * (new_zoom / zoom)); // The middle stays where it is.
}

String PaintCanvas::get_tool_name(Tool p_tool) {
	switch (p_tool) {
		case TOOL_BRUSH:
			return ETR("Brush");
		case TOOL_ERASER:
			return ETR("Eraser");
		case TOOL_LINE:
			return ETR("Line");
		case TOOL_RECTANGLE:
			return ETR("Rectangle");
		case TOOL_ELLIPSE:
			return ETR("Ellipse");
		case TOOL_FILL:
			return ETR("Fill");
		case TOOL_PICK_COLOR:
			return ETR("Pick Color");
		default:
			return String();
	}
}

Control::CursorShape PaintCanvas::get_cursor_shape(const Point2 &p_pos) const {
	if (picture.is_valid() && (moving_view || (has_focus() && Input::get_singleton()->is_key_pressed(Key::SPACE)))) {
		return CURSOR_DRAG;
	}
	return Control::get_cursor_shape(p_pos);
}

Vector2i PaintCanvas::get_picture_position(const Vector2 &p_canvas_position) const {
	if (picture.is_null() || !p_canvas_position.is_finite()) {
		return Vector2i(-1, -1);
	}
	return Vector2i(((p_canvas_position - picture_offset) / zoom).floor());
}

void PaintCanvas::show_whole_picture() {
	if (picture.is_null()) {
		return;
	}
	whole_picture_shown = true; // Without a size, the next one does it.
	Rect2 free_rect = Rect2(Point2(), get_size());
	if (theme_cache.panel_style.is_valid()) {
		free_rect.position += theme_cache.panel_style->get_offset();
		free_rect.size -= theme_cache.panel_style->get_minimum_size();
	}
	if (!free_rect.has_area()) {
		return;
	}
	const Size2 picture_size = picture->get_size();
	const float new_zoom = CLAMP(float((free_rect.size / picture_size)[(free_rect.size / picture_size).min_axis_index()]), MIN_ZOOM, MAX_ZOOM);
	_set_view(new_zoom, free_rect.position + (free_rect.size - picture_size * new_zoom) * 0.5);
}

Size2 PaintCanvas::get_minimum_size() const {
	return theme_cache.panel_style.is_valid() ? theme_cache.panel_style->get_minimum_size() : Size2();
}

void PaintCanvas::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_picture", "value"), &PaintCanvas::set_picture);
	ClassDB::bind_method(D_METHOD("get_picture"), &PaintCanvas::get_picture);
	ClassDB::bind_method(D_METHOD("set_brush", "value"), &PaintCanvas::set_brush);
	ClassDB::bind_method(D_METHOD("get_brush"), &PaintCanvas::get_brush);
	ClassDB::bind_method(D_METHOD("set_color", "value"), &PaintCanvas::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &PaintCanvas::get_color);
	ClassDB::bind_method(D_METHOD("set_tool", "value"), &PaintCanvas::set_tool);
	ClassDB::bind_method(D_METHOD("get_tool"), &PaintCanvas::get_tool);
	ClassDB::bind_method(D_METHOD("set_active_layer", "value"), &PaintCanvas::set_active_layer);
	ClassDB::bind_method(D_METHOD("get_active_layer"), &PaintCanvas::get_active_layer);
	ClassDB::bind_method(D_METHOD("set_fill_tolerance", "value"), &PaintCanvas::set_fill_tolerance);
	ClassDB::bind_method(D_METHOD("get_fill_tolerance"), &PaintCanvas::get_fill_tolerance);
	ClassDB::bind_method(D_METHOD("set_shapes_filled", "value"), &PaintCanvas::set_shapes_filled);
	ClassDB::bind_method(D_METHOD("are_shapes_filled"), &PaintCanvas::are_shapes_filled);
	ClassDB::bind_method(D_METHOD("set_editable", "value"), &PaintCanvas::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &PaintCanvas::is_editable);
	ClassDB::bind_method(D_METHOD("set_zoom", "value"), &PaintCanvas::set_zoom);
	ClassDB::bind_method(D_METHOD("get_zoom"), &PaintCanvas::get_zoom);

	ClassDB::bind_method(D_METHOD("cancel_stroke"), &PaintCanvas::cancel_stroke);
	ClassDB::bind_method(D_METHOD("get_picture_position", "canvas_position"), &PaintCanvas::get_picture_position);
	ClassDB::bind_method(D_METHOD("show_whole_picture"), &PaintCanvas::show_whole_picture);

	// Scenes load in this order: the picture first, because layer and zoom belong to it.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "picture", PROPERTY_HINT_RESOURCE_TYPE, PaintPicture::get_class_static()), "set_picture", "get_picture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "active_layer", PROPERTY_HINT_RANGE, "0,15,1"), "set_active_layer", "get_active_layer");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tool", PROPERTY_HINT_ENUM, "Brush,Eraser,Line,Rectangle,Ellipse,Fill,Pick Color"), "set_tool", "get_tool");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "brush", PROPERTY_HINT_RESOURCE_TYPE, PaintBrush::get_class_static()), "set_brush", "get_brush");
	ADD_PROPERTY_DEFAULT("brush", Variant()); // Each canvas makes its own.
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fill_tolerance", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_fill_tolerance", "get_fill_tolerance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shapes_filled"), "set_shapes_filled", "are_shapes_filled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "zoom", PROPERTY_HINT_RANGE, "0.05,64,0.01,exp"), "set_zoom", "get_zoom");

	ADD_SIGNAL(MethodInfo("settings_changed"));
	ADD_SIGNAL(MethodInfo("step_finished", PropertyInfo(Variant::OBJECT, "step", PROPERTY_HINT_RESOURCE_TYPE, PaintStep::get_class_static())));

	BIND_ENUM_CONSTANT(TOOL_BRUSH);
	BIND_ENUM_CONSTANT(TOOL_ERASER);
	BIND_ENUM_CONSTANT(TOOL_LINE);
	BIND_ENUM_CONSTANT(TOOL_RECTANGLE);
	BIND_ENUM_CONSTANT(TOOL_ELLIPSE);
	BIND_ENUM_CONSTANT(TOOL_FILL);
	BIND_ENUM_CONSTANT(TOOL_PICK_COLOR);
	BIND_ENUM_CONSTANT(TOOL_MAX);

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, PaintCanvas, panel_style, "panel");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, PaintCanvas, focus_style, "focus");
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PaintCanvas, checker_light_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PaintCanvas, checker_dark_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PaintCanvas, outline_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PaintCanvas, outline_shadow_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, PaintCanvas, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, PaintCanvas, font_size);
}

PaintCanvas::PaintCanvas() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);

	RenderingServer *rs = RS::get_singleton();
	picture_item = rs->canvas_item_create();
	rs->canvas_item_set_parent(picture_item, get_canvas_item());
	overlay_item = rs->canvas_item_create();
	rs->canvas_item_set_parent(overlay_item, get_canvas_item());
	rs->canvas_item_set_draw_index(overlay_item, 1);

	texture.instantiate();
	texture->connect_changed(callable_mp(this, &PaintCanvas::_texture_changed));
	set_brush(Ref<PaintBrush>());
}

PaintCanvas::~PaintCanvas() {
	if (growing_stroke) {
		memdelete(growing_stroke);
	}
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RS::get_singleton()->free_rid(overlay_item);
	RS::get_singleton()->free_rid(picture_item);
}
