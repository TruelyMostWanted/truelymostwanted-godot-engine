/**************************************************************************/
/*  video_command_editor_plugin.cpp                                       */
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

#include "video_command_editor_plugin.h"

#include "core/object/class_db.h"

String EditorInspectorPluginVideoCommand::get_field_label(const String &p_field) {
	return get_property_label(VideoCommand::get_class_static(), p_field);
}

String EditorInspectorPluginVideoCommand::get_usage_text(VideoCommand::Command p_command) {
	const String nothing = TTR("nothing", "Video Command");
	String needs = nothing;
	switch (p_command) {
		case VideoCommand::COMMAND_PLAY: {
			needs = vformat(TTR("a film in %s or as stream", "Video Command"), get_field_label("stream_path"));
		} break;
		case VideoCommand::COMMAND_TOGGLE: {
			needs = TTR("a film as stream", "Video Command");
		} break;
		case VideoCommand::COMMAND_PLAY_TRACK:
		case VideoCommand::COMMAND_PLAY_NEXT:
		case VideoCommand::COMMAND_PLAY_PREVIOUS:
		case VideoCommand::COMMAND_RESTART_TRACK:
		case VideoCommand::COMMAND_FINISH_TRACK: {
			needs = TTR("a VideoStreamPlaylist as stream", "Video Command");
		} break;
		case VideoCommand::COMMAND_SET_SPEED: {
			needs = TTR("a speed above 0", "Video Command");
		} break;
		case VideoCommand::COMMAND_SEEK: {
			needs = TTR("a film that plays", "Video Command");
		} break;
		case VideoCommand::COMMAND_TRANSITION_TO: {
			needs = vformat(TTR("a film in %s", "Video Command"), get_field_label("stream_path"));
		} break;
		case VideoCommand::COMMAND_STOP:
		case VideoCommand::COMMAND_PAUSE:
		case VideoCommand::COMMAND_RESUME:
		case VideoCommand::COMMAND_SET_VOLUME: {
		} break;
	}

	PackedStringArray uses;
	for (const String &field : VideoCommand::get_command_fields(p_command)) {
		uses.push_back(get_field_label(field));
	}
	return vformat(TTR("Needs: %s. Uses: %s."), needs, uses.is_empty() ? nothing : String(", ").join(uses));
}

String EditorInspectorPluginVideoCommand::get_command_tooltip(int p_command) {
	const VideoCommand::Command command = VideoCommand::Command(p_command);
	return VideoCommand::get_command_label(command) + "\n" + get_constant_text(VideoCommand::get_class_static(), "Command", p_command) + "\n" + get_usage_text(command);
}

bool EditorInspectorPluginVideoCommand::can_handle(Object *p_object) {
	return Object::cast_to<VideoCommand>(p_object) != nullptr || is_list(p_object);
}

bool EditorInspectorPluginVideoCommand::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (is_list(p_object)) {
		return add_row_editor(p_object, p_type, p_path, p_hint, p_hint_text, VideoCommand::get_class_static());
	}
	if (p_path != "command") {
		return false;
	}
	add_command_editor(p_path, p_hint_text, &EditorInspectorPluginVideoCommand::get_command_tooltip);
	return true;
}

VideoCommandEditorPlugin::VideoCommandEditorPlugin() {
	Ref<EditorInspectorPluginVideoCommand> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
