/**************************************************************************/
/*  yaml_tree_adapter.cpp                                                 */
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

#include "yaml_tree_adapter.h"

#include "../yaml.h"

#include "core/io/number_text.h"

// The text scanner of the patches: a line view of a block-style document, enough to find the key and the one-line
// scalar value of a path. Everything it does not understand makes the scan fail, and the edit write the data.
namespace {

struct YAMLLine {
	int start = 0;
	int end = 0; // Without the line break.
	int indent = 0;
	bool skip = false; // Blank, comment, document marker or directive.
};

struct YAMLBlock {
	int first_line = 0;
	int col = 0; // The column of the entries.
	int first_offset = 0; // Where the first entry starts (after "- " for an entry inside a sequence item).
};

struct YAMLEntry {
	int line = 0;
	int key_from = -1;
	int key_to = -1;
	String key;
	int value_from = -1; // A one-line scalar.
	int value_to = -1;
	bool has_block = false;
	YAMLBlock child;
};

struct YAMLView {
	const char32_t *t = nullptr;
	Vector<YAMLLine> lines;

	// True if p_at is at the end of the line or a space.
	bool is_break(int p_at, int p_end) const { return p_at >= p_end || t[p_at] == ' '; }
	bool is_dash(int p_at, int p_end) const { return p_at < p_end && t[p_at] == '-' && is_break(p_at + 1, p_end); }

	void build(const String &p_text) {
		t = p_text.ptr();
		const int length = p_text.length();
		int at = 0;
		while (at < length) {
			YAMLLine line;
			line.start = at;
			int end = at;
			while (end < length && t[end] != '\n') {
				end++;
			}
			at = end + 1;
			if (end > line.start && t[end - 1] == '\r') {
				end--;
			}
			line.end = end;
			int i = line.start;
			while (i < end && t[i] == ' ') {
				i++;
			}
			line.indent = i - line.start;
			const bool marker = line.indent == 0 && end - i >= 3 && ((t[i] == '-' && t[i + 1] == '-' && t[i + 2] == '-') || (t[i] == '.' && t[i + 1] == '.' && t[i + 2] == '.')) && is_break(i + 3, end);
			line.skip = i >= end || t[i] == '#' || t[i] == '%' || marker;
			lines.push_back(line);
		}
	}

	// The end (after the closing quote) of the quoted text that starts at p_at; -1 if it is not closed in the line.
	int quoted_end(int p_at, int p_end) const {
		const char32_t quote = t[p_at];
		int q = p_at + 1;
		while (q < p_end) {
			if (quote == '"' && t[q] == '\\') {
				q += 2;
			} else if (t[q] == quote && quote == '\'' && q + 1 < p_end && t[q + 1] == '\'') {
				q += 2;
			} else if (t[q] == quote) {
				return q + 1;
			} else {
				q++;
			}
		}
		return -1;
	}

	// The key that starts at p_at: false if the text there is not "key:".
	bool scan_key(int p_at, int p_end, YAMLEntry &r_entry, int &r_after) const {
		if (p_at >= p_end) {
			return false;
		}
		const char32_t first = t[p_at];
		int q = p_at;
		if (first == '"' || first == '\'') {
			q = quoted_end(p_at, p_end);
			if (q < 0) {
				return false;
			}
			r_entry.key_from = p_at;
			r_entry.key_to = q;
			while (q < p_end && t[q] == ' ') {
				q++;
			}
			if (q >= p_end || t[q] != ':' || !is_break(q + 1, p_end)) {
				return false;
			}
			r_after = q + 1;
			const Variant parsed = YAML::parse_string(String::utf32(Span<char32_t>(t + p_at, r_entry.key_to - p_at)));
			if (parsed.get_type() != Variant::STRING) {
				return false;
			}
			r_entry.key = parsed;
			return true;
		}
		if (first == '{' || first == '[' || first == '?' || first == '&' || first == '*' || first == '!' || first == '|' || first == '>' || first == '@' || first == '`' || first == '#') {
			return false;
		}
		while (q < p_end) {
			if (t[q] == ':' && is_break(q + 1, p_end)) {
				break;
			}
			if (t[q] == ' ' && q + 1 < p_end && t[q + 1] == '#') {
				return false;
			}
			q++;
		}
		if (q >= p_end) {
			return false;
		}
		int to = q;
		while (to > p_at && t[to - 1] == ' ') {
			to--;
		}
		if (to == p_at) {
			return false;
		}
		r_entry.key_from = p_at;
		r_entry.key_to = to;
		r_entry.key = String::utf32(Span<char32_t>(t + p_at, to - p_at));
		r_after = q + 1;
		return true;
	}

