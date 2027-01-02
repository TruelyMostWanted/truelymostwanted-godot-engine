/**************************************************************************/
/*  light_beam_2d.cpp                                                     */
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

#include "light_beam_2d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/2d/light_2d.h"
#include "scene/main/viewport.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

static constexpr float MAX_ANGLE = 75.0f;
static constexpr float MAX_SIZE = 1.0e6f; // Far beyond every screen, and the rectangle stays finite.

const char *const LightBeam2D::uniform_names[UNIFORM_MAX] = {
	"density",
	"length",
	"angle",
	"start_width",
	"color",
	"length_falloff",
	"radial_falloff",
	"dust_amount",
	"dust_scale",
	"dust_velocity",
};

// A number that is not finite counts as the lowest one.
static float _light_beam_2d_limit(float p_value, float p_min, float p_max = MAX_SIZE) {
	return Math::is_finite(p_value) ? CLAMP(p_value, p_min, p_max) : p_min;
}

RID LightBeam2D::_get_look(bool p_below_lamp, bool p_with_dust) {
	Ref<ShaderMaterial> &look = looks[p_below_lamp][p_with_dust];
	if (look.is_null()) {
		String code = "shader_type canvas_item;\n";
		if (p_below_lamp) {
			code += "#define BELOW_LAMP\n";
		}
		if (p_with_dust) {
			code += "#define USE_DUST\n";
		}
		code += R"(
// Premultiplied with an alpha of 0: the light is only added, and a transparent background stays transparent.
#ifdef BELOW_LAMP
render_mode blend_premul_alpha;
#else
render_mode unshaded, blend_premul_alpha;
#endif

instance uniform float density = 0.3;
#ifndef BELOW_LAMP
instance uniform float length = 300.0;
instance uniform float angle = 0.0;
instance uniform float start_width = 20.0;
instance uniform float length_falloff = 1.0;
instance uniform float radial_falloff = 0.5;
#endif
#ifdef USE_DUST
instance uniform float dust_amount = 0.0;
instance uniform float dust_scale = 64.0;
instance uniform vec2 dust_velocity = vec2(0.0);
#endif

varying flat vec4 tint;
varying vec2 point;
varying vec2 world_point;
#ifdef BELOW_LAMP
varying flat vec2 lamp_position;
varying flat float lamp_tolerance;
#endif

#ifdef USE_DUST
float get_random(vec2 cell) {
	vec3 p = fract(cell.xyx * 0.1031);
	p += dot(p, p.yzx + 33.33);
	return fract((p.x + p.y) * p.z);
}

float get_noise(vec2 at) {
	vec2 cell = floor(at);
	vec2 weight = at - cell;
	weight = weight * weight * (3.0 - 2.0 * weight);
	float top = mix(get_random(cell), get_random(cell + vec2(1.0, 0.0)), weight.x);
	float bottom = mix(get_random(cell + vec2(0.0, 1.0)), get_random(cell + vec2(1.0, 1.0)), weight.x);
	return mix(top, bottom, weight.y);
}
#endif

// The clouds stay in the world, the beam sweeps through them.
float get_dust(vec2 at, float time) {
#ifdef USE_DUST
	vec2 cloud_point = (at - dust_velocity * time) / dust_scale;
	// Each layer is turned another way, so no squares are seen.
	float clouds = 0.55 * get_noise(mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * cloud_point * 1.7);
	clouds += 0.3 * get_noise(mat2(vec2(0.28, 0.96), vec2(-0.96, 0.28)) * cloud_point * 3.3 + 9.0);
	clouds += 0.15 * get_noise(cloud_point * 6.9 + 23.0);
	return mix(1.0, 0.3 + 1.7 * smoothstep(0.25, 0.8, clouds), dust_amount);
#else
	return 1.0;
#endif
}

void vertex() {
	tint = COLOR;
	point = VERTEX;
	world_point = (MODEL_MATRIX * vec4(VERTEX, 0.0, 1.0)).xy;
#ifdef BELOW_LAMP
	lamp_position = (CANVAS_MATRIX * MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xy;
	// Pixel snapping and physics interpolation move the beam, but not the lamp, by up to this much.
	lamp_tolerance = 1.5 * distance(CANVAS_MATRIX[0].xy, vec2(0.0));
#endif
}

#ifdef BELOW_LAMP
void fragment() {
	COLOR = vec4(0.0); // No light of its own.
}

// Runs once for every lamp in reach. The renderer cuts the shadow out of the result.
void light() {
	LIGHT = vec4(0.0);
	if (!LIGHT_IS_DIRECTIONAL && distance(LIGHT_POSITION.xy, lamp_position) < lamp_tolerance) {
		vec3 from_lamp = max(LIGHT_COLOR.rgb * LIGHT_COLOR.a * LIGHT_ENERGY, vec3(0.0)); // Color, shape and pattern.
		LIGHT = vec4(from_lamp * tint.rgb * tint.a * density * get_dust(world_point, TIME), 1.0);
	}
	SHADOW_MODULATE = vec4(0.0); // A colored shadow does not tint the beam.
}
#else
void fragment() {
	float along = point.x / length; // 0 at the start, 1 at the end.
	float half_width = max(start_width * 0.5 + point.x * tan(radians(angle)), 0.0001);
	float side = point.y / half_width; // 0 in the middle, 1 and -1 at the sides.
	float rest = clamp(1.0 - along, 0.0, 1.0);

	float strength = 1.0 - smoothstep(0.98 - 0.95 * radial_falloff, 1.0, abs(side));
	strength *= pow(max(rest, 0.0001), length_falloff) * clamp(rest * 10.0, 0.0, 1.0); // The end is always soft.
	strength *= density * get_dust(world_point, TIME);

	// The picture gets wider with the beam. It can be a part of a larger one.
	vec2 half_pixel = min(TEXTURE_PIXEL_SIZE * 0.5, REGION_RECT.zw * 0.5);
	vec2 picture_uv = REGION_RECT.xy + vec2(along, 0.5 + 0.5 * side) * REGION_RECT.zw;
	picture_uv = clamp(picture_uv, REGION_RECT.xy + half_pixel, REGION_RECT.xy + REGION_RECT.zw - half_pixel);
	vec4 picture = texture(TEXTURE, picture_uv);

	COLOR = vec4(tint.rgb * tint.a * picture.rgb * picture.a * strength, 0.0);
}
#endif
)";
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(code);
		look.instantiate();
		look->set_shader(shader);
	}
	return look->get_rid();
}

