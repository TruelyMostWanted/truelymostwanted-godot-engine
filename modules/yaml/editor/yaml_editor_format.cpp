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

#include "core/templates/hash_map.h"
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
	if (!p_text.contains("---") && !p_text.contains("...")) {
		return 1; // Only these lines end a document.
	}
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	return parsed.documents.size();
}

Ref<Resource> YAMLEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

// One `key: value` of block lines, or a key with the block below it: its value. The `- ` of a list item is ignored.
static bool _read_single_entry(const PackedStringArray &p_lines, String &r_key, Variant &r_value) {
	PackedStringArray lines = p_lines;
	int start = 0;
	while (start < lines[0].length() && (lines[0][start] == ' ' || (lines[0][start] == '-' && start + 1 < lines[0].length() && lines[0][start + 1] == ' '))) {
		start++;
	}
	lines.set(0, String(" ").repeat(start) + lines[0].substr(start));
	YAMLText::ParseResult parsed;
	YAMLText::parse(String("\n").join(lines) + "\n", parsed);
	if (parsed.error != OK || parsed.documents.size() != 1 || parsed.documents[0].get_type() != Variant::DICTIONARY || Dictionary(parsed.documents[0]).size() != 1) {
		return false;
	}
	const Dictionary entry = parsed.documents[0];
	r_key = entry.keys()[0];
	r_value = entry.values()[0];
	return r_value.get_type() == Variant::ARRAY || r_value.get_type() == Variant::DICTIONARY;
}

// The writer gives every list and mapping as a block. Those that the user wrote on one line (`tags: [a, b]`) get their line back:
// as it was when the value is the same, else with the new value.
static String _keep_flow_lines(const String &p_old, const String &p_new) {
	struct FlowLine {
		String key;
		Variant value;
		String line; // From the key on.
	};
	LocalVector<FlowLine> flows;
	HashMap<String, int> next_flow; // Key -> its first flow line that is not used yet.
	int indent = 0;
	int column = 0;
	bool item = false;
	String key;
	for (const String &line : p_old.split("\n")) {
		if ((!line.contains(": [") && !line.contains(": {")) || !_yaml_tree_line_key(line, indent, column, item, key)) {
			continue;
		}
		FlowLine flow;
		if (_read_single_entry(PackedStringArray({ line }), flow.key, flow.value)) {
			flow.line = line.substr(column);
			flows.push_back(flow);
		}
	}
	if (flows.is_empty()) {
		return p_new;
	}

	const Vector<String> lines = p_new.split("\n");
	PackedStringArray kept;
	for (int i = 0; i < lines.size(); i++) {
		if (!lines[i].strip_edges().ends_with(":") || !_yaml_tree_line_key(lines[i], indent, column, item, key)) {
			kept.push_back(lines[i]);
			continue;
		}
		const int key_column = column;
		PackedStringArray block = { lines[i] };
		int last = i;
		for (int j = i + 1; j < lines.size(); j++) {
			int line_indent = 0;
			int line_column = 0;
			bool line_item = false;
			String line_key;
			if (!_yaml_tree_line_key(lines[j], line_indent, line_column, line_item, line_key) || (line_indent <= key_column && !(line_item && line_indent == key_column))) {
				break;
			}
			block.push_back(lines[j]);
			last = j;
		}
		String block_key;
		Variant value;
		bool used = false;
		if (last > i && _read_single_entry(block, block_key, value)) {
			const int *first = next_flow.getptr(block_key);
			for (uint32_t f = first ? *first : 0; f < flows.size() && !used; f++) {
				if (flows[f].key != block_key || flows[f].value.get_type() != value.get_type()) {
					continue;
				}
				used = true;
				next_flow[block_key] = f + 1;
				String text = flows[f].line;
				if (flows[f].value != value) {
					YAMLText::EmitOptions options;
					options.flow = true;
					String value_text;
					String error;
					if (YAMLText::emit_document(value, options, value_text, error) != OK) {
						used = false;
						break;
					}
					text = lines[i].substr(key_column).strip_edges() + " " + value_text.trim_suffix("\n");
				}
				kept.push_back(lines[i].substr(0, key_column) + text);
				i = last;
			}
		}
		if (!used) {
			kept.push_back(lines[i]);
		}
	}
	return String("\n").join(kept);
}

// A new value of a key put into its place in the text.
static bool _patch_value(const String &p_text, const DataTextEdit::Edit &p_edit, const Ref<Resource> &p_options, String &r_text) {
	const Variant tree = DataTextEdit::get_shared_tree("YAML", p_text, p_options);
	Variant expected = tree.get_type() == Variant::NIL ? tree : tree.duplicate(true);
	if (expected.get_type() == Variant::NIL || DataTextEdit::apply(expected, p_edit) != OK) {
		return false;
	}
	// The value as YAML on one line: a scalar, a short list in flow style `[a, b]`.
	YAMLText::EmitOptions options;
	options.flow = p_edit.value.get_type() == Variant::ARRAY || p_edit.value.get_type() == Variant::DICTIONARY;
	String value_text;
	String error;
	PackedStringArray parent = p_edit.path;
	parent.resize(parent.size() - 1);
	Vector<Vector2i> spans;
	int from = 0;
	int to = -1;
	if (YAMLText::emit_document(p_edit.value, options, value_text, error) == OK && YAMLEditorFormat::find_block(p_text.split("\n"), parent, from, to)) {
		DataTextEdit::find_key_value_spans(p_text, p_edit.path[p_edit.path.size() - 1], false, from, to, spans);
	}
	return DataTextEdit::patch_value("YAML", p_text, spans, value_text.trim_suffix("\n"), expected, p_options, r_text);
}

