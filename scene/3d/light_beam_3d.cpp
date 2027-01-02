/**************************************************************************/
/*  light_beam_3d.cpp                                                     */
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

#include "light_beam_3d.h"

#include "core/config/project_settings.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/light_3d.h"
#include "scene/main/scene_tree.h"
#include "servers/rendering/rendering_server.h"

#include <cfloat>

struct LightBeam3D::OwnLook {
	Ref<Shader> shader; // Null while the material has none that can draw a beam.
	LocalVector<StringName> names;
	LocalVector<Variant> values;
	LocalVector<LightBeam3D *> beams;
	RID next_pass;
	int render_priority = 0;
	bool is_shader_changed = true;
};

const char *const LightBeam3D::uniform_names[UNIFORM_MAX] = {
	"light_color",
	"spot_angle",
	"spot_range",
	"light_projector",
	"density",
	"length",
	"start_radius",
	"pattern_strength",
	"length_falloff",
	"length_falloff_curve",
	"length_color_gradient",
	"radial_falloff",
	"radial_falloff_curve",
	"radial_color_gradient",
	"dust_amount",
	"dust_scale",
	"dust_velocity",
	"camera_fade_distance",
	"wall_fade_distance",
	"quality",
	"beam_length",
	"beam_slope",
	"use_pattern",
	"light_fade",
	"dust_noise",
	"length_shape",
	"radial_shape",
	"radius_offset",
};

// A number that is not finite counts as the lowest one.
static float _light_beam_limit(float p_value, float p_min, float p_max = FLT_MAX) {
	return Math::is_finite(p_value) ? CLAMP(p_value, p_min, p_max) : p_min;
}

// The same light in a wider beam is weaker. This makes it less steep close to the lamp.
static constexpr float LIGHT_BEAM_RADIUS_OFFSET = 0.35;

// Draws one value per pixel, from 0 to 1. The texture stays the same one, so the material needs no new one.
template <typename F>
static void _light_beam_draw_line(Ref<ImageTexture> &r_texture, Image::Format p_format, bool p_mipmaps, F p_get_color) {
	constexpr int SIZE = 256; // As in the shader.
	constexpr float HALF_MAX = 65504.0;
	Ref<Image> image = Image::create_empty(SIZE, 1, false, p_format);
	for (int i = 0; i < SIZE; i++) {
		const Color color = p_get_color((i + 0.5f) / SIZE);
		image->set_pixel(i, 0, Color(_light_beam_limit(color.r, 0.0, HALF_MAX), _light_beam_limit(color.g, 0.0, HALF_MAX), _light_beam_limit(color.b, 0.0, HALF_MAX), _light_beam_limit(color.a, 0.0, HALF_MAX)));
	}
	if (p_mipmaps) {
		image->generate_mipmaps();
	}
	if (r_texture.is_null()) {
		r_texture = ImageTexture::create_from_image(image);
	} else {
		r_texture->update(image);
	}
}

static RID _light_beam_get_rid(const Ref<Material> &p_material) {
	return p_material.is_valid() ? p_material->get_rid() : RID();
}

static Variant _light_beam_get_texture(const Ref<Texture2D> &p_texture) {
	const RID texture = p_texture.is_valid() ? p_texture->get_rid() : RID();
	return texture.is_valid() ? Variant(texture) : Variant();
}

