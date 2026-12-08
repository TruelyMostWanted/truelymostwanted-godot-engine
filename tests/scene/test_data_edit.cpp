/**************************************************************************/
/*  test_data_edit.cpp                                                    */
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

TEST_FORCE_LINK(test_data_edit)

#ifndef ADVANCED_GUI_DISABLED

#include "core/io/csv_format.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_schema.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "scene/gui/data_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/data_syntax_highlighter.h"
#include "tests/signal_watcher.h"

#include "modules/modules_enabled.gen.h" // For toml, yaml.

namespace TestDataEdit {

static DataEdit *make_edit() {
	DataEdit *edit = memnew(DataEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_check_delay(0); // The tests call check().
	return edit;
}

static bool has_mark(DataEdit *p_edit, int p_line) {
	return p_edit->get_line_background_color(p_line).a > 0;
}

TEST_CASE("[SceneTree][DataEdit] JSON error on line 2 is marked on text line index 1") {
	DataEdit *edit = make_edit();
	edit->set_text("{\n@@ ,,\n}");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);
	CHECK(edit->get_error_line() == 2);
	CHECK(has_mark(edit, 1));
	CHECK_FALSE(has_mark(edit, 0));
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] JSON check marks the error line and clears it again") {
	DataEdit *edit = make_edit();
	SIGNAL_WATCH(edit, "checked");
	Array args;

	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_UNCHECKED);
	edit->set_text("{\"a\": 1}");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	CHECK(edit->get_error_line() == 0);
	args = { { (int)DataEdit::CHECK_STATE_VALID } };
	SIGNAL_CHECK("checked", args);

	edit->set_text("{\n\"a\": 1,\n\"b\": ]\n}");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);
	CHECK(edit->get_error_line() >= 1);
	CHECK_FALSE(edit->get_error_message().is_empty());
	CHECK(has_mark(edit, edit->get_error_line() - 1));
	CHECK(edit->get_issue_lines().size() == 1);
	args = { { (int)DataEdit::CHECK_STATE_INVALID } };
	SIGNAL_CHECK("checked", args);

	// A second check of the same text gives no new signal.
	edit->check();
	SIGNAL_CHECK_FALSE("checked");

	// The marks are cleared over the full range, also after lines were removed.
	edit->set_text("{}");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	CHECK_FALSE(has_mark(edit, 0));
	CHECK(edit->get_issue_lines().is_empty());

	SIGNAL_UNWATCH(edit, "checked");
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] the size limit skips the check until check() is asked within max_check_size") {
	DataEdit *edit = make_edit();
	edit->set_text("[1, 2, 3, 4, 5, 6, 7, 8, 9, 10]");

	edit->set_max_check_size(8);
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_SKIPPED);

	edit->set_max_check_size(1024);
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] a target sets the format and receives the parsed data") {
	DataEdit *edit = make_edit();
	Ref<CSV> csv;
	csv.instantiate();
	edit->set_target(csv);
	CHECK(edit->get_format() == DataTable::FORMAT_CSV);
	CHECK(edit->get_target() == csv);

	edit->set_text("id,name\n1,Sword\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	CHECK(csv->get_parsed_text() == "id,name\n1,Sword\n");

	// The target that holds the text is not parsed again (no second `changed`).
	SIGNAL_WATCH(csv.ptr(), "changed");
	edit->check();
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(csv.ptr(), "changed");

	// Not a data resource.
	ERR_PRINT_OFF;
	edit->set_target(Ref<Resource>(memnew(Resource)));
	ERR_PRINT_ON;
	CHECK(edit->get_target() == csv);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] formats without a text form are refused") {
	DataEdit *edit = make_edit();
	ERR_PRINT_OFF;
	edit->set_format(DataTable::FORMAT_BINARY);
	edit->set_format(DataTable::FORMAT_SQLITE);
	ERR_PRINT_ON;
	CHECK(edit->get_format() == DataTable::FORMAT_JSON);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] each format checks its own text") {
	DataEdit *edit = make_edit();

	edit->set_format(DataTable::FORMAT_CSV);
	edit->set_text("a,b\n1,2\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);

	edit->set_format(DataTable::FORMAT_INI);
	edit->set_text("[section]\nkey=1\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	edit->set_text("[section\nkey=1\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);

	edit->set_format(DataTable::FORMAT_XML);
	edit->set_text("<a><b/></a>");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	edit->set_text("<a><b></a>");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);

#ifdef MODULE_YAML_ENABLED
	edit->set_format(DataTable::FORMAT_YAML);
	edit->set_text("name: Castle\nunits:\n  - id: knight\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
#endif // MODULE_YAML_ENABLED

#ifdef MODULE_TOML_ENABLED
	edit->set_format(DataTable::FORMAT_TOML);
	edit->set_text("[server]\nport = 80\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	edit->set_text("[server\nport = 80\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);
#endif // MODULE_TOML_ENABLED
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] schema issues mark their lines") {
	DataEdit *edit = make_edit();
	edit->set_format(DataTable::FORMAT_CSV);

	Ref<DataTableColumn> hp;
	hp.instantiate();
	hp->set_column_name("hp");
	hp->set_value_type(Variant::INT);
	Ref<DataTableSchema> schema;
	schema.instantiate();
	schema->add_column(hp);
	edit->set_schema(schema);

	edit->set_text("hp\n5\nx\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);
	REQUIRE(edit->get_validation().is_valid());
	CHECK(edit->get_validation()->get_issue_count() == 1);
	CHECK(edit->get_issue_lines() == PackedInt32Array{ 3 });
	CHECK(has_mark(edit, 2));
	CHECK_FALSE(has_mark(edit, 1));
	CHECK(edit->get_error_message().begins_with("Line 3"));

	edit->set_text("hp\n5\n6\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	CHECK_FALSE(has_mark(edit, 2));
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] splice replaces a range as one undoable edit and keeps the caret line") {
	DataEdit *edit = make_edit();
	edit->set_text("{\n  \"a\": 1,\n  \"b\": 2\n}");
	edit->set_caret_line(3);

	// "1" of the second line: offsets count the line breaks.
	const String text = edit->get_text();
	const int64_t from = text.find("1");
	edit->splice(from, from + 1, "100");
	CHECK(edit->get_text() == "{\n  \"a\": 100,\n  \"b\": 2\n}");
	CHECK(edit->get_caret_line() == 3);

	// A range over several lines.
	const String patched = edit->get_text();
	edit->splice(patched.find("\"b\""), patched.find("}"), "\"c\": 3\n");
	CHECK(edit->get_text() == "{\n  \"a\": 100,\n  \"c\": 3\n}");

	// The whole text (the fallback of a patch).
	edit->splice(0, edit->get_text().length(), "[]");
	CHECK(edit->get_text() == "[]");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] the format gets a runtime highlighter") {
	DataEdit *edit = make_edit();
	edit->set_text("{\"a\": 1}");
	CHECK(Object::cast_to<DataSyntaxHighlighter>(edit->get_syntax_highlighter().ptr()) != nullptr);
	CHECK_FALSE(edit->get_syntax_highlighter()->get_line_syntax_highlighting(0).is_empty());

	edit->set_format(DataTable::FORMAT_CSV);
	edit->set_text("a,b\n\"x\ny\",2\n");
	Ref<SyntaxHighlighter> csv = edit->get_syntax_highlighter();
	REQUIRE(csv.is_valid());
	// Line 3 continues the quoted cell: the comma inside quotes is no delimiter.
	CHECK(csv->get_line_syntax_highlighting(2).keys() == Array{ 0, 2, 3 });
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] the size limit counts bytes, not characters") {
	DataEdit *edit = make_edit();
	// Five characters, ten bytes in UTF-8.
	edit->set_text("[\"\u00e9\u00e9\u00e9\"]");
	const int bytes = edit->get_text().utf8().length();
	REQUIRE(bytes > edit->get_text().length());

	edit->set_max_check_size(edit->get_text().length());
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_SKIPPED);

	edit->set_max_check_size(bytes);
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] the check after a pause skips a large text, check() runs it") {
	DataEdit *edit = make_edit();
	edit->set_check_delay(1.0);
	String big = "[";
	while (big.length() <= DataEdit::AUTO_CHECK_MAX_SIZE) {
		big += "1, 2, 3, 4, 5, 6, 7, 8, 9, 10, ";
	}
	big += "0]";
	edit->set_text(big);

	// The internal Timers of the control (the pause timer among them) are the path of the delayed check.
	Vector<Timer *> timers;
	for (int i = 0; i < edit->get_child_count(true); i++) {
		Timer *candidate = Object::cast_to<Timer>(edit->get_child(i, true));
		if (candidate) {
			timers.push_back(candidate);
		}
	}
	REQUIRE(timers.size() >= 1);
	for (Timer *timer : timers) {
		timer->emit_signal("timeout");
	}
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_SKIPPED);

	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);

	// A small text is checked by the timer as well.
	edit->set_text("[1]");
	for (Timer *timer : timers) {
		timer->emit_signal("timeout");
	}
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] a changed format drops a target of another format") {
	DataEdit *edit = make_edit();
	Ref<CSV> csv;
	csv.instantiate();
	edit->set_target(csv);
	edit->set_text("a,b\n1,2\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);

	edit->set_format(DataTable::FORMAT_JSON);
	CHECK(edit->get_target().is_null());
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_UNCHECKED);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] a new target of the same format resets the check") {
	DataEdit *edit = make_edit();
	Ref<CSV> first;
	first.instantiate();
	edit->set_target(first);
	edit->set_text("a,b\n1,2\n\"x\n");
	edit->check();
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_INVALID);
	CHECK(has_mark(edit, edit->get_error_line() - 1));

	Ref<CSV> second;
	second.instantiate();
	edit->set_target(second);
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_UNCHECKED);
	CHECK(edit->get_issue_lines().is_empty());
	CHECK_FALSE(has_mark(edit, 2));

	edit->set_target(Ref<Resource>());
	CHECK(edit->get_target().is_null());
	CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_UNCHECKED);
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] each format has a highlighter, formats without a text form none") {
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_JSON).is_valid());
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_CSV).is_valid());
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_INI).is_valid());
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_XML).is_valid());
#ifdef MODULE_YAML_ENABLED
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_YAML).is_valid());
#endif // MODULE_YAML_ENABLED
#ifdef MODULE_TOML_ENABLED
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_TOML).is_valid());
#endif // MODULE_TOML_ENABLED
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_BINARY).is_null());
	CHECK(DataSyntaxHighlighter::create(DataTable::FORMAT_SQLITE).is_null());
}

