/**************************************************************************/
/*  data_layout.cpp                                                       */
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

#include "data_layout.h"

#include "core/io/data_mapper.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

#include <functional>

static Ref<DataLayoutColumn> _make_column(const String &p_name, Variant::Type p_type) {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	column->set_name(p_name);
	column->set_value_type(p_type);
	return column;
}

// The column of one variable, from its PropertyInfo (and the typed container it holds, if any).
static Ref<DataLayoutColumn> _column_from_property(const PropertyInfo &p_info, const Variant &p_current, const String &p_name) {
	Ref<DataLayoutColumn> column = _make_column(p_name, p_info.type);
	switch (p_info.type) {
		case Variant::INT: {
			PackedStringArray names;
			PackedInt64Array values;
			if (DataMapper::get_enum_names(p_info, names, values)) {
				PackedStringArray entries;
				int64_t next = 0;
				for (int i = 0; i < names.size(); i++) {
					entries.push_back(values[i] == next ? names[i] : vformat("%s:%d", names[i], values[i]));
					next = values[i] + 1;
				}
				column->set_kind(p_info.hint == PROPERTY_HINT_FLAGS || (p_info.usage & PROPERTY_USAGE_CLASS_IS_BITFIELD) ? DataLayoutColumn::KIND_FLAGS : DataLayoutColumn::KIND_ENUM);
				column->set_enum_names(entries);
			}
		} break;
		case Variant::STRING: {
			if (p_info.hint == PROPERTY_HINT_FILE || p_info.hint == PROPERTY_HINT_GLOBAL_FILE) {
				column->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
			}
		} break;
		case Variant::OBJECT: {
			if (p_info.hint == PROPERTY_HINT_NODE_TYPE) {
				column->set_kind(DataLayoutColumn::KIND_NODE_PATH);
				column->set_object_class(p_info.hint_string);
			} else {
				column->set_object_class(p_info.hint == PROPERTY_HINT_RESOURCE_TYPE ? StringName(p_info.hint_string.get_slicec(',', 0)) : p_info.class_name);
				// An engine resource class (Texture2D, AudioStream, PackedScene) is stored as its path; a script class is a record
				// inside the record, so it stays KIND_NONE with its class (Values-And-Rules, "How each kind of value is written").
				const StringName object_class = column->get_object_class();
				if (!object_class.is_empty() && ClassDB::class_exists(object_class) && ClassDB::is_parent_class(object_class, "Resource") && object_class != StringName("Resource")) {
					column->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
				}
			}
		} break;
		case Variant::NODE_PATH: {
			if (p_info.hint == PROPERTY_HINT_NODE_PATH_VALID_TYPES) {
				column->set_object_class(p_info.hint_string.get_slicec(',', 0));
			}
		} break;
		case Variant::ARRAY: {
			Variant::Type element = Variant::NIL;
			StringName element_class;
			if (p_current.get_type() == Variant::ARRAY && Array(p_current).is_typed()) {
				element = Variant::Type(Array(p_current).get_typed_builtin());
				element_class = Array(p_current).get_typed_class_name();
				// A list of script objects names its script class, not the native base (else the inner fields are lost).
				const Ref<Script> script = Array(p_current).get_typed_script();
				if (script.is_valid() && !script->get_global_name().is_empty()) {
					element_class = script->get_global_name();
				}
			} else if (p_info.hint == PROPERTY_HINT_ARRAY_TYPE) {
				const Variant::Type named = Variant::get_type_by_name(p_info.hint_string);
				if (named != Variant::VARIANT_MAX && named != Variant::NIL) {
					element = named;
				} else {
					element = Variant::OBJECT;
					element_class = p_info.hint_string;
				}
			}
			switch (element) {
				case Variant::INT:
					column->set_value_type(Variant::PACKED_INT64_ARRAY);
					break;
				case Variant::FLOAT:
					column->set_value_type(Variant::PACKED_FLOAT64_ARRAY);
					break;
				case Variant::STRING:
					column->set_value_type(Variant::PACKED_STRING_ARRAY);
					break;
				case Variant::VECTOR2:
					column->set_value_type(Variant::PACKED_VECTOR2_ARRAY);
					break;
				case Variant::VECTOR3:
					column->set_value_type(Variant::PACKED_VECTOR3_ARRAY);
					break;
				case Variant::VECTOR4:
					column->set_value_type(Variant::PACKED_VECTOR4_ARRAY);
					break;
				case Variant::COLOR:
					column->set_value_type(Variant::PACKED_COLOR_ARRAY);
					break;
				default:
					column->set_object_class(element_class);
					break;
			}
		} break;
		default:
			break;
	}
	return column;
}