void LightBeam3D::init_shaders() {
	for (int i = 0; i < 4; i++) {
		String code = "shader_type spatial;\n";
		if (i & 1) {
			code += "#define USE_DUST\n";
		}
		if (i & 2) {
			code += "#define USE_SHAPE\n";
		}
		code += R"(
// Only the far side of the shape is drawn, so the camera can stand inside. The shape only says which pixels may see the
// beam. Where the view enters and leaves it is calculated, and a few points in between are added up.
render_mode unshaded, blend_add, cull_front, depth_test_disabled, depth_draw_never, shadows_disabled, fog_disabled;

uniform vec3 light_color = vec3(1.0); // Linear, times the energy.
uniform sampler2D light_projector : source_color, hint_default_white, repeat_disable, filter_linear_mipmap;
uniform float density = 0.3;
uniform float start_radius = 0.05;
uniform float pattern_strength = 1.0;
uniform float camera_fade_distance = 0.5;
uniform float wall_fade_distance = 0.5;
uniform int quality = 1;

uniform float beam_length = 5.0;
uniform float beam_slope = 0.5; // How much the radius grows per meter.
uniform bool use_pattern = false;
uniform vec2 light_fade = vec2(-1.0, 0.0); // Where the lamp starts to fade out, and over how many meters. Negative: never.

#ifdef USE_SHAPE
// Strength and color along the beam and from its middle to its side: from curves, gradients and numbers.
uniform sampler2D length_shape : hint_default_white, repeat_disable, filter_linear_mipmap;
uniform sampler2D radial_shape : hint_default_white, repeat_disable, filter_linear_mipmap;
uniform float radius_offset = 0.35;
#else
uniform float length_falloff = 1.0;
uniform float radial_falloff = 0.5;
#endif

#ifdef USE_DUST
uniform float dust_amount = 0.0;
uniform float dust_scale = 1.0;
uniform vec3 dust_velocity = vec3(0.0);
uniform sampler3D dust_noise : hint_default_white, repeat_enable, filter_linear;
#endif

uniform sampler2D depth_texture : hint_depth_texture, repeat_disable, filter_nearest;

const float BRIGHTNESS = 0.2;
const float PATTERN_BRIGHTNESS = 1.9; // The dark parts of a pattern take light away.
const int EVEN_STEPS = 8; // With numbers only the light changes slowly, so these are enough.
// A pattern changes fast, so it is read more often than the rest: this often per step where the view crosses all of it.
const float PATTERN_READS = 10.0;
const float INSIDE_PATTERN_READS = 1.5; // Times as many when the camera stands inside, as the pattern is large on the screen then.

// The space of the lamp, in meters: the lamp at zero, the beam along -Z.
varying flat vec3 camera_position;
varying flat vec3 camera_forward;
varying flat float lamp_visibility;
varying vec3 surface_position;

// In Compatibility the colors of a texture and of ALBEDO are sRGB, in the other renderers linear. Values above 1 stay above 1.
vec3 to_linear(vec3 color) {
	vec3 curve = pow((max(color, vec3(0.0)) + vec3(0.055)) / 1.055, vec3(2.4));
	return mix(curve, color / 12.92, lessThan(color, vec3(0.04045)));
}

vec3 to_srgb(vec3 color) {
	vec3 curve = 1.055 * pow(max(color, vec3(0.0)), vec3(1.0 / 2.4)) - vec3(0.055);
	return mix(curve, color * 12.92, lessThan(color, vec3(0.0031308)));
}

float avoid_zero(float value) {
	return abs(value) < 0.000001 ? (value < 0.0 ? -0.000001 : 0.000001) : value;
}

// The part of a line inside the beam, from x to y. Outside: y is not larger than x.
vec2 get_part_inside(vec3 origin, vec3 ray) {
	// The side of the beam, a cone.
	float along_origin = -origin.z;
	float along_ray = avoid_zero(-ray.z);
	float radius = start_radius + along_origin * beam_slope;
	float a = avoid_zero(dot(ray.xy, ray.xy) - beam_slope * beam_slope * along_ray * along_ray);
	float b = dot(origin.xy, ray.xy) - radius * beam_slope * along_ray;
	float c = dot(origin.xy, origin.xy) - radius * radius;
	float root = b * b - a * c;
	// The end of the beam lies inside a ball around the lamp.
	float ball = (beam_length + start_radius) * (beam_length + start_radius) - dot(origin, origin);
	if (root <= 0.0 || ball <= 0.0) {
		return vec2(0.0);
	}
	float q = avoid_zero(-(b + (b < 0.0 ? -1.0 : 1.0) * sqrt(root)));
	float first = min(q / a, c / q);
	float second = max(q / a, c / q);
	vec2 inside = vec2(first, second);
	if (a < 0.0) {
		// The line is steeper than the side, so it never leaves the cone again.
		inside = along_ray > 0.0 ? vec2(second, 1.0e9) : vec2(-1.0e9, first);
	}

	float at_start = -along_origin / along_ray;
	float at_end = (beam_length - along_origin) / along_ray;
	float half_ball = sqrt(ball);
	inside.x = max(inside.x, max(min(at_start, at_end), -half_ball));
	inside.y = min(inside.y, min(max(at_start, at_end), half_ball));
	return inside;
}

// Where a point lies in the beam. x: 0 at the lamp, 1 at the end. y: 0 in the middle, 1 at the side. z: the radius there.
vec3 get_place(vec3 point) {
	float along = -point.z;
	float radius = max(start_radius + along * beam_slope, 0.0001);
	float across = length(point.xy) / radius;
	float slope = across * beam_slope; // The light goes straight from the lamp to this point.
	return vec3(along * sqrt(1.0 + slope * slope) / beam_length, across, radius);
}

#ifdef USE_SHAPE
// The average of a part. So a steep curve shows no steps, and a narrow one is not missed.
vec3 read_shape(sampler2D shape, float from, float to) {
	float lod = log2(max((to - from) * 128.0, 1.0)); // 256 pixels, each half as wide as the part.
	return textureLod(shape, vec2(0.5 * (from + to), 0.5), lod).rgb;
}
#endif

#ifdef USE_DUST
float get_noise(vec3 point) {
	vec3 cell = floor(point);
	vec3 weight = point - cell;
	weight = weight * weight * (3.0 - 2.0 * weight);
	return textureLod(dust_noise, (cell + weight + 0.5) / 32.0, 0.0).r;
}
#endif

void vertex() {
	lamp_visibility = 1.0;
	if (light_fade.x >= 0.0) {
		float lamp_distance = length(MODELVIEW_MATRIX[3].xyz);
		lamp_visibility = smoothstep(0.0, 1.0, 1.0 - (lamp_distance - light_fade.x) / max(light_fade.y, 0.0001));
		if (lamp_visibility <= 0.0) {
			VERTEX = vec3(0.0); // No pixels, no work.
		}
	}

	mat3 view_to_lamp = transpose(mat3(MODELVIEW_MATRIX)); // The node has no scale.
	camera_position = view_to_lamp * (EYE_OFFSET - MODELVIEW_MATRIX[3].xyz);
	camera_forward = -view_to_lamp[2];
	surface_position = VERTEX;
}

void fragment() {
	// The view through this pixel. Distances count from the camera.
	bool is_orthogonal = PROJECTION_MATRIX[2][3] == 0.0; // Not [3][3]: the offset of an eye in VR changes it.
	vec3 ray = is_orthogonal ? camera_forward : normalize(surface_position - camera_position);
	float surface_depth = max(EYE_OFFSET.z - VERTEX.z, 0.0001);
	float surface_distance = is_orthogonal ? surface_depth : distance(surface_position, camera_position);

	// Same as the proximity fade of StandardMaterial3D, for every renderer.
	float depth = textureLod(depth_texture, SCREEN_UV, 0.0).r;
	vec4 ndc = OUTPUT_IS_SRGB ? vec4(vec3(SCREEN_UV, depth) * 2.0 - 1.0, 1.0) : vec4(SCREEN_UV * 2.0 - 1.0, depth, 1.0);
	vec4 wall = INV_PROJECTION_MATRIX * ndc;
	float wall_distance = surface_distance * (EYE_OFFSET.z - wall.z / wall.w) / surface_depth;

	// Start at the point closest to the lamp. So the numbers stay small and exact, also with a camera far away.
	vec3 origin = surface_position - ray * surface_distance;
	float camera_to_origin = -dot(origin, ray);
	origin += ray * camera_to_origin;
	wall_distance -= camera_to_origin;

	vec2 inside = get_part_inside(origin, ray);
	inside.x = max(inside.x, -camera_to_origin);
	inside.y = min(inside.y, wall_distance);

	vec3 sum = vec3(0.0);
	if (inside.y > inside.x) {
#ifdef USE_SHAPE
		int steps = 4 << quality;
		vec3 from = get_place(origin + ray * inside.x);
#else
		int steps = use_pattern ? (4 << quality) : EVEN_STEPS;
#endif
		float step_length = (inside.y - inside.x) / float(steps);

		// The place in the pattern times the width of the beam, and that width. Both grow evenly along the view.
		vec3 pattern_place = vec3(0.0);
		vec3 pattern_move = vec3(0.0);
		float reads = 1.0; // With a fraction: a whole number jumps between neighbors, and each jump shows as a ring.
		float pattern_size = 0.0;
		float pixel_size = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y); // At a distance of 1 m.
		if (use_pattern) {
			vec3 lamp_place = vec3(origin.x, -origin.y, 2.0 * (start_radius - origin.z * beam_slope));
			vec3 lamp_move = vec3(ray.x, -ray.y, -2.0 * ray.z * beam_slope);
			vec3 first = lamp_place + lamp_move * inside.x;
			vec3 last = lamp_place + lamp_move * inside.y;
			float way = distance(first.xy / max(first.z, 0.0001), last.xy / max(last.z, 0.0001)); // 1 is the whole pattern.
			float full_reads = PATTERN_READS * (inside.x <= -camera_to_origin ? INSIDE_PATTERN_READS : 1.0);
			reads = clamp(way, 0.1, 1.0) * full_reads;
			pattern_move = lamp_move * step_length / reads;
			pattern_size = float(textureSize(light_projector, 0).y);
			// The same places in every pixel, so nothing can flicker between neighbors.
			pattern_place = first;
		}

		for (int i = 0; i < steps; i++) {
			float at = inside.x + (float(i) + 0.5) * step_length;
			vec3 point = origin + ray * at;
			vec3 place = get_place(point);

#ifdef USE_SHAPE
			vec3 to = get_place(origin + ray * (inside.x + float(i + 1) * step_length));
			vec3 low = min(min(from, to), place);
			vec3 high = max(max(from, to), place);
			vec3 color = read_shape(length_shape, low.x, high.x) * read_shape(radial_shape, low.y, high.y);
			// The same light in a wider beam: 1 / radius, the exact average of this step. Close to the lamp it is steep.
			float middle = 0.5 * (from.z + to.z) + radius_offset;
			float growth = to.z - from.z;
			float strength = abs(growth) < 0.01 * middle ? 1.0 / middle : log((to.z + radius_offset) / (from.z + radius_offset)) / growth;
			from = to;
#else
			float rest = 1.0 - place.x;
			float strength = 1.0 - smoothstep(0.98 - 0.95 * radial_falloff, 1.0, place.y);
			strength *= pow(max(rest, 0.0001), length_falloff) * clamp(rest * 10.0, 0.0, 1.0);
			strength /= place.z + 0.35; // The same light in a wider beam.
#endif
			strength *= clamp((at + camera_to_origin) / max(camera_fade_distance, 0.0001), 0.0, 1.0);
			strength *= clamp((wall_distance - at) / max(wall_fade_distance, 0.0001), 0.0, 1.0);

#ifdef USE_DUST
			// The clouds stay in the world, the beam sweeps through them.
			vec3 world_point = NODE_POSITION_WORLD + mat3(MODEL_MATRIX) * point;
			vec3 cloud_point = (world_point - dust_velocity * TIME) / dust_scale;
			float clouds = 0.65 * get_noise(cloud_point * 1.7) + 0.35 * get_noise(cloud_point * 4.1 + 9.0);
			strength *= mix(1.0, 0.3 + 1.7 * smoothstep(0.28, 0.8, clouds), dust_amount);
#endif

			vec3 pattern = vec3(1.0);
			if (use_pattern) {
				// As blurred as a pixel is wide, or as the whole way to the next read: then no single read leaves an edge.
				// The way also counts where the view runs along the beam. Needs a texture with mipmaps.
				float pixel = pixel_size * (is_orthogonal ? 1.0 : at + camera_to_origin);
				float width = 2.0 * place.z;
				vec2 middle = (pattern_place.xy + pattern_move.xy * 0.5 * reads) / width;
				float gap = length(pattern_move.xy - middle * pattern_move.z);
				float lod = log2(max(pattern_size * max(pixel, gap) / width, 1.0));
				vec3 light = vec3(0.0);
				for (float j = 0.0; j < reads; j += 1.0) {
					float part = min(reads - j, 1.0); // The last read covers only the rest of the way.
					pattern_place += pattern_move * 0.5 * part;
					vec4 texel = textureLod(light_projector, pattern_place.xy / max(pattern_place.z, 0.0001) + 0.5, lod);
					light += part * (OUTPUT_IS_SRGB ? to_linear(texel.rgb) : texel.rgb) * texel.a;
					pattern_place += pattern_move * 0.5 * part;
				}
				pattern = mix(vec3(1.0), PATTERN_BRIGHTNESS * light / reads, pattern_strength);
			}
#ifdef USE_SHAPE
			pattern *= color;
#endif
			sum += pattern * strength;
		}
		sum *= step_length;
	}

	vec3 result = light_color * sum * density * lamp_visibility * BRIGHTNESS;
	ALBEDO = OUTPUT_IS_SRGB ? to_srgb(result) : result;
}
)";
		shaders[i].instantiate();
		shaders[i]->set_code(code);
	}
}

