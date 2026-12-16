/**************************************************************************/
/*  json_editor_format.cpp                                                */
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

#include "json_editor_format.h"

#include "core/io/json.h"
#include "core/string/string_builder.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "editor/data/data_text_edit.h"

// Locators for the kept text. They scan with the token rules of JSON (strings with escapes, brackets, the rest of a
// value up to a separator) and build no tree: an entry is a range of the text.
struct JSONTreeMember {
	int from = 0; // The entry: the key (objects) or the value.
	int to = 0;
	int key_from = -1;
	int key_to = -1;
	int val_from = 0;
	int val_to = 0;
};

struct JSONTreeContainer {
	int open = 0;
	int close = 0;
	bool object = false;
	LocalVector<JSONTreeMember> members;
};

static int _json_tree_skip(const char32_t *p_text, int p_length, int p_at) {
	while (p_at < p_length && (p_text[p_at] <= 32 || p_text[p_at] == 0xFEFF)) {
		p_at++;
	}
	return p_at;
}

// The index after the string that starts at p_at, -1 if it is not closed.
static int _json_tree_string_end(const char32_t *p_text, int p_length, int p_at) {
	for (p_at++; p_at < p_length; p_at++) {
		if (p_text[p_at] == '\\') {
			p_at++;
		} else if (p_text[p_at] == '"') {
			return p_at + 1;
		}
	}
	return -1;
}

// The index after the value that starts at p_at, -1 if there is none.
static int _json_tree_value_end(const char32_t *p_text, int p_length, int p_at) {
	if (p_at >= p_length) {
		return -1;
	}
	if (p_text[p_at] == '"') {
		return _json_tree_string_end(p_text, p_length, p_at);
	}
	if (p_text[p_at] == '{' || p_text[p_at] == '[') {
		int depth = 0;
		while (p_at < p_length) {
			const char32_t c = p_text[p_at];
			if (c == '"') {
				p_at = _json_tree_string_end(p_text, p_length, p_at);
				if (p_at < 0) {
					return -1;
				}
				continue;
			}
			if (c == '{' || c == '[') {
				depth++;
			} else if ((c == '}' || c == ']') && --depth == 0) {
				return p_at + 1;
			}
			p_at++;
		}
		return -1;
	}
	const int start = p_at;
	while (p_at < p_length && p_text[p_at] > 32 && p_text[p_at] != ',' && p_text[p_at] != ']' && p_text[p_at] != '}' && p_text[p_at] != ':') {
		p_at++;
	}
	return p_at > start ? p_at : -1;
}

// The members of the object or array that opens at p_open.
static bool _json_tree_scan(const char32_t *p_text, int p_length, int p_open, JSONTreeContainer &r_container) {
	r_container.open = p_open;
	r_container.object = p_text[p_open] == '{';
	r_container.members.clear();
	const char32_t closer = r_container.object ? '}' : ']';
	int at = p_open + 1;
	while (true) {
		at = _json_tree_skip(p_text, p_length, at);
		if (at >= p_length) {
			return false;
		}
		if (p_text[at] == closer) {
			r_container.close = at;
			return true;
		}
		JSONTreeMember member;
		member.from = at;
		if (r_container.object) {
			if (p_text[at] != '"') {
				return false;
			}
			member.key_from = at;
			member.key_to = _json_tree_string_end(p_text, p_length, at);
			if (member.key_to < 0) {
				return false;
			}
			at = _json_tree_skip(p_text, p_length, member.key_to);
			if (at >= p_length || p_text[at] != ':') {
				return false;
			}
			at = _json_tree_skip(p_text, p_length, at + 1);
		}
		member.val_from = at;
		member.val_to = _json_tree_value_end(p_text, p_length, at);
		if (member.val_to < 0) {
			return false;
		}
		member.to = member.val_to;
		r_container.members.push_back(member);
		at = _json_tree_skip(p_text, p_length, member.val_to);
		if (at < p_length && p_text[at] == ',') {
			at++;
		} else if (at >= p_length || p_text[at] != closer) {
			return false;
		}
	}
}

struct JSONTreeLocation {
	JSONTreeMember member; // The node of the path (the root value for an empty path).
	JSONTreeContainer parent; // The container of the node, if it has one.
	int index = -1; // The node in parent.members.
};

