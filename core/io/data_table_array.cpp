/**************************************************************************/
/*  data_table_array.cpp                                                  */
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

// DataTable and arrays (#497): a typed array of resources is a table with one column per stored property, an
// Array[Dictionary] is a list of records.

#include "core/io/data_table.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/ref_counted.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

namespace {

struct ArrayKind {
	bool records = true;
	StringName native;
	Ref<Script> script;
	StringName class_name;
};

bool _array_get_kind(const Array &p_array, ArrayKind &r_kind) {
	const uint32_t builtin = p_array.get_typed_builtin();
	if (builtin == Variant::NIL || builtin == Variant::DICTIONARY) {
		return true;
	}
	if (builtin != Variant::OBJECT) {
		return false;
	}
	r_kind.records = false;
	r_kind.native = p_array.get_typed_class_name();
	r_kind.script = p_array.get_typed_script();
	r_kind.class_name = r_kind.native;
	if (r_kind.script.is_valid()) {
		r_kind.native = r_kind.script->get_instance_base_type();
		if (r_kind.script->get_global_name() != StringName()) {
			r_kind.class_name = r_kind.script->get_global_name();
		}
	}
	return true;
}

Ref<RefCounted> _array_instantiate(const ArrayKind &p_kind, String &r_error) {
	if (p_kind.script.is_valid() && p_kind.script->is_abstract()) {
		r_error = vformat("The script '%s' is abstract.", p_kind.script->get_path());
		return Ref<RefCounted>();
	}
	if (!ClassDB::class_exists(p_kind.native) || !ClassDB::is_parent_class(p_kind.native, RefCounted::get_class_static()) || !ClassDB::can_instantiate(p_kind.native)) {
		r_error = vformat("The elements must be of an instantiable RefCounted class, '%s' is not.", p_kind.native);
		return Ref<RefCounted>();
	}
	Ref<RefCounted> element(Object::cast_to<RefCounted>(ClassDB::instantiate(p_kind.native)));
	if (element.is_null()) {
		r_error = vformat("Cannot create an instance of '%s'.", p_kind.native);
		return Ref<RefCounted>();
	}
	if (p_kind.script.is_valid()) {
		element->set_script(p_kind.script);
	}
	return element;
}

constexpr int ARRAY_NESTING_MAX = 8; // A resource that holds itself is cut here.

// The stored properties of an object that a file may hold: not the script, the metadata or the internals of Resource.
bool _array_is_data_property(const PropertyInfo &p_info) {
	return (p_info.usage & PROPERTY_USAGE_STORAGE) && !(p_info.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP | PROPERTY_USAGE_INTERNAL)) && p_info.name != StringName("script") && !String(p_info.name).begins_with("metadata/") && !ClassDB::has_property(Resource::get_class_static(), p_info.name);
}

// A value as a file holds it: a resource in a file is its path, a built-in resource (sub-resource, no path) is a
// Dictionary of its stored properties; arrays and dictionaries are converted inside. Null stays null.
Variant _array_to_cell_value(const Variant &p_value, int p_depth = 0) {
	switch (p_value.get_type()) {
		case Variant::OBJECT: {
			const Ref<Resource> resource = p_value;
			if (resource.is_null()) {
				return Variant();
			}
			if (!resource->is_built_in()) {
				return resource->get_path();
			}
			if (p_depth >= ARRAY_NESTING_MAX) {
				return Variant();
			}
			Dictionary record;
			List<PropertyInfo> properties;
			resource->get_property_list(&properties);
			for (const PropertyInfo &info : properties) {
				if (!_array_is_data_property(info)) {
					continue;
				}
				const Variant value = _array_to_cell_value(resource->get(info.name), p_depth + 1);
				if (value.get_type() != Variant::NIL) {
					record[String(info.name)] = value;
				}
			}
			return record;
		}
		case Variant::ARRAY: {
			Array converted;
			for (const Variant &element : p_value.operator Array()) {
				converted.push_back(_array_to_cell_value(element, p_depth));
			}
			return converted;
		}
		case Variant::DICTIONARY: {
			Dictionary converted;
			for (const KeyValue<Variant, Variant> &entry : p_value.operator Dictionary()) {
				converted[entry.key] = _array_to_cell_value(entry.value, p_depth);
			}
			return converted;
		}
		default:
			return p_value;
	}
}

