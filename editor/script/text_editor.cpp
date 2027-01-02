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

#include "core/io/file_access.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_lock_bar.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"

// At most this many issues are given by Markdown.validate().
static constexpr int MAX_MARKDOWN_ISSUES = 200;

void TextEditor::_clear_marks() {
	// A mark moves with its line when lines above it are typed or removed, so it is found by its color.
	CodeEdit *te = code_editor->get_text_editor();
	for (int i = 0; marked_color.a > 0 && i < te->get_line_count(); i++) {
		if (te->get_line_background_color(i) == marked_color) {
			te->set_line_background_color(i, Color(0, 0, 0, 0));
		}
	}
	marked_color = Color(0, 0, 0, 0);
}

void TextEditor::_mark_line(int p_line) {
	if (marked_color.a <= 0) {
		marked_color = EDITOR_GET("text_editor/theme/highlighting/mark_color");
	}
	code_editor->get_text_editor()->set_line_background_color(p_line, marked_color);
}

void TextEditor::_validate_markdown() {
	// A Markdown file (module markdown, #617) is no data file: its own validate() is called by class name, so the editor
	// builds without the module. It checks a copy of the text, so typing does not change the open resource.
	CodeEdit *te = code_editor->get_text_editor();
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
	const TypedArray<Dictionary> issues = checker->call("validate");
	if (issues.is_empty()) {
		return;
	}
	const int count = issues.size();
	HashSet<int> marked;
	int top_line = -1; // 0-based.
	for (const Dictionary issue : issues) {
		const int line = int(issue.get("line", 0)) - 1;
		if (line >= 0 && line < te->get_line_count() && !marked.has(line)) {
			marked.insert(line);
			top_line = top_line < 0 ? line : MIN(top_line, line);
			_mark_line(line);
		}
	}
	const Dictionary first_issue = issues[0];
	const int first_line = first_issue.get("line", 0);
	const String message = first_issue.get("message", String());
	const String first = first_line > 0 ? vformat(TTR("Line %d: %s"), first_line, message) : message;
	const String error = count == 1 ? first : vformat(TTR("%s issues. %s"), count >= MAX_MARKDOWN_ISSUES ? itos(count) + "+" : itos(count), first);
	code_editor->set_error(error.replace("[", "[lb]"));
	code_editor->set_error_pos(MAX(top_line, 0), 0);
}

void TextEditor::_text_typed() {
	// TextEdit emits `text_changed` deferred, so a reload from the document arrives here after `reloading` is reset.
	// Only a text that differs from the document is typed text; a locked (Edit Mode) text is never typed.
	if (document.is_valid() && !reloading && document->get_mode() != EditorDataDocument::MODE_EDIT) {
		commit_pending = code_editor->get_text_editor()->get_text() != document->get_text();
	}
}

void TextEditor::_commit_pending() {
	if (document.is_null() || !commit_pending) {
		return;
	}
	commit_pending = false;
	CodeEdit *te = code_editor->get_text_editor();
	if (!te->is_editable()) {
		return; // Edit Mode: the docks own the text; the locked Script tab never writes its (possibly older) copy back.
	}
	if (document->commit_text(te->get_text())) {
		te->clear_undo_history(); // Ctrl+Z is the undo of the document, one step per typing pause.
	}
	emit_signal(SNAME("name_changed")); // The tab title shows (*).
}

void TextEditor::_document_mode_changed(int p_mode) {
	CodeEdit *te = code_editor->get_text_editor();
	const bool edit = p_mode == EditorDataDocument::MODE_EDIT;
	te->set_editable(!edit);
	code_editor->set_modulate(edit ? Color(1, 1, 1, 0.6) : Color(1, 1, 1)); // The locked text is dimmed (mock-up).
	if (!edit) {
		_document_text_changed(); // The text followed the dock edits.
	}
	emit_signal(SNAME("name_changed")); // The tab says "(locked)".
}

void TextEditor::_show_edited_text() {
	// Outside the tree the code font is not known: every line would be laid out now and again when it is.
	text_pending = !is_inside_tree();
	if (!text_pending) {
		TextEditorBase::_show_edited_text();
	}
}

void TextEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY && text_pending) {
		_show_edited_text(); // The text control is in the tree and has its font.
	}
}

