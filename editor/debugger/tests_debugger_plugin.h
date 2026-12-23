/**************************************************************************/
/*  tests_debugger_plugin.h                                               */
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

#pragma once

#include "core/debugger/test_info.h"
#include "core/templates/hash_set.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/tree.h"

class Button;
class Label;
class LineEdit;
class PopupMenu;

// The list of the "Tests" tab. Several whole rows can be chosen, although `Tree` only chooses several cells:
// column 0 stands for its row, and the row is painted here.
class TestsDebuggerTree : public Tree {
	GDCLASS(TestsDebuggerTree, Tree);

	Vector<Ref<StyleBox>> row_styles; // One per column, together they look like one row.
	ObjectID running_item;

	void _update_row(TreeItem *p_item);

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	void update_rows();
	void set_running_item(TreeItem *p_item); // Highlighted as well. Null for none.

	TestsDebuggerTree();
};

// "Tests" tab of the debugger (#924): all tests of the project by script, with the results of their last run.
class TestsDebuggerPanel : public VBoxContainer {
	GDCLASS(TestsDebuggerPanel, VBoxContainer);

public:
	enum MenuOption {
		MENU_RUN,
		MENU_OPEN,
		MENU_COPY_MESSAGE,
	};

private:
	struct ListedTest {
		TestInfo info; // Without a function: the script has errors, see `TestRunner::FoundTest`.
		TestResult result;
		bool has_duration = false;
		bool is_outdated = false; // The script changed during the run, so the run tests an old version.
		TreeItem *item = nullptr; // Null if the filter hides it.

		bool is_broken() const { return info.function == StringName(); }
	};

	Vector<ListedTest> tests; // By script, in the order of the file.
	HashMap<String, String> script_hashes;
	uint64_t csharp_build_time = 0;
	bool is_list_outdated = false;
	bool has_list = false;

	bool is_running = false;
	bool is_game_running = false;
	int run_session = -1; // The debugger session of the run, known from its first message on.
	int run_count = 0;
	int run_finished_count = 0;
	HashSet<String> run_removed_places; // Tests that left the list during the run.

	Button *run_all_button = nullptr;
	Button *run_failed_button = nullptr;
	Button *stop_button = nullptr;
	LineEdit *filter_edit = nullptr;
	Label *failed_label = nullptr; // The red part of the summary.
	Label *summary_label = nullptr;
	TestsDebuggerTree *list = nullptr;
	Label *hint = nullptr;
	PopupMenu *menu = nullptr;

	void _update_theme();
	void _update_toolbar();
	void _rebuild_list();
	void _init_item(TreeItem *p_item);
	void _update_test(int p_index);
	void _update_group(TreeItem *p_group);
	int _find_or_add_test(const String &p_path, const StringName &p_function);

	void _files_changed();
	void _files_changed_outside(const Vector<String> &p_paths);
	void _update_list();

	void _filter_changed(const String &p_text);
	void _run(const Vector<String> &p_filters, const Vector<String> &p_places);
	void _run_all();
	void _run_failed();
	void _stop();
	void _item_clicked(const Vector2 &p_position, MouseButton p_button);
	void _item_activated();
	void _menu_option(int p_option);

protected:
	void _notification(int p_what);

public:
	// The results stay, except those of a changed script.
	void set_tests(const Vector<TestInfo> &p_tests, const HashSet<String> &p_changed_paths = HashSet<String>());

	void begin_run(const Vector<String> &p_filters, const Vector<String> &p_places = Vector<String>());
	void test_started(const String &p_path, const StringName &p_function, int p_session = 0);
	void test_finished(const TestResult &p_result, int p_session = 0);
	void session_stopped(int p_session);
	void end_run(); // A test that still runs fails, the others stay "not run".
	void set_game_running(bool p_running);

	Vector<String> get_typed_filters() const;
	// See `TestRunner::matches_places()`.
	Vector<String> get_failed_places() const;
	Vector<String> get_selected_places() const;
	String get_selected_messages() const;
	// The place that a double click opens. Line 0 means the script only.
	void get_place(TreeItem *p_item, String &r_path, int &r_line) const;
	String get_summary() const;

	TestsDebuggerPanel();
};

class TestsDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(TestsDebuggerPlugin, EditorDebuggerPlugin);

	ObjectID panel_id; // The debugger owns the tab.

public:
	static bool result_from_dictionary(const Dictionary &p_dictionary, TestResult &r_result);
	// Static, because this class needs an EditorDebuggerNode, which the engine tests do not have.
	static bool is_tests_capture(const String &p_capture);
	static bool handle_message(TestsDebuggerPanel *p_panel, const String &p_message, const Array &p_data, int p_session);

	virtual void setup_session(int p_session) override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual bool has_capture(const String &p_capture) const override;
};
