/**************************************************************************/
/*  text_editor.cpp                                                       */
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

#include "text_editor.h"

#include "core/io/data_table_schema.h"
#include "core/io/text_data_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "editor/script/data_table_schema_lookup.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/data_edit.h"
#include "scene/scene_string_names.h"

void TextEditor::_validate_markdown() {
	// A Markdown file (module markdown, #617) is no data file, so it has no DataEdit: its own validate() is called by class
	// name, so the editor builds without the module. It checks a copy of the text, so typing does not change the open resource.
	CodeEdit *te = code_editor->get_text_editor();
	for (int line : markdown_issue_lines) {
		if (line >= 0 && line < te->get_line_count()) {
			te->set_line_background_color(line, Color(0, 0, 0, 0));
		}
	}
	markdown_issue_lines.clear();
	if (edited_res.is_null() || !edited_res->is_class("Markdown")) {
		return;
	}
	code_editor->set_error("");

	const String text = te->get_text();
	const int64_t mib = 1024 * 1024;
	if (text.length() > int64_t(EDITOR_GET("text_editor/data_files/live_parse_max_size_mb")) * mib) {
		return;
	}
	const Ref<TextFile> checker = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("Markdown")));
	if (checker.is_null()) {
		return;
	}
	checker->set_file_path(edited_res->get_path()); // Resolves relative links.
	checker->set_text(text);
	const Ref<DataTableValidation> validation = checker->call("validate");
	if (validation.is_null() || validation->is_valid()) {
		return;
	}
	const int count = validation->get_issue_count();
	HashSet<int> marked;
	const Color mark_color = EDITOR_GET("text_editor/theme/highlighting/mark_color");
	for (int i = 0; i < count; i++) {
		const int line = validation->get_issue_line(i) - 1;
		if (line >= 0 && line < te->get_line_count() && !marked.has(line)) {
			marked.insert(line);
			markdown_issue_lines.push_back(line);
			te->set_line_background_color(line, mark_color);
		}
	}
	markdown_issue_lines.sort();
	const int first_line = validation->get_issue_line(0);
	const String first = first_line > 0 ? vformat(TTR("Line %d: %s"), first_line, validation->get_issue_message(0)) : validation->get_issue_message(0);
	const String error = count == 1 ? first : vformat(TTR("%s issues. %s"), count >= DataEdit::MAX_ISSUES ? itos(count) + "+" : itos(count), first);
	code_editor->set_error(error.replace("[", "[lb]"));
	code_editor->set_error_pos(markdown_issue_lines.is_empty() ? 0 : markdown_issue_lines[0], 0);
}

void TextEditor::_validate_script() {
	TextEditorBase::_validate_script();

	if (data_edit == nullptr) {
		_validate_markdown();
		return;
	}

	// Live errors of data files (JSON, INI, CSV, XML, TOML, YAML): the parse error, or the issues of the
	// DataTableSchema whose `file_patterns` match the file (project setting `filesystem/data_tables/schema_files`).

	code_editor->set_error("");

	const String text = data_edit->get_text();
	const int64_t mib = 1024 * 1024;
	data_edit->set_max_check_size(MIN(int64_t(EDITOR_GET("text_editor/data_files/live_parse_max_size_mb")) * mib, int64_t(INT32_MAX)));
	const bool use_schema = text.utf8().length() <= int64_t(EDITOR_GET("text_editor/data_files/schema_validation_max_size_mb")) * mib;
	data_edit->set_schema(use_schema ? EditorDataTableSchemaLookup::find_schema(edited_res->get_path()) : Ref<DataTableSchema>());
	data_edit->check();
	if (data_edit->get_check_state() != DataEdit::CHECK_STATE_INVALID) {
		return;
	}

	String error = data_edit->get_error_message();
	const Ref<DataTableValidation> validation = data_edit->get_validation();
	if (validation.is_valid()) {
		const int count = validation->get_issue_count();
		if (count > 1) {
			error = vformat(TTR("%s issues. %s"), count >= DataEdit::MAX_ISSUES ? itos(count) + "+" : itos(count), error);
		}
	}
	const PackedInt32Array issue_lines = data_edit->get_issue_lines();
	code_editor->set_error(error.replace("[", "[lb]"));
	code_editor->set_error_pos(issue_lines.is_empty() ? 0 : issue_lines[0] - 1, MAX(data_edit->get_error_column() - 1, 0));
}