// Replaces only the lines that differ from p_text: setting the whole text lays every line out again and drops the folds. The caret
// and the scroll position stay. False when the text is the same.
bool TextEditor::_show_changed_lines(const String &p_text) {
	CodeEdit *te = code_editor->get_text_editor();
	const String text = p_text.remove_char('\r'); // As TextEdit does.
	const int old_count = te->get_line_count();
	const int length = text.length();
	const char32_t *chars = text.ptr();
	// The equal lines at the start; `from` is the start of the first line that differs.
	int head = 0;
	int from = 0;
	while (head < old_count && from <= length) {
		const String line = te->get_line(head);
		const int end = from + line.length();
		if (end > length || (end < length && chars[end] != '\n') || (!line.is_empty() && memcmp(line.ptr(), chars + from, line.length() * sizeof(char32_t)) != 0)) {
			break;
		}
		head++;
		from = end + 1;
	}
	if (head == old_count && from == length + 1) {
		return false;
	}
	// The equal lines at the end; `to` is the end of the last line that differs.
	int tail = 0;
	int to = length;
	while (head + tail < old_count && to >= from) {
		const String line = te->get_line(old_count - 1 - tail);
		const int start = to - line.length();
		if (start < from || (start > 0 && chars[start - 1] != '\n') || (!line.is_empty() && memcmp(line.ptr(), chars + start, line.length() * sizeof(char32_t)) != 0)) {
			break;
		}
		tail++;
		to = start - 1;
	}
	if (head + tail == 0) {
		TextEditorBase::reload_text(); // Nothing stays.
		return true;
	}

	const int caret_line = te->get_caret_line();
	const int caret_column = te->get_caret_column();
	const int h_scroll = te->get_h_scroll();
	const double v_scroll = te->get_v_scroll();
	const int last = old_count - 1 - tail; // The last old line that differs.
	const bool adds = to >= from;
	const String lines = adds ? text.substr(from, to - from) : String();
	te->begin_complex_operation();
	if (last >= head && adds) {
		te->remove_text(head, 0, last, te->get_line(last).length());
		te->insert_text(lines, head, 0);
	} else if (last >= head && head > 0) {
		te->remove_text(head - 1, te->get_line(head - 1).length(), last, te->get_line(last).length());
	} else if (last >= head) {
		te->remove_text(0, 0, last + 1, 0);
	} else if (head > 0) {
		te->insert_text("\n" + lines, head - 1, te->get_line(head - 1).length());
	} else {
		te->insert_text(lines + "\n", 0, 0, true);
	}
	te->end_complex_operation();
	if (caret_line >= head && caret_line <= last) {
		// The caret was in the lines that changed: it keeps its place.
		te->set_caret_line(MIN(caret_line, te->get_line_count() - 1), false);
		te->set_caret_column(caret_column, false);
	}
	te->set_h_scroll(h_scroll);
	te->set_v_scroll(v_scroll);

	te->clear_undo_history(); // The undo is the one of the document.
	te->tag_saved_version();
	_saved_update();
	code_editor->update_line_and_column();
	if (editor_enabled) {
		_validate_script();
	}
	return true;
}

// The docks push the text of their edits here (EditorDataDocument::push_text()).
void TextEditor::reload_text() {
	if (document.is_null() || text_pending) {
		TextEditorBase::reload_text();
		return;
	}
	_document_text_changed();
}

void TextEditor::_document_text_changed() {
	if (text_pending) {
		return;
	}
	reloading = true;
	if (_show_changed_lines(document->get_text())) {
		commit_pending = false;
		emit_signal(SNAME("name_changed"));
	}
	reloading = false;
}

void TextEditor::_document_unsaved_changed() {
	emit_signal(SNAME("name_changed")); // The tab title shows or drops (*).
}

void TextEditor::_document_saved() {
	// Saved outside this tab (Save All, Ctrl+S in a dock): the time on disk is this tab's own, not a change from outside.
	// A stale time would reload the file on the next focus and end the undo history.
	if (!edited_file_data.path.is_empty()) {
		edited_file_data.last_modified_time = FileAccess::get_modified_time(edited_file_data.path);
	}
	emit_signal(SNAME("name_changed")); // The tab title drops (*).
}