// The text written again from the edited tree, with the comments and the lists on one line of the text before.
static Ref<DataResult> _yaml_rewrite(const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options) {
	const Ref<DataResult> result = DataTextEdit::rewrite_keeping("YAML", p_text, p_edits, p_options, DataTextEdit::COMMENTS_HASH, true);
	if (!result->is_ok()) {
		return result;
	}
	const String text = result->get_value();
	const String with_flow = _keep_flow_lines(p_text, text);
	if (with_flow != text && DataTextEdit::get_shared_tree("YAML", text, p_options) == DataTextEdit::get_shared_tree("YAML", with_flow, p_options)) {
		return DataResult::create(with_flow, OK, String(), 0, 0, String(), result->get_warnings());
	}
	return result;
}

Ref<DataResult> YAMLEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	// A new value of a key is put into its place in the text; the other edits write the text again from the edited tree.
	// A list item (an index as the last segment) is written again too. A file of several documents is never written again
	// (the other documents would be lost): its value edits are patched, any other edit is refused.
	if (DataTextEdit::parse(p_edit, edit) && edit.action == ACTION_SET_VALUE && !edit.path.is_empty() && !edit.path[edit.path.size() - 1].is_valid_int()) {
		String text;
		if (_patch_value(p_text, edit, p_options, text)) {
			r_patch.text = text;
			return DataResult::create(text, OK);
		}
	}
	if (get_document_count(p_text) > 1 && get_shared_tree(p_text, p_options).get_type() != Variant::NIL) {
		return DataResult::create(Variant(), ERR_UNAVAILABLE, "This edit would write the file again and lose its other documents. Edit it in the script editor.");
	}
	const Ref<DataResult> result = _yaml_rewrite(p_text, { p_edit }, p_options);
	if (result->is_ok()) {
		r_patch.text = result->get_value();
	}
	return result;
}

bool YAMLEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	LocalVector<Vector2i> groups;
	if (get_document_count(p_text) > 1 || !DataTextEdit::group_by_record(p_container, p_edits, groups)) {
		return false;
	}
	int values = 0;
	for (const Dictionary &edit : p_edits) {
		values += edit["action"] == Variant(ACTION_SET_VALUE) ? 1 : 0;
	}
	if (values == 0) {
		const Ref<DataResult> result = _yaml_rewrite(p_text, p_edits, p_options);
		if (!result->is_ok()) {
			return false;
		}
		r_text = result->get_value();
		r_warnings = result->get_warnings();
		return true;
	}
	// New values only: each record is a text of its own, its lines as they are.
	Vector<String> lines = p_text.split("\n");
	int from = 0;
	int to = -1;
	if (values < p_edits.size() || p_text.length() > DataTextEdit::MAX_PATCH_SIZE || !find_block(lines, p_container, from, to)) {
		return false;
	}
	Variant expected = get_shared_tree(p_text, p_options).duplicate(true);
	HashMap<String, Vector2i> records; // Index or key -> its lines.
	int column_of_records = -1;
	String last_record;
	int count = 0;
	for (int i = from; i <= to; i++) {
		int indent = 0;
		int column = 0;
		bool item = false;
		String key;
		if (!_yaml_tree_line_key(lines[i], indent, column, item, key)) {
			continue;
		}
		if (column_of_records < 0) {
			column_of_records = indent;
		}
		if (indent == column_of_records) {
			last_record = item ? itos(count++) : key;
			if (records.has(last_record) || (item ? false : count > 0)) {
				return false;
			}
			records.insert(last_record, Vector2i(i, i));
		} else if (indent < column_of_records) {
			return false;
		} else {
			records[last_record].y = i;
		}
	}
	const int depth = p_container.size();
	for (const Vector2i &group : groups) {
		const String segment = PackedStringArray(p_edits[group.x]["path"])[depth];
		const Vector2i *range = records.getptr(segment);
		if (!range) {
			return false;
		}
		String record = String("\n").join(lines.slice(range->x, range->y + 1)) + "\n";
		for (int e = group.x; e <= group.y; e++) {
			DataTextEdit::Edit edit;
			if (!DataTextEdit::parse(p_edits[e], edit) || DataTextEdit::apply(expected, edit) != OK || edit.path[edit.path.size() - 1].is_valid_int()) {
				return false;
			}
			edit.path = edit.path.slice(depth);
			if (count > 0) {
				edit.path.set(0, "0"); // The only item of the list that the record is now.
			}
			String text;
			if (!_patch_value(record, edit, p_options, text)) {
				return false;
			}
			record = text;
		}
		// The value is on one line, so the lines stay lines; a longer list became one.
		const Vector<String> changed = record.trim_suffix("\n").split("\n");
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