TEST_CASE("[SceneTree][DataEdit] JSON, INI and XML highlighters color keys, values and comments") {
	DataEdit *edit = make_edit();

	edit->set_format(DataTable::FORMAT_JSON);
	edit->set_text("{\"a\": \"x\", \"b\": 12}");
	Dictionary json = edit->get_syntax_highlighter()->get_line_syntax_highlighting(0);
	CHECK(json.has(1)); // The key "a".
	CHECK(json.has(6)); // The string value.

	edit->set_format(DataTable::FORMAT_INI);
	edit->set_text("[section]\nkey = 1 ; note\n");
	CHECK(edit->get_syntax_highlighter()->get_line_syntax_highlighting(0).has(0));
	Dictionary ini = edit->get_syntax_highlighter()->get_line_syntax_highlighting(1);
	CHECK(ini.has(0)); // The key.
	CHECK(ini.has(8)); // The comment.

	edit->set_format(DataTable::FORMAT_XML);
	edit->set_text("<a x=\"1\"><!-- c\nd --></a>");
	Ref<SyntaxHighlighter> xml = edit->get_syntax_highlighter();
	Dictionary first = xml->get_line_syntax_highlighting(0);
	Dictionary second = xml->get_line_syntax_highlighting(1);
	CHECK(first.has(1)); // The tag name.
	CHECK(first.has(9)); // The comment start.
	CHECK(second.has(0)); // The second line continues the comment.
	CHECK(second.has(7)); // The tag after the comment end.
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataEdit] a line-state highlighter follows one TextEdit only") {
	DataEdit *first = make_edit();
	first->set_format(DataTable::FORMAT_CSV);
	first->set_text("a,b\n1,2\n");
	Ref<SyntaxHighlighter> csv = first->get_syntax_highlighter();
	csv->get_line_syntax_highlighting(1);

	const int connected = first->call("get_signal_connection_list", "lines_edited_from").operator Array().size();

	DataEdit *second = make_edit();
	second->set_text("x\n");
	second->set_syntax_highlighter(csv);
	CHECK(first->call("get_signal_connection_list", "lines_edited_from").operator Array().size() < connected);
	memdelete(second);
	memdelete(first);
}

TEST_CASE("[SceneTree][DataEdit] measure: one JSON check by text size") {
	DataEdit *edit = make_edit();
	edit->set_max_check_size(8 * 1024 * 1024);
	for (const int kib : { 64, 256, 1024 }) {
		String text = "[";
		while (text.length() < kib * 1024) {
			text += "{\"id\": 1, \"name\": \"Sword\", \"tags\": [1, 2, 3]}, ";
		}
		text += "0]";
		edit->set_text(text);
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		edit->check();
		const double ms = (OS::get_singleton()->get_ticks_usec() - start) / 1000.0;
		CHECK(edit->get_check_state() == DataEdit::CHECK_STATE_VALID);
		MESSAGE(vformat("JSON %d KiB: %.1f ms.", kib, ms));
	}
	memdelete(edit);
}

} // namespace TestDataEdit

#endif // ADVANCED_GUI_DISABLED