bool TextEditor::is_locked() const {
	return document.is_valid() && document->get_mode() == EditorDataDocument::MODE_EDIT;
}

bool TextEditor::is_unsaved() {
	if (document.is_null()) {
		return TextEditorBase::is_unsaved();
	}
	return commit_pending || document->is_unsaved() || edited_res->get_path().is_empty();
}

void TextEditor::tag_saved_version() {
	if (document.is_valid() && !EditorDataDocument::is_written(edited_res, edited_res->get_path())) {
		EditorDataDocument::show_save_error(edited_res->get_path());
		return; // `(*)` stays until the file is written.
	}
	TextEditorBase::tag_saved_version();
	if (document.is_valid()) {
		document->mark_saved();
	}
}

void TextEditor::_text_edit_gui_input(const Ref<InputEvent> &p_ev) {
	// One undo history for the Script tab and the docks: Ctrl+Z and Ctrl+Y act on the document wherever the focus is.
	const Ref<InputEventKey> key = p_ev;
	if (document.is_valid() && key.is_valid() && key->is_pressed()) {
		if (key->is_action("ui_undo", true) || key->is_action("ui_redo", true)) {
			const bool redo = key->is_action("ui_redo", true);
			_commit_pending();
			(void)(redo ? document->redo() : document->undo());
			accept_event();
			get_viewport()->set_input_as_handled();
			return;
		}
	}
	TextEditorBase::_text_edit_gui_input(p_ev);
}

bool TextEditor::_edit_option(int p_op) {
	if (document.is_valid() && (p_op == EDIT_UNDO || p_op == EDIT_REDO)) {
		_commit_pending();
		(void)(p_op == EDIT_REDO ? document->redo() : document->undo());
		return true;
	}
	return TextEditorBase::_edit_option(p_op);
}

void TextEditor::_validate_script() {
	// The typed text becomes the text of the document before the check parses it (the check parses into the file).
	_commit_pending();
	TextEditorBase::_validate_script();

	if (opening) {
		code_editor->validate_script(); // After the idle time: the check of a large file must not hold back its text.
		return;
	}
	// Selecting the tab asks for a check each time: the same text gives the same marks.
	const String text = code_editor->get_text_editor()->get_text();
	const uint64_t text_id = (uint64_t(text.length() + 1) << 32) | text.hash();
	if (text_id == checked_text && edited_res.is_valid() && !edited_res->is_class("Markdown")) { // Markdown also checks the files it links to.
		return;
	}
	checked_text = text_id;
	_clear_marks();
	if (edited_res.is_null()) {
		return;
	}
	if (edited_res->is_class("Markdown")) {
		code_editor->set_error("");
		_validate_markdown();
	} else {
		_validate_data();
	}
}

void TextEditor::_validate_data() {
	// Live errors of the data files: the format names the line of the first error (EditorDataFormat.check_text()).
	const Ref<EditorDataFormat> format = EditorDataDocument::get_format_of(edited_res);
	if (json_edit == nullptr && format.is_null()) {
		return;
	}
	code_editor->set_error("");

	CodeEdit *te = code_editor->get_text_editor();
	const int64_t max_size = MIN(int64_t(EDITOR_GET("text_editor/data_files/live_parse_max_size_mb")) * 1024 * 1024, int64_t(INT32_MAX));
	Ref<DataResult> result;
	if (json_edit) {
		json_edit->set("max_check_size", max_size);
		json_edit->call("check");
		result = json_edit->call("get_result");
	} else {
		const String text = te->get_text();
		if (text.strip_edges().is_empty() || text.utf8().length() > max_size) {
			return;
		}
		result = format->check_text(text, format->create_file_options(EditorDataDocument::get_path_of(edited_res.ptr())));
	}
	if (result.is_null() || result->is_ok() || result->get_error() == ERR_UNAVAILABLE) {
		return;
	}
	const int line = result->get_error_line(); // 1-based, 0 = unknown.
	if (json_edit == nullptr && line > 0 && line <= te->get_line_count()) {
		_mark_line(line - 1);
	}
	const String error = line > 0 ? vformat(TTR("Line %d: %s"), line, result->get_error_message()) : result->get_error_message();
	code_editor->set_error(error.replace("[", "[lb]"));
	code_editor->set_error_pos(MAX(line - 1, 0), MAX(result->get_error_column() - 1, 0));
}

