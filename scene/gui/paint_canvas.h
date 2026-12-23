/**************************************************************************/
/*  paint_canvas.h                                                        */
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

#pragma once

#include "scene/gui/control.h"
#include "scene/resources/paint_brush.h"
#include "scene/resources/paint_picture.h"

class DrawableTexture2D;
class ImageTexture;
class PaintStroke;

// Shows a picture at any zoom and turns input into painting. It has no buttons and keeps no undo.
class PaintCanvas : public Control {
	GDCLASS(PaintCanvas, Control);

public:
	enum Tool {
		TOOL_BRUSH,
		TOOL_ERASER,
		TOOL_LINE,
		TOOL_RECTANGLE,
		TOOL_ELLIPSE,
		TOOL_FILL,
		TOOL_PICK_COLOR,
		TOOL_MAX,
	};

	static constexpr float MIN_ZOOM = 0.05f;
	static constexpr float MAX_ZOOM = 64.0f;

private:
	enum InputKind {
		INPUT_POINTER, // Mouse or pen, with the ring.
		INPUT_TOUCH,
		INPUT_KEYS, // Keyboard or gamepad, with the crosshair.
	};

	Ref<PaintPicture> picture;
	Ref<PaintBrush> brush;
	Color color = Color(0, 0, 0, 1);
	Tool tool = TOOL_BRUSH;
	int32_t active_layer = 0;
	float fill_tolerance = 0.0f;
	float zoom = 1.0f;
	bool shapes_filled = false;
	bool editable = true;

	Point2 picture_offset; // The top left corner of the picture in this control.
	Size2 shown_size; // Of this control, to keep the middle in the middle when it grows.
	Vector2i shown_picture_size;
	bool whole_picture_shown = false; // Until the view is changed. As long, the picture is fitted into every new size.

	Ref<DrawableTexture2D> texture; // Takes over only the changed parts of the picture.
	Ref<ImageTexture> checker_texture;
	RID picture_item; // An own item, because only the picture is sharp or smooth, whatever the control has.
	RID overlay_item; // Everything above the picture.

	// What the player is painting. It keeps the tool and the layer it began with.
	bool painting = false;
	Tool stroke_tool = TOOL_BRUSH;
	bool stroke_straight = false; // Drawn again as a whole with every move: all shapes, and a brush with Shift.
	bool stroke_even = false;
	bool stroke_by_keys = false;
	Vector2 stroke_start; // In pixels of the picture, as `stroke_end`.
	Vector2 stroke_end;
	Ref<PaintLayer> stroke_layer;
	Ref<Image> stroke_image_before;
	Rect2i stroke_region; // Everything that has changed since the beginning.
	PaintStroke *growing_stroke = nullptr;

	Point2 pointer_position;
	bool pointer_inside = false;
	double hidden_message_time = 0.0; // Seconds until it disappears.

	InputKind input_kind = INPUT_POINTER;
	bool moving_view = false; // With the middle button, or Space and the left one.
	HashMap<int, Point2> touches;
	bool touch_click = false; // Fill and pick color wait until the finger is lifted, a second one may still come.
	bool touch_blocked = false; // After a second finger, until all are lifted.

	Vector2 crosshair = Vector2(-1, -1); // In pixels of the picture, negative until it is needed.
	bool crosshair_centered = false; // Until it is moved. As long, it stays in the middle when the control gets another size.
	bool held_directions[4] = {}; // Left, right, up, down.
	bool held_directions_move_view = false;
	double held_time = 0.0;
	Vector2 left_stick;
	Vector2 right_stick;

	struct ThemeCache {
		Ref<StyleBox> panel_style;
		Ref<StyleBox> focus_style;
		Color checker_light_color;
		Color checker_dark_color;
		Color outline_color;
		Color outline_shadow_color;
		Ref<Font> font;
		int font_size = 0;
	} theme_cache;

	void _settings_changed();
	void _layers_changed();
	void _texture_changed();
	void _update_checker_texture();
	void _set_view(float p_zoom, const Point2 &p_offset);
	void _zoom_at(float p_factor, const Point2 &p_canvas_position);
	void _move_view(const Vector2 &p_distance);
	Vector2 _get_picture_point(const Vector2 &p_canvas_position) const;

	void _begin_stroke(const Vector2 &p_point, bool p_shift);
	void _move_stroke(const Vector2 &p_point, bool p_shift);
	void _finish_stroke();
	void _clear_stroke();
	void _update_straight_stroke();
	void _stroke_region_changed(const Rect2i &p_region);
	void _pick_color(const Vector2 &p_point);
	void _set_hidden_message_time(double p_time);

	bool _mouse_input(const Ref<InputEventMouse> &p_event);
	bool _touch_pressed(const Ref<InputEventScreenTouch> &p_event);
	bool _touch_dragged(const Ref<InputEventScreenDrag> &p_event);
	bool _gesture_input(const Ref<InputEventGesture> &p_event);
	bool _stick_input(const Ref<InputEventJoypadMotion> &p_event);
	bool _button_input(const Ref<InputEvent> &p_event);
	void _release_keys();
	void _update_processing();
	void _process_keys(double p_delta);
	void _center_crosshair();
	void _use_keys();
	void _move_crosshair(const Vector2 &p_distance);
	String _get_state_text() const;

	void _draw_message(const String &p_text, bool p_box);
	void _draw_ring(const Point2 &p_center, float p_radius);
	void _draw_crosshair();
	void _draw_overlay();

protected:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	void set_picture(const Ref<PaintPicture> &p_picture);
	Ref<PaintPicture> get_picture() const { return picture; }
	void set_brush(const Ref<PaintBrush> &p_brush);
	Ref<PaintBrush> get_brush() const { return brush; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_tool(Tool p_tool);
	Tool get_tool() const { return tool; }
	void set_active_layer(int p_active_layer);
	int get_active_layer() const { return active_layer; }
	void set_fill_tolerance(float p_fill_tolerance);
	float get_fill_tolerance() const { return fill_tolerance; }
	void set_shapes_filled(bool p_shapes_filled);
	bool are_shapes_filled() const { return shapes_filled; }
	void set_editable(bool p_editable);
	bool is_editable() const { return editable; }
	void set_zoom(float p_zoom);
	float get_zoom() const { return zoom; }

	Vector2i get_picture_position(const Vector2 &p_canvas_position) const;
	void show_whole_picture();
	void cancel_stroke();
	bool is_painting() const { return painting; } // For PaintEditor, not bound.

	static String get_tool_name(Tool p_tool); // In English, for PaintToolbar too.

	virtual Size2 get_minimum_size() const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;

	PaintCanvas();
	~PaintCanvas();
};

VARIANT_ENUM_CAST(PaintCanvas::Tool);
