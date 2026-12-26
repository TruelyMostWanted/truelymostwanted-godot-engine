/**************************************************************************/
/*  paint_layer.h                                                         */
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
#include "core/io/resource.h"

class PaintBrush;

// The pixels of one layer. It does not know its picture or the other layers.
class PaintLayer : public Resource {
	GDCLASS(PaintLayer, Resource);
	friend class PaintStep; // Puts single blocks of pixels back.
	friend class PaintStroke; // Mixes a stroke that is still growing.

	Ref<Image> image; // Null or RGBA8 without mipmaps. Never handed out, only copies.
	float opacity = 1.0f;
	bool visible = true;

	Rect2i _find_changed_region(const Ref<Image> &p_new_image) const;
	void _emit_region_changed(const Rect2i &p_region);
	void _paint_stroke(const PackedVector2Array &p_points, const Color &p_color, const Ref<PaintBrush> &p_brush, bool p_erase);

protected:
	static void _bind_methods();

public:
	virtual void reset_state() override; // Before the resource is loaded again in place.

	void set_image(const Ref<Image> &p_image);
	Ref<Image> get_image() const;

	void set_opacity(float p_opacity);
	float get_opacity() const { return opacity; }

	void set_visible(bool p_visible);
	bool is_visible() const { return visible; }

	void draw_stroke(const PackedVector2Array &p_points, const Color &p_color, const Ref<PaintBrush> &p_brush);
	void erase_stroke(const PackedVector2Array &p_points, const Ref<PaintBrush> &p_brush);
	void draw_rectangle(const Rect2i &p_rect, const Color &p_color, const Ref<PaintBrush> &p_brush);
	void draw_ellipse(const Rect2i &p_rect, const Color &p_color, const Ref<PaintBrush> &p_brush);
	void fill_rectangle(const Rect2i &p_rect, const Color &p_color);
	void fill_ellipse(const Rect2i &p_rect, const Color &p_color);
	void fill_area(const Vector2i &p_position, const Color &p_color, float p_tolerance = 0.0f);

	// For the canvas, not bound: takes back what was painted in the region. The image is an earlier copy of this layer.
	void restore_region(const Ref<Image> &p_image, const Rect2i &p_region);
};

struct DabMask;
class StrokeCoverage;

// A stroke that grows while the player draws it. With the same points, it gives the same pixels as draw_stroke().
class PaintStroke {
	Ref<PaintLayer> layer;
	Ref<Image> image_before;
	DabMask *mask = nullptr;
	StrokeCoverage *coverage = nullptr;
	Color color;
	float strength = 1.0f;
	bool erase = false;

	void _mix_new_dabs();

public:
	bool start(const Ref<PaintLayer> &p_layer, const Vector2 &p_point, const Color &p_color, const Ref<PaintBrush> &p_brush, bool p_erase);
	void add_point(const Vector2 &p_point);
	void finish();

	PaintStroke() {}
	PaintStroke(const PaintStroke &) = delete;
	PaintStroke &operator=(const PaintStroke &) = delete;
	~PaintStroke();
};
