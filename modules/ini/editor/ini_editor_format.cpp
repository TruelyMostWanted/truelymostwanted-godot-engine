/**************************************************************************/
/*  ini_editor_format.cpp                                                 */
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

#include "ini_editor_format.h"

#include "core/string/string_builder.h"
#include "core/templates/hash_map.h"
#include "editor/data/data_text_edit.h"

PackedStringArray INIEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("ini");
	return endings;
}

Ref<DataResult> INIEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<DataResult> INIEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Variant INIEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options);
}

Variant INIEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::get_tree_from_text(get_format_name(), p_text, p_options);
}

Ref<DataResult> INIEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::check_text(get_format_name(), p_text, p_options);
}

Ref<Resource> INIEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

// The line patch (#879): the edit is located by its path in the lines of the text and only those lines change. A key or a
// section is a block: the comment lines directly above it and its own line(s). The blank lines and loose comments between
// blocks stay where they are when blocks change places (the gap after a block belongs to its slot, not to the block).
namespace {

struct INILines {
	Vector<String> lines; // Each with its line break, the last without one if the text has none.
	String eol = "\n";

	explicit INILines(const String &p_text) {
		const int length = p_text.length();
		int from = 0;
		for (int i = 0; i < length; i++) {
			if (p_text[i] == '\n') {
				lines.push_back(p_text.substr(from, i + 1 - from));
				from = i + 1;
			}
		}
		if (from < length) {
			lines.push_back(p_text.substr(from));
		}
		if (!lines.is_empty() && lines[0].ends_with("\r\n")) {
			eol = "\r\n";
		}
	}

	String text(int p_from, int p_to) const {
		String result;
		for (int i = p_from; i < p_to; i++) {
			result += lines[i];
		}
		return result;
	}

