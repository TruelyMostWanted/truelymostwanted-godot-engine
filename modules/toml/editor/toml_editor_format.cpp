/**************************************************************************/
/*  toml_editor_format.cpp                                                */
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

#include "toml_editor_format.h"

#include "../toml_text.h"

#include "editor/data/data_text_edit.h"

// The names of a header line (`[a."b c"]`, `[[unit]]`) and whether it is an array of tables; false for another line.
static bool _toml_tree_header(const String &p_line, PackedStringArray &r_names, bool &r_array) {
	String line = p_line.strip_edges();
	if (!line.begins_with("[")) {
		return false;
	}
	r_array = line.begins_with("[[");
	line = line.substr(r_array ? 2 : 1);
	r_names.clear();
	String name;
	char32_t quote = 0;
	for (int i = 0; i < line.length(); i++) {
		const char32_t c = line[i];
		if (quote != 0) {
			if (c == quote) {
				quote = 0;
			} else {
				name += c;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '.' || c == ']') {
			r_names.push_back(name.strip_edges());
			name = String();
			if (c == ']') {
				return true;
			}
		} else {
			name += c;
		}
	}
	return false;
}

bool TOMLEditorFormat::find_table_lines(const String &p_text, const PackedStringArray &p_path, int &r_from, int &r_to) {
	// The header of p_path: `[a.b]` for tables, the n-th `[[a]]` for item n of an array of tables (the last segment).
	PackedStringArray names = p_path;
	int item = -1;
	if (!p_path.is_empty() && p_path[p_path.size() - 1].is_valid_int()) {
		item = p_path[p_path.size() - 1].to_int();
		names.resize(p_path.size() - 1);
	}
	for (const String &name : names) {
		if (name.is_valid_int()) {
			return false; // A table inside an item: not located.
		}
	}
	const Vector<String> lines = p_text.split("\n");
	r_from = names.is_empty() && item < 0 ? 0 : -1;
	r_to = lines.size() - 1;
	int count = 0;
	for (int i = 0; i < lines.size(); i++) {
		PackedStringArray header;
		bool array = false;
		if (!_toml_tree_header(lines[i], header, array)) {
			continue;
		}
		if (r_from >= 0) {
			r_to = i - 1; // The next header ends the table.
			break;
		}
		if (header == names && array == (item >= 0) && (item < 0 || count++ == item)) {
			r_from = i + 1;
		}
	}
	return r_from >= 0;
}

PackedStringArray TOMLEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("toml");
	return endings;
}

Ref<DataResult> TOMLEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<DataResult> TOMLEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Variant TOMLEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options);
}

// The whole file as a tree: TOMLDeserializer gives a file with one `[[items]]` list as that list, without its name.
Ref<DataResult> TOMLEditorFormat::read_tree(const String &p_text) {
	Dictionary top;
	String message;
	int line = 0;
	int column = 0;
	const Error err = TOMLText::parse(p_text, top, message, line, column);
	return err == OK ? DataResult::create(top, OK) : DataResult::create(Variant(), err, message, line, column);
}

Variant TOMLEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::get_tree_from_text(get_format_name(), p_text, p_options);
}

Ref<DataResult> TOMLEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::check_text(get_format_name(), p_text, p_options);
}

Ref<Resource> TOMLEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

// The writer gives every table its header. A header that the user did not write and that only opens a table for its sub-tables
// (`[stats]` above `[stats.knight]`) goes again.
static String _drop_new_empty_headers(const String &p_old, const String &p_new) {
	HashSet<String> old_headers;
	for (const String &line : p_old.split("\n")) {
		PackedStringArray names;
		bool array = false;
		if (_toml_tree_header(line, names, array)) {
			old_headers.insert(String("\n").join(names));
		}
	}
	const Vector<String> lines = p_new.split("\n");
	PackedStringArray kept;
	for (int i = 0; i < lines.size(); i++) {
		PackedStringArray names;
		bool array = false;
		if (_toml_tree_header(lines[i], names, array) && !array && !old_headers.has(String("\n").join(names))) {
			int next = i + 1;
			while (next < lines.size() && (lines[next].strip_edges().is_empty() || lines[next].strip_edges().begins_with("#"))) {
				next++;
			}
			PackedStringArray below;
			bool below_array = false;
			if (next < lines.size() && _toml_tree_header(lines[next], below, below_array) && below.size() > names.size() && below.slice(0, names.size()) == names) {
				if (!kept.is_empty() && kept[kept.size() - 1].is_empty() && i + 1 < lines.size() && lines[i + 1].is_empty()) {
					i++; // One blank line stays where the header was between two.
				}
				continue;
			}
		}
		kept.push_back(lines[i]);
	}
	return String("\n").join(kept);
}

