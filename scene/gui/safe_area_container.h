/**************************************************************************/
/*  safe_area_container.h                                                 */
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

// Gives its children the part of its rectangle that no notch, round corner or system bar covers.
class SafeAreaContainer : public Container {
	GDCLASS(SafeAreaContainer, Container);

public:
	enum SafeSide {
		SAFE_SIDE_LEFT = 1 << SIDE_LEFT,
		SAFE_SIDE_TOP = 1 << SIDE_TOP,
		SAFE_SIDE_RIGHT = 1 << SIDE_RIGHT,
		SAFE_SIDE_BOTTOM = 1 << SIDE_BOTTOM,
	};

private:
	static constexpr int ALL_SAFE_SIDES = SAFE_SIDE_LEFT | SAFE_SIDE_TOP | SAFE_SIDE_RIGHT | SAFE_SIDE_BOTTOM;

	float safe_margins[4] = {}; // By Side, in the units of this container.
	BitField<SafeSide> safe_sides = ALL_SAFE_SIDES;

	void _update_safe_margins();
	void _window_changed();
	void _orientation_changed(int p_orientation);
	Size2 _get_margins_size() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The distances of debug/safe_area/test_margins by Side, in the pixels of the window. Always 0 on a phone and in an exported game.
	static Vector4i get_test_margins();
	// The same calculation for every platform. The safe area is counted from the corner of the screen, the screen and the window from the corner of the desktop.
	static Vector4i calculate_covered_margins(const Rect2i &p_safe_area, const Rect2i &p_screen, const Rect2i &p_window);
	// The pixels that a notch, round corner or system bar covers at each Side of the window.
	static Vector4i get_covered_margins(const Window *p_window);

	void set_safe_sides(BitField<SafeSide> p_safe_sides);
	BitField<SafeSide> get_safe_sides() const { return safe_sides; }

	float get_safe_margin(Side p_side) const;

	virtual Size2 get_minimum_size() const override;
	virtual Size2 get_desired_size() const override;
	virtual Size2 get_inner_combined_maximum_size() const override;

	virtual Vector<int> get_allowed_size_flags_horizontal() const override;
	virtual Vector<int> get_allowed_size_flags_vertical() const override;

	SafeAreaContainer();
};

VARIANT_BITFIELD_CAST(SafeAreaContainer::SafeSide);
