/**************************************************************************/
/*  test_data_syntax_highlighter.cpp                                      */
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

TEST_FORCE_LINK(test_data_syntax_highlighter)

#ifndef ADVANCED_GUI_DISABLED

#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/data_syntax_highlighter.h"

#include "modules/modules_enabled.gen.h" // For toml, yaml.

namespace TestDataSyntaxHighlighter {

static CodeEdit *make_highlighted_edit(DataTable::Format p_format, const String &p_text) {
	CodeEdit *edit = memnew(CodeEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_syntax_highlighter(DataSyntaxHighlighter::create(p_format));
	edit->set_text(p_text);
	return edit;
}

TEST_CASE("[SceneTree][DataSyntaxHighlighter] each format has a highlighter, formats without a text form none") {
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

TEST_CASE("[SceneTree][DataSyntaxHighlighter] JSON, INI and XML highlighters color keys, values and comments") {
	CodeEdit *edit = make_highlighted_edit(DataTable::FORMAT_JSON, "{\"a\": \"x\", \"b\": 12}");
	const Dictionary json = edit->get_syntax_highlighter()->get_line_syntax_highlighting(0);
	CHECK(json.has(1)); // The key "a".
	CHECK(json.has(6)); // The string value.
	memdelete(edit);

	edit = make_highlighted_edit(DataTable::FORMAT_INI, "[section]\nkey = 1 ; note\n");
	CHECK(edit->get_syntax_highlighter()->get_line_syntax_highlighting(0).has(0));
	const Dictionary ini = edit->get_syntax_highlighter()->get_line_syntax_highlighting(1);
	CHECK(ini.has(0)); // The key.
	CHECK(ini.has(8)); // The comment.
	memdelete(edit);

	edit = make_highlighted_edit(DataTable::FORMAT_XML, "<a x=\"1\"><!-- c\nd --></a>");
	const Ref<SyntaxHighlighter> xml = edit->get_syntax_highlighter();
	const Dictionary first = xml->get_line_syntax_highlighting(0);
	const Dictionary second = xml->get_line_syntax_highlighting(1);
	CHECK(first.has(1)); // The tag name.
	CHECK(first.has(9)); // The comment start.
	CHECK(second.has(0)); // The second line continues the comment.
	CHECK(second.has(7)); // The tag after the comment end.
	memdelete(edit);
}

TEST_CASE("[SceneTree][DataSyntaxHighlighter] a line-state highlighter follows one TextEdit only") {
	CodeEdit *first = make_highlighted_edit(DataTable::FORMAT_CSV, "a,b\n1,2\n");
	const Ref<SyntaxHighlighter> csv = first->get_syntax_highlighter();
	csv->get_line_syntax_highlighting(1);

	const int connected = first->call("get_signal_connection_list", "lines_edited_from").operator Array().size();

	CodeEdit *second = make_highlighted_edit(DataTable::FORMAT_JSON, "x\n");
	second->set_syntax_highlighter(csv);
	CHECK(first->call("get_signal_connection_list", "lines_edited_from").operator Array().size() < connected);
	memdelete(second);
	memdelete(first);
}

} // namespace TestDataSyntaxHighlighter

#endif // ADVANCED_GUI_DISABLED