void LightBeam3D::finish_shaders() {
	for (Ref<Shader> &shader : shaders) {
		shader.unref();
	}
	dust_noise.unref();
}

Ref<ImageTexture3D> LightBeam3D::_get_dust_noise() {
	if (dust_noise.is_null()) {
		constexpr int SIZE = 32; // As in the shader.
		RandomPCG random(7); // The same clouds in every run.
		Vector<Ref<Image>> images;
		for (int i = 0; i < SIZE; i++) {
			Vector<uint8_t> bytes;
			bytes.resize(SIZE * SIZE);
			for (uint8_t &byte : bytes) {
				byte = random.rand() % 256;
			}
			images.push_back(Image::create_from_data(SIZE, SIZE, false, Image::FORMAT_L8, bytes));
		}
		dust_noise.instantiate();
		dust_noise->create(Image::FORMAT_L8, SIZE, SIZE, SIZE, false, images);
	}
	return dust_noise;
}

void LightBeam3D::_own_shader_changed() {
	for (const KeyValue<ShaderMaterial *, OwnLook *> &E : own_looks) {
		E.value->is_shader_changed = true;
	}
}

// A ShaderMaterial tells nobody that a parameter has changed. So each own material is looked at once per frame, not each beam.
void LightBeam3D::_check_own_looks() {
	for (const KeyValue<ShaderMaterial *, OwnLook *> &E : own_looks) {
		_check_own_look(E.key, *E.value);
	}
}

