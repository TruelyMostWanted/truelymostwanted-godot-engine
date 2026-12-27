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
#include "core/templates/hash_map.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/editor_data_formats.h"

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
				// The value ends before a comment (`#` outside quotes and brackets, in YAML after a space) or the line end.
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
					} else if (c == '#' && depth <= 0 && i > from && (p_toml || p_text[i - 1] == ' ' || p_text[i - 1] == '\t')) {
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
		if (get_shared_tree(p_format, text, p_options) == p_expected) {
			r_text = text;
			return true;
		}
	}
	return false;
}

// INI reads a text without a target type as a list of records (a section is a record, its name is lost); a Dictionary as the
// target type reads the whole text as one tree: the sections keep their names.
static HashMap<String, DataTextEdit::TreeReader> tree_readers;

static Variant _tree_type(const String &p_format) {
	return p_format == "INI" ? Variant(int(Variant::DICTIONARY)) : Variant();
}

// The plain tree of the whole text. Null when the format has no Deserializer.
static Ref<DataResult> _read_tree(const DataSerializeBackend::Format &p_format, const String &p_name, const String &p_text, const Ref<Resource> &p_options) {
	if (const DataTextEdit::TreeReader *reader = tree_readers.getptr(p_name)) {
		return (*reader)(p_text);
	}
	return DataSerializeBackend::read_plain_text(p_format, p_text, p_options, _tree_type(p_name));
}

void DataTextEdit::set_tree_reader(const String &p_format, TreeReader p_reader) {
	if (p_reader) {
		tree_readers[p_format] = p_reader;
	} else {
		tree_readers.erase(p_format);
	}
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
	const Ref<DataResult> result = _read_tree(*format, p_format, p_text, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format));
	return result.is_valid() && result->is_ok() ? result->get_value() : Variant();
}

Variant DataTextEdit::get_shared_tree(const String &p_format, const String &p_text, const Ref<Resource> &p_options) {
	const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format(p_format) : Ref<EditorDataFormat>();
	return format.is_valid() ? format->get_shared_tree(p_text, p_options) : get_tree_from_text(p_format, p_text, p_options);
}

Ref<DataResult> DataTextEdit::check_text(const String &p_format, const String &p_text, const Ref<Resource> &p_options) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return _unavailable(p_format);
	}
	const Ref<DataResult> result = DataSerializeBackend::read_plain_text(*format, p_text, p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format), _tree_type(p_format));
	if (result.is_null()) {
		return _unavailable(p_format);
	}
	return DataResult::create(Variant(), result->get_error(), result->get_error_message(), result->get_error_line(), result->get_error_column(), result->get_error_variable(), result->get_warnings());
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

bool DataTextEdit::group_by_record(const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, LocalVector<Vector2i> &r_groups) {
	const int depth = p_container.size();
	String record;
	for (int i = 0; i < p_edits.size(); i++) {
		const PackedStringArray path = p_edits[i]["path"];
		const String action = p_edits[i]["action"];
		const bool adds = action == "add_value" || action == "add_container";
		if (path.size() != (adds ? depth + 1 : depth + 2)) {
			return false;
		}
		for (int j = 0; j < depth; j++) {
			if (path[j] != p_container[j]) {
				return false;
			}
		}
		if (r_groups.is_empty() || path[depth] != record) {
			record = path[depth];
			r_groups.push_back(Vector2i(i, i));
		} else {
			r_groups[r_groups.size() - 1].y = i;
		}
	}
	return !r_groups.is_empty();
}

