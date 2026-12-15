/**************************************************************************/
/*  resource_tree_mapper_layouts.cpp                                      */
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

#include "core/io/csv_text.h"
#include "core/io/ini_text.h"
#include "core/io/json.h"
#include "core/io/number_text.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/resource_tree_mapper_internal.h"
#include "core/io/text_values.h"
#include "core/io/xml_markup.h"
#include "core/math/math_defs.h"
#include "core/object/script_language.h"
#include "core/variant/variant_parser.h"

/////////////////////////////////////////////////////////////////////////////
// JSON.

// True if the value is an object with a `$type` that names a Resource class.
static bool _has_marker_type(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary dict = p_data;
	const Variant type = dict.get(ResourceTreeMapper::KEY_TYPE, Variant());
	return type.get_type() == Variant::STRING && ResourceTreeMapper::is_resource_type(type);
}

Error ResourceTreeMapper::write_json(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	Dictionary tree;
	const Error err = ResourceTreeMapper::encode_resource(p_resource, p_options, true, tree, r_error);
	if (err != OK) {
		return err;
	}
	r_text = JSON::stringify(tree, p_options.indent, p_options.sort_keys, true);
	if (!p_options.indent.is_empty()) {
		r_text += "\n";
	}
	return OK;
}

Error ResourceTreeMapper::parse_json(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_text);
	if (err != OK) {
		r_error = vformat("JSON parse error on line %d: %s", json->get_error_line(), json->get_error_message());
		return hint.is_empty() ? ERR_FILE_UNRECOGNIZED : ERR_PARSE_ERROR;
	}
	const Variant data = json->get_data();
	if (hint.is_empty() && !_has_marker_type(data)) {
		r_error = vformat("The JSON has no key \"%s\" with a Resource type.", KEY_TYPE);
		return ERR_FILE_UNRECOGNIZED;
	}
	if (data.get_type() != Variant::DICTIONARY) {
		r_error = "The JSON must contain an object.";
		return ERR_INVALID_DATA;
	}
	return ResourceTreeMapper::decode_resource(data, hint, r_resource, r_error);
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

/////////////////////////////////////////////////////////////////////////////
// INI sections.