static String _json_tree_key_of(const String &p_text, const JSONTreeMember &p_member) {
	const String raw = p_text.substr(p_member.key_from + 1, p_member.key_to - p_member.key_from - 2);
	return raw.contains_char('\\') ? String(JSON::parse_string(p_text.substr(p_member.key_from, p_member.key_to - p_member.key_from))) : raw;
}

// The node of p_path; of repeated keys the last, as the reader keeps it.
static bool _json_tree_locate(const String &p_text, const PackedStringArray &p_path, JSONTreeLocation &r_location) {
	const char32_t *text = p_text.ptr();
	const int length = p_text.length();
	const int start = _json_tree_skip(text, length, 0);
	JSONTreeMember &member = r_location.member;
	member.val_from = member.from = start;
	member.val_to = member.to = _json_tree_value_end(text, length, start);
	if (member.val_to < 0) {
		return false;
	}
	for (const String &segment : p_path) {
		if (text[member.val_from] != '{' && text[member.val_from] != '[') {
			return false;
		}
		JSONTreeContainer container;
		if (!_json_tree_scan(text, length, member.val_from, container)) {
			return false;
		}
		int index = -1;
		if (container.object) {
			for (int i = (int)container.members.size() - 1; i >= 0 && index < 0; i--) {
				index = _json_tree_key_of(p_text, container.members[i]) == segment ? i : -1;
			}
		} else {
			index = DataTextEdit::index_of(segment, container.members.size());
		}
		if (index < 0) {
			return false;
		}
		member = container.members[index];
		r_location.index = index;
		r_location.parent = container;
	}
	return true;
}

static String _json_tree_line_indent(const String &p_text, int p_at) {
	int start = p_at;
	while (start > 0 && p_text[start - 1] != '\n') {
		start--;
	}
	int end = start;
	while (end < p_at && (p_text[end] == ' ' || p_text[end] == '\t')) {
		end++;
	}
	return p_text.substr(start, end - start);
}

// The indentation of the first indented line; empty for a file on one line.
static String _json_tree_indent_unit(const String &p_text) {
	const int length = p_text.length();
	int at = p_text.find_char('\n');
	while (at >= 0 && at + 1 < length) {
		int end = at + 1;
		while (end < length && (p_text[end] == ' ' || p_text[end] == '\t')) {
			end++;
		}
		if (end > at + 1 && p_text[end] != '\r' && p_text[end] != '\n') {
			return p_text.substr(at + 1, end - at - 1);
		}
		at = p_text.find_char('\n', at + 1);
	}
	return String();
}

static String _json_tree_value_text(const Variant &p_value, const String &p_unit, const String &p_indent) {
	const String text = JSON::stringify(p_value, p_unit, false, true);
	return p_indent.is_empty() ? text : text.replace("\n", "\n" + p_indent);
}

// Whether a value holds an infinity or a NaN, also inside arrays and dictionaries.
static bool _json_tree_has_non_finite(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return !Math::is_finite(double(p_value));
		case Variant::ARRAY: {
			const Array array = p_value;
			for (const Variant &element : array) {
				if (_json_tree_has_non_finite(element)) {
					return true;
				}
			}
			return false;
		}
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			for (const KeyValue<Variant, Variant> &kv : dictionary) {
				if (_json_tree_has_non_finite(kv.value)) {
					return true;
				}
			}
			return false;
		}
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::STRING:
			return false;
		default:
			return true; // A type JSON cannot spell (Vector2, Color): the caller writes the file again.
	}
}

// The text of a splice keeps the line ending of the file: new lines are CRLF in a CRLF file.
static int _splice(String &r_text, int p_from, int p_to, const String &p_text, bool p_crlf) {
	String inserted = p_text;
	if (p_crlf) {
		inserted = inserted.replace("\r\n", "\n").replace("\n", "\r\n");
	}
	r_text = r_text.substr(0, p_from) + inserted + r_text.substr(p_to);
	return inserted.length();
}

Ref<DataResult> JSONEditorFormat::_failed() {
	return DataResult::create(Variant(), ERR_INVALID_DATA, "The edit cannot be made in the text without rewriting it.");
}

PackedStringArray JSONEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("json");
	return endings;
}

Ref<DataResult> JSONEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<DataResult> JSONEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Variant JSONEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options);
}

Variant JSONEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::get_tree_from_text(get_format_name(), p_text, p_options);
}

