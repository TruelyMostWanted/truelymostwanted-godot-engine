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

// The running change of a WorldEnvironment: a private copy that is mixed from one look to another.
// The looks of the user are only read.
class EnvironmentBlend {
	enum Phase : uint8_t {
		PHASE_IDLE,
		PHASE_RUNNING,
		PHASE_CUT_SIGNAL, // A cut shows at once and waits one frame for its signal.
	};

	enum Kind : uint8_t {
		KIND_MIX,
		KIND_SWITCH, // Once, at half of the time.
		KIND_ROTATION,
		KIND_STRENGTH, // Moves to or from its neutral value while its effect comes or goes.
		KIND_EFFECT_ON,
		KIND_GLOW_MAP,
		KIND_SKY,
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
	double elapsed = 0.0;
	EnvironmentTransitionTiming timing;
	Phase phase = PHASE_IDLE;

	static Rule _make_rule(const PropertyInfo &p_property);
	static const LocalVector<Rule> &_get_rules();
	static Ref<Environment> _copy_look(const Ref<Environment> &p_look);
	static bool _has_effect(const Ref<Environment> &p_look, Effect p_effect);
	static Variant _mix(const Variant &p_from, const Variant &p_to, double p_weight);

	Moment _get_moment() const;
	Variant _get_plain_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const;
	Variant _get_effect_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment, bool p_comes) const;
	Variant _get_sky_value(const Rule &p_rule, const Ref<Environment> &p_to, const Moment &p_moment) const;
	void _update_displayed(const Ref<Environment> &p_to);

public:
	static void clear_rules();

	bool is_running() const { return phase == PHASE_RUNNING; }
	const Ref<Environment> &get_displayed_environment() const { return displayed_environment; }

	// `p_shown` is the look to start at when no change runs.
	void start(const Ref<Environment> &p_shown, const Ref<Environment> &p_to, const EnvironmentTransitionTiming &p_timing);
	void start_cut();
	void stop();
	// Returns true when the change has ended with this step.
	bool advance(double p_delta, const Ref<Environment> &p_to);
};
