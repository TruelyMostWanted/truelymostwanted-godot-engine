/**************************************************************************/
/*  test_video_stream_transitions_editor_plugin.cpp                       */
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

TEST_FORCE_LINK(test_video_stream_transitions_editor_plugin)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_uid.h"
#include "editor/inspector/video_stream_transitions_editor_plugin.h"
#include "scene/gui/button.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/video_stream_transitions.h"
#include "tests/test_utils.h"

namespace TestVideoStreamTransitionsEditorPlugin {

// Films are never opened for the marks, so empty files are enough.
struct FilmFiles {
	const String studio = TestUtils::get_temp_path("video_stream_transitions_studio.webm");
	const String engine = TestUtils::get_temp_path("video_stream_transitions_engine.webm");
	const String missing = TestUtils::get_temp_path("video_stream_transitions_missing.webm");

	FilmFiles() {
		for (const String &path : { studio, engine }) {
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_8(0);
		}
	}

	~FilmFiles() {
		DirAccess::remove_absolute(studio);
		DirAccess::remove_absolute(engine);
	}
};

static Ref<VideoStreamTransitionRule> make_rule(const String &p_from, const String &p_to, bool p_with_transition = true) {
	Ref<VideoStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(p_from);
	rule->set_to_path(p_to);
	if (p_with_transition) {
		Ref<VideoStreamTransition> transition;
		transition.instantiate();
		rule->set_transition(transition);
	}
	return rule;
}

// The marks of a list, read as the inspector reads them.
static Vector<String> get_warnings(const Vector<Ref<VideoStreamTransitionRule>> &p_rules) {
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	for (const Ref<VideoStreamTransitionRule> &rule : p_rules) {
		list->add_rule(rule);
	}
	return EditorPropertyVideoStreamTransitionRules::get_warnings(list->get("rules"));
}

TEST_CASE("[VideoStreamTransitions] REQ-44: the inspector marks every rule that never counts") {
	const FilmFiles films;
	const Vector<String> warnings = get_warnings({
			make_rule(films.missing, films.engine),
			make_rule(films.studio, films.engine, false), // Takes nothing away from the rules below.
			make_rule("", films.engine),
			make_rule("", films.engine),
			make_rule("", ""),
			make_rule(films.studio, films.studio),
			make_rule(films.studio, films.engine),
			make_rule(films.studio, ""),
	});
	REQUIRE(warnings.size() == 8);
	CHECK(warnings[0] == "The file is missing: " + films.missing);
	CHECK(warnings[1] == "No transition. This rule is skipped.");
	CHECK(warnings[2] == "");
	CHECK(warnings[3] == "Never used. Rule 3 has the same streams.");
	CHECK(warnings[4] == "Choose a stream, or use Default Transition.");
	CHECK(warnings[5] == "Never used. The same stream goes on.");
	CHECK(warnings[6] == "");
	CHECK(warnings[7] == "");
	CHECK(get_warnings({}).is_empty());
}

TEST_CASE("[VideoStreamTransitions] REQ-44: a rule that names a film by uid:// is marked like one with its path") {
	const FilmFiles films;
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	const String uid = uids->id_to_text(id);
	CHECK(get_warnings({ make_rule(uid, films.engine) })[0] == "The file is missing: " + uid);
	uids->add_id(id, films.studio);
	CHECK(get_warnings({ make_rule(uid, films.engine) })[0] == "");
	CHECK(get_warnings({ make_rule(uid, films.studio) })[0] == "Never used. The same stream goes on.");
	CHECK(get_warnings({ make_rule(uid, films.engine), make_rule(films.studio, films.engine) })[1] == "Never used. Rule 1 has the same streams.");
	uids->remove_id(id);
}

TEST_CASE("[SceneTree][VideoStreamTransitions] REQ-44: the name of the transition of a rule is readable in a narrow inspector") {
	const Ref<Texture2D> icon = ImageTexture::create_from_image(Image::create_empty(16, 16, false, Image::FORMAT_RGBA8));
	const auto make_button = [&icon](const String &p_text) {
		Button *button = memnew(Button(p_text));
		button->set_button_icon(icon);
		return button;
	};

	// Built like the picker of a rule: the link button, the name that is cut where it lacks room, and the arrow.
	HBoxContainer *picker = memnew(HBoxContainer);
	picker->add_child(make_button(""));
	Button *name = make_button("crossfade.tres");
	name->set_clip_text(true);
	name->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	picker->add_child(name);
	picker->add_child(make_button(""));

	HBoxContainer *actions = memnew(HBoxContainer); // Move up, move down, remove.
	for (int i = 0; i < 3; i++) {
		actions->add_child(make_button(""));
	}

	HFlowContainer *line = EditorPropertyStreamTransitionRules::create_with_line(memnew(Label("with")), picker, actions);
	SceneTree::get_singleton()->get_root()->add_child(line);
	Button *uncut = make_button("crossfade.tres"); // What the whole name needs.
	SceneTree::get_singleton()->get_root()->add_child(uncut);

	// The default width of the dock, the width of the MOCKUP and the default again.
	for (const int width : { 250, 450, 250 }) {
		CAPTURE(width);
		line->set_size(Size2(width, 0));
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->process(0);
		CHECK(line->get_size().x == width);
		CHECK(name->get_size().x >= uncut->get_combined_minimum_size().x);
		CHECK(line->get_line_count() == (width == 450 ? 1 : 2));
	}

	memdelete(line);
	memdelete(uncut);
}

} // namespace TestVideoStreamTransitionsEditorPlugin

#endif // TOOLS_ENABLED