Ref<DataResult> DataTextEdit::rewrite(const String &p_format, const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, const Variant &p_tree) {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(p_format);
	if (!format) {
		return _unavailable(p_format);
	}
	LocalVector<Edit> edits;
	for (const Dictionary &source : p_edits) {
		Edit edit;
		if (!parse(source, edit)) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.");
		}
		edits.push_back(edit);
	}
	const Ref<Resource> options = p_options.is_valid() ? p_options : DataSerializeBackend::create_options(*format);
	Variant tree = p_tree.get_type() == Variant::NIL ? get_shared_tree(p_format, p_text, p_options) : p_tree;
	if (tree.get_type() == Variant::NIL) {
		const Ref<DataResult> read = _read_tree(*format, p_format, p_text, options); // Its error.
		if (read.is_null() || !read->is_ok()) {
			return read.is_valid() ? read : _unavailable(p_format);
		}
		tree = read->get_value();
	} else {
		tree = tree.duplicate(true);
	}
	for (const Edit &edit : edits) {
		const Error err = apply(tree, edit);
		if (err != OK) {
			return DataResult::create(Variant(), err, vformat("The edit \"%s\" does not fit the tree.", edit.action));
		}
	}
	const Ref<DataResult> written = DataSerializeBackend::write_plain_text(*format, tree, options);
	return written.is_valid() ? written : _unavailable(p_format);
}

// A line cut at the comment after its value, with the white space outside quotes removed: two lines that read the same give the
// same text.
static String _line_key(const String &p_line, DataTextEdit::CommentStyle p_style) {
	String key;
	char32_t quote = 0;
	char32_t previous = ' ';
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (quote != 0) {
			key += c;
			if (c == '\\' && i + 1 < p_line.length() && p_style != DataTextEdit::COMMENTS_XML) {
				key += p_line[++i];
			} else if (c == quote) {
				quote = 0;
				if (p_style == DataTextEdit::COMMENTS_INI) {
					key = key.substr(0, key.length() - 1);
				}
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
			if (p_style != DataTextEdit::COMMENTS_INI) {
				key += c; // INI writes a value without quotes where it can: `a="b"` and `a=b` read the same.
			}
		} else if ((p_style == DataTextEdit::COMMENTS_SEMICOLON && c == ';') ||
				(p_style == DataTextEdit::COMMENTS_INI && (c == ';' || c == '#')) ||
				(p_style == DataTextEdit::COMMENTS_HASH && c == '#' && previous <= ' ')) {
			break;
		} else if (c > ' ') {
			key += c;
		}
		previous = c;
	}
	return key;
}

// Which lines are no data: blank lines and comment lines.
static LocalVector<bool> _free_lines(const Vector<String> &p_lines, DataTextEdit::CommentStyle p_style) {
	LocalVector<bool> result;
	bool in_comment = false;
	for (const String &line : p_lines) {
		const String text = line.strip_edges();
		bool free = text.is_empty();
		if (p_style == DataTextEdit::COMMENTS_XML) {
			if (in_comment) {
				free = true;
				in_comment = !text.contains("-->");
			} else if (text.begins_with("<!--") && (!text.contains("-->") || text.ends_with("-->"))) {
				free = true;
				in_comment = !text.contains("-->");
			}
		} else if (p_style == DataTextEdit::COMMENTS_SEMICOLON) {
			free = free || text.begins_with(";");
		} else if (p_style == DataTextEdit::COMMENTS_INI) {
			free = free || text.begins_with(";") || text.begins_with("#");
		} else {
			free = free || text.begins_with("#");
		}
		result.push_back(free);
	}
	return result;
}

static String _indent_of(const String &p_line) {
	return p_line.substr(0, p_line.length() - p_line.strip_edges(true, false).length());
}

static constexpr int64_t MAX_MATCH_TABLE = 4 * 1024 * 1024; // Entries; two texts with more lines that differ are divided.