Error ResourceTreeMapper::write_ini(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	LocalVector<Section> sections;
	Dictionary tree;
	const Error err = ResourceTreeMapper::encode_resource(p_resource, p_options, p_options.ini_plain_values, tree, r_error, &sections);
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

String ResourceTreeMapper::ini_value_to_text(const Variant &p_value, bool p_plain) {
	return p_plain ? _ini_plain_text(p_value) : _ini_variant_text(p_value);
}

Variant ResourceTreeMapper::ini_text_to_value(const String &p_text) {
	return _ini_parse_value(p_text);
}

Error ResourceTreeMapper::parse_ini_sections(const String &p_text, LocalVector<Section> &r_sections, String &r_error, int *r_error_line) {
	r_sections.clear();
	if (r_error_line != nullptr) {
		*r_error_line = 0;
	}
	const Vector<String> lines = p_text.split("\n");
	int current = -1;
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i];
		if (i == 0 && !line.is_empty() && line[0] == 0xFEFF) {
			line = line.substr(1); // Byte order mark.
		}
		String head;
		String value;
		String error;
		switch (INIText::classify(line, head, value, error)) {
			case INIText::LINE_SKIP:
				break;
			case INIText::LINE_ERROR: {
				if (r_error_line != nullptr) {
					*r_error_line = i + 1;
				}
				r_error = vformat("Line %d: %s", i + 1, error);
				return ERR_PARSE_ERROR;
			}
			case INIText::LINE_SECTION: {
				r_sections.push_back(Section(head, Dictionary()));
				current = int(r_sections.size()) - 1;
			} break;
			case INIText::LINE_ENTRY: {
				if (current < 0) {
					// Keys before the first section.
					r_sections.push_back(Section(String(), Dictionary()));
					current = int(r_sections.size()) - 1;
				}
				// A quoted key is read as a string like a quoted value.
				String key = head;
				if (key.begins_with("\"")) {
					const Variant parsed = ini_text_to_value(key);
					if (parsed.get_type() == Variant::STRING) {
						key = parsed;
					}
				}
				r_sections[current].second[key] = _ini_parse_value(value);
			} break;
		}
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

static Dictionary _ini_sections_to_tree(const LocalVector<ResourceTreeMapper::Section> &p_sections) {
	Dictionary root;
	bool has_root = false;
	for (const ResourceTreeMapper::Section &section : p_sections) {
		if (section.first == ResourceTreeMapper::SECTION_ROOT) {
			root = section.second;
			has_root = true;
			break;
		}
	}
	for (const ResourceTreeMapper::Section &section : p_sections) {
		if (section.first.is_empty()) {
			// Keys before the first section belong to the root.
			root.merge(section.second, !has_root);
		}
	}
	for (const ResourceTreeMapper::Section &section : p_sections) {
		if (section.first.is_empty() || section.first == ResourceTreeMapper::SECTION_ROOT) {
			continue;
		}
		String relative = section.first;
		if (relative.begins_with(String(ResourceTreeMapper::SECTION_ROOT) + "/")) {
			relative = relative.substr(String(ResourceTreeMapper::SECTION_ROOT).length() + 1);
		}
		Vector<String> parts = relative.split("/", false);
		for (int i = 0; i < parts.size(); i++) {
			parts.write[i] = ResourceTreeMapper::section_part_decode(parts[i]);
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

Error ResourceTreeMapper::read_ini_values(const String &p_text, Dictionary &r_sections, String &r_error, int &r_line) {
	r_sections = Dictionary();
	r_error = String();
	r_line = 0;
	LocalVector<Section> sections;
	const Error err = parse_ini_sections(p_text, sections, r_error, &r_line);
	if (err != OK) {
		return err;
	}
	Dictionary result;
	for (const Section &section : sections) {
		const Variant existing = result.get(section.first, Variant());
		if (existing.get_type() == Variant::DICTIONARY) {
			Dictionary keys = existing;
			keys.merge(section.second, true);
		} else {
			result[section.first] = section.second.duplicate();
		}
	}
	r_sections = result;
	return OK;
}

Error ResourceTreeMapper::write_ini_values(const Dictionary &p_sections, const Options &p_options, String &r_text, String &r_error) {
	Vector<String> section_names;
	for (const KeyValue<Variant, Variant> &kv : p_sections) {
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
	if (p_options.sort_keys) {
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
			const Dictionary keys = p_sections.get(section_name, Dictionary());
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
			if (p_options.sort_keys) {
				key_names.sort();
			}
			for (const String &key : key_names) {
				if (key.is_empty()) {
					r_error = vformat("The section \"%s\" has an empty key.", section_name);
					return ERR_INVALID_DATA;
				}
				text += key.property_name_encode() + "=" + ini_value_to_text(keys.get(key, Variant()), p_options.ini_plain_values) + "\n";
			}
		}
	}
	r_text = text;
	return OK;
}

Error ResourceTreeMapper::parse_ini_tree(const String &p_text, Dictionary &r_tree, String &r_error) {
	LocalVector<Section> sections;
	const Error err = ResourceTreeMapper::parse_ini_sections(p_text, sections, r_error);
	if (err != OK) {
		return err;
	}
	r_tree = _ini_sections_to_tree(sections);
	return OK;
}

Error ResourceTreeMapper::parse_ini(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	LocalVector<Section> sections;
	const Error err = ResourceTreeMapper::parse_ini_sections(p_text, sections, r_error);
	if (err != OK) {
		return err;
	}
	return ResourceTreeMapper::decode_resource(_ini_sections_to_tree(sections), p_type_hint, r_resource, r_error);
}

/////////////////////////////////////////////////////////////////////////////
// CSV list.

// The one-character delimiter of the options; a comma if the text is no usable delimiter.
static char32_t _csv_delimiter(const ResourceTreeMapper::Options &p_options) {
	if (p_options.csv_delimiter.length() != 1) {
		return ',';
	}
	const char32_t c = p_options.csv_delimiter[0];
	return (c == '"' || c == '\n' || c == '\r') ? ',' : c;
}

static bool _is_simple_csv_type(Variant::Type p_type) {
	return p_type != Variant::OBJECT && p_type != Variant::ARRAY && p_type != Variant::DICTIONARY && !ResourceTreeMapperInternal::is_packed_type(p_type) && p_type != Variant::RID && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL;
}

// The one typed resource array of a list resource.
static Error _find_csv_list(const Ref<Resource> &p_resource, PropertyInfo &r_list, String &r_error) {
	LocalVector<PropertyInfo> properties;
	ResourceTreeMapper::get_serialized_properties(p_resource.ptr(), properties);
	int found = 0;
	for (const PropertyInfo &info : properties) {
		if (info.type != Variant::ARRAY) {
			continue;
		}
		const Array array = p_resource->get(info.name);
		if (array.is_typed() && array.get_typed_builtin() == Variant::OBJECT) {
			r_list = info;
			found++;
		}
	}
	if (found != 1) {
		r_error = vformat("CSV needs exactly one typed array of resources (for example Array[Entry]) in %s; found %d.", ResourceTreeMapper::get_type_name(p_resource.ptr()), found);
		return ERR_INVALID_DATA;
	}
	return OK;
}

// Columns of a CSV without header row: the stored properties of the element class, in property order.
static bool _is_csv_positional_column(const PropertyInfo &p_info) {
	return !(p_info.name == "resource_local_to_scene" || p_info.name == "resource_name" || p_info.name.begins_with("metadata/"));
}

static Ref<Resource> _instantiate_element(const Array &p_list, String &r_error) {
	const Ref<Script> script = p_list.get_typed_script();
	if (script.is_valid()) {
		return ResourceTreeMapperInternal::instantiate_script(script, r_error);
	}
	return ResourceTreeMapper::instantiate_type(p_list.get_typed_class_name(), r_error);
}

static String _csv_cell_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(p_value);
		case Variant::FLOAT:
			return ResourceTreeMapper::ini_value_to_text(p_value, true);
		case Variant::ARRAY: {
			const Array array = p_value;
			String text;
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					text += ", ";
				}
				text += _csv_cell_text(array[i]);
			}
			return text;
		}
		default:
			return p_value;
	}
}

