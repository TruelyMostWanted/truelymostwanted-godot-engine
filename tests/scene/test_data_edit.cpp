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
#include "scene/gui/data_edit.h"
#include "scene/main/scene_tree.h"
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
	// Line 2 continues the quoted cell: the comma inside quotes is no delimiter.
	CHECK(csv->get_line_syntax_highlighting(1).keys() == Array{ 0, 2, 3 });
	memdelete(edit);
}

} // namespace TestDataEdit

#endif // ADVANCED_GUI_DISABLED