// The reverse of the above for a property: a Dictionary becomes a built-in resource of the class of the property, an
// array typed with a class gets its elements the same way. Anything else stays as it is.
Variant _array_from_cell_value(const Variant &p_value, const PropertyInfo &p_info, const Variant &p_current, int p_depth = 0);

Ref<RefCounted> _array_make_resource(const Dictionary &p_record, const String &p_class, int p_depth) {
	ArrayKind kind;
	kind.records = false;
	kind.native = p_class;
	kind.class_name = p_class;
	if (ScriptServer::is_global_class(p_class)) {
		kind.script = ResourceLoader::load(ScriptServer::get_global_class_path(p_class), "Script");
		if (kind.script.is_null()) {
			return Ref<RefCounted>();
		}
		kind.native = kind.script->get_instance_base_type();
	}
	String error;
	Ref<RefCounted> element = _array_instantiate(kind, error);
	if (element.is_null() || p_depth >= ARRAY_NESTING_MAX) {
		return element;
	}
	List<PropertyInfo> properties;
	element->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		const Variant *cell = _array_is_data_property(info) ? p_record.getptr(String(info.name)) : nullptr;
		if (cell == nullptr) {
			continue;
		}
		const Variant value = _array_from_cell_value(*cell, info, element->get(info.name), p_depth + 1);
		element->set(info.name, value);
	}
	return element;
}

Variant _array_from_cell_value(const Variant &p_value, const PropertyInfo &p_info, const Variant &p_current, int p_depth) {
	if (p_info.type == Variant::OBJECT && p_value.get_type() == Variant::DICTIONARY) {
		return _array_make_resource(p_value, p_info.hint_string.get_slicec(',', 0), p_depth);
	}
	if (p_info.type == Variant::ARRAY && p_value.get_type() == Variant::ARRAY && p_current.get_type() == Variant::ARRAY) {
		const Array current = p_current;
		if (current.get_typed_builtin() != Variant::OBJECT) {
			return p_value;
		}
		ArrayKind kind;
		_array_get_kind(current, kind);
		Array typed;
		typed.set_typed(current.get_typed_builtin(), current.get_typed_class_name(), current.get_typed_script());
		for (const Variant &element : p_value.operator Array()) {
			Variant item = element;
			if (element.get_type() == Variant::DICTIONARY) {
				item = _array_make_resource(element, kind.class_name, p_depth);
			} else if (element.get_type() == Variant::STRING || element.get_type() == Variant::STRING_NAME) {
				item = ResourceLoader::load(element);
			}
			if (item.get_type() == Variant::OBJECT) {
				typed.push_back(item);
			}
		}
		return typed;
	}
	return p_value;
}

// The schema of a typed array of resources, with the columns of resources open to both forms of a resource cell: a
// path (resource in a file) or a Dictionary (built-in resource).
Ref<DataTableSchema> _array_make_schema(const Array &p_array) {
	Ref<DataTableSchema> schema = DataTableSchema::create_from_class(p_array);
	if (schema.is_null()) {
		return schema;
	}
	const TypedArray<DataTableColumn> columns = schema->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataTableColumn> column = columns[i];
		if (column->get_value_type() == Variant::STRING && column->get_hint() == PROPERTY_HINT_FILE_PATH) {
			column->set_value_type(Variant::NIL);
			column->set_hint(PROPERTY_HINT_NONE);
		}
	}
	return schema;
}

// The rows of an array, as a codec writes them.
class ArrayRowSource : public DataTableRowSource {
	Array array;
	bool records = true;
	bool non_string_keys = false; // Some record has a key that is no String or StringName: found by its text.
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;

public:
	StringName class_name;