Error ResourceTreeMapper::check_csv_list(const Ref<Resource> &p_resource, String &r_error) {
	if (p_resource.is_null()) {
		r_error = "The resource is null.";
		return ERR_INVALID_PARAMETER;
	}
	PropertyInfo list_info;
	Error err = _find_csv_list(p_resource, list_info, r_error);
	if (err != OK) {
		return err;
	}
	const String type = ResourceTreeMapper::get_type_name(p_resource.ptr());

	// Other properties are not lost only if they keep their defaults.
	String instantiate_error;
	const Ref<Resource> fresh = ResourceTreeMapperInternal::instantiate_like(p_resource, instantiate_error);
	if (fresh.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_DATA;
	}
	LocalVector<PropertyInfo> properties;
	ResourceTreeMapper::get_serialized_properties(p_resource.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		if (info.name == list_info.name) {
			continue;
		}
		const Variant value = p_resource->get(info.name);
		if (ResourceTreeMapperInternal::is_skipped_default(info.name, value)) {
			continue;
		}
		if (info.name.begins_with("metadata/") || !bool(Variant::evaluate(Variant::OP_EQUAL, value, fresh->get(info.name)))) {
			r_error = vformat("%s can't be saved as CSV: the property '%s' is not the list and would be lost. Use JSON or INI.", type, info.name);
			return ERR_INVALID_DATA;
		}
	}

	const Array list = p_resource->get(list_info.name);
	Variant element_script;
	const PropertyInfo element_info = ResourceTreeMapperInternal::get_element_info(list_info, list, element_script);
	const String element_type = ResourceTreeMapperInternal::get_declared_type(element_info, element_script);
	// write_csv() instantiates the element class for the columns: an abstract one (Array[InputEvent]) can't be written (#404).
	String element_error;
	if (_instantiate_element(list, element_error).is_null()) {
		r_error = vformat("%s can't be saved as CSV: %s", type, element_error);
		return ERR_INVALID_DATA;
	}
	for (int i = 0; i < list.size(); i++) {
		const Ref<Resource> element = list[i];
		if (element.is_null()) {
			r_error = vformat("%s can't be saved as CSV: element %d of '%s' is null.", type, i, list_info.name);
			return ERR_INVALID_DATA;
		}
		if (ResourceTreeMapper::get_type_name(element.ptr()) != element_type || element->get_script().get_validated_object() != list.get_typed_script().get_validated_object()) {
			r_error = vformat("%s can't be saved as CSV: element %d of '%s' is a %s, not a %s.", type, i, list_info.name, ResourceTreeMapper::get_type_name(element.ptr()), element_type);
			return ERR_INVALID_DATA;
		}
		LocalVector<PropertyInfo> element_properties;
		ResourceTreeMapper::get_serialized_properties(element.ptr(), element_properties);
		for (const PropertyInfo &info : element_properties) {
			const Variant value = element->get(info.name);
			const Variant::Type value_type = info.type == Variant::NIL ? value.get_type() : info.type;
			if (info.name.begins_with("metadata/") || !_is_simple_csv_type(value_type)) {
				r_error = vformat("%s can't be saved as CSV: the property '%s' of element %d is not a simple value (%s). Use JSON or INI.", type, info.name, i, info.name.begins_with("metadata/") ? String("metadata") : Variant::get_type_name(value_type));
				return ERR_INVALID_DATA;
			}
		}
	}
	return OK;
}

