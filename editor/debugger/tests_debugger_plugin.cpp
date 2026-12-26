/**************************************************************************/
/*  tests_debugger_plugin.cpp                                             */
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

#include "tests_debugger_plugin.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/debugger/editor_performance_profiler.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/run/editor_run_bar.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/debugger/test_runner.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tab_container.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

#include "modules/modules_enabled.gen.h" // For mono.

#ifdef MODULE_MONO_ENABLED
#include "modules/mono/mono_gd/gd_mono.h"
#endif

enum TestsTreeColumn {
	COLUMN_NAME,
	COLUMN_PLACE,
	COLUMN_TIME,
	COLUMN_COUNT,
};

// Metadata of an item, one per column.
enum TestsTreeItemData {
	DATA_TEST, // The index of the test. For a script: its path.
	DATA_MESSAGE, // The index of the message, else -1.
	DATA_KEY, // Finds the item again after the list was built anew.
};

// `TreeItem::get_next_in_tree()` leaves out what is folded.
static TreeItem *_get_next_item(TreeItem *p_item) {
	if (p_item->get_first_child() != nullptr) {
		return p_item->get_first_child();
	}
	while (p_item != nullptr && p_item->get_next() == nullptr) {
		p_item = p_item->get_parent();
	}
	return p_item != nullptr ? p_item->get_next() : nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerTree

void TestsDebuggerTree::_update_row(TreeItem *p_item) {
	const bool is_highlighted = p_item->is_selected(COLUMN_NAME) || p_item->get_instance_id() == running_item;
	if (row_styles.is_empty() || is_highlighted == p_item->get_custom_stylebox(COLUMN_NAME).is_valid()) {
		return;
	}
	for (int column = 0; column < COLUMN_COUNT; column++) {
		p_item->set_custom_stylebox(column, is_highlighted ? row_styles[column] : Ref<StyleBox>());
	}
}

void TestsDebuggerTree::update_rows() {
	for (TreeItem *item = get_root(); item != nullptr; item = _get_next_item(item)) {
		_update_row(item);
	}
}

void TestsDebuggerTree::set_running_item(TreeItem *p_item) {
	TreeItem *old_item = ObjectDB::get_instance<TreeItem>(running_item);
	running_item = p_item != nullptr ? p_item->get_instance_id() : ObjectID();
	if (old_item != nullptr) {
		_update_row(old_item);
	}
	if (p_item != nullptr) {
		_update_row(p_item);
	}
}

void TestsDebuggerTree::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED:
		case NOTIFICATION_THEME_CHANGED: {
			// The style of a selected row, cut into its columns. Only the outer corners are round.
			const Ref<StyleBox> selected = get_theme_stylebox(SNAME("selected"), SNAME("Tree"));
			row_styles.clear();
			for (int column = 0; column < COLUMN_COUNT; column++) {
				Ref<StyleBox> style = selected->duplicate();
				Ref<StyleBoxFlat> flat = style;
				if (flat.is_valid()) {
					const bool is_left_end = column == (is_layout_rtl() ? COLUMN_COUNT - 1 : 0);
					const bool is_right_end = column == (is_layout_rtl() ? 0 : COLUMN_COUNT - 1);
					if (!is_left_end) {
						flat->set_corner_radius(CORNER_TOP_LEFT, 0);
						flat->set_corner_radius(CORNER_BOTTOM_LEFT, 0);
					}
					if (!is_right_end) {
						flat->set_corner_radius(CORNER_TOP_RIGHT, 0);
						flat->set_corner_radius(CORNER_BOTTOM_RIGHT, 0);
					}
				}
				row_styles.push_back(style);
			}
			for (TreeItem *item = get_root(); item != nullptr; item = _get_next_item(item)) {
				for (int column = 0; column < COLUMN_COUNT; column++) {
					item->set_custom_stylebox(column, Ref<StyleBox>());
				}
			}
			update_rows();
		} break;
	}
}