void TextEditor::apply_code() {
	_commit_pending();
	if (document.is_null() && EditorDataDocument::is_text_resource(edited_res.ptr())) {
		EditorDataDocument::set_text_of(edited_res, code_editor->get_text_editor()->get_text());
	}

	code_editor->get_text_editor()->get_syntax_highlighter()->update_cache();
}

bool TextEditor::_requires_space_indent() const {
	// YAML and TOON forbid tabs in indentation, so these files always indent with spaces, whatever the indent type
	// setting is (also when "Convert Indent on Save" runs).
	if (edited_res.is_null()) {
		return false;
	}
	const String extension = edited_res->get_path().get_extension().to_lower();
	return extension == "yaml" || extension == "yml" || edited_res->is_class("YAML") ||
			extension == "toon" || edited_res->is_class("TOON");
}

void TextEditor::_apply_space_indent() {
	if (_requires_space_indent()) {
		code_editor->set_indent_using_spaces(true);
	}
}

void TextEditor::set_edited_resource(const Ref<Resource> &p_res) {
	TextEditorBase::set_edited_resource(p_res);
	_apply_space_indent();
	document = EditorDataDocument::get_for(p_res);
	lock_bar->set_document(document);
	if (document.is_valid()) {
		document->connect(SNAME("mode_changed"), callable_mp(this, &TextEditor::_document_mode_changed));
		document->connect(SNAME("text_changed"), callable_mp(this, &TextEditor::_document_text_changed));
		document->connect(SNAME("flush_requested"), callable_mp(this, &TextEditor::_commit_pending));
		document->connect(SNAME("saved"), callable_mp(this, &TextEditor::_document_saved));
		document->connect(SNAME("unsaved_changed"), callable_mp(this, &TextEditor::_document_unsaved_changed));
		_document_mode_changed(document->get_mode());
	}
	// CodeTextEditor applies the indent type setting again on each theme change: apply the override after it.
	const Callable apply = callable_mp(this, &TextEditor::_apply_space_indent);
	if (!code_editor->is_connected(SceneStringName(theme_changed), apply)) {
		code_editor->connect(SceneStringName(theme_changed), apply, CONNECT_DEFERRED);
	}
}

void TextEditor::_update_mark_color() {
	if (json_edit) {
		json_edit->add_theme_color_override("mark_color", EDITOR_GET("text_editor/theme/highlighting/mark_color"));
	}
}

void TextEditor::enable_editor() {
	opening = true;
	TextEditorBase::enable_editor();
	opening = false;
}

void TextEditor::update_settings() {
	TextEditorBase::update_settings();
	checked_text = 0; // The size limit of the check and the color of the marks are settings.
	_update_mark_color();
	_apply_space_indent();
}

void TextEditor::convert_indent() {
	_apply_space_indent();
	TextEditorBase::convert_indent();
}

ScriptEditorBase *TextEditor::create_editor(const Ref<Resource> &p_resource) {
	if (EditorDataDocument::is_text_resource(p_resource.ptr())) {
		return memnew(TextEditor(p_resource->is_class("JSON")));
	}
	return nullptr;
}

void TextEditor::register_editor() {
	ScriptEditor::register_create_script_editor_function(create_editor);
}

CodeEdit *TextEditor::_create_text_edit(bool p_json) {
	// By class name: the json module can be turned off.
	return p_json && ClassDB::can_instantiate("JSONEdit") ? Object::cast_to<CodeEdit>(ClassDB::instantiate("JSONEdit")) : nullptr;
}

TextEditor::TextEditor(bool p_json) :
		TextEditorBase(_create_text_edit(p_json)) {
	lock_bar = memnew(FileDataLockBar);
	add_child(lock_bar);
	add_child(code_editor);
	code_editor->get_text_editor()->connect(SceneStringName(text_changed), callable_mp(this, &TextEditor::_text_typed));
	if (code_editor->get_text_editor()->is_class("JSONEdit")) {
		json_edit = code_editor->get_text_editor();
		// The check runs in _validate_script() after the idle time of the code editor, not on the timer of the JSONEdit.
		json_edit->set("check_delay", 3600.0);
		_update_mark_color();
	}
}
