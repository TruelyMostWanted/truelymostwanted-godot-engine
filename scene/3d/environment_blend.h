/**************************************************************************/
/*  environment_blend.h                                                   */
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

#include "core/templates/local_vector.h"
#include "scene/resources/environment.h"
#include "scene/resources/environment_transition.h"
#include "scene/resources/sky.h"

// The running change of a WorldEnvironment: a private copy that is mixed from one look to another.
// The looks of the user are only read.
class EnvironmentBlend {
public:
	// Two skies on the working sky. A side with no sky is a plain color, at most one of the two.
	struct SkyMix {
		Ref<Sky> base; // Seen at weight 0.
		Ref<Sky> over; // Drawn over it, seen alone at weight 1.
		double weight = 0.0;
		Color color;
		bool is_shown = false; // The displayed look has the working sky.

		bool has_color() const { return base.is_null() || over.is_null(); }
	};

	// What a 0 in `sky_custom_fov` and `fog_depth_end` stands for. 0 here: there is no such value.
	struct CameraView {
		double fov = 0.0; // Vertical, in degrees.
		double far_distance = 0.0;
	};

private:
	enum Phase : uint8_t {
		PHASE_IDLE,
		PHASE_RUNNING,
		PHASE_CUT_SIGNAL, // A cut shows at once and waits one frame for its signal.
	};

	enum Kind : uint8_t {
		KIND_MIX,
		KIND_SWITCH, // Once, at half of the time.
		KIND_CAMERA, // 0 stands for the value of the camera.
		KIND_ROTATION,
		KIND_STRENGTH, // Moves to or from its neutral value while its effect comes or goes.
		KIND_EFFECT_ON,
		KIND_GLOW_MAP,
		KIND_SKY,
	};

	enum SkyFade : uint8_t {
		SKY_FADE_NONE,
		SKY_FADE_LIGHT, // The background is no sky in both looks, but both get their light from one.
		SKY_FADE_BACKGROUND,
	};

	enum Effect : uint8_t {
		EFFECT_NONE,
		EFFECT_FOG,
		EFFECT_VOLUMETRIC_FOG,
		EFFECT_GLOW,
		EFFECT_SSAO,
		EFFECT_SSIL,
		EFFECT_ADJUSTMENT,
		EFFECT_MAX,
	};

	struct Rule {
		StringName property;
		Kind kind = KIND_SWITCH;
		Effect effect = EFFECT_NONE;
	};

	// Where the change stands in this frame.
	struct Moment {
		double weight = 0.0; // Bent by the curve, 0 to 1.
		bool second_half = false; // Of the time, not of the weight.
	};

	static LocalVector<Rule> rules; // One per saved property of Environment, in the order of its properties.

	Ref<Environment> displayed_environment;
	Ref<Environment> from_environment;
	Ref<Sky> working_sky; // Kept after a change, so the next one does not build its light again.
	Ref<ShaderMaterial> color_sky_material; // A plain color as a sky.
	SkyMix from_sky_mix; // What the working sky showed at the call.
	SkyMix sky_mix;
	SkyFade sky_fade = SKY_FADE_NONE;
	double elapsed = 0.0;
	EnvironmentTransitionTiming timing;
	CameraView camera_view;
	Phase phase = PHASE_IDLE;

	static Rule _make_rule(const PropertyInfo &p_property);
	static const LocalVector<Rule> &_get_rules();
	static Ref<Environment> _copy_look(const Ref<Environment> &p_look);
	static bool _has_effect(const Ref<Environment> &p_look, Effect p_effect);
	static Variant _mix(const Variant &p_from, const Variant &p_to, double p_weight);

	static bool _is_plain_color(const Ref<Environment> &p_look);
	static bool _has_sky_light(const Ref<Environment> &p_look);
	static Ref<Sky> _get_usable_sky(const Ref<Environment> &p_look);
	static Color _get_plain_color(const Ref<Environment> &p_look);

	Moment _get_moment() const;
	bool _is_color_mix(const Ref<Environment> &p_to) const;
	SkyFade _get_sky_fade(const Ref<Environment> &p_to) const;
	void _update_sky_mix(const Ref<Environment> &p_to, const Moment &p_moment);
	void _update_working_sky();
	void _update_color_sky();
	Variant _get_plain_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const;
	Variant _get_effect_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment, bool p_comes) const;
	Variant _get_sky_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const;
	void _update_displayed(const Ref<Environment> &p_to);

public:
	static void clear_rules();

	bool is_running() const { return phase == PHASE_RUNNING; }
	const Ref<Environment> &get_displayed_environment() const { return displayed_environment; }
	const SkyMix &get_sky_mix() const { return sky_mix; }

	// Before every start() and advance(): the camera may move its values during a change.
	void set_camera_view(const CameraView &p_view) { camera_view = p_view; }
	// `p_shown` is the look to start at when no change runs.
	void start(const Ref<Environment> &p_shown, const Ref<Environment> &p_to, const EnvironmentTransitionTiming &p_timing);
	void start_cut();
	void stop();
	// Returns true when the change has ended with this step.
	bool advance(double p_delta, const Ref<Environment> &p_to);
};