Error ResourceTreeMapper::write_csv(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	Error err = check_csv_list(p_resource, r_error);
	if (err != OK) {
		return err;
	}
	PropertyInfo list_info;
	err = _find_csv_list(p_resource, list_info, r_error);
	if (err != OK) {
		return err;
	}
	const Array list = p_resource->get(list_info.name);
	const char32_t delimiter = _csv_delimiter(p_options);

	// Columns: the stored properties of the element class.
	String instantiate_error;
	const Ref<Resource> sample = _instantiate_element(list, instantiate_error);
	if (sample.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_DATA;
	}
	LocalVector<PropertyInfo> columns;
	LocalVector<PropertyInfo> properties;
	ResourceTreeMapper::get_serialized_properties(sample.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		if (!p_options.csv_headers) {
			// Without a header the reader maps the cells by position: always the same columns.
			if (_is_csv_positional_column(info)) {
				columns.push_back(info);
			}
			continue;
		}
		bool used = !(info.name == "resource_local_to_scene" || info.name == "resource_name");
		for (int i = 0; i < list.size() && !used; i++) {
			const Ref<Resource> element = list[i];
			used = !ResourceTreeMapperInternal::is_skipped_default(info.name, element->get(info.name));
		}
		if (used) {
			columns.push_back(info);
		}
	}

	String text;
	if (p_options.csv_headers) {
		Vector<String> header;
		for (const PropertyInfo &info : columns) {
			header.push_back(info.name);
		}
		text += CSVText::write_row(header, delimiter);
	}
	for (int i = 0; i < list.size(); i++) {
		const Ref<Resource> element = list[i];
		Vector<String> cells;
		for (const PropertyInfo &info : columns) {
			bool omit = false;
			const Variant value = ResourceTreeMapperInternal::encode_plain_value(element->get(info.name), info, p_options.enums_as_names, p_options.full_precision_floats, vformat("%s/%d/%s", list_info.name, i, info.name), omit);
			cells.push_back(omit ? String() : _csv_cell_text(value));
		}
		text += CSVText::write_row(cells, delimiter);
	}
	r_text = text;
	return OK;
}

