/**************************************************************************/
/*  bitmask_edit.h                                                        */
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
#include "scene/resources/texture.h"

class StyleBoxFlat;

// Holds up to 128 bit flags for the player to switch (#946).
// Bits are numbered from 1, as in set_collision_layer_value().
class BitmaskEdit : public Control {
	GDCLASS(BitmaskEdit, Control);

	static constexpr int MAX_BIT_COUNT = 128;

	// Bits 1 to 64, the lowest first. The high ones are bits 65 to 128.
	uint64_t value = 0;
	uint64_t high_value = 0;
	// 1 means mixed, the same bit in the value is then 0. Not saved.
	uint64_t mixed_bits = 0;
	uint64_t high_mixed_bits = 0;

	String names_setting;
	PackedStringArray bit_names;

	int32_t first_bit_number = 1; // Above 1 only in the inspector, see set_first_bit_number().
	int32_t bit_count = 32;
	int32_t columns = 8;
	bool names_visible = false;
	bool unnamed_bits_visible = true;
	bool editable = true;

	int hovered_cell = -1; // Its place in Grid::bits.
	int current_bit = 0; // The bit with the frame. Without a cell, it is the first cell.

	// Holding the left mouse button gives every bit on the way the same state.
	bool dragging = false;
	bool drag_state = false;
	Point2 drag_position;

	int touch_index = -1; // The finger on the control.
	int touch_bit = 0; // 0 if lifting the finger switches nothing.
	Point2 touch_position;

	LocalVector<RID> accessibility_cell_elements;

	// The places of the cells. A place counts from 0, row by row.
	struct Grid {
		LocalVector<int> bits; // The numbers of the bits that have a cell.
		LocalVector<float> column_widths;
		float cell_height = 0;
	};

	struct ThemeCache {
		int cell_height = 0;
		int h_separation = 0;
		int v_separation = 0;
		int name_max_width = 0;

		Color font_color;
		Color font_hover_color;
		Color font_on_color;
		Color font_disabled_color;

		Ref<Font> font;
		int font_size = 0;

		Ref<Texture2D> checked_icon;
		Ref<Texture2D> checked_disabled_icon;
		Ref<Texture2D> unchecked_icon;
		Ref<Texture2D> unchecked_disabled_icon;
		Ref<Texture2D> indeterminate_icon;
		Ref<Texture2D> indeterminate_disabled_icon;

		Ref<StyleBox> off_style;
		Ref<StyleBox> hover_style;
		Ref<StyleBox> on_style;
		Ref<StyleBox> mixed_style;
		Ref<StyleBox> disabled_style;
		Ref<StyleBox> on_disabled_style;
		Ref<StyleBox> focus_style;
	} theme_cache;

	bool _is_bit_number_valid(int p_bit_number) const;

	String _get_name_from_setting(int p_bit_number) const;
	// Without the check of the number.
	String _get_name(int p_bit_number) const;
	// What the cell shows: the translated name, or the number.
	String _get_cell_text(int p_bit_number) const;
	LocalVector<int> _get_shown_bits() const;

	float _get_text_width(const String &p_text) const;
	Size2 _get_icon_size() const;
	// The width of a name cell without its text.
	float _get_name_margin() const;
	// Name cells share the room of a wide control, but not in the minimum size.
	Grid _get_grid(bool p_share_room) const;
	Rect2 _get_cell_rect(int p_cell, const Grid &p_grid) const;
	int _get_cell_at(const Point2 &p_position, const Grid &p_grid) const;
	// Empty if the cell already shows everything.
	String _get_cell_tooltip(const Point2 &p_position) const;
	// In the order of the way.
	LocalVector<int> _get_bits_between(const Point2 &p_from, const Point2 &p_to, const Grid &p_grid) const;
	void _set_hovered_cell(int p_cell);

	int _get_current_cell(const Grid &p_grid) const;
	void _set_current_bit(int p_bit_number);
	// Pages with follow_focus only follow the focus from control to control, not inside of one.
	void _scroll_pages_to(const Rect2 &p_cell_rect);
	void _scroll_pages_to_current();
	// For the player: with signals.
	void _switch_bit(int p_bit_number, bool p_on);
	void _toggle_bit(int p_bit_number);

	void _handle_mouse_button(const Ref<InputEventMouseButton> &p_button);
	void _handle_mouse_motion(const Ref<InputEventMouseMotion> &p_motion);
	void _handle_touch(const Ref<InputEventScreenTouch> &p_touch);
	void _handle_touch_drag(const Ref<InputEventScreenDrag> &p_drag);
	void _handle_keys(const Ref<InputEvent> &p_event);
	void _cancel_input();

	void _accessibility_action_click(const Variant &p_data, int p_bit_number);
	void _accessibility_action_focus(const Variant &p_data, int p_bit_number);
	void _update_accessibility();

	void _draw_number_cell(int p_bit_number, const Rect2 &p_rect, bool p_hovered) const;
	void _draw_name_cell(int p_bit_number, const Rect2 &p_rect, bool p_hovered) const;

	void _cells_changed();
	void _project_settings_changed();

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;
	virtual String get_tooltip(const Point2 &p_pos) const override;
	virtual AutoTranslateMode get_tooltip_auto_translate_mode_at(const Point2 &p_at) const override;
	virtual RID get_focused_accessibility_element() const override;

	// Not bound. Empty if the bit has no cell.
	Rect2 get_cell_rect(int p_bit_number) const;
	// Not bound. The bit with the frame, 0 if there is no cell.
	int get_current_bit() const;
	// Not bound. Where the text stands, from the top of a cell.
	float get_text_baseline(float p_cell_height) const;
	// Not bound. The line inside the frame of a number cell that is on. Null if the cell needs none.
	Ref<StyleBoxFlat> get_focus_line_style(int p_bit_number, float p_cell_height) const;
	// Not bound. The parts of a name cell, from its rectangle.
	Rect2 get_icon_rect(const Rect2 &p_cell_rect) const;
	Rect2 get_name_rect(const Rect2 &p_cell_rect) const;

	// Not bound. The first bit that has a cell: the inspector shows high_value from 65 on.
	void set_first_bit_number(int p_bit_number);
	int get_first_bit_number() const;

	void set_bit_count(int p_bit_count);
	int get_bit_count() const;

	void set_columns(int p_columns);
	int get_columns() const;

	void set_bit_names(const PackedStringArray &p_bit_names);
	PackedStringArray get_bit_names() const;

	void set_names_setting(const String &p_names_setting);
	String get_names_setting() const;

	void set_names_visible(bool p_visible);
	bool are_names_visible() const;

	void set_unnamed_bits_visible(bool p_visible);
	bool are_unnamed_bits_visible() const;

	void set_editable(bool p_editable);
	bool is_editable() const;

	String get_bit_name(int p_bit_number) const;

	void set_value(int64_t p_value);
	int64_t get_value() const;

	void set_high_value(int64_t p_high_value);
	int64_t get_high_value() const;

	void set_bit_value(int p_bit_number, bool p_value);
	bool get_bit_value(int p_bit_number) const;

	void set_bit_mixed(int p_bit_number, bool p_mixed);
	bool is_bit_mixed(int p_bit_number) const;

	void show_values(const PackedInt64Array &p_values);

	PackedStringArray get_configuration_warnings() const override;

	BitmaskEdit();
};