void LightBeam3D::_check_own_look(ShaderMaterial *p_material, OwnLook &r_look) {
	Ref<Shader> shader = p_material->get_shader();
	if (shader.is_valid() && shader->get_mode() != Shader::MODE_SPATIAL) {
		shader.unref();
	}

	const bool is_new = r_look.is_shader_changed || shader != r_look.shader;
	if (is_new) {
		r_look.is_shader_changed = false;
		const Callable shader_changed = callable_mp_static(&LightBeam3D::_own_shader_changed);
		if (shader != r_look.shader) {
			// Counted, because several materials can have the same shader.
			if (r_look.shader.is_valid()) {
				r_look.shader->disconnect_changed(shader_changed);
			}
			if (shader.is_valid()) {
				shader->connect_changed(shader_changed, CONNECT_REFERENCE_COUNTED);
			}
			r_look.shader = shader;
		}

		r_look.names.clear();
		if (shader.is_valid()) {
			List<PropertyInfo> uniforms;
			shader->get_shader_uniform_list(&uniforms);
			for (const PropertyInfo &uniform : uniforms) {
				bool is_set_by_node = false;
				for (int i = 0; i < UNIFORM_PUBLIC_MAX; i++) {
					is_set_by_node = is_set_by_node || uniform.name == uniform_names[i];
				}
				if (!is_set_by_node) {
					r_look.names.push_back(uniform.name);
				}
			}
		}
		r_look.values.clear();
		r_look.values.resize(r_look.names.size());
	}

	for (uint32_t i = 0; i < r_look.names.size(); i++) {
		Variant value = p_material->get_shader_parameter(r_look.names[i]);
		if (value.get_type() == Variant::OBJECT) {
			const RID texture = value;
			value = texture.is_valid() ? Variant(texture) : Variant();
		}
		if (value.get_type() == r_look.values[i].get_type() && value == r_look.values[i]) {
			continue;
		}
		r_look.values[i] = value;
		if (!is_new) {
			for (const LightBeam3D *beam : r_look.beams) {
				if (beam->drawn_material.is_valid()) {
					RS::get_singleton()->material_set_param(beam->drawn_material, r_look.names[i], value);
				}
			}
		}
	}

	const RID next_pass = _light_beam_get_rid(p_material->get_next_pass());
	const int render_priority = p_material->get_render_priority();
	const bool is_order_changed = next_pass != r_look.next_pass || render_priority != r_look.render_priority;
	r_look.next_pass = next_pass;
	r_look.render_priority = render_priority;

	if (is_new || is_order_changed) {
		for (LightBeam3D *beam : r_look.beams) {
			beam->drawn_shader = RID(); // Makes the material of the beam anew.
			beam->dirty = true;
			beam->_update();
		}
	}
}

void LightBeam3D::_enter_own_look() {
	if (material.is_null() || own_look) {
		return;
	}
	drawn_shader = RID(); // The material may have changed while the beam did not follow it.
	const Callable check = callable_mp_static(&LightBeam3D::_check_own_looks);
	if (own_looks.is_empty()) {
		RS::get_singleton()->connect(SNAME("frame_pre_draw"), check);
	}
	OwnLook **found = own_looks.getptr(material.ptr());
	if (found) {
		own_look = *found;
	} else {
		own_look = memnew(OwnLook);
		own_looks.insert(material.ptr(), own_look);
		_check_own_look(material.ptr(), *own_look);
	}
	own_look->beams.push_back(this);
}

void LightBeam3D::_leave_own_look() {
	if (!own_look) {
		return;
	}
	own_look->beams.erase(this);
	if (own_look->beams.is_empty()) {
		if (own_look->shader.is_valid()) {
			own_look->shader->disconnect_changed(callable_mp_static(&LightBeam3D::_own_shader_changed));
		}
		own_looks.erase(material.ptr());
		memdelete(own_look);
		if (own_looks.is_empty()) {
			RS::get_singleton()->disconnect(SNAME("frame_pre_draw"), callable_mp_static(&LightBeam3D::_check_own_looks));
		}
	}
	own_look = nullptr;
}

LightBeam3D::Shape LightBeam3D::_get_shape() const {
	Shape shape;
	if (!light) {
		return shape;
	}
	const float spot_range = _light_beam_limit(light->get_param(Light3D::PARAM_RANGE), 0.0);
	const float spot_angle = _light_beam_limit(light->get_param(Light3D::PARAM_SPOT_ANGLE), 0.0, 89.99);
	if (spot_range <= 0.0f) {
		return shape;
	}
	const float limited_length = _light_beam_limit(length, 0.0, spot_range);
	shape.length = limited_length > 0.0f ? limited_length : spot_range;
	shape.start_radius = _light_beam_limit(start_radius, 0.0);
	// The beam starts as wide as the lamp, and has the width of the light at its range. So both patterns meet on the wall.
	shape.slope = MAX(Math::tan(Math::deg_to_rad(spot_angle)) - shape.start_radius / spot_range, 0.0f);
	// Like the light, the beam ends at the same distance from the lamp in every direction.
	const float side_angle = Math::atan(shape.slope);
	shape.shoulder = shape.length * Math::cos(side_angle);
	shape.end_radius = shape.start_radius + shape.length * Math::sin(side_angle);
	return shape;
}

Array LightBeam3D::_build_arrays(const Shape &p_shape) const {
	constexpr int SIDES = 24;
	const float grow = 1.001 / Math::cos(Math::PI / SIDES); // The flat sides touch the round beam from outside.
	const Vector2 profile[5] = {
		// Distance along the beam, radius.
		Vector2(0, 0),
		Vector2(0, p_shape.start_radius * grow),
		Vector2(p_shape.shoulder, p_shape.end_radius * grow),
		Vector2(p_shape.length, p_shape.end_radius * grow),
		Vector2(p_shape.length, 0),
	};

	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	for (int part = 0; part < 4; part++) {
		const Vector2 from = profile[part];
		const Vector2 to = profile[part + 1];
		const Vector2 outside = Vector2(from.y - to.y, to.x - from.x).normalized();
		if (outside.is_zero_approx()) {
			continue;
		}
		const int first = vertices.size();
		for (int i = 0; i <= SIDES; i++) {
			const float turn = Math::TAU * (i % SIDES) / SIDES;
			const Vector3 side(Math::cos(turn), Math::sin(turn), 0);
			for (const Vector2 &point : { from, to }) {
				vertices.push_back(side * point.y + Vector3(0, 0, -point.x));
				normals.push_back(side * outside.y + Vector3(0, 0, -outside.x));
				uvs.push_back(Vector2(float(i) / SIDES, point.x / p_shape.length));
			}
			if (i < SIDES) {
				const int corner = first + i * 2;
				for (const int index : { corner, corner + 2, corner + 1, corner + 1, corner + 2, corner + 3 }) {
					indices.push_back(index);
				}
			}
		}
	}

	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = vertices;
	arrays[RSE::ARRAY_NORMAL] = normals;
	arrays[RSE::ARRAY_TEX_UV] = uvs;
	arrays[RSE::ARRAY_INDEX] = indices;
	return arrays;
}

Array LightBeam3D::build_arrays() const {
	return is_drawn() ? _build_arrays(_get_shape()) : Array();
}