void TestsDebuggerTree::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		Tree::gui_input(p_event);
		return;
	}

	TreeItem *old_cursor = get_selected();
	if (old_cursor != nullptr && p_event->is_pressed() && (p_event->is_action("ui_left") || p_event->is_action("ui_right"))) {
		// `Tree` would go to the next column first.
		if (old_cursor->get_first_child() != nullptr) {
			old_cursor->set_collapsed(p_event->is_action("ui_left") != is_layout_rtl());
		}
		accept_event();
		return;
	}

	Ref<InputEvent> event = p_event;
	Ref<InputEventMouseButton> click = p_event;
	if (click.is_valid() && get_column_at_position(click->get_position()) > COLUMN_NAME) {
		// A click anywhere in the row means the row.
		Ref<InputEventMouseButton> moved = click->duplicate();
		Vector2 position = click->get_position();
		position.x = get_theme_stylebox(SceneStringName(panel))->get_offset().x + get_column_width(COLUMN_NAME) - 1;
		if (is_layout_rtl()) {
			position.x = get_size().width - position.x - 1;
		}
		moved->set_position(position);
		event = moved;
	}
	Tree::gui_input(event);

	Ref<InputEventKey> key = p_event;
	TreeItem *cursor = get_selected();
	if (key.is_valid() && !key->is_shift_pressed() && cursor != nullptr && cursor != old_cursor) {
		// With several rows, `Tree` only moves its cursor.
		deselect_all();
		cursor->select(COLUMN_NAME);
	}
	update_rows();
}

TestsDebuggerTree::TestsDebuggerTree() {
	set_columns(COLUMN_COUNT);
	set_hide_root(true);
	set_select_mode(SELECT_MULTI);
	set_allow_rmb_select(true);
	set_allow_search(false); // There is a filter.
	set_theme_type_variation("TreeSecondary");

	set_column_expand(COLUMN_NAME, true);
	set_column_clip_content(COLUMN_NAME, true);
	set_column_expand(COLUMN_PLACE, false);
	set_column_expand(COLUMN_TIME, false);
	set_column_custom_minimum_width(COLUMN_TIME, 86 * EDSCALE);

	// `Tree` paints single cells, `_update_row()` paints the row.
	Ref<StyleBoxEmpty> empty;
	empty.instantiate();
	for (const char *style : { "selected", "selected_focus", "hovered", "hovered_dimmed", "hovered_selected", "hovered_selected_focus", "cursor", "cursor_unfocused" }) {
		add_theme_style_override(style, empty);
	}
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPanel: list

static String _get_place_text(const String &p_path, int p_line) {
	return p_line > 0 ? vformat("%s:%d", p_path.get_file(), p_line) : p_path.get_file();
}

static String _get_place(const TestInfo &p_info) {
	// For a script with errors this is the whole script.
	return p_info.path + "::" + String(p_info.function);
}

void TestsDebuggerPanel::set_tests(const Vector<TestInfo> &p_tests, const HashSet<String> &p_changed_paths) {
	HashMap<String, int> old_indices;
	for (int i = 0; i < tests.size(); i++) {
		old_indices[_get_place(tests[i].info)] = i;
	}

	Vector<ListedTest> new_tests;
	HashSet<String> new_places;
	for (const TestInfo &info : p_tests) {
		new_places.insert(_get_place(info));
		ListedTest test;
		const bool is_changed = p_changed_paths.has(info.path);
		const int *old_index = old_indices.getptr(_get_place(info));
		if (old_index != nullptr && !is_changed) {
			test = tests[*old_index];
			test.item = nullptr;
		}
		test.info = info;
		test.result.path = info.path;
		test.result.function = info.function;
		test.is_outdated = test.is_outdated || (is_running && (is_changed || run_removed_places.has(_get_place(info))));
		if (test.is_broken() && test.result.messages.is_empty()) {
			test.result.state = TestResult::STATE_FAILED;
			test.result.messages.push_back({ info.name, info.path, info.line, true });
		}
		new_tests.push_back(test);
	}
	if (is_running) {
		for (const KeyValue<String, int> &old : old_indices) {
			if (!new_places.has(old.key)) {
				run_removed_places.insert(old.key);
			}
		}
	}
	tests = new_tests;
	has_list = true;
	_rebuild_list();
}

// -1 if the test was removed during the run: the run still tests the old version, but the list follows the scripts.
int TestsDebuggerPanel::_find_or_add_test(const String &p_path, const StringName &p_function) {
	int position = tests.size();
	for (int i = 0; i < tests.size(); i++) {
		if (tests[i].info.path == p_path) {
			if (tests[i].info.function == p_function) {
				return i;
			}
			position = i + 1;
		}
	}

	if (run_removed_places.has(p_path + "::" + String(p_function))) {
		return -1;
	}

	// The run found a test that the list does not know yet.
	ListedTest test;
	test.info.path = p_path;
	test.info.function = p_function;
	test.info.name = p_function;
	test.result.path = p_path;
	test.result.function = p_function;
	if (test.is_broken()) {
		test.result.state = TestResult::STATE_FAILED;
	}
	tests.insert(position, test);
	run_count++;
	_rebuild_list();
	return position;
}

void TestsDebuggerPanel::_rebuild_list() {
	// What is chosen or folded stays so.
	HashSet<String> selected_keys;
	HashSet<String> collapsed_keys;
	String cursor_key;
	if (list->get_root() != nullptr) {
		for (TreeItem *item = list->get_root()->get_first_child(); item != nullptr; item = _get_next_item(item)) {
			const String key = item->get_metadata(DATA_KEY);
			if (item->is_selected(COLUMN_NAME)) {
				selected_keys.insert(key);
			}
			if (item->is_collapsed()) {
				collapsed_keys.insert(key);
			}
			if (item == list->get_selected()) {
				cursor_key = key;
			}
		}
	}

	list->set_running_item(nullptr);
	list->clear();
	TreeItem *root = list->create_item();
	TreeItem *group = nullptr;
	const Vector<String> filters = get_typed_filters();
	for (int i = 0; i < tests.size(); i++) {
		ListedTest &test = tests.write[i];
		test.item = nullptr;
		if (!TestRunner::matches_filters(test.info, filters)) {
			continue;
		}

		if (group == nullptr || String(group->get_metadata(DATA_TEST)) != test.info.path) {
			group = list->create_item(root);
			group->set_text(COLUMN_NAME, test.info.path);
			group->set_custom_color(COLUMN_NAME, get_theme_color(SNAME("font_hover_color"), EditorStringName(Editor)));
			group->set_metadata(DATA_TEST, test.info.path);
			group->set_metadata(DATA_MESSAGE, -1);
			group->set_metadata(DATA_KEY, test.info.path);
			const ScriptLanguage *language = ScriptServer::get_language_for_extension(test.info.path.get_extension());
			group->set_icon(COLUMN_NAME, get_editor_theme_icon(language != nullptr ? StringName(language->get_type()) : SNAME("Script")));
			_init_item(group);
		}

		if (test.is_broken()) {
			test.item = group;
			group->set_icon(COLUMN_NAME, get_editor_theme_icon(SNAME("StatusError")));
		} else {
			test.item = list->create_item(group);
			test.item->set_text(COLUMN_NAME, test.info.name);
			test.item->set_text(COLUMN_PLACE, _get_place_text(test.info.get_file(), test.info.line));
			test.item->set_metadata(DATA_TEST, i);
			test.item->set_metadata(DATA_MESSAGE, -1);
			test.item->set_metadata(DATA_KEY, _get_place(test.info));
			_init_item(test.item);
		}
		_update_test(i);
	}

	for (group = root->get_first_child(); group != nullptr; group = group->get_next()) {
		_update_group(group);
	}
	for (TreeItem *item = root->get_first_child(); item != nullptr; item = _get_next_item(item)) {
		const String key = item->get_metadata(DATA_KEY);
		if (selected_keys.has(key)) {
			item->select(COLUMN_NAME, false);
		}
		if (key == cursor_key) {
			item->set_as_cursor(COLUMN_NAME);
		}
		item->set_collapsed(collapsed_keys.has(key));
	}
	list->update_rows();

	hint->set_visible(has_list && tests.is_empty());
	_update_toolbar();
}

void TestsDebuggerPanel::_init_item(TreeItem *p_item) {
	const Color gray = get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor));
	for (int column = COLUMN_PLACE; column < COLUMN_COUNT; column++) {
		p_item->set_custom_color(column, gray);
		p_item->set_text_alignment(column, HORIZONTAL_ALIGNMENT_RIGHT);
		// A column only grows with its text when the cell does not trim it.
		p_item->set_text_overrun_behavior(column, TextServer::OVERRUN_NO_TRIMMING);
	}
}