Ref<DataResult> JSONEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::check_text(get_format_name(), p_text, p_options);
}

Ref<Resource> JSONEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

Ref<DataResult> JSONEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	// A byte order mark stays in front of the text; the patch is made on the text after it.
	if (p_text.begins_with(String::chr(0xFEFF))) {
		Ref<DataResult> result = patch_text(p_text.substr(1), p_edit, p_options, r_patch);
		if (result.is_valid() && result->get_error() == OK) {
			r_patch.text = String::chr(0xFEFF) + r_patch.text;
			r_patch.from = r_patch.from < 0 ? r_patch.from : r_patch.from + 1;
			r_patch.to = r_patch.to < 0 ? r_patch.to : r_patch.to + 1;
			return DataResult::create(r_patch.text, OK);
		}
		return result;
	}
	const Ref<DataResult> result = _patch(p_text, p_edit, p_options, _json_tree_indent_unit(p_text), p_text.contains("\r\n"), r_patch);
	DataTextEdit::Edit edit;
	// A value edit finds the entry the reader keeps (the last of a repeated key); above 256 KiB only the changed fragment
	// was verified.
	if (result.is_null() || result->get_error() != OK || p_text.length() > WHOLE_VERIFY_SIZE || (DataTextEdit::parse(p_edit, edit) && edit.action == ACTION_SET_VALUE)) {
		return result;
	}
	// Other edits: the text must read back as the tree with the edit applied (a removed last `a` shows the first one).
	Variant expected = get_shared_tree(p_text, p_options).duplicate(true);
	if (!DataTextEdit::parse(p_edit, edit) || expected.get_type() == Variant::NIL || DataTextEdit::apply(expected, edit) != OK) {
		return _failed();
	}
	const Variant read = get_shared_tree(result->get_value(), p_options);
	if (JSON::stringify(read, "", false, true) != JSON::stringify(expected, "", false, true)) {
		return _failed();
	}
	return result;
}

