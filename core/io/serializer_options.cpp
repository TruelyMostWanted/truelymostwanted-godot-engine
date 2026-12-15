/**************************************************************************/
/*  serializer_options.cpp                                                */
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

#include "serializer_options.h"

#include "core/io/csv_format.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/object/class_db.h"

// Text options of the format resources (JSON.indent, CSV.delimiter, ...): the typed getters for the classes of core; the
// YAML module is not known here, so its indent is read by property name.
static void _apply_format_options(ResourceTreeMapper::Options &r_options, const Ref<Resource> &p_format) {
	if (p_format.is_null()) {
		return;
	}
	if (const JSON *json = Object::cast_to<JSON>(p_format.ptr())) {
		r_options.indent = json->get_indent();
		r_options.json_root_key = json->is_root_key();
		r_options.json_spacing = json->get_spacing();
	} else if (const CSV *csv = Object::cast_to<CSV>(p_format.ptr())) {
		r_options.csv_delimiter = csv->get_delimiter();
		r_options.csv_headers = csv->has_headers();
	} else if (const INI *ini = Object::cast_to<INI>(p_format.ptr())) {
		r_options.ini_plain_values = ini->get_value_style() == INI::VALUE_SYNTAX_PLAIN;
		r_options.ini_list_separator = ini->get_list_separator();
	} else if (const XML *xml = Object::cast_to<XML>(p_format.ptr())) {
		r_options.indent = xml->get_indent();
		r_options.xml_declaration = xml->has_declaration();
		r_options.xml_cell_attributes = xml->get_cell_style() == XML::CELL_MARKUP_ATTRIBUTES;
	} else if (p_format->is_class("YAML")) {
		r_options.indent = p_format->get("indent");
	}
}

ResourceTreeMapper::Options SerializerOptions::get_text_options(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format) {
	if (p_options.is_null()) {
		ResourceTreeMapper::Options defaults = ResourceTreeMapper::get_default_options();
		_apply_format_options(defaults, p_format);
		return defaults;
	}
	// Read through the getters once per call, so the formats never call Object::get().
	ResourceTreeMapper::Options options;
	options.enums_as_names = p_options->is_enums_as_names();
	options.defaults = p_options->get_defaults();
	options.include_type_marker = p_options->is_include_metadata();
	options.include_format_version = p_options->is_include_metadata();
	options.sort_keys = p_options->is_sort_keys();
	options.full_precision_floats = p_options->is_full_precision_floats();
	_apply_format_options(options, p_format);
	return options;
}

void SerializerOptions::set_enums_as_names(bool p_enable) {
	enums_as_names = p_enable;
	emit_changed();
}

bool SerializerOptions::is_enums_as_names() const {
	return enums_as_names;
}

void SerializerOptions::set_defaults(const Ref<Resource> &p_defaults) {
	defaults = p_defaults;
	emit_changed();
}

Ref<Resource> SerializerOptions::get_defaults() const {
	return defaults;
}

void SerializerOptions::set_include_metadata(bool p_enable) {
	include_metadata = p_enable;
	emit_changed();
}

bool SerializerOptions::is_include_metadata() const {
	return include_metadata;
}

void SerializerOptions::set_sort_keys(bool p_enable) {
	sort_keys = p_enable;
	emit_changed();
}

bool SerializerOptions::is_sort_keys() const {
	return sort_keys;
}

void SerializerOptions::set_full_precision_floats(bool p_enable) {
	full_precision_floats = p_enable;
	emit_changed();
}

bool SerializerOptions::is_full_precision_floats() const {
	return full_precision_floats;
}

void SerializerOptions::set_infer_types(bool p_enable) {
	infer_types = p_enable;
	emit_changed();
}

bool SerializerOptions::is_infer_types() const {
	return infer_types;
}

void SerializerOptions::set_binary_layout(TableLayout p_layout) {
	ERR_FAIL_INDEX(p_layout, TABLE_LAYOUT_MAX);
	binary_layout = p_layout;
	emit_changed();
}

SerializerOptions::TableLayout SerializerOptions::get_binary_layout() const {
	return binary_layout;
}

void SerializerOptions::set_max_record_size(int64_t p_bytes) {
	max_record_size = MAX(p_bytes, int64_t(1));
	emit_changed();
}

int64_t SerializerOptions::get_max_record_size() const {
	return max_record_size;
}

void SerializerOptions::set_property_filter(const PackedStringArray &p_filter) {
	property_filter = p_filter;
	emit_changed();
}

PackedStringArray SerializerOptions::get_property_filter() const {
	return property_filter;
}

void SerializerOptions::set_filter_mode(FilterRule p_mode) {
	ERR_FAIL_INDEX(p_mode, FILTER_RULE_MAX);
	filter_mode = p_mode;
	emit_changed();
}