void TestsDebuggerPanel::_update_test(int p_index) {
	const ListedTest &test = tests[p_index];
	if (test.item == nullptr) {
		return;
	}

	if (!test.is_broken()) {
		StringName icon;
		switch (test.result.state) {
			case TestResult::STATE_RUNNING: {
				icon = SNAME("PlayStart");
			} break;
			case TestResult::STATE_PASSED: {
				icon = SNAME("StatusSuccess");
			} break;
			case TestResult::STATE_FAILED: {
				icon = SNAME("StatusError");
			} break;
			default: {
				icon = SNAME("NodeDisabled"); // A gray ring.
			} break;
		}
		test.item->set_icon(COLUMN_NAME, get_editor_theme_icon(icon));
		test.item->set_text(COLUMN_TIME, test.has_duration ? TestRunner::get_time_text(test.result.duration_usec) : String());
		if (test.result.state == TestResult::STATE_RUNNING) {
			test.item->set_custom_color(COLUMN_NAME, get_theme_color(SNAME("font_selected_color"), SNAME("Tree")));
			list->set_running_item(test.item);
		} else {
			test.item->clear_custom_color(COLUMN_NAME);
		}
	}

	test.item->clear_children();
	for (int i = 0; i < test.result.messages.size(); i++) {
		const TestMessage &message = test.result.messages[i];
		TreeItem *item = list->create_item(test.item);
		item->set_text(COLUMN_NAME, message.text.replace("\n", " "));
		item->set_tooltip_text(COLUMN_NAME, message.text);
		if (message.fails_test) {
			item->set_custom_color(COLUMN_NAME, get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
		} else {
			item->set_icon(COLUMN_NAME, get_editor_theme_icon(SNAME("Error")));
			item->set_custom_color(COLUMN_NAME, get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		}
		item->set_text(COLUMN_PLACE, _get_place_text(message.path, message.line));
		item->set_metadata(DATA_TEST, p_index);
		item->set_metadata(DATA_MESSAGE, i);
		item->set_metadata(DATA_KEY, vformat("%s::%d", _get_place(test.info), i));
		_init_item(item);
	}
	if (!test.result.messages.is_empty()) {
		test.item->set_collapsed(false);
	}
}

// The time of a script is there when all of its tests have one.
void TestsDebuggerPanel::_update_group(TreeItem *p_group) {
	uint64_t duration_usec = 0;
	bool has_duration = true;
	for (const ListedTest &test : tests) {
		if (test.item == p_group || (test.item != nullptr && test.item->get_parent() == p_group)) {
			has_duration = has_duration && test.has_duration;
			duration_usec += test.result.duration_usec;
		}
	}
	p_group->set_text(COLUMN_TIME, has_duration ? TestRunner::get_time_text(duration_usec) : String());
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPanel: toolbar

Vector<String> TestsDebuggerPanel::get_typed_filters() const {
	const String text = filter_edit->get_text();
	return text.strip_edges().is_empty() ? Vector<String>() : Vector<String>{ text };
}

Vector<String> TestsDebuggerPanel::get_failed_places() const {
	Vector<String> places;
	for (const ListedTest &test : tests) {
		if (test.result.state == TestResult::STATE_FAILED) {
			places.push_back(_get_place(test.info));
		}
	}
	return places;
}

Vector<String> TestsDebuggerPanel::get_selected_places() const {
	Vector<String> places;
	for (TreeItem *item = list->get_next_selected(nullptr); item != nullptr; item = list->get_next_selected(item)) {
		const Variant test_data = item->get_metadata(DATA_TEST);
		const String place = test_data.get_type() == Variant::STRING ? String(test_data) + "::" : _get_place(tests[test_data].info);
		if (!places.has(place)) {
			places.push_back(place);
		}
	}
	return places;
}

void TestsDebuggerPanel::_update_toolbar() {
	int failed_count = 0;
	int passed_count = 0;
	bool has_shown_test = false;
	for (const ListedTest &test : tests) {
		failed_count += test.result.state == TestResult::STATE_FAILED;
		passed_count += test.result.state == TestResult::STATE_PASSED;
		has_shown_test = has_shown_test || test.item != nullptr;
	}
	const int not_run_count = tests.size() - failed_count - passed_count;

	const bool can_run = !is_running && !is_game_running;
	run_all_button->set_disabled(!can_run || !has_shown_test);
	run_failed_button->set_disabled(!can_run || failed_count == 0);
	stop_button->set_disabled(!is_running);

	String failed_text;
	String text;
	bool is_all_passed = false;
	if (is_game_running) {
		text = TTR("Stop the game to run tests.");
	} else if (is_running) {
		text = vformat(TTR("%d of %d"), run_finished_count, run_count);
	} else if (tests.is_empty()) {
		// The list says it.
	} else if (failed_count == 0 && passed_count == 0) {
		text = vformat(TTRN("%d test", "%d tests", not_run_count), not_run_count);
	} else {
		if (failed_count > 0) {
			failed_text = vformat(TTR("%d failed"), failed_count);
		}
		if (passed_count > 0) {
			text += (failed_count > 0 ? ", " : "") + vformat(TTR("%d passed"), passed_count);
		}
		if (not_run_count > 0) {
			text += ", " + vformat(TTR("%d not run"), not_run_count);
		}
		is_all_passed = passed_count == tests.size();
	}
	failed_label->set_text(failed_text);
	failed_label->set_visible(!failed_text.is_empty());
	failed_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	summary_label->set_text(text);
	summary_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(is_all_passed ? SNAME("success_color") : SNAME("font_hover_color"), EditorStringName(Editor)));
}

String TestsDebuggerPanel::get_summary() const {
	return failed_label->get_text() + summary_label->get_text();
}

void TestsDebuggerPanel::_filter_changed(const String &p_text) {
	_rebuild_list();
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPanel: run

void TestsDebuggerPanel::_run(const Vector<String> &p_filters, const Vector<String> &p_places) {
	EditorRunBar *run_bar = EditorRunBar::get_singleton();
	if (is_running || run_bar->is_playing()) {
		return;
	}
	run_bar->run_tests(p_filters, p_places);
	if (!run_bar->is_playing()) {
		return; // The reason is already on the screen.
	}

	// The start may have saved scripts and built C#. Load the new C# code now, so that the list knows the tests of this run.
	ScriptLanguage *csharp = ScriptServer::get_language_for_extension("cs");
	if (csharp != nullptr) {
		csharp->reload_scripts(Array());
	}
	_update_list();
	begin_run(p_filters, p_places);
}

void TestsDebuggerPanel::_run_all() {
	_run(get_typed_filters(), Vector<String>());
}

void TestsDebuggerPanel::_run_failed() {
	_run(Vector<String>(), get_failed_places());
}

void TestsDebuggerPanel::_stop() {
	EditorRunBar::get_singleton()->stop_playing();
	end_run();
}

void TestsDebuggerPanel::begin_run(const Vector<String> &p_filters, const Vector<String> &p_places) {
	is_running = true;
	is_game_running = false;
	run_session = -1;
	run_count = 0;
	run_finished_count = 0;
	run_removed_places.clear();
	for (ListedTest &test : tests) {
		test.is_outdated = false;
		if (!TestRunner::matches_filters(test.info, p_filters) || (!p_places.is_empty() && !TestRunner::matches_places(test.info, p_places))) {
			continue;
		}
		run_count++;
		if (!test.is_broken()) {
			test.result.state = TestResult::STATE_NOT_RUN;
			test.result.duration_usec = 0;
			test.result.messages.clear();
			test.has_duration = false;
		}
	}
	_rebuild_list();
}

void TestsDebuggerPanel::test_started(const String &p_path, const StringName &p_function, int p_session) {
	if (!is_running) {
		return;
	}
	run_session = p_session;
	const int index = _find_or_add_test(p_path, p_function);
	if (index == -1) {
		return;
	}
	ListedTest &test = tests.write[index];
	if (test.is_outdated || test.is_broken()) {
		return;
	}
	test.result.state = TestResult::STATE_RUNNING;
	_update_test(index);
}

void TestsDebuggerPanel::test_finished(const TestResult &p_result, int p_session) {
	if (!is_running) {
		return;
	}
	run_session = p_session;
	const int index = _find_or_add_test(p_result.path, p_result.function);
	run_finished_count++;
	if (index == -1) {
		_update_toolbar();
		return;
	}
	ListedTest &test = tests.write[index];
	if (!test.is_outdated) {
		test.result = p_result;
		test.has_duration = !test.is_broken();
		list->set_running_item(nullptr);
		_update_test(index);
		if (test.item != nullptr) {
			_update_group(test.is_broken() ? test.item : test.item->get_parent());
		}
	}
	_update_toolbar();
}

void TestsDebuggerPanel::session_stopped(int p_session) {
	if (run_session == -1 || run_session == p_session) {
		end_run();
	}
}

void TestsDebuggerPanel::end_run() {
	if (!is_running) {
		return;
	}
	is_running = false;
	for (int i = 0; i < tests.size(); i++) {
		ListedTest &test = tests.write[i];
		if (test.result.state == TestResult::STATE_RUNNING) {
			test.result.state = TestResult::STATE_FAILED;
			test.result.messages = { { TTR("The run ended during this test."), test.info.get_file(), test.info.line, true } };
			_update_test(i); // Unfolds it, and the new list keeps that.
		}
	}
	_rebuild_list();
}

void TestsDebuggerPanel::set_game_running(bool p_running) {
	if (is_game_running != p_running) {
		is_game_running = p_running;
		_update_toolbar();
	}
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPanel: changes in the project

static uint64_t _get_csharp_build_time() {
#ifdef MODULE_MONO_ENABLED
	const GDMono *mono = GDMono::get_singleton();
	return mono != nullptr ? mono->get_project_assembly_modified_time() : 0;
#else
	return 0;
#endif
}

void TestsDebuggerPanel::_files_changed() {
	is_list_outdated = true;
}

void TestsDebuggerPanel::_files_changed_outside(const Vector<String> &p_paths) {
	// The script editor reloads the open scripts. Nobody reloads the others.
	const Vector<Ref<Script>> open_scripts = ScriptEditor::get_singleton()->get_open_scripts();
	for (const String &path : p_paths) {
		if (path.get_extension() != "gd" || !FileAccess::exists(path)) {
			continue;
		}
		Ref<Script> script = ResourceCache::get_ref(path);
		if (script.is_null() || open_scripts.has(script)) {
			continue;
		}
		const String source = FileAccess::get_file_as_string(path);
		if (script->get_source_code() != source) {
			script->set_source_code(source);
			script->reload(true);
		}
	}
	is_list_outdated = true;
}

void TestsDebuggerPanel::_update_list() {
	is_list_outdated = false;

	Vector<TestInfo> infos;
	for (const TestRunner::FoundTest &found : TestRunner::find_tests("res://")) {
		TestInfo info = found.info;
		if (info.function == StringName() && info.line == 0) {
			// The script was loaded before, so its error was not reported again.
			List<EditorLanguage::ScriptError> errors;
			const EditorLanguage *language = ScriptServer::get_language_for_extension(info.path.get_extension())->get_editor_language();
			language->validate(FileAccess::get_file_as_string(info.path), info.path, &errors, nullptr, nullptr, nullptr);
			if (!errors.is_empty()) {
				info.line = errors.front()->get().start_line;
			}
		}
		infos.push_back(info);
	}

	const uint64_t new_build_time = _get_csharp_build_time();
	const bool is_csharp_new = new_build_time != csharp_build_time;
	csharp_build_time = new_build_time;

	HashMap<String, String> new_hashes;
	HashSet<String> changed_paths;
	for (const TestInfo &info : infos) {
		if (new_hashes.has(info.path)) {
			continue;
		}
		const String hash = FileAccess::get_md5(info.path);
		const String *old_hash = script_hashes.getptr(info.path);
		if ((old_hash != nullptr && *old_hash != hash) || (is_csharp_new && info.path.get_extension() == "cs")) {
			changed_paths.insert(info.path);
		}
		new_hashes[info.path] = hash;
	}
	script_hashes = new_hashes;

	set_tests(infos, changed_paths);
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPanel: menu and places

void TestsDebuggerPanel::get_place(TreeItem *p_item, String &r_path, int &r_line) const {
	const Variant test_data = p_item->get_metadata(DATA_TEST);
	if (test_data.get_type() == Variant::STRING) {
		r_path = test_data;
		r_line = 0;
		return;
	}
	const ListedTest &test = tests[test_data];
	r_path = test.info.get_file();
	r_line = test.info.line;
	const int message_index = p_item->get_metadata(DATA_MESSAGE);
	if (message_index >= 0 && test.result.messages[message_index].path.is_resource_file()) {
		r_path = test.result.messages[message_index].path;
		r_line = test.result.messages[message_index].line;
	}
}

String TestsDebuggerPanel::get_selected_messages() const {
	PackedStringArray texts;
	for (TreeItem *item = list->get_next_selected(nullptr); item != nullptr; item = list->get_next_selected(item)) {
		const Variant test_data = item->get_metadata(DATA_TEST);
		if (test_data.get_type() == Variant::STRING) {
			continue;
		}
		const Vector<TestMessage> &messages = tests[test_data].result.messages;
		const int message_index = item->get_metadata(DATA_MESSAGE);
		for (int i = 0; i < messages.size(); i++) {
			if ((message_index == -1 || message_index == i) && !texts.has(messages[i].text)) {
				texts.push_back(messages[i].text);
			}
		}
	}
	return String("\n").join(texts);
}

void TestsDebuggerPanel::_item_clicked(const Vector2 &p_position, MouseButton p_button) {
	if (p_button != MouseButton::RIGHT) {
		return;
	}
	TreeItem *item = list->get_item_at_position(p_position);
	if (item != nullptr) {
		item->set_as_cursor(COLUMN_NAME);
	}
	menu->set_item_disabled(menu->get_item_index(MENU_RUN), is_running || is_game_running);
	menu->set_item_disabled(menu->get_item_index(MENU_COPY_MESSAGE), get_selected_messages().is_empty());
	menu->set_position(list->get_screen_position() + p_position);
	menu->reset_size();
	menu->popup();
}

void TestsDebuggerPanel::_item_activated() {
	_menu_option(MENU_OPEN);
}

void TestsDebuggerPanel::_menu_option(int p_option) {
	switch (p_option) {
		case MENU_RUN: {
			const Vector<String> places = get_selected_places();
			if (!places.is_empty()) { // No place would mean all tests.
				_run(Vector<String>(), places);
			}
		} break;

		case MENU_OPEN: {
			TreeItem *item = list->get_selected();
			if (item == nullptr) {
				break;
			}
			String path;
			int line = 0;
			get_place(item, path, line);
			if (ResourceLoader::exists(path)) {
				const Ref<Script> script = ResourceLoader::load(path);
				EditorDebuggerNode::get_singleton()->emit_signal(SNAME("goto_script_line"), script, line - 1);
			}
		} break;

		case MENU_COPY_MESSAGE: {
			DisplayServer::get_singleton()->clipboard_set(get_selected_messages());
		} break;
	}
}

void TestsDebuggerPanel::_update_theme() {
	run_all_button->set_button_icon(get_editor_theme_icon(SNAME("Play")));
	run_failed_button->set_button_icon(get_editor_theme_icon(SNAME("Reload")));
	stop_button->set_button_icon(get_editor_theme_icon(SNAME("Stop")));
	filter_edit->set_right_icon(get_editor_theme_icon(SNAME("Search")));
	menu->set_item_icon(menu->get_item_index(MENU_RUN), get_editor_theme_icon(SNAME("Play")));
	menu->set_item_icon(menu->get_item_index(MENU_OPEN), get_editor_theme_icon(SNAME("Script")));
	hint->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor)));
	_rebuild_list();
}

void TestsDebuggerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_PROCESS: {
			const EditorRunBar *run_bar = EditorRunBar::get_singleton();
			if (run_bar == nullptr) {
				break; // In the engine tests.
			}
			// Asked instead of connected: a test run sends no `play_pressed` and `stop_pressed`.
			const bool is_playing = run_bar->is_playing();
			if (is_running && !is_playing) {
				end_run();
			}
			set_game_running(is_playing && !is_running);

			if (is_visible_in_tree() && !EditorFileSystem::get_singleton()->doing_first_scan() && !EditorFileSystem::get_singleton()->is_scanning()) {
				if (is_list_outdated || _get_csharp_build_time() != csharp_build_time) {
					_update_list();
				}
			}
		} break;
	}
}

