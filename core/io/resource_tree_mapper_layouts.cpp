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
#include "core/io/xml_parser.h"
#include "core/io/xml_writer.h"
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
	return XMLRecordWriter::is_valid_name(p_key) && !p_key.contains_char(':');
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

static void _xml_write_value(XMLRecordWriter *p_writer, const Variant &p_value);

// Writes the keys of a map into the element that was just begun.
static void _xml_write_map(XMLRecordWriter *p_writer, const Dictionary &p_map) {
	int children = 0;
	for (const KeyValue<Variant, Variant> &kv : p_map) {
		String name;
		if (_xml_get_attribute_name(String(kv.key), kv.value, name)) {
			p_writer->add_attribute(name, _xml_scalar_text(kv.value));
		} else {
			children++;
		}
	}
	if (children == 0) {
		p_writer->add_attribute(XML_ATTR_KIND, XML_KIND_DICTIONARY);
		return;
	}
	for (const KeyValue<Variant, Variant> &kv : p_map) {
		const String key = kv.key;
		String name;
		if (_xml_get_attribute_name(key, kv.value, name)) {
			continue;
		}
		if (_xml_is_element_name(key)) {
			p_writer->begin_element(key);
		} else {
			p_writer->begin_element(XML_ENTRY);
			p_writer->add_attribute(XML_ATTR_KEY, key);
		}
		_xml_write_value(p_writer, kv.value);
		p_writer->end_element();
	}
}

// Writes a value into the element that was just begun.
static void _xml_write_value(XMLRecordWriter *p_writer, const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL: {
			p_writer->add_attribute(XML_ATTR_KIND, XML_KIND_NULL);
		} break;
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT: {
			p_writer->write_text(_xml_scalar_text(p_value));
		} break;
		case Variant::ARRAY: {
			p_writer->add_attribute(XML_ATTR_KIND, XML_KIND_ARRAY);
			const Array array = p_value;
			if (_xml_is_compact_array(array)) {
				String text;
				for (int i = 0; i < array.size(); i++) {
					if (i > 0) {
						text += ", ";
					}
					text += _xml_scalar_text(array[i]);
				}
				p_writer->write_text(text);
			} else {
				for (int i = 0; i < array.size(); i++) {
					p_writer->begin_element(XML_ITEM);
					_xml_write_value(p_writer, array[i]);
					p_writer->end_element();
				}
			}
		} break;
		case Variant::DICTIONARY: {
			_xml_write_map(p_writer, p_value);
		} break;
		default: {
			const String text = p_value;
			if (text.is_empty()) {
				break;
			}
			if (text.strip_edges().is_empty()) {
				// XMLParser drops short whitespace-only text; CDATA is kept as it is.
				p_writer->write_cdata(text);
				break;
			}
			if (_xml_infer(text).get_type() != Variant::STRING) {
				p_writer->add_attribute(XML_ATTR_KIND, XML_KIND_STRING);
			}
			p_writer->write_text(text);
		} break;
	}
}

namespace {

struct XMLTreeReader {
	Ref<XMLParser> parser;
	String error;

	// Reads the element the parser stands on, up to and including its end tag.
	bool read_element(int p_depth, String &r_key, Variant &r_value);
};

bool XMLTreeReader::read_element(int p_depth, String &r_key, Variant &r_value) {
	const String name = parser->get_node_name();
	const int line = parser->get_current_line() + 1;
	if (p_depth > Variant::MAX_RECURSION_DEPTH) {
		error = vformat("Line %d: the elements are nested too deeply.", line);
		return false;
	}

	String kind;
	r_key = name;
	Dictionary map;
	for (int i = 0; i < parser->get_attribute_count(); i++) {
		const String attribute = parser->get_attribute_name(i);
		if (attribute == XML_ATTR_KIND) {
			kind = parser->get_attribute_value(i);
		} else if (attribute == XML_ATTR_KEY) {
			r_key = parser->get_attribute_value(i);
		} else if (!attribute.begins_with("xmlns") && !attribute.contains_char(':')) {
			map["$" + attribute] = parser->get_attribute_value(i);
		}
	}
	const bool is_array = kind == XML_KIND_ARRAY;

	String text;
	bool has_children = false;
	Array items;
	if (!parser->is_empty()) {
		bool closed = false;
		while (!closed) {
			if (parser->read() != OK) {
				error = vformat("Line %d: the element <%s> is not closed.", line, name);
				return false;
			}
			switch (parser->get_node_type()) {
				case XMLParser::NODE_ELEMENT: {
					has_children = true;
					String key;
					Variant value;
					if (!read_element(p_depth + 1, key, value)) {
						return false;
					}
					if (is_array) {
						items.push_back(value);
					} else {
						map[key] = value;
					}
				} break;
				case XMLParser::NODE_ELEMENT_END: {
					const String end_name = parser->get_node_name().strip_edges();
					if (end_name != name) {
						error = vformat("Line %d: </%s> does not close <%s> (line %d).", parser->get_current_line() + 1, end_name, name, line);
						return false;
					}
					closed = true;
				} break;
				case XMLParser::NODE_TEXT: {
					text += parser->get_node_data();
				} break;
				case XMLParser::NODE_CDATA: {
					text += parser->get_node_name();
				} break;
				default:
					break; // Comments and processing instructions.
			}
		}
	}

	if (is_array) {
		if (!has_children) {
			const String list = text.strip_edges();
			if (!list.is_empty()) {
				const Vector<String> parts = list.split(",");
				for (const String &part : parts) {
					items.push_back(_xml_infer(part.strip_edges()));
				}
			}
		}
		r_value = items;
	} else if (kind == XML_KIND_DICTIONARY || has_children || (kind.is_empty() && !map.is_empty())) {
		r_value = map;
	} else if (kind == XML_KIND_NULL) {
		r_value = Variant();
	} else if (kind == XML_KIND_STRING) {
		r_value = text;
	} else {
		r_value = _xml_infer(text);
	}
	return true;
}

} // namespace

