/**************************************************************************/
/*  video_stream_transitions_editor_plugin.cpp                            */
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

#include "video_stream_transitions_editor_plugin.h"

#include "core/object/class_db.h"
#include "scene/resources/video_stream.h"
#include "scene/resources/video_stream_transitions.h"

EditorPropertyVideoStreamTransitionRules::EditorPropertyVideoStreamTransitionRules() :
		EditorPropertyStreamTransitionRules(VideoStream::get_class_static(), VideoStreamTransition::get_class_static(), VideoStreamTransitionRule::get_class_static(), TTR("Fits any stream. Drop a film here to choose one.")) {
}

bool EditorInspectorPluginVideoStreamTransitions::can_handle(Object *p_object) {
	return Object::cast_to<VideoStreamTransitions>(p_object) != nullptr;
}

bool EditorInspectorPluginVideoStreamTransitions::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path != "rules") {
		return false;
	}
	add_property_editor(p_path, memnew(EditorPropertyVideoStreamTransitionRules));
	return true;
}

VideoStreamTransitionsEditorPlugin::VideoStreamTransitionsEditorPlugin() {
	Ref<EditorInspectorPluginVideoStreamTransitions> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
