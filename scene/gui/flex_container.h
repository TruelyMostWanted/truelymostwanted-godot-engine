/**************************************************************************/
/*  flex_container.h                                                      */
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

#include "scene/gui/container.h"

// Lays out its children on lines like a CSS flexbox: grow, shrink, basis, wrap, justify and align.
class FlexContainer : public Container {
	GDCLASS(FlexContainer, Container);

public:
	enum DirectionMode {
		DIRECTION_ROW,
		DIRECTION_ROW_REVERSE,
		DIRECTION_COLUMN,
		DIRECTION_COLUMN_REVERSE,
	};
	enum WrapMode {
		WRAP_NONE,
		WRAP_WRAP,
		WRAP_REVERSE,
	};
	enum JustifyMode {
		JUSTIFY_START,
		JUSTIFY_CENTER,
		JUSTIFY_END,
		JUSTIFY_SPACE_BETWEEN,
		JUSTIFY_SPACE_AROUND,
		JUSTIFY_SPACE_EVENLY,
	};
	enum AlignMode {
		ALIGN_START,
		ALIGN_CENTER,
		ALIGN_END,
		ALIGN_STRETCH,
	};

private:
	DirectionMode direction = DIRECTION_ROW;
	WrapMode wrap = WRAP_NONE;
	JustifyMode justify = JUSTIFY_START;
	AlignMode align_items = ALIGN_STRETCH;

	int cached_line_count = 0;
	int cached_cross_size = 0;

	struct ThemeCache {
		int gap = 0;
		int line_gap = 0;
	} theme_cache;

	void _resort();

protected:
	// The values one layout needs. A derived class can hand in others than its own properties, see _get_used_layout().
	struct FlexLayout {
		DirectionMode direction = DIRECTION_ROW;
		WrapMode wrap = WRAP_NONE;
		JustifyMode justify = JUSTIFY_START;
		AlignMode align_items = ALIGN_STRETCH;
		int gap = 0;
		int line_gap = 0;

		bool is_vertical() const { return direction == DIRECTION_COLUMN || direction == DIRECTION_COLUMN_REVERSE; }
	};

	// The sizes of the visible children, measured once and good for every layout. x counts for a row, y for a column.
	struct FlexContent {
		int count = 0;
		Size2 main_sum; // All children behind each other, without gaps.
		Size2 main_max; // The longest child along the direction.
		Size2 cross_max; // The largest child across the direction.
	};

	FlexLayout _get_own_layout() const;
	virtual FlexLayout _get_used_layout() const; // Places and measures the children.

	FlexContent _measure_content(bool p_use_desired_sizes) const;
	// p_lines_size: the size of all lines across the direction, only used with line breaks.
	static Size2 _get_layout_size(const FlexLayout &p_layout, const FlexContent &p_content, real_t p_lines_size);
	real_t _get_lines_size() const { return cached_cross_size; }

	void _notification(int p_what);
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	static void _bind_methods();

public:
	void set_direction(DirectionMode p_direction);
	DirectionMode get_direction() const;

	void set_wrap(WrapMode p_wrap);
	WrapMode get_wrap() const;

	void set_justify(JustifyMode p_justify);
	JustifyMode get_justify() const;

	void set_align_items(AlignMode p_align_items);
	AlignMode get_align_items() const;

	void set_gap(int p_gap);
	int get_gap() const;
	void set_line_gap(int p_line_gap);
	int get_line_gap() const;

	int get_line_count() const;

	virtual Size2 get_minimum_size() const override;
	virtual Size2 get_desired_size() const override;

	virtual Vector<int> get_allowed_size_flags_horizontal() const override;
	virtual Vector<int> get_allowed_size_flags_vertical() const override;

	FlexContainer() {}
};

VARIANT_ENUM_CAST(FlexContainer::DirectionMode);
VARIANT_ENUM_CAST(FlexContainer::WrapMode);
VARIANT_ENUM_CAST(FlexContainer::JustifyMode);
VARIANT_ENUM_CAST(FlexContainer::AlignMode);