Error ResourceTreeMapper::parse_csv(const String &p_text, const String &p_type_hint, const Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	if (hint.is_empty()) {
		r_error = "A CSV file has no type of its own: load it with a type hint, for example ResourceLoader.load(path, \"MyList\").";
		return ERR_INVALID_PARAMETER;
	}
	String instantiate_error;
	const Ref<Resource> probe = ResourceTreeMapper::instantiate_type(hint, instantiate_error);
	if (probe.is_null()) {
		r_error = instantiate_error;
		return ERR_INVALID_PARAMETER;
	}
	PropertyInfo list_info;
	const Error err = _find_csv_list(probe, list_info, r_error);
	if (err != OK) {
		return err;
	}

	const Vector<Vector<String>> rows = CSVText::parse_rows(p_text, _csv_delimiter(p_options));
	Array items;
	Vector<String> header;
	int first_row = 1;
	if (!p_options.csv_headers) {
		// No header row: the columns are the stored properties of the element class.
		String element_error;
		const Ref<Resource> sample = _instantiate_element(probe->get(list_info.name), element_error);
		if (sample.is_null()) {
			r_error = element_error;
			return ERR_INVALID_DATA;
		}
		LocalVector<PropertyInfo> properties;
		ResourceTreeMapper::get_serialized_properties(sample.ptr(), properties);
		for (const PropertyInfo &info : properties) {
			if (_is_csv_positional_column(info)) {
				header.push_back(info.name);
			}
		}
		first_row = 0;
	} else if (!rows.is_empty()) {
		header = rows[0];
		for (int c = 0; c < header.size(); c++) {
			header.write[c] = header[c].strip_edges();
		}
	}
	if (!rows.is_empty()) {
		bool warned = false;
		for (int r = first_row; r < rows.size(); r++) {
			const Vector<String> &row = rows[r];
			if (row.size() > header.size() && !warned) {
				WARN_PRINT(vformat("CSV row %d has more cells than the header; extra cells are skipped.", r + 1));
				warned = true;
			}
			Dictionary item;
			for (int c = 0; c < MIN(row.size(), header.size()); c++) {
				if (!header[c].is_empty()) {
					item[header[c]] = row[c];
				}
			}
			items.push_back(item);
		}
	}

	Dictionary tree;
	tree[ResourceTreeMapper::KEY_TYPE] = hint;
	tree[list_info.name] = items;
	return ResourceTreeMapper::decode_resource(tree, hint, r_resource, r_error);
}

/////////////////////////////////////////////////////////////////////////////
// XML.

// XML layout of the plain tree of ResourceTreeMapper::encode_resource():
//   <resource type="Inventory" format_version="1">   root; "$" keys of a map are attributes
//     <owner>Ada</owner>                            String, int, float, bool as text
//     <code kind="string">007</code>                text that would read as a number or boolean
//     <icon kind="null"/>                           null
//     <offset kind="array">0.5, -2.0</offset>       array of numbers and booleans
//     <items kind="array"><item>...</item></items>  other arrays
//     <main><name>Ann</name></main>                 dictionary or nested resource
//     <entry key="metadata/x">...</entry>           key that is not an XML name
//     <extra kind="dictionary"/>                    empty dictionary

static constexpr const char *XML_ROOT = "resource";
static constexpr const char *XML_ITEM = "item";
static constexpr const char *XML_ENTRY = "entry";
static constexpr const char *XML_ATTR_KIND = "kind";
static constexpr const char *XML_ATTR_KEY = "key";
static constexpr const char *XML_ATTR_TYPE = "type";
static constexpr const char *XML_KIND_ARRAY = "array";
static constexpr const char *XML_KIND_DICTIONARY = "dictionary";
static constexpr const char *XML_KIND_NULL = "null";
static constexpr const char *XML_KIND_STRING = "string";

/////////////////////////////////////////////////////////////////////////////
// XML values.

// Floats always have a `.`, an exponent, `inf` or `nan`, so they are read back as floats.
static String _xml_number(double p_value) {
	const String text = String::num_scientific(p_value);
	if (text.contains_char('.') || text.contains_char('e') || text.contains_char('n')) {
		return text;
	}
	return text + ".0";
}

// The value of a text without `kind`: booleans, integers and floats get their type, everything else is a String.
static Variant _xml_infer(const String &p_text) {
	if (p_text == "true") {
		return true;
	}
	if (p_text == "false") {
		return false;
	}
	if (p_text.is_valid_int() && NumberText::int_fits(p_text)) {
		return p_text.to_int();
	}
	if (p_text == "inf") {
		return Math::INF;
	}
	if (p_text == "-inf") {
		return -Math::INF;
	}
	if (p_text == "nan") {
		return Math::NaN;
	}
	// A whole number beyond 64 bits is a float; beyond double (`1e999`) the value stays text (#721).
	double number = 0.0;
	if (p_text.is_valid_float() && NumberText::to_float(p_text, number)) {
		return number;
	}
	return p_text;
}

static String _xml_scalar_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(int64_t(p_value));
		case Variant::FLOAT:
			return _xml_number(double(p_value));
		default:
			return String(p_value);
	}
}

