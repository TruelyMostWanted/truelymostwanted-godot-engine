/**************************************************************************/
/*  audio_stream_transition_rule.cpp                                      */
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

#include "audio_stream_transition_rule.h"

#include "core/object/class_db.h"

static constexpr const char *STREAM_PATH_HINT = "*.wav,*.aif,*.aiff,*.aifc,*.ogg,*.mp3,*.mp2,*.mp1,*.opus,*.tres,*.res";

void AudioStreamTransitionRule::set_from_path(const String &p_path) {
	from_path = p_path;
	emit_changed();
}

String AudioStreamTransitionRule::get_from_path() const {
	return from_path;
}

void AudioStreamTransitionRule::set_to_path(const String &p_path) {
	to_path = p_path;
	emit_changed();
}

String AudioStreamTransitionRule::get_to_path() const {
	return to_path;
}

void AudioStreamTransitionRule::set_transition(const Ref<AudioStreamTransition> &p_transition) {
	transition = p_transition;
	emit_changed();
}

Ref<AudioStreamTransition> AudioStreamTransitionRule::get_transition() const {
	return transition;
}

void AudioStreamTransitionRule::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_from_path", "value"), &AudioStreamTransitionRule::set_from_path);
	ClassDB::bind_method(D_METHOD("get_from_path"), &AudioStreamTransitionRule::get_from_path);
	ClassDB::bind_method(D_METHOD("set_to_path", "value"), &AudioStreamTransitionRule::set_to_path);
	ClassDB::bind_method(D_METHOD("get_to_path"), &AudioStreamTransitionRule::get_to_path);
	ClassDB::bind_method(D_METHOD("set_transition", "value"), &AudioStreamTransitionRule::set_transition);
	ClassDB::bind_method(D_METHOD("get_transition"), &AudioStreamTransitionRule::get_transition);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "from_path", PROPERTY_HINT_FILE, STREAM_PATH_HINT), "set_from_path", "get_from_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "to_path", PROPERTY_HINT_FILE, STREAM_PATH_HINT), "set_to_path", "get_to_path");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "transition", PROPERTY_HINT_RESOURCE_TYPE, AudioStreamTransition::get_class_static()), "set_transition", "get_transition");
}
