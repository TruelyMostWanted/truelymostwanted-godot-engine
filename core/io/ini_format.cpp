/**************************************************************************/
/*  ini_format.cpp                                                        */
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

#include "ini_format.h"

#include "core/io/file_access_encrypted.h"
#include "core/io/json.h"
#include "core/io/key_value_scanner.h"
#include "core/io/number_text.h"
#include "core/io/resource_text_serializer.h"
#include "core/object/class_db.h"
#include "core/variant/variant_parser.h"

Error INI::parse_text(const String &p_text, Dictionary &r_data, String &r_error, int &r_line) {
	r_data = Dictionary();
	r_error = String();
	r_line = 0;
	LocalVector<ResourceTextSerializer::Section> sections;
	const Error err = INI::parse_sections(p_text, sections, r_error, &r_line);
	if (err != OK) {
		return err;
	}
	Dictionary result;
	for (const ResourceTextSerializer::Section &section : sections) {
		const Variant existing = result.get(section.first, Variant());
		if (existing.get_type() == Variant::DICTIONARY) {
			Dictionary keys = existing;
			keys.merge(section.second, true);
		} else {
			result[section.first] = section.second.duplicate();
		}
	}
	r_data = result;
	return OK;
}

Error INI::write_text(const Dictionary &p_data, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format, String &r_text, String &r_error) {
	const ResourceTextSerializer::Options options = ResourceTextSerializer::get_options(p_options, p_format);
	Vector<String> section_names;
	for (const KeyValue<Variant, Variant> &kv : p_data) {
		if (kv.value.get_type() != Variant::DICTIONARY) {
			r_error = vformat("The section \"%s\" must be a Dictionary of keys.", String(kv.key));
			return ERR_INVALID_DATA;
		}
		const String section_name = kv.key;
		if (section_name.contains_char('\n') || section_name.contains_char(']')) {
			r_error = vformat("\"%s\" is not a valid INI section name.", section_name);
			return ERR_INVALID_DATA;
		}
		section_names.push_back(section_name);
	}
	if (options.sort_keys) {
		section_names.sort();
	}

	String text;
	// Pass 0 writes the keys without a section (section ""), without a header; pass 1 the sections.
	bool first = true;
	for (int pass = 0; pass < 2; pass++) {
		for (const String &section_name : section_names) {
			if (section_name.is_empty() != (pass == 0)) {
				continue;
			}
			const Dictionary keys = p_data.get(section_name, Dictionary());
			if (pass == 0 && keys.is_empty()) {
				continue;
			}
			if (!first) {
				text += "\n";
			}
			first = false;
			if (pass == 1) {
				text += "[" + section_name + "]\n";
			}
			Vector<String> key_names;
			for (const KeyValue<Variant, Variant> &kv : keys) {
				key_names.push_back(kv.key);
			}
			if (options.sort_keys) {
				key_names.sort();
			}
			for (const String &key : key_names) {
				if (key.is_empty()) {
					r_error = vformat("The section \"%s\" has an empty key.", section_name);
					return ERR_INVALID_DATA;
				}
				text += key.property_name_encode() + "=" + INI::value_to_text(keys.get(key, Variant()), options.ini_plain_values) + "\n";
			}
		}
	}
	r_text = text;
	return OK;
}

Error INI::_parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) {
	Dictionary parsed;
	r_column = 0;
	const Error err = parse_text(p_text, parsed, r_error, r_line);
	r_data = parsed;
	return err;
}

Error INI::_encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const {
	return write_text(p_data, p_options, Ref<INI>(const_cast<INI *>(this)), r_text, r_error);
}

void INI::_get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("ini");
}

Dictionary INI::_get_sections_dictionary() const {
	return get_data();
}

void INI::set_value(const String &p_section, const String &p_key, const Variant &p_value) {
	Dictionary sections = _get_sections_dictionary();
	if (p_value.get_type() == Variant::NIL) {
		// Like ConfigFile: null erases the key, and the section once it is empty.
		if (!sections.has(p_section)) {
			return;
		}
		Dictionary keys = sections[p_section];
		keys.erase(p_key);
		if (keys.is_empty()) {
			sections.erase(p_section);
		}
	} else {
		if (!sections.has(p_section) || sections[p_section].get_type() != Variant::DICTIONARY) {
			sections[p_section] = Dictionary();
		}
		Dictionary keys = sections[p_section];
		keys[p_key] = p_value;
	}
	_mark_data_changed();
}

