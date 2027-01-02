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

#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/2d/light_2d.h"
#include "scene/2d/spot_light_2d.h"
#include "scene/main/viewport.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_server.h"

static constexpr float MAX_ANGLE = 75.0f;
static constexpr int RAMP_WIDTH = 512; // As in the shader.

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

// An empty curve or gradient counts as none.
static bool _light_beam_2d_is_filled(const Ref<Curve> &p_curve) {
	return p_curve.is_valid() && p_curve->get_point_count() > 0;
}

static bool _light_beam_2d_is_filled(const Ref<Gradient> &p_gradient) {
	return p_gradient.is_valid() && p_gradient->get_point_count() > 0;
}

const Ref<ShaderMaterial> &LightBeam2D::_get_look(bool p_below_lamp, bool p_with_dust, bool p_with_ramps) {
	Ref<ShaderMaterial> &look = looks[p_below_lamp][p_with_dust][p_with_ramps];
	if (look.is_null()) {
		String code = "shader_type canvas_item;\n";
		if (p_below_lamp) {
			code += "#define BELOW_LAMP\n";
		}
		if (p_with_dust) {
			code += "#define USE_DUST\n";
		}
		if (p_with_ramps) {
			code += "#define USE_RAMPS\n";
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

#ifdef USE_RAMPS
uniform sampler2D ramps : filter_linear, repeat_disable;
uniform bool use_length_curve = false;
uniform bool use_radial_curve = false;
#ifdef BELOW_LAMP
uniform float spot_range = 300.0;
uniform float spot_slope = 0.5; // How much half of the width grows per pixel.
uniform vec2 spot_attenuation = vec2(1.0);
#endif
#else
const bool use_length_curve = false;
const bool use_radial_curve = false;
#endif

varying flat vec4 tint;
varying vec2 point;
varying vec2 world_point;
varying flat float pixel_scale; // Pixels of the screen per pixel of the beam.
#ifdef BELOW_LAMP
varying flat vec2 lamp_position;
varying flat float lamp_tolerance;
#endif

// Strength and color of the curves and gradients.
vec3 get_ramps(float along, float side) {
#ifdef USE_RAMPS
	vec2 at = (clamp(vec2(along, side), 0.0, 1.0) * 511.0 + 0.5) / 512.0;
	return textureLod(ramps, vec2(at.x, 0.25), 0.0).rgb * textureLod(ramps, vec2(at.y, 0.75), 0.0).rgb;
#else
	return vec3(1.0);
#endif
}

// A hard side, smooth over one pixel of the screen.
float get_edge(float half_width, float away, float slope) {
	return clamp((half_width - away) * pixel_scale / sqrt(1.0 + slope * slope) + 0.5, 0.0, 1.0);
}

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

// The clouds stay in the world, the beam sweeps through them.
float get_dust(vec2 at, float time) {
	vec2 cloud_point = (at - dust_velocity * time) / dust_scale;
	// Each layer is turned another way, so no squares are seen.
	float clouds = 0.55 * get_noise(mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * cloud_point * 1.7);
	clouds += 0.3 * get_noise(mat2(vec2(0.28, 0.96), vec2(-0.96, 0.28)) * cloud_point * 3.3 + 9.0);
	clouds += 0.15 * get_noise(cloud_point * 6.9 + 23.0);
	return mix(1.0, 0.3 + 1.7 * smoothstep(0.25, 0.8, clouds), dust_amount);
}
#endif

void vertex() {
	tint = COLOR;
	point = VERTEX;
	world_point = (MODEL_MATRIX * vec4(VERTEX, 0.0, 1.0)).xy;
	pixel_scale = distance((CANVAS_MATRIX * MODEL_MATRIX)[1].xy, vec2(0.0));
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
		vec3 from_lamp = max(LIGHT_COLOR.rgb * LIGHT_ENERGY, vec3(0.0)); // Color, and the pattern of a PointLight2D.
		float strength = LIGHT_COLOR.a; // The cone of a SpotLight2D.
#ifdef USE_RAMPS
		float along = clamp(point.x / spot_range, 0.0, 1.0);
		float half_width = max(point.x * spot_slope, 0.0001);
		float side = min(abs(point.y) / half_width, 1.0);
		if (use_length_curve || use_radial_curve) {
			// The cone holds both directions in one number, so it is calculated here without the one that is replaced.
			// SpotLight2D paints its cone with the same formula.
			strength = get_edge(half_width, abs(point.y), spot_slope);
			strength *= use_length_curve ? 1.0 : pow(max(1.0 - along, 0.0001), spot_attenuation.x);
			strength *= use_radial_curve ? 1.0 : pow(max(1.0 - side * side, 0.0001), spot_attenuation.y);
		}
		from_lamp *= get_ramps(along, side);
#endif
		from_lamp *= strength * density;
#ifdef USE_DUST
		from_lamp *= get_dust(world_point, TIME); // A shader with TIME in it is drawn again in every frame.
#endif
		LIGHT = vec4(from_lamp * tint.rgb * tint.a, 1.0);
	}
	SHADOW_MODULATE = vec4(0.0); // A colored shadow does not tint the beam.
}
#else
void fragment() {
	float along = point.x / length; // 0 at the start, 1 at the end.
	float half_width = max(start_width * 0.5 + point.x * tan(radians(angle)), 0.0001);
	float side = point.y / half_width; // 0 in the middle, 1 and -1 at the sides.
	float rest = clamp(1.0 - along, 0.0, 1.0);

	float strength = density;
#ifdef USE_DUST
	strength *= get_dust(world_point, TIME);
#endif
	if (use_radial_curve) {
		strength *= get_edge(half_width, abs(point.y), tan(radians(angle)));
	} else {
		strength *= 1.0 - smoothstep(0.98 - 0.95 * radial_falloff, 1.0, abs(side));
	}
	if (!use_length_curve) {
		strength *= pow(max(rest, 0.0001), length_falloff) * clamp(rest * 10.0, 0.0, 1.0); // The end is always soft.
	}

	// The picture gets wider with the beam. It can be a part of a larger one.
	vec2 half_pixel = min(TEXTURE_PIXEL_SIZE * 0.5, REGION_RECT.zw * 0.5);
	vec2 picture_uv = REGION_RECT.xy + vec2(along, 0.5 + 0.5 * side) * REGION_RECT.zw;
	picture_uv = clamp(picture_uv, REGION_RECT.xy + half_pixel, REGION_RECT.xy + REGION_RECT.zw - half_pixel);
	vec4 picture = texture(TEXTURE, picture_uv);

	COLOR = vec4(tint.rgb * tint.a * picture.rgb * picture.a * get_ramps(along, abs(side)) * strength, 0.0);
}
#endif
)";
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(code);
		look.instantiate();
		look->set_shader(shader);
	}
	return look;
}

