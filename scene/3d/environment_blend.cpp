/**************************************************************************/
/*  environment_blend.cpp                                                 */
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

#include "environment_blend.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "scene/resources/animation.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

LocalVector<EnvironmentBlend::Rule> EnvironmentBlend::rules;

EnvironmentBlend::Rule EnvironmentBlend::_make_rule(const PropertyInfo &p_property) {
	static const char *const prefixes[EFFECT_MAX] = { "", "fog_", "volumetric_fog_", "glow_", "ssao_", "ssil_", "adjustment_" };
	static const char *const strengths[] = {
		"fog_density",
		"fog_height_density", // Height fog and the fog on the sky do not follow the density.
		"fog_sky_affect",
		"volumetric_fog_density",
		"glow_intensity",
		"glow_mix", // The blend mode Mix reads this one, the others the intensity.
		"glow_map_strength",
		"ssao_intensity",
		"ssil_intensity",
		"adjustment_brightness",
		"adjustment_contrast",
		"adjustment_saturation",
	};
	static const char *const switches[] = {
		"background_camera_feed_id", // Names something: between feed 1 and 3 there is no feed 2.
		"background_canvas_max_layer",
		"sdfgi_cascades", // A mix would rebuild SDFGI in every frame.
		"sdfgi_min_cell_size",
	};

	Rule rule;
	rule.property = p_property.name;
	for (int i = EFFECT_NONE + 1; i < EFFECT_MAX; i++) {
		if (p_property.name.begins_with(prefixes[i])) {
			rule.effect = Effect(i);
		}
	}

	if (p_property.name == "sky" || p_property.name == "background_mode") {
		rule.kind = KIND_SKY;
		return rule;
	}
	if (p_property.name == "sky_rotation") {
		rule.kind = KIND_ROTATION;
		return rule;
	}
	if (p_property.name == "sky_custom_fov" || p_property.name == "fog_depth_end") {
		rule.kind = KIND_CAMERA;
		return rule;
	}
	if (p_property.name == "glow_map") {
		rule.kind = KIND_GLOW_MAP;
		return rule;
	}
	if (rule.effect != EFFECT_NONE && p_property.name == String(prefixes[rule.effect]) + "enabled") {
		rule.kind = KIND_EFFECT_ON;
		return rule;
	}
	for (const char *strength : strengths) {
		if (p_property.name == strength) {
			rule.kind = KIND_STRENGTH;
			return rule;
		}
	}
	for (const char *name : switches) {
		if (p_property.name == name) {
			return rule;
		}
	}

	// Every other value by its type, so a property that Godot adds later has its rule too.
	const bool is_number = p_property.type == Variant::INT && p_property.hint != PROPERTY_HINT_ENUM && p_property.hint != PROPERTY_HINT_FLAGS;
	if (is_number || p_property.type == Variant::FLOAT || p_property.type == Variant::COLOR || p_property.type == Variant::VECTOR2 || p_property.type == Variant::VECTOR3) {
		rule.kind = KIND_MIX;
	}
	return rule;
}

const LocalVector<EnvironmentBlend::Rule> &EnvironmentBlend::_get_rules() {
	if (rules.is_empty()) {
		List<PropertyInfo> properties;
		ClassDB::get_property_list(Environment::get_class_static(), &properties, true);
		for (const PropertyInfo &property : properties) {
			if (property.usage & PROPERTY_USAGE_STORAGE) {
				rules.push_back(_make_rule(property));
			}
		}
	}
	return rules;
}

void EnvironmentBlend::clear_rules() {
	rules.reset();
}

// Values only: the sky and the textures are shared. In the order of the properties, since the setters
// of the background and the fog mode also write a value of the fog that comes later in the list.
Ref<Environment> EnvironmentBlend::_copy_look(const Ref<Environment> &p_look) {
	Ref<Environment> copy;
	copy.instantiate();
	for (const Rule &rule : _get_rules()) {
		copy->set(rule.property, p_look->get(rule.property));
	}
	return copy;
}