	String stripped(int p_line) const { return lines[p_line].strip_edges(); }
	bool is_blank(int p_line) const { return stripped(p_line).is_empty(); }
	bool is_comment(int p_line) const {
		const String line = stripped(p_line);
		return line.begins_with(";") || line.begins_with("#");
	}
	bool is_header(int p_line) const {
		const String line = stripped(p_line);
		return line.begins_with("[") && line.contains("]");
	}
	String header_name(int p_line) const {
		const String line = stripped(p_line);
		return line.substr(1, line.find("]") - 1).strip_edges();
	}
	bool is_key(int p_line) const {
		const String line = stripped(p_line);
		return !line.is_empty() && !is_comment(p_line) && !is_header(p_line) && line.contains("=");
	}
	String key_name(int p_line) const {
		const String line = lines[p_line];
		return line.substr(0, line.find("=")).strip_edges();
	}
	// The first line of the comment lines directly above `p_line`, not above `p_floor`.
	int block_start(int p_line, int p_floor) const {
		int start = p_line;
		while (start > p_floor && is_comment(start - 1)) {
			start--;
		}
		return start;
	}
	String with_eol(const String &p_line) const {
		return p_line.ends_with("\n") ? p_line : p_line + eol;
	}
};

// One sibling: its block [start, end) in the lines.
struct INIBlock {
	int start = 0;
	int end = 0;
	String name;
};

// The signature of a tree: every value as text, keys in order. Values of an INI text are text, an edit gives numbers.
String _ini_signature(const Variant &p_node) {
	if (p_node.get_type() == Variant::DICTIONARY) {
		String result = "{";
		const Dictionary dictionary = p_node;
		for (const Variant &key : dictionary.get_key_list()) {
			result += String(key).c_escape() + ":" + _ini_signature(dictionary[key]) + ",";
		}
		return result + "}";
	}
	if (p_node.get_type() == Variant::ARRAY) {
		String result = "[";
		for (const Variant &item : Array(p_node)) {
			result += _ini_signature(item) + ",";
		}
		return result + "]";
	}
	return "\"" + String(p_node).c_escape() + "\"";
}

// The text a value takes after the `=` (the module's writer: quotes around text, no spaces).
String _ini_value_text(const Variant &p_value, const Ref<Resource> &p_options) {
	Dictionary section;
	section["k"] = p_value;
	Dictionary root;
	root["s"] = section;
	const Ref<DataResult> written = DataTextEdit::write_text("INI", root, p_options);
	if (written.is_null() || !written->is_ok()) {
		return String();
	}
	for (const String &line : String(written->get_value()).split("\n")) {
		if (line.begins_with("k=")) {
			return line.substr(2).strip_edges(false, true);
		}
	}
	return String();
}

// A new section at the end of the text, the values of the edit its keys; empty when a name or value cannot be a line.
String _ini_new_section(const String &p_text, const DataTextEdit::Edit &p_edit, const Ref<Resource> &p_options) {
	if (p_edit.key.is_empty() || p_edit.value.get_type() != Variant::DICTIONARY || p_edit.key.contains_char(']') || p_edit.key.contains_char('"') || p_edit.key.contains_char('\n')) {
		return String();
	}
	const Dictionary values = p_edit.value;
	INILines lines(p_text);
	String block = "[" + p_edit.key + "]" + lines.eol;
	for (const KeyValue<Variant, Variant> &kv : values) {
		if (kv.value.get_type() == Variant::DICTIONARY || kv.value.get_type() == Variant::ARRAY) {
			return String();
		}
		const String name = kv.key;
		const String value = _ini_value_text(kv.value, p_options);
		if (name.is_empty() || name.contains_char('=') || name.contains_char('[') || (value.is_empty() && kv.value.get_type() != Variant::STRING)) {
			return String();
		}
		block += name + "=" + value + lines.eol;
	}
	String before = p_text;
	if (!before.is_empty() && !before.ends_with("\n")) {
		before += lines.eol;
	}
	if (!before.is_empty() && !before.ends_with("\n\n") && !before.ends_with("\r\n\r\n")) {
		before += lines.eol;
	}
	return before + block;
}

// The root keys are the lines before the first header, a section's keys the lines up to the next header.
void _ini_range(const INILines &p_lines, const String &p_section, bool p_has_section, int &r_from, int &r_to, int &r_header) {
	r_header = -1;
	r_from = 0;
	r_to = p_lines.lines.size();
	if (!p_has_section) {
		for (int i = 0; i < (int)p_lines.lines.size(); i++) {
			if (p_lines.is_header(i)) {
				r_to = p_lines.block_start(i, 0);
				break;
			}
		}
		return;
	}
	for (int i = 0; i < (int)p_lines.lines.size(); i++) {
		if (r_header < 0) {
			if (p_lines.is_header(i) && p_lines.header_name(i) == p_section) {
				r_header = i;
				r_from = i + 1;
			}
		} else if (p_lines.is_header(i)) {
			r_to = p_lines.block_start(i, r_from);
			break;
		}
	}
}

void _ini_keys(const INILines &p_lines, int p_from, int p_to, Vector<INIBlock> &r_blocks) {
	for (int i = p_from; i < p_to; i++) {
		if (p_lines.is_key(i)) {
			INIBlock block;
			block.start = p_lines.block_start(i, r_blocks.is_empty() ? p_from : r_blocks[r_blocks.size() - 1].end);
			block.end = i + 1;
			block.name = p_lines.key_name(i);
			r_blocks.push_back(block);
		}
	}
}

void _ini_sections(const INILines &p_lines, Vector<INIBlock> &r_blocks) {
	const int count = p_lines.lines.size();
	for (int i = 0; i < count; i++) {
		if (!p_lines.is_header(i)) {
			continue;
		}
		INIBlock block;
		block.start = p_lines.block_start(i, r_blocks.is_empty() ? 0 : r_blocks[r_blocks.size() - 1].end);
		block.name = p_lines.header_name(i);
		// The block ends at the last non-blank line before the comment lines of the next header.
		int next = count;
		for (int j = i + 1; j < count; j++) {
			if (p_lines.is_header(j)) {
				next = p_lines.block_start(j, i + 1);
				break;
			}
		}
		block.end = next;
		while (block.end > i + 1 && p_lines.is_blank(block.end - 1)) {
			block.end--;
		}
		r_blocks.push_back(block);
	}
}

// The sections at the top of the tree: `[a]` and the sections under it (`[a/b]`) are one block. Empty when the sections of one
// name are apart, a block would then split.
Vector<INIBlock> _ini_top_sections(const Vector<INIBlock> &p_sections) {
	Vector<INIBlock> tops;
	for (const INIBlock &section : p_sections) {
		const int slash = section.name.find("/");
		const String top = slash < 0 ? section.name : section.name.substr(0, slash);
		if (!tops.is_empty() && tops[tops.size() - 1].name == top) {
			tops.write[tops.size() - 1].end = section.end;
			continue;
		}
		for (const INIBlock &other : tops) {
			if (other.name == top) {
				return Vector<INIBlock>();
			}
		}
		INIBlock block = section;
		block.name = top;
		tops.push_back(block);
	}
	return tops;
}

int _ini_find(const Vector<INIBlock> &p_blocks, const String &p_name) {
	for (int i = 0; i < p_blocks.size(); i++) {
		if (p_blocks[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

// The text with the blocks in a new order; the lines between the blocks stay in their places.
String _ini_reorder(const INILines &p_lines, const Vector<INIBlock> &p_blocks, int p_from, int p_to) {
	Vector<int> order;
	for (int i = 0; i < p_blocks.size(); i++) {
		order.push_back(i);
	}
	order.remove_at(p_from);
	order.insert(CLAMP(p_to, 0, order.size()), p_from);
	String result = p_lines.text(0, p_blocks[0].start);
	for (int slot = 0; slot < p_blocks.size(); slot++) {
		const INIBlock &block = p_blocks[order[slot]];
		const int gap_end = slot + 1 < p_blocks.size() ? p_blocks[slot + 1].start : (int)p_lines.lines.size();
		const String gap = p_lines.text(p_blocks[slot].end, gap_end);
		const String text = p_lines.text(block.start, block.end);
		result += gap.is_empty() && slot + 1 == p_blocks.size() ? text : p_lines.with_eol(text);
		result += gap;
	}
	return result;
}

// The patched text, or an empty String when the edit has no line patch.
String _ini_patch(const String &p_text, const DataTextEdit::Edit &p_edit, const Variant &p_tree, const Ref<Resource> &p_options) {
	if (p_tree.get_type() != Variant::DICTIONARY) {
		return String();
	}
	if (p_edit.path.is_empty()) {
		return p_edit.action == EditorDataFormat::ACTION_ADD_VALUE && p_edit.index < 0 ? _ini_new_section(p_text, p_edit, p_options) : String();
	}
	const Dictionary tree = p_tree;
	INILines lines(p_text);
	// A section `[a/b]` is nested in the tree: its path is `a`, `b`; its header names the whole path joined with `/`.
	Variant node = tree;
	for (const String &segment : p_edit.path) {
		node = node.get_type() == Variant::DICTIONARY ? Dictionary(node).get(segment, Variant()) : Variant();
	}
	const bool adds = p_edit.action == EditorDataFormat::ACTION_ADD_VALUE;
	const bool is_section = !adds && node.get_type() == Variant::DICTIONARY;
	// The key level the edit works on: a section name and a key, or a root key.
	const bool in_section = adds || p_edit.path.size() >= 2;
	const String section_name = String("/").join(adds ? p_edit.path : p_edit.path.slice(0, p_edit.path.size() - 1));
	const bool on_section = is_section;
	if (on_section && p_edit.path.size() != 1) {
		return String(); // A nested section: left to the merge.
	}

	if (adds) {
		const String value = _ini_value_text(p_edit.value, p_options);
		const bool section_ok = node.get_type() == Variant::DICTIONARY;
		if (value.is_empty() || p_edit.key.is_empty() || !section_ok || p_edit.index >= 0) {
			return String();
		}
		int from, to, header;
		_ini_range(lines, section_name, true, from, to, header);
		Vector<INIBlock> keys;
		_ini_keys(lines, from, to, keys);
		const int at = keys.is_empty() ? from : keys[keys.size() - 1].end;
		const String line = p_edit.key + "=" + value;
		String before = lines.text(0, at);
		if (!before.is_empty() && !before.ends_with("\n")) {
			before += lines.eol;
		}
		return before + line + lines.eol + lines.text(at, lines.lines.size());
	}

	if (on_section) {
		Vector<INIBlock> sections;
		_ini_sections(lines, sections);
		const int index = _ini_find(sections, p_edit.path[0]);
		if (index < 0) {
			return String();
		}
		const Vector<INIBlock> tops = _ini_top_sections(sections);
		const int top_index = _ini_find(tops, p_edit.path[0]);
		if (p_edit.action == EditorDataFormat::ACTION_MOVE) {
			if (tops.size() < 2 || top_index < 0) {
				return String();
			}
			int keys = 0;
			for (const Variant &key : tree.get_key_list()) {
				keys += tree[key].get_type() == Variant::DICTIONARY ? 0 : 1;
			}
			return _ini_reorder(lines, tops, top_index, p_edit.index - keys);
		}
		if (p_edit.action == EditorDataFormat::ACTION_RENAME && !p_edit.key.is_empty()) {
			const int header = [&]() {
				for (int i = sections[index].start; i < sections[index].end; i++) {
					if (lines.is_header(i)) {
						return i;
					}
				}
				return -1;
			}();
			if (header < 0) {
				return String();
			}
			const String old = lines.lines[header];
			const int open = old.find("[");
			const int close = old.find("]");
			return lines.text(0, header) + old.substr(0, open + 1) + p_edit.key + old.substr(close) + lines.text(header + 1, lines.lines.size());
		}
		if (p_edit.action == EditorDataFormat::ACTION_REMOVE) {
			// The section with its keys, the sections under it and the blank lines after it.
			if (top_index < 0) {
				return String();
			}
			int end = tops[top_index].end;
			while (end < (int)lines.lines.size() && lines.is_blank(end) && top_index + 1 < tops.size()) {
				end++;
			}
			// The comment lines at the very top of the file are the file's head: they stay with the first section removed.
			int start = tops[top_index].start;
			if (start == 0) {
				while (start < end && lines.is_comment(start)) {
					start++;
				}
			}
			return lines.text(0, start) + lines.text(end, lines.lines.size());
		}
		return String();
	}

	int from, to, header;
	_ini_range(lines, section_name, in_section, from, to, header);
	if (in_section && header < 0) {
		return String();
	}
	Vector<INIBlock> keys;
	_ini_keys(lines, from, to, keys);
	const int index = _ini_find(keys, p_edit.path[p_edit.path.size() - 1]);
	if (index < 0) {
		return String();
	}
	const int line = keys[index].end - 1;
	if (p_edit.action == EditorDataFormat::ACTION_MOVE) {
		return keys.size() < 2 ? String() : _ini_reorder(lines, keys, index, p_edit.index);
	}
	if (p_edit.action == EditorDataFormat::ACTION_REMOVE) {
		return lines.text(0, line) + lines.text(line + 1, lines.lines.size());
	}
	const String old = lines.lines[line];
	const int equals = old.find("=");
	if (p_edit.action == EditorDataFormat::ACTION_RENAME && !p_edit.key.is_empty()) {
		const int space = old.substr(0, equals).length() - old.substr(0, equals).strip_edges(false, true).length();
		return lines.text(0, line) + old.substr(0, equals - space).replace(lines.key_name(line), p_edit.key) + old.substr(equals - space) + lines.text(line + 1, lines.lines.size());
	}
	if (p_edit.action == EditorDataFormat::ACTION_SET_VALUE) {
		String rest = old.substr(equals + 1);
		const String content = rest.strip_edges();
		// A comment after the value is left to the merge, which keeps it.
		if (content.contains(";") || content.contains("#")) {
			return String();
		}
		String value = _ini_value_text(p_edit.value, p_options);
		if (value.is_empty() && !(p_edit.value.get_type() == Variant::STRING)) {
			return String();
		}
		if (p_edit.value.get_type() == Variant::STRING && content.begins_with("\"") && !value.begins_with("\"") && !value.is_valid_float() && value != "true" && value != "false") {
			value = "\"" + value + "\""; // The value was quoted: new text that is no number or bool is quoted too.
		}
		const int lead = rest.length() - rest.strip_edges(true, false).length();
		const String tail = old.substr(old.length() - (old.length() - old.strip_edges(false, true).length()));
		return lines.text(0, line) + old.substr(0, equals + 1) + rest.substr(0, lead) + value + tail + lines.text(line + 1, lines.lines.size());
	}
	return String();
}

} // namespace

Ref<DataResult> INIEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	const Variant tree = get_shared_tree(p_text, p_options);
	if (DataTextEdit::parse(p_edit, edit) && tree.get_type() == Variant::DICTIONARY) {
		const String patched = _ini_patch(p_text, edit, tree, p_options);
		if (!patched.is_empty()) {
			// The patch is taken when the text reads as the edited tree, the keys and sections in the order of the edit.
			Variant expected = Dictionary(tree).duplicate(true);
			const Variant read = get_shared_tree(patched, p_options);
			if (DataTextEdit::apply(expected, edit) == OK && read.get_type() == Variant::DICTIONARY && _ini_signature(expected) == _ini_signature(read)) {
				r_patch.text = patched;
				return DataResult::create(patched, OK);
			}
		}
	}
	const Ref<DataResult> result = DataTextEdit::rewrite_keeping(get_format_name(), p_text, { p_edit }, p_options, DataTextEdit::COMMENTS_INI, false);
	if (result->is_ok()) {
		r_patch.text = result->get_value();
	}
	return result;
}

bool INIEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	// The records are the sections: each one is a text of its own, so an edit reads only its section.
	LocalVector<Vector2i> groups;
	Variant expected = get_shared_tree(p_text, p_options).duplicate(true);
	if (!p_container.is_empty() || expected.get_type() != Variant::DICTIONARY || !DataTextEdit::group_by_record(p_container, p_edits, groups)) {
		return false;
	}
	const INILines lines(p_text);
	HashMap<String, Vector2i> sections; // Name -> its lines, without the comment lines above the next section.
	String previous;
	for (int i = 0; i < lines.lines.size(); i++) {
		if (!lines.is_header(i)) {
			continue;
		}
		if (Vector2i *range = sections.getptr(previous)) {
			range->y = lines.block_start(i, range->x + 1);
		}
		previous = lines.header_name(i);
		if (sections.has(previous)) {
			return false; // A repeated section.
		}
		sections.insert(previous, Vector2i(i, lines.lines.size()));
	}
	HashMap<int, Vector2i> changes; // First line -> the line after the section and the group.
	for (uint32_t g = 0; g < groups.size(); g++) {
		const Vector2i *range = sections.getptr(PackedStringArray(p_edits[groups[g].x]["path"])[0]);
		if (!range || changes.has(range->x)) {
			return false;
		}
		changes.insert(range->x, Vector2i(range->y, g));
	}
	StringBuilder text;
	for (int i = 0; i < lines.lines.size();) {
		const Vector2i *change = changes.getptr(i);
		if (!change) {
			text += lines.lines[i++];
			continue;
		}
		String section = lines.text(i, change->x);
		for (int e = groups[change->y].x; e <= groups[change->y].y; e++) {
			const Ref<DataResult> result = edit_text(section, p_edits[e], p_options);
			if (!result->is_ok() || !result->get_warnings().is_empty()) {
				return false;
			}
			section = result->get_value();
		}
		if (change->x < lines.lines.size() && !section.ends_with("\n")) {
			return false;
		}
		text += section;
		i = change->x;
	}
	for (const Dictionary &source : p_edits) {
		DataTextEdit::Edit edit;
		if (!DataTextEdit::parse(source, edit) || DataTextEdit::apply(expected, edit) != OK) {
			return false;
		}
	}
	r_text = text.as_string();
	return _ini_signature(get_shared_tree(r_text, p_options)) == _ini_signature(expected);
}
