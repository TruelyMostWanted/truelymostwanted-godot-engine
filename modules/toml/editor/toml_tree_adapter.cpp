/**************************************************************************/
/*  toml_tree_adapter.cpp                                                 */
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

#include "toml_tree_adapter.h"

#include "../toml.h"
#include "../toml_text.h"

bool TOMLTreeAdapter::is_array_of_tables(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array items = p_value;
	if (items.is_empty()) {
		return false;
	}
	for (const Variant &item : items) {
		if (item.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

bool TOMLTreeAdapter::_text_has_comment() const {
	const Ref<TOML> toml = resource;
	if (toml.is_null()) {
		return false;
	}
	const String text = toml->get_parsed_text();
	char32_t quote = 0; // The open string delimiter, 0 outside strings.
	bool multiline = false;
	for (int i = 0; i < text.length(); i++) {
		const char32_t c = text[i];
		if (quote == 0) {
			if (c == U'#') {
				return true;
			}
			if (c == U'"' || c == U'\'') {
				quote = c;
				multiline = text.substr(i, 3) == String::chr(c).repeat(3);
				i += multiline ? 2 : 0;
			}
		} else if (c == U'\\' && quote == U'"') {
			i++;
		} else if (c == quote) {
			if (!multiline) {
				quote = 0;
			} else if (text.substr(i, 3) == String::chr(c).repeat(3)) {
				quote = 0;
				i += 2;
			}
		} else if (c == U'\n' && !multiline) {
			quote = 0; // An unclosed string ends at the line.
		}
	}
	return false;
}

Ref<DataTreeAdapter> TOMLTreeAdapter::create(const Ref<Resource> &p_resource) {
	return Ref<DataTreeAdapter>(memnew(TOMLTreeAdapter));
}

bool TOMLTreeAdapter::_get_table_path(const PackedStringArray &p_path, String &r_table_path) const {
	Variant node = _get_root();
	r_table_path = String();
	for (const String &segment : p_path) {
		if (node.get_type() != Variant::DICTIONARY) {
			return false;
		}
		const Dictionary table = node;
		if (!table.has(segment)) {
			return false;
		}
		node = table[segment];
		r_table_path += (r_table_path.is_empty() ? "" : ".") + TOML::escape_table_name(segment);
	}
	return node.get_type() == Variant::DICTIONARY;
}

Variant TOMLTreeAdapter::_get_root() const {
	const Ref<TOML> toml = resource;
	return toml.is_valid() ? toml->get_data() : Variant();
}

void TOMLTreeAdapter::_decorate(Entry &r_entry, int p_depth) const {
	// The parsed data does not tell `[server]` from an inline table, so both are tables.
	if (r_entry.data.get_type() == Variant::DICTIONARY) {
		r_entry.type = TTR("Table");
	} else if (is_array_of_tables(r_entry.data)) {
		r_entry.type = TTR("Array of Tables");
	}
}

void TOMLTreeAdapter::_commit() {
	Ref<TOML> toml = resource;
	ERR_FAIL_COND(toml.is_null());
	toml->set_data(toml->get_data());
}

String TOMLTreeAdapter::format_path(const PackedStringArray &p_path) const {
	String text;
	String list_text; // The text before the last index into an array of tables.
	Variant node = _get_root();
	for (const String &segment : p_path) {
		list_text = String();
		if (node.get_type() == Variant::ARRAY) {
			if (is_array_of_tables(node)) {
				list_text = text;
			}
			text += "[" + segment + "]";
		} else {
			bool bare = !segment.is_empty();
			for (int i = 0; i < segment.length() && bare; i++) {
				const char32_t c = segment[i];
				bare = is_ascii_alphanumeric_char(c) || c == U'_' || c == U'-';
			}
			text += (text.is_empty() ? "" : ".") + (bare ? segment : "\"" + segment.c_escape() + "\"");
		}
		Variant child;
		node = _get_child(node, segment, child) ? child : Variant();
	}
	// A table or an array of tables as its header names it (#824, decisions of 2026-12-15): `[stats.knight]`,
	// `[[unit]]`, and the second table of that array `[[unit]][1]`.
	if (p_path.is_empty()) {
		return text;
	}
	if (is_array_of_tables(node)) {
		return "[[" + text + "]]";
	}
	if (node.get_type() == Variant::DICTIONARY) {
		return list_text.is_empty() ? "[" + text + "]" : "[[" + list_text + "]][" + p_path[p_path.size() - 1] + "]";
	}
	return text;
}

PackedInt32Array TOMLTreeAdapter::get_value_types(const PackedStringArray &p_path) const {
	return make_types({ Variant::BOOL, Variant::INT, Variant::FLOAT, Variant::STRING, Variant::ARRAY, Variant::DICTIONARY });
}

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

bool TOMLTreeAdapter::_find_table_lines(const String &p_text, const PackedStringArray &p_path, int &r_from, int &r_to) const {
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

bool TOMLTreeAdapter::_reads_as_edited(const String &p_text) const {
	const Ref<TOML> toml = resource;
	Dictionary data;
	String error;
	int line = 0;
	int column = 0;
	return toml.is_valid() && TOMLText::parse(p_text, data, error, line, column) == OK && Variant(data) == toml->get_data();
}

Error TOMLTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Ref<TOML> toml = resource;
	const String old_text = toml.is_valid() ? toml->get_parsed_text() : String();
	const bool had_comment = _text_has_comment();
	const Error err = _set_value(p_path, p_value);
	if (err != OK || old_text.is_empty()) {
		return err;
	}
	// The value as TOML writes it after `key = `; then only that text is replaced (#824).
	Ref<TOML> encoder;
	encoder.instantiate();
	Dictionary single;
	single["v"] = p_value;
	encoder->set_data(single);
	const String value_text = encoder->encode_to_text().strip_edges().trim_prefix("v").strip_edges().trim_prefix("=").strip_edges();
	Vector<Vector2i> spans;
	int from = 0;
	int to = -1;
	if (!_find_table_lines(old_text, parent_of(p_path), from, to)) {
		from = 0;
		to = -1;
	}
	_find_key_value_spans(old_text, p_path[p_path.size() - 1], true, from, to, spans);
	String text;
	if (_patch_value(old_text, spans, value_text, text)) {
		toml->parse(text, true);
		return OK;
	}
	if (!rewrite_allowed) {
		toml->parse(old_text, true); // Nothing changes: the dock asks first.
		return ERR_SKIP;
	}
	if (had_comment) {
		_set_lost_notice(); // The edit writes the data again: the comments are lost.
	}
	return OK;
}

Error TOMLTreeAdapter::_set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Variant node;
	if (p_path.is_empty() || !_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_value.get_type() == Variant::NIL) {
		return ERR_INVALID_PARAMETER; // TOML has no null.
	}
	String table_path;
	if (!_get_table_path(parent_of(p_path), table_path)) {
		return DataTreeAdapter::set_value(p_path, p_value); // Inside an array of tables.
	}
	Ref<TOML> toml = resource;
	toml->set_value(table_path, p_path[p_path.size() - 1], p_value);
	return OK;
}

Error TOMLTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	const bool had_comment = _text_has_comment();
	const Error err = _add_value(p_path, p_key, p_value);
	if (err == OK && had_comment) {
		_set_lost_notice();
	}
	return err;
}

Error TOMLTreeAdapter::_add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	if (p_value.get_type() == Variant::NIL) {
		return ERR_INVALID_PARAMETER;
	}
	String table_path;
	if (p_key.is_empty() || !_get_table_path(p_path, table_path)) {
		return DataTreeAdapter::add_value(p_path, p_key, p_value);
	}
	Ref<TOML> toml = resource;
	if (toml->has_table_key(table_path, p_key)) {
		return ERR_ALREADY_EXISTS;
	}
	toml->set_value(table_path, p_key, p_value);
	return OK;
}

Error TOMLTreeAdapter::remove(const PackedStringArray &p_path) {
	const bool had_comment = _text_has_comment();
	const Error err = _remove(p_path);
	if (err == OK && had_comment) {
		_set_lost_notice();
	}
	return err;
}

Error TOMLTreeAdapter::_remove(const PackedStringArray &p_path) {
	Variant node;
	if (p_path.is_empty() || !_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	String table_path;
	if (!_get_table_path(parent_of(p_path), table_path)) {
		return DataTreeAdapter::remove(p_path);
	}
	Ref<TOML> toml = resource;
	const String key = p_path[p_path.size() - 1];
	if (node.get_type() == Variant::DICTIONARY) {
		toml->erase_table((table_path.is_empty() ? String() : table_path + ".") + TOML::escape_table_name(key));
	} else {
		toml->erase_table_key(table_path, key);
	}
	return OK;
}