void LightBeam2D::finish_shaders() {
	for (int i = 0; i < 2; i++) {
		for (int j = 0; j < 2; j++) {
			looks[i][j].unref();
		}
	}
}

Light2D *LightBeam2D::_find_light() const {
	return is_set_as_top_level() ? nullptr : Object::cast_to<PointLight2D>(get_parent());
}

void LightBeam2D::_set_light(Light2D *p_light) {
	if (light == p_light) {
		return;
	}
	if (light) {
		light->remove_beam(this);
	}
	light = p_light;
	if (light) {
		light->add_beam(this);
	}
	_update_item();
	queue_redraw();
	notify_property_list_changed();
}

// Below a lamp, the own transform and light mask of the node do not count.
void LightBeam2D::_update_item() {
	Transform2D item_transform = get_transform();
	int item_mask = get_light_mask();
	if (light) {
		item_transform = Transform2D();
		// The lamp has to light the beam and to shadow it. As few layers as possible, because only 15 lamps fit.
		const int lit = light->get_item_cull_mask();
		const int shadowed = light->get_item_shadow_cull_mask();
		item_mask = (lit & shadowed) ? (lit & shadowed) : (lit | shadowed);
	}
	RS::get_singleton()->canvas_item_set_transform(get_canvas_item(), item_transform);
	RS::get_singleton()->canvas_item_set_light_mask(get_canvas_item(), item_mask);
}

void LightBeam2D::light_changed() {
	_update_item();
	queue_redraw();
}

bool LightBeam2D::is_drawn() const {
	if (_light_beam_2d_limit(density, 0.0) <= 0.0f || (light && light->get_blend_mode() == Light2D::BLEND_MODE_SUB)) {
		return false;
	}
	return get_beam_rect().has_area();
}

Rect2 LightBeam2D::get_beam_rect() const {
	if (light) {
		return light->get_anchorable_rect().abs();
	}
	const float limited_length = _light_beam_2d_limit(length, 0.0);
	const float limited_angle = _light_beam_2d_limit(angle, 0.0, MAX_ANGLE);
	const float end_width = _light_beam_2d_limit(start_width, 0.0) + 2.0f * limited_length * Math::tan(Math::deg_to_rad(limited_angle));
	return Rect2(0.0, -0.5f * end_width, limited_length, end_width);
}

