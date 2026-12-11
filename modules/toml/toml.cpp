/**************************************************************************/
/*  toml.cpp                                                              */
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

#include "toml.h"

#include "toml_text.h"

#include "core/math/math_defs.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

static constexpr const char *TOML_KEY_TYPE = "$type";
static constexpr int TOML_MAX_DEPTH = TOMLText::MAX_DEPTH;

namespace {

/////////////////////////////////////////////////////////////////////////////
// Writer.

struct TOMLTextEmitter {
	String error;
	HashSet<const void *> stack;

	static bool is_bare_key(const String &p_key) {
		if (p_key.is_empty()) {
			return false;
		}
		for (int i = 0; i < p_key.length(); i++) {
			if (!TOMLText::is_bare_key_char(p_key[i])) {
				return false;
			}
		}
		return true;
	}

	static String escape_char(char32_t p_c) {
		return "\\u" + String::num_int64(p_c, 16, true).lpad(4, "0");
	}

	// Strings with line breaks become multi-line strings, except keys (p_allow_multiline false).
	static String quote(const String &p_text, bool p_allow_multiline = true) {
		const bool multiline = p_allow_multiline && p_text.contains_char('\n');
		String result = multiline ? "\"\"\"\n" : "\"";
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			switch (c) {
				case '"':
					result += "\\\"";
					break;
				case '\\':
					result += "\\\\";
					break;
				case '\n':
					result += multiline ? "\n" : "\\n";
					break;
				case '\t':
					result += multiline ? "\t" : "\\t";
					break;
				case '\r':
					result += "\\r";
					break;
				case '\b':
					result += "\\b";
					break;
				case '\f':
					result += "\\f";
					break;
				default:
					if (c < 0x20 || c == 0x7F) {
						result += escape_char(c);
					} else {
						result += c;
					}
					break;
			}
		}
		result += multiline ? "\"\"\"" : "\"";
		return result;
	}

	static String key(const Variant &p_key) {
		const String text = p_key;
		return is_bare_key(text) ? text : quote(text, false);
	}

	static String number(double p_value) {
		if (Math::is_nan(p_value)) {
			return "nan";
		}
		if (Math::is_inf(p_value)) {
			return p_value > 0 ? "inf" : "-inf";
		}
		const String text = String::num_scientific(p_value);
		if (text.contains_char('.') || text.contains_char('e') || text.contains_char('E')) {
			return text;
		}
		return text + ".0";
	}

	static bool is_table(const Variant &p_value) {
		return p_value.get_type() == Variant::DICTIONARY;
	}

	static bool is_table_array(const Variant &p_value) {
		if (p_value.get_type() != Variant::ARRAY) {
			return false;
		}
		const Array array = p_value;
		if (array.is_empty()) {
			return false;
		}
		for (int i = 0; i < array.size(); i++) {
			if (array[i].get_type() != Variant::DICTIONARY) {
				return false;
			}
		}
		return true;
	}

	bool enter(const void *p_id, const String &p_where) {
		if (stack.has(p_id)) {
			error = vformat("'%s' contains itself; cycles can't be written as TOML.", p_where);
			return false;
		}
		if (stack.size() >= uint32_t(TOML_MAX_DEPTH)) {
			error = vformat("'%s' is nested too deeply.", p_where);
			return false;
		}
		stack.insert(p_id);
		return true;
	}

	bool write_value(const Variant &p_value, const String &p_where, String &r_text);
	bool write_table(const Dictionary &p_table, const String &p_path, String &r_text);
};

