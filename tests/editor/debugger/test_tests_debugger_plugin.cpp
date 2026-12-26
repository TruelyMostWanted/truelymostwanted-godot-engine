/**************************************************************************/
/*  test_tests_debugger_plugin.cpp                                        */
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

TEST_FORCE_LINK(test_tests_debugger_plugin)

#ifdef TOOLS_ENABLED

#include "editor/debugger/tests_debugger_plugin.h"
#include "scene/debugger/test_runner.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/theme.h"
#include "tests/display_server_mock.h"

#include "modules/modules_enabled.gen.h" // For gdscript.

// The expected values come from the pictures of the mockup (#1132).
namespace TestTestsDebuggerPlugin {

static const Color ERROR_COLOR = Color(1, 0, 0);
static const Color WARNING_COLOR = Color(1, 1, 0);
static const Color SUCCESS_COLOR = Color(0, 1, 0);
static const Color TEXT_COLOR = Color(0.9, 0.9, 0.9);

// The engine tests have no editor theme, so give the icons and colors that the tab uses.
static Ref<Theme> create_theme() {
	Ref<Theme> theme;
	theme.instantiate();
	for (const char *icon : { "NodeDisabled", "PlayStart", "StatusSuccess", "StatusError", "Error", "Play", "Reload", "Stop", "Search", "Script", "GDScript" }) {
		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		texture->set_size(Size2(16, 16));
		theme->set_icon(icon, "EditorIcons", texture);
	}
	theme->set_color("error_color", "Editor", ERROR_COLOR);
	theme->set_color("warning_color", "Editor", WARNING_COLOR);
	theme->set_color("success_color", "Editor", SUCCESS_COLOR);
	theme->set_color("font_hover_color", "Editor", TEXT_COLOR);
	return theme;
}

// The tab in a window, removed at the end of the test.
struct Tab {
	Ref<Theme> theme = create_theme();
	TestsDebuggerPanel *panel = nullptr;
	Tree *list = nullptr;

	Tab() {
		panel = memnew(TestsDebuggerPanel);
		panel->set_theme(theme);
		panel->set_size(Size2(1180, 400));
		SceneTree::get_singleton()->get_root()->add_child(panel);
		list = Object::cast_to<Tree>(panel->get_node(NodePath("List")));
		flush();
	}
	~Tab() { memdelete(panel); }

	void flush() { MessageQueue::get_singleton()->flush(); }

	TreeItem *group(int p_group) const { return list->get_root()->get_child(p_group); }
	TreeItem *test(int p_group, int p_test) const { return group(p_group)->get_child(p_test); }
	bool has_icon(TreeItem *p_item, const String &p_icon) const { return p_item->get_icon(0) == theme->get_icon(p_icon, "EditorIcons"); }
	bool is_row_highlighted(TreeItem *p_item) const {
		return p_item->get_custom_stylebox(0).is_valid() && p_item->get_custom_stylebox(1).is_valid() && p_item->get_custom_stylebox(2).is_valid();
	}

	template <typename T>
	T *control(const String &p_path) const { return Object::cast_to<T>(panel->get_node(NodePath(p_path))); }
	bool can_press(const String &p_button) const { return !control<Button>("Toolbar/" + p_button)->is_disabled(); }
	Color summary_color() const { return control<Label>("Toolbar/SummaryMargin/SummaryBox/Summary")->get_theme_color("font_color"); }

	void type_filter(const String &p_text) {
		LineEdit *filter = control<LineEdit>("Toolbar/Filter");
		filter->set_text(p_text);
		filter->emit_signal("text_changed", p_text);
	}