static bool _xml_is_element_name(const String &p_key) {
	return XMLMarkup::is_valid_name(p_key) && !p_key.contains_char(':');
}

// "$type", "$format_version" and "$script" (and other "$" keys with a text or integer value) are attributes.
static bool _xml_get_attribute_name(const String &p_key, const Variant &p_value, String &r_name) {
	if (!p_key.begins_with("$")) {
		return false;
	}
	r_name = p_key.substr(1);
	if (!_xml_is_element_name(r_name) || r_name == XML_ATTR_KIND || r_name == XML_ATTR_KEY) {
		return false;
	}
	return p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::INT;
}

static bool _xml_is_compact_array(const Array &p_array) {
	if (p_array.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_array.size(); i++) {
		const Variant::Type type = p_array[i].get_type();
		if (type != Variant::BOOL && type != Variant::INT && type != Variant::FLOAT) {
			return false;
		}
	}
	return true;
}

static Dictionary _xml_make_element(const String &p_name) {
	Dictionary element;
	element[TextValues::XML_KEY_NAME] = p_name;
	element[TextValues::XML_KEY_ATTRIBUTES] = Dictionary();
	element[TextValues::XML_KEY_CHILDREN] = Array();
	return element;
}

static void _xml_put_value(const Dictionary &p_element, const Variant &p_value);

// Puts the keys of a map into an element: `$` keys as attributes, the others as child elements.
static void _xml_put_map(const Dictionary &p_element, const Dictionary &p_map) {
	Dictionary attributes = p_element[TextValues::XML_KEY_ATTRIBUTES];
	Array children = p_element[TextValues::XML_KEY_CHILDREN];
	for (const KeyValue<Variant, Variant> &kv : p_map) {
		const String key = kv.key;
		String name;
		if (_xml_get_attribute_name(key, kv.value, name)) {
			attributes[name] = _xml_scalar_text(kv.value);
			continue;
		}
		const bool element_name = _xml_is_element_name(key);
		const Dictionary child = _xml_make_element(element_name ? key : String(XML_ENTRY));
		if (!element_name) {
			Dictionary child_attributes = child[TextValues::XML_KEY_ATTRIBUTES];
			child_attributes[XML_ATTR_KEY] = key;
		}
		_xml_put_value(child, kv.value);
		children.push_back(child);
	}
	if (children.is_empty()) {
		attributes[XML_ATTR_KIND] = XML_KIND_DICTIONARY;
	}
}

// Puts a value into a new element. The writer of the XML module keeps a text of white space only as CDATA.
static void _xml_put_value(const Dictionary &p_element, const Variant &p_value) {
	Dictionary attributes = p_element[TextValues::XML_KEY_ATTRIBUTES];
	Array children = p_element[TextValues::XML_KEY_CHILDREN];
	switch (p_value.get_type()) {
		case Variant::NIL: {
			attributes[XML_ATTR_KIND] = XML_KIND_NULL;
		} break;
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT: {
			children.push_back(_xml_scalar_text(p_value));
		} break;
		case Variant::ARRAY: {
			attributes[XML_ATTR_KIND] = XML_KIND_ARRAY;
			const Array array = p_value;
			if (_xml_is_compact_array(array)) {
				PackedStringArray texts;
				for (const Variant &value : array) {
					texts.push_back(_xml_scalar_text(value));
				}
				children.push_back(String(", ").join(texts));
				break;
			}
			for (const Variant &value : array) {
				const Dictionary item = _xml_make_element(XML_ITEM);
				_xml_put_value(item, value);
				children.push_back(item);
			}
		} break;
		case Variant::DICTIONARY: {
			_xml_put_map(p_element, p_value);
		} break;
		default: {
			const String text = p_value;
			if (text.is_empty()) {
				break;
			}
			if (_xml_infer(text).get_type() != Variant::STRING) {
				attributes[XML_ATTR_KIND] = XML_KIND_STRING;
			}
			children.push_back(text);
		} break;
	}
}