bool TOMLTextEmitter::write_value(const Variant &p_value, const String &p_where, String &r_text) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			// TOML has no null (null keys of tables are left out; in arrays, null is written as "").
			r_text += "\"\"";
			return true;
		case Variant::BOOL:
			r_text += bool(p_value) ? "true" : "false";
			return true;
		case Variant::INT:
			r_text += itos(int64_t(p_value));
			return true;
		case Variant::FLOAT:
			r_text += number(double(p_value));
			return true;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			r_text += quote(String(p_value));
			return true;
		case Variant::DICTIONARY: {
			const Dictionary table = p_value;
			if (!enter(table.id(), p_where)) {
				return false;
			}
			if (table.is_empty()) {
				r_text += "{}";
			} else {
				r_text += "{ ";
				bool first = true;
				for (const KeyValue<Variant, Variant> &kv : table) {
					if (!first) {
						r_text += ", ";
					}
					first = false;
					r_text += key(kv.key) + " = ";
					if (!write_value(kv.value, p_where + "." + String(kv.key), r_text)) {
						return false;
					}
				}
				r_text += " }";
			}
			stack.erase(table.id());
			return true;
		}
		default:
			break;
	}
	if (p_value.is_array()) {
		const Array array = p_value;
		const bool shared = p_value.get_type() == Variant::ARRAY;
		if (shared && !enter(array.id(), p_where)) {
			return false;
		}
		r_text += "[";
		for (int i = 0; i < array.size(); i++) {
			if (i > 0) {
				r_text += ", ";
			}
			if (!write_value(array[i], p_where + "[" + itos(i) + "]", r_text)) {
				return false;
			}
		}
		r_text += "]";
		if (shared) {
			stack.erase(array.id());
		}
		return true;
	}
	error = vformat("'%s' has the type %s, which can't be written as TOML.", p_where, Variant::get_type_name(p_value.get_type()));
	return false;
}

bool TOMLTextEmitter::write_table(const Dictionary &p_table, const String &p_path, String &r_text) {
	const String where = p_path.is_empty() ? String("root") : p_path;
	if (!enter(p_table.id(), where)) {
		return false;
	}
	// Plain keys first: TOML does not allow keys of a table after the header of one of its sub-tables.
	for (const KeyValue<Variant, Variant> &kv : p_table) {
		// TOML has no null: a null key is left out, so it reads back as missing (not as "").
		if (is_table(kv.value) || is_table_array(kv.value) || kv.value.get_type() == Variant::NIL) {
			continue;
		}
		r_text += key(kv.key) + " = ";
		if (!write_value(kv.value, p_path.is_empty() ? String(kv.key) : p_path + "." + String(kv.key), r_text)) {
			return false;
		}
		r_text += "\n";
	}
	for (const KeyValue<Variant, Variant> &kv : p_table) {
		const String path = p_path.is_empty() ? key(kv.key) : p_path + "." + key(kv.key);
		if (is_table(kv.value)) {
			if (!r_text.is_empty()) {
				r_text += "\n";
			}
			r_text += "[" + path + "]\n";
			if (!write_table(kv.value, path, r_text)) {
				return false;
			}
		} else if (is_table_array(kv.value)) {
			const Array array = kv.value;
			if (!enter(array.id(), path)) {
				return false;
			}
			for (int i = 0; i < array.size(); i++) {
				if (!r_text.is_empty()) {
					r_text += "\n";
				}
				r_text += "[[" + path + "]]\n";
				if (!write_table(array[i], path, r_text)) {
					return false;
				}
			}
			stack.erase(array.id());
		}
	}
	stack.erase(p_table.id());
	return true;
}

} // namespace

/////////////////////////////////////////////////////////////////////////////
// TOML.

Error TOML::parse_text(const String &p_text, Dictionary &r_data, String &r_error, int &r_line, int &r_column) {
	return TOMLText::parse(p_text, r_data, r_error, r_line, r_column);
}

Error TOML::write_text(const Dictionary &p_data, String &r_text, String &r_error) {
	TOMLTextEmitter writer;
	String text;
	if (!writer.write_table(p_data, String(), text)) {
		r_error = writer.error;
		return ERR_INVALID_DATA;
	}
	r_text = text;
	return OK;
}

String TOML::get_marker_type(const String &p_text) {
	if (!p_text.contains(TOML_KEY_TYPE)) {
		return String(); // Fast path for plain TOML files.
	}
	Dictionary tree;
	String error;
	int line = 0;
	int column = 0;
	if (parse_text(p_text, tree, error, line, column) != OK) {
		return String();
	}
	const Variant type = tree.get(TOML_KEY_TYPE, Variant());
	if (type.get_type() != Variant::STRING || !ResourceTextSerializer::is_resource_type(type)) {
		return String();
	}
	return type;
}

Error TOML::write_resource(const Ref<Resource> &p_resource, const ResourceTextSerializer::Options &p_options, String &r_text, String &r_error) {
	Dictionary tree;
	const Error err = ResourceTextSerializer::encode_resource(p_resource, p_options, true, tree, r_error);
	if (err != OK) {
		return err;
	}
	return write_text(tree, r_text, r_error);
}

