/**************************************************************************/
/*  paint_brush.h                                                         */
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

#include "core/io/resource.h"
#include "scene/resources/texture.h"

// How a brush looks. Only data: the color is an argument of the painting methods.
class PaintBrush : public Resource {
	GDCLASS(PaintBrush, Resource);

	Ref<Texture2D> tip;
	int32_t size = 8;
	float hardness = 1.0f;
	float opacity = 1.0f;
	float spacing = 0.25f;

protected:
	static void _bind_methods();

public:
	static constexpr int MIN_SIZE = 1;
	static constexpr int MAX_SIZE = 512;
	static constexpr float MIN_SPACING = 0.05f;
	static constexpr float MAX_SPACING = 10.0f;

	void set_tip(const Ref<Texture2D> &p_tip);
	Ref<Texture2D> get_tip() const { return tip; }

	void set_size(int p_size);
	int get_size() const { return size; }

	void set_hardness(float p_hardness);
	float get_hardness() const { return hardness; }

	void set_opacity(float p_opacity);
	float get_opacity() const { return opacity; }

	void set_spacing(float p_spacing);
	float get_spacing() const { return spacing; }
};