	// The one-line scalar that starts at p_at: false if it is a block scalar, flow, has an anchor or a tag, or a
	// quoted text goes over several lines.
	bool scan_scalar(int p_at, int p_end, int &r_to) const {
		const char32_t first = t[p_at];
		if (first == '"' || first == '\'') {
			r_to = quoted_end(p_at, p_end);
			if (r_to < 0) {
				return false;
			}
			int rest = r_to;
			while (rest < p_end && t[rest] == ' ') {
				rest++;
			}
			return rest >= p_end || (t[rest] == '#' && rest > r_to);
		}
		if (first == '|' || first == '>' || first == '[' || first == '{' || first == '&' || first == '*' || first == '!' || first == '@' || first == '`' || first == '%') {
			return false;
		}
		int q = p_at;
		int last = p_at;
		while (q < p_end) {
			if (t[q] == ' ' && q + 1 < p_end && t[q + 1] == '#') {
				break;
			}
			if (t[q] != ' ') {
				last = q + 1;
			}
			q++;
		}
		r_to = last;
		return true;
	}

	int next_content_line(int p_line) const {
		for (int i = p_line + 1; i < lines.size(); i++) {
			if (!lines[i].skip) {
				return i;
			}
		}
		return -1;
	}

	// The value of an entry from p_at on (after "key:" or "- "); p_col is the column of the entry.
	void scan_value(int p_line, int p_at, int p_col, bool p_sequence_item, YAMLEntry &r_entry) const {
		const YAMLLine &line = lines[p_line];
		const int next = next_content_line(p_line);
		while (p_at < line.end && t[p_at] == ' ') {
			p_at++;
		}
		if (p_at >= line.end || t[p_at] == '#') {
			if (next >= 0 && lines[next].indent > p_col) {
				r_entry.has_block = true;
				r_entry.child = { next, lines[next].indent, lines[next].start + lines[next].indent };
			} else if (!p_sequence_item && next >= 0 && lines[next].indent == p_col && is_dash(lines[next].start + p_col, lines[next].end)) {
				r_entry.has_block = true; // A sequence under a key, at the column of the key.
				r_entry.child = { next, p_col, lines[next].start + p_col };
			}
			return; // No child block: null.
		}
		if (p_sequence_item) {
			YAMLEntry probe;
			int after = 0;
			if (is_dash(p_at, line.end) || scan_key(p_at, line.end, probe, after)) {
				r_entry.has_block = true;
				r_entry.child = { p_line, p_at - line.start, p_at };
				return;
			}
		}
		if (next >= 0 && lines[next].indent > p_col) {
			return; // A scalar over several lines.
		}
		int to = 0;
		if (scan_scalar(p_at, line.end, to)) {
			r_entry.value_from = p_at;
			r_entry.value_to = to;
		}
	}