static String _normalize(const String &p_name) {
	return p_name.strip_edges().to_snake_case();
}

static Ref<DataLayout> _finish_layout(const TypedArray<DataLayoutColumn> &p_columns) {
	HashSet<String> names;
	for (int i = 0; i < p_columns.size(); i++) {
		Ref<DataLayoutColumn> column = p_columns[i];
		const String key = _normalize(column->get_name());
		if (names.has(key)) {
			ERR_PRINT(vformat("DataLayout: two columns are named \"%s\" in different cases.", key));
			return Ref<DataLayout>();
		}
		names.insert(key);
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(p_columns);
	return layout;
}

void DataLayout::set_key_column(const StringName &p_column) {
	key_column = p_column;
	emit_changed();
}

StringName DataLayout::get_key_column() const {
	return key_column;
}

void DataLayout::set_columns(const TypedArray<DataLayoutColumn> &p_columns) {
	columns = p_columns;
	emit_changed();
}

TypedArray<DataLayoutColumn> DataLayout::get_columns() const {
	return columns;
}

Ref<DataLayout> DataLayout::create_from_class(const Variant &p_type, const Ref<DataMapperOptions> &p_options) {
	DataMapper *mapper = DataMapper::get_singleton();
	ERR_FAIL_NULL_V(mapper, Ref<DataLayout>());
	if (p_type.get_type() == Variant::NIL || p_type.get_type() == Variant::INT) {
		ERR_PRINT("DataLayout.create_from_class() needs a script class or the name of a class.");
		return Ref<DataLayout>();
	}
	Ref<DataResult> made = mapper->try_from_values(Dictionary(), p_type, p_options);
	if (!made->is_ok() || made->get_value().get_type() != Variant::OBJECT) {
		ERR_PRINT(vformat("DataLayout.create_from_class(): %s", made->get_error_message()));
		return Ref<DataLayout>();
	}
	Object *object = made->get_value();
	ERR_FAIL_NULL_V(object, Ref<DataLayout>());
	LocalVector<PropertyInfo> properties;
	DataMapper::get_mapped_properties(object, properties);
	HashSet<String> selected;
	if (p_options.is_valid() && p_options->get_selection().is_valid()) {
		for (const String &entry : p_options->get_selection()->get_properties()) {
			selected.insert(_normalize(entry.get_slicec('.', 0)));
		}
	}
	TypedArray<DataLayoutColumn> list;
	for (const PropertyInfo &info : properties) {
		if (!selected.is_empty() && !selected.has(_normalize(info.name))) {
			continue;
		}
		list.push_back(_column_from_property(info, object->get(info.name), String(info.name).to_snake_case()));
	}
	if (!Object::cast_to<RefCounted>(object)) {
		memdelete(object);
	}
	return _finish_layout(list);
}

static Variant::Type _guess_text_type(const String &p_text) {
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return Variant::NIL;
	}
	if (text.length() > 1 && text[0] == '0' && text[1] != '.') {
		return Variant::STRING; // 007 is an identifier, not a number.
	}
	if (text.is_valid_int()) {
		return Variant::INT;
	}
	if (text.is_valid_float()) {
		return Variant::FLOAT;
	}
	if (text == "true" || text == "false") {
		return Variant::BOOL;
	}
	return Variant::STRING;
}

// The columns of a record; the keys of the records inside a list or a Dictionary value follow as `<name>.<key>`, so the values
// of a nested record are typed by their own columns (#868 S3).
static void _add_record_columns(const Dictionary &p_record, const String &p_prefix, TypedArray<DataLayoutColumn> &r_list) {
	for (const Variant &key : p_record.get_key_list()) {
		const Variant &value = p_record[key];
		Variant::Type type = value.get_type();
		if (type == Variant::STRING || type == Variant::STRING_NAME) {
			type = _guess_text_type(value);
		}
		const String name = p_prefix + String(key);
		r_list.push_back(_make_column(name, type));
		Variant inner = value;
		if (inner.get_type() == Variant::ARRAY && !Array(inner).is_empty()) {
			inner = Array(inner)[0];
		}
		if (inner.get_type() == Variant::DICTIONARY) {
			_add_record_columns(inner, name + ".", r_list);
		}
	}
}

Ref<DataLayout> DataLayout::create_from_record(const Dictionary &p_record) {
	TypedArray<DataLayoutColumn> list;
	_add_record_columns(p_record, String(), list);
	return _finish_layout(list);
}