Variant INI::get_value(const String &p_section, const String &p_key, const Variant &p_default) const {
	const Dictionary sections = _get_sections_dictionary();
	const Variant keys = sections.get(p_section, Variant());
	if (keys.get_type() != Variant::DICTIONARY) {
		ERR_FAIL_COND_V_MSG(p_default.get_type() == Variant::NIL, Variant(), vformat("Couldn't find the given section \"%s\" and key \"%s\", and no default was given.", p_section, p_key));
		return p_default;
	}
	const Dictionary section_keys = keys;
	if (!section_keys.has(p_key)) {
		ERR_FAIL_COND_V_MSG(p_default.get_type() == Variant::NIL, Variant(), vformat("Couldn't find the given section \"%s\" and key \"%s\", and no default was given.", p_section, p_key));
		return p_default;
	}
	return section_keys[p_key];
}

bool INI::has_section(const String &p_section) const {
	return _get_sections_dictionary().has(p_section);
}

bool INI::has_section_key(const String &p_section, const String &p_key) const {
	const Variant keys = _get_sections_dictionary().get(p_section, Variant());
	if (keys.get_type() != Variant::DICTIONARY) {
		return false;
	}
	return Dictionary(keys).has(p_key);
}

PackedStringArray INI::get_sections() const {
	PackedStringArray result;
	for (const KeyValue<Variant, Variant> &kv : _get_sections_dictionary()) {
		result.push_back(kv.key);
	}
	return result;
}

PackedStringArray INI::get_section_keys(const String &p_section) const {
	PackedStringArray result;
	const Variant keys = _get_sections_dictionary().get(p_section, Variant());
	ERR_FAIL_COND_V_MSG(keys.get_type() != Variant::DICTIONARY, result, vformat("Cannot get keys from nonexistent section \"%s\".", p_section));
	for (const KeyValue<Variant, Variant> &kv : Dictionary(keys)) {
		result.push_back(kv.key);
	}
	return result;
}

void INI::erase_section(const String &p_section) {
	Dictionary sections = _get_sections_dictionary();
	ERR_FAIL_COND_MSG(!sections.has(p_section), vformat("Cannot erase nonexistent section \"%s\".", p_section));
	sections.erase(p_section);
	_mark_data_changed();
}

void INI::erase_section_key(const String &p_section, const String &p_key) {
	Dictionary sections = _get_sections_dictionary();
	const Variant keys = sections.get(p_section, Variant());
	ERR_FAIL_COND_MSG(keys.get_type() != Variant::DICTIONARY, vformat("Cannot erase key \"%s\" from nonexistent section \"%s\".", p_key, p_section));
	Dictionary section_keys = keys;
	ERR_FAIL_COND_MSG(!section_keys.has(p_key), vformat("Cannot erase nonexistent key \"%s\" from section \"%s\".", p_key, p_section));
	section_keys.erase(p_key);
	if (section_keys.is_empty()) {
		// Like ConfigFile: an empty section is erased.
		sections.erase(p_section);
	}
	_mark_data_changed();
}

Error INI::_load_from_file(Ref<FileAccess> p_file) {
	return parse(p_file->get_as_utf8_string());
}

Error INI::_save_to_file(Ref<FileAccess> p_file) {
	String save_text;
	String save_error;
	const Error err = get_save_text(save_text, save_error);
	ERR_FAIL_COND_V_MSG(err != OK, err, save_error);
	p_file->store_string(save_text);
	return OK;
}

Error INI::load_encrypted(const String &p_path, const Vector<uint8_t> &p_key) {
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (err != OK) {
		return err;
	}
	Ref<FileAccessEncrypted> fae;
	fae.instantiate();
	err = fae->open_and_parse(f, p_key, FileAccessEncrypted::MODE_READ);
	if (err != OK) {
		return err;
	}
	return _load_from_file(fae);
}

Error INI::load_encrypted_pass(const String &p_path, const String &p_password) {
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (err != OK) {
		return err;
	}
	Ref<FileAccessEncrypted> fae;
	fae.instantiate();
	err = fae->open_and_parse_password(f, p_password, FileAccessEncrypted::MODE_READ);
	if (err != OK) {
		return err;
	}
	return _load_from_file(fae);
}