	bool scan(const YAMLBlock &p_block, Vector<YAMLEntry> &r_entries, bool &r_sequence) const {
		r_sequence = is_dash(p_block.first_offset, lines[p_block.first_line].end);
		bool first = true;
		for (int i = p_block.first_line; i < lines.size(); i++) {
			const YAMLLine &line = lines[i];
			if (line.skip) {
				continue;
			}
			int at = p_block.first_offset;
			if (!first) {
				if (line.indent < p_block.col) {
					break;
				}
				at = line.start + line.indent;
				if (line.indent > p_block.col || (!r_sequence && is_dash(at, line.end))) {
					continue; // Belongs to the entry before: a child block, or a sequence under a key.
				}
				if (r_sequence && !is_dash(at, line.end)) {
					break;
				}
			}
			first = false;
			YAMLEntry entry;
			entry.line = i;
			if (r_sequence) {
				scan_value(i, at + 1, p_block.col, true, entry);
			} else {
				int after = 0;
				if (!scan_key(at, line.end, entry, after)) {
					return false;
				}
				scan_value(i, after, p_block.col, false, entry);
			}
			r_entries.push_back(entry);
		}
		return true;
	}

	static int index_of(const String &p_segment, int p_count) {
		if (!p_segment.is_valid_int()) {
			return -1;
		}
		const int64_t index = NumberText::to_int(p_segment);
		return index >= 0 && index < p_count && itos(index) == p_segment ? (int)index : -1;
	}

	// The entry of p_path (of repeated keys the last, as the reader keeps it).
	bool locate(const PackedStringArray &p_path, YAMLEntry &r_entry, bool &r_in_sequence) const {
		const int root = next_content_line(-1);
		if (root < 0 || p_path.is_empty()) {
			return false;
		}
		YAMLBlock block = { root, lines[root].indent, lines[root].start + lines[root].indent };
		for (int s = 0; s < p_path.size(); s++) {
			Vector<YAMLEntry> entries;
			if (!scan(block, entries, r_in_sequence)) {
				return false;
			}
			int found = -1;
			if (r_in_sequence) {
				found = index_of(p_path[s], entries.size());
			} else {
				for (int i = entries.size() - 1; i >= 0 && found < 0; i--) {
					found = entries[i].key == p_path[s] ? i : -1;
				}
			}
			if (found < 0) {
				return false;
			}
			r_entry = entries[found];
			if (s < p_path.size() - 1) {
				if (!r_entry.has_block) {
					return false;
				}
				block = r_entry.child;
			}
		}
		return true;
	}
};

// A scalar or a key as one line of YAML; false if it needs more than one line.
bool _yaml_one_line(const Variant &p_value, String &r_text) {
	if (p_value.get_type() == Variant::DICTIONARY || p_value.is_array()) {
		return false;
	}
	String error;
	if (YAML::write_text(p_value, ResourceTextSerializer::Options(), r_text, error) != OK) {
		return false;
	}
	r_text = r_text.trim_suffix("\n").trim_suffix("\r");
	return !r_text.is_empty() && !r_text.contains_char('\n');
}

} // namespace

Ref<DataTreeAdapter> YAMLTreeAdapter::create(const Ref<Resource> &p_resource) {
	return Ref<DataTreeAdapter>(memnew(YAMLTreeAdapter));
}

int YAMLTreeAdapter::_get_document_count() const {
	const YAML *yaml = Object::cast_to<YAML>(resource.ptr());
	return yaml ? yaml->get_document_count() : 1;
}

bool YAMLTreeAdapter::_get_yaml_path(const PackedStringArray &p_path, String &r_path) const {
	// YAML paths skip empty segments, so the key "" would be the whole document: such paths take the base edit.
	for (const String &segment : p_path) {
		if (segment.is_empty()) {
			return false;
		}
	}
	if (_get_document_count() <= 1) {
		r_path = join_path(p_path);
		return true;
	}
	if (p_path.size() < 2 || p_path[0] != "0") {
		return false;
	}
	r_path = join_path(p_path.slice(1));
	return true;
}

Variant YAMLTreeAdapter::_get_root() const {
	const YAML *yaml = Object::cast_to<YAML>(resource.ptr());
	if (yaml == nullptr) {
		return Variant();
	}
	const int count = yaml->get_document_count();
	if (count <= 1) {
		return yaml->get_data();
	}
	Array documents;
	for (int i = 0; i < count; i++) {
		documents.push_back(yaml->get_document(i));
	}
	return documents;
}

