/**************************************************************************/
/*  test_cutscene_editor_plugin.cpp                                       */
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

TEST_FORCE_LINK(test_cutscene_editor_plugin)

#ifdef TOOLS_ENABLED

#include "core/input/input_map.h"
#include "editor/inspector/cutscene_editor_plugin.h"
#include "scene/gui/label.h"
#include "scene/main/cutscene_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestCutsceneEditorPlugin {

static String get_details(CutscenePreview *p_view) {
	Label *label = Object::cast_to<Label>(p_view->get_child(0));
	return label ? label->get_text() : String();
}

TEST_CASE("[SceneTree][CutscenePlayer] The preview names the property that sets the skip action") {
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_skippable(true);
	CutscenePreview *view = memnew(CutscenePreview(cutscene));
	SceneTree::get_singleton()->get_root()->add_child(view);

	cutscene->set_skip_hold_time(0.0);
	CHECK(get_details(view).contains("Skipping: press CutscenePlayer.skip_action (default: ui_cancel)"));

	cutscene->set_skip_hold_time(1.5);
	CHECK(get_details(view).contains("Skipping: hold CutscenePlayer.skip_action for 1.50 s"));

	cutscene->set_skippable(false);
	CHECK(get_details(view).contains("Skipping: off"));

	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][CutscenePlayer] A skip action that does nothing is a configuration warning") {
	CutscenePlayer *player = memnew(CutscenePlayer);
	SceneTree::get_singleton()->get_root()->add_child(player);

	CHECK(player->get_skip_action() == StringName("ui_cancel"));
	InputMap::get_singleton()->add_action("test_skip_897");
	player->set_skip_action(StringName("test_skip_897"));
	CHECK(player->get_configuration_warnings().is_empty());

	player->set_skip_action(StringName());
	CHECK(player->get_configuration_warnings().size() == 1);

	player->set_skip_action(StringName("no_such_action_897"));
	CHECK(player->get_configuration_warnings().size() == 1);

	player->set_skip_action(StringName("test_skip_897"));
	CHECK(player->get_configuration_warnings().is_empty());
	InputMap::get_singleton()->erase_action("test_skip_897");

	SceneTree::get_singleton()->get_root()->remove_child(player);
	memdelete(player);
}

} // namespace TestCutsceneEditorPlugin

#endif // TOOLS_ENABLED
