/**************************************************************************/
/*  test_video_command_editor_plugin.cpp                                  */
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

TEST_FORCE_LINK(test_video_command_editor_plugin)

#ifdef TOOLS_ENABLED

#include "editor/doc/doc_data_compressed.gen.h"
#include "editor/doc/doc_tools.h"
#include "editor/inspector/video_command_editor_plugin.h"
#include "scene/audio/audio_command.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box.h"

namespace TestVideoCommandEditorPlugin {

TEST_CASE("[Editor][VideoCommand] REQ-21: The tooltip of a command says what it needs and what it uses") {
	const auto label = &EditorInspectorPluginVideoCommand::get_field_label;
	const String playlist = "Needs: a VideoStreamPlaylist as stream. Uses: ";
	const String expected[] = {
		vformat("Needs: a film in %s or as stream. Uses: %s, %s.", label("stream_path"), label("stream_path"), label("position")), // Play.
		"Needs: nothing. Uses: nothing.", // Stop.
		"Needs: nothing. Uses: nothing.", // Pause.
		"Needs: nothing. Uses: nothing.", // Resume.
		"Needs: a film as stream. Uses: nothing.", // Toggle.
		playlist + label("track_index") + ".", // Play Track.
		playlist + "nothing.", // Play Next.
		playlist + "nothing.", // Play Previous.
		vformat("Needs: nothing. Uses: %s, %s.", label("volume_db"), label("fade_time")), // Set Volume.
		vformat("Needs: a speed above 0. Uses: %s.", label("speed_scale")), // Set Speed.
		vformat("Needs: a film that plays. Uses: %s.", label("position")), // Seek.
		playlist + "nothing.", // Restart Track.
		playlist + "nothing.", // Finish Track.
		vformat("Needs: a film in %s. Uses: %s, %s.", label("stream_path"), label("stream_path"), label("transition_path")), // Transition To.
	};
	REQUIRE((int)std_size(expected) == (int)VideoCommand::COMMAND_TRANSITION_TO + 1);
	for (int i = 0; i < (int)std_size(expected); i++) {
		const VideoCommand::Command command = VideoCommand::Command(i);
		CHECK_MESSAGE(EditorInspectorPluginVideoCommand::get_usage_text(command) == expected[i], VideoCommand::get_command_label(command));
	}
}

TEST_CASE("[Editor][VideoCommand][AudioCommand] REQ-21: No tooltip of a command holds the raw text of its class page") {
	DocTools docs;
	REQUIRE(docs.load_compressed(_doc_data_compressed, _doc_data_compressed_size, _doc_data_uncompressed_size) == OK);
	const auto label = &EditorInspectorPluginCommand::get_property_label;
	for (const StringName &class_name : { VideoCommand::get_class_static(), AudioCommand::get_class_static() }) {
		const DocData::ClassDoc *class_doc = docs.class_list.getptr(class_name);
		REQUIRE(class_doc != nullptr);
		int count = 0;
		for (const DocData::ConstantDoc &constant : class_doc->constants) {
			if (constant.enumeration != "Command") {
				continue;
			}
			count++;
			const String line = constant.description.strip_edges().get_slicec('\n', 0);
			const String text = EditorInspectorPluginCommand::get_readable_text(class_name, "Command", line);
			INFO(constant.name, ": ", text);
			CHECK_FALSE(text.is_empty());
			for (const char *raw : { "member '", "method '", "constant '", "[", "]", "See ", "COMMAND_", "_path" }) {
				CHECK_FALSE(text.contains(raw));
			}
			if (constant.name == "COMMAND_PLAY_TRACK") {
				CHECK(text == vformat("Goes to the film at %s of the playlist.", label(class_name, "track_index")));
			} else if (constant.name == "COMMAND_USE_TRANSITION") {
				CHECK(text == vformat("Changes a player to the stream at %s, with the transition file at %s.", label(class_name, "stream_path"), label(class_name, "transition_path")));
			} else if (constant.name == "COMMAND_TOGGLE" && class_name == AudioCommand::get_class_static()) {
				CHECK(text == "Stops the channel if it is playing, otherwise plays like Play. Made for soundboard buttons.");
			} else if (constant.name == "COMMAND_STOP_ALL") {
				CHECK(text == "Stops all channels. With AudioStreamPlayerServer.execute(): all players.");
			}
		}
		CHECK(count == (class_name == VideoCommand::get_class_static() ? (int)VideoCommand::COMMAND_TRANSITION_TO : (int)AudioCommand::COMMAND_USE_TRANSITION) + 1);
	}
}

TEST_CASE("[Editor][SceneTree][VideoCommand] REQ-20: The name at the right of a row has room for all its letters") {
	Label *label = memnew(Label);
	label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	Ref<StyleBoxEmpty> margins; // As the Label of the Modern theme.
	margins.instantiate();
	margins->set_content_margin_all(8);
	label->add_theme_style_override("normal", margins);
	SceneTree::get_singleton()->get_root()->add_child(label);
	for (const char *name : { "skip", "film_3", "to_credits", "voice_down" }) {
		CAPTURE(name);
		EditorPropertyVideoCommand::show_name(label, name);
		label->set_size(label->get_combined_minimum_size()); // As the row does.
		const float needed = label->get_theme_font("font")->get_string_size(name, HORIZONTAL_ALIGNMENT_LEFT, -1, label->get_theme_font_size("font_size")).x;
		CHECK(label->get_size().x - margins->get_minimum_size().x >= needed);
	}
	EditorPropertyVideoCommand::show_name(label, "");
	CHECK_FALSE(label->is_visible());
	memdelete(label);
}

} // namespace TestVideoCommandEditorPlugin

#endif // TOOLS_ENABLED