void TextEditor::_caret_changed() {
	// A click on the status goes to the error position; moving it to the next issue below the caret lets
	// repeated clicks cycle through all marked lines.
	if (data_edit == nullptr) {
		return;
	}
	const PackedInt32Array issue_lines = data_edit->get_issue_lines(); // 1-based.
	if (issue_lines.size() < 2) {
		return;
	}
	const int caret_line = code_editor->get_text_editor()->get_caret_line();
	int next = issue_lines[0] - 1;
	for (int issue_line : issue_lines) {
		const int line = issue_line - 1;
		if (line > caret_line) {
			next = line;
			break;
		}
	}
	code_editor->set_error_pos(next, 0);
}

void TextEditor::apply_code() {
	Ref<TextFile> text_file = edited_res;
	if (text_file.is_valid()) {
		text_file->set_text(code_editor->get_text_editor()->get_text());
	}

	code_editor->get_text_editor()->get_syntax_highlighter()->update_cache();
}

bool TextEditor::_requires_space_indent() const {
	// YAML forbids tabs in indentation, so these files always indent with spaces, whatever the indent type
	// setting is (also when "Convert Indent on Save" runs).
	if (edited_res.is_null()) {
		return false;
	}
	const String extension = edited_res->get_path().get_extension().to_lower();
	return extension == "yaml" || extension == "yml" || edited_res->is_class("YAML");
}

void TextEditor::_apply_space_indent() {
	if (_requires_space_indent()) {
		code_editor->set_indent_using_spaces(true);
	}
}

void TextEditor::set_edited_resource(const Ref<Resource> &p_res) {
	if (data_edit) {
		// The target first: the highlighter of the script editor replaces the one of the DataEdit afterwards.
		data_edit->set_target(p_res);
	}
	TextEditorBase::set_edited_resource(p_res);
	_apply_space_indent();
	// CodeTextEditor applies the indent type setting again on each theme change: apply the override after it.
	const Callable apply = callable_mp(this, &TextEditor::_apply_space_indent);
	if (!code_editor->is_connected(SceneStringName(theme_changed), apply)) {
		code_editor->connect(SceneStringName(theme_changed), apply, CONNECT_DEFERRED);
	}
}

void TextEditor::_update_mark_color() {
	if (data_edit) {
		data_edit->add_theme_color_override("mark_color", EDITOR_GET("text_editor/theme/highlighting/mark_color"));
	}
}

void TextEditor::update_settings() {
	TextEditorBase::update_settings();
	_update_mark_color();
	_apply_space_indent();
}

void TextEditor::convert_indent() {
	_apply_space_indent();
	TextEditorBase::convert_indent();
}

ScriptEditorBase *TextEditor::create_editor(const Ref<Resource> &p_resource) {
	if (Object::cast_to<TextFile>(*p_resource)) {
		DataTable::Format format;
		return memnew(TextEditor(DataEdit::get_format_of_target(p_resource, format)));
	}
	return nullptr;
}

void TextEditor::register_editor() {
	ScriptEditor::register_create_script_editor_function(create_editor);
}

TextEditor::TextEditor(bool p_data_file) :
		TextEditorBase(p_data_file ? memnew(DataEdit) : nullptr) {
	add_child(code_editor);
	code_editor->get_text_editor()->connect("caret_changed", callable_mp(this, &TextEditor::_caret_changed));
	data_edit = Object::cast_to<DataEdit>(code_editor->get_text_editor());
	if (data_edit) {
		// The check runs in _validate_script() after the idle time of the code editor, not on a timer of its own.
		data_edit->set_check_delay(0);
		_update_mark_color();
	}
}
