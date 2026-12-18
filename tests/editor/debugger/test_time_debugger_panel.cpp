/**************************************************************************/
/*  test_time_debugger_panel.cpp                                          */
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

TEST_FORCE_LINK(test_time_debugger_panel)

#ifdef TOOLS_ENABLED

#include "editor/debugger/time_debugger_plugin.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"

namespace TestTimeDebuggerPanel {

// The Left column of a long running timer must be as wide as its text (#898); the tests have no theme font,
// so a real one from thirdparty/fonts is set on the tree.
TEST_CASE("[SceneTree][Editor][TimeDebuggerPanel] The Left column fits a long running timer") {
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);

	TimeDebuggerPanel *panel = memnew(TimeDebuggerPanel(Ref<EditorDebuggerSession>()));
	SceneTree::get_singleton()->get_root()->add_child(panel);
	Tree *timers = panel->get_timers_tree();
	timers->add_theme_font_override("font", font);
	timers->add_theme_font_size_override("font_size", 16);

	Dictionary timer;
	timer["name"] = "long";
	timer["left"] = 1028100.55;
	timer["running"] = true;
	timer["paused"] = false;
	Array timer_list;
	timer_list.push_back(timer);
	panel->set_state(Array(), StringName(), timer_list);

	const String text = timers->get_root()->get_first_child()->get_text(1);
	const int text_width = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 16).width;
	CHECK(timers->get_column_width(1) >= text_width);
	CHECK(timers->get_column_width(2) >= int(font->get_string_size("Running", HORIZONTAL_ALIGNMENT_LEFT, -1, 16).width));

	memdelete(panel);
}

} // namespace TestTimeDebuggerPanel

#endif // TOOLS_ENABLED
