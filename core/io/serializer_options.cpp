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

#include "core/object/class_db.h"

void SerializerOptions::set_indent(const String &p_indent) {
	indent = p_indent;
	emit_changed();
}

String SerializerOptions::get_indent() const {
	return indent;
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

void SerializerOptions::set_include_type_marker(bool p_enable) {
	include_type_marker = p_enable;
	emit_changed();
}

bool SerializerOptions::is_include_type_marker() const {
	return include_type_marker;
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

void SerializerOptions::set_csv_delimiter(const String &p_delimiter) {
	csv_delimiter = p_delimiter;
	emit_changed();
}

String SerializerOptions::get_csv_delimiter() const {
	return csv_delimiter;
}

void SerializerOptions::set_csv_headers(bool p_enable) {
	csv_headers = p_enable;
	emit_changed();
}

bool SerializerOptions::is_csv_headers() const {
	return csv_headers;
}

void SerializerOptions::set_ini_value_style(IniValueSyntax p_style) {
	ERR_FAIL_INDEX(p_style, INI_VALUE_SYNTAX_MAX);
	ini_value_style = p_style;
	emit_changed();
}

SerializerOptions::IniValueSyntax SerializerOptions::get_ini_value_style() const {
	return ini_value_style;
}

void SerializerOptions::set_xml_declaration(bool p_enable) {
	xml_declaration = p_enable;
	emit_changed();
}

bool SerializerOptions::is_xml_declaration() const {
	return xml_declaration;
}

void SerializerOptions::set_infer_types(bool p_enable) {
	infer_types = p_enable;
	emit_changed();
}

bool SerializerOptions::is_infer_types() const {
	return infer_types;
}

void SerializerOptions::set_json_root_key(bool p_enable) {
	json_root_key = p_enable;
	emit_changed();
}

bool SerializerOptions::is_json_root_key() const {
	return json_root_key;
}

void SerializerOptions::set_ini_list_separator(const String &p_separator) {
	ERR_FAIL_COND_MSG(p_separator.length() != 1, "The INI list separator must be one character.");
	ini_list_separator = p_separator;
	emit_changed();
}

String SerializerOptions::get_ini_list_separator() const {
	return ini_list_separator;
}

void SerializerOptions::set_xml_cell_style(XmlCellMarkup p_style) {
	ERR_FAIL_INDEX(p_style, XML_CELL_MARKUP_MAX);
	xml_cell_style = p_style;
	emit_changed();
}

SerializerOptions::XmlCellMarkup SerializerOptions::get_xml_cell_style() const {
	return xml_cell_style;
}

void SerializerOptions::set_sqlite_mode(SqliteWriteMode p_mode) {
	ERR_FAIL_INDEX(p_mode, SQLITE_WRITE_MODE_MAX);
	sqlite_mode = p_mode;
	emit_changed();
}

SerializerOptions::SqliteWriteMode SerializerOptions::get_sqlite_mode() const {
	return sqlite_mode;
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

void SerializerOptions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_indent", "indent"), &SerializerOptions::set_indent);
	ClassDB::bind_method(D_METHOD("get_indent"), &SerializerOptions::get_indent);
	ClassDB::bind_method(D_METHOD("set_enums_as_names", "enable"), &SerializerOptions::set_enums_as_names);
	ClassDB::bind_method(D_METHOD("is_enums_as_names"), &SerializerOptions::is_enums_as_names);
	ClassDB::bind_method(D_METHOD("set_defaults", "defaults"), &SerializerOptions::set_defaults);
	ClassDB::bind_method(D_METHOD("get_defaults"), &SerializerOptions::get_defaults);
	ClassDB::bind_method(D_METHOD("set_include_type_marker", "enable"), &SerializerOptions::set_include_type_marker);
	ClassDB::bind_method(D_METHOD("is_include_type_marker"), &SerializerOptions::is_include_type_marker);
	ClassDB::bind_method(D_METHOD("set_sort_keys", "enable"), &SerializerOptions::set_sort_keys);
	ClassDB::bind_method(D_METHOD("is_sort_keys"), &SerializerOptions::is_sort_keys);
	ClassDB::bind_method(D_METHOD("set_full_precision_floats", "enable"), &SerializerOptions::set_full_precision_floats);
	ClassDB::bind_method(D_METHOD("is_full_precision_floats"), &SerializerOptions::is_full_precision_floats);
	ClassDB::bind_method(D_METHOD("set_csv_delimiter", "delimiter"), &SerializerOptions::set_csv_delimiter);
	ClassDB::bind_method(D_METHOD("get_csv_delimiter"), &SerializerOptions::get_csv_delimiter);
	ClassDB::bind_method(D_METHOD("set_csv_headers", "enable"), &SerializerOptions::set_csv_headers);
	ClassDB::bind_method(D_METHOD("is_csv_headers"), &SerializerOptions::is_csv_headers);
	ClassDB::bind_method(D_METHOD("set_ini_value_style", "style"), &SerializerOptions::set_ini_value_style);
	ClassDB::bind_method(D_METHOD("get_ini_value_style"), &SerializerOptions::get_ini_value_style);
	ClassDB::bind_method(D_METHOD("set_xml_declaration", "enable"), &SerializerOptions::set_xml_declaration);
	ClassDB::bind_method(D_METHOD("is_xml_declaration"), &SerializerOptions::is_xml_declaration);
	ClassDB::bind_method(D_METHOD("set_infer_types", "enable"), &SerializerOptions::set_infer_types);
	ClassDB::bind_method(D_METHOD("is_infer_types"), &SerializerOptions::is_infer_types);
	ClassDB::bind_method(D_METHOD("set_json_root_key", "enable"), &SerializerOptions::set_json_root_key);
	ClassDB::bind_method(D_METHOD("is_json_root_key"), &SerializerOptions::is_json_root_key);
	ClassDB::bind_method(D_METHOD("set_ini_list_separator", "separator"), &SerializerOptions::set_ini_list_separator);
	ClassDB::bind_method(D_METHOD("get_ini_list_separator"), &SerializerOptions::get_ini_list_separator);
	ClassDB::bind_method(D_METHOD("set_xml_cell_style", "style"), &SerializerOptions::set_xml_cell_style);
	ClassDB::bind_method(D_METHOD("get_xml_cell_style"), &SerializerOptions::get_xml_cell_style);
	ClassDB::bind_method(D_METHOD("set_sqlite_mode", "mode"), &SerializerOptions::set_sqlite_mode);
	ClassDB::bind_method(D_METHOD("get_sqlite_mode"), &SerializerOptions::get_sqlite_mode);
	ClassDB::bind_method(D_METHOD("set_binary_layout", "layout"), &SerializerOptions::set_binary_layout);
	ClassDB::bind_method(D_METHOD("get_binary_layout"), &SerializerOptions::get_binary_layout);
	ClassDB::bind_method(D_METHOD("set_max_record_size", "bytes"), &SerializerOptions::set_max_record_size);
	ClassDB::bind_method(D_METHOD("get_max_record_size"), &SerializerOptions::get_max_record_size);

	ADD_GROUP("Common", "");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "indent"), "set_indent", "get_indent");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enums_as_names"), "set_enums_as_names", "is_enums_as_names");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "defaults", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_defaults", "get_defaults");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "include_type_marker"), "set_include_type_marker", "is_include_type_marker");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sort_keys"), "set_sort_keys", "is_sort_keys");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "full_precision_floats"), "set_full_precision_floats", "is_full_precision_floats");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "infer_types"), "set_infer_types", "is_infer_types");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_record_size", PROPERTY_HINT_RANGE, "1,1073741824,1,or_greater,suffix:B"), "set_max_record_size", "get_max_record_size");
	ADD_GROUP("JSON", "json_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "json_root_key"), "set_json_root_key", "is_json_root_key");
	ADD_GROUP("CSV", "csv_");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "csv_delimiter"), "set_csv_delimiter", "get_csv_delimiter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "csv_headers"), "set_csv_headers", "is_csv_headers");
	ADD_GROUP("INI", "ini_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ini_value_style", PROPERTY_HINT_ENUM, "Plain,Godot Variant"), "set_ini_value_style", "get_ini_value_style");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "ini_list_separator"), "set_ini_list_separator", "get_ini_list_separator");
	ADD_GROUP("XML", "xml_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "xml_declaration"), "set_xml_declaration", "is_xml_declaration");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "xml_cell_style", PROPERTY_HINT_ENUM, "Elements,Attributes"), "set_xml_cell_style", "get_xml_cell_style");
	ADD_GROUP("SQLite", "sqlite_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sqlite_mode", PROPERTY_HINT_ENUM, "Replace,Append"), "set_sqlite_mode", "get_sqlite_mode");
	ADD_GROUP("Binary", "binary_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "binary_layout", PROPERTY_HINT_ENUM, "Rows,Columns,Raw"), "set_binary_layout", "get_binary_layout");

	BIND_ENUM_CONSTANT(INI_VALUE_SYNTAX_PLAIN);
	BIND_ENUM_CONSTANT(INI_VALUE_SYNTAX_GODOT_VARIANT);
	BIND_ENUM_CONSTANT(INI_VALUE_SYNTAX_MAX);
	BIND_ENUM_CONSTANT(XML_CELL_MARKUP_ELEMENTS);
	BIND_ENUM_CONSTANT(XML_CELL_MARKUP_ATTRIBUTES);
	BIND_ENUM_CONSTANT(XML_CELL_MARKUP_MAX);
	BIND_ENUM_CONSTANT(SQLITE_WRITE_MODE_REPLACE);
	BIND_ENUM_CONSTANT(SQLITE_WRITE_MODE_APPEND);
	BIND_ENUM_CONSTANT(SQLITE_WRITE_MODE_MAX);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_ROWS);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_COLUMNS);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_RAW);
	BIND_ENUM_CONSTANT(TABLE_LAYOUT_MAX);
}