	// `p_schema` overrides the columns: the stored properties of the class, or the keys of the records.
	Error init(const Array &p_array, const Ref<DataTableSchema> &p_schema) {
		array = p_array;
		ArrayKind kind;
		ERR_FAIL_COND_V_MSG(!_array_get_kind(p_array, kind), ERR_INVALID_PARAMETER, "The array must be typed with a class or Dictionary, or untyped.");
		records = kind.records;
		class_name = kind.class_name;
		Ref<DataTableSchema> schema = p_schema;
		if (schema.is_null() && !records) {
			schema = _array_make_schema(p_array);
			ERR_FAIL_COND_V(schema.is_null(), ERR_INVALID_PARAMETER);
		}
		if (schema.is_valid()) {
			const TypedArray<DataTableColumn> columns = schema->get_columns();
			for (int i = 0; i < columns.size(); i++) {
				const Ref<DataTableColumn> column = columns[i];
				names.push_back(column->get_column_name());
				types.push_back(column->get_value_type());
			}
			for (int i = 0; records && i < array.size(); i++) {
				if (array[i].get_type() != Variant::DICTIONARY) {
					continue;
				}
				for (const KeyValue<Variant, Variant> &entry : array[i].operator Dictionary()) {
					non_string_keys = non_string_keys || (entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME);
				}
			}
			return OK;
		}
		// Records: the union of the keys; a column has the type of its values if all agree, else it holds any Variant.
		HashMap<StringName, uint32_t> indices;
		for (const Variant &element : array) {
			if (element.get_type() != Variant::DICTIONARY) {
				continue;
			}
			for (const KeyValue<Variant, Variant> &entry : element.operator Dictionary()) {
				non_string_keys = non_string_keys || (entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME);
				const StringName key = String(entry.key);
				Variant::Type type = entry.value.get_type();
				if (!DataTableColumn::is_data_type(type)) {
					type = Variant::NIL;
				}
				const uint32_t *index = indices.getptr(key);
				if (index == nullptr) {
					indices.insert(key, names.size());
					names.push_back(key);
					types.push_back(type);
				} else if (types[*index] != type) {
					types[*index] = Variant::NIL;
				}
			}
		}
		return OK;
	}

	virtual int get_column_count() const override { return names.size(); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return types[p_column]; }
	virtual int get_row_count() const override { return array.size(); }

	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		const Variant &element = array[p_row];
		Variant value;
		if (records) {
			if (element.get_type() != Variant::DICTIONARY) {
				return false;
			}
			const Dictionary record = element;
			const Variant *found = record.getptr(String(names[p_column]));
			if (found == nullptr) {
				found = record.getptr(names[p_column]);
			}
			if (found == nullptr && non_string_keys) {
				for (const KeyValue<Variant, Variant> &entry : record) {
					if (String(entry.key) == String(names[p_column])) {
						found = &entry.value;
						break;
					}
				}
			}
			if (found == nullptr) {
				return false;
			}
			value = *found;
		} else {
			Object *object = element;
			if (object == nullptr) {
				return false;
			}
			bool valid = false;
			value = object->get(names[p_column], &valid);
			if (!valid) {
				return false;
			}
		}
		if (value.get_type() == Variant::OBJECT || value.get_type() == Variant::ARRAY || value.get_type() == Variant::DICTIONARY) {
			value = _array_to_cell_value(value);
		}
		if (value.get_type() == Variant::NIL) {
			return false;
		}
		const Variant::Type type = types[p_column];
		if (type == Variant::NIL || type == value.get_type()) {
			r_value = value;
			return true;
		}
		return DataTableColumn::coerce(type, value, r_value);
	}
};

// Adds the cells it gets to new elements of a typed array of resources. A column without a property is ignored, a cell
// that does not convert to the property type is left at its default; both are reported once per column.
class ArrayFiller : public DataTableRowSink {
	struct Column {
		StringName name;
		Variant::Type type = Variant::NIL;
		bool ignored = false;
		int failures = 0;
		int first_row = 0;
	};