Variant LightBeam3D::_get_uniform(Uniform p_uniform, const Shape &p_shape) const {
	switch (p_uniform) {
		case UNIFORM_LIGHT_COLOR: {
			Color color = light->get_color().srgb_to_linear();
			if (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
				color *= light->get_correlated_color().srgb_to_linear();
			}
			return Vector3(color.r, color.g, color.b) * light->get_param(Light3D::PARAM_ENERGY);
		}
		case UNIFORM_SPOT_ANGLE:
			return light->get_param(Light3D::PARAM_SPOT_ANGLE);
		case UNIFORM_SPOT_RANGE:
			return light->get_param(Light3D::PARAM_RANGE);
		case UNIFORM_LIGHT_PROJECTOR: {
			const Ref<Texture2D> projector = light->get_projector();
			return _light_beam_get_texture(projector);
		}
		case UNIFORM_DENSITY:
			return _light_beam_limit(density, 0.0);
		case UNIFORM_LENGTH:
			return _light_beam_limit(length, 0.0, light->get_param(Light3D::PARAM_RANGE));
		case UNIFORM_START_RADIUS:
			return p_shape.start_radius;
		case UNIFORM_PATTERN_STRENGTH:
			return _light_beam_limit(pattern_strength, 0.0, 1.0);
		case UNIFORM_LENGTH_FALLOFF:
			return falloffs[DIRECTION_LENGTH].has_curve() ? 0.0f : _get_falloff_value(DIRECTION_LENGTH);
		case UNIFORM_LENGTH_FALLOFF_CURVE:
			return _light_beam_get_texture(falloffs[DIRECTION_LENGTH].curve_texture);
		case UNIFORM_LENGTH_COLOR_GRADIENT:
			return _light_beam_get_texture(falloffs[DIRECTION_LENGTH].gradient_texture);
		case UNIFORM_RADIAL_FALLOFF:
			return falloffs[DIRECTION_RADIAL].has_curve() ? 0.0f : _get_falloff_value(DIRECTION_RADIAL);
		case UNIFORM_RADIAL_FALLOFF_CURVE:
			return _light_beam_get_texture(falloffs[DIRECTION_RADIAL].curve_texture);
		case UNIFORM_RADIAL_COLOR_GRADIENT:
			return _light_beam_get_texture(falloffs[DIRECTION_RADIAL].gradient_texture);
		case UNIFORM_DUST_AMOUNT:
			return _light_beam_limit(dust_amount, 0.0, 1.0);
		case UNIFORM_DUST_SCALE:
			return _light_beam_limit(dust_scale, 0.01);
		case UNIFORM_DUST_VELOCITY:
			return dust_velocity;
		case UNIFORM_CAMERA_FADE_DISTANCE:
			return _light_beam_limit(camera_fade_distance, 0.0);
		case UNIFORM_WALL_FADE_DISTANCE:
			return _light_beam_limit(wall_fade_distance, 0.0);
		case UNIFORM_QUALITY:
			return int(quality);
		case UNIFORM_BEAM_LENGTH:
			return p_shape.length;
		case UNIFORM_BEAM_SLOPE:
			return p_shape.slope;
		case UNIFORM_USE_PATTERN:
			return light->get_projector().is_valid() && pattern_strength > 0.0f;
		case UNIFORM_LIGHT_FADE:
			return light->is_distance_fade_enabled() ? Vector2(MAX(light->get_distance_fade_begin(), (real_t)0.0), light->get_distance_fade_length()) : Vector2(-1, 0);
		case UNIFORM_DUST_NOISE:
			return dust_amount > 0.0f ? Variant(_get_dust_noise()->get_rid()) : Variant();
		case UNIFORM_LENGTH_SHAPE:
			return _light_beam_get_texture(falloffs[DIRECTION_LENGTH].shape);
		case UNIFORM_RADIAL_SHAPE:
			return _light_beam_get_texture(falloffs[DIRECTION_RADIAL].shape);
		case UNIFORM_RADIUS_OFFSET:
			return falloffs[DIRECTION_LENGTH].has_curve() ? 0.0f : LIGHT_BEAM_RADIUS_OFFSET; // With a curve, one sees what is drawn.
		case UNIFORM_MAX:
			break;
	}
	return Variant();
}

Variant LightBeam3D::get_uniform(const StringName &p_name) const {
	if (light) {
		for (int i = 0; i < UNIFORM_PUBLIC_MAX; i++) {
			if (p_name == uniform_names[i]) {
				return _get_uniform(Uniform(i), _get_shape());
			}
		}
	}
	return Variant();
}

bool LightBeam3D::is_drawn() const {
	return light && light->is_shown() && !light->is_negative() && light->get_param(Light3D::PARAM_ENERGY) > 0.0 && light->get_param(Light3D::PARAM_SPOT_ANGLE) < 90.0 && density > 0.0f && _get_shape().end_radius > 0.0f;
}

void LightBeam3D::light_changed() {
	_queue_update();
}

void LightBeam3D::light_moved() {
	// With physics interpolation the scene tree does it, see fti_update_servers_xform().
	if (is_inside_tree() && is_visible_in_tree() && !get_tree()->is_physics_interpolation_enabled()) {
		RS::get_singleton()->instance_set_transform(get_instance(), light->get_global_transform().orthonormalized());
	}
}

void LightBeam3D::fti_update_servers_xform() {
	if (light) {
		RS::get_singleton()->instance_set_transform(get_instance(), light->get_global_transform_interpolated().orthonormalized());
	}
}

float LightBeam3D::_get_falloff_value(Direction p_direction) const {
	return _light_beam_limit(falloffs[p_direction].value, 0.0, p_direction == DIRECTION_LENGTH ? 8.0 : 1.0);
}

// For the shader of the node. The numbers give the same as in the shader without curves and gradients.
float LightBeam3D::_get_falloff_strength(Direction p_direction, float p_place) const {
	const Falloff &falloff = falloffs[p_direction];
	if (falloff.has_curve()) {
		// A curve can end above 0. Then the last bit takes the hardness out of the edge.
		return _light_beam_limit(falloff.curve->sample(p_place), 0.0) * (1.0 - Math::smoothstep(0.98f, 1.0f, p_place));
	}
	const float value = _get_falloff_value(p_direction);
	if (p_direction == DIRECTION_LENGTH) {
		const float rest = 1.0 - p_place;
		return Math::pow(rest, value) * MIN(rest * 10.0f, 1.0f);
	}
	return 1.0 - Math::smoothstep(0.98f - 0.95f * value, 1.0f, p_place);
}

bool LightBeam3D::_has_shape() const {
	for (const Falloff &falloff : falloffs) {
		if (falloff.has_curve() || falloff.has_gradient()) {
			return true;
		}
	}
	return false;
}

void LightBeam3D::_falloff_changed() {
	are_falloffs_drawn = false;
	bool is_list_changed = false;
	for (Falloff &falloff : falloffs) {
		if (falloff.is_value_replaced != falloff.has_curve()) {
			falloff.is_value_replaced = !falloff.is_value_replaced;
			is_list_changed = true;
		}
	}
	if (is_list_changed) {
		notify_property_list_changed(); // The value gets gray, or can be changed again.
	}
	_queue_update();
}

