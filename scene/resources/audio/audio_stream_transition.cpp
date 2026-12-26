/**************************************************************************/
/*  audio_stream_transition.cpp                                           */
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

#include "audio_stream_transition.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"

void AudioStreamTransition::set_mode(Mode p_mode) {
	ERR_FAIL_INDEX_MSG((int)p_mode, (int)MODE_MAX, vformat("Unknown mode: %d. Nothing changed.", (int)p_mode));
	mode = p_mode;
	notify_property_list_changed();
	emit_changed();
}

AudioStreamTransition::Mode AudioStreamTransition::get_mode() const {
	return mode;
}

void AudioStreamTransition::set_fade_out_duration(float p_duration) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_duration) || p_duration < 0.0f, vformat("The fade out cannot take a negative time: %s s. Nothing changed.", String::num_real(p_duration, false)));
	fade_out_duration = p_duration;
	emit_changed();
}

float AudioStreamTransition::get_fade_out_duration() const {
	return fade_out_duration;
}

void AudioStreamTransition::set_fade_in_duration(float p_duration) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_duration) || p_duration < 0.0f, vformat("The fade in cannot take a negative time: %s s. Nothing changed.", String::num_real(p_duration, false)));
	fade_in_duration = p_duration;
	emit_changed();
}

float AudioStreamTransition::get_fade_in_duration() const {
	return fade_in_duration;
}

void AudioStreamTransition::set_curve(AudioMixerServer::FadeCurve p_curve) {
	ERR_FAIL_INDEX_MSG((int)p_curve, (int)AudioMixerServer::FADE_CURVE_EQUAL_POWER + 1, vformat("Unknown curve: %d. Nothing changed.", (int)p_curve));
	curve = p_curve;
	emit_changed();
}

AudioMixerServer::FadeCurve AudioStreamTransition::get_curve() const {
	return curve;
}

void AudioStreamTransition::_validate_property(PropertyInfo &p_property) const {
	// A cut uses neither the times nor the curve. They stay saved for another mode.
	if (mode == MODE_CUT && (p_property.name == "fade_out_duration" || p_property.name == "fade_in_duration" || p_property.name == "curve")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void AudioStreamTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &AudioStreamTransition::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &AudioStreamTransition::get_mode);
	ClassDB::bind_method(D_METHOD("set_fade_out_duration", "value"), &AudioStreamTransition::set_fade_out_duration);
	ClassDB::bind_method(D_METHOD("get_fade_out_duration"), &AudioStreamTransition::get_fade_out_duration);
	ClassDB::bind_method(D_METHOD("set_fade_in_duration", "value"), &AudioStreamTransition::set_fade_in_duration);
	ClassDB::bind_method(D_METHOD("get_fade_in_duration"), &AudioStreamTransition::get_fade_in_duration);
	ClassDB::bind_method(D_METHOD("set_curve", "value"), &AudioStreamTransition::set_curve);
	ClassDB::bind_method(D_METHOD("get_curve"), &AudioStreamTransition::get_curve);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Cut,Crossfade,Fade Out In"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_out_duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_fade_out_duration", "get_fade_out_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_in_duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_fade_in_duration", "get_fade_in_duration");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "curve", PROPERTY_HINT_ENUM, "Linear,Ease In,Ease Out,Equal Power"), "set_curve", "get_curve");

	BIND_ENUM_CONSTANT(MODE_CUT);
	BIND_ENUM_CONSTANT(MODE_CROSSFADE);
	BIND_ENUM_CONSTANT(MODE_FADE_OUT_IN);
	BIND_ENUM_CONSTANT(MODE_MAX);
}
