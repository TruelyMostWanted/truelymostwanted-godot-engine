/**************************************************************************/
/*  yaml_editor_format.cpp                                                */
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

#include "yaml_editor_format.h"

#include "../yaml_text.h"

#include "editor/data/data_text_edit.h"

// The column of the key of a line (after `- ` list marks) and its name; false for a blank or comment line.
static bool _yaml_tree_line_key(const String &p_line, int &r_indent, int &r_column, bool &r_item, String &r_key) {
	r_indent = 0;
	while (r_indent < p_line.length() && p_line[r_indent] == ' ') {
		r_indent++;
	}
	if (r_indent >= p_line.length() || p_line[r_indent] == '#' || p_line[r_indent] == '\r') {
		return false;
	}
	r_column = r_indent;
	r_item = false;
	while (r_column < p_line.length() && p_line[r_column] == '-' && (r_column + 1 == p_line.length() || p_line[r_column + 1] == ' ' || p_line[r_column + 1] == '\r')) {
		r_item = true;
		r_column++;
		while (r_column < p_line.length() && p_line[r_column] == ' ') {
			r_column++;
		}
	}
	r_key = String();
	const String rest = p_line.substr(r_column);
	if (!rest.is_empty() && (rest[0] == '"' || rest[0] == '\'')) {
		const int close = rest.find_char(rest[0], 1);
		if (close > 0 && rest.substr(close + 1).strip_edges().begins_with(":")) {
			r_key = rest.substr(1, close - 1);
		}
		return true;
	}
	for (int i = 0; i < rest.length(); i++) {
		if (rest[i] == ':' && (i + 1 == rest.length() || rest[i + 1] == ' ' || rest[i + 1] == '\r')) {
			r_key = rest.substr(0, i).strip_edges();
			break;
		}
	}
	return true;
}

bool YAMLEditorFormat::find_block(const Vector<String> &p_lines, const PackedStringArray &p_path, int &r_from, int &r_to) {
	// The first document: after a leading `---`, up to the next `---` or `...`.
	r_from = 0;
	r_to = p_lines.size() - 1;
	bool content = false;
	for (int i = 0; i < p_lines.size(); i++) {
		const String line = p_lines[i].strip_edges(false, true);
		if (line == "---" || line.begins_with("--- ") || line == "...") {
			if (content) {
				r_to = i - 1;
				break;
			}
			r_from = i + 1;
		} else if (!line.is_empty() && !line.begins_with("#") && !line.begins_with("%")) {
			content = true;
		}
	}
	int indent = 0;
	int column = 0;
	bool item = false;
	String key;
	for (const String &segment : p_path) {
		// The entries of the block: the first line with content gives their column.
		int first = r_from;
		while (first <= r_to && !_yaml_tree_line_key(p_lines[first], indent, column, item, key)) {
			first++;
		}
		if (first > r_to) {
			return false;
		}
		const bool index = segment.is_valid_int();
		const int entry_column = index ? indent : column;
		int found = -1;
		int count = 0;
		for (int i = first; i <= r_to && found < 0; i++) {
			int line_indent = 0;
			if (!_yaml_tree_line_key(p_lines[i], line_indent, column, item, key)) {
				continue;
			}
			if (index && item && line_indent == entry_column) {
				found = count++ == segment.to_int() ? i : -1;
			} else if (!index && column == entry_column && key == segment) {
				found = i;
			}
		}
		if (found < 0) {
			return false;
		}
		// The block: deeper lines, and list items at the column of a key.
		_yaml_tree_line_key(p_lines[found], indent, column, item, key);
		const int block_column = index ? indent : column;
		int last = found;
		for (int i = found + 1; i <= r_to; i++) {
			int line_indent = 0;
			int line_column = 0;
			bool line_item = false;
			String line_key;
			if (!_yaml_tree_line_key(p_lines[i], line_indent, line_column, line_item, line_key)) {
				continue;
			}
			if (line_indent > block_column || (!index && line_item && line_indent == block_column)) {
				last = i;
			} else {
				break;
			}
		}
		r_from = index ? found : found + 1;
		r_to = last;
	}
	return true;
}

PackedStringArray YAMLEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("yaml");
	endings.push_back("yml");
	return endings;
}

Ref<DataResult> YAMLEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<DataResult> YAMLEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Variant YAMLEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options);
}

Variant YAMLEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::get_tree_from_text(get_format_name(), p_text, p_options);
}

Ref<DataResult> YAMLEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::check_text(get_format_name(), p_text, p_options);
}

int YAMLEditorFormat::get_document_count(const String &p_text) const {
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	return parsed.documents.size();
}

Ref<Resource> YAMLEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

Ref<DataResult> YAMLEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	// A new value of a key is put into its place in the text; the other edits write the text again from the edited tree.
	// A list item (an index as the last segment) is written again too. A file of several documents is never written again
	// (the other documents would be lost): its value edits are patched, any other edit is refused.
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	if (DataTextEdit::parse(p_edit, edit) && edit.action == ACTION_SET_VALUE && !edit.path.is_empty() && !edit.path[edit.path.size() - 1].is_valid_int()) {
		const Variant tree = get_tree_from_text(p_text, p_options);
		Variant expected = tree.get_type() == Variant::NIL ? tree : tree.duplicate(true);
		if (expected.get_type() != Variant::NIL && parsed.error == OK && DataTextEdit::apply(expected, edit) == OK) {
			// The value as YAML on one line: a scalar, a short list in flow style `[a, b]`.
			YAMLText::EmitOptions options;
			options.flow = edit.value.get_type() == Variant::ARRAY || edit.value.get_type() == Variant::DICTIONARY;
			String value_text;
			String error;
			PackedStringArray parent = edit.path;
			parent.resize(parent.size() - 1);
			Vector<Vector2i> spans;
			int from = 0;
			int to = -1;
			if (YAMLText::emit_document(edit.value, options, value_text, error) == OK && find_block(p_text.split("\n"), parent, from, to)) {
				DataTextEdit::find_key_value_spans(p_text, edit.path[edit.path.size() - 1], false, from, to, spans);
			}
			String text;
			if (DataTextEdit::patch_value(get_format_name(), p_text, spans, value_text.trim_suffix("\n"), expected, p_options, text)) {
				r_patch.text = text;
				return DataResult::create(text, OK);
			}
		}
	}
	if (parsed.error == OK && parsed.documents.size() > 1) {
		return DataResult::create(Variant(), ERR_UNAVAILABLE, "This edit would write the file again and lose its other documents. Edit it in the script editor.");
	}
	const Ref<DataResult> result = DataTextEdit::rewrite_keeping(get_format_name(), p_text, p_edit, p_options, DataTextEdit::COMMENTS_HASH, true);
	if (result->is_ok()) {
		r_patch.text = result->get_value();
	}
	return result;
}