template <typename T>
void LightBeam3D::_set_falloff_field(Ref<T> &r_field, const Ref<T> &p_field) {
	if (r_field == p_field) {
		return;
	}
	// Counted, because both directions can have the same one.
	const Callable changed = callable_mp(this, &LightBeam3D::_falloff_changed);
	if (r_field.is_valid()) {
		r_field->disconnect_changed(changed);
	}
	r_field = p_field;
	if (r_field.is_valid()) {
		r_field->connect_changed(changed, CONNECT_REFERENCE_COUNTED);
	}
	_falloff_changed();
}

void LightBeam3D::_update_falloffs(bool p_is_own) {
	if (are_falloffs_drawn) {
		return;
	}
	are_falloffs_drawn = true;

	const bool has_shape = _has_shape();
	for (int i = 0; i < DIRECTION_MAX; i++) {
		Falloff &falloff = falloffs[i];
		if (!p_is_own && has_shape) {
			_light_beam_draw_line(falloff.shape, Image::FORMAT_RGBAH, true, [&](float p_place) {
				const float strength = _get_falloff_strength(Direction(i), p_place);
				const Color color = falloff.has_gradient() ? falloff.gradient->get_color_at_offset(p_place).srgb_to_linear() : Color(1, 1, 1);
				return Color(color.r, color.g, color.b) * (strength * color.a);
			});
		} else {
			falloff.shape.unref();
		}
		if (p_is_own && falloff.has_curve()) {
			_light_beam_draw_line(falloff.curve_texture, Image::FORMAT_RH, false, [&](float p_place) {
				return Color(falloff.curve->sample(p_place), 0, 0);
			});
		} else {
			falloff.curve_texture.unref();
		}
		if (p_is_own && falloff.has_gradient()) {
			_light_beam_draw_line(falloff.gradient_texture, Image::FORMAT_RGBAH, false, [&](float p_place) {
				return falloff.gradient->get_color_at_offset(p_place).srgb_to_linear();
			});
		} else {
			falloff.gradient_texture.unref();
		}
	}
}

void LightBeam3D::_queue_update() {
	if (!dirty && is_inside_tree()) {
		dirty = true;
		// Runs before the next frame is drawn, once for all changes.
		callable_mp(this, &LightBeam3D::_update).call_deferred();
	}
}

void LightBeam3D::_update() {
	if (!dirty || !is_inside_tree()) {
		return;
	}
	dirty = false;
	update_configuration_warnings();

	if (!is_drawn()) {
		if (get_base().is_valid()) {
			set_base(RID());
		}
		return;
	}
	const Shape shape = _get_shape();
	_update_mesh(shape);
	_update_material(shape);
	_update_light_range();
	if (get_base() != mesh) {
		set_base(mesh);
	}
}

void LightBeam3D::_update_mesh(const Shape &p_shape) {
	if (mesh.is_valid() && p_shape == drawn_shape) {
		return;
	}
	if (mesh.is_null()) {
		mesh = RS::get_singleton()->mesh_create();
	} else {
		RS::get_singleton()->mesh_clear(mesh);
	}
	drawn_shape = p_shape;
	RS::get_singleton()->mesh_add_surface_from_arrays(mesh, RSE::PRIMITIVE_TRIANGLES, _build_arrays(p_shape));
	if (drawn_material.is_valid()) {
		RS::get_singleton()->mesh_surface_set_material(mesh, 0, drawn_material);
	}
	if (mesh_is_centered) {
		mesh_is_centered = false;
		RS::get_singleton()->mesh_set_custom_aabb(mesh, AABB());
	}
}

void LightBeam3D::_update_material(const Shape &p_shape) {
	const bool is_own = own_look && own_look->shader.is_valid(); // Without a shader the normal look stays.
	const RID shader = is_own ? own_look->shader->get_rid() : shaders[(dust_amount > 0.0f ? 1 : 0) + (_has_shape() ? 2 : 0)]->get_rid();

	if (drawn_material.is_null() || shader != drawn_shader) {
		const RID old_material = drawn_material;
		drawn_shader = shader;
		are_falloffs_drawn = false; // An own shader gets other textures.
		drawn_material = RS::get_singleton()->material_create();
		RS::get_singleton()->material_set_shader(drawn_material, shader);
		if (is_own) {
			RS::get_singleton()->material_set_render_priority(drawn_material, own_look->render_priority);
			RS::get_singleton()->material_set_next_pass(drawn_material, own_look->next_pass);
			for (uint32_t i = 0; i < own_look->names.size(); i++) {
				if (own_look->values[i].get_type() != Variant::NIL) {
					RS::get_singleton()->material_set_param(drawn_material, own_look->names[i], own_look->values[i]);
				}
			}
		}
		RS::get_singleton()->mesh_surface_set_material(mesh, 0, drawn_material);
		RS::get_singleton()->instance_geometry_set_unlit(get_instance(), !is_own); // No lamp lights a beam. An own look can be lit.
		if (old_material.is_valid()) {
			RS::get_singleton()->free_rid(old_material);
		}
		for (Variant &value : drawn_uniforms) {
			value = Variant();
		}
	}

	_update_falloffs(is_own);
	for (int i = 0; i < (is_own ? UNIFORM_PUBLIC_MAX : UNIFORM_MAX); i++) {
		const Variant value = _get_uniform(Uniform(i), p_shape);
		if (value.get_type() != drawn_uniforms[i].get_type() || value != drawn_uniforms[i]) {
			drawn_uniforms[i] = value;
			RS::get_singleton()->material_set_param(drawn_material, uniform_names[i], value);
		}
	}
}

// An own shader knows nothing of the distance fade of the light. So the beam is taken out where the light is gone.
void LightBeam3D::_update_light_range() {
	const bool needs_light_range = own_look && own_look->shader.is_valid() && light->is_distance_fade_enabled();
	if (!needs_light_range && !has_light_range) {
		return;
	}
	has_light_range = needs_light_range;

	float range_end = get_visibility_range_end();
	float range_end_margin = get_visibility_range_end_margin();
	if (needs_light_range) {
		const float light_end = MAX(light->get_distance_fade_begin() + light->get_distance_fade_length(), (real_t)0.001);
		if (range_end <= 0.0f || light_end < range_end) {
			range_end = light_end;
			range_end_margin = 0.0;
		}
		if (!mesh_is_centered) {
			// The distance is measured to the center of the box. The lamp has to be there.
			mesh_is_centered = true;
			const Vector3 corner(drawn_shape.end_radius, drawn_shape.end_radius, drawn_shape.length);
			RS::get_singleton()->mesh_set_custom_aabb(mesh, AABB(-corner * 1.01, corner * 2.02));
		}
	} else if (mesh_is_centered) {
		mesh_is_centered = false;
		RS::get_singleton()->mesh_set_custom_aabb(mesh, AABB());
	}
	RS::get_singleton()->instance_geometry_set_visibility_range(get_instance(), get_visibility_range_begin(), range_end, get_visibility_range_begin_margin(), range_end_margin, (RSE::VisibilityRangeFadeMode)get_visibility_range_fade_mode());
}