Ref<DataResult> JSONEditorFormat::_patch(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, const String &p_unit, bool p_crlf, TextPatch &r_patch) const {
	enum PatchKind {
		PATCH_SET_VALUE,
		PATCH_RENAME,
		PATCH_ADD,
		PATCH_REMOVE,
		PATCH_MOVE,
	};
	DataTextEdit::Edit edit;
	if (!DataTextEdit::parse(p_edit, edit)) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.");
	}
	PatchKind p_kind;
	if (edit.action == ACTION_SET_VALUE) {
		p_kind = PATCH_SET_VALUE;
	} else if (edit.action == ACTION_ADD_VALUE || edit.action == ACTION_ADD_CONTAINER) {
		p_kind = PATCH_ADD;
	} else if (edit.action == ACTION_RENAME) {
		p_kind = PATCH_RENAME;
	} else if (edit.action == ACTION_REMOVE) {
		p_kind = PATCH_REMOVE;
	} else if (edit.action == ACTION_MOVE) {
		p_kind = PATCH_MOVE;
	} else {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("The action \"%s\" is unknown.", edit.action));
	}
	const PackedStringArray &p_path = edit.path;
	const String &p_key = edit.key;
	const Variant &p_value = edit.value;
	const int p_index = edit.index;
	const String &text = p_text;
	// JSON spells an infinity `1e99999` and String::to_float() warns on every read of it (the verify reads the text
	// back); JSON.stringify() warns on a NaN and writes `null`. Such an edit keeps the data and drops the text
	// with the notice (#721).
	if ((p_kind == PATCH_SET_VALUE || p_kind == PATCH_ADD) && _json_tree_has_non_finite(p_value)) {
		return _failed();
	}
	JSONTreeLocation location;
	if (!_json_tree_locate(text, p_path, location)) {
		return _failed();
	}
	const String &unit = p_unit;
	const JSONTreeMember &member = location.member;
	// Above 256 KiB only a fragment is verified: the located entry must be the one of the path.
	if (!p_path.is_empty() && location.index >= 0) {
		const String &last = p_path[p_path.size() - 1];
		const bool same = location.parent.object ? _json_tree_key_of(text, member) == last : location.index == DataTextEdit::index_of(last, location.parent.members.size());
		if (!same) {
			return _failed();
		}
	}
	// Remove and move change a container: above 256 KiB the container must read as its data.
	JSONTreeContainer container;
	if (p_kind == PATCH_ADD) {
		if ((text[member.val_from] != '{' && text[member.val_from] != '[') || !_json_tree_scan(text.ptr(), text.length(), member.val_from, container)) {
			return _failed();
		}
	} else if (p_kind != PATCH_SET_VALUE) {
		if (p_path.is_empty() || (p_kind == PATCH_RENAME && !location.parent.object)) {
			return _failed();
		}
		container = location.parent;
	}
	String result = text;
	switch (p_kind) {
		case PATCH_SET_VALUE: {
			// The same value (`1.50` is 1.5): the text stays as it is.
			const Variant current = JSON::parse_string(text.substr(member.val_from, member.val_to - member.val_from));
			const bool numbers = (current.get_type() == Variant::INT || current.get_type() == Variant::FLOAT) && (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT);
			if (current.get_type() != Variant::NIL && (numbers ? double(current) == double(p_value) : (current.get_type() == p_value.get_type() && current == p_value))) {
				r_patch.text = text;
				r_patch.from = r_patch.to = member.val_from;
				return DataResult::create(text, OK);
			}
			const int length = _splice(result, member.val_from, member.val_to, _json_tree_value_text(p_value, unit, _json_tree_line_indent(text, member.from)), p_crlf);
			if (result.length() != text.length() - (member.val_to - member.val_from) + length) {
				return _failed();
			}
			r_patch.text = result;
			r_patch.from = member.val_from;
			r_patch.to = member.val_from + length;
			return DataResult::create(result, OK);
		}
		case PATCH_RENAME: {
			const int length = _splice(result, member.key_from, member.key_to, JSON::stringify(p_key), p_crlf);
			if (result.length() != text.length() - (member.key_to - member.key_from) + length) {
				return _failed();
			}
			// A repeated key (the old or the new one) makes the fragment say less than the whole: parse the whole.
			if (text.length() > WHOLE_VERIFY_SIZE) {
				for (int i = 0; i < (int)location.parent.members.size(); i++) {
					const String other = _json_tree_key_of(text, location.parent.members[i]);
					if (i != location.index && (other == p_path[p_path.size() - 1] || other == p_key)) {
						return _failed();
					}
				}
			}
			r_patch.text = result;
			r_patch.from = member.key_from;
			r_patch.to = member.key_from + length;
			return DataResult::create(result, OK);
		}
		case PATCH_ADD: {
			const String entry_key = container.object ? JSON::stringify(p_key) : String();
			int inserted = 0;
			int removed = 0;
			if (container.members.is_empty()) {
				// A pretty-printed file gets the entry on a line of its own, a compact one stays compact.
				const String parent_indent = _json_tree_line_indent(text, container.open);
				const String inner = unit.is_empty() ? String() : parent_indent + unit;
				const String entry = (container.object ? entry_key + (unit.is_empty() ? ":" : ": ") : String()) + _json_tree_value_text(p_value, unit, inner);
				removed = container.close - container.open - 1;
				inserted = _splice(result, container.open + 1, container.close, unit.is_empty() ? entry : "\n" + inner + entry + "\n" + parent_indent, p_crlf);
			} else {
				// Like the last entry: the white space before it and around its colon.
				const JSONTreeMember &last = container.members[container.members.size() - 1];
				int lead = last.from;
				while (lead > container.open + 1 && text[lead - 1] <= 32) {
					lead--;
				}
				const String gap = container.object ? text.substr(last.key_to, last.val_from - last.key_to) : String();
				const String entry = entry_key + gap + _json_tree_value_text(p_value, unit, _json_tree_line_indent(text, last.from));
				inserted = _splice(result, last.to, last.to, "," + text.substr(lead, last.from - lead) + entry, p_crlf);
			}
			if (result.length() != text.length() - removed + inserted) {
				return _failed();
			}
			// The new value is the last member of the container: only it is parsed again above 256 KiB.
			JSONTreeContainer changed;
			if (!_json_tree_scan(result.ptr(), result.length(), container.open, changed) || changed.members.is_empty()) {
				return _failed();
			}
			const JSONTreeMember &added = changed.members[changed.members.size() - 1];
			r_patch.text = result;
			r_patch.from = added.val_from;
			r_patch.to = added.val_to;
			return DataResult::create(result, OK);
		}
		case PATCH_REMOVE: {
			const int count = container.members.size();
			if (count == 1) {
				_splice(result, container.open + 1, container.close, String(), p_crlf);
			} else if (location.index < count - 1) {
				_splice(result, member.from, container.members[location.index + 1].from, String(), p_crlf);
			} else {
				_splice(result, container.members[location.index - 1].to, member.to, String(), p_crlf);
			}
		} break;
		case PATCH_MOVE: {
			const int count = container.members.size();
			LocalVector<int> order;
			for (int i = 0; i < count; i++) {
				order.push_back(i);
			}
			order.remove_at(location.index);
			order.insert(CLAMP(p_index, 0, count - 1), location.index);
			// The entries change places, the separators (comma, line break, indentation) stay where they are.
			String moved;
			for (int i = 0; i < count; i++) {
				const JSONTreeMember &entry = container.members[order[i]];
				moved += text.substr(entry.from, entry.to - entry.from);
				if (i < count - 1) {
					moved += text.substr(container.members[i].to, container.members[i + 1].from - container.members[i].to);
				}
			}
			_splice(result, container.members[0].from, container.members[count - 1].to, moved, p_crlf);
		} break;
	}
	// The end of the container moved by the difference in length.
	const int close = container.close + (result.length() - text.length());
	r_patch.text = result;
	r_patch.from = container.open;
	r_patch.to = close + 1;
	return DataResult::create(result, OK);
}