SerializerOptions::FilterRule SerializerOptions::get_filter_mode() const {
	return filter_mode;
}

void SerializerOptions::set_nested_mode(NestedLayout p_mode) {
	ERR_FAIL_INDEX(p_mode, NESTED_LAYOUT_MAX);
	nested_mode = p_mode;
	emit_changed();
}

SerializerOptions::NestedLayout SerializerOptions::get_nested_mode() const {
	return nested_mode;
}

void SerializerOptions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enums_as_names", "enable"), &SerializerOptions::set_enums_as_names);
	ClassDB::bind_method(D_METHOD("is_enums_as_names"), &SerializerOptions::is_enums_as_names);
	ClassDB::bind_method(D_METHOD("set_defaults", "defaults"), &SerializerOptions::set_defaults);
	ClassDB::bind_method(D_METHOD("get_defaults"), &SerializerOptions::get_defaults);
	ClassDB::bind_method(D_METHOD("set_include_metadata", "enable"), &SerializerOptions::set_include_metadata);
	ClassDB::bind_method(D_METHOD("is_include_metadata"), &SerializerOptions::is_include_metadata);
	ClassDB::bind_method(D_METHOD("set_sort_keys", "enable"), &SerializerOptions::set_sort_keys);
	ClassDB::bind_method(D_METHOD("is_sort_keys"), &SerializerOptions::is_sort_keys);
	ClassDB::bind_method(D_METHOD("set_full_precision_floats", "enable"), &SerializerOptions::set_full_precision_floats);
	ClassDB::bind_method(D_METHOD("is_full_precision_floats"), &SerializerOptions::is_full_precision_floats);
	ClassDB::bind_method(D_METHOD("set_infer_types", "enable"), &SerializerOptions::set_infer_types);
	ClassDB::bind_method(D_METHOD("is_infer_types"), &SerializerOptions::is_infer_types);
	ClassDB::bind_method(D_METHOD("set_binary_layout", "layout"), &SerializerOptions::set_binary_layout);
	ClassDB::bind_method(D_METHOD("get_binary_layout"), &SerializerOptions::get_binary_layout);
	ClassDB::bind_method(D_METHOD("set_max_record_size", "bytes"), &SerializerOptions::set_max_record_size);
	ClassDB::bind_method(D_METHOD("get_max_record_size"), &SerializerOptions::get_max_record_size);
	ClassDB::bind_method(D_METHOD("set_property_filter", "filter"), &SerializerOptions::set_property_filter);
	ClassDB::bind_method(D_METHOD("get_property_filter"), &SerializerOptions::get_property_filter);
	ClassDB::bind_method(D_METHOD("set_filter_mode", "mode"), &SerializerOptions::set_filter_mode);
	ClassDB::bind_method(D_METHOD("get_filter_mode"), &SerializerOptions::get_filter_mode);
	ClassDB::bind_method(D_METHOD("set_nested_mode", "mode"), &SerializerOptions::set_nested_mode);
	ClassDB::bind_method(D_METHOD("get_nested_mode"), &SerializerOptions::get_nested_mode);

	ADD_GROUP("Objects", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enums_as_names"), "set_enums_as_names", "is_enums_as_names");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "defaults", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_defaults", "get_defaults");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "include_metadata"), "set_include_metadata", "is_include_metadata");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sort_keys"), "set_sort_keys", "is_sort_keys");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "full_precision_floats"), "set_full_precision_floats", "is_full_precision_floats");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "infer_types"), "set_infer_types", "is_infer_types");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_record_size", PROPERTY_HINT_RANGE, "1,1073741824,1,or_greater,suffix:B"), "set_max_record_size", "get_max_record_size");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "property_filter"), "set_property_filter", "get_property_filter");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "filter_mode", PROPERTY_HINT_ENUM, "Include Only,Exclude"), "set_filter_mode", "get_filter_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "nested_mode", PROPERTY_HINT_ENUM, "Default,Object,Flatten,Path"), "set_nested_mode", "get_nested_mode");
	ADD_GROUP("Binary", "binary_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "binary_layout", PROPERTY_HINT_ENUM, "Rows,Columns"), "set_binary_layout", "get_binary_layout");

	BIND_ENUM_CONSTANT(TABLE_LAYOUT_ROWS);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_COLUMNS);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_MAX);
	BIND_ENUM_CONSTANT(FILTER_INCLUDE_ONLY);
	BIND_ENUM_CONSTANT(FILTER_EXCLUDE);
	BIND_ENUM_CONSTANT(NESTED_DEFAULT);
	BIND_ENUM_CONSTANT(NESTED_OBJECT);
	BIND_ENUM_CONSTANT(NESTED_FLATTEN);
	BIND_ENUM_CONSTANT(NESTED_PATH);
}