void LightBeam3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			light = Object::cast_to<SpotLight3D>(get_parent());
			if (light) {
				light->add_beam(this);
				fti_update_servers_xform();
			}
			_enter_own_look();
			dirty = false;
			_queue_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (light) {
				light->remove_beam(this);
				light = nullptr;
			}
			_leave_own_look();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				fti_update_servers_xform(); // It does not follow while it is hidden.
			}
		} break;
	}
}

void LightBeam3D::set_density(float p_density) {
	density = p_density;
	_queue_update();
}

float LightBeam3D::get_density() const {
	return density;
}

void LightBeam3D::set_length(float p_length) {
	length = p_length;
	_queue_update();
}

float LightBeam3D::get_length() const {
	return length;
}

void LightBeam3D::set_start_radius(float p_radius) {
	start_radius = p_radius;
	_queue_update();
}

float LightBeam3D::get_start_radius() const {
	return start_radius;
}

void LightBeam3D::set_pattern_strength(float p_strength) {
	pattern_strength = p_strength;
	_queue_update();
}

float LightBeam3D::get_pattern_strength() const {
	return pattern_strength;
}

void LightBeam3D::set_length_falloff(float p_falloff) {
	falloffs[DIRECTION_LENGTH].value = p_falloff;
	_falloff_changed();
}

float LightBeam3D::get_length_falloff() const {
	return falloffs[DIRECTION_LENGTH].value;
}

void LightBeam3D::set_length_falloff_curve(const Ref<Curve> &p_curve) {
	_set_falloff_field(falloffs[DIRECTION_LENGTH].curve, p_curve);
}

Ref<Curve> LightBeam3D::get_length_falloff_curve() const {
	return falloffs[DIRECTION_LENGTH].curve;
}

void LightBeam3D::set_length_color_gradient(const Ref<Gradient> &p_gradient) {
	_set_falloff_field(falloffs[DIRECTION_LENGTH].gradient, p_gradient);
}

Ref<Gradient> LightBeam3D::get_length_color_gradient() const {
	return falloffs[DIRECTION_LENGTH].gradient;
}

void LightBeam3D::set_radial_falloff(float p_falloff) {
	falloffs[DIRECTION_RADIAL].value = p_falloff;
	_falloff_changed();
}

float LightBeam3D::get_radial_falloff() const {
	return falloffs[DIRECTION_RADIAL].value;
}

void LightBeam3D::set_radial_falloff_curve(const Ref<Curve> &p_curve) {
	_set_falloff_field(falloffs[DIRECTION_RADIAL].curve, p_curve);
}

Ref<Curve> LightBeam3D::get_radial_falloff_curve() const {
	return falloffs[DIRECTION_RADIAL].curve;
}

void LightBeam3D::set_radial_color_gradient(const Ref<Gradient> &p_gradient) {
	_set_falloff_field(falloffs[DIRECTION_RADIAL].gradient, p_gradient);
}

Ref<Gradient> LightBeam3D::get_radial_color_gradient() const {
	return falloffs[DIRECTION_RADIAL].gradient;
}

void LightBeam3D::set_dust_amount(float p_amount) {
	dust_amount = p_amount;
	_queue_update();
}

float LightBeam3D::get_dust_amount() const {
	return dust_amount;
}

void LightBeam3D::set_dust_scale(float p_scale) {
	dust_scale = p_scale;
	_queue_update();
}

float LightBeam3D::get_dust_scale() const {
	return dust_scale;
}

void LightBeam3D::set_dust_velocity(const Vector3 &p_velocity) {
	dust_velocity = p_velocity;
	_queue_update();
}

Vector3 LightBeam3D::get_dust_velocity() const {
	return dust_velocity;
}

void LightBeam3D::set_camera_fade_distance(float p_distance) {
	camera_fade_distance = p_distance;
	_queue_update();
}

float LightBeam3D::get_camera_fade_distance() const {
	return camera_fade_distance;
}

void LightBeam3D::set_wall_fade_distance(float p_distance) {
	wall_fade_distance = p_distance;
	_queue_update();
}

float LightBeam3D::get_wall_fade_distance() const {
	return wall_fade_distance;
}

void LightBeam3D::set_quality(PatternQuality p_quality) {
	ERR_FAIL_INDEX(int(p_quality), int(PATTERN_QUALITY_MAX));
	quality = p_quality;
	_queue_update();
}

LightBeam3D::PatternQuality LightBeam3D::get_quality() const {
	return quality;
}

void LightBeam3D::set_material(const Ref<ShaderMaterial> &p_material) {
	ERR_MAIN_THREAD_GUARD;
	if (material == p_material) {
		return;
	}
	_leave_own_look();
	material = p_material;
	drawn_shader = RID(); // Two own materials can have the same shader.
	if (is_inside_tree()) {
		_enter_own_look();
		_queue_update();
	}
}

Ref<ShaderMaterial> LightBeam3D::get_material() const {
	return material;
}

AABB LightBeam3D::get_aabb() const {
	if (!is_drawn()) {
		return AABB();
	}
	const Shape shape = _get_shape();
	return AABB(Vector3(-shape.end_radius, -shape.end_radius, -shape.length), Vector3(shape.end_radius * 2, shape.end_radius * 2, shape.length));
}

PackedStringArray LightBeam3D::get_configuration_warnings() const {
	PackedStringArray warnings = GeometryInstance3D::get_configuration_warnings();

	const SpotLight3D *parent = Object::cast_to<SpotLight3D>(get_parent());
	if (!parent) {
		warnings.push_back(RTR("LightBeam3D only works as a child of a SpotLight3D."));
	} else if (parent->get_param(Light3D::PARAM_SPOT_ANGLE) >= 90.0) {
		warnings.push_back(RTR("LightBeam3D needs a light with an angle below 90 degrees."));
	}

	return warnings;
}

void LightBeam3D::_validate_property(PropertyInfo &p_property) const {
	if ((p_property.name == "length_falloff" && falloffs[DIRECTION_LENGTH].has_curve()) || (p_property.name == "radial_falloff" && falloffs[DIRECTION_RADIAL].has_curve())) {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY; // The curve takes its place. It is kept and counts again without the curve.
	}
}

