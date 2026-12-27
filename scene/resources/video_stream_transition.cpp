/**************************************************************************/
/*  video_stream_transition.cpp                                           */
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

#include "video_stream_transition.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"

void VideoStreamTransition::set_mode(Mode p_mode) {
	ERR_FAIL_INDEX_MSG((int)p_mode, (int)MODE_MAX, vformat("Unknown mode: %d. Nothing changed.", (int)p_mode));
	mode = p_mode;
	notify_property_list_changed();
	emit_changed();
}

VideoStreamTransition::Mode VideoStreamTransition::get_mode() const {
	return mode;
}

void VideoStreamTransition::set_duration(float p_duration) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_duration) || p_duration < 0.0f, vformat("The change cannot take a negative time: %s s. Nothing changed.", String::num_real(p_duration, false)));
	ERR_FAIL_COND_MSG(p_duration == Math::INF, "The change cannot take an endless time. Nothing changed.");
	duration = p_duration;
	emit_changed();
}

float VideoStreamTransition::get_duration() const {
	return duration;
}

void VideoStreamTransition::set_fade_out_duration(float p_duration) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_duration) || p_duration < 0.0f, vformat("The fade out cannot take a negative time: %s s. Nothing changed.", String::num_real(p_duration, false)));
	ERR_FAIL_COND_MSG(p_duration == Math::INF, "The fade out cannot take an endless time. Nothing changed.");
	fade_out_duration = p_duration;
	emit_changed();
}

float VideoStreamTransition::get_fade_out_duration() const {
	return fade_out_duration;
}

void VideoStreamTransition::set_fade_in_duration(float p_duration) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_duration) || p_duration < 0.0f, vformat("The fade in cannot take a negative time: %s s. Nothing changed.", String::num_real(p_duration, false)));
	ERR_FAIL_COND_MSG(p_duration == Math::INF, "The fade in cannot take an endless time. Nothing changed.");
	fade_in_duration = p_duration;
	emit_changed();
}

float VideoStreamTransition::get_fade_in_duration() const {
	return fade_in_duration;
}

void VideoStreamTransition::set_color(const Color &p_color) {
	color = p_color;
	emit_changed();
}

Color VideoStreamTransition::get_color() const {
	return color;
}

void VideoStreamTransition::set_material(const Ref<ShaderMaterial> &p_material) {
	material = p_material;
	emit_changed();
}

Ref<ShaderMaterial> VideoStreamTransition::get_material() const {
	return material;
}

bool VideoStreamTransition::is_material_usable() const {
	return material.is_valid() && material->get_shader().is_valid() && material->get_shader()->get_mode() == Shader::MODE_TEXTURE_BLIT;
}

void VideoStreamTransition::_validate_property(PropertyInfo &p_property) const {
	// Only the values that the mode uses are shown. The others stay saved for another mode.
	bool is_used = true;
	if (p_property.name == "duration") {
		is_used = mode == MODE_CROSSFADE || mode == MODE_SHADER;
	} else if (p_property.name == "fade_out_duration" || p_property.name == "fade_in_duration" || p_property.name == "color") {
		is_used = mode == MODE_FADE_OUT_IN;
	} else if (p_property.name == "material") {
		is_used = mode == MODE_SHADER;
	}
	if (!is_used) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void VideoStreamTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &VideoStreamTransition::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &VideoStreamTransition::get_mode);
	ClassDB::bind_method(D_METHOD("set_duration", "value"), &VideoStreamTransition::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &VideoStreamTransition::get_duration);
	ClassDB::bind_method(D_METHOD("set_fade_out_duration", "value"), &VideoStreamTransition::set_fade_out_duration);
	ClassDB::bind_method(D_METHOD("get_fade_out_duration"), &VideoStreamTransition::get_fade_out_duration);
	ClassDB::bind_method(D_METHOD("set_fade_in_duration", "value"), &VideoStreamTransition::set_fade_in_duration);
	ClassDB::bind_method(D_METHOD("get_fade_in_duration"), &VideoStreamTransition::get_fade_in_duration);
	ClassDB::bind_method(D_METHOD("set_color", "value"), &VideoStreamTransition::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &VideoStreamTransition::get_color);
	ClassDB::bind_method(D_METHOD("set_material", "value"), &VideoStreamTransition::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &VideoStreamTransition::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Cut,Crossfade,Fade Out In,Shader"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_duration", "get_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_out_duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_fade_out_duration", "get_fade_out_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_in_duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_fade_in_duration", "get_fade_in_duration");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, ShaderMaterial::get_class_static()), "set_material", "get_material");

	BIND_ENUM_CONSTANT(MODE_CUT);
	BIND_ENUM_CONSTANT(MODE_CROSSFADE);
	BIND_ENUM_CONSTANT(MODE_FADE_OUT_IN);
	BIND_ENUM_CONSTANT(MODE_SHADER);
	BIND_ENUM_CONSTANT(MODE_MAX);
}
