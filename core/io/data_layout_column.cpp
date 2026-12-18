/**************************************************************************/
/*  data_layout_column.cpp                                                */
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

#include "data_layout_column.h"

#include "core/object/class_db.h"

void DataLayoutColumn::set_name(const StringName &p_name) {
	name = p_name;
	emit_changed();
}

StringName DataLayoutColumn::get_name() const {
	return name;
}

void DataLayoutColumn::set_value_type(Variant::Type p_type) {
	ERR_FAIL_INDEX_MSG(int(p_type), int(Variant::VARIANT_MAX), "A column cannot have the value_type TYPE_MAX.");
	value_type = p_type;
	emit_changed();
}

Variant::Type DataLayoutColumn::get_value_type() const {
	return value_type;
}

void DataLayoutColumn::set_kind(ColumnKind p_kind) {
	kind = p_kind;
	emit_changed();
}

DataLayoutColumn::ColumnKind DataLayoutColumn::get_kind() const {
	return kind;
}

void DataLayoutColumn::set_enum_names(const PackedStringArray &p_names) {
	enum_names = p_names;
	emit_changed();
}

PackedStringArray DataLayoutColumn::get_enum_names() const {
	return enum_names;
}

void DataLayoutColumn::set_object_class(const StringName &p_class) {
	object_class = p_class;
	emit_changed();
}

StringName DataLayoutColumn::get_object_class() const {
	return object_class;
}

bool DataLayoutColumn::is_kind_of_type(ColumnKind p_kind, Variant::Type p_type) {
	switch (p_kind) {
		case KIND_NONE:
			return true;
		case KIND_ENUM:
		case KIND_FLAGS:
			return p_type == Variant::INT;
		case KIND_RESOURCE_PATH:
			return p_type == Variant::OBJECT || p_type == Variant::STRING;
		case KIND_NODE_PATH:
			return p_type == Variant::OBJECT;
	}
	return false;
}

DataLayoutColumn::ColumnKind DataLayoutColumn::get_effective_kind() const {
	if (!is_kind_of_type(kind, value_type)) {
		WARN_PRINT(vformat("The column \"%s\" has a kind that does not fit its value_type; the kind is ignored.", name));
		return KIND_NONE;
	}
	return kind;
}

PropertyInfo DataLayoutColumn::to_property_info() const {
	PropertyInfo info(value_type, name);
	const ColumnKind effective = get_effective_kind();
	switch (effective) {
		case KIND_ENUM:
		case KIND_FLAGS: {
			info.hint = effective == KIND_ENUM ? PROPERTY_HINT_ENUM : PROPERTY_HINT_FLAGS;
			info.hint_string = String(",").join(enum_names);
		} break;
		case KIND_RESOURCE_PATH: {
			if (value_type == Variant::OBJECT) {
				info.hint = PROPERTY_HINT_RESOURCE_TYPE;
				info.hint_string = object_class == StringName() ? String("Resource") : String(object_class);
				info.class_name = StringName(info.hint_string);
			} else {
				info.hint = PROPERTY_HINT_FILE;
			}
		} break;
		case KIND_NODE_PATH: {
			info.hint = PROPERTY_HINT_NODE_TYPE;
			info.hint_string = object_class == StringName() ? String("Node") : String(object_class);
			info.class_name = StringName(info.hint_string);
		} break;
		default: {
			if (value_type == Variant::NODE_PATH && object_class != StringName()) {
				info.hint = PROPERTY_HINT_NODE_PATH_VALID_TYPES;
				info.hint_string = object_class;
			} else if (value_type == Variant::OBJECT || value_type == Variant::DICTIONARY || value_type == Variant::ARRAY) {
				info.class_name = object_class;
			}
		} break;
	}
	return info;
}

Dictionary DataLayoutColumn::get_property_info() const {
	return Dictionary(to_property_info());
}

void DataLayoutColumn::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_column_name", "name"), &DataLayoutColumn::set_name);
	ClassDB::bind_method(D_METHOD("get_column_name"), &DataLayoutColumn::get_name);
	ClassDB::bind_method(D_METHOD("set_value_type", "value_type"), &DataLayoutColumn::set_value_type);
	ClassDB::bind_method(D_METHOD("get_value_type"), &DataLayoutColumn::get_value_type);
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &DataLayoutColumn::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &DataLayoutColumn::get_kind);
	ClassDB::bind_method(D_METHOD("set_enum_names", "enum_names"), &DataLayoutColumn::set_enum_names);
	ClassDB::bind_method(D_METHOD("get_enum_names"), &DataLayoutColumn::get_enum_names);
	ClassDB::bind_method(D_METHOD("set_object_class", "object_class"), &DataLayoutColumn::set_object_class);
	ClassDB::bind_method(D_METHOD("get_object_class"), &DataLayoutColumn::get_object_class);
	ClassDB::bind_method(D_METHOD("get_property_info"), &DataLayoutColumn::get_property_info);

	String types;
	for (int i = 0; i < Variant::VARIANT_MAX; i++) {
		types += (i == 0 ? "" : ",") + Variant::get_type_name(Variant::Type(i)) + ":" + itos(i);
	}
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "name"), "set_column_name", "get_column_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value_type", PROPERTY_HINT_ENUM, types), "set_value_type", "get_value_type");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "None,Enum,Flags,Resource Path,Node Path"), "set_kind", "get_kind");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "enum_names"), "set_enum_names", "get_enum_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "object_class"), "set_object_class", "get_object_class");

	BIND_ENUM_CONSTANT(KIND_NONE);
	BIND_ENUM_CONSTANT(KIND_ENUM);
	BIND_ENUM_CONSTANT(KIND_FLAGS);
	BIND_ENUM_CONSTANT(KIND_RESOURCE_PATH);
	BIND_ENUM_CONSTANT(KIND_NODE_PATH);
}