Variant LightBeam2D::_get_uniform(Uniform p_uniform) const {
	switch (p_uniform) {
		case UNIFORM_DENSITY:
			return _light_beam_2d_limit(density, 0.0);
		case UNIFORM_LENGTH:
			return _light_beam_2d_limit(length, 0.0);
		case UNIFORM_ANGLE:
			return _light_beam_2d_limit(angle, 0.0, MAX_ANGLE);
		case UNIFORM_START_WIDTH:
			return _light_beam_2d_limit(start_width, 0.0);
		case UNIFORM_COLOR: {
			// The renderers convert a Color without asking for the color space of the canvas, so it is done here.
			const bool is_linear = is_inside_tree() && get_viewport()->is_using_hdr_2d() && OS::get_singleton()->get_current_rendering_method() != "gl_compatibility";
			const Color converted = is_linear ? color.srgb_to_linear() : color;
			return Vector4(converted.r, converted.g, converted.b, converted.a);
		}
		case UNIFORM_LENGTH_FALLOFF:
			return _light_beam_2d_limit(length_falloff, 0.0, 8.0);
		case UNIFORM_RADIAL_FALLOFF:
			return _light_beam_2d_limit(radial_falloff, 0.0, 1.0);
		case UNIFORM_DUST_AMOUNT:
			return _light_beam_2d_limit(dust_amount, 0.0, 1.0);
		case UNIFORM_DUST_SCALE:
			return _light_beam_2d_limit(dust_scale, 1.0);
		case UNIFORM_DUST_VELOCITY:
			return dust_velocity.is_finite() ? dust_velocity : Vector2();
		case UNIFORM_MAX:
			break;
	}
	return Variant();
}

Variant LightBeam2D::get_uniform(const StringName &p_name) const {
	for (int i = 0; i < UNIFORM_MAX; i++) {
		if (p_name == uniform_names[i]) {
			return _get_uniform(Uniform(i));
		}
	}
	return Variant();
}

void LightBeam2D::_draw_beam() {
	if (!is_drawn()) {
		return;
	}
	for (int i = 0; i < UNIFORM_MAX; i++) {
		RS::get_singleton()->canvas_item_set_instance_shader_parameter(get_canvas_item(), uniform_names[i], _get_uniform(Uniform(i)));
	}

	Color tint = Color(1, 1, 1, 1);
	if (get_material().is_null()) {
		const bool has_dust = _light_beam_2d_limit(dust_amount, 0.0, 1.0) > 0.0f;
		RS::get_singleton()->canvas_item_set_material(get_canvas_item(), _get_look(light != nullptr, has_dust));
		if (!light) {
			tint = color; // An own shader gets it as a uniform.
		}
	}
	if (!light && texture.is_valid()) {
		draw_texture_rect(texture, get_beam_rect(), false, tint);
	} else {
		draw_rect(get_beam_rect(), tint);
	}
}

void LightBeam2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_CANVAS: {
			_set_light(_find_light());
		} break;

		case NOTIFICATION_EXIT_CANVAS: {
			_set_light(nullptr);
		} break;

		case NOTIFICATION_LOCAL_TRANSFORM_CHANGED: {
			if (light) {
				_update_item();
			}
		} break;

		case NOTIFICATION_DRAW: {
			_draw_beam();
		} break;
	}
}

void LightBeam2D::_validate_property(PropertyInfo &p_property) const {
	if (!light) {
		return;
	}
	// The lamp gives all of this. The values are kept for a beam that stands alone again.
	static const char *const hidden[] = { "texture", "length", "angle", "start_width", "color", "length_falloff", "radial_falloff" };
	for (const char *name : hidden) {
		if (p_property.name == name) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	}
}

bool LightBeam2D::_is_instance_shader_parameter_hidden(const StringName &p_name) const {
	return get_uniform(p_name).get_type() != Variant::NIL;
}

#ifdef DEBUG_ENABLED
Rect2 LightBeam2D::_edit_get_rect() const {
	return light ? Rect2() : get_beam_rect();
}

bool LightBeam2D::_edit_use_rect() const {
	return !light && get_beam_rect().has_area(); // Below a lamp, a click selects the lamp.
}
#endif // DEBUG_ENABLED

void LightBeam2D::set_light_mask(int p_light_mask) {
	Node2D::set_light_mask(p_light_mask);
	_update_item();
}

void LightBeam2D::set_material(const Ref<Material> &p_material) {
	Node2D::set_material(p_material);
	queue_redraw(); // Without a material, drawing sets the look of the node again.
}

void LightBeam2D::set_texture(const Ref<Texture2D> &p_texture) {
	if (texture == p_texture) {
		return;
	}
	const Callable redraw = callable_mp((CanvasItem *)this, &CanvasItem::queue_redraw);
	if (texture.is_valid()) {
		texture->disconnect_changed(redraw);
	}
	texture = p_texture;
	if (texture.is_valid()) {
		texture->connect_changed(redraw);
	}
	queue_redraw();
}

Ref<Texture2D> LightBeam2D::get_texture() const {
	return texture;
}

void LightBeam2D::set_density(float p_density) {
	density = p_density;
	queue_redraw();
}

float LightBeam2D::get_density() const {
	return density;
}

void LightBeam2D::set_length(float p_length) {
	length = p_length;
	queue_redraw();
}

float LightBeam2D::get_length() const {
	return length;
}

void LightBeam2D::set_angle(float p_angle) {
	angle = p_angle;
	queue_redraw();
}