void LightBeam3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_density", "density"), &LightBeam3D::set_density);
	ClassDB::bind_method(D_METHOD("get_density"), &LightBeam3D::get_density);

	ClassDB::bind_method(D_METHOD("set_length", "length"), &LightBeam3D::set_length);
	ClassDB::bind_method(D_METHOD("get_length"), &LightBeam3D::get_length);

	ClassDB::bind_method(D_METHOD("set_start_radius", "radius"), &LightBeam3D::set_start_radius);
	ClassDB::bind_method(D_METHOD("get_start_radius"), &LightBeam3D::get_start_radius);

	ClassDB::bind_method(D_METHOD("set_pattern_strength", "strength"), &LightBeam3D::set_pattern_strength);
	ClassDB::bind_method(D_METHOD("get_pattern_strength"), &LightBeam3D::get_pattern_strength);

	ClassDB::bind_method(D_METHOD("set_length_falloff", "falloff"), &LightBeam3D::set_length_falloff);
	ClassDB::bind_method(D_METHOD("get_length_falloff"), &LightBeam3D::get_length_falloff);

	ClassDB::bind_method(D_METHOD("set_length_falloff_curve", "curve"), &LightBeam3D::set_length_falloff_curve);
	ClassDB::bind_method(D_METHOD("get_length_falloff_curve"), &LightBeam3D::get_length_falloff_curve);

	ClassDB::bind_method(D_METHOD("set_length_color_gradient", "gradient"), &LightBeam3D::set_length_color_gradient);
	ClassDB::bind_method(D_METHOD("get_length_color_gradient"), &LightBeam3D::get_length_color_gradient);

	ClassDB::bind_method(D_METHOD("set_radial_falloff", "falloff"), &LightBeam3D::set_radial_falloff);
	ClassDB::bind_method(D_METHOD("get_radial_falloff"), &LightBeam3D::get_radial_falloff);

	ClassDB::bind_method(D_METHOD("set_radial_falloff_curve", "curve"), &LightBeam3D::set_radial_falloff_curve);
	ClassDB::bind_method(D_METHOD("get_radial_falloff_curve"), &LightBeam3D::get_radial_falloff_curve);

	ClassDB::bind_method(D_METHOD("set_radial_color_gradient", "gradient"), &LightBeam3D::set_radial_color_gradient);
	ClassDB::bind_method(D_METHOD("get_radial_color_gradient"), &LightBeam3D::get_radial_color_gradient);

	ClassDB::bind_method(D_METHOD("set_dust_amount", "amount"), &LightBeam3D::set_dust_amount);
	ClassDB::bind_method(D_METHOD("get_dust_amount"), &LightBeam3D::get_dust_amount);

	ClassDB::bind_method(D_METHOD("set_dust_scale", "scale"), &LightBeam3D::set_dust_scale);
	ClassDB::bind_method(D_METHOD("get_dust_scale"), &LightBeam3D::get_dust_scale);

	ClassDB::bind_method(D_METHOD("set_dust_velocity", "velocity"), &LightBeam3D::set_dust_velocity);
	ClassDB::bind_method(D_METHOD("get_dust_velocity"), &LightBeam3D::get_dust_velocity);

	ClassDB::bind_method(D_METHOD("set_camera_fade_distance", "distance"), &LightBeam3D::set_camera_fade_distance);
	ClassDB::bind_method(D_METHOD("get_camera_fade_distance"), &LightBeam3D::get_camera_fade_distance);

	ClassDB::bind_method(D_METHOD("set_wall_fade_distance", "distance"), &LightBeam3D::set_wall_fade_distance);
	ClassDB::bind_method(D_METHOD("get_wall_fade_distance"), &LightBeam3D::get_wall_fade_distance);

	ClassDB::bind_method(D_METHOD("set_quality", "quality"), &LightBeam3D::set_quality);
	ClassDB::bind_method(D_METHOD("get_quality"), &LightBeam3D::get_quality);

	ClassDB::bind_method(D_METHOD("set_material", "material"), &LightBeam3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &LightBeam3D::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "density", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_density", "get_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_length", "get_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_radius", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_start_radius", "get_start_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pattern_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_pattern_strength", "get_pattern_strength");

	ADD_GROUP("Falloff", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length_falloff", PROPERTY_HINT_RANGE, "0,8,0.01"), "set_length_falloff", "get_length_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "length_falloff_curve", PROPERTY_HINT_RESOURCE_TYPE, Curve::get_class_static()), "set_length_falloff_curve", "get_length_falloff_curve");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "length_color_gradient", PROPERTY_HINT_RESOURCE_TYPE, Gradient::get_class_static()), "set_length_color_gradient", "get_length_color_gradient");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radial_falloff", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_radial_falloff", "get_radial_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "radial_falloff_curve", PROPERTY_HINT_RESOURCE_TYPE, Curve::get_class_static()), "set_radial_falloff_curve", "get_radial_falloff_curve");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "radial_color_gradient", PROPERTY_HINT_RESOURCE_TYPE, Gradient::get_class_static()), "set_radial_color_gradient", "get_radial_color_gradient");

	ADD_GROUP("Dust", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_dust_amount", "get_dust_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dust_scale", PROPERTY_HINT_RANGE, "0.01,10,0.01,or_greater,suffix:m"), "set_dust_scale", "get_dust_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "dust_velocity", PROPERTY_HINT_NONE, "suffix:m/s"), "set_dust_velocity", "get_dust_velocity");

	ADD_GROUP("Fade", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "camera_fade_distance", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_camera_fade_distance", "get_camera_fade_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wall_fade_distance", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_wall_fade_distance", "get_wall_fade_distance");

	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_quality", "get_quality");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, ShaderMaterial::get_class_static()), "set_material", "get_material");

	BIND_ENUM_CONSTANT(PATTERN_QUALITY_LOW);
	BIND_ENUM_CONSTANT(PATTERN_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(PATTERN_QUALITY_HIGH);
}

LightBeam3D::LightBeam3D() {
	falloffs[DIRECTION_LENGTH].value = 1.0;
	falloffs[DIRECTION_RADIAL].value = 0.5;
	set_instance_use_identity_transform(true); // Only the place of the lamp counts, see light_moved().
	set_cast_shadows_setting(SHADOW_CASTING_SETTING_OFF);
	set_gi_mode(GI_MODE_DISABLED);
}

LightBeam3D::~LightBeam3D() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	if (mesh.is_valid()) {
		RS::get_singleton()->free_rid(mesh);
	}
	if (drawn_material.is_valid()) {
		RS::get_singleton()->free_rid(drawn_material);
	}
}