	void finish(const String &p_path, const StringName &p_function, uint64_t p_usec, const Vector<TestMessage> &p_messages = Vector<TestMessage>()) {
		TestResult result;
		result.path = p_path;
		result.function = p_function;
		result.duration_usec = p_usec;
		result.messages = p_messages;
		result.state = TestResult::STATE_PASSED;
		for (const TestMessage &message : p_messages) {
			if (message.fails_test) {
				result.state = TestResult::STATE_FAILED;
			}
		}
		panel->test_started(p_path, p_function);
		panel->test_finished(result);
	}
};

static const char *PLAYER = "res://player.gd";
static const char *INVENTORY = "res://tests/inventory_test.gd";
static const char *BAG_TEXT = "Assertion failed: The bag has 21 items, not 20.";

static Vector<TestInfo> player_tests() {
	return {
		{ PLAYER, "_test_armor", "Armor halves the damage", 31, false, String() },
		{ PLAYER, "_test_health", "Health never goes below 0", 38, false, String() },
		{ PLAYER, "_test_shield", "Shield is back after 5 frames", 45, false, String() },
	};
}

static Vector<TestInfo> all_tests() {
	Vector<TestInfo> tests = player_tests();
	tests.push_back({ INVENTORY, "_full_bag", "A full bag takes no more items", 6, false, String() });
	tests.push_back({ INVENTORY, "_save", "_save", 14, false, String() });
	return tests;
}

static void run_all(Tab &r_tab) {
	r_tab.panel->begin_run(Vector<String>());
	r_tab.finish(PLAYER, "_test_armor", 1000);
	r_tab.finish(PLAYER, "_test_health", 1000);
	r_tab.finish(PLAYER, "_test_shield", 12000);
	r_tab.finish(INVENTORY, "_full_bag", 2000, { { BAG_TEXT, INVENTORY, 10, true } });
	r_tab.finish(INVENTORY, "_save", 1000);
	r_tab.panel->end_run();
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] No tests yet") {
	Tab tab;
	Label *hint = tab.control<Label>("List/Hint");
	CHECK_MESSAGE(!hint->is_visible(), "The project was not searched yet.");

	tab.panel->set_tests(Vector<TestInfo>());
	CHECK(hint->is_visible());
	CHECK(hint->get_text() == "No tests in this project.\nWrite @test above a GDScript function or [Test] above a C# method.");
	CHECK(tab.panel->get_summary() == "");
	CHECK_FALSE(tab.can_press("RunAll"));
	CHECK_FALSE(tab.can_press("RunFailed"));
	CHECK_FALSE(tab.can_press("Stop"));

	tab.panel->set_tests(player_tests());
	CHECK_FALSE(hint->is_visible());
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] The tab is created without a theme") {
	// The warning of `Control` comes only once per run, maybe for another control. So look at what the tab has read.
	TestsDebuggerPanel *panel = memnew(TestsDebuggerPanel);
	const Label *summary = Object::cast_to<Label>(panel->get_node(NodePath("Toolbar/SummaryMargin/SummaryBox/Summary")));
	CHECK_FALSE_MESSAGE(summary->has_theme_color_override("font_color"), "No color was read before the theme is there.");
	memdelete(panel);
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] A test in the second file of a C# class") {
	Tab tab;
	TestInfo info = { "res://Bag.cs", "Full", "A full bag", 12, false, String() };
	info.file = "res://Bag.More.cs";
	tab.panel->set_tests({ info });

	CHECK(tab.group(0)->get_text(0) == "res://Bag.cs");
	CHECK(tab.test(0, 0)->get_text(1) == "Bag.More.cs:12");
	String path;
	int line = 0;
	tab.panel->get_place(tab.test(0, 0), path, line);
	CHECK(path == "res://Bag.More.cs");
	CHECK(line == 12);
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] The list before a run") {
	Tab tab;
	tab.panel->set_tests(all_tests());

	REQUIRE(tab.list->get_root()->get_child_count() == 2);
	CHECK(tab.group(0)->get_text(0) == "res://player.gd");
	CHECK(tab.group(0)->get_text(2) == "");
#ifdef MODULE_GDSCRIPT_ENABLED
	CHECK(tab.has_icon(tab.group(0), "GDScript"));