// Adds the pairs (old line, new line) of the lines that read the same between p_from and p_to, in order.
static void _match_lines(const LocalVector<int> &p_old, const LocalVector<int> &p_new, Vector2i p_from, Vector2i p_to, LocalVector<Vector2i> &r_pairs) {
	while (p_from.x < p_to.x && p_from.y < p_to.y && p_old[p_from.x] == p_new[p_from.y]) {
		r_pairs.push_back(p_from);
		p_from += Vector2i(1, 1);
	}
	const auto is_large = [&]() {
		return int64_t(p_to.x - p_from.x + 1) * (p_to.y - p_from.y + 1) > MAX_MATCH_TABLE;
	};
	// Only a long text is cut at its end too: among equal lines the table takes the first ones.
	int tail = 0;
	while (p_from.x < p_to.x && p_from.y < p_to.y && (tail > 0 || is_large()) && p_old[p_to.x - 1] == p_new[p_to.y - 1]) {
		p_to -= Vector2i(1, 1);
		tail++;
	}
	const int n = p_to.x - p_from.x;
	const int m = p_to.y - p_from.y;
	if (n > 0 && m > 0 && !is_large()) {
		// Longest common run.
		LocalVector<int> table;
		table.resize_initialized((n + 1) * (m + 1));
		for (int i = n - 1; i >= 0; i--) {
			for (int j = m - 1; j >= 0; j--) {
				table[i * (m + 1) + j] = p_old[p_from.x + i] == p_new[p_from.y + j] ? table[(i + 1) * (m + 1) + j + 1] + 1 : MAX(table[(i + 1) * (m + 1) + j], table[i * (m + 1) + j + 1]);
			}
		}
		for (int i = 0, j = 0; i < n && j < m;) {
			if (p_old[p_from.x + i] == p_new[p_from.y + j]) {
				r_pairs.push_back(p_from + Vector2i(i, j));
				i++;
				j++;
			} else if (table[(i + 1) * (m + 1) + j] >= table[i * (m + 1) + j + 1]) {
				i++;
			} else {
				j++;
			}
		}
	} else if (n > 0 && m > 0) {
		// Too large for a table: the lines that are in both texts exactly once divide it, each part is matched on its own.
		HashMap<int, Vector2i> once; // Key -> its line in both texts (-1: none, -2: more than one).
		for (int i = p_from.x; i < p_to.x; i++) {
			if (Vector2i *place = once.getptr(p_old[i])) {
				place->x = -2;
			} else {
				once.insert(p_old[i], Vector2i(i, -1));
			}
		}
		for (int j = p_from.y; j < p_to.y; j++) {
			if (Vector2i *place = once.getptr(p_new[j])) {
				place->y = place->y == -1 ? j : -2;
			}
		}
		// The longest run of them that is in order in both texts.
		LocalVector<Vector2i> lines;
		LocalVector<int> previous;
		LocalVector<int> ends; // Length - 1 -> the line that ends the best run of this length.
		for (int j = p_from.y; j < p_to.y; j++) {
			const Vector2i *place = once.getptr(p_new[j]);
			if (!place || place->x < 0 || place->y < 0) {
				continue;
			}
			int low = 0;
			int high = ends.size();
			while (low < high) {
				const int middle = (low + high) / 2;
				if (lines[ends[middle]].x < place->x) {
					low = middle + 1;
				} else {
					high = middle;
				}
			}
			previous.push_back(low > 0 ? ends[low - 1] : -1);
			if (low == (int)ends.size()) {
				ends.push_back(lines.size());
			} else {
				ends[low] = lines.size();
			}
			lines.push_back(*place);
		}
		LocalVector<Vector2i> run;
		for (int at = ends.is_empty() ? -1 : ends[ends.size() - 1]; at >= 0; at = previous[at]) {
			run.push_back(lines[at]);
		}
		for (int i = int(run.size()) - 1; i >= 0; i--) {
			_match_lines(p_old, p_new, p_from, run[i], r_pairs);
			r_pairs.push_back(run[i]);
			p_from = run[i] + Vector2i(1, 1);
		}
		if (!run.is_empty()) {
			_match_lines(p_old, p_new, p_from, p_to, r_pairs);
		}
	}
	for (int i = 0; i < tail; i++) {
		r_pairs.push_back(p_to + Vector2i(i, i));
	}
}