TestsDebuggerPanel::TestsDebuggerPanel() {
	set_name(TTRC("Tests"));
	add_theme_constant_override("separation", 6 * EDSCALE);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->set_name("Toolbar");
	toolbar->add_theme_constant_override("separation", 6 * EDSCALE);
	add_child(toolbar);

	run_all_button = memnew(Button);
	run_all_button->set_name("RunAll");
	run_all_button->set_text(TTRC("Run All"));
	run_all_button->set_tooltip_text(TTRC("Run every test that the filter shows."));
	run_all_button->connect(SceneStringName(pressed), callable_mp(this, &TestsDebuggerPanel::_run_all));
	toolbar->add_child(run_all_button);

	run_failed_button = memnew(Button);
	run_failed_button->set_name("RunFailed");
	run_failed_button->set_text(TTRC("Run Failed"));
	run_failed_button->set_tooltip_text(TTRC("Run the tests that failed in the last run."));
	run_failed_button->connect(SceneStringName(pressed), callable_mp(this, &TestsDebuggerPanel::_run_failed));
	toolbar->add_child(run_failed_button);

	stop_button = memnew(Button);
	stop_button->set_name("Stop");
	stop_button->set_text(TTRC("Stop"));
	stop_button->set_tooltip_text(TTRC("End the test run."));
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &TestsDebuggerPanel::_stop));
	toolbar->add_child(stop_button);

	filter_edit = memnew(LineEdit);
	filter_edit->set_name("Filter");
	filter_edit->set_placeholder(TTRC("Filter Tests"));
	filter_edit->set_clear_button_enabled(true);
	filter_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &TestsDebuggerPanel::_filter_changed));
	toolbar->add_child(filter_edit);

	// A label has one color, but only "1 failed" is red. So there are two of them without a gap.
	MarginContainer *summary_margin = memnew(MarginContainer);
	summary_margin->set_name("SummaryMargin");
	summary_margin->add_theme_constant_override("margin_left", 6 * EDSCALE);
	summary_margin->add_theme_constant_override("margin_right", 6 * EDSCALE);
	toolbar->add_child(summary_margin);
	HBoxContainer *summary_box = memnew(HBoxContainer);
	summary_box->set_name("SummaryBox");
	summary_box->add_theme_constant_override("separation", 0);
	summary_margin->add_child(summary_box);
	failed_label = memnew(Label);
	failed_label->set_name("SummaryFailed");
	failed_label->set_theme_type_variation("LabelNoMargin");
	summary_box->add_child(failed_label);
	summary_label = memnew(Label);
	summary_label->set_name("Summary");
	summary_label->set_theme_type_variation("LabelNoMargin");
	summary_box->add_child(summary_label);

	list = memnew(TestsDebuggerTree);
	list->set_name("List");
	list->set_v_size_flags(SIZE_EXPAND_FILL);
	list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Names and messages come from the project.
	list->connect("item_mouse_selected", callable_mp(this, &TestsDebuggerPanel::_item_clicked));
	list->connect("item_activated", callable_mp(this, &TestsDebuggerPanel::_item_activated));
	add_child(list);

	hint = memnew(Label);
	hint->set_name("Hint");
	hint->set_text(TTRC("No tests in this project.\nWrite @test above a GDScript function or [Test] above a C# method."));
	hint->set_auto_translate_mode(AUTO_TRANSLATE_MODE_ALWAYS);
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	hint->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	hint->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	hint->set_mouse_filter(MOUSE_FILTER_IGNORE);
	hint->hide();
	list->add_child(hint);

	menu = memnew(PopupMenu);
	menu->set_name("Menu");
	menu->add_item(TTRC("Run"), MENU_RUN);
	menu->add_item(TTRC("Open in Script Editor"), MENU_OPEN);
	menu->add_separator();
	menu->add_item(TTRC("Copy Message"), MENU_COPY_MESSAGE);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &TestsDebuggerPanel::_menu_option));
	add_child(menu);

	if (EditorFileSystem::get_singleton() != nullptr) {
		EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &TestsDebuggerPanel::_files_changed));
		EditorFileSystem::get_singleton()->connect("resources_reload", callable_mp(this, &TestsDebuggerPanel::_files_changed_outside));
		is_list_outdated = true;
	}
	set_process(true);
	// The colors, icons and texts follow with NOTIFICATION_THEME_CHANGED, there is no theme yet.
}