// The value of an element, the reverse of _xml_put_value(); `r_key` is its key in the map around it.
static Variant _xml_get_value(const Dictionary &p_element, String &r_key) {
	r_key = p_element[TextValues::XML_KEY_NAME];
	String kind;
	Dictionary map;
	for (const KeyValue<Variant, Variant> &kv : Dictionary(p_element[TextValues::XML_KEY_ATTRIBUTES])) {
		const String attribute = kv.key;
		if (attribute == XML_ATTR_KIND) {
			kind = kv.value;
		} else if (attribute == XML_ATTR_KEY) {
			r_key = kv.value;
		} else if (!attribute.begins_with("xmlns") && !attribute.contains_char(':')) {
			map["$" + attribute] = kv.value;
		}
	}
	const bool is_array = kind == XML_KIND_ARRAY;
	bool has_children = false;
	Array items;
	for (const Variant &child : Array(p_element[TextValues::XML_KEY_CHILDREN])) {
		if (child.get_type() != Variant::DICTIONARY) {
			continue;
		}
		has_children = true;
		String key;
		const Variant value = _xml_get_value(child, key);
		if (is_array) {
			items.push_back(value);
		} else {
			map[key] = value;
		}
	}
	const String text = p_element[TextValues::XML_KEY_TEXT];
	if (is_array) {
		const String list = text.strip_edges();
		if (!has_children && !list.is_empty()) {
			for (const String &part : list.split(",")) {
				items.push_back(_xml_infer(part.strip_edges()));
			}
		}
		return items;
	}
	if (kind == XML_KIND_DICTIONARY || has_children || (kind.is_empty() && !map.is_empty())) {
		return map;
	}
	if (kind == XML_KIND_NULL) {
		return Variant();
	}
	return kind == XML_KIND_STRING ? Variant(text) : _xml_infer(text);
}

/////////////////////////////////////////////////////////////////////////////
// XML.

static Error _xml_read_root(const String &p_text, Dictionary &r_root, String &r_error) {
	Variant root;
	const Error err = TextValues::read(TextValues::FORMAT_XML, p_text, root, r_error);
	r_root = root;
	return err;
}

static Error _xml_root_to_tree(const Dictionary &p_root, Variant &r_values, String &r_error) {
	String key;
	r_values = _xml_get_value(p_root, key);
	if (r_values.get_type() != Variant::DICTIONARY) {
		r_error = "The root element of the XML must contain one element per property.";
		return ERR_INVALID_DATA;
	}
	return OK;
}

Error ResourceTreeMapper::write_xml_tree(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	if (p_values.get_type() != Variant::DICTIONARY) {
		r_error = "The values of an XML file must be a Dictionary.";
		return ERR_INVALID_DATA;
	}
	const Dictionary root = _xml_make_element(XML_ROOT);
	_xml_put_map(root, p_values);
	return TextValues::write(TextValues::FORMAT_XML, root, p_indent, r_text, r_error);
}

Error ResourceTreeMapper::read_xml_tree(const String &p_text, Variant &r_values, String &r_error) {
	Dictionary root;
	const Error err = _xml_read_root(p_text, root, r_error);
	return err != OK ? err : _xml_root_to_tree(root, r_values, r_error);
}

Error ResourceTreeMapper::write_xml(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	Dictionary tree;
	const Error err = ResourceTreeMapper::encode_resource(p_resource, p_options, true, tree, r_error);
	return err != OK ? err : write_xml_tree(tree, p_options.indent, r_text, r_error);
}

Error ResourceTreeMapper::parse_xml(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	Dictionary root;
	Error err = _xml_read_root(p_text, root, r_error);
	if (err != OK) {
		return err;
	}
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	const String type = Dictionary(root[TextValues::XML_KEY_ATTRIBUTES]).get(XML_ATTR_TYPE, String());
	if (hint.is_empty() && (String(root[TextValues::XML_KEY_NAME]) != XML_ROOT || !ResourceTreeMapper::is_resource_type(type))) {
		r_error = vformat("The XML has no root element <%s> with a \"%s\" attribute that names a Resource class.", XML_ROOT, XML_ATTR_TYPE);
		return ERR_FILE_UNRECOGNIZED;
	}
	Variant tree;
	err = _xml_root_to_tree(root, tree, r_error);
	return err != OK ? err : ResourceTreeMapper::decode_resource(tree, hint, r_resource, r_error);
}