float LightBeam2D::get_angle() const {
	return angle;
}

void LightBeam2D::set_start_width(float p_width) {
	start_width = p_width;
	queue_redraw();
}

float LightBeam2D::get_start_width() const {
	return start_width;
}

void LightBeam2D::set_color(const Color &p_color) {
	color = p_color;
	queue_redraw();
}

Color LightBeam2D::get_color() const {
	return color;
}

void LightBeam2D::set_length_falloff(float p_falloff) {
	length_falloff = p_falloff;
	queue_redraw();
}

float LightBeam2D::get_length_falloff() const {
	return length_falloff;
}

void LightBeam2D::set_radial_falloff(float p_falloff) {
	radial_falloff = p_falloff;
	queue_redraw();
}

float LightBeam2D::get_radial_falloff() const {
	return radial_falloff;
}

void LightBeam2D::set_dust_amount(float p_amount) {
	dust_amount = p_amount;
	queue_redraw();
}

float LightBeam2D::get_dust_amount() const {
	return dust_amount;
}

void LightBeam2D::set_dust_scale(float p_scale) {
	dust_scale = p_scale;
	queue_redraw();
}

float LightBeam2D::get_dust_scale() const {
	return dust_scale;
}

void LightBeam2D::set_dust_velocity(const Vector2 &p_velocity) {
	dust_velocity = p_velocity;
	queue_redraw();
}

Vector2 LightBeam2D::get_dust_velocity() const {
	return dust_velocity;
}

void LightBeam2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_density", "density"), &LightBeam2D::set_density);
	ClassDB::bind_method(D_METHOD("get_density"), &LightBeam2D::get_density);
	ClassDB::bind_method(D_METHOD("set_length", "length"), &LightBeam2D::set_length);
	ClassDB::bind_method(D_METHOD("get_length"), &LightBeam2D::get_length);
	ClassDB::bind_method(D_METHOD("set_angle", "angle"), &LightBeam2D::set_angle);
	ClassDB::bind_method(D_METHOD("get_angle"), &LightBeam2D::get_angle);
	ClassDB::bind_method(D_METHOD("set_start_width", "width"), &LightBeam2D::set_start_width);
	ClassDB::bind_method(D_METHOD("get_start_width"), &LightBeam2D::get_start_width);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &LightBeam2D::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &LightBeam2D::get_color);
	ClassDB::bind_method(D_METHOD("set_length_falloff", "falloff"), &LightBeam2D::set_length_falloff);
	ClassDB::bind_method(D_METHOD("get_length_falloff"), &LightBeam2D::get_length_falloff);
	ClassDB::bind_method(D_METHOD("set_radial_falloff", "falloff"), &LightBeam2D::set_radial_falloff);
	ClassDB::bind_method(D_METHOD("get_radial_falloff"), &LightBeam2D::get_radial_falloff);
	ClassDB::bind_method(D_METHOD("set_dust_amount", "amount"), &LightBeam2D::set_dust_amount);
	ClassDB::bind_method(D_METHOD("get_dust_amount"), &LightBeam2D::get_dust_amount);
	ClassDB::bind_method(D_METHOD("set_dust_scale", "scale"), &LightBeam2D::set_dust_scale);
	ClassDB::bind_method(D_METHOD("get_dust_scale"), &LightBeam2D::get_dust_scale);
	ClassDB::bind_method(D_METHOD("set_dust_velocity", "velocity"), &LightBeam2D::set_dust_velocity);
	ClassDB::bind_method(D_METHOD("get_dust_velocity"), &LightBeam2D::get_dust_velocity);
	ClassDB::bind_method(D_METHOD("set_texture", "texture"), &LightBeam2D::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &LightBeam2D::get_texture);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "density", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_density", "get_density");
	ADD_GROUP("Shape", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,hide_control,suffix:px"), "set_length", "get_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angle", PROPERTY_HINT_RANGE, "0,75,0.1,degrees"), "set_angle", "get_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_width", PROPERTY_HINT_RANGE, "0,1000,1,or_greater,hide_control,suffix:px"), "set_start_width", "get_start_width");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_GROUP("Falloff", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length_falloff", PROPERTY_HINT_RANGE, "0,8,0.01"), "set_length_falloff", "get_length_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radial_falloff", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_radial_falloff", "get_radial_falloff");
	ADD_GROUP("Dust", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_dust_amount", "get_dust_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_scale", PROPERTY_HINT_RANGE, "1,1000,1,or_greater,hide_control,suffix:px"), "set_dust_scale", "get_dust_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "dust_velocity", PROPERTY_HINT_NONE, "suffix:px/s"), "set_dust_velocity", "get_dust_velocity");
}

LightBeam2D::LightBeam2D() {
	set_notify_local_transform(true);
}