Error INI::save_encrypted(const String &p_path, const Vector<uint8_t> &p_key) {
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (err != OK) {
		return err;
	}
	Ref<FileAccessEncrypted> fae;
	fae.instantiate();
	err = fae->open_and_parse(f, p_key, FileAccessEncrypted::MODE_WRITE_AES256);
	if (err != OK) {
		return err;
	}
	return _save_to_file(fae);
}

Error INI::save_encrypted_pass(const String &p_path, const String &p_password) {
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (err != OK) {
		return err;
	}
	Ref<FileAccessEncrypted> fae;
	fae.instantiate();
	err = fae->open_and_parse_password(f, p_password, FileAccessEncrypted::MODE_WRITE_AES256);
	if (err != OK) {
		return err;
	}
	return _save_to_file(fae);
}

Ref<ConfigFile> INI::to_config_file() const {
	Ref<ConfigFile> config;
	config.instantiate();
	for (const KeyValue<Variant, Variant> &section : _get_sections_dictionary()) {
		if (section.value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		for (const KeyValue<Variant, Variant> &key : Dictionary(section.value)) {
			if (key.value.get_type() != Variant::NIL) {
				config->set_value(section.key, key.key, key.value);
			}
		}
	}
	return config;
}

Error INI::from_config_file(const Ref<ConfigFile> &p_config) {
	ERR_FAIL_COND_V(p_config.is_null(), ERR_INVALID_PARAMETER);
	Dictionary sections;
	for (const String &section : p_config->get_sections()) {
		Dictionary keys;
		for (const String &key : p_config->get_section_keys(section)) {
			keys[key] = p_config->get_value(section, key);
		}
		sections[section] = keys;
	}
	set_data(sections);
	return OK;
}

Dictionary INI::parse_string(const String &p_text) {
	Dictionary result;
	String error;
	int line = 0;
	if (parse_text(p_text, result, error, line) != OK) {
		ERR_PRINT("INI parse error: " + error);
		return Dictionary();
	}
	return result;
}

String INI::stringify(const Dictionary &p_data, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	String text;
	String error;
	if (write_text(p_data, p_options, p_format, text, error) != OK) {
		ERR_PRINT(error);
		return String();
	}
	return text;
}

String INI::serialize(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	const ResourceTextSerializer *serializer = ResourceTextSerializer::get_singleton();
	ERR_FAIL_NULL_V(serializer, String());
	return serializer->serialize(p_resource, ResourceTextSerializer::FORMAT_INI, p_options, p_format);
}

Ref<Resource> INI::deserialize(const String &p_text, const StringName &p_type_hint, const Ref<SerializerOptions> &p_options, const Ref<INI> &p_format) {
	const ResourceTextSerializer *serializer = ResourceTextSerializer::get_singleton();
	ERR_FAIL_NULL_V(serializer, Ref<Resource>());
	return serializer->deserialize(p_text, ResourceTextSerializer::FORMAT_INI, p_type_hint, p_options, p_format);
}

INI::INI() {
	_get_data_ref() = Dictionary();
}

void INI::set_value_style(ValueSyntax p_style) {
	ERR_FAIL_INDEX(p_style, VALUE_SYNTAX_MAX);
	value_style = p_style;
	emit_changed();
}

void INI::set_list_separator(const String &p_separator) {
	ERR_FAIL_COND_MSG(p_separator.length() != 1, "The INI list separator must be one character.");
	list_separator = p_separator;
	emit_changed();
}

void INI::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value_style", "style"), &INI::set_value_style);
	ClassDB::bind_method(D_METHOD("get_value_style"), &INI::get_value_style);
	ClassDB::bind_method(D_METHOD("set_list_separator", "separator"), &INI::set_list_separator);
	ClassDB::bind_method(D_METHOD("get_list_separator"), &INI::get_list_separator);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value_style", PROPERTY_HINT_ENUM, "Plain,Godot Variant"), "set_value_style", "get_value_style");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "list_separator"), "set_list_separator", "get_list_separator");
	BIND_ENUM_CONSTANT(VALUE_SYNTAX_PLAIN);
	BIND_ENUM_CONSTANT(VALUE_SYNTAX_GODOT_VARIANT);
	BIND_ENUM_CONSTANT(VALUE_SYNTAX_MAX);

	ClassDB::bind_method(D_METHOD("set_value", "section", "key", "value"), &INI::set_value);
	ClassDB::bind_method(D_METHOD("get_value", "section", "key", "default"), &INI::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_section", "section"), &INI::has_section);
	ClassDB::bind_method(D_METHOD("has_section_key", "section", "key"), &INI::has_section_key);
	ClassDB::bind_method(D_METHOD("get_sections"), &INI::get_sections);
	ClassDB::bind_method(D_METHOD("get_section_keys", "section"), &INI::get_section_keys);
	ClassDB::bind_method(D_METHOD("erase_section", "section"), &INI::erase_section);
	ClassDB::bind_method(D_METHOD("erase_section_key", "section", "key"), &INI::erase_section_key);
	ClassDB::bind_method(D_METHOD("load_encrypted", "path", "key"), &INI::load_encrypted);
	ClassDB::bind_method(D_METHOD("load_encrypted_pass", "path", "password"), &INI::load_encrypted_pass);
	ClassDB::bind_method(D_METHOD("save_encrypted", "path", "key"), &INI::save_encrypted);
	ClassDB::bind_method(D_METHOD("save_encrypted_pass", "path", "password"), &INI::save_encrypted_pass);
	ClassDB::bind_method(D_METHOD("to_config_file"), &INI::to_config_file);
	ClassDB::bind_method(D_METHOD("from_config_file", "config"), &INI::from_config_file);

	ClassDB::bind_static_method("INI", D_METHOD("parse_string", "text"), &INI::parse_string);
	ClassDB::bind_static_method("INI", D_METHOD("stringify", "data", "options", "format"), &INI::stringify, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<INI>()));
	ClassDB::bind_static_method("INI", D_METHOD("serialize", "resource", "options", "format"), &INI::serialize, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<INI>()));
	ClassDB::bind_static_method("INI", D_METHOD("deserialize", "text", "type_hint", "options", "format"), &INI::deserialize, DEFVAL(StringName()), DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<INI>()));
}

