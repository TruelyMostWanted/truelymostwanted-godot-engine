/**************************************************************************/
/*  environment_transition.h                                              */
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

#include "core/io/resource.h"
#include "scene/animation/tween.h"

// How long and with which curve. A running change holds a copy of the one of its resource.
struct EnvironmentTransitionTiming {
	float duration = 1.0f; // In seconds.
	Tween::TransitionType curve = Tween::TRANS_LINEAR;
	Tween::EaseType ease = Tween::EASE_IN_OUT;
};

class EnvironmentTransition : public Resource {
	GDCLASS(EnvironmentTransition, Resource);

	EnvironmentTransitionTiming timing;

protected:
	static void _bind_methods();

public:
	void set_duration(float p_duration);
	float get_duration() const { return timing.duration; }

	void set_curve(Tween::TransitionType p_curve);
	Tween::TransitionType get_curve() const { return timing.curve; }

	void set_ease(Tween::EaseType p_ease);
	Tween::EaseType get_ease() const { return timing.ease; }

	const EnvironmentTransitionTiming &get_timing() const { return timing; }
};
