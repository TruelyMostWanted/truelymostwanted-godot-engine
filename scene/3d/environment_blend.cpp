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
				// The color of Clear Color is no value of a look. It only counts beside a Color:
				// two looks with Clear Color show it anyway.
				const Color clear_color = RS::get_singleton()->get_default_clear_color();
				if (from_environment->get_background() == Environment::BG_CLEAR_COLOR && p_to->get_background() == Environment::BG_COLOR) {
					from = clear_color;
				} else if (from_environment->get_background() == Environment::BG_COLOR && p_to->get_background() == Environment::BG_CLEAR_COLOR) {
					to = clear_color;
				}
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

// The background and its sky. The mix of two skies belongs here; without it both switch at half of the time.
Variant EnvironmentBlend::_get_sky_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const {
	const Environment::BGMode from_mode = from_environment->get_background();
	const Environment::BGMode to_mode = p_to->get_background();
	const bool mixes_colors = (from_mode == Environment::BG_COLOR && to_mode == Environment::BG_CLEAR_COLOR) || (from_mode == Environment::BG_CLEAR_COLOR && to_mode == Environment::BG_COLOR);
	if (mixes_colors && p_rule.property == SNAME("background_mode")) {
		return Environment::BG_COLOR; // Shows the mixed `background_color`.
	}
	return p_moment.second_half ? p_to->get(p_rule.property) : from_environment->get(p_rule.property);
}

void EnvironmentBlend::_update_displayed(const Ref<Environment> &p_to) {
	const Moment moment = _get_moment();
	for (const Rule &rule : _get_rules()) {
		const bool from_has_effect = _has_effect(from_environment, rule.effect);
		const bool to_has_effect = _has_effect(p_to, rule.effect);
		const Variant value = from_has_effect == to_has_effect ? _get_plain_value(rule, p_to, moment) : _get_effect_value(rule, p_to, moment, to_has_effect);
		if (displayed_environment->get(rule.property) != value) {
			displayed_environment->set(rule.property, value);
		}
	}
}

void EnvironmentBlend::start(const Ref<Environment> &p_shown, const Ref<Environment> &p_to, const EnvironmentTransitionTiming &p_timing) {
	if (phase != PHASE_RUNNING) {
		from_environment = _copy_look(p_shown);
	} else if (elapsed > 0.0) {
		from_environment = displayed_environment; // Already a copy, and no longer mixed.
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