// The number (from 1) of the document at path segment p_segment, without an overflow for a segment of INT64_MAX.
static int64_t _yaml_tree_document_number(const String &p_segment) {
	const int64_t index = NumberText::to_int(p_segment);
	return index < INT64_MAX ? index + 1 : index;
}

void YAMLTreeAdapter::_decorate(Entry &r_entry, int p_depth) const {
	if (p_depth == 1 && _get_document_count() > 1) {
		r_entry.key = vformat(TTR("Document %d"), _yaml_tree_document_number(r_entry.segment));
		r_entry.type = TTR("Document");
	}
}

void YAMLTreeAdapter::_commit() {
	// The documents hold their containers by reference, so a change in place is already in the data. The kept text
	// is the patched text, or dropped (the next save encodes the data).
	ERR_FAIL_COND(Ref<YAML>(resource).is_null());
	_finish_edit();
}

Error YAMLTreeAdapter::_set_root(const Variant &p_data) {
	// A new root is written from the data: the comments are lost, with the notice (flow style, several documents).
	Ref<YAML> yaml = resource;
	ERR_FAIL_COND_V(yaml.is_null(), ERR_UNAVAILABLE);
	const int count = _get_document_count();
	if (count > 1 && !p_data.is_array()) {
		return ERR_INVALID_PARAMETER; // The root of several documents is the list of the documents.
	}
	_stage_lost();
	yaml->set_block_signals(true); // _commit() emits changed once.
	if (count > 1) {
		// One document per element, never the whole list as the first document.
		const Array documents = p_data;
		yaml->set_data(documents.is_empty() ? Variant() : documents[0]);
		for (int i = yaml->get_document_count() - 1; i > 0; i--) {
			yaml->remove_document(i);
		}
		for (int i = 1; i < documents.size(); i++) {
			yaml->add_document(documents[i]);
		}
	} else {
		yaml->set_data(p_data);
	}
	yaml->set_block_signals(false);
	_commit();
	_clear_patch();
	return OK;
}

String YAMLTreeAdapter::_get_kept_text() const {
	const Ref<YAML> yaml = resource;
	return yaml.is_valid() && yaml->get_error_message().is_empty() ? yaml->get_parsed_text() : String();
}

void YAMLTreeAdapter::_set_kept_text(const String &p_text) {
	Ref<YAML> yaml = resource;
	yaml->set_parsed_text(p_text);
}

void YAMLTreeAdapter::_drop_kept_text() {
	Ref<YAML> yaml = resource;
	yaml->set_parsed_text(String()); // A save writes the data.
}

bool YAMLTreeAdapter::_parse_text(const String &p_text, Variant &r_data) const {
	Variant data;
	Array documents;
	String error;
	int line = 0;
	int column = 0;
	if (YAML::parse_text(p_text.trim_prefix(String::chr(0xFEFF)), data, error, line, column, &documents) != OK) {
		return false;
	}
	r_data = documents.size() > 1 ? Variant(documents) : data;
	return true;
}

bool YAMLTreeAdapter::_parse_fragment(const String &p_text, Variant &r_data) const {
	return _parse_text(p_text, r_data);
}

void YAMLTreeAdapter::_stage_lost() {
	String text;
	if (_begin_patch(text)) {
		_fail_patch();
	}
}