String DataTextEdit::merge_lines(const String &p_old, const String &p_new, CommentStyle p_style, bool p_reindent) {
	const bool crlf = p_old.contains("\r\n");
	Vector<String> old_lines = p_old.replace("\r\n", "\n").split("\n");
	Vector<String> new_lines = p_new.replace("\r\n", "\n").split("\n");
	const bool final_break = p_new.ends_with("\n");
	if (!old_lines.is_empty() && old_lines[old_lines.size() - 1].is_empty()) {
		old_lines.remove_at(old_lines.size() - 1);
	}
	if (!new_lines.is_empty() && new_lines[new_lines.size() - 1].is_empty()) {
		new_lines.remove_at(new_lines.size() - 1);
	}
	const LocalVector<bool> old_free = _free_lines(old_lines, p_style);
	const LocalVector<bool> new_free = _free_lines(new_lines, p_style);
	// The data lines (indexes into the lines) of both texts.
	LocalVector<int> old_data;
	LocalVector<int> new_data;
	for (int i = 0; i < old_lines.size(); i++) {
		if (!old_free[i]) {
			old_data.push_back(i);
		}
	}
	for (int i = 0; i < new_lines.size(); i++) {
		if (!new_free[i]) {
			new_data.push_back(i);
		}
	}
	const int n = old_data.size();
	const int m = new_data.size();
	if (n == 0) {
		return String();
	}
	// Equal keys get equal numbers: comparing lines is then comparing numbers. The equal lines at the start (and at the end of a long
	// text, as in _match_lines()) need no key: a number of their own in both texts.
	int head = 0;
	while (head < MIN(n, m) && old_lines[old_data[head]] == new_lines[new_data[head]]) {
		head++;
	}
	int tail = 0;
	if (int64_t(n - head + 1) * (m - head + 1) > MAX_MATCH_TABLE) {
		while (head + tail < MIN(n, m) && old_lines[old_data[n - 1 - tail]] == new_lines[new_data[m - 1 - tail]]) {
			tail++;
		}
	}
	HashMap<String, int> numbers;
	const auto keys_of = [&](const Vector<String> &p_lines, const LocalVector<int> &p_data) {
		const int count = p_data.size();
		LocalVector<int> keys;
		keys.reserve(count);
		for (int i = 0; i < count; i++) {
			if (i < head) {
				keys.push_back(-1 - i);
			} else if (i >= count - tail) {
				keys.push_back(-1 - head - (count - 1 - i));
			} else {
				const String key = _line_key(p_lines[p_data[i]], p_style);
				const int *number = numbers.getptr(key);
				keys.push_back(number ? *number : numbers.insert(key, numbers.size())->value);
			}
		}
		return keys;
	};
	const LocalVector<int> old_keys = keys_of(old_lines, old_data);
	const LocalVector<int> new_keys = keys_of(new_lines, new_data);

	// The lines that read the same in both texts, in order (the lines of the edit do not match).
	LocalVector<Vector2i> anchors;
	_match_lines(old_keys, new_keys, Vector2i(0, 0), Vector2i(n, m), anchors);
	LocalVector<int> partner_of_new; // The old data line of a new data line, -1 without one.
	LocalVector<bool> old_taken;
	partner_of_new.resize(m);
	old_taken.resize(n);
	for (int j = 0; j < m; j++) {
		partner_of_new[j] = -1;
	}
	for (int i = 0; i < n; i++) {
		old_taken[i] = false;
	}
	for (const Vector2i &anchor : anchors) {
		partner_of_new[anchor.y] = anchor.x;
		old_taken[anchor.x] = true;
	}
	// A line that moved: the same text in another place.
	HashMap<int, Vector<int>> loose;
	for (int i = n - 1; i >= 0; i--) {
		if (!old_taken[i]) {
			loose[old_keys[i]].push_back(i);
		}
	}
	for (int j = 0; j < m; j++) {
		if (partner_of_new[j] < 0 && loose.has(new_keys[j]) && !loose[new_keys[j]].is_empty()) {
			Vector<int> &candidates = loose[new_keys[j]];
			partner_of_new[j] = candidates[candidates.size() - 1];
			old_taken[candidates[candidates.size() - 1]] = true;
			candidates.remove_at(candidates.size() - 1);
		}
	}
	// A changed line: the k-th line of the edit between two matched lines takes the place of the k-th line it replaces.
	anchors.push_back(Vector2i(n, m));
	Vector2i last(-1, -1);
	for (const Vector2i &anchor : anchors) {
		LocalVector<int> gap_old;
		LocalVector<int> gap_new;
		for (int i = last.x + 1; i < anchor.x; i++) {
			if (!old_taken[i]) {
				gap_old.push_back(i);
			}
		}
		for (int j = last.y + 1; j < anchor.y; j++) {
			if (partner_of_new[j] < 0) {
				gap_new.push_back(j);
			}
		}
		for (uint32_t k = 0; k < MIN(gap_old.size(), gap_new.size()); k++) {
			partner_of_new[gap_new[k]] = gap_old[k];
			old_taken[gap_old[k]] = true;
		}
		last = anchor;
	}

	// The comment and blank lines of a removed line stay: they go with the next line that stays (a comment outside the edit survives).
	LocalVector<bool> old_kept;
	LocalVector<bool> orphans_done;
	old_kept.resize(n);
	orphans_done.resize(n);
	for (int i = 0; i < n; i++) {
		old_kept[i] = old_taken[i];
		orphans_done[i] = false;
	}
	const auto run_start = [&](int p_data) {
		return p_data > 0 ? old_data[p_data - 1] + 1 : 0;
	};
	const auto orphans_end = [&](int p_data) {
		return old_data[p_data]; // All the lines above the removed line.
	};

	Vector<String> out;
	for (int j = 0; j < m; j++) {
		const String &new_line = new_lines[new_data[j]];
		const int partner = partner_of_new[j];
		if (partner < 0) {
			out.push_back(new_line);
			continue;
		}
		const int line = old_data[partner];
		int first = partner;
		while (first > 0 && !old_kept[first - 1]) {
			first--; // The lines before a removed line stay with the next line that stays.
		}
		for (int u = first; u < partner; u++) {
			for (int k = run_start(u); k < orphans_end(u) && !orphans_done[u]; k++) {
				out.push_back(old_lines[k]);
			}
			orphans_done[u] = true;
		}
		for (int k = run_start(partner); k < line; k++) {
			out.push_back(old_lines[k]); // The comment and blank lines above it.
		}
		if (old_keys[partner] != new_keys[j]) {
			out.push_back(new_line);
		} else if (p_reindent) {
			out.push_back(_indent_of(new_line) + old_lines[line].strip_edges(true, false));
		} else {
			out.push_back(old_lines[line]);
		}
	}
	int last_kept = n - 1;
	while (last_kept >= 0 && !old_kept[last_kept]) {
		last_kept--;
	}
	for (int u = last_kept + 1; u < n; u++) {
		for (int k = run_start(u); k < orphans_end(u) && !orphans_done[u]; k++) {
			out.push_back(old_lines[k]);
		}
	}
	for (int k = old_data[n - 1] + 1; k < old_lines.size(); k++) {
		out.push_back(old_lines[k]); // The lines after the last data line.
	}
	String text = String("\n").join(out);
	if (final_break || p_old.ends_with("\n")) {
		text += "\n";
	}
	return crlf ? text.replace("\n", "\r\n") : text;
}

Ref<DataResult> DataTextEdit::rewrite_keeping(const String &p_format, const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, CommentStyle p_style, bool p_reindent) {
	const Ref<DataResult> rewritten = rewrite(p_format, p_text, p_edits, p_options);
	if (rewritten.is_null() || !rewritten->is_ok()) {
		return rewritten;
	}
	const String text = rewritten->get_value();
	const String merged = merge_lines(p_text, text, p_style, p_reindent);
	if (!merged.is_empty() && (merged == text || get_shared_tree(p_format, merged, p_options) == get_tree_from_text(p_format, text, p_options))) {
		return DataResult::create(merged, OK);
	}
	PackedStringArray warnings;
	warnings.push_back("The comments and the formatting of the text could not be kept: the text was written again.");
	return DataResult::create(text, OK, String(), 0, 0, String(), warnings);
}
