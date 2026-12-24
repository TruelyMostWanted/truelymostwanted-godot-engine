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

#include "editor/inspector/video_command_editor_plugin.h"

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

} // namespace TestVideoCommandEditorPlugin

#endif // TOOLS_ENABLED