/////////////////////////////////////////////////////////////////////////////
// INI value syntax.

static bool _ini_is_keyword(const String &p_text) {
	return p_text == "true" || p_text == "false" || p_text == "null" || p_text == "inf" || p_text == "-inf" || p_text == "inf_neg" || p_text == "nan";
}

static bool _ini_looks_like_constructor(const String &p_text) {
	const int open = p_text.find_char('(');
	return open > 0 && p_text.substr(0, open).is_valid_ascii_identifier();
}

// Values that the INI reader hands to VariantParser instead of keeping them as text.
static bool _ini_is_typed_syntax(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	const char32_t first = p_text[0];
	if (first == '"' || first == '[' || first == '{') {
		return true;
	}
	if (p_text.begins_with("&\"") || p_text.begins_with("^\"")) {
		return true;
	}
	return _ini_is_keyword(p_text) || p_text.is_valid_int() || p_text.is_valid_float() || _ini_looks_like_constructor(p_text);
}

static String _ini_quote(const String &p_text) {
	return "\"" + p_text.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t") + "\"";
}

static Variant _ini_parse_value(const String &p_raw) {
	const String text = p_raw.strip_edges();
	if (text.is_empty()) {
		return String();
	}
	if (text.is_valid_int() && NumberText::int_fits(text)) {
		return text.to_int();
	}
	if (text == "true") {
		return true;
	}
	if (text == "false") {
		return false;
	}
	if (text == "null") {
		return Variant();
	}
	if (text.is_valid_float()) {
		// A whole number beyond 64 bits is a float; beyond double (`1e999`) the value stays text (#721).
		double number = 0.0;
		if (NumberText::to_float(text, number)) {
			return number;
		}
		return text;
	}
	if (_ini_is_typed_syntax(text)) {
		VariantParser::StreamString stream;
		stream.s = text;
		String error;
		int line = 0;
		Variant value;
		if (VariantParser::parse(&stream, value, error, line) == OK) {
			return value;
		}
	}
	return text;
}

static String _ini_number(double p_value) {
	const String text = String::num_scientific(p_value);
	if (text.contains_char('.') || text.contains_char('e') || text.contains_char('n') || text.contains_char('i')) {
		return text;
	}
	return text + ".0";
}