////////////////////////////////////////////////////////////////////////////////
// TestsDebuggerPlugin

bool TestsDebuggerPlugin::result_from_dictionary(const Dictionary &p_dictionary, TestResult &r_result) {
	if (!p_dictionary.has_all({ "path", "function", "state", "duration_usec", "messages" }) || p_dictionary["messages"].get_type() != Variant::ARRAY) {
		return false;
	}
	r_result.path = p_dictionary["path"];
	r_result.function = p_dictionary["function"];
	r_result.state = p_dictionary["state"];
	r_result.duration_usec = p_dictionary["duration_usec"];
	r_result.messages.clear();
	const Array messages = p_dictionary["messages"];
	for (const Variant &entry : messages) {
		if (entry.get_type() != Variant::DICTIONARY) {
			return false;
		}
		const Dictionary message = entry;
		if (!message.has_all({ "text", "path", "line", "fails_test" })) {
			return false;
		}
		r_result.messages.push_back({ message["text"], message["path"], message["line"], message["fails_test"] });
	}
	return true;
}

bool TestsDebuggerPlugin::is_tests_capture(const String &p_capture) {
	return p_capture == "tests";
}

bool TestsDebuggerPlugin::handle_message(TestsDebuggerPanel *p_panel, const String &p_message, const Array &p_data, int p_session) {
	if (p_message == "tests:started") {
		ERR_FAIL_COND_V(p_data.size() != 2, true);
		if (p_panel != nullptr) {
			p_panel->test_started(p_data[0], p_data[1], p_session);
		}
		return true;
	}
	if (p_message == "tests:finished") {
		TestResult result;
		ERR_FAIL_COND_V(p_data.size() != 1 || p_data[0].get_type() != Variant::DICTIONARY || !result_from_dictionary(p_data[0], result), true);
		if (p_panel != nullptr) {
			p_panel->test_finished(result, p_session);
		}
		return true;
	}
	return false;
}

void TestsDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	// One list for the project, so only the first session has the tab.
	TestsDebuggerPanel *panel = ObjectDB::get_instance<TestsDebuggerPanel>(panel_id);
	if (panel == nullptr) {
		panel = memnew(TestsDebuggerPanel);
		panel_id = panel->get_instance_id();
		session->add_session_tab(panel);
		TabContainer *tabs = Object::cast_to<TabContainer>(panel->get_parent());
		ERR_FAIL_NULL(tabs);
		for (int i = 0; i < tabs->get_tab_count(); i++) {
			Control *tab = tabs->get_tab_control(i);
			if (Object::cast_to<EditorPerformanceProfiler>(tab) != nullptr) { // "Monitors"
				tabs->move_child(panel, tab->get_index(false) + 1);
				break;
			}
		}
	}
	session->connect("stopped", callable_mp(panel, &TestsDebuggerPanel::session_stopped).bind(p_session));
}

bool TestsDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	return handle_message(ObjectDB::get_instance<TestsDebuggerPanel>(panel_id), p_message, p_data, p_session);
}

bool TestsDebuggerPlugin::has_capture(const String &p_capture) const {
	return is_tests_capture(p_capture);
}