	ArrayKind kind;
	Array result;
	HashMap<StringName, PropertyInfo> property_infos;
	LocalVector<Column> columns;
	Ref<RefCounted> current;
	int rows = 0;
	String error;

public:
	Error init(const Array &p_target) {
		ERR_FAIL_COND_V_MSG(!_array_get_kind(p_target, kind) || kind.records, ERR_INVALID_PARAMETER, "The target must be an array typed with a class.");
		ERR_FAIL_COND_V_MSG(p_target.is_read_only(), ERR_LOCKED, "The target array is read-only.");
		result.set_typed(p_target.get_element_type());
		const Ref<RefCounted> sample = _array_instantiate(kind, error);
		ERR_FAIL_COND_V_MSG(sample.is_null(), ERR_CANT_CREATE, error);
		List<PropertyInfo> properties;
		sample->get_property_list(&properties);
		for (const PropertyInfo &info : properties) {
			// Never the script or the internals of Resource, also when a file has such a column.
			if (_array_is_data_property(info)) {
				property_infos.insert(info.name, info);
			}
		}
		return OK;
	}

	virtual int add_column(const StringName &p_name, Variant::Type) override {
		for (uint32_t i = 0; i < columns.size(); i++) {
			if (columns[i].name == p_name) {
				return i;
			}
		}
		Column column;
		column.name = p_name;
		const PropertyInfo *info = property_infos.getptr(p_name);
		column.ignored = info == nullptr;
		column.type = info != nullptr ? info->type : Variant::NIL;
		columns.push_back(column);
		return columns.size() - 1;
	}

	virtual void add_row() override {
		current = _array_instantiate(kind, error);
		if (current.is_valid()) {
			result.push_back(current);
		}
		rows++;
	}

	virtual void set_cell(int p_column, const Variant &p_value) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		if (column.ignored || current.is_null()) {
			return;
		}
		Variant value;
		bool converted = false;
		if (column.type == Variant::OBJECT) {
			const Variant::Type cell_type = p_value.get_type();
			if (cell_type == Variant::STRING || cell_type == Variant::STRING_NAME) {
				const String path = p_value;
				value = path.is_empty() ? Variant() : Variant(ResourceLoader::load(path));
				converted = path.is_empty() || value.get_type() == Variant::OBJECT;
			} else if (cell_type == Variant::DICTIONARY) {
				value = _array_from_cell_value(p_value, property_infos[column.name], Variant());
				converted = value.get_type() == Variant::OBJECT;
			}
		} else if ((column.type == Variant::STRING || column.type == Variant::STRING_NAME) && p_value.get_type() != Variant::STRING && p_value.get_type() != Variant::STRING_NAME) {
			converted = DataTableColumn::coerce(column.type, DataTableColumn::value_to_text(p_value), value);
		} else {
			converted = DataTableColumn::coerce(column.type, p_value, value);
			if (converted && column.type == Variant::ARRAY) {
				value = _array_from_cell_value(value, property_infos[column.name], current->get(column.name));
			}
		}
		if (!converted) {
			if (column.failures++ == 0) {
				column.first_row = rows - 1;
			}
			return;
		}
		current->set(column.name, value);
		// A property can reject a value (a typed array, a resource of another class, a setter).
		if (value.get_type() != Variant::NIL && !current->get(column.name).hash_compare(value)) {
			if (column.failures++ == 0) {
				column.first_row = rows - 1;
			}
		}
	}

	// Reports what was left out; moves the elements into `r_target`. Returns the error of the instantiation, if any.
	Error finish(Array r_target) {
		for (const Column &column : columns) {
			if (column.ignored) {
				WARN_PRINT(vformat("The column \"%s\" has no property in %s; it is ignored.", column.name, kind.class_name));
			} else if (column.failures > 0) {
				WARN_PRINT(vformat("The column \"%s\": %d cells do not convert to %s or are rejected by the property, and keep its default (first: row %d).", column.name, column.failures, Variant::get_type_name(column.type), column.first_row));
			}
		}
		ERR_FAIL_COND_V_MSG(!error.is_empty(), ERR_CANT_CREATE, error);
		r_target.clear();
		r_target.append_array(result);
		return OK;
	}
};

} // namespace

