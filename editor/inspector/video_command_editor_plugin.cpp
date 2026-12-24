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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/editor_properties_array_dict.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/scene_string_names.h"

void EditorPropertyVideoCommand::_update_name() {
	const String command_name = shown_command.is_valid() ? String(shown_command->get_command_name()) : String();
	name_label->set_visible(!command_name.is_empty());
	name_label->set_text(command_name);
	name_label->set_tooltip_text(command_name);
	// As wide as the name, but a long one leaves room for the command.
	const float width = name_label->get_theme_font(SceneStringName(font))->get_string_size(command_name, HORIZONTAL_ALIGNMENT_LEFT, -1, name_label->get_theme_font_size(SceneStringName(font_size))).x;
	name_label->set_custom_minimum_size(Size2(MIN(Math::ceil(width), 120 * EDSCALE), 0));
}

void EditorPropertyVideoCommand::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		name_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
		_update_name();
	}
}

void EditorPropertyVideoCommand::update_property() {
	EditorPropertyResource::update_property();

	const Ref<VideoCommand> command = get_edited_property_value();
	if (command != shown_command) {
		const Callable update_name = callable_mp(this, &EditorPropertyVideoCommand::_update_name);
		if (shown_command.is_valid()) {
			shown_command->disconnect_changed(update_name);
		}
		shown_command = command;
		if (shown_command.is_valid()) {
			shown_command->connect_changed(update_name); // The name can change in the fields below the row.
		}
	}
	_update_name();
}

EditorPropertyVideoCommand::EditorPropertyVideoCommand() {
	name_label = memnew(Label);
	name_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	name_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	name_label->set_mouse_filter(MOUSE_FILTER_PASS); // For the tooltip with the whole name.
	add_inline_control(name_label, INLINE_CONTROL_RIGHT);
}

///////////////////////////////////////////////////////////////////////////////

String EditorInspectorPluginVideoCommand::get_field_label(const String &p_field) {
	const EditorPropertyNameProcessor *processor = EditorPropertyNameProcessor::get_singleton();
	return processor ? processor->process_name(p_field, EditorPropertyNameProcessor::get_default_inspector_style(), p_field, VideoCommand::get_class_static()) : p_field.capitalize();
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
	String text = get_constant_text(VideoCommand::get_class_static(), "Command", p_command);
	for (const String &field : VideoCommand::get_command_fields(command)) {
		text = text.replace(vformat("member '%s'", field), get_field_label(field)); // The plain text of a link to a property.
	}
	return VideoCommand::get_command_label(command) + "\n" + text + "\n" + get_usage_text(command);
}

bool EditorInspectorPluginVideoCommand::can_handle(Object *p_object) {
	// An array asks for the editor of each of its rows.
	return Object::cast_to<VideoCommand>(p_object) != nullptr || Object::cast_to<EditorPropertyArray>(p_object) != nullptr;
}

bool EditorInspectorPluginVideoCommand::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (Object::cast_to<VideoCommand>(p_object)) {
		if (p_path != "command") {
			return false;
		}
		add_command_editor(p_path, p_hint_text, &EditorInspectorPluginVideoCommand::get_command_tooltip);
		return true;
	}

	if (p_type != Variant::OBJECT || p_hint != PROPERTY_HINT_RESOURCE_TYPE || p_hint_text != VideoCommand::get_class_static()) {
		return false;
	}
	EditorPropertyVideoCommand *row = memnew(EditorPropertyVideoCommand);
	row->setup(p_object, p_path, p_hint_text);
	const PackedStringArray open_in_new_inspector = EDITOR_GET("interface/inspector/resources_to_open_in_new_inspector");
	for (const String &type : open_in_new_inspector) {
		if (ClassDB::is_parent_class(VideoCommand::get_class_static(), type)) {
			row->set_use_sub_inspector(false); // As the row of any other resource.
		}
	}
	add_property_editor(p_path, row);
	return true;
}

VideoCommandEditorPlugin::VideoCommandEditorPlugin() {
	Ref<EditorInspectorPluginVideoCommand> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