bool EnvironmentBlend::_has_effect(const Ref<Environment> &p_look, Effect p_effect) {
	switch (p_effect) {
		case EFFECT_FOG:
			return p_look->is_fog_enabled();
		case EFFECT_VOLUMETRIC_FOG:
			return p_look->is_volumetric_fog_enabled();
		case EFFECT_GLOW:
			return p_look->is_glow_enabled();
		case EFFECT_SSAO:
			return p_look->is_ssao_enabled();
		case EFFECT_SSIL:
			return p_look->is_ssil_enabled();
		case EFFECT_ADJUSTMENT:
			return p_look->is_adjustment_enabled();
		case EFFECT_NONE:
		case EFFECT_MAX:
			break;
	}
	return false;
}

Variant EnvironmentBlend::_mix(const Variant &p_from, const Variant &p_to, double p_weight) {
	if (p_from == p_to) {
		return p_to;
	}
	if (p_from.get_type() == Variant::INT) {
		// To the nearest whole number, a half to the larger one: the same on the way in and back.
		return int64_t(Math::floor(Math::lerp(double(p_from), double(p_to), p_weight) + 0.5));
	}
	return Animation::interpolate_variant(p_from, p_to, p_weight);
}

EnvironmentBlend::Moment EnvironmentBlend::_get_moment() const {
	Moment moment;
	// Elastic, Back and Spring leave 0 to 1: held, so no value goes past one of the two looks.
	moment.weight = CLAMP(double(Tween::run_equation(timing.curve, timing.ease, elapsed, 0.0, 1.0, timing.duration)), 0.0, 1.0);
	moment.second_half = elapsed >= timing.duration * 0.5;
	return moment;
}

// A value whose effect is on in both looks or in none, or that belongs to no effect.
Variant EnvironmentBlend::_get_plain_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const {
	Variant from = from_environment->get(p_rule.property);
	Variant to = p_to->get(p_rule.property);

	switch (p_rule.kind) {
		case KIND_MIX: {
			if (p_rule.property == SNAME("background_color")) {
				// The color of Clear Color or of a black sky is no value of a look. It only counts beside
				// another kind of color: two looks with Clear Color show it anyway.
				if (_is_color_mix(p_to)) {
					from = _get_plain_color(from_environment);
					to = _get_plain_color(p_to);
				}
			} else if (p_rule.property == SNAME("sdfgi_energy") && from_environment->is_sdfgi_enabled() != p_to->is_sdfgi_enabled()) {
				return p_to->is_sdfgi_enabled() ? to : from; // SDFGI switches, so its energy is the one of the look that has it.
			} else if (sky_fade == SKY_FADE_BACKGROUND && p_rule.property == SNAME("ambient_light_sky_contribution")) {
				// The light of a plain background is all of its color, whatever this value says.
				if (_is_plain_color(from_environment) && from_environment->get_ambient_source() == Environment::AMBIENT_SOURCE_BG) {
					from = 1.0;
				}
				if (_is_plain_color(p_to) && p_to->get_ambient_source() == Environment::AMBIENT_SOURCE_BG) {
					to = 1.0;
				}
			}
			return _mix(from, to, p_moment.weight);
		}
		case KIND_CAMERA: {
			const bool from_is_camera = double(from) <= 0.0;
			const bool to_is_camera = double(to) <= 0.0;
			if (from_is_camera != to_is_camera) {
				const double camera_value = p_rule.property == SNAME("sky_custom_fov") ? camera_view.fov : camera_view.far_distance;
				if (camera_value <= 0.0) {
					break; // Nothing to mix with.
				}
				(from_is_camera ? from : to) = camera_value;
			}
			return _mix(from, to, p_moment.weight);
		}
		case KIND_ROTATION: {
			if (from == to) {
				return to;
			}
			// The short way: from 350 to 10 degrees over 0.
			const Quaternion from_rotation = Quaternion::from_euler(from.operator Vector3());
			const Quaternion to_rotation = Quaternion::from_euler(to.operator Vector3());
			return from_rotation.slerp(to_rotation, p_moment.weight).get_euler();
		}
		case KIND_STRENGTH: {
			if (p_rule.property == SNAME("glow_map_strength")) {
				const bool from_has_map = from_environment->get_glow_map().is_valid();
				const bool to_has_map = p_to->get_glow_map().is_valid();
				if (from_has_map && !to_has_map) {
					to = 0.0;
				} else if (to_has_map && !from_has_map) {
					from = 0.0;
				}
			}
			return _mix(from, to, p_moment.weight);
		}
		case KIND_GLOW_MAP: {
			// In one look only: it stays as long as its strength moves.
			if (from_environment->get_glow_map().is_null()) {
				return to;
			}
			if (p_to->get_glow_map().is_null()) {
				return from;
			}
			return p_moment.second_half ? to : from;
		}
		case KIND_SKY:
			return _get_sky_value(p_rule, p_to, p_moment);
		case KIND_SWITCH:
		case KIND_EFFECT_ON:
			break;
	}
	return p_moment.second_half ? to : from;
}

