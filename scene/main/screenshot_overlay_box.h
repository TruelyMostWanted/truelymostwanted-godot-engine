/**************************************************************************/
/*  screenshot_overlay_box.h                                              */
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

#include "core/io/image.h"
#include "core/math/math_defs.h"
#include "core/templates/local_vector.h"
#include "scene/resources/text_line.h"

class Font;

// Draws lines of text as a dark box on a picture, with the processor only, so that it works without a window (#959).
// The look is that of a `Label` in a `PanelContainer`, so a scene of the game can look the same.
class ScreenshotOverlayBox {
public:
	static constexpr int MIN_IMAGE_SIDE = 96;

	struct Row {
		String text;
		Ref<TextLine> line;
	};

	// The height of the letters in pixels. It follows the shorter side of the picture.
	static int get_font_size(const Size2i &p_image_size, float p_text_scale);
	// Lines that are too wide go on in the next row. What is higher than `p_max_size` is left out, then the last row ends
	// with dots. With `p_one_line`, the lines are values from left to right, and a new row starts between two of them.
	static LocalVector<Row> make_rows(const Vector<String> &p_lines, const Ref<Font> &p_font, int p_font_size, bool p_one_line, const Size2 &p_max_size);
	// The room for the rows in a box on this picture.
	static Size2 get_max_text_size(const Size2i &p_image_size, int p_font_size);
	static void draw(const Ref<Image> &p_image, const Vector<String> &p_lines, const Ref<Font> &p_font, float p_text_scale, bool p_one_line, Corner p_corner);
};
