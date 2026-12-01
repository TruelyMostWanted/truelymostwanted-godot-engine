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

// A resource cell is the path of the resource; one without a path is absent.
bool _array_object_to_cell(const Variant &p_value, Variant &r_value) {
	const Ref<Resource> resource = p_value;
	if (resource.is_null() || resource->get_path().is_empty()) {
		return false;
	}
	r_value = resource->get_path();
	return true;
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
			schema = DataTableSchema::create_from_class(p_array);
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
		if (value.get_type() == Variant::OBJECT) {
			return _array_object_to_cell(value, r_value);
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
	HashMap<StringName, Variant::Type> property_types;
	LocalVector<Column> columns;
	Ref<RefCounted> current;
	int rows = 0;
	String error;

public:
	// The stored properties of the class in order: the columns of layouts without a header (binary RAW).
	Dictionary get_expected_columns() const {
		Dictionary expected;
		for (const KeyValue<StringName, Variant::Type> &entry : property_types) {
			expected[String(entry.key)] = int(entry.value);
		}
		return expected;
	}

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
			if ((info.usage & PROPERTY_USAGE_STORAGE) && info.name != StringName("script") && !String(info.name).begins_with("metadata/") && !ClassDB::has_property(Resource::get_class_static(), info.name)) {
				property_types.insert(info.name, info.type);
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
		const Variant::Type *type = property_types.getptr(p_name);
		column.ignored = type == nullptr;
		column.type = type != nullptr ? *type : Variant::NIL;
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
			}
		} else if ((column.type == Variant::STRING || column.type == Variant::STRING_NAME) && p_value.get_type() != Variant::STRING && p_value.get_type() != Variant::STRING_NAME) {
			converted = DataTableColumn::coerce(column.type, DataTableColumn::value_to_text(p_value), value);
		} else {
			converted = DataTableColumn::coerce(column.type, p_value, value);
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
			schema = DataTableSchema::create_from_class(p_array);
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
	context.expected_columns = filler.get_expected_columns();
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
