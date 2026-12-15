/**************************************************************************/
/*  data_text_edit.cpp                                                    */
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

#include "data_text_edit.h"

#include "core/io/file_access.h"
#include "core/io/number_text.h"
#include "editor/data/data_serialize_backend.h"

int DataTextEdit::index_of(const String &p_segment, int p_size) {
	if (!p_segment.is_valid_int()) {
		return -1;
	}
	const int64_t index = NumberText::to_int(p_segment);
	return index >= 0 && index < p_size ? (int)index : -1;
}

bool DataTextEdit::parse(const Dictionary &p_edit, Edit &r_edit) {
	if (!p_edit.has("action") || p_edit["action"].get_type() != Variant::STRING) {
		return false;
	}
	r_edit.action = p_edit["action"];
	r_edit.path = p_edit.has("path") ? PackedStringArray(p_edit["path"]) : PackedStringArray();
	r_edit.key = p_edit.has("key") ? String(p_edit["key"]) : String();
	r_edit.value = p_edit.has("value") ? p_edit["value"] : Variant();
	r_edit.index = p_edit.has("index") ? int(p_edit["index"]) : -1;
	return true;
}

static bool _find_child(const Variant &p_parent, const String &p_segment, Variant &r_key) {
	if (p_parent.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_parent;
		for (const Variant &key : dictionary.get_key_list()) {
			if (String(key) == p_segment) {
				r_key = key;
				return true;
			}
		}
		return false;
	}
	if (p_parent.get_type() == Variant::ARRAY) {
		const int index = DataTextEdit::index_of(p_segment, Array(p_parent).size());
		r_key = index;
		return index >= 0;
	}
	return false;
}

static bool _resolve(const Variant &p_root, const PackedStringArray &p_path, int p_count, Variant &r_node) {
	r_node = p_root;
	for (int i = 0; i < p_count; i++) {
		Variant key;
		if (!_find_child(r_node, p_path[i], key)) {
			return false;
		}
		r_node = r_node.get_type() == Variant::DICTIONARY ? Dictionary(r_node)[key] : Array(r_node)[int(key)];
	}
	return true;
}

static void _move_key(Dictionary &r_dictionary, const Variant &p_key, int p_index) {
	Vector<Variant> keys;
	for (const Variant &key : r_dictionary.get_key_list()) {
		keys.push_back(key);
	}
	int from = 0;
	for (int i = 0; i < keys.size(); i++) {
		if (keys[i] == p_key) {
			from = i;
		}
	}
	const Variant moved = keys[from];
	keys.remove_at(from);
	keys.insert(CLAMP(p_index, 0, keys.size()), moved);
	Dictionary copy = r_dictionary.duplicate();
	r_dictionary.clear();
	for (const Variant &key : keys) {
		r_dictionary[key] = copy[key];
	}
}

