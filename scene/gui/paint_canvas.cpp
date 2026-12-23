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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/paint_step.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

// Every setting ends here, by the player or by a script. Listeners may change everything in it, so it comes last.
void PaintCanvas::_settings_changed() {
	queue_redraw();
	queue_accessibility_update();
	emit_signal(SNAME("settings_changed"));
}

// Layers can disappear by the panel, by a script or by undo.
void PaintCanvas::_layers_changed() {
	const int highest_layer = MAX(0, picture->get_layer_count() - 1);
	if (painting && stroke_layer.is_valid() && (!picture->get_layers().has(stroke_layer) || !stroke_layer->is_visible())) {
		cancel_stroke(); // Nobody would see it.
	}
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

	stroke_layer = picture->get_layer(active_layer);
	if (!stroke_layer->is_visible()) {
		stroke_layer.unref();
		_set_hidden_message_time(2.0);
		return;
	}
	painting = true;
	stroke_image_before = stroke_layer->get_image();
	stroke_region = Rect2i();
	stroke_layer->connect(SNAME("region_changed"), callable_mp(this, &PaintCanvas::_stroke_region_changed));

	if (stroke_tool == TOOL_FILL) {
		const Vector2i pixel = Vector2i(p_point.floor());
		if (Rect2i(Point2i(), picture->get_size()).has_point(pixel)) {
			stroke_layer->fill_area(pixel, color, fill_tolerance);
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
	if (!growing_stroke->start(stroke_layer, p_point, color, brush, stroke_tool == TOOL_ERASER)) {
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
	if (stroke_region.has_area()) {
		stroke_layer->restore_region(stroke_image_before, stroke_region);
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
				stroke_layer->fill_rectangle(rect, color);
			} else {
				stroke_layer->draw_rectangle(rect, color, brush);
			}
		} else if (shapes_filled) {
			stroke_layer->fill_ellipse(rect, color);
		} else {
			stroke_layer->draw_ellipse(rect, color, brush);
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
		stroke_layer->erase_stroke(points, brush);
	} else {
		stroke_layer->draw_stroke(points, color, brush);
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
	if (stroke_layer.is_valid() && stroke_region.has_area()) {
		stroke_layer->restore_region(stroke_image_before, stroke_region);
	}
	_clear_stroke();
}

void PaintCanvas::_set_hidden_message_time(double p_time) {
	if (hidden_message_time == p_time) {
		return;
	}
	hidden_message_time = p_time;
	set_process_internal(p_time > 0.0);
	queue_redraw();
}

void PaintCanvas::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());
	Control::gui_input(p_event);
	if (picture.is_null()) {
		return;
	}

	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_valid()) {
		pointer_position = mouse->get_position();
		queue_redraw();
	}

	const Ref<InputEventMouseButton> mouse_button = p_event;
	if (mouse_button.is_valid() && mouse_button->get_button_index() == MouseButton::LEFT) {
		if (mouse_button->is_pressed()) {
			_begin_stroke(_get_picture_point(pointer_position), mouse_button->is_shift_pressed());
		} else {
			_finish_stroke();
		}
		accept_event();
		return;
	}

	const Ref<InputEventMouseMotion> mouse_motion = p_event;
	if (mouse_motion.is_valid() && painting) {
		_move_stroke(_get_picture_point(pointer_position), mouse_motion->is_shift_pressed());
		accept_event();
		return;
	}

	if (painting && p_event->is_action_pressed(SNAME("ui_cancel"))) {
		cancel_stroke();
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

void PaintCanvas::_draw_overlay() {
	RS::get_singleton()->canvas_item_clear(overlay_item);
	if (picture.is_null()) {
		_draw_message(atr(ETR("No picture")), false);
	} else {
		const bool has_outline = tool <= TOOL_LINE || (tool <= TOOL_ELLIPSE && !shapes_filled);
		if (pointer_inside && editable && has_outline && !(painting && stroke_straight)) {
			_draw_ring(pointer_position, brush->get_size() * 0.5f * zoom);
		}
		if (hidden_message_time > 0.0) {
			_draw_message(atr(ETR("This layer is hidden.")), true);
		}
	}
	if (has_focus(true)) {
		theme_cache.focus_style->draw(overlay_item, Rect2(Point2(), get_size()));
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
			} else {
				_set_view(zoom, picture_offset + (shown_size - old_size) * 0.5);
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			_set_hidden_message_time(MAX(0.0, hidden_message_time - get_process_delta_time()));
		} break;

		case NOTIFICATION_MOUSE_ENTER:
		case NOTIFICATION_MOUSE_EXIT: {
			pointer_inside = p_what == NOTIFICATION_MOUSE_ENTER;
			queue_redraw();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				cancel_stroke();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			cancel_stroke();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_FOCUS_ENTER:
		case NOTIFICATION_FOCUS_EXIT: {
			queue_redraw();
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