// Variant syntax on one line (strings escaped), readable by ConfigFile.
static String _ini_variant_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::STRING:
			return _ini_quote(p_value);
		case Variant::ARRAY: {
			const Array array = p_value;
			String text = "[";
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					text += ", ";
				}
				text += _ini_variant_text(array[i]);
			}
			return text + "]";
		}
		case Variant::DICTIONARY: {
			const Dictionary dict = p_value;
			String text = "{";
			bool first = true;
			for (const KeyValue<Variant, Variant> &kv : dict) {
				if (!first) {
					text += ", ";
				}
				first = false;
				text += _ini_variant_text(kv.key) + ": " + _ini_variant_text(kv.value);
			}
			return text + "}";
		}
		default: {
			String text;
			VariantWriter::write_to_string(p_value, text, false);
			return text;
		}
	}
}

static bool _ini_plain_string_needs_quotes(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	if (p_text != p_text.strip_edges() || p_text.contains_char('\n') || p_text.contains_char('\r')) {
		return true;
	}
	return _ini_is_typed_syntax(p_text);
}

// Plain syntax: text without quotes, numbers, true/false, lists as "a, b". Containers that do not fit are written as JSON.
static String _ini_plain_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return "null";
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(p_value);
		case Variant::FLOAT:
			return _ini_number(p_value);
		case Variant::STRING: {
			const String text = p_value;
			return _ini_plain_string_needs_quotes(text) ? _ini_quote(text) : text;
		}
		case Variant::ARRAY: {
			const Array array = p_value;
			bool simple = true;
			for (int i = 0; i < array.size() && simple; i++) {
				const Variant &element = array[i];
				switch (element.get_type()) {
					case Variant::BOOL:
					case Variant::INT:
					case Variant::FLOAT:
						break;
					case Variant::STRING: {
						const String text = element;
						simple = !text.is_empty() && !text.contains_char(',') && !text.contains_char('"') && !_ini_plain_string_needs_quotes(text);
					} break;
					default:
						simple = false;
						break;
				}
			}
			if (!simple) {
				return JSON::stringify(array, "", false, true);
			}
			String text;
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					text += ", ";
				}
				text += _ini_plain_text(array[i]);
			}
			return text;
		}
		case Variant::DICTIONARY:
			return JSON::stringify(p_value, "", false, true);
		default:
			return _ini_variant_text(p_value);
	}
}

/////////////////////////////////////////////////////////////////////////////
// INI.

Error INI::write_resource(const Ref<Resource> &p_resource, const ResourceTextSerializer::Options &p_options, String &r_text, String &r_error) {
	LocalVector<ResourceTextSerializer::Section> sections;
	Dictionary tree;
	const Error err = ResourceTextSerializer::encode_resource(p_resource, p_options, p_options.ini_plain_values, tree, r_error, &sections);
	if (err != OK) {
		return err;
	}
	String text;
	for (uint32_t i = 0; i < sections.size(); i++) {
		if (i > 0) {
			text += "\n";
		}
		text += "[" + sections[i].first + "]\n";
		for (const KeyValue<Variant, Variant> &kv : sections[i].second) {
			const String value = p_options.ini_plain_values ? _ini_plain_text(kv.value) : _ini_variant_text(kv.value);
			text += String(kv.key).property_name_encode() + "=" + value + "\n";
		}
	}
	r_text = text;
	return OK;
}

String INI::value_to_text(const Variant &p_value, bool p_plain) {
	return p_plain ? _ini_plain_text(p_value) : _ini_variant_text(p_value);
}

Variant INI::text_to_value(const String &p_text) {
	return _ini_parse_value(p_text);
}

Error INI::parse_sections(const String &p_text, LocalVector<ResourceTextSerializer::Section> &r_sections, String &r_error, int *r_error_line) {
	r_sections.clear();
	LocalVector<KeyValueScanner::Line> lines;
	int error_line = 0;
	const Error err = KeyValueScanner::scan(p_text, true, lines, r_error, error_line);
	if (r_error_line != nullptr) {
		*r_error_line = error_line;
	}
	RETURN_IF_ERROR(err);
	int current = -1;
	for (const KeyValueScanner::Line &line : lines) {
		if (line.is_section) {
			r_sections.push_back(ResourceTextSerializer::Section(line.name, Dictionary()));
			current = int(r_sections.size()) - 1;
			continue;
		}
		if (current < 0) {
			// Keys before the first section.
			r_sections.push_back(ResourceTextSerializer::Section(String(), Dictionary()));
			current = int(r_sections.size()) - 1;
		}
		r_sections[current].second[line.name] = _ini_parse_value(line.value);
	}
	return OK;
}