// A value whose effect is on in one look only. All but its strength are the ones of that look, all the time.
Variant EnvironmentBlend::_get_effect_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment, bool p_comes) const {
	const Ref<Environment> &owner = p_comes ? p_to : from_environment;
	// At strength 0 the glow of this mode is a black screen: it switches instead.
	const bool can_fade = p_rule.effect != EFFECT_GLOW || owner->get_glow_blend_mode() != Environment::GLOW_BLEND_MODE_REPLACE;
	const Variant value = owner->get(p_rule.property);

	if (p_rule.kind == KIND_EFFECT_ON) {
		return can_fade || p_comes == p_moment.second_half;
	}
	if (p_rule.kind == KIND_STRENGTH && can_fade && p_rule.property != SNAME("glow_map_strength")) {
		const double neutral = p_rule.effect == EFFECT_ADJUSTMENT ? 1.0 : 0.0;
		return p_comes ? _mix(neutral, value, p_moment.weight) : _mix(value, neutral, p_moment.weight);
	}
	if (p_rule.property == SNAME("adjustment_color_correction") && p_comes != p_moment.second_half) {
		return Ref<Texture>(); // It has no strength, so it comes or goes at half of the time.
	}
	return value;
}

// The background and its sky: the working sky while two skies mix, else both switch at half of the time.
Variant EnvironmentBlend::_get_sky_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const {
	if (sky_fade != SKY_FADE_NONE && p_rule.property == SNAME("sky")) {
		return working_sky;
	}
	if (sky_fade == SKY_FADE_BACKGROUND) {
		return Environment::BG_SKY;
	}
	if (p_rule.property == SNAME("background_mode") && _is_color_mix(p_to)) {
		return Environment::BG_COLOR; // Shows the mixed `background_color`.
	}
	return p_moment.second_half ? p_to->get(p_rule.property) : from_environment->get(p_rule.property);
}

bool EnvironmentBlend::_is_plain_color(const Ref<Environment> &p_look) {
	return p_look->get_background() == Environment::BG_COLOR || p_look->get_background() == Environment::BG_CLEAR_COLOR;
}

bool EnvironmentBlend::_has_sky_light(const Ref<Environment> &p_look) {
	return p_look->get_ambient_source() == Environment::AMBIENT_SOURCE_SKY || p_look->get_reflection_source() == Environment::REFLECTION_SOURCE_SKY;
}

// Null: nothing to mix with. The renderers draw a sky with no material black.
Ref<Sky> EnvironmentBlend::_get_usable_sky(const Ref<Environment> &p_look) {
	const Ref<Sky> sky = p_look->get_sky();
	return sky.is_valid() && sky->get_material().is_valid() ? sky : Ref<Sky>();
}

Color EnvironmentBlend::_get_plain_color(const Ref<Environment> &p_look) {
	if (p_look->get_background() == Environment::BG_CLEAR_COLOR) {
		return RS::get_singleton()->get_default_clear_color();
	}
	return p_look->get_background() == Environment::BG_COLOR ? p_look->get_bg_color() : Color();
}

// Two backgrounds of one color each, but of another kind. A sky with no material is black.
bool EnvironmentBlend::_is_color_mix(const Ref<Environment> &p_to) const {
	if (from_environment->get_background() == p_to->get_background()) {
		return false;
	}
	for (const Ref<Environment> &look : { from_environment, p_to }) {
		const bool is_black_sky = look->get_background() == Environment::BG_SKY && _get_usable_sky(look).is_null();
		if (!_is_plain_color(look) && !is_black_sky) {
			return false;
		}
	}
	return true;
}