void LightBeam2D::finish_shaders() {
	for (int i = 0; i < 2; i++) {
		for (int j = 0; j < 2; j++) {
			looks[i][j][0].unref();
			looks[i][j][1].unref();
		}
	}
}

Light2D *LightBeam2D::_find_light() const {
	Node *lamp = is_set_as_top_level() ? nullptr : get_parent();
	if (Object::cast_to<PointLight2D>(lamp) || Object::cast_to<SpotLight2D>(lamp)) {
		return Object::cast_to<Light2D>(lamp);
	}
	return nullptr;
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
	if (Light2D::limit_finite(density, 0.0) <= 0.0f || (light && light->get_blend_mode() == Light2D::BLEND_MODE_SUB)) {
		return false;
	}
	return get_beam_rect().has_area();
}

Rect2 LightBeam2D::get_beam_rect() const {
	if (light) {
		return light->get_anchorable_rect().abs();
	}
	const float limited_length = Light2D::limit_finite(length, 0.0);
	const float limited_angle = Light2D::limit_finite(angle, 0.0, MAX_ANGLE);
	const float end_width = Light2D::limit_finite(start_width, 0.0) + 2.0f * limited_length * Math::tan(Math::deg_to_rad(limited_angle));
	return Rect2(0.0, -0.5f * end_width, limited_length, end_width);
}