static Variant _container_get(const Variant &p_container, const String &p_key) {
	if (p_container.get_type() == Variant::DICTIONARY) {
		const Dictionary dict = p_container;
		return dict.get(p_key, Variant());
	}
	if (p_container.get_type() == Variant::ARRAY && p_key.is_valid_int()) {
		const Array array = p_container;
		const int64_t index = NumberText::to_int(p_key);
		if (index >= 0 && index < array.size()) {
			return array[index];
		}
	}
	return Variant();
}

static bool _container_set(const Variant &p_container, const String &p_key, const Variant &p_value) {
	if (p_container.get_type() == Variant::DICTIONARY) {
		Dictionary dict = p_container;
		dict[p_key] = p_value;
		return true;
	}
	if (p_container.get_type() == Variant::ARRAY && p_key.is_valid_int()) {
		Array array = p_container;
		const int64_t index = NumberText::to_int(p_key);
		if (index < 0 || index > 1000000) {
			return false;
		}
		if (index >= array.size()) {
			array.resize(index + 1);
		}
		array[index] = p_value;
		return true;
	}
	return false;
}

static Dictionary _ini_sections_to_tree(const LocalVector<ResourceTextSerializer::Section> &p_sections) {
	Dictionary root;
	bool has_root = false;
	for (const ResourceTextSerializer::Section &section : p_sections) {
		if (section.first == ResourceTextSerializer::SECTION_ROOT) {
			root = section.second;
			has_root = true;
			break;
		}
	}
	for (const ResourceTextSerializer::Section &section : p_sections) {
		if (section.first.is_empty()) {
			// Keys before the first section belong to the root.
			root.merge(section.second, !has_root);
		}
	}
	for (const ResourceTextSerializer::Section &section : p_sections) {
		if (section.first.is_empty() || section.first == ResourceTextSerializer::SECTION_ROOT) {
			continue;
		}
		String relative = section.first;
		if (relative.begins_with(String(ResourceTextSerializer::SECTION_ROOT) + "/")) {
			relative = relative.substr(String(ResourceTextSerializer::SECTION_ROOT).length() + 1);
		}
		Vector<String> parts = relative.split("/", false);
		for (int i = 0; i < parts.size(); i++) {
			parts.write[i] = ResourceTextSerializer::section_part_decode(parts[i]);
		}
		if (parts.is_empty()) {
			continue;
		}
		Variant container = root;
		bool valid = true;
		for (int i = 0; i < parts.size() - 1 && valid; i++) {
			Variant child = _container_get(container, parts[i]);
			if (child.get_type() != Variant::DICTIONARY && child.get_type() != Variant::ARRAY) {
				child = parts[i + 1].is_valid_int() ? Variant(Array()) : Variant(Dictionary());
				valid = _container_set(container, parts[i], child);
			}
			container = child;
		}
		if (!valid || !_container_set(container, parts[parts.size() - 1], section.second)) {
			WARN_PRINT(vformat("INI section [%s] does not fit the structure; it is skipped.", section.first));
		}
	}
	return root;
}

String INI::get_marker_type(const String &p_text) {
	LocalVector<ResourceTextSerializer::Section> sections;
	String error;
	if (INI::parse_sections(p_text, sections, error) != OK) {
		return String();
	}
	for (const ResourceTextSerializer::Section &section : sections) {
		if (section.first == ResourceTextSerializer::SECTION_ROOT) {
			const Variant type = section.second.get(ResourceTextSerializer::KEY_TYPE, Variant());
			if (type.get_type() == Variant::STRING && ResourceTextSerializer::is_resource_type(type)) {
				return type;
			}
			break;
		}
	}
	return String();
}

Error INI::parse_tree(const String &p_text, Dictionary &r_tree, String &r_error) {
	LocalVector<ResourceTextSerializer::Section> sections;
	const Error err = INI::parse_sections(p_text, sections, r_error);
	if (err != OK) {
		return err;
	}
	r_tree = _ini_sections_to_tree(sections);
	return OK;
}

Error INI::parse_resource(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	LocalVector<ResourceTextSerializer::Section> sections;
	const Error err = INI::parse_sections(p_text, sections, r_error);
	if (err != OK) {
		return err;
	}
	return ResourceTextSerializer::decode_resource(_ini_sections_to_tree(sections), p_type_hint, r_resource, r_error);
}