Error TOML::parse_resource(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	Dictionary tree;
	String error;
	int line = 0;
	int column = 0;
	if (parse_text(p_text, tree, error, line, column) != OK) {
		r_error = vformat("TOML parse error on line %d, column %d: %s", line, column, error);
		// Without a type hint and a type marker the file may belong to another loader.
		return (hint.is_empty() && !p_text.contains(TOML_KEY_TYPE)) ? ERR_FILE_UNRECOGNIZED : ERR_PARSE_ERROR;
	}
	if (hint.is_empty()) {
		const Variant type = tree.get(TOML_KEY_TYPE, Variant());
		if (type.get_type() != Variant::STRING || !ResourceTextSerializer::is_resource_type(type)) {
			r_error = vformat("The TOML has no key \"%s\" with a Resource type.", TOML_KEY_TYPE);
			return ERR_FILE_UNRECOGNIZED;
		}
	}
	return ResourceTextSerializer::decode_resource(tree, hint, r_resource, r_error);
}

Error TOML::_parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) {
	Dictionary parsed;
	const Error err = parse_text(p_text, parsed, r_error, r_line, r_column);
	r_data = parsed;
	return err;
}

Error TOML::_encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const {
	return write_text(p_data, r_text, r_error);
}

Vector<String> TOML::split_table_path(const String &p_path) {
	Vector<String> parts;
	if (p_path.is_empty()) {
		return parts;
	}
	String current;
	for (int i = 0; i < p_path.length(); i++) {
		const char32_t c = p_path[i];
		if (c == '\\' && i + 1 < p_path.length()) {
			current += p_path[i + 1];
			i++;
		} else if (c == '.') {
			parts.push_back(current);
			current = String();
		} else {
			current += c;
		}
	}
	parts.push_back(current);
	return parts;
}

String TOML::escape_table_name(const String &p_name) {
	return p_name.replace("\\", "\\\\").replace(".", "\\.");
}

bool TOML::_resolve_table(Dictionary p_root, const String &p_path, bool p_create, Dictionary &r_table) {
	Dictionary table = p_root;
	for (const String &part : split_table_path(p_path)) {
		Variant next = table.get(part, Variant());
		if (next.get_type() != Variant::DICTIONARY) {
			if (!p_create || next.get_type() != Variant::NIL) {
				return false;
			}
			next = Dictionary();
			table[part] = next;
		}
		table = next;
	}
	r_table = table;
	return true;
}