Error DataTextEdit::apply(Variant &r_tree, const Edit &p_edit) {
	const PackedStringArray &path = p_edit.path;
	if (p_edit.action == "set_value" && path.is_empty()) {
		r_tree = p_edit.value;
		return OK;
	}
	const bool adds = p_edit.action == "add_value" || p_edit.action == "add_container";
	Variant parent;
	if (!_resolve(r_tree, path, adds ? path.size() : path.size() - 1, parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (adds) {
		Variant value = p_edit.value;
		if (p_edit.action == "add_container" && value.get_type() == Variant::NIL) {
			value = p_edit.key.is_empty() ? Variant(Array()) : Variant(Dictionary());
		}
		if (parent.get_type() == Variant::DICTIONARY) {
			Dictionary dictionary = parent;
			Variant existing;
			if (p_edit.key.is_empty()) {
				return ERR_INVALID_PARAMETER;
			}
			if (_find_child(dictionary, p_edit.key, existing)) {
				return ERR_ALREADY_EXISTS;
			}
			dictionary[p_edit.key] = value;
			if (p_edit.index >= 0) {
				_move_key(dictionary, p_edit.key, p_edit.index);
			}
			return OK;
		}
		if (parent.get_type() == Variant::ARRAY) {
			Array array = parent;
			if (p_edit.index >= 0 && p_edit.index < array.size()) {
				array.insert(p_edit.index, value);
			} else {
				array.push_back(value);
			}
			return OK;
		}
		return ERR_INVALID_PARAMETER;
	}
	if (path.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	Variant key;
	if (!_find_child(parent, path[path.size() - 1], key)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (parent.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = parent;
		if (p_edit.action == "set_value") {
			dictionary[key] = p_edit.value;
		} else if (p_edit.action == "remove") {
			dictionary.erase(key);
		} else if (p_edit.action == "move") {
			_move_key(dictionary, key, p_edit.index);
		} else if (p_edit.action == "rename") {
			Variant existing;
			if (p_edit.key.is_empty() || (p_edit.key != String(key) && _find_child(dictionary, p_edit.key, existing))) {
				return p_edit.key.is_empty() ? ERR_INVALID_PARAMETER : ERR_ALREADY_EXISTS;
			}
			const Dictionary copy = dictionary.duplicate();
			dictionary.clear();
			for (const Variant &other : copy.get_key_list()) {
				dictionary[other == key ? Variant(p_edit.key) : other] = copy[other];
			}
		} else {
			return ERR_INVALID_PARAMETER;
		}
		return OK;
	}
	Array array = parent;
	const int index = key;
	if (p_edit.action == "set_value") {
		array[index] = p_edit.value;
	} else if (p_edit.action == "remove") {
		array.remove_at(index);
	} else if (p_edit.action == "move") {
		const Variant moved = array[index];
		array.remove_at(index);
		array.insert(CLAMP(p_edit.index, 0, array.size()), moved);
	} else {
		return ERR_INVALID_PARAMETER; // A list has no keys to rename.
	}
	return OK;
}

// The last name of a YAML or TOML key text (`"a b"`, `a.b` in TOML), unquoted.
static String _key_name(const String &p_key, bool p_toml) {
	String key = p_key.strip_edges();
	if (p_toml) {
		char32_t quote = 0;
		int last_dot = -1;
		for (int i = 0; i < key.length(); i++) {
			if (quote == 0 && (key[i] == '"' || key[i] == '\'')) {
				quote = key[i];
			} else if (quote != 0 && key[i] == quote) {
				quote = 0;
			} else if (quote == 0 && key[i] == '.') {
				last_dot = i;
			}
		}
		key = key.substr(last_dot + 1).strip_edges();
	}
	if (key.length() >= 2 && (key[0] == '"' || key[0] == '\'') && key[key.length() - 1] == key[0]) {
		key = key.substr(1, key.length() - 2);
		return key.contains_char('\\') ? key.c_unescape() : key;
	}
	return key;
}

void DataTextEdit::find_key_value_spans(const String &p_text, const String &p_key, bool p_toml, int p_from_line, int p_to_line, Vector<Vector2i> &r_spans) {
	int line = 0;
	for (int start = 0; start <= p_text.length() && (p_to_line < 0 || line <= p_to_line); line++) {
		int end = p_text.find_char('\n', start);
		end = end < 0 ? p_text.length() : end;
		if (line >= p_from_line) {
			int at = start;
			while (at < end && (p_text[at] == ' ' || p_text[at] == '\t')) {
				at++;
			}
			while (!p_toml && at + 1 < end && p_text[at] == '-' && p_text[at + 1] == ' ') { // A YAML list item: `- key: value`.
				at += 2;
				while (at < end && p_text[at] == ' ') {
					at++;
				}
			}
			// The separator outside quotes: `:` followed by a space or the end (YAML), `=` (TOML).
			char32_t quote = 0;
			int separator = -1;
			for (int i = at; i < end && separator < 0; i++) {
				const char32_t c = p_text[i];
				if (quote == 0 && (c == '"' || c == '\'')) {
					quote = c;
				} else if (quote != 0 && c == quote) {
					quote = 0;
				} else if (quote == 0 && (c == '#' || (p_toml && c == '['))) {
					break;
				} else if (quote == 0 && (p_toml ? c == '=' : (c == ':' && (i + 1 == end || p_text[i + 1] == ' ' || p_text[i + 1] == '\r')))) {
					separator = i;
				}
			}
			if (separator > at && _key_name(p_text.substr(at, separator - at), p_toml) == p_key) {
				int from = separator + 1;
				while (from < end && (p_text[from] == ' ' || p_text[from] == '\t')) {
					from++;
				}
				// The value ends before a comment (`#` after a space, outside quotes and brackets) or the line end.
				int to = from;
				quote = 0;
				int depth = 0;
				for (int i = from; i < end; i++) {
					const char32_t c = p_text[i];
					if (quote != 0) {
						if (c == '\\' && quote == '"') {
							i++;
						} else if (c == quote) {
							quote = 0;
						}
					} else if (c == '"' || c == '\'') {
						quote = c;
					} else if (c == '[' || c == '{') {
						depth++;
					} else if (c == ']' || c == '}') {
						depth--;
					} else if (c == '#' && depth <= 0 && i > from && (p_text[i - 1] == ' ' || p_text[i - 1] == '\t')) {
						break;
					}
					if (c != ' ' && c != '\t' && c != '\r') {
						to = i + 1;
					}
				}
				if (to > from) {
					r_spans.push_back(Vector2i(from, to));
				}
			}
		}
		start = end + 1;
	}
}

bool DataTextEdit::patch_value(const String &p_format, const String &p_text, const Vector<Vector2i> &p_spans, const String &p_value_text, const Variant &p_expected, const Ref<Resource> &p_options, String &r_text) {
	if (p_text.length() > MAX_PATCH_SIZE || p_value_text.contains_char('\n')) {
		return false;
	}
	// Every span is a parse of the whole text: at least MAX_VALUE_SPANS tries, more for a small text (a long list of elements).
	const int tries = MAX(MAX_VALUE_SPANS, int(MAX_PATCH_SIZE * 8 / MAX(p_text.length(), 1)));
	for (int i = 0; i < MIN(p_spans.size(), tries); i++) {
		const Vector2i span = p_spans[i];
		const String text = p_text.substr(0, span.x) + p_value_text + p_text.substr(span.y);
		if (get_tree_from_text(p_format, text, p_options) == p_expected) {
			r_text = text;
			return true;
		}
	}
	return false;
}

static Ref<DataResult> _unavailable(const String &p_format) {
	return DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" is not compiled in.", p_format));
}

Ref<DataResult> DataTextEdit::read_file(const String &p_format, const String &p_path, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return _unavailable(p_format);
	}
	const Ref<DataResult> result = DataSerializeBackend::read_plain(*format, p_path, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format));
	return result.is_valid() ? result : _unavailable(p_format);
}

