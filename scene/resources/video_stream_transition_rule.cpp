/**************************************************************************/
/*  video_stream_transition_rule.cpp                                      */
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

#include "video_stream_transition_rule.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/resources/video_stream.h"

static constexpr const char *STREAM_PATH_HINT = "*.webm,*.ogv,*.tres,*.res";

void VideoStreamTransitionRule::set_from_path(const String &p_path) {
	from_path = p_path;
	emit_changed();
}

String VideoStreamTransitionRule::get_from_path() const {
	return from_path;
}

void VideoStreamTransitionRule::set_to_path(const String &p_path) {
	to_path = p_path;
	emit_changed();
}

String VideoStreamTransitionRule::get_to_path() const {
	return to_path;
}

void VideoStreamTransitionRule::set_transition(const Ref<VideoStreamTransition> &p_transition) {
	transition = p_transition;
	emit_changed();
}

Ref<VideoStreamTransition> VideoStreamTransitionRule::get_transition() const {
	return transition;
}

void VideoStreamTransitionRule::_validate_property(PropertyInfo &p_property) const {
	// An extension can bring formats of its own, so the file dialog asks the loaders.
	if (Engine::get_singleton()->is_editor_hint() && (p_property.name == "from_path" || p_property.name == "to_path")) {
		List<String> extensions;
		ResourceLoader::get_recognized_extensions_for_type(VideoStream::get_class_static(), &extensions);
		PackedStringArray filters;
		for (const String &extension : extensions) {
			filters.push_back("*." + extension);
		}
		if (!filters.is_empty()) {
			p_property.hint_string = String(",").join(filters);
		}
	}
}

void VideoStreamTransitionRule::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_from_path", "value"), &VideoStreamTransitionRule::set_from_path);
	ClassDB::bind_method(D_METHOD("get_from_path"), &VideoStreamTransitionRule::get_from_path);
	ClassDB::bind_method(D_METHOD("set_to_path", "value"), &VideoStreamTransitionRule::set_to_path);
	ClassDB::bind_method(D_METHOD("get_to_path"), &VideoStreamTransitionRule::get_to_path);
	ClassDB::bind_method(D_METHOD("set_transition", "value"), &VideoStreamTransitionRule::set_transition);
	ClassDB::bind_method(D_METHOD("get_transition"), &VideoStreamTransitionRule::get_transition);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "from_path", PROPERTY_HINT_FILE, STREAM_PATH_HINT), "set_from_path", "get_from_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "to_path", PROPERTY_HINT_FILE, STREAM_PATH_HINT), "set_to_path", "get_to_path");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "transition", PROPERTY_HINT_RESOURCE_TYPE, VideoStreamTransition::get_class_static()), "set_transition", "get_transition");
}