// A new value of a key put into its place in the text.
static bool _toml_patch_value(const String &p_text, const DataTextEdit::Edit &p_edit, const Ref<Resource> &p_options, String &r_text) {
	const Variant tree = DataTextEdit::get_shared_tree("TOML", p_text, p_options);
	Variant expected = tree.get_type() == Variant::NIL ? tree : tree.duplicate(true);
	if (expected.get_type() == Variant::NIL || DataTextEdit::apply(expected, p_edit) != OK) {
		return false;
	}
	Dictionary single;
	single["v"] = p_edit.value;
	const Ref<DataResult> encoded = DataTextEdit::write_text("TOML", single, p_options);
	PackedStringArray parent = p_edit.path;
	parent.resize(parent.size() - 1);
	Vector<Vector2i> spans;
	int from = 0;
	int to = -1;
	if (!TOMLEditorFormat::find_table_lines(p_text, parent, from, to)) {
		from = 0;
		to = -1;
	}
	DataTextEdit::find_key_value_spans(p_text, p_edit.path[p_edit.path.size() - 1], true, from, to, spans);
	String value_text;
	if (encoded.is_valid() && encoded->is_ok()) {
		value_text = String(encoded->get_value()).strip_edges().trim_prefix("v").strip_edges().trim_prefix("=").strip_edges();
	}
	return !value_text.is_empty() && DataTextEdit::patch_value("TOML", p_text, spans, value_text, expected, p_options, r_text);
}

Ref<DataResult> TOMLEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	// A new value of a key is put into its place in the text; the other edits write the text again from the edited tree.
	if (DataTextEdit::parse(p_edit, edit) && edit.action == ACTION_SET_VALUE && !edit.path.is_empty() && edit.value.get_type() != Variant::NIL) {
		String text;
		if (_toml_patch_value(p_text, edit, p_options, text)) {
			r_patch.text = text;
			return DataResult::create(text, OK);
		}
	}
	const Ref<DataResult> result = DataTextEdit::rewrite_keeping(get_format_name(), p_text, { p_edit }, p_options, DataTextEdit::COMMENTS_HASH, false);
	if (!result->is_ok()) {
		return result;
	}
	const String text = result->get_value();
	const String shorter = _drop_new_empty_headers(p_text, text);
	if (shorter != text && get_shared_tree(text, p_options) == get_shared_tree(shorter, p_options)) {
		r_patch.text = shorter;
		return DataResult::create(shorter, OK, String(), 0, 0, String(), result->get_warnings());
	}
	r_patch.text = text;
	return result;
}

// New values only: each record (`[[items]]`, `[items.sword]`) is a text of its own, so not every value reads the whole file.
bool TOMLEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	const Variant tree = get_shared_tree(p_text, p_options);
	LocalVector<Vector2i> groups;
	if (tree.get_type() == Variant::NIL || p_text.length() > DataTextEdit::MAX_PATCH_SIZE || !DataTextEdit::group_by_record(p_container, p_edits, groups)) {
		return false;
	}
	const int depth = p_container.size();
	Vector<String> lines = p_text.split("\n");
	HashMap<String, Vector2i> records; // Index or key -> its lines, with the header.
	String open;
	int count = 0;
	for (int i = 0; i < lines.size(); i++) {
		PackedStringArray header;
		bool array = false;
		if (!_toml_tree_header(lines[i], header, array)) {
			continue;
		}
		if (Vector2i *range = records.getptr(open)) {
			range->y = MIN(range->y, i - 1); // The next header ends the record.
		}
		open = String();
		if (array && header == p_container) {
			open = itos(count++);
		} else if (!array && header.size() == depth + 1 && header.slice(0, depth) == p_container) {
			open = header[depth];
		}
		if (!open.is_empty()) {
			records[open] = Vector2i(i, lines.size() - 1);
		}
	}
	Variant expected = tree.duplicate(true);
	for (const Vector2i &group : groups) {
		const Vector2i *range = records.getptr(PackedStringArray(p_edits[group.x]["path"])[depth]);
		if (!range) {
			return false;
		}
		String record = String("\n").join(lines.slice(range->x, range->y + 1));
		for (int e = group.x; e <= group.y; e++) {
			DataTextEdit::Edit edit;
			if (!DataTextEdit::parse(p_edits[e], edit) || edit.action != ACTION_SET_VALUE || edit.value.get_type() == Variant::NIL || DataTextEdit::apply(expected, edit) != OK) {
				return false;
			}
			if (count > 0) {
				edit.path.set(depth, "0"); // The only item of the list that the record is now.
			}
			String text;
			if (!_toml_patch_value(record, edit, p_options, text)) {
				return false;
			}
			record = text;
		}
		const Vector<String> changed = record.split("\n");
		if (changed.size() != range->y - range->x + 1) {
			return false;
		}
		for (int i = 0; i < changed.size(); i++) {
			lines.write[range->x + i] = changed[i];
		}
	}
	r_text = String("\n").join(lines);
	return get_shared_tree(r_text, p_options) == expected;
}