void YAMLTreeAdapter::_stage(bool p_rename, const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	String text;
	if (!_begin_patch(text)) {
		return;
	}
	if (_get_document_count() > 1) {
		_fail_patch();
		return;
	}
	YAMLView view;
	view.build(text);
	YAMLEntry entry;
	bool in_sequence = false;
	if (!view.locate(p_path, entry, in_sequence)) {
		_fail_patch();
		return;
	}
	const Variant fragment = p_rename ? Variant(p_key) : p_value;
	const int from = p_rename ? entry.key_from : entry.value_from;
	const int to = p_rename ? entry.key_to : entry.value_to;
	String line;
	if (from < 0 || (p_rename && in_sequence) || !_yaml_one_line(fragment, line)) {
		_fail_patch();
		return;
	}
	String result = text;
	const int length = _splice(result, from, to, line);
	if (result.length() != text.length() - (to - from) + length) {
		_fail_patch();
		return;
	}
	_stage_patch(result, from, from + length, fragment);
}

String YAMLTreeAdapter::format_path(const PackedStringArray &p_path) const {
	if (_get_document_count() <= 1 || p_path.is_empty()) {
		return join_path(p_path);
	}
	return vformat(TTR("%s (document %d)"), join_path(p_path.slice(1)), _yaml_tree_document_number(p_path[0]));
}

Error YAMLTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Ref<YAML> yaml = resource;
	Variant node;
	if (yaml.is_null() || p_path.is_empty() || !_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (_is_same_data(node, p_value)) {
		return OK; // Committed unchanged: nothing to write.
	}
	String yaml_path;
	if (_get_yaml_path(p_path, yaml_path) && yaml->has_value(yaml_path)) {
		_stage(false, p_path, String(), p_value);
		yaml->set_value(yaml_path, p_value);
		_commit();
		_clear_patch();
		return OK;
	}
	if (_get_document_count() > 1 && p_path.size() == 1) {
		if (p_path[0] != "0") {
			return ERR_UNAVAILABLE; // Only the first document is replaced as a whole.
		}
		_stage_lost();
		yaml->set_data(p_value);
		_commit();
		_clear_patch();
		return OK;
	}
	_stage_lost();
	const Error err = DataTreeAdapter::set_value(p_path, p_value);
	_clear_patch();
	return err;
}

Error YAMLTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	Ref<YAML> yaml = resource;
	if (yaml.is_null()) {
		return ERR_DOES_NOT_EXIST;
	}
	_stage_lost();
	if (_get_document_count() > 1 && p_path.is_empty()) {
		yaml->add_document(p_value);
		_commit();
		_clear_patch();
		return OK;
	}
	const Error err = DataTreeAdapter::add_value(p_path, p_key, p_value);
	_clear_patch();
	return err;
}

Error YAMLTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	if (_get_document_count() > 1 && p_path.size() == 1) {
		return ERR_INVALID_PARAMETER; // Documents are numbered.
	}
	_stage(true, p_path, p_key, Variant());
	const Error err = DataTreeAdapter::rename(p_path, p_key);
	_clear_patch();
	return err;
}

Error YAMLTreeAdapter::remove(const PackedStringArray &p_path) {
	Ref<YAML> yaml = resource;
	Variant node;
	if (yaml.is_null() || p_path.is_empty() || !_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	_stage_lost();
	if (_get_document_count() > 1 && p_path.size() == 1) {
		yaml->remove_document(NumberText::to_int(p_path[0]));
		_commit();
		_clear_patch();
		return OK;
	}
	String yaml_path;
	if (_get_yaml_path(p_path, yaml_path) && yaml->has_value(yaml_path)) {
		yaml->erase_value(yaml_path);
		_commit();
		_clear_patch();
		return OK;
	}
	const Error err = DataTreeAdapter::remove(p_path);
	_clear_patch();
	return err;
}

Error YAMLTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	if (_get_document_count() > 1 && p_path.size() == 1) {
		return ERR_UNAVAILABLE; // Documents keep their order.
	}
	_stage_lost();
	const Error err = DataTreeAdapter::move(p_path, p_index);
	_clear_patch();
	return err;
}

Error YAMLTreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	if (_get_document_count() > 1 && !p_path.is_empty()) {
		return set_value(p_path, p_data);
	}
	return DataTreeAdapter::set_container(p_path, p_data, p_origin);
}
