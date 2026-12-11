/**************************************************************************/
/*  file_data_style.h                                                     */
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

#include "core/math/color.h"
#include "scene/resources/style_box_flat.h"

// The look of the data file UI of the mock-ups (Planned: Version 0.3.3): flat panels, a blue accent for the active part,
// an amber bar for a locked text. The colors of the default dark theme, in one place; sizes are given in unscaled pixels and
// scaled by the caller with EDSCALE.
namespace FileDataStyle {
static const Color BUTTON = Color::html("363d4a"); // .btn, .seg span
static const Color ACCENT = Color::html("3d6fc4"); // .seg span.on, .btn.pri
static const Color BORDER = Color::html("171b21");
static const Color PANEL_HEADER = Color::html("21262e"); // .title
static const Color PANEL = Color::html("2a303b"); // .dock, .insp
static const Color ROW_LINE = Color::html("1f242c");
static const Color NOTICE_BACKGROUND = Color::html("4a3d1f"); // .bar
static const Color NOTICE_TEXT = Color::html("ffd98a");
static const Color TEXT = Color::html("e6e9ef");
static const Color TEXT_LABEL = Color::html("aeb6c4");
static const Color TEXT_DIM = Color::html("8d96a5");
static const Color TABLE_HEADER = Color::html("232831");
static const Color TABLE_EVEN = Color::html("272d37");
static const Color TABLE_NUMBER = Color::html("a5d6a7");
static const Color TABLE_ROW_NUMBER = Color::html("6f7888");

inline Ref<StyleBoxFlat> make_box(const Color &p_color, float p_scale, int p_margin_h = 0, int p_margin_v = 0, int p_radius = 0, const Color &p_border = Color(), int p_border_width = 0) {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(p_color);
	box->set_content_margin(SIDE_LEFT, p_margin_h * p_scale);
	box->set_content_margin(SIDE_RIGHT, p_margin_h * p_scale);
	box->set_content_margin(SIDE_TOP, p_margin_v * p_scale);
	box->set_content_margin(SIDE_BOTTOM, p_margin_v * p_scale);
	box->set_corner_radius_all(p_radius * p_scale);
	if (p_border_width > 0) {
		box->set_border_color(p_border);
		box->set_border_width_all(p_border_width * p_scale);
	}
	return box;
}
} // namespace FileDataStyle