Ref<DataResult> DataTextEdit::write_file(const String &p_format, const String &p_path, const Variant &p_values, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return _unavailable(p_format);
	}
	const Ref<DataResult> result = DataSerializeBackend::write_plain(*format, p_path, p_values, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format));
	return result.is_valid() ? result : _unavailable(p_format);
}

Ref<DataResult> DataTextEdit::write_text(const String &p_format, const Variant &p_values, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return _unavailable(p_format);
	}
	const Ref<DataResult> result = DataSerializeBackend::write_plain_text(*format, p_values, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format));
	return result.is_valid() ? result : _unavailable(p_format);
}

Variant DataTextEdit::get_tree_from_text(const String &p_format, const String &p_text, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return Variant();
	}
	const Ref<DataResult> result = DataSerializeBackend::read_plain_text(*format, p_text, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format));
	return result.is_valid() && result->is_ok() ? result->get_value() : Variant();
}

Variant DataTextEdit::get_tree(const String &p_format, const String &p_path, const Ref<Resource> &p_options) {
	if (!FileAccess::exists(p_path)) {
		return Variant();
	}
	return get_tree_from_text(p_format, FileAccess::get_file_as_string(p_path), p_options);
}

Ref<Resource> DataTextEdit::create_options(const String &p_format) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	return format ? DataSerializeBackend::create_options(*format) : Ref<Resource>();
}

Ref<DataResult> DataTextEdit::rewrite(const String &p_format, const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	Edit edit;
	if (!format || !parse(p_edit, edit)) {
		return format ? DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.") : _unavailable(p_format);
	}
	const Ref<Resource> options = p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format);
	const Ref<DataResult> read = DataSerializeBackend::read_plain_text(*format, p_text, options);
	if (read.is_null() || !read->is_ok()) {
		return read.is_valid() ? read : _unavailable(p_format);
	}
	Variant tree = read->get_value();
	const Error err = apply(tree, edit);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("The edit \"%s\" does not fit the tree.", edit.action));
	}
	const Ref<DataResult> written = DataSerializeBackend::write_plain_text(*format, tree, options);
	return written.is_valid() ? written : _unavailable(p_format);
}