void TOML::_collect_tables(const Dictionary &p_table, const String &p_prefix, PackedStringArray &r_paths) {
	for (const KeyValue<Variant, Variant> &kv : p_table) {
		if (kv.value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String path = p_prefix.is_empty() ? escape_table_name(kv.key) : p_prefix + "." + escape_table_name(kv.key);
		r_paths.push_back(path);
		_collect_tables(kv.value, path, r_paths);
	}
}

void TOML::set_value(const String &p_table_path, const String &p_key, const Variant &p_value) {
	Dictionary table;
	if (p_value.get_type() == Variant::NIL) {
		// TOML has no null: null erases the key.
		if (_resolve_table(get_data(), p_table_path, false, table) && table.erase(p_key)) {
			_mark_data_changed();
		}
		return;
	}
	ERR_FAIL_COND_MSG(!_resolve_table(get_data(), p_table_path, true, table), vformat("\"%s\" is not a table path: a part of it is a value.", p_table_path));
	table[p_key] = p_value;
	_mark_data_changed();
}

Variant TOML::get_value(const String &p_table_path, const String &p_key, const Variant &p_default) const {
	Dictionary table;
	if (!_resolve_table(get_data(), p_table_path, false, table)) {
		return p_default;
	}
	return table.get(p_key, p_default);
}

bool TOML::has_table(const String &p_table_path) const {
	Dictionary table;
	return _resolve_table(get_data(), p_table_path, false, table);
}

bool TOML::has_table_key(const String &p_table_path, const String &p_key) const {
	Dictionary table;
	return _resolve_table(get_data(), p_table_path, false, table) && table.has(p_key);
}

PackedStringArray TOML::get_tables() const {
	PackedStringArray paths;
	_collect_tables(get_data(), String(), paths);
	return paths;
}

PackedStringArray TOML::get_table_keys(const String &p_table_path) const {
	PackedStringArray keys;
	Dictionary table;
	ERR_FAIL_COND_V_MSG(!_resolve_table(get_data(), p_table_path, false, table), keys, vformat("Cannot get keys from nonexistent table \"%s\".", p_table_path));
	for (const KeyValue<Variant, Variant> &kv : table) {
		keys.push_back(kv.key);
	}
	return keys;
}

void TOML::erase_table(const String &p_table_path) {
	const Vector<String> parts = split_table_path(p_table_path);
	ERR_FAIL_COND_MSG(parts.is_empty(), "The root table can't be erased; use clear() instead.");
	String parent_path;
	for (int i = 0; i < parts.size() - 1; i++) {
		parent_path += (i == 0 ? "" : ".") + escape_table_name(parts[i]);
	}
	Dictionary parent;
	const String &table_name = parts[parts.size() - 1];
	ERR_FAIL_COND_MSG(!_resolve_table(get_data(), parent_path, false, parent) || parent.get(table_name, Variant()).get_type() != Variant::DICTIONARY, vformat("Cannot erase nonexistent table \"%s\".", p_table_path));
	parent.erase(table_name);
	_mark_data_changed();
}

void TOML::erase_table_key(const String &p_table_path, const String &p_key) {
	Dictionary table;
	ERR_FAIL_COND_MSG(!_resolve_table(get_data(), p_table_path, false, table) || !table.has(p_key), vformat("Cannot erase nonexistent key \"%s\" from table \"%s\".", p_key, p_table_path));
	table.erase(p_key);
	_mark_data_changed();
}

TOML::TOML() {
	_get_data_ref() = Dictionary();
}

Dictionary TOML::parse_string(const String &p_text) {
	Dictionary result;
	String error;
	int line = 0;
	int column = 0;
	if (parse_text(p_text, result, error, line, column) != OK) {
		ERR_PRINT(vformat("TOML parse error on line %d, column %d: %s", line, column, error));
		return Dictionary();
	}
	return result;
}

String TOML::stringify(const Dictionary &p_data) {
	String text;
	String error;
	if (write_text(p_data, text, error) != OK) {
		ERR_PRINT(error);
		return String();
	}
	return text;
}

String TOML::serialize(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options) {
	String text;
	String error;
	if (write_resource(p_resource, ResourceTextSerializer::get_options(p_options), text, error) != OK) {
		ERR_PRINT(error);
		return String();
	}
	return text;
}

Ref<Resource> TOML::deserialize(const String &p_text, const StringName &p_type_hint, const Ref<SerializerOptions> &p_options) {
	// Reading has no options yet; the parameter matches ResourceTextSerializer.deserialize().
	Ref<Resource> resource;
	String error;
	if (parse_resource(p_text, p_type_hint, resource, error) != OK) {
		ERR_PRINT(error);
		return Ref<Resource>();
	}
	return resource;
}

void TOML::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "table_path", "key", "value"), &TOML::set_value);
	ClassDB::bind_method(D_METHOD("get_value", "table_path", "key", "default"), &TOML::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_table", "table_path"), &TOML::has_table);
	ClassDB::bind_method(D_METHOD("has_table_key", "table_path", "key"), &TOML::has_table_key);
	ClassDB::bind_method(D_METHOD("get_tables"), &TOML::get_tables);
	ClassDB::bind_method(D_METHOD("get_table_keys", "table_path"), &TOML::get_table_keys);
	ClassDB::bind_method(D_METHOD("erase_table", "table_path"), &TOML::erase_table);
	ClassDB::bind_method(D_METHOD("erase_table_key", "table_path", "key"), &TOML::erase_table_key);

	ClassDB::bind_static_method("TOML", D_METHOD("parse_string", "text"), &TOML::parse_string);
	ClassDB::bind_static_method("TOML", D_METHOD("stringify", "data"), &TOML::stringify);
	ClassDB::bind_static_method("TOML", D_METHOD("serialize", "resource", "options"), &TOML::serialize, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("TOML", D_METHOD("deserialize", "text", "type_hint", "options"), &TOML::deserialize, DEFVAL(StringName()), DEFVAL(Ref<SerializerOptions>()));
}
