/**************************************************************************/
/*  test_audio_command_editor_plugin.cpp                                  */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_command_editor_plugin)

#ifdef TOOLS_ENABLED

#include "editor/inspector/audio_command_editor_plugin.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box.h"

namespace TestAudioCommandEditorPlugin {

TEST_CASE("[Editor][AudioCommand] REQ-21: The tooltip of a command says where it works") {
	for (int i = 0; i <= (int)AudioCommand::COMMAND_USE_TRANSITION; i++) {
		const AudioCommand::Command command = AudioCommand::Command(i);
		String expected = "Works on: channel, player, player server.";
		switch (command) {
			case AudioCommand::COMMAND_ENQUEUE:
			case AudioCommand::COMMAND_DEQUEUE:
			case AudioCommand::COMMAND_CLEAR:
			case AudioCommand::COMMAND_PLAY_ONE_SHOT: {
				expected = "Works on: channel.";
			} break;
			case AudioCommand::COMMAND_SET_VOLUME: {
				expected = "Works on: channel, player, player server, speaker.";
			} break;
			case AudioCommand::COMMAND_STOP_ALL: {
				expected = "Works on: channel, player server.";
			} break;
			case AudioCommand::COMMAND_USE_TRANSITION: {
				expected = "Works on: player, player server.";
			} break;
			default: {
			} break;
		}
		CHECK_MESSAGE(EditorInspectorPluginAudioCommand::get_places_text(command) == expected, AudioCommand::get_command_label(command));
	}
}

TEST_CASE("[Editor][SceneTree][AudioCommand] The row of a list shows the name of its command with room for all its letters") {
	Label *label = memnew(Label);
	label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	Ref<StyleBoxEmpty> margins; // As the Label of the Modern theme.
	margins.instantiate();
	margins->set_content_margin_all(8);
	label->add_theme_style_override("normal", margins);
	SceneTree::get_singleton()->get_root()->add_child(label);
	Ref<AudioCommand> command;
	command.instantiate();
	for (const char *name : { "boss_intro", "skip" }) {
		CAPTURE(name);
		command->set_command_name(name);
		EditorPropertyCommand::show_name(label, EditorPropertyCommand::get_row_name(command));
		CHECK(label->is_visible());
		CHECK(label->get_text() == name);
		label->set_size(label->get_combined_minimum_size()); // As the row does.
		const float drawn = label->get_theme_font("font")->get_string_size(name, HORIZONTAL_ALIGNMENT_LEFT, -1, label->get_theme_font_size("font_size")).x;
		CHECK(label->get_size().x - margins->get_minimum_size().x >= drawn);
	}
	command->set_command_name(StringName());
	EditorPropertyCommand::show_name(label, EditorPropertyCommand::get_row_name(command));
	CHECK_FALSE(label->is_visible());
	CHECK(EditorPropertyCommand::get_row_name(Ref<Resource>()).is_empty());
	memdelete(label);
}

} // namespace TestAudioCommandEditorPlugin

#endif // TOOLS_ENABLED
