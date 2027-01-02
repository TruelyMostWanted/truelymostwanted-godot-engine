/**************************************************************************/
/*  texture_path_2d.h                                                     */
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

#include "scene/2d/line_2d.h"

class Path2D;

// A texture band along the Path2D above it. Its points are the baked points of the curve.
class TexturePath2D : public Line2D {
	GDCLASS(TexturePath2D, Line2D);

	double scroll_offset = 0.0;
	double autoscroll = 0.0;
	Path2D *path = nullptr;
	// The triangles while only the texture moves, from the second such frame on.
	LineBuilder *kept = nullptr;
	float built_aspect = 1.0;

	void _update_points();
	void _update_processing();
	bool _has_new_tiles() const;
	void _texture_changed();
	void _free_kept();

protected:
	virtual void _draw() override;

	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	// Called by the Path2D when its curve has changed.
	void path_changed();
	// The texture coordinates of a band that only scrolls. Empty if it is built again with the next change.
	Vector<Vector2> get_scrolled_uvs() const;

	virtual void set_width(float p_width) override;
	virtual void set_texture(const Ref<Texture2D> &p_texture) override;

	void set_scroll_offset(double p_offset);
	double get_scroll_offset() const;

	void set_autoscroll(double p_speed);
	double get_autoscroll() const;

	PackedStringArray get_configuration_warnings() const override;

	TexturePath2D();
	~TexturePath2D();
};