Ref<DataLayout> DataLayout::create_from_array(const Array &p_array, const Ref<DataMapperOptions> &p_options) {
	// An Array typed Dictionary holds records (NodeRecords::collect()): its keys are the columns, as untyped (#868 no. 19).
	if (p_array.is_typed() && p_array.get_typed_builtin() != Variant::DICTIONARY) {
		const Variant::Type element = Variant::Type(p_array.get_typed_builtin());
		if (element == Variant::OBJECT) {
			// A native class gives a null script Object: only a valid script stands for the class.
			const Ref<Script> script = p_array.get_typed_script();
			return create_from_class(script.is_valid() ? Variant(script) : Variant(String(p_array.get_typed_class_name())), p_options);
		}
		TypedArray<DataLayoutColumn> list;
		list.push_back(_make_column("value", element));
		return _finish_layout(list);
	}
	if (p_array.is_empty()) {
		return _finish_layout(TypedArray<DataLayoutColumn>());
	}
	const Variant &first = p_array[0];
	if (first.get_type() == Variant::DICTIONARY) {
		return create_from_record(first);
	}
	if (first.get_type() == Variant::OBJECT) {
		Object *object = first;
		ERR_FAIL_NULL_V(object, Ref<DataLayout>());
		Ref<Script> script = object->get_script();
		return create_from_class(script.is_valid() ? Variant(script) : Variant(String(object->get_class_name())), p_options);
	}
	TypedArray<DataLayoutColumn> list;
	list.push_back(_make_column("value", first.get_type()));
	return _finish_layout(list);
}

int DataLayout::find_column(const String &p_name) const {
	const String wanted = _normalize(p_name);
	const String first_segment = _normalize(p_name.get_slicec('.', 0));
	int by_segment = -1;
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		const String column_name = _normalize(column->get_name());
		if (column_name == wanted) {
			return i;
		}
		if (by_segment < 0 && column_name == first_segment) {
			by_segment = i;
		}
	}
	return by_segment;
}

Ref<DataLayoutColumn> DataLayout::get_column(const String &p_name) const {
	const int index = find_column(p_name);
	return index < 0 ? Ref<DataLayoutColumn>() : Ref<DataLayoutColumn>(columns[index]);
}

namespace {
struct CellWarning {
	int first_record = 0;
	int count = 0;
	String sample;
};
} //namespace

