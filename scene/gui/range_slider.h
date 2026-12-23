/**************************************************************************/
/*  range_slider.h                                                        */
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

#include "scene/gui/interval.h"
#include "scene/gui/slider.h"

// Draws the two values of `Interval` as handles on one track and lets a player move them (#1316).
class RangeSlider : public Interval {
	GDCLASS(RangeSlider, Interval);

	enum Part {
		PART_NONE,
		PART_UNDECIDED, // The handles overlap: the first movement picks one.
		PART_LOWER,
		PART_UPPER,
		PART_BOTH,
	};

	struct Drag {
		double pointer_before = 0.0; // Along the slider, in pixels.
		double lower_before = 0.0;
		double upper_before = 0.0;
		Part part = PART_NONE;
		bool active = false;
	} drag;

	double custom_arrow_step = 0.0;
	int tick_count = 0;
	Slider::TickPosition ticks_position = Slider::TICK_POSITION_BOTTOM_RIGHT;
	bool editable = true;
	bool scrollable = true;
	bool ticks_on_borders = false;

	Orientation orientation = VERTICAL;
	Point2 pointer;
	bool pointer_inside = false;
	int finger = -1; // The finger that drags, if touch does not arrive as mouse events.

	bool focus_on_upper = false; // The handle that the keys move.
	StringName held_action; // The direction held on a gamepad, which sends no echo events.
	double held_delay = 0.0;
	bool held_up = false;

	RID accessibility_handles[2]; // The lower and the upper handle.

	struct ThemeCache {
		Ref<StyleBox> slider;
		Ref<StyleBox> grabber_area;
		Ref<StyleBox> grabber_area_highlight;
		Ref<StyleBox> focus;

		Ref<Texture2D> grabber;
		Ref<Texture2D> grabber_highlight;
		Ref<Texture2D> grabber_disabled;
		Ref<Texture2D> tick;

		int center_grabber = 0;
		int grab_area_size = 0;
		int grabber_max_size = 0;
		int grabber_offset = 0;
		int tick_max_size = 0;
		int tick_offset = 0;

		Ref<AudioStream> drag_ended_sound;
		Ref<AudioStream> drag_started_sound;
		Ref<AudioStream> focus_sound;
		Ref<AudioStream> value_change_rejected_sound;
		Ref<AudioStream> value_changed_sound;
	} theme_cache;

	Variant _get_slider_theme_item(Theme::DataType p_type, const StringName &p_name) const;

	double _along(const Size2 &p_size) const { return orientation == VERTICAL ? p_size.y : p_size.x; }
	double _across(const Size2 &p_size) const { return orientation == VERTICAL ? p_size.x : p_size.y; }
	Rect2i _make_rect(int p_along, int p_across, int p_length, int p_thickness) const;
	bool _is_mirrored() const;
	Size2 _get_grabber_size() const;
	double _get_track_length() const;
	double _get_center(double p_value) const;
	double _get_ratio(double p_along) const;
	Rect2i _get_handle_rect(double p_value) const;
	Rect2 _get_grab_rect(double p_value) const;
	bool _is_upper_nearer(double p_along, bool p_upper_if_equal) const;
	Part _get_part(const Point2 &p_position) const;

	void _set_pointer(const Point2 &p_position);
	void _press(const Point2 &p_position);
	void _drag_to(const Point2 &p_position);
	void _drag_both(double p_along);
	void _end_drag();
	double _get_arrow_target(double p_value, bool p_up) const;
	double _get_arrow_distance(double p_value) const;
	void _set_handle(bool p_upper, double p_value, bool p_play_sound = true);
	void _move_handle(bool p_upper, bool p_up, bool p_play_sound = true);
	void _shift_both(double p_lower, double p_upper, double p_shift);
	void _move_both(bool p_up);
	void _set_focused_handle(bool p_upper);
	void _switch_focused_handle(bool p_upper);
	bool _handle_action(const Ref<InputEvent> &p_event);
	void _repeat_held_action();

	void _update_accessibility();
	void _accessibility_action_focus(const Variant &p_data, bool p_upper);
	void _accessibility_action_move(const Variant &p_data, bool p_upper, bool p_up);
	void _accessibility_action_set_value(const Variant &p_data, bool p_upper);

	void _draw_ticks();
	void _draw_slider();

protected:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	virtual Size2 get_minimum_size() const override;
	virtual RID get_focused_accessibility_element() const override;

	void set_custom_arrow_step(double p_step);
	double get_custom_arrow_step() const;
	void set_editable(bool p_editable);
	bool is_editable() const;
	void set_scrollable(bool p_scrollable);
	bool is_scrollable() const;
	void set_tick_count(int p_count);
	int get_tick_count() const;
	void set_ticks_on_borders(bool p_enabled);
	bool get_ticks_on_borders() const;
	void set_ticks_position(Slider::TickPosition p_position);
	Slider::TickPosition get_ticks_position() const;

	bool is_dragging() const;
	Ref<AudioStream> get_focus_sound() const;

	RangeSlider(Orientation p_orientation = VERTICAL);
};

class HRangeSlider : public RangeSlider {
	GDCLASS(HRangeSlider, RangeSlider);

public:
	HRangeSlider() :
			RangeSlider(HORIZONTAL) { set_v_size_flags(SIZE_SHRINK_BEGIN); }
};

class VRangeSlider : public RangeSlider {
	GDCLASS(VRangeSlider, RangeSlider);

public:
	VRangeSlider() :
			RangeSlider(VERTICAL) { set_h_size_flags(SIZE_SHRINK_BEGIN); }
};
