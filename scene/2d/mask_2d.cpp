/**************************************************************************/
/*  mask_2d.cpp                                                           */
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

#include "mask_2d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

Ref<Shader> Mask2D::mask_shader;

static const char *MASK_2D_SHADER_CODE = R"(
shader_type canvas_item;
render_mode unshaded;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;
uniform sampler2D mask_texture : filter_linear, repeat_disable;
uniform bool has_mask = false;
uniform int mask_mode = 0;
uniform vec2 inverse_x = vec2(1.0, 0.0);
uniform vec2 inverse_y = vec2(0.0, 1.0);
uniform vec2 inverse_origin = vec2(0.0);

varying vec2 local_position;

void vertex() {
	local_position = VERTEX;
}

void fragment() {
	vec4 c = textureLod(screen_texture, SCREEN_UV, 0.0);
	if (c.a > 0.0001) {
		c.rgb /= c.a;
	}
	if (has_mask) {
		vec2 p = inverse_x * local_position.x + inverse_y * local_position.y + inverse_origin;
		vec2 uv = p / vec2(textureSize(mask_texture, 0));
		vec4 t = textureLod(mask_texture, uv, 0.0);
		bool inverted = mask_mode == 1 || mask_mode == 3;
		bool inside = uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0;
		float m = mask_mode < 2 ? t.a : dot(t.rgb, vec3(0.2126, 0.7152, 0.0722)) * t.a;
		if (inverted) {
			m = inside ? 1.0 - m : 1.0;
		} else {
			m = inside ? m : 0.0;
		}
		c.a *= m;
	}
	COLOR *= c;
}
)";

void Mask2D::finish_shaders() {
	mask_shader.unref();
}

void Mask2D::_update_material_parameters() {
	if (mask_material.is_null()) {
		return;
	}
	const Transform2D inv = mask_transform.affine_inverse();
	mask_material->set_shader_parameter("mask_texture", mask);
	mask_material->set_shader_parameter("has_mask", mask.is_valid());
	mask_material->set_shader_parameter("mask_mode", (int)mask_mode);
	mask_material->set_shader_parameter("inverse_x", inv.columns[0]);
	mask_material->set_shader_parameter("inverse_y", inv.columns[1]);
	mask_material->set_shader_parameter("inverse_origin", inv.columns[2]);
}

void Mask2D::set_material(const Ref<Material> &p_material) {
	// The node owns its material; keep the internal one.
	WARN_PRINT_ONCE("Mask2D uses its own material, set the material on the children instead. The material is ignored.");
}

Ref<ShaderMaterial> Mask2D::get_mask_material() const {
	return mask_material;
}

void Mask2D::_mask_changed() {
	queue_redraw();
}

void Mask2D::set_mask(const Ref<Texture2D> &p_mask) {
	if (mask == p_mask) {
		return;
	}
	const Callable changed = callable_mp(this, &Mask2D::_mask_changed);
	if (mask.is_valid()) {
		mask->disconnect_changed(changed);
	}
	mask = p_mask;
	if (mask.is_valid()) {
		mask->connect_changed(changed);
	}
	_update_material_parameters();
	queue_redraw();
}

Ref<Texture2D> Mask2D::get_mask() const {
	return mask;
}

void Mask2D::set_mode(MaskMode p_mode) {
	ERR_FAIL_INDEX((int)p_mode, 4);
	mask_mode = p_mode;
	_update_material_parameters();
	queue_redraw();
}

Mask2D::MaskMode Mask2D::get_mode() const {
	return mask_mode;
}

void Mask2D::set_mask_transform(const Transform2D &p_transform) {
	ERR_FAIL_COND_MSG(!p_transform.is_finite() || p_transform.determinant() == 0.0f, "Mask2D mask_transform must be invertible (no zero scale).");
	mask_transform = p_transform;
	_update_material_parameters();
	queue_redraw();
}

Transform2D Mask2D::get_mask_transform() const {
	return mask_transform;
}

void Mask2D::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "material") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void Mask2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mask", "mask"), &Mask2D::set_mask);
	ClassDB::bind_method(D_METHOD("get_mask"), &Mask2D::get_mask);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &Mask2D::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &Mask2D::get_mode);
	ClassDB::bind_method(D_METHOD("set_mask_transform", "mask_transform"), &Mask2D::set_mask_transform);
	ClassDB::bind_method(D_METHOD("get_mask_transform"), &Mask2D::get_mask_transform);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mask", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_mask", "get_mask");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Alpha,Inverted Alpha,Luminance,Inverted Luminance"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM2D, "mask_transform", PROPERTY_HINT_NONE, "suffix:px"), "set_mask_transform", "get_mask_transform");

	BIND_ENUM_CONSTANT(MASK_MODE_ALPHA);
	BIND_ENUM_CONSTANT(MASK_MODE_INVERTED_ALPHA);
	BIND_ENUM_CONSTANT(MASK_MODE_LUMINANCE);
	BIND_ENUM_CONSTANT(MASK_MODE_INVERTED_LUMINANCE);
}

Mask2D::Mask2D() {
	if (mask_shader.is_null()) {
		mask_shader.instantiate();
		mask_shader->set_code(MASK_2D_SHADER_CODE);
	}
	mask_material.instantiate();
	mask_material->set_shader(mask_shader);
	RS::get_singleton()->canvas_item_set_material(get_canvas_item(), mask_material->get_rid());
	_update_material_parameters();
}