Variant LightBeam2D::_get_uniform(Uniform p_uniform) const {
	switch (p_uniform) {
		case UNIFORM_DENSITY:
			return Light2D::limit_finite(density, 0.0);
		case UNIFORM_LENGTH:
			return Light2D::limit_finite(length, 0.0);
		case UNIFORM_ANGLE:
			return Light2D::limit_finite(angle, 0.0, MAX_ANGLE);
		case UNIFORM_START_WIDTH:
			return Light2D::limit_finite(start_width, 0.0);
		case UNIFORM_COLOR: {
			// The renderers convert a Color without asking for the color space of the canvas, so it is done here.
			const Color converted = _is_canvas_linear() ? color.srgb_to_linear() : color;
			return Vector4(converted.r, converted.g, converted.b, converted.a);
		}
		case UNIFORM_LENGTH_FALLOFF:
			return Light2D::limit_finite(length_falloff, 0.0, 8.0);
		case UNIFORM_RADIAL_FALLOFF:
			return Light2D::limit_finite(radial_falloff, 0.0, 1.0);
		case UNIFORM_DUST_AMOUNT:
			return Light2D::limit_finite(dust_amount, 0.0, 1.0);
		case UNIFORM_DUST_SCALE:
			return Light2D::limit_finite(dust_scale, 1.0);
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

bool LightBeam2D::_is_canvas_linear() const {
	return is_inside_tree() && get_viewport()->is_using_hdr_2d() && OS::get_singleton()->get_current_rendering_method() != "gl_compatibility";
}

// The ramps and the color for an own shader are converted here, so they have to follow the canvas.
bool LightBeam2D::_update_color_space() {
	const bool is_linear = _is_canvas_linear();
	if (is_linear == was_canvas_linear) {
		return false;
	}
	was_canvas_linear = is_linear;
	ramps_dirty = true;
	return true;
}

// A viewport tells nobody that its HDR 2D was switched.
void LightBeam2D::_frame_pre_draw() {
	if (_update_color_space()) {
		queue_redraw();
	}
}

template <typename T>
void LightBeam2D::_set_ramp(Ref<T> &r_ramp, const Ref<T> &p_ramp) {
	if (r_ramp == p_ramp) {
		return;
	}
	// Counted, because both directions can have the same curve or gradient.
	const Callable changed = callable_mp(this, &LightBeam2D::_ramp_changed);
	if (r_ramp.is_valid()) {
		r_ramp->disconnect_changed(changed);
	}
	r_ramp = p_ramp;
	if (r_ramp.is_valid()) {
		r_ramp->connect_changed(changed, CONNECT_REFERENCE_COUNTED);
	}
	_ramp_changed();
}

void LightBeam2D::_ramp_changed() {
	ramps_dirty = true;
	queue_redraw();
	const bool has_length_curve = _light_beam_2d_is_filled(length_falloff_curve);
	const bool has_radial_curve = _light_beam_2d_is_filled(radial_falloff_curve);
	if (has_length_curve != is_length_curve_shown || has_radial_curve != is_radial_curve_shown) {
		is_length_curve_shown = has_length_curve;
		is_radial_curve_shown = has_radial_curve;
		notify_property_list_changed(); // A filled curve makes its number gray.
	}
}

// The light of a PointLight2D has no direction, so nothing counts there.
bool LightBeam2D::_has_ramps() const {
	if (light && !Object::cast_to<SpotLight2D>(light)) {
		return false;
	}
	return _light_beam_2d_is_filled(length_falloff_curve) || _light_beam_2d_is_filled(length_color_gradient) || _light_beam_2d_is_filled(radial_falloff_curve) || _light_beam_2d_is_filled(radial_color_gradient);
}

void LightBeam2D::_update_ramps() {
	if (!ramps_dirty) {
		return;
	}
	ramps_dirty = false;
	const Ref<Curve> curves[2] = { length_falloff_curve, radial_falloff_curve };
	const Ref<Gradient> gradients[2] = { length_color_gradient, radial_color_gradient };

	Ref<Image> image = Image::create_empty(RAMP_WIDTH, 2, false, Image::FORMAT_RGBAH); // A curve can go above 1.
	for (int y = 0; y < 2; y++) {
		for (int x = 0; x < RAMP_WIDTH; x++) {
			const float at = float(x) / (RAMP_WIDTH - 1);
			Color ramp = Color(1, 1, 1, 1);
			if (_light_beam_2d_is_filled(gradients[y])) {
				ramp = gradients[y]->get_color_at_offset(at);
				if (was_canvas_linear) {
					ramp = ramp.srgb_to_linear();
				}
			}
			float strength = ramp.a;
			if (_light_beam_2d_is_filled(curves[y])) {
				strength *= Light2D::limit_finite(curves[y]->sample(at), 0.0);
			}
			image->set_pixel(x, y, Color(ramp.r * strength, ramp.g * strength, ramp.b * strength, 1.0));
		}
	}
	if (ramps.is_null()) {
		ramps = ImageTexture::create_from_image(image);
	} else {
		ramps->update(image);
	}
}

void LightBeam2D::_draw_beam() {
	_update_color_space();
	if (!is_drawn()) {
		return;
	}
	for (int i = 0; i < UNIFORM_MAX; i++) {
		RS::get_singleton()->canvas_item_set_instance_shader_parameter(get_canvas_item(), uniform_names[i], _get_uniform(Uniform(i)));
	}

	Color tint = Color(1, 1, 1, 1);
	if (get_material().is_null()) {
		const bool has_dust = Light2D::limit_finite(dust_amount, 0.0, 1.0) > 0.0f;
		const bool has_ramps = _has_ramps();
		Ref<ShaderMaterial> look = _get_look(light != nullptr, has_dust, has_ramps);
		if (has_ramps) {
			_update_ramps();
			if (ramp_look.is_null()) {
				ramp_look.instantiate();
			}
			ramp_look->set_shader(look->get_shader());
			ramp_look->set_shader_parameter("ramps", ramps);
			ramp_look->set_shader_parameter("use_length_curve", _light_beam_2d_is_filled(length_falloff_curve));
			ramp_look->set_shader_parameter("use_radial_curve", _light_beam_2d_is_filled(radial_falloff_curve));
			const SpotLight2D *spot = Object::cast_to<SpotLight2D>(light);
			if (spot) {
				ramp_look->set_shader_parameter("spot_range", spot->get_drawn_range());
				ramp_look->set_shader_parameter("spot_slope", Math::tan(Math::deg_to_rad(spot->get_drawn_angle())));
				ramp_look->set_shader_parameter("spot_attenuation", spot->get_drawn_attenuation());
			}
			look = ramp_look;
		}
		RS::get_singleton()->canvas_item_set_material(get_canvas_item(), look->get_rid());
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
			RS::get_singleton()->connect("frame_pre_draw", callable_mp(this, &LightBeam2D::_frame_pre_draw));
		} break;

		case NOTIFICATION_EXIT_CANVAS: {
			RS::get_singleton()->disconnect("frame_pre_draw", callable_mp(this, &LightBeam2D::_frame_pre_draw));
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
		// An own material does not get the curves, so the numbers count there.
		const bool is_replaced = (p_property.name == "length_falloff" && _light_beam_2d_is_filled(length_falloff_curve)) || (p_property.name == "radial_falloff" && _light_beam_2d_is_filled(radial_falloff_curve));
		if (is_replaced && get_material().is_null()) {
			p_property.usage |= PROPERTY_USAGE_READ_ONLY;
		}
		return;
	}
	if (!Object::cast_to<SpotLight2D>(light) && (p_property.name.ends_with("_curve") || p_property.name.ends_with("_gradient"))) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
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

void LightBeam2D::set_length_falloff_curve(const Ref<Curve> &p_curve) {
	_set_ramp(length_falloff_curve, p_curve);
}

Ref<Curve> LightBeam2D::get_length_falloff_curve() const {
	return length_falloff_curve;
}

void LightBeam2D::set_length_color_gradient(const Ref<Gradient> &p_gradient) {
	_set_ramp(length_color_gradient, p_gradient);
}

Ref<Gradient> LightBeam2D::get_length_color_gradient() const {
	return length_color_gradient;
}

void LightBeam2D::set_radial_falloff_curve(const Ref<Curve> &p_curve) {
	_set_ramp(radial_falloff_curve, p_curve);
}

Ref<Curve> LightBeam2D::get_radial_falloff_curve() const {
	return radial_falloff_curve;
}

void LightBeam2D::set_radial_color_gradient(const Ref<Gradient> &p_gradient) {
	_set_ramp(radial_color_gradient, p_gradient);
}

Ref<Gradient> LightBeam2D::get_radial_color_gradient() const {
	return radial_color_gradient;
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
	ClassDB::bind_method(D_METHOD("set_length_falloff_curve", "curve"), &LightBeam2D::set_length_falloff_curve);
	ClassDB::bind_method(D_METHOD("get_length_falloff_curve"), &LightBeam2D::get_length_falloff_curve);
	ClassDB::bind_method(D_METHOD("set_length_color_gradient", "gradient"), &LightBeam2D::set_length_color_gradient);
	ClassDB::bind_method(D_METHOD("get_length_color_gradient"), &LightBeam2D::get_length_color_gradient);
	ClassDB::bind_method(D_METHOD("set_radial_falloff_curve", "curve"), &LightBeam2D::set_radial_falloff_curve);
	ClassDB::bind_method(D_METHOD("get_radial_falloff_curve"), &LightBeam2D::get_radial_falloff_curve);
	ClassDB::bind_method(D_METHOD("set_radial_color_gradient", "gradient"), &LightBeam2D::set_radial_color_gradient);
	ClassDB::bind_method(D_METHOD("get_radial_color_gradient"), &LightBeam2D::get_radial_color_gradient);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "density", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_density", "get_density");
	ADD_GROUP("Shape", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,hide_control,suffix:px"), "set_length", "get_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "angle", PROPERTY_HINT_RANGE, "0,75,0.1,degrees"), "set_angle", "get_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_width", PROPERTY_HINT_RANGE, "0,1000,1,or_greater,hide_control,suffix:px"), "set_start_width", "get_start_width");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_GROUP("Falloff", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length_falloff", PROPERTY_HINT_RANGE, "0,8,0.01"), "set_length_falloff", "get_length_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "length_falloff_curve", PROPERTY_HINT_RESOURCE_TYPE, Curve::get_class_static()), "set_length_falloff_curve", "get_length_falloff_curve");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "length_color_gradient", PROPERTY_HINT_RESOURCE_TYPE, Gradient::get_class_static()), "set_length_color_gradient", "get_length_color_gradient");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radial_falloff", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_radial_falloff", "get_radial_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "radial_falloff_curve", PROPERTY_HINT_RESOURCE_TYPE, Curve::get_class_static()), "set_radial_falloff_curve", "get_radial_falloff_curve");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "radial_color_gradient", PROPERTY_HINT_RESOURCE_TYPE, Gradient::get_class_static()), "set_radial_color_gradient", "get_radial_color_gradient");
	ADD_GROUP("Dust", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_dust_amount", "get_dust_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_scale", PROPERTY_HINT_RANGE, "1,1000,1,or_greater,hide_control,suffix:px"), "set_dust_scale", "get_dust_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "dust_velocity", PROPERTY_HINT_NONE, "suffix:px/s"), "set_dust_velocity", "get_dust_velocity");
}

LightBeam2D::LightBeam2D() {
	set_notify_local_transform(true);
}