Ref<DataResult> DataLayout::convert_values(const Variant &p_values) const {
	bool single = false;
	Array records;
	if (p_values.get_type() == Variant::DICTIONARY) {
		single = true;
		records.push_back(p_values);
	} else if (p_values.get_type() == Variant::ARRAY) {
		records = p_values;
	} else {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "convert_values() needs a record or a list of records.");
	}
	DataMapper *mapper = DataMapper::get_singleton();
	const DataMapper::Settings settings = mapper->get_project_settings();
	HashMap<String, CellWarning> warnings;
	LocalVector<String> order;
	// The text cells of the records inside a list or a Dictionary value: typed by the column `<prefix>.<key>` when the layout has one.
	std::function<Variant(const Variant &, const String &)> convert_nested = [&](const Variant &p_cell, const String &p_prefix) -> Variant {
		if (p_cell.get_type() == Variant::ARRAY) {
			Array nested_list;
			for (const Variant &item : Array(p_cell)) {
				nested_list.push_back(convert_nested(item, p_prefix));
			}
			return nested_list;
		}
		if (p_cell.get_type() != Variant::DICTIONARY) {
			return p_cell;
		}
		Dictionary nested_record;
		for (const Variant &nested_key : Dictionary(p_cell).get_key_list()) {
			const Variant value = Dictionary(p_cell)[nested_key];
			const String nested_name = p_prefix + "." + String(nested_key);
			const int nested_index = find_column(nested_name);
			Variant result = value;
			if (value.get_type() == Variant::ARRAY || value.get_type() == Variant::DICTIONARY) {
				result = convert_nested(value, nested_name);
			} else if (value.get_type() == Variant::STRING && nested_index >= 0 && _normalize(Ref<DataLayoutColumn>(columns[nested_index])->get_name()) == _normalize(nested_name)) {
				const Ref<DataLayoutColumn> column = columns[nested_index];
				const PropertyInfo info = column->to_property_info();
				const DataLayoutColumn::ColumnKind kind = column->get_effective_kind();
				if (info.type != Variant::NIL && info.type != Variant::STRING && !String(value).is_empty() && kind != DataLayoutColumn::KIND_ENUM && kind != DataLayoutColumn::KIND_FLAGS) {
					const Ref<DataResult> converted = DataResult::create(Variant(), OK);
					const Variant typed_value = mapper->plain_to_value(value, info, settings, nested_name, converted.ptr());
					if (converted->is_ok()) {
						result = typed_value;
					}
				}
			}
			nested_record[nested_key] = result;
		}
		return nested_record;
	};
	Array out;
	for (int r = 0; r < records.size(); r++) {
		if (records[r].get_type() != Variant::DICTIONARY) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("Record %d is no dictionary.", r), 0, 0, vformat("[%d]", r));
		}
		const Dictionary record = records[r];
		Dictionary typed;
		for (const Variant &key : record.get_key_list()) {
			const String column_name = String(key);
			const Variant &cell = record[key];
			const int index = find_column(column_name);
			if (cell.get_type() == Variant::ARRAY || cell.get_type() == Variant::DICTIONARY) {
				typed[key] = convert_nested(cell, column_name); // The records of an inner list have columns `<name>.<key>`.
				continue;
			}
			if (index < 0 || cell.get_type() != Variant::STRING) {
				typed[key] = cell; // No column, or a value that is typed already.
				continue;
			}
			const Ref<DataLayoutColumn> column = columns[index];
			PropertyInfo info = column->to_property_info();
			const bool part = _normalize(column_name) != _normalize(column->get_name());
			if (part) {
				const Variant::Type type = column->get_value_type();
				if (!DataMapper::has_parts(type) && type != Variant::COLOR) {
					typed[key] = cell;
					continue;
				}
				info = PropertyInfo(DataMapper::has_integer_parts(type) ? Variant::INT : Variant::FLOAT, column_name);
			}
			const String text = String(cell);
			if ((text.is_empty() && info.type != Variant::STRING) || info.type == Variant::NIL || info.type == Variant::STRING) {
				typed[key] = cell;
				continue;
			}
			const Ref<DataResult> converted = DataResult::create(Variant(), OK);
			const Variant value = mapper->plain_to_value(cell, info, settings, column_name, converted.ptr());
			if (!converted->is_ok()) {
				typed[key] = cell; // Keeps its text.
				CellWarning *warning = warnings.getptr(column_name);
				if (warning == nullptr) {
					warnings[column_name] = CellWarning{ r, 1, text };
					order.push_back(column_name);
				} else {
					warning->count++;
				}
				continue;
			}
			const DataLayoutColumn::ColumnKind kind = part ? DataLayoutColumn::KIND_NONE : column->get_effective_kind();
			typed[key] = (kind == DataLayoutColumn::KIND_ENUM || kind == DataLayoutColumn::KIND_FLAGS) ? cell : value; // Enums stay names.
		}
		out.push_back(typed);
	}
	PackedStringArray warning_list;
	for (const String &column_name : order) {
		const CellWarning &warning = warnings[column_name];
		if (warning_list.size() == 100) {
			warning_list.push_back(vformat("%d more", int(order.size()) - 100));
			break;
		}
		warning_list.push_back(vformat("variable \"%s\": \"%s\" does not convert in %d records (first in record %d)", column_name, warning.sample, warning.count, warning.first_record));
	}
	return DataResult::create(single ? Variant(out[0]) : Variant(out), OK, String(), 0, 0, String(), warning_list);
}

void DataLayout::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_key_column", "column"), &DataLayout::set_key_column);
	ClassDB::bind_method(D_METHOD("get_key_column"), &DataLayout::get_key_column);
	ClassDB::bind_method(D_METHOD("set_columns", "columns"), &DataLayout::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &DataLayout::get_columns);
	ClassDB::bind_static_method("DataLayout", D_METHOD("create_from_class", "type", "options"), &DataLayout::create_from_class, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_static_method("DataLayout", D_METHOD("create_from_array", "array", "options"), &DataLayout::create_from_array, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_static_method("DataLayout", D_METHOD("create_from_record", "record"), &DataLayout::create_from_record);
	ClassDB::bind_method(D_METHOD("find_column", "name"), &DataLayout::find_column);
	ClassDB::bind_method(D_METHOD("get_column", "name"), &DataLayout::get_column);
	ClassDB::bind_method(D_METHOD("convert_values", "values"), &DataLayout::convert_values);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "columns", PROPERTY_HINT_ARRAY_TYPE, "DataLayoutColumn"), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "key_column"), "set_key_column", "get_key_column");
}