bool JSONEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	LocalVector<Vector2i> groups;
	JSONTreeLocation location;
	JSONTreeContainer container;
	const char32_t *text = p_text.ptr();
	if (!DataTextEdit::group_by_record(p_container, p_edits, groups) || !_json_tree_locate(p_text, p_container, location)) {
		return false;
	}
	const int open = location.member.val_from;
	if ((text[open] != '{' && text[open] != '[') || !_json_tree_scan(text, p_text.length(), open, container)) {
		return false;
	}
	HashMap<String, int> places; // Key -> the last entry with it, as the reader keeps it.
	for (uint32_t i = 0; i < container.members.size() && container.object; i++) {
		places[_json_tree_key_of(p_text, container.members[i])] = i;
	}
	const String unit = _json_tree_indent_unit(p_text);
	const bool crlf = p_text.contains("\r\n");
	const int depth = p_container.size();
	bool only_values = true;
	StringBuilder result;
	int done = 0; // Up to here the text is in the result.
	for (const Vector2i &group : groups) {
		const String segment = PackedStringArray(p_edits[group.x]["path"])[depth];
		const int *place = places.getptr(segment);
		const int index = container.object ? (place ? *place : -1) : DataTextEdit::index_of(segment, container.members.size());
		if (index < 0 || container.members[index].val_from < done) {
			return false; // Not in the order of the records.
		}
		// The record is a text of its own, behind the indentation of its line.
		const JSONTreeMember &member = container.members[index];
		const String indent = _json_tree_line_indent(p_text, member.from);
		String record = indent + p_text.substr(member.val_from, member.val_to - member.val_from);
		for (int e = group.x; e <= group.y; e++) {
			Dictionary edit = p_edits[e].duplicate();
			edit["path"] = PackedStringArray(edit["path"]).slice(depth + 1);
			only_values = only_values && edit["action"] == Variant(ACTION_SET_VALUE);
			TextPatch patch;
			const Ref<DataResult> patched = _patch(record, edit, p_options, unit, crlf, patch);
			if (!patched->is_ok()) {
				return false;
			}
			record = patch.text;
		}
		result += p_text.substr(done, member.val_from - done);
		result += record.substr(indent.length());
		done = member.val_to;
	}
	result += p_text.substr(done);
	r_text = result.as_string();
	if (only_values) {
		return true; // As patch_text(): `1.50` stays for the same value.
	}
	// The text must read back as the tree with the edits applied, as for one edit.
	Variant expected = get_shared_tree(p_text, p_options).duplicate(true);
	for (const Dictionary &source : p_edits) {
		DataTextEdit::Edit edit;
		if (!DataTextEdit::parse(source, edit) || DataTextEdit::apply(expected, edit) != OK) {
			return false;
		}
	}
	return JSON::stringify(get_shared_tree(r_text, p_options), "", false, true) == JSON::stringify(expected, "", false, true);
}