Ref<DataTable> DataTable::create_from_array(const Array &p_array, const Ref<DataTableSchema> &p_schema) {
	ArrayRowSource source;
	ERR_FAIL_COND_V(source.init(p_array, p_schema) != OK, Ref<DataTable>());
	Ref<DataTable> table;
	table.instantiate();
	if (p_schema.is_valid() || source.class_name != StringName()) {
		Ref<DataTableSchema> schema = p_schema;
		if (schema.is_null()) {
			schema = _array_make_schema(p_array);
		}
		table->set_schema(schema);
	} else {
		for (int column = 0; column < source.get_column_count(); column++) {
			table->add_column(source.get_column_name(column), source.get_column_type(column));
		}
	}
	table->set_row_name(source.class_name);
	// Rows in chunks: one record per row at a time.
	const int rows = source.get_row_count();
	const int chunk = 1024;
	for (int from = 0; from < rows; from += chunk) {
		TypedArray<Dictionary> records;
		for (int row = from; row < MIN(rows, from + chunk); row++) {
			Dictionary record;
			for (int column = 0; column < source.get_column_count(); column++) {
				Variant value;
				if (source.get_cell(row, column, value)) {
					record[String(source.get_column_name(column))] = value;
				}
			}
			records.push_back(record);
		}
		table->add_rows(records);
	}
	return table;
}

Error DataTable::fill_array(Array p_target) const {
	ArrayKind kind;
	ERR_FAIL_COND_V_MSG(!_array_get_kind(p_target, kind), ERR_INVALID_PARAMETER, "The target must be an array typed with a class or Dictionary, or untyped.");
	ERR_FAIL_COND_V_MSG(p_target.is_read_only(), ERR_LOCKED, "The target array is read-only.");
	if (kind.records) {
		p_target.clear();
		for (int row = 0; row < get_row_count(); row++) {
			p_target.push_back(get_row(row));
		}
		return OK;
	}
	ArrayFiller filler;
	Error err = filler.init(p_target);
	if (err != OK) {
		return err;
	}
	for (int column = 0; column < get_column_count(); column++) {
		filler.add_column(get_column_name(column), get_column_type(column));
	}
	for (int row = 0; row < get_row_count(); row++) {
		filler.add_row();
		for (int column = 0; column < get_column_count(); column++) {
			if (has_cell(row, column)) {
				filler.set_cell(column, get_cell(row, column));
			}
		}
	}
	return filler.finish(p_target);
}

Error DataTable::save_array(const Array &p_array, const String &p_path, const Ref<SerializerOptions> &p_options) {
	ArrayRowSource source;
	Error err = source.init(p_array, Ref<DataTableSchema>());
	if (err != OK) {
		return err;
	}
	DataTableCodecContext context = _make_context(p_options);
	context.row_name = source.class_name;
	return _write_file(p_path, context, source);
}

Error DataTable::load_array(const String &p_path, Array p_target, const Ref<SerializerOptions> &p_options) {
	ArrayKind kind;
	ERR_FAIL_COND_V_MSG(!_array_get_kind(p_target, kind), ERR_INVALID_PARAMETER, "The target must be an array typed with a class or Dictionary, or untyped.");
	if (kind.records) {
		// The table infers the types of the cells of untyped formats.
		const Ref<DataTable> table = load_table(p_path, Ref<DataTableSchema>(), p_options);
		return table.is_null() ? ERR_PARSE_ERROR : table->fill_array(p_target);
	}
	ArrayFiller filler;
	Error err = filler.init(p_target);
	if (err != OK) {
		return err;
	}
	DataTableCodecContext context = _make_context(p_options);
	const DataTableCodec *codec = nullptr;
	err = _read_file(p_path, context, filler, codec);
	if (err != OK) {
		return err;
	}
	if (!context.warning.is_empty()) {
		WARN_PRINT(context.warning);
	}
	return filler.finish(p_target);
}