static Error _xml_open(const String &p_text, Ref<XMLParser> &r_parser) {
	const PackedByteArray buffer = p_text.to_utf8_buffer();
	if (buffer.is_empty()) {
		return ERR_FILE_EOF;
	}
	r_parser.instantiate();
	return r_parser->open_buffer(buffer);
}

// Moves the parser to the root element. Returns false if there is none.
static bool _xml_find_root(const Ref<XMLParser> &p_parser) {
	while (p_parser->read() == OK) {
		if (p_parser->get_node_type() == XMLParser::NODE_ELEMENT) {
			return true;
		}
	}
	return false;
}

/////////////////////////////////////////////////////////////////////////////
// XML.

// The `type` of the root element `<resource>` if it names a Resource class.
static String _xml_marker_type(const String &p_text) {
	if (!p_text.contains("<resource")) {
		return String(); // Fast path for other XML files.
	}
	Ref<XMLParser> parser;
	if (_xml_open(p_text, parser) != OK || !_xml_find_root(parser)) {
		return String();
	}
	if (parser->get_node_name() != XML_ROOT) {
		return String();
	}
	const String type = parser->get_named_attribute_value_safe(XML_ATTR_TYPE);
	return ResourceTreeMapper::is_resource_type(type) ? type : String();
}

static String _xml_write_tree(const Dictionary &p_tree, const String &p_indent, bool p_declaration) {
	Ref<XMLRecordWriter> writer;
	writer.instantiate();
	writer->set_indent(p_indent);
	if (p_declaration) {
		writer->write_declaration();
	}
	writer->begin_element(XML_ROOT);
	_xml_write_map(writer.ptr(), p_tree);
	writer->end_all();
	return writer->get_output();
}

Error ResourceTreeMapper::write_xml_tree(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	if (p_values.get_type() != Variant::DICTIONARY) {
		r_error = "The values of an XML file must be a Dictionary.";
		return ERR_INVALID_DATA;
	}
	const ResourceTreeMapper::Options options = ResourceTreeMapper::get_default_options();
	r_text = _xml_write_tree(p_values, p_indent.is_empty() ? options.indent : p_indent, options.xml_declaration);
	return OK;
}

Error ResourceTreeMapper::read_xml_tree(const String &p_text, Variant &r_values, String &r_error) {
	XMLTreeReader reader;
	if (_xml_open(p_text, reader.parser) != OK || !_xml_find_root(reader.parser)) {
		r_error = "The XML has no root element.";
		return ERR_PARSE_ERROR;
	}
	String key;
	if (!reader.read_element(0, key, r_values)) {
		r_error = "XML parse error: " + reader.error;
		return ERR_PARSE_ERROR;
	}
	if (r_values.get_type() != Variant::DICTIONARY) {
		r_error = "The root element of the XML must contain one element per property.";
		return ERR_INVALID_DATA;
	}
	return OK;
}

Error ResourceTreeMapper::write_xml(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	Dictionary tree;
	const Error err = ResourceTreeMapper::encode_resource(p_resource, p_options, true, tree, r_error);
	if (err != OK) {
		return err;
	}
	r_text = _xml_write_tree(tree, p_options.indent, p_options.xml_declaration);
	return OK;
}

Error ResourceTreeMapper::parse_xml(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error) {
	const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
	if (hint.is_empty() && _xml_marker_type(p_text).is_empty()) {
		r_error = vformat("The XML has no root element <%s> with a \"%s\" attribute that names a Resource class.", XML_ROOT, XML_ATTR_TYPE);
		return ERR_FILE_UNRECOGNIZED;
	}

	Variant tree;
	const Error err = read_xml_tree(p_text, tree, r_error);
	if (err != OK) {
		return err;
	}
	return ResourceTreeMapper::decode_resource(tree, hint, r_resource, r_error);
}