EnvironmentBlend::SkyFade EnvironmentBlend::_get_sky_fade(const Ref<Environment> &p_to) const {
	const bool from_sky = from_environment->get_background() == Environment::BG_SKY;
	const bool to_sky = p_to->get_background() == Environment::BG_SKY;
	if (from_sky || to_sky) {
		if (_is_color_mix(p_to)) {
			return SKY_FADE_NONE; // A black sky beside a plain color shows as a color.
		}
		return (from_sky || _is_plain_color(from_environment)) && (to_sky || _is_plain_color(p_to)) ? SKY_FADE_BACKGROUND : SKY_FADE_NONE;
	}
	const bool has_skies = _get_usable_sky(from_environment).is_valid() && _get_usable_sky(p_to).is_valid();
	return has_skies && _has_sky_light(from_environment) && _has_sky_light(p_to) ? SKY_FADE_LIGHT : SKY_FADE_NONE;
}

// Always from the mix at the call, so every frame and every further call in the same frame finds the same pair.
void EnvironmentBlend::_update_sky_mix(const Ref<Environment> &p_to, const Moment &p_moment) {
	sky_fade = _get_sky_fade(p_to);
	sky_mix = from_sky_mix; // Stays as it is until the background switches.
	if (sky_fade == SKY_FADE_NONE) {
		return;
	}

	const bool in_background = sky_fade == SKY_FADE_BACKGROUND;
	const Ref<Sky> to_sky = in_background && _is_plain_color(p_to) ? Ref<Sky>() : _get_usable_sky(p_to);
	Color from_color = _get_plain_color(from_environment);
	double weight_from = 0.0;
	double weight_to = 1.0;
	bool from_has_color = false;

	if (from_sky_mix.is_shown && !(in_background && _is_plain_color(from_environment))) {
		from_color = from_sky_mix.color;
		from_has_color = from_sky_mix.has_color();
		if (to_sky == sky_mix.base || to_sky == sky_mix.over) {
			// The way back, or on again: the same two skies from the weight they have.
			weight_from = from_sky_mix.weight;
			weight_to = to_sky == sky_mix.base ? 0.0 : 1.0;
		} else {
			// A third sky: the old pair jumps to its nearer one.
			if (from_sky_mix.weight >= 0.5) {
				sky_mix.base = from_sky_mix.over;
			}
			sky_mix.over = to_sky;
		}
	} else {
		sky_mix.base = in_background && _is_plain_color(from_environment) ? Ref<Sky>() : _get_usable_sky(from_environment);
		sky_mix.over = to_sky;
		if (sky_mix.base == sky_mix.over) {
			sky_fade = SKY_FADE_NONE; // One sky in both looks is not mixed.
			sky_mix = SkyMix();
			return;
		}
	}

	sky_mix.is_shown = true;
	sky_mix.weight = Math::lerp(weight_from, weight_to, p_moment.weight);
	sky_mix.color = from_color;
	if (to_sky.is_null()) {
		const Color to_color = _get_plain_color(p_to);
		sky_mix.color = from_has_color ? from_color.lerp(to_color, p_moment.weight) : to_color;
	}

	if (working_sky.is_null()) {
		working_sky.instantiate();
		working_sky->set_process_mode(Sky::PROCESS_MODE_INCREMENTAL);
	}
	const Ref<Sky> &sized_like = to_sky.is_valid() ? to_sky : (sky_mix.base.is_valid() ? sky_mix.base : sky_mix.over);
	if (working_sky->get_radiance_size() != sized_like->get_radiance_size()) {
		working_sky->set_radiance_size(sized_like->get_radiance_size());
	}
}

