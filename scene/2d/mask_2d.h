/**************************************************************************/
/*  mask_2d.h                                                             */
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

#include "scene/2d/canvas_group.h"
#include "scene/resources/material.h"
#include "scene/resources/texture.h"

class Mask2D : public CanvasGroup {
	GDCLASS(Mask2D, CanvasGroup)

public:
	enum MaskMode {
		MASK_MODE_ALPHA,
		MASK_MODE_INVERTED_ALPHA,
		MASK_MODE_LUMINANCE,
		MASK_MODE_INVERTED_LUMINANCE,
	};

private:
	static Ref<Shader> mask_shader;

	Ref<Texture2D> mask;
	MaskMode mask_mode = MASK_MODE_ALPHA;
	Transform2D mask_transform;
	Ref<ShaderMaterial> mask_material;

	void _update_material_parameters();
	void _mask_changed();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	static void finish_shaders();

	virtual void set_material(const Ref<Material> &p_material) override;
	Ref<ShaderMaterial> get_mask_material() const; // Not bound, for tests.

	void set_mask(const Ref<Texture2D> &p_mask);
	Ref<Texture2D> get_mask() const;

	void set_mode(MaskMode p_mode);
	MaskMode get_mode() const;

	void set_mask_transform(const Transform2D &p_transform);
	Transform2D get_mask_transform() const;

	Mask2D();
};

VARIANT_ENUM_CAST(Mask2D::MaskMode);
