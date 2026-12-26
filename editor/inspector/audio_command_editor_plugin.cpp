/**************************************************************************/
/*  audio_command_editor_plugin.cpp                                       */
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

#include "audio_command_editor_plugin.h"

#include "core/object/class_db.h"
#include "editor/doc/editor_help.h"
#include "editor/inspector/editor_properties.h"
#include "scene/gui/option_button.h"

String EditorInspectorPluginAudioCommand::get_places_text(AudioCommand::Command p_command) {
	const uint32_t places = AudioCommand::get_command_places(p_command);
	PackedStringArray names;
	if (places & AudioCommand::PLACE_CHANNEL) {
		names.push_back(TTR("channel", "Audio Command"));
	}
	if (places & AudioCommand::PLACE_PLAYER) {
		names.push_back(TTR("player", "Audio Command"));
	}
	if (places & AudioCommand::PLACE_PLAYER_SERVER) {
		names.push_back(TTR("player server", "Audio Command"));
	}
	if (places & AudioCommand::PLACE_SPEAKER) {
		names.push_back(TTR("speaker", "Audio Command"));
	}
	return vformat(TTR("Works on: %s."), String(", ").join(names));
}

String EditorInspectorPluginAudioCommand::get_command_tooltip(AudioCommand::Command p_command) {
	String tooltip = AudioCommand::get_command_label(p_command) + "\n";
	// What it does stands once, in the class reference.
	List<StringName> constants;
	ClassDB::get_enum_constants("AudioCommand", "Command", &constants);
	for (const StringName &constant : constants) {
		if (ClassDB::get_integer_constant("AudioCommand", constant) == (int64_t)p_command) {
			tooltip += EditorHelpBit::get_as_plain_text(vformat("constant|AudioCommand|%s", constant)) + "\n";
			break;
		}
	}
	return tooltip + get_places_text(p_command);
}

bool EditorInspectorPluginAudioCommand::can_handle(Object *p_object) {
	return Object::cast_to<AudioCommand>(p_object) != nullptr;
}

bool EditorInspectorPluginAudioCommand::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path != "command") {
		return false;
	}
	EditorPropertyEnum *editor = memnew(EditorPropertyEnum);
	editor->setup(p_hint_text.split(","));
	OptionButton *options = editor->get_option_button();
	for (int i = 0; i < options->get_item_count(); i++) {
		options->set_item_tooltip(i, get_command_tooltip(AudioCommand::Command((int)options->get_item_metadata(i))));
	}
	add_property_editor(p_path, editor);
	return true;
}

AudioCommandEditorPlugin::AudioCommandEditorPlugin() {
	Ref<EditorInspectorPluginAudioCommand> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