#endif
	CHECK(tab.group(1)->get_text(0) == "res://tests/inventory_test.gd");
	REQUIRE(tab.group(0)->get_child_count() == 3);
	REQUIRE(tab.group(1)->get_child_count() == 2);
	CHECK(tab.test(0, 0)->get_text(0) == "Armor halves the damage");
	CHECK(tab.test(0, 0)->get_text(1) == "player.gd:31");
	CHECK(tab.test(0, 0)->get_text(2) == "");
	CHECK(tab.has_icon(tab.test(0, 0), "NodeDisabled"));
	CHECK(tab.test(0, 2)->get_text(1) == "player.gd:45");
	CHECK(tab.test(1, 1)->get_text(0) == "_save");
	CHECK(tab.test(1, 1)->get_text(1) == "inventory_test.gd:14");

	CHECK(tab.panel->get_summary() == "5 tests");
	CHECK(tab.can_press("RunAll"));
	CHECK_FALSE(tab.can_press("RunFailed"));
	CHECK_FALSE(tab.can_press("Stop"));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] The filter") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	CHECK(tab.panel->get_typed_filters().is_empty());

	SUBCASE("By name") {
		tab.type_filter("HEALTH never");
		REQUIRE(tab.list->get_root()->get_child_count() == 1);
		REQUIRE(tab.group(0)->get_child_count() == 1);
		CHECK(tab.test(0, 0)->get_text(0) == "Health never goes below 0");
		CHECK(tab.panel->get_typed_filters() == Vector<String>{ "HEALTH never" });
	}
	SUBCASE("By function") {
		tab.type_filter("_full_bag");
		REQUIRE(tab.list->get_root()->get_child_count() == 1);
		CHECK(tab.test(0, 0)->get_text(0) == "A full bag takes no more items");
	}
	SUBCASE("By file") {
		tab.type_filter("player.gd");
		REQUIRE(tab.list->get_root()->get_child_count() == 1);
		CHECK(tab.group(0)->get_child_count() == 3);
	}
	SUBCASE("Without a match there is nothing to run") {
		tab.type_filter("plaier.gd");
		CHECK(tab.list->get_root()->get_child_count() == 0);
		CHECK_FALSE(tab.can_press("RunAll"));
		CHECK_FALSE(tab.control<Label>("List/Hint")->is_visible());
	}
	SUBCASE("Only spaces are no filter") {
		tab.type_filter("  ");
		CHECK(tab.list->get_root()->get_child_count() == 2);
		CHECK(tab.panel->get_typed_filters().is_empty());
	}
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] Running") {
	Tab tab;
	tab.panel->set_tests(player_tests());
	tab.panel->begin_run(Vector<String>());
	CHECK(tab.panel->get_summary() == "0 of 3");
	tab.finish(PLAYER, "_test_armor", 1000);
	tab.finish(PLAYER, "_test_health", 1000);
	tab.panel->test_started(PLAYER, "_test_shield");

	CHECK(tab.panel->get_summary() == "2 of 3");
	CHECK_FALSE(tab.can_press("RunAll"));
	CHECK_FALSE(tab.can_press("RunFailed"));
	CHECK(tab.can_press("Stop"));

	CHECK(tab.has_icon(tab.test(0, 1), "StatusSuccess"));
	CHECK(tab.test(0, 1)->get_text(2) == "1 ms");
	CHECK_FALSE(tab.is_row_highlighted(tab.test(0, 1)));
	CHECK(tab.has_icon(tab.test(0, 2), "PlayStart"));
	CHECK(tab.test(0, 2)->get_text(2) == "");
	CHECK(tab.is_row_highlighted(tab.test(0, 2)));
	CHECK(tab.group(0)->get_text(2) == "");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] All passed") {
	Tab tab;
	tab.panel->set_tests(player_tests());
	tab.panel->begin_run(Vector<String>());
	tab.finish(PLAYER, "_test_armor", 1000);
	tab.finish(PLAYER, "_test_health", 1000);
	tab.finish(PLAYER, "_test_shield", 12000);
	tab.panel->end_run();

	CHECK(tab.panel->get_summary() == "3 passed");
	CHECK(tab.summary_color() == SUCCESS_COLOR);
	CHECK(tab.group(0)->get_text(2) == "14 ms");
	CHECK(tab.test(0, 2)->get_text(2) == "12 ms");
	CHECK_FALSE(tab.is_row_highlighted(tab.test(0, 2)));
	CHECK(tab.can_press("RunAll"));
	CHECK_FALSE(tab.can_press("RunFailed"));
	CHECK_FALSE(tab.can_press("Stop"));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] One failed") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);

	CHECK(tab.panel->get_summary() == "1 failed, 4 passed");
	Label *failed = tab.control<Label>("Toolbar/SummaryMargin/SummaryBox/SummaryFailed");
	CHECK(failed->get_text() == "1 failed");
	CHECK(failed->get_theme_color("font_color") == ERROR_COLOR);
	CHECK(tab.summary_color() == TEXT_COLOR);
	CHECK(tab.can_press("RunFailed"));

	TreeItem *test = tab.test(1, 0);
	CHECK(tab.has_icon(test, "StatusError"));
	CHECK(test->get_text(2) == "2 ms");
	CHECK_FALSE(test->is_collapsed());
	REQUIRE(test->get_child_count() == 1);
	CHECK(test->get_child(0)->get_text(0) == BAG_TEXT);
	CHECK(test->get_child(0)->get_text(1) == "inventory_test.gd:10");
	CHECK(test->get_child(0)->get_custom_color(0) == ERROR_COLOR);
	CHECK(tab.group(1)->get_text(2) == "3 ms");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] Each way to fail") {
	const String door = "res://door.gd";
	const String chest = "res://chest.gd";
	const String broken_text = "The script has errors, its tests cannot run.";
	Tab tab;
	tab.panel->set_tests({
			{ door, "_key", "Key opens the door", 12, false, String() },
			{ door, "_sound", "Door loads its sound", 18, false, String() },
			{ door, "_close", "Door closes by itself", 24, false, String() },
			{ chest, StringName(), broken_text, 7, false, String() },
	});
	tab.panel->begin_run(Vector<String>());
	tab.finish(door, "_key", 1000, { { "Returned false.", door, 12, true } });
	tab.finish(door, "_sound", 2000, { { "Returned ERR_FILE_NOT_FOUND.", door, 18, true } });
	tab.finish(door, "_close", 10004000, { { "Waited longer than 10 seconds.", door, 24, true } });
	tab.finish(chest, StringName(), 0, { { broken_text, chest, 7, true } });
	CHECK(tab.panel->get_summary() == "4 of 4");
	tab.panel->end_run();

	CHECK(tab.panel->get_summary() == "4 failed");
	CHECK(tab.group(0)->get_text(2) == "10.01 s");
	CHECK(tab.test(0, 2)->get_text(2) == "10.00 s");
	CHECK(tab.test(0, 1)->get_child(0)->get_text(0) == "Returned ERR_FILE_NOT_FOUND.");

	TreeItem *script = tab.group(1);
	CHECK(script->get_text(0) == chest);
	CHECK(script->get_text(2) == "");
	CHECK(tab.has_icon(script, "StatusError"));
	REQUIRE(script->get_child_count() == 1);
	CHECK(script->get_child(0)->get_text(0) == broken_text);
	CHECK(script->get_child(0)->get_text(1) == "chest.gd:7");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] The run ended early") {
	const String maze = "res://maze.gd";
	Tab tab;
	tab.panel->set_tests({
			{ maze, "_exit", "Maze has an exit", 40, false, String() },
			{ maze, "_loops", "Maze has no loops", 47, false, String() },
			{ maze, "_size", "Maze fits the screen", 55, false, String() },
	});
	tab.panel->begin_run(Vector<String>());
	tab.finish(maze, "_exit", 3000);
	tab.panel->test_started(maze, "_loops", 0);
	tab.panel->session_stopped(1);
	CHECK_MESSAGE(tab.can_press("Stop"), "Another session ended, not the one of the run.");
	tab.panel->session_stopped(0);

	CHECK(tab.panel->get_summary() == "1 failed, 1 passed, 1 not run");
	CHECK(tab.can_press("RunAll"));
	CHECK(tab.can_press("RunFailed"));
	CHECK_FALSE(tab.can_press("Stop"));
	CHECK(tab.group(0)->get_text(2) == "");
	CHECK(tab.has_icon(tab.test(0, 1), "StatusError"));
	CHECK(tab.test(0, 1)->get_text(2) == "");
	CHECK_FALSE(tab.is_row_highlighted(tab.test(0, 1)));
	REQUIRE(tab.test(0, 1)->get_child_count() == 1);
	CHECK(tab.test(0, 1)->get_child(0)->get_text(0) == "The run ended during this test.");
	CHECK(tab.test(0, 1)->get_child(0)->get_text(1) == "maze.gd:47");
	CHECK(tab.has_icon(tab.test(0, 2), "NodeDisabled"));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] Messages of a test that passed") {
	Tab tab;
	tab.panel->set_tests({ { INVENTORY, "_wrong_slot", "A wrong slot is refused", 21, false, String() } });
	tab.panel->begin_run(Vector<String>());
	tab.finish(INVENTORY, "_wrong_slot", 1000, { { "Slot 99 does not exist.", "res://inventory.gd", 17, false } });
	tab.panel->end_run();

	CHECK(tab.panel->get_summary() == "1 passed");
	CHECK(tab.has_icon(tab.test(0, 0), "StatusSuccess"));
	REQUIRE(tab.test(0, 0)->get_child_count() == 1);
	TreeItem *message = tab.test(0, 0)->get_child(0);
	CHECK(message->get_text(0) == "Slot 99 does not exist.");
	CHECK(message->get_text(1) == "inventory.gd:17");
	CHECK(message->get_custom_color(0) == WARNING_COLOR);
	CHECK(tab.has_icon(message, "Error"));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] The game is running") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);
	tab.panel->set_game_running(true);
	CHECK(tab.panel->get_summary() == "Stop the game to run tests.");
	CHECK_FALSE(tab.can_press("RunAll"));
	CHECK_FALSE(tab.can_press("RunFailed"));
	CHECK_FALSE(tab.can_press("Stop"));

	tab.panel->set_game_running(false);
	CHECK(tab.panel->get_summary() == "1 failed, 4 passed");
	CHECK(tab.can_press("RunAll"));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] Run only a part") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);
	CHECK(tab.panel->get_failed_places() == Vector<String>{ "res://tests/inventory_test.gd::_full_bag" });

	tab.panel->begin_run(Vector<String>(), tab.panel->get_failed_places());
	CHECK(tab.panel->get_summary() == "0 of 1");
	CHECK(tab.has_icon(tab.test(1, 0), "NodeDisabled"));
	CHECK(tab.test(1, 0)->get_child_count() == 0);
	CHECK_MESSAGE(tab.has_icon(tab.test(0, 0), "StatusSuccess"), "The other results stay.");
	tab.finish(INVENTORY, "_full_bag", 2000);
	tab.panel->end_run();
	CHECK(tab.panel->get_summary() == "5 passed");
	CHECK(tab.panel->get_failed_places().is_empty());
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] One test does not start another with a longer name") {
	Vector<TestInfo> tests = player_tests();
	tests.push_back({ PLAYER, "_test_armor_big", "Big armor", 52, false, String() });
	Tab tab;
	tab.panel->set_tests(tests);

	tab.test(0, 0)->select(0);
	tab.panel->begin_run(Vector<String>(), tab.panel->get_selected_places());
	CHECK(tab.panel->get_summary() == "0 of 1");
	tab.panel->end_run();

	tab.list->deselect_all();
	tab.group(0)->select(0);
	tab.panel->begin_run(Vector<String>(), tab.panel->get_selected_places());
	CHECK(tab.panel->get_summary() == "0 of 4");
	tab.panel->end_run();

	// Typed text still means "contains".
	tab.panel->begin_run({ "res://player.gd::_test_armor" });
	CHECK(tab.panel->get_summary() == "0 of 2");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] A changed script loses its results") {
	Tab tab;
	tab.panel->set_tests(all_tests());

	HashSet<String> changed;
	changed.insert(PLAYER);

	SUBCASE("After the run") {
		run_all(tab);
		tab.panel->set_tests(all_tests());
		CHECK(tab.panel->get_summary() == "1 failed, 4 passed");

		Vector<TestInfo> tests = all_tests();
		tests.write[0].line = 33;
		tests.remove_at(2);
		tab.panel->set_tests(tests, changed);
		CHECK(tab.panel->get_summary() == "1 failed, 1 passed, 2 not run");
		CHECK(tab.group(0)->get_child_count() == 2);
		CHECK(tab.test(0, 0)->get_text(1) == "player.gd:33");
		CHECK(tab.has_icon(tab.test(0, 0), "NodeDisabled"));
		CHECK(tab.has_icon(tab.test(1, 0), "StatusError"));
	}
	SUBCASE("During the run, which still tests the old version") {
		tab.panel->begin_run(Vector<String>());
		tab.finish(PLAYER, "_test_armor", 1000);
		tab.panel->test_started(PLAYER, "_test_health");
		tab.panel->set_tests(all_tests(), changed);
		tab.finish(PLAYER, "_test_health", 1000);
		tab.finish(PLAYER, "_test_shield", 1000);
		tab.finish(INVENTORY, "_save", 1000);
		CHECK(tab.panel->get_summary() == "4 of 5");
		tab.panel->end_run();
		CHECK(tab.panel->get_summary() == "1 passed, 4 not run");
	}
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] A test that is removed during the run does not come back") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	tab.panel->begin_run(Vector<String>());
	tab.finish(PLAYER, "_test_armor", 1000);

	// "_test_health" is renamed, and the inventory script is deleted.
	Vector<TestInfo> tests = player_tests();
	tests.write[1].function = "_test_life";
	HashSet<String> changed;
	changed.insert(PLAYER);
	tab.panel->set_tests(tests, changed);
	tab.finish(PLAYER, "_test_health", 1000);
	tab.finish(INVENTORY, "_full_bag", 1000);
	CHECK(tab.panel->get_summary() == "3 of 5");
	CHECK(tab.list->get_root()->get_child_count() == 1);
	CHECK(tab.group(0)->get_child_count() == 3);

	// Back again, but the run still tests the old version.
	tab.panel->set_tests(all_tests());
	tab.finish(INVENTORY, "_save", 1000);
	CHECK(tab.panel->get_summary() == "4 of 5");
	tab.panel->end_run();
	CHECK(tab.panel->get_summary() == "5 tests");

	// The next run counts again.
	tab.panel->begin_run(Vector<String>());
	tab.finish(INVENTORY, "_save", 1000);
	tab.panel->end_run();
	CHECK(tab.panel->get_summary() == "1 passed, 4 not run");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] A test that was folded unfolds when it fails again") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);
	tab.test(1, 0)->set_collapsed(true);

	tab.panel->begin_run(Vector<String>());
	tab.panel->test_started(INVENTORY, "_full_bag");
	tab.panel->end_run();
	REQUIRE(tab.test(1, 0)->get_child_count() == 1);
	CHECK(tab.test(1, 0)->get_child(0)->get_text(0) == "The run ended during this test.");
	CHECK_FALSE(tab.test(1, 0)->is_collapsed());
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] A test that the list does not know is added") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	tab.panel->begin_run(Vector<String>());
	tab.finish(PLAYER, "_test_new", 1000);
	REQUIRE(tab.group(0)->get_child_count() == 4);
	CHECK(tab.test(0, 3)->get_text(0) == "_test_new");
	CHECK(tab.has_icon(tab.test(0, 3), "StatusSuccess"));
	CHECK(tab.panel->get_summary() == "1 of 6");
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] What the menu works with") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);
	CHECK(tab.panel->get_selected_places().is_empty());
	CHECK(tab.panel->get_selected_messages() == "");

	String path;
	int line = -1;
	TreeItem *message = tab.test(1, 0)->get_child(0);

	SUBCASE("A script") {
		tab.group(1)->select(0);
		CHECK(tab.panel->get_selected_places() == Vector<String>{ "res://tests/inventory_test.gd::" });
		CHECK(tab.panel->get_selected_messages() == "");
		tab.panel->get_place(tab.group(1), path, line);
		CHECK(path == INVENTORY);
		CHECK(line == 0);
	}
	SUBCASE("Several tests") {
		tab.test(0, 1)->select(0);
		tab.test(1, 1)->select(0);
		CHECK(tab.panel->get_selected_places() == Vector<String>{ "res://player.gd::_test_health", "res://tests/inventory_test.gd::_save" });
	}
	SUBCASE("A test and its message mean the same test") {
		tab.test(1, 0)->select(0);
		message->select(0);
		CHECK(tab.panel->get_selected_places() == Vector<String>{ "res://tests/inventory_test.gd::_full_bag" });
		CHECK(tab.panel->get_selected_messages() == BAG_TEXT);
		tab.panel->get_place(tab.test(1, 0), path, line);
		CHECK(path == INVENTORY);
		CHECK(line == 6);
		tab.panel->get_place(message, path, line);
		CHECK(path == INVENTORY);
		CHECK(line == 10);
	}
	SUBCASE("The menu itself") {
		PopupMenu *menu = tab.control<PopupMenu>("Menu");
		REQUIRE(menu->get_item_count() == 4);
		CHECK(menu->get_item_text(0) == "Run");
		CHECK(menu->get_item_icon(0) == tab.theme->get_icon("Play", "EditorIcons"));
		CHECK(menu->get_item_text(1) == "Open in Script Editor");
		CHECK(menu->get_item_icon(1) == tab.theme->get_icon("Script", "EditorIcons"));
		CHECK(menu->is_item_separator(2));
		CHECK(menu->get_item_text(3) == "Copy Message");
		CHECK(menu->get_item_icon(3).is_null());

		message->select(0);
		menu->emit_signal("id_pressed", TestsDebuggerPanel::MENU_COPY_MESSAGE);
		CHECK(DisplayServer::get_singleton()->clipboard_get() == BAG_TEXT);
	}
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] What is chosen or folded survives a new list") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	run_all(tab);
	tab.group(0)->set_collapsed(true); // First, because it moves the cursor from a folded test to its script.
	tab.test(0, 1)->select(0);
	tab.test(1, 0)->set_collapsed(true);

	tab.panel->set_tests(all_tests());
	CHECK(tab.group(0)->is_collapsed());
	CHECK_FALSE(tab.group(1)->is_collapsed());
	CHECK(tab.test(1, 0)->is_collapsed());
	CHECK(tab.panel->get_selected_places() == Vector<String>{ "res://player.gd::_test_health" });
	CHECK(tab.list->get_selected() == tab.test(0, 1));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPanel] Choose rows with keys and mouse") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	tab.flush();
	tab.list->grab_focus();

	SUBCASE("Arrows choose one row, Shift+arrows several") {
		SEND_GUI_KEY_EVENT(Key::DOWN);
		SEND_GUI_KEY_UP_EVENT(Key::DOWN);
		CHECK(tab.group(0)->is_selected(0));
		SEND_GUI_KEY_EVENT(Key::DOWN);
		SEND_GUI_KEY_UP_EVENT(Key::DOWN);
		CHECK_FALSE(tab.group(0)->is_selected(0));
		CHECK_FALSE(tab.is_row_highlighted(tab.group(0)));
		CHECK(tab.test(0, 0)->is_selected(0));
		CHECK(tab.is_row_highlighted(tab.test(0, 0)));

		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_UP_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		CHECK(tab.is_row_highlighted(tab.test(0, 0)));
		CHECK(tab.is_row_highlighted(tab.test(0, 1)));
		CHECK_FALSE(tab.is_row_highlighted(tab.test(0, 2)));
	}
	SUBCASE("Left and right fold a script") {
		tab.group(0)->select(0);
		SEND_GUI_KEY_EVENT(Key::LEFT);
		SEND_GUI_KEY_UP_EVENT(Key::LEFT);
		CHECK(tab.group(0)->is_collapsed());
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		SEND_GUI_KEY_UP_EVENT(Key::RIGHT);
		CHECK_FALSE(tab.group(0)->is_collapsed());
		CHECK(tab.group(0)->is_selected(0));
	}
	SUBCASE("A click on the place chooses the row, Ctrl+click adds and removes one") {
#ifdef MACOS_ENABLED
		const Key ctrl = Key::NONE | KeyModifierMask::META;
#else
		const Key ctrl = Key::NONE | KeyModifierMask::CTRL;
#endif
		const Vector2 origin = tab.list->get_global_position();
		const Vector2 first = origin + tab.list->get_item_rect(tab.test(0, 0), 1).get_center();
		const Vector2 second = origin + tab.list->get_item_rect(tab.test(0, 2), 0).get_center();
		SEND_GUI_MOUSE_BUTTON_EVENT(first, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(first, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(tab.is_row_highlighted(tab.test(0, 0)));
		CHECK(tab.panel->get_selected_places() == Vector<String>{ "res://player.gd::_test_armor" });

		SEND_GUI_MOUSE_BUTTON_EVENT(second, MouseButton::LEFT, MouseButtonMask::LEFT, ctrl);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(second, MouseButton::LEFT, MouseButtonMask::NONE, ctrl);
		CHECK(tab.is_row_highlighted(tab.test(0, 0)));
		CHECK(tab.is_row_highlighted(tab.test(0, 2)));

		SEND_GUI_MOUSE_BUTTON_EVENT(first, MouseButton::LEFT, MouseButtonMask::LEFT, ctrl);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(first, MouseButton::LEFT, MouseButtonMask::NONE, ctrl);
		CHECK_FALSE(tab.is_row_highlighted(tab.test(0, 0)));
		CHECK(tab.is_row_highlighted(tab.test(0, 2)));
	}
}

TEST_CASE("[TestsDebuggerPlugin] A result arrives as the run sent it") {
	TestResult sent;
	sent.path = INVENTORY;
	sent.function = "_full_bag";
	sent.state = TestResult::STATE_FAILED;
	sent.duration_usec = 2140;
	sent.messages.push_back({ BAG_TEXT, INVENTORY, 10, true });

	TestResult result;
	REQUIRE(TestsDebuggerPlugin::result_from_dictionary(TestRunner::result_to_dictionary(sent), result));
	CHECK(result.path == INVENTORY);
	CHECK(result.function == StringName("_full_bag"));
	CHECK(result.state == TestResult::STATE_FAILED);
	CHECK(result.duration_usec == 2140);
	REQUIRE(result.messages.size() == 1);
	CHECK(result.messages[0].text == BAG_TEXT);
	CHECK(result.messages[0].path == INVENTORY);
	CHECK(result.messages[0].line == 10);
	CHECK(result.messages[0].fails_test);

	Dictionary incomplete = TestRunner::result_to_dictionary(sent);
	incomplete.erase("state");
	CHECK_FALSE(TestsDebuggerPlugin::result_from_dictionary(incomplete, result));
}

TEST_CASE("[SceneTree][Editor][TestsDebuggerPlugin] The messages of the run change the list") {
	Tab tab;
	tab.panel->set_tests(all_tests());
	CHECK(TestsDebuggerPlugin::is_tests_capture("tests"));
	CHECK_FALSE(TestsDebuggerPlugin::is_tests_capture("test"));

	tab.panel->begin_run(Vector<String>());
	CHECK(TestsDebuggerPlugin::handle_message(tab.panel, "tests:started", Array{ PLAYER, StringName("_test_armor") }, 0));
	CHECK(tab.has_icon(tab.test(0, 0), "PlayStart"));

	TestResult result;
	result.path = PLAYER;
	result.function = "_test_armor";
	result.state = TestResult::STATE_PASSED;
	result.duration_usec = 14000;
	Array data;
	data.push_back(TestRunner::result_to_dictionary(result));
	CHECK(TestsDebuggerPlugin::handle_message(tab.panel, "tests:finished", data, 0));
	CHECK(tab.has_icon(tab.test(0, 0), "StatusSuccess"));
	CHECK(tab.test(0, 0)->get_text(2) == "14 ms");

	CHECK_FALSE(TestsDebuggerPlugin::handle_message(tab.panel, "tests:unknown", Array(), 0));
	ERR_PRINT_OFF;
	CHECK(TestsDebuggerPlugin::handle_message(tab.panel, "tests:started", Array(), 0));
	CHECK(TestsDebuggerPlugin::handle_message(tab.panel, "tests:finished", Array(), 0));
	ERR_PRINT_ON;
	CHECK(tab.has_icon(tab.test(0, 0), "StatusSuccess"));
}

} // namespace TestTestsDebuggerPlugin

#endif // TOOLS_ENABLED