void EnvironmentBlend::_update_working_sky() {
	if (!sky_mix.is_shown) {
		return;
	}
	if (sky_mix.has_color()) {
		_update_color_sky();
	}
	const Ref<Material> base = sky_mix.base.is_valid() ? sky_mix.base->get_material() : Ref<Material>(color_sky_material);
	const Ref<Material> over = sky_mix.over.is_valid() ? sky_mix.over->get_material() : Ref<Material>(color_sky_material);
	if (working_sky->get_material() != base) {
		working_sky->set_material(base);
	}
	RS::get_singleton()->sky_set_blend(working_sky->get_rid(), over.is_valid() ? over->get_rid() : RID(), sky_mix.weight);
}

void EnvironmentBlend::_update_color_sky() {
	if (color_sky_material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		// Fog tints the background of a plain color, but not the light it gives: FOG puts the light in place of the fogged sky.
		shader->set_code(R"(
shader_type sky;

uniform vec4 plain_color : source_color;
uniform vec4 plain_light; // Linear, with the energy of the background.

void sky() {
	COLOR = plain_color.rgb;
	if (AT_CUBEMAP_PASS) {
		FOG = plain_light;
	}
}
)");
		color_sky_material.instantiate();
		color_sky_material->set_shader(shader);
	}

	const Color linear = sky_mix.color.srgb_to_linear() * displayed_environment->get_bg_energy_multiplier();
	// With physical light units the renderer also applies the exposure of the camera, which is not known here.
	const bool has_exposure = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units");
	const Vector4 light(linear.r, linear.g, linear.b, has_exposure ? 0.0 : 1.0);
	if (color_sky_material->get_shader_parameter(SNAME("plain_color")) != Variant(sky_mix.color)) {
		color_sky_material->set_shader_parameter(SNAME("plain_color"), sky_mix.color);
	}
	if (color_sky_material->get_shader_parameter(SNAME("plain_light")) != Variant(light)) {
		color_sky_material->set_shader_parameter(SNAME("plain_light"), light);
	}
}

void EnvironmentBlend::_update_displayed(const Ref<Environment> &p_to) {
	const Moment moment = _get_moment();
	_update_sky_mix(p_to, moment);
	for (const Rule &rule : _get_rules()) {
		const bool from_has_effect = _has_effect(from_environment, rule.effect);
		const bool to_has_effect = _has_effect(p_to, rule.effect);
		const Variant value = from_has_effect == to_has_effect ? _get_plain_value(rule, p_to, moment) : _get_effect_value(rule, p_to, moment, to_has_effect);
		if (displayed_environment->get(rule.property) != value) {
			displayed_environment->set(rule.property, value);
		}
	}
	_update_working_sky();
}

void EnvironmentBlend::start(const Ref<Environment> &p_shown, const Ref<Environment> &p_to, const EnvironmentTransitionTiming &p_timing) {
	if (phase != PHASE_RUNNING) {
		from_environment = _copy_look(p_shown);
		from_sky_mix = SkyMix();
	} else if (elapsed > 0.0) {
		from_environment = displayed_environment; // Already a copy, and no longer mixed.
		from_sky_mix = sky_mix.is_shown && from_environment->get_sky() == working_sky ? sky_mix : SkyMix();
	} // Else another call before the first step: it starts at the same look.

	displayed_environment.instantiate();
	elapsed = 0.0;
	timing = p_timing;
	phase = PHASE_RUNNING;
	_update_displayed(p_to);
}

void EnvironmentBlend::start_cut() {
	stop();
	phase = PHASE_CUT_SIGNAL;
}

void EnvironmentBlend::stop() {
	phase = PHASE_IDLE;
	displayed_environment.unref();
	from_environment.unref();
	from_sky_mix = SkyMix();
	sky_mix = SkyMix();
	if (working_sky.is_valid()) {
		// Holds no sky of the user between two changes. The renderer still knows what the light of the working sky shows.
		working_sky->set_material(Ref<Material>());
		RS::get_singleton()->sky_set_blend(working_sky->get_rid(), RID(), 0.0);
	}
}

bool EnvironmentBlend::advance(double p_delta, const Ref<Environment> &p_to) {
	if (phase == PHASE_RUNNING) {
		elapsed += p_delta;
		if (elapsed < timing.duration) {
			_update_displayed(p_to);
			return false;
		}
	}
	const bool has_ended = phase != PHASE_IDLE;
	stop();
	return has_ended;
}
