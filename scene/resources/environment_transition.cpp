/**************************************************************************/
/*  environment_transition.cpp                                            */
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

#include "environment_transition.h"

#include "core/object/class_db.h"

void EnvironmentTransition::set_duration(float p_duration) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_duration) || p_duration < 0.0f, vformat("The duration of an EnvironmentTransition must be 0 or more seconds, not %s.", String::num(p_duration)));
	timing.duration = p_duration;
	emit_changed();
}

void EnvironmentTransition::set_curve(Tween::TransitionType p_curve) {
	ERR_FAIL_INDEX(p_curve, Tween::TRANS_MAX);
	timing.curve = p_curve;
	emit_changed();
}

void EnvironmentTransition::set_ease(Tween::EaseType p_ease) {
	ERR_FAIL_INDEX(p_ease, Tween::EASE_MAX);
	timing.ease = p_ease;
	emit_changed();
}

void EnvironmentTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_duration", "value"), &EnvironmentTransition::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &EnvironmentTransition::get_duration);
	ClassDB::bind_method(D_METHOD("set_curve", "value"), &EnvironmentTransition::set_curve);
	ClassDB::bind_method(D_METHOD("get_curve"), &EnvironmentTransition::get_curve);
	ClassDB::bind_method(D_METHOD("set_ease", "value"), &EnvironmentTransition::set_ease);
	ClassDB::bind_method(D_METHOD("get_ease"), &EnvironmentTransition::get_ease);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0,60,0.01,or_greater,suffix:s"), "set_duration", "get_duration");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "curve", PROPERTY_HINT_ENUM, "Linear,Sine,Quint,Quart,Quad,Expo,Elastic,Cubic,Circ,Bounce,Back,Spring"), "set_curve", "get_curve");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ease", PROPERTY_HINT_ENUM, "In,Out,In Out,Out In"), "set_ease", "get_ease");
}
