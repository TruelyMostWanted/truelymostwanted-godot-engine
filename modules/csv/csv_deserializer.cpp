/**************************************************************************/
/*  csv_deserializer.cpp                                                  */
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

#include "csv_deserializer.h"

#include "csv_layout_file.h"
#include "csv_reader.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/container_type_validate.h"
#include "scene/main/load_request_data.h"

namespace {
// What the call asks for: a list of records, a Dictionary keyed by a column, one record, or plain text values.
enum Shape {
	SHAPE_LIST,
	SHAPE_KEYED,
	SHAPE_ONE,
	SHAPE_PLAIN,
};

struct Request {
	Shape shape = SHAPE_PLAIN;
	bool into = false; // A typed target that is filled, not a type that is built.
	Variant type; // The type or the target.
	Ref<DataLayout> element_layout; // The layout of one record of the type (null: unknown).
	bool converted = false; // The class of the records has a converter.
	// For a request, see `_collect_layouts()`: the layouts of the classes inside the records. Null: it alone reads its values.
	HashMap<StringName, Ref<DataLayout>> class_layouts;
};

// What is known of the rows of the main table besides their cells.
struct MainTable {
	PackedInt32Array lines; // The line of every row, for errors. Empty: unknown.
	HashSet<String> keys; // The keys so far, also of the blocks before.
};

// What an empty cell of one column reads as.
struct EmptyCell {
	Variant value; // Null: the cell is left out.
	bool in_object = false; // The column belongs to an object inside the record.
};
} //namespace

static String _deserializer_message(const char *p_call, const Ref<DataResult> &p_result) {
	return vformat("CSVDeserializer.%s(): %s", p_call, p_result->get_error_message());
}

static Ref<DataResult> _fail(Error p_error, const String &p_message, const String &p_variable = String()) {
	return DataResult::create(Variant(), p_error, p_message, 0, 0, p_variable);
}

// The layout of one record of a type or target: the element of a list, the value of a Dictionary, the class itself.
static Ref<DataLayout> _element_layout(const Variant &p_type, const Ref<DataMapperOptions> &p_mapping) {
	switch (p_type.get_type()) {
		case Variant::ARRAY:
			return DataLayout::create_from_array(p_type, p_mapping);
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_type;
			if (dictionary.get_typed_value_builtin() != Variant::OBJECT) {
				return Ref<DataLayout>();
			}
			const Variant script = dictionary.get_typed_value_script();
			return DataLayout::create_from_class(script.get_type() == Variant::OBJECT ? script : Variant(String(dictionary.get_typed_value_class_name())), p_mapping);
		}
		case Variant::STRING:
		case Variant::STRING_NAME:
			return DataLayout::create_from_class(p_type, p_mapping);
		case Variant::OBJECT: {
			Object *object = p_type;
			if (object == nullptr) {
				return Ref<DataLayout>();
			}
			if (Object::cast_to<Script>(object) != nullptr) {
				return DataLayout::create_from_class(p_type, p_mapping);
			}
			Ref<Script> script = object->get_script();
			return DataLayout::create_from_class(script.is_valid() ? Variant(script) : Variant(String(object->get_class_name())), p_mapping);
		}
		default:
			return Ref<DataLayout>();
	}
}

// The type of the elements of a typed container for DataMapper; null when it is not typed.
static Variant _get_element_type(const ContainerType &p_type) {
	if (p_type.variant_type != Variant::OBJECT) {
		return p_type.variant_type == Variant::NIL ? Variant() : Variant(p_type.variant_type);
	}
	return p_type.script.is_valid() ? Variant(p_type.script) : Variant(String(p_type.class_name));
}

static Error _make_request(const Variant &p_type, bool p_into, const Ref<CSVOptions> &p_options, Request &r_request, String &r_message) {
	r_request.into = p_into;
	r_request.type = p_type;
	switch (p_type.get_type()) {
		case Variant::NIL:
			ERR_FAIL_COND_V(p_into, ERR_INVALID_PARAMETER);
			r_request.shape = SHAPE_PLAIN;
			return OK;
		case Variant::INT: {
			const int64_t builtin = p_type;
			if (builtin == Variant::ARRAY) {
				r_request.shape = SHAPE_LIST;
			} else if (builtin == Variant::DICTIONARY) {
				r_request.shape = SHAPE_KEYED;
			} else {
				r_message = "A CSV file holds records: the type is a class, a typed Array or a typed Dictionary.";
				return ERR_INVALID_PARAMETER;
			}
			return OK;
		}
		case Variant::ARRAY:
			r_request.shape = SHAPE_LIST;
			break;
		case Variant::DICTIONARY:
			r_request.shape = SHAPE_KEYED;
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::OBJECT:
			r_request.shape = SHAPE_ONE;
			break;
		default:
			r_message = "The type is not a script class, a class name, a typed Array or Dictionary, or a typed target.";
			return ERR_INVALID_PARAMETER;
	}
	r_request.element_layout = _element_layout(p_type, p_options->get_mapping());
	Variant element_type = p_type;
	if (p_type.get_type() == Variant::ARRAY) {
		element_type = _get_element_type(Array(p_type).get_element_type());
	} else if (p_type.get_type() == Variant::DICTIONARY) {
		element_type = _get_element_type(Dictionary(p_type).get_value_type());
	}
	r_request.converted = DataMapper::get_singleton()->has_converter(element_type);
	return OK;
}

// The names of the inner tables of a type, `<prefix>.<variable>`: one per list of objects inside a record. `r_converted`: the
// variables of classes with a converter. It decides whether they have inner tables or a text in the cell, so none is missing.
static void _collect_inner(const String &p_prefix, const Ref<DataLayout> &p_layout, const Ref<DataMapperOptions> &p_mapping, int p_depth, Vector<String> &r_names, Vector<String> &r_converted) {
	if (p_layout.is_null() || p_depth > 8) {
		return;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null() || column->get_object_class() == StringName()) {
			continue;
		}
		const String name = p_prefix + "." + String(column->get_name());
		if (DataMapper::get_singleton()->has_converter(String(column->get_object_class()))) {
			r_converted.push_back(name);
			continue;
		}
		if (column->get_value_type() != Variant::ARRAY) {
			continue;
		}
		r_names.push_back(name);
		_collect_inner(name, DataLayout::create_from_class(String(column->get_object_class()), p_mapping), p_mapping, p_depth + 1, r_names, r_converted);
	}
}

// The empty value of a column the layout types as a text, a list or a date: CSV writes that value as an empty cell (#810).
// The names are in snake case: the file may use another name style.
static HashMap<String, Variant> _empty_cell_values(const Ref<DataLayout> &p_layout) {
	HashMap<String, Variant> values;
	if (p_layout.is_null()) {
		return values;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		const Variant::Type type = column->get_value_type();
		const bool has_empty_text = type == Variant::STRING || type == Variant::STRING_NAME || type == Variant::NODE_PATH || type == Variant::DATE_TIME || type == Variant::ARRAY || (type >= Variant::PACKED_BYTE_ARRAY && type <= Variant::PACKED_VECTOR4_ARRAY);
		if (has_empty_text) {
			Variant empty;
			Callable::CallError call_error;
			Variant::construct(type, empty, nullptr, 0, call_error);
			values.insert(String(column->get_name()).to_snake_case(), empty);
		}
	}
	return values;
}

// The class of the objects in a variable; empty when it holds none.
static StringName _get_inner_class(const Ref<DataLayoutColumn> &p_column) {
	const bool holds_object = p_column->get_value_type() == Variant::OBJECT || p_column->get_value_type() == Variant::ARRAY;
	return holds_object && p_column->get_kind() != DataLayoutColumn::KIND_NODE_PATH ? p_column->get_object_class() : StringName();
}

// Null for an unknown class and for one with a converter: it alone reads the values.
static Ref<DataLayout> _class_layout(const Request &p_request, const StringName &p_class) {
	if (const Ref<DataLayout> *made = p_request.class_layouts.getptr(p_class)) {
		return *made;
	}
	if (p_class == StringName() || !(ClassDB::class_exists(p_class) || ScriptServer::is_global_class(p_class)) || DataMapper::get_singleton()->has_converter(p_class)) {
		return Ref<DataLayout>();
	}
	return DataLayout::create_from_class(String(p_class));
}

// Makes the layouts of all classes inside the records before a request starts. A layout is made from an object of the class:
// its `_init()` belongs on the main thread, and the worker asks for the layout. Resources of the engine are left out, they
// stand in the file as a path.
static void _collect_layouts(const Ref<DataLayout> &p_layout, Request &r_request) {
	if (p_layout.is_null()) {
		return;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		const StringName name = column.is_valid() ? _get_inner_class(column) : StringName();
		if (name == StringName() || column->get_kind() == DataLayoutColumn::KIND_RESOURCE_PATH || r_request.class_layouts.has(name)) {
			continue;
		}
		bool can_make = ClassDB::class_exists(name) && ClassDB::can_instantiate(name); // Alone it prints an error for a script class.
		if (ScriptServer::is_global_class(name)) {
			const Ref<Script> script = ResourceLoader::load(ScriptServer::get_global_class_path(name), "Script");
			can_make = script.is_valid() && !script->is_abstract() && ClassDB::can_instantiate(script->get_instance_base_type());
		}
		const Ref<DataLayout> layout = can_make ? _class_layout(r_request, name) : Ref<DataLayout>();
		r_request.class_layouts.insert(name, layout);
		_collect_layouts(layout, r_request);
	}
}

// The layout of the class of the objects below `p_path` (the variables from the record of `p_layout` down to them).
// Null when a variable on the way holds no object of a known class, or one of a class with a converter: it alone reads the values.
static Ref<DataLayout> _object_layout(const Request &p_request, const Ref<DataLayout> &p_layout, const Vector<String> &p_path) {
	Ref<DataLayout> layout = p_layout;
	for (const String &variable : p_path) {
		if (layout.is_null()) {
			return Ref<DataLayout>();
		}
		const String wanted = variable.to_snake_case(); // The file may use another name style.
		StringName object_class;
		const TypedArray<DataLayoutColumn> columns = layout->get_columns();
		for (int i = 0; i < columns.size(); i++) {
			const Ref<DataLayoutColumn> column = columns[i];
			if (column.is_valid() && String(column->get_name()).to_snake_case() == wanted) {
				object_class = _get_inner_class(column);
				break;
			}
		}
		layout = _class_layout(p_request, object_class);
	}
	return layout;
}

// The empty value of a column of an object inside (`reward.at`), by the class of the object; null when it has none.
static Variant _inner_empty_value(const Request &p_request, const Ref<DataLayout> &p_layout, const String &p_column) {
	Vector<String> path = DataMapper::split_column(p_column);
	const String variable = path[path.size() - 1].to_snake_case();
	path.resize(path.size() - 1);
	const HashMap<String, Variant> values = _empty_cell_values(_object_layout(p_request, p_layout, path));
	const Variant *value = values.getptr(variable);
	return value == nullptr ? Variant() : *value;
}

// Whether the object that holds the column (`reward` of `reward.at`) has a cell with text.
static bool _has_object_text(const Dictionary &p_record, const String &p_column) {
	const String prefix = p_column.substr(0, p_column.rfind_char('.') + 1);
	for (const KeyValue<Variant, Variant> &kv : p_record) {
		if (!String(kv.value).is_empty() && String(kv.key).begins_with(prefix)) {
			return true;
		}
	}
	return false;
}

// The next records of a reader as rows, about `p_max_bytes` of the file. An empty cell of a text, list or date column in
// `p_empty_values` reads as that value, also in an object inside, unless all cells of that object are empty (the object is
// null); any other empty cell is left out (the variable keeps its class default). `p_type_layout`: the class of the rows,
// null without a type; it alone types the objects inside, because without a type their filled cells stay text.
// `r_empty_cells`: by column, filled at its first empty cell; one per table.
static void _read_rows(const Request &p_request, const Ref<CSVReader> &p_reader, const HashMap<String, Variant> &p_empty_values, const Ref<DataLayout> &p_type_layout, HashMap<String, EmptyCell> &r_empty_cells, int64_t p_max_bytes, Array &r_rows, PackedInt32Array *r_lines = nullptr) {
	const int64_t start = p_reader->get_byte_position();
	while (p_reader->get_byte_position() - start < p_max_bytes) {
		const Variant value = p_reader->read_record();
		if (value.get_type() == Variant::NIL) {
			break;
		}
		if (r_lines) {
			r_lines->push_back(p_reader->get_line());
		}
		const Dictionary record = value;
		bool complete = true;
		for (const KeyValue<Variant, Variant> &kv : record) {
			if (String(kv.value).is_empty()) {
				complete = false;
				break;
			}
		}
		if (complete) {
			r_rows.push_back(record); // The record of the reader belongs to nobody else.
			continue;
		}
		Dictionary row;
		for (const Variant &key : record.get_key_list()) {
			const String column = String(key);
			if (!String(record[key]).is_empty()) {
				row[key] = record[key];
				continue;
			}
			if (!r_empty_cells.has(column)) {
				EmptyCell cell;
				if (const Variant *empty = p_empty_values.getptr(column.to_snake_case())) {
					cell.value = *empty;
				} else if (p_type_layout.is_valid() && column.contains_char('.')) {
					cell.value = _inner_empty_value(p_request, p_type_layout, column);
					cell.in_object = true;
				}
				r_empty_cells.insert(column, cell);
			}
			const EmptyCell &empty_cell = r_empty_cells[column];
			if (empty_cell.value.get_type() != Variant::NIL && (!empty_cell.in_object || _has_object_text(record, column))) {
				row[key] = empty_cell.value.duplicate(); // A list in a Variant is shared: each record gets its own.
			}
		}
		r_rows.push_back(row);
	}
}

// Whether a row with these columns is a plain value already: no object inside and no name the flat tables reserve.
static bool _is_flat(const PackedStringArray &p_columns) {
	for (const String &name : p_columns) {
		if (name.contains_char('.') || name.contains_char('\\') || DataMapper::is_reserved_name(name)) {
			return false;
		}
	}
	return true;
}

// `r_flat`: the rows were read here and are plain values already.
static Ref<DataResult> _table_rows(const Request &p_request, const String &p_name, const Variant &p_table, const Ref<CSVOptions> &p_options, const Ref<DataLayout> &p_typing, const Ref<DataLayout> &p_type_layout, bool p_inner_table, Array &r_rows, PackedStringArray &r_warnings, bool &r_flat) {
	if (p_table.get_type() == Variant::ARRAY) {
		r_rows = p_table;
		return DataResult::create(Variant(), OK);
	}
	if (p_table.get_type() != Variant::STRING) {
		return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" is neither CSV text nor a list of records.", p_name));
	}
	const Ref<CSVReader> reader = CSVReader::open_text(p_table, p_options);
	HashMap<String, EmptyCell> empty_cells;
	if (p_inner_table || p_typing.is_null() || reader->refuse_similar_names()) {
		_read_rows(p_request, reader, _empty_cell_values(p_typing), p_type_layout, empty_cells, INT64_MAX, r_rows);
	}
	const Ref<DataResult> result = reader->get_result();
	r_flat = _is_flat(reader->get_column_names());
	r_warnings.append_array(result->get_warnings());
	if (!result->is_ok()) {
		return DataResult::create(Variant(), result->get_error(), vformat("Table \"%s\": %s", p_name, result->get_error_message()), result->get_error_line(), result->get_error_column());
	}
	return result;
}

static bool _has_column(const Array &p_rows, const String &p_column) {
	for (int i = 0; i < p_rows.size(); i++) {
		if (Dictionary(p_rows[i]).has(p_column)) {
			return true;
		}
	}
	return false;
}

// The plain values of the tables (name -> CSV text or rows). `p_layout` types the text cells of the main table.
static Ref<DataResult> _values_of(const Dictionary &p_tables, const Request &p_request, const Ref<CSVOptions> &p_options, const Ref<DataLayout> &p_layout, MainTable &r_main) {
	if (p_tables.is_empty()) {
		return _fail(ERR_INVALID_PARAMETER, "There is no table.");
	}
	String main_name;
	for (const Variant &key : p_tables.get_key_list()) {
		const String name = String(key);
		if (main_name.is_empty() || name.length() < main_name.length()) {
			main_name = name;
		}
	}
	for (const Variant &key : p_tables.get_key_list()) {
		if (String(key) != main_name && !String(key).begins_with(main_name + ".")) {
			return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" does not belong to \"%s\": inner tables are named \"%s.<variable>\".", String(key), main_name, main_name));
		}
	}
	const bool has_inner = p_tables.size() > 1;
	PackedStringArray warnings;
	Dictionary rows_by_table;
	bool flat = false;
	for (const Variant &key : p_tables.get_key_list()) {
		const String name = String(key);
		Ref<CSVOptions> table_options = p_options;
		if (name != main_name) {
			if (!p_options->has_header()) {
				return _fail(ERR_UNCONFIGURED, "A table with inner tables needs the header line (CSVOptions.header).");
			}
			table_options = p_options->duplicate();
			table_options->set_layout(Ref<DataLayout>());
		} else if (p_layout.is_valid() || (!p_options->has_header() && p_options->get_layout().is_null() && p_request.element_layout.is_valid())) {
			// The layout names the columns of a file without a header line.
			table_options = p_options->duplicate();
			table_options->set_layout(p_layout.is_valid() ? p_layout : p_request.element_layout);
		}
		// The layout that types the empty cells: the given one, else the one of the type (#810).
		Ref<DataLayout> typing;
		Ref<DataLayout> type_layout = p_request.element_layout;
		if (name == main_name) {
			typing = p_layout.is_valid() ? p_layout : (p_options->get_layout().is_valid() ? p_options->get_layout() : p_request.element_layout);
		} else if (p_tables[key].get_type() == Variant::STRING) {
			// An inner table holds the objects of a list: their class types its cells.
			typing = _object_layout(p_request, p_request.element_layout, DataMapper::split_column(name.substr(main_name.length() + 1)));
			type_layout = typing;
		}
		Array rows;
		const Ref<DataResult> result = _table_rows(p_request, name, p_tables[key], table_options, typing, type_layout, name != main_name, rows, warnings, flat);
		if (!result->is_ok()) {
			return result;
		}
		rows_by_table[name] = rows;
	}
	Array main_rows = rows_by_table[main_name];
	if (!has_inner && _has_column(main_rows, "index")) {
		// `index` links the rows to inner tables (`<name>.<variable>.csv`); text alone does not hold them.
		return _fail(ERR_FILE_NOT_FOUND, vformat("The table \"%s\" has an index column, but its inner tables are missing: read the file, or pass the tables.", main_name));
	}

	// The layout types the cells when the call names no type.
	if (p_request.shape == SHAPE_PLAIN && p_layout.is_valid()) {
		const Ref<DataResult> typed = p_layout->convert_values(main_rows);
		if (!typed->is_ok()) {
			return _fail(typed->get_error(), typed->get_error_message(), typed->get_error_variable());
		}
		warnings.append_array(typed->get_warnings());
		main_rows = typed->get_value();
		flat = false; // A converted cell can be an object.
		rows_by_table[main_name] = main_rows;
	}

	String key = p_options->get_key();
	const bool generated_key = p_request.shape == SHAPE_KEYED && key.is_empty();
	if (generated_key) {
		key = "key";
	}
	if (!key.is_empty()) {
		for (int i = 0; i < main_rows.size(); i++) {
			const Dictionary row = main_rows[i];
			const int line = i < r_main.lines.size() ? r_main.lines[i] : 0;
			if (!row.has(key)) {
				return DataResult::create(Variant(), generated_key ? ERR_INVALID_DATA : ERR_INVALID_PARAMETER, vformat("The file has no column \"%s\".", key), line, 0, key);
			}
			const String value = String(row[key]);
			if (r_main.keys.has(value)) {
				return DataResult::create(Variant(), ERR_DUPLICATE_SYMBOL, vformat("The key \"%s\" appears twice in the column \"%s\".", value, key), line, 0, key);
			}
			r_main.keys.insert(value);
		}
	}
	const bool is_plain = flat && !has_inner && key.is_empty();
	const Variant values = is_plain ? Variant(main_rows) : DataMapper::get_singleton()->tables_to_values(rows_by_table, main_name, key);
	if (values.get_type() == Variant::NIL) {
		return _fail(has_inner ? ERR_FILE_NOT_FOUND : ERR_INVALID_DATA, "The tables do not fit together (a missing inner table or a row without a parent).");
	}
	Variant result_value = values;
	switch (p_request.shape) {
		case SHAPE_KEYED: {
			if (generated_key) {
				const Dictionary keyed = values;
				for (const Variant &record_key : keyed.get_key_list()) {
					if (keyed[record_key].get_type() == Variant::DICTIONARY) {
						Dictionary record = keyed[record_key];
						record.erase("key");
					}
				}
			}
		} break;
		case SHAPE_ONE: {
			const Array list = values.get_type() == Variant::DICTIONARY ? Dictionary(values).values() : Array(values);
			if (list.size() != 1) {
				return _fail(ERR_INVALID_DATA, vformat("The CSV holds %d records, the type is one record: ask for an Array or a Dictionary.", list.size()));
			}
			result_value = list[0];
		} break;
		default: {
			if (values.get_type() == Variant::DICTIONARY) { // A key was set on a list: keep the order of the lines.
				result_value = Dictionary(values).values();
			}
		} break;
	}
	return DataResult::create(result_value, OK, String(), 0, 0, String(), warnings);
}

// Fills an object. When a value does not fit, the variables that were set already get their old values back.
static Ref<DataResult> _fill_object(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_mapping) {
	LocalVector<PropertyInfo> properties;
	LocalVector<Variant> old_values;
	if (const Object *object = p_target.get_validated_object()) {
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &property : properties) {
			old_values.push_back(object->get(property.name));
		}
	}
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_untyped_into(p_values, p_target, p_mapping);
	Object *object = result->is_ok() ? nullptr : p_target.get_validated_object();
	for (uint32_t idx = 0; object && idx < properties.size(); idx++) {
		if (!object->get(properties[idx].name).identity_compare(old_values[idx])) {
			object->set(properties[idx].name, old_values[idx]);
		}
	}
	return result;
}

// A mapper call on the values: the type is built, or the target is filled.
static Ref<DataResult> _apply(const Ref<DataResult> &p_values, const Request &p_request, const Ref<CSVOptions> &p_options) {
	if (!p_values->is_ok()) {
		return p_values;
	}
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DataResult> converted;
	if (p_request.shape == SHAPE_PLAIN) {
		converted = p_values;
	} else if (p_request.into) {
		const Variant values = DataMapper::unwrap_value_records(p_values->get_value(), p_request.type);
		converted = p_request.shape == SHAPE_ONE ? _fill_object(values, p_request.type, p_options->get_mapping()) : mapper->try_from_untyped_into(values, p_request.type, p_options->get_mapping());
		if (converted->is_ok()) {
			converted = DataResult::create(Variant(), OK, String(), 0, 0, String(), converted->get_warnings());
		}
	} else {
		converted = mapper->try_from_untyped(DataMapper::unwrap_value_records(p_values->get_value(), p_request.type), p_request.type, p_options->get_mapping());
	}
	if (!converted->is_ok()) {
		return DataResult::create(Variant(), converted->get_error(), converted->get_error_message(), converted->get_error_line(), converted->get_error_column(), converted->get_error_variable(), converted->get_warnings());
	}
	PackedStringArray warnings = p_values->get_warnings();
	warnings.append_array(converted->get_warnings());
	return DataResult::create(converted->get_value(), OK, String(), 0, 0, String(), warnings);
}

// The names of the inner tables the type asks for: `<base>.<variable>`. For `r_converted` see `_collect_inner()`.
static Vector<String> _get_inner_names(const String &p_base, const Request &p_request, const Ref<CSVOptions> &p_options, Vector<String> &r_converted) {
	Vector<String> names;
	if (p_request.converted) {
		r_converted.push_back(p_base);
	} else {
		_collect_inner(p_base, p_request.element_layout, p_options->get_mapping(), 0, names, r_converted);
	}
	return names;
}

static Ref<DataResult> _from_text(const String &p_text, const Variant &p_type, bool p_into, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, options, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	Vector<String> converted;
	if (!_get_inner_names("data", request, options, converted).is_empty()) {
		return _fail(ERR_INVALID_PARAMETER, "The type holds a list of objects inside a record (inner tables): use deserialize_tables_into() or a file call.");
	}
	Dictionary tables;
	tables["data"] = p_text;
	MainTable main;
	return _apply(_values_of(tables, request, options, request.shape == SHAPE_PLAIN ? options->get_layout() : Ref<DataLayout>(), main), request, options);
}

static String _get_inner_path(const String &p_path, const String &p_name) {
	const String directory = p_path.get_base_dir();
	return (directory.is_empty() ? String() : directory + "/") + p_name + "." + p_path.get_extension();
}

namespace {
// The rows of a CSV file and of the files of its inner tables, read in steps. The functions return null when all is well.
class TableFiles {
	String path;
	String base;
	Request request;
	Ref<CSVOptions> options;
	Ref<DataLayout> layout; // The one assigned to the options, else the layout file next to the data.
	Vector<String> converted; // Of a converter: the inner tables that are there, see `_collect_inner()`. Filled with `names`.
	Vector<String> names; // The inner tables.
	HashSet<String> found_names; // Those that were only found next to the file.
	int current = -1; // The inner table that is read now, -1: the main table.
	Dictionary tables;
	Array rows; // Of the current table.
	MainTable main;

	Ref<CSVReader> reader;
	String reader_path;
	HashMap<String, Variant> empty_values;
	Ref<DataLayout> type_layout; // Of the objects of the current table.
	HashMap<String, EmptyCell> empty_cells; // Of the current table.
	int64_t position = 0;

	Ref<DataResult> _get_reader_error() const {
		const Ref<DataResult> result = reader->get_result();
		if (result->is_ok()) {
			return Ref<DataResult>();
		}
		return DataResult::create(Variant(), result->get_error(), vformat("\"%s\": %s", reader_path, result->get_error_message()), result->get_error_line(), result->get_error_column());
	}

	Ref<DataResult> _open_reader(const String &p_path, const Ref<CSVOptions> &p_options, const Ref<DataLayout> &p_typing, const Ref<DataLayout> &p_type_layout) {
		reader_path = p_path;
		reader = CSVReader::open(p_path, p_options);
		if (current < 0 && p_typing.is_valid()) { // The base asks this of the main table only.
			reader->refuse_similar_names();
		}
		empty_values = _empty_cell_values(p_typing);
		type_layout = p_type_layout;
		empty_cells.clear();
		return _get_reader_error();
	}

	// `r_last`: the table is complete, its file is closed.
	Ref<DataResult> _read_table(int64_t p_max_bytes, bool &r_last) {
		_read_rows(request, reader, empty_values, type_layout, empty_cells, p_max_bytes, rows, current < 0 ? &main.lines : nullptr);
		r_last = reader->is_eof();
		position = reader->get_byte_position();
		if (r_last) {
			if (current < 0) {
				warnings.append_array(reader->get_result()->get_warnings());
			}
			reader->close();
		}
		return _get_reader_error();
	}

	Ref<DataResult> _open_inner_table() {
		const String inner_path = _get_inner_path(path, names[current]);
		if (!FileAccess::exists(inner_path)) {
			return _fail(ERR_FILE_NOT_FOUND, vformat("The inner table file \"%s\" is missing.", inner_path));
		}
		Ref<CSVOptions> inner_options = options->duplicate();
		inner_options->set_layout(Ref<DataLayout>());
		inner_options->set_header(true);
		const String &name = names[current];
		const Ref<DataLayout> object_layout = _object_layout(request, request.element_layout, DataMapper::split_column(name.substr(base.length() + 1)));
		return _open_reader(inner_path, inner_options, object_layout, object_layout);
	}

	// Without a type, or for the values of a converter, the inner tables are the files `<base>.<variable>.<ext>` next to the
	// data, when its rows carry an index.
	void _find_inner_tables() {
		const bool any = names.is_empty() && request.element_layout.is_null();
		if ((!any && converted.is_empty()) || !_has_column(rows, "index")) {
			return;
		}
		const String directory = path.get_base_dir();
		for (const String &file : DirAccess::get_files_at(directory.is_empty() ? String(".") : directory)) {
			if (file != path.get_file() && file.begins_with(base + ".") && file.get_extension() == path.get_extension() && !file.get_basename().ends_with("_data_layout") && !names.has(file.get_basename())) {
				bool wanted = any;
				for (const String &name : converted) {
					wanted = wanted || (file.get_basename() + ".").begins_with(name + ".");
				}
				if (!wanted) {
					continue;
				}
				names.push_back(file.get_basename());
				found_names.insert(file.get_basename());
			}
		}
		names.sort();
	}

	Ref<DataResult> _add_inner_table() {
		const String &name = names[current];
		if (found_names.has(name) && !_has_column(rows, "parent")) {
			return Ref<DataResult>(); // A file of the same name that is no inner table, such as `data.old.csv`.
		}
		if (request.shape == SHAPE_PLAIN && options->get_layout().is_null() && CSVLayoutFile::exists(reader_path)) {
			// The layout file of the inner table types its cells, as the one of the main table does.
			const Ref<DataResult> inner_layout = CSVLayoutFile::load(reader_path);
			if (!inner_layout->is_ok()) {
				return inner_layout;
			}
			const Ref<DataResult> typed = Ref<DataLayout>(inner_layout->get_value())->convert_values(rows);
			if (!typed->is_ok()) {
				return _fail(typed->get_error(), vformat("\"%s\": %s", reader_path, typed->get_error_message()), typed->get_error_variable());
			}
			warnings.append_array(typed->get_warnings());
			rows = typed->get_value();
		}
		tables[name] = rows;
		return Ref<DataResult>();
	}

public:
	PackedStringArray warnings;

	Ref<DataResult> open() {
		if (!FileAccess::exists(path)) {
			return _fail(ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", path));
		}
		if (layout.is_null() && CSVLayoutFile::exists(path) && (request.shape == SHAPE_PLAIN || !options->has_header())) {
			const Ref<DataResult> loaded = CSVLayoutFile::load(path);
			if (!loaded->is_ok()) {
				return loaded;
			}
			layout = loaded->get_value();
			warnings.append_array(loaded->get_warnings());
		}
		Ref<CSVOptions> main_options = options;
		if (options->get_layout() != layout) {
			main_options = options->duplicate();
			main_options->set_layout(layout);
		}
		return _open_reader(path, main_options, layout.is_valid() ? layout : request.element_layout, request.element_layout);
	}

	// Whether a part of the rows gives finished records: no inner tables, and the target takes more than one.
	bool can_split() const {
		return names.is_empty() && (request.shape == SHAPE_LIST || request.shape == SHAPE_KEYED) && !reader->get_column_names().has("index");
	}

	// The next rows of the main table; get_values() gives the records of these rows only.
	Ref<DataResult> read_part(int64_t p_max_bytes, bool &r_last) {
		rows = Array();
		main.lines.clear();
		tables[base] = rows;
		return _read_table(p_max_bytes, r_last);
	}

	// The next rows of any table. After the last ones get_values() gives all records.
	Ref<DataResult> read_all(int64_t p_max_bytes, bool &r_last) {
		bool table_read = false;
		Ref<DataResult> error = _read_table(p_max_bytes, table_read);
		if (error.is_valid() || !table_read) {
			return error;
		}
		if (current < 0) {
			tables[base] = rows;
			_find_inner_tables();
		} else {
			error = _add_inner_table();
			if (error.is_valid()) {
				return error;
			}
		}
		rows = Array();
		current++;
		r_last = current == names.size();
		return r_last ? Ref<DataResult>() : _open_inner_table();
	}

	Ref<DataResult> get_values() { return _values_of(tables, request, options, request.shape == SHAPE_PLAIN ? layout : Ref<DataLayout>(), main); }
	int get_line(int p_row) const { return p_row < main.lines.size() ? main.lines[p_row] : 0; }
	int64_t get_position() const { return position; } // In the file that was read last.
	int get_table_count() const { return tables.size(); }

	TableFiles(const String &p_path, const Request &p_request, const Ref<CSVOptions> &p_options) :
			path(p_path), base(p_path.get_file().get_basename()), request(p_request), options(p_options), layout(p_options->get_layout()), names(_get_inner_names(base, p_request, p_options, converted)) {}
};
} //namespace

static Ref<DataResult> _from_file(const String &p_path, const Variant &p_type, bool p_into, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, options, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	TableFiles files(p_path, request, options);
	Ref<DataResult> error = files.open();
	bool last = false;
	while (error.is_null() && !last) {
		error = files.read_all(INT64_MAX, last);
	}
	if (error.is_valid()) {
		return error;
	}
	Ref<DataResult> values = files.get_values();
	if (values->is_ok()) {
		PackedStringArray warnings = files.warnings;
		warnings.append_array(values->get_warnings());
		Variant value = values->get_value();
		if (request.shape == SHAPE_PLAIN && files.get_table_count() > 1 && value.get_type() == Variant::ARRAY && Array(value).size() == 1 && Array(value)[0].get_type() == Variant::DICTIONARY) {
			// One row with inner tables, read without a type, is a Dictionary with lists inside (`{ "weapons": [...], "gold": 30 }`).
			value = Array(value)[0];
		}
		values = DataResult::create(value, OK, String(), 0, 0, String(), warnings);
	}
	return _apply(values, request, options);
}

static Ref<DataResult> _from_tables(const Dictionary &p_tables, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_target, true, options, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	MainTable main;
	return _apply(_values_of(p_tables, request, options, Ref<DataLayout>(), main), request, options);
}

Variant CSVDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _from_text(p_text, p_type, false, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize", result));
		return Variant();
	}
	return result->get_value();
}

Variant CSVDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _from_file(p_path, p_type, false, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_from_file", result));
		return Variant();
	}
	return result->get_value();
}

Error CSVDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _from_text(p_text, p_target, true, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_into", result));
	}
	return result->get_error();
}

Error CSVDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _from_file(p_path, p_target, true, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_from_file_into", result));
	}
	return result->get_error();
}

Error CSVDeserializer::deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _from_tables(p_tables, p_target, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_tables_into", result));
	}
	return result->get_error();
}

Ref<DataResult> CSVDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<CSVOptions> &p_options) {
	return _from_text(p_text, p_type, false, p_options);
}

Ref<DataResult> CSVDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	return _from_text(p_text, p_target, true, p_options);
}

Ref<DataResult> CSVDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<CSVOptions> &p_options) {
	return _from_file(p_path, p_type, false, p_options);
}

Ref<DataResult> CSVDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	return _from_file(p_path, p_target, true, p_options);
}

Ref<DataResult> CSVDeserializer::try_deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	return _from_tables(p_tables, p_target, p_options);
}

// Whether a class inside the records has a converter of the game.
static bool _has_inner_converter(const Ref<DataLayout> &p_layout, HashSet<StringName> &r_seen) {
	if (p_layout.is_null()) {
		return false;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		const StringName name = column.is_valid() ? column->get_object_class() : StringName();
		if (r_seen.has(name) || !(ClassDB::class_exists(name) || ScriptServer::is_global_class(name))) {
			continue;
		}
		r_seen.insert(name);
		if (DataMapper::get_singleton()->has_converter(String(name)) || _has_inner_converter(DataLayout::create_from_class(String(name)), r_seen)) {
			return true;
		}
	}
	return false;
}

// A load in the background: the worker reads blocks of records, the main thread builds the objects. An entry of a block is
// `[line, record]`; for a Dictionary target the record is `{ key: record }`, for an object its plain values.
class CSVReadFormat : public DataFormat {
	Request request;
	Ref<CSVOptions> options;
	TableFiles files;
	bool opened = false;
	bool split = false;

	Variant element_type; // Of the target. Null: plain values.
	Variant type; // Of one entry.
	bool has_converter = false;
	LocalVector<ObjectID> uncounted; // Built objects without a reference count, freed when the target does not take them.
	HashMap<String, int> warning_counts;
	int object_line = 0;

	// The mapper counts the records of one call, here every record is its own call.
	void _count_warnings(const PackedStringArray &p_warnings) {
		for (const String &warning : p_warnings) {
			const int split_at = warning.rfind(" in ");
			const bool counted = split_at >= 0 && warning.ends_with(" records");
			warning_counts[counted ? warning.substr(0, split_at) : warning] += counted ? warning.substr(split_at + 4).get_slicec(' ', 0).to_int() : 0;
		}
	}

	Ref<DataResult> _fill_dictionary(const DataJob &p_job) const {
		Dictionary target = p_job.target;
		if (target.is_read_only()) {
			return _fail(ERR_INVALID_PARAMETER, "The target dictionary is read-only.");
		}
		Dictionary records;
		const Array built = p_job.built;
		for (const Variant &entry : built) {
			records.merge(entry, true);
		}
		return assign_dictionary(target, records) ? Ref<DataResult>() : _fail(ERR_INVALID_DATA, "A value does not fit the type of the target dictionary.");
	}

public:
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		if (!opened) {
			opened = true;
			const Ref<DataResult> error = files.open();
			if (error.is_valid()) {
				return error;
			}
			split = files.can_split();
		} else if (split) {
			r_block.byte_start = files.get_position();
		}
		const Ref<DataResult> error = split ? files.read_part(p_max_bytes, r_last) : files.read_all(p_max_bytes, r_last);
		if (error.is_valid() || (!split && !r_last)) {
			return error; // Or an empty block: the records need the rows of all tables.
		}
		r_block.byte_end = split ? files.get_position() : p_job.byte_size;
		r_block.first_line = files.get_line(0);

		const Ref<DataResult> values = files.get_values();
		if (!values->is_ok()) {
			return values;
		}
		if (request.shape == SHAPE_KEYED) {
			const Dictionary records = values->get_value();
			for (const Variant &key : records.get_key_list()) {
				r_block.records.push_back(Array{ files.get_line(r_block.records.size()), Dictionary{ { key, records[key] } } });
			}
		} else if (request.shape == SHAPE_LIST) {
			const Array records = DataMapper::unwrap_value_records(values->get_value(), request.type);
			for (int i = 0; i < records.size(); i++) {
				r_block.records.push_back(Array{ files.get_line(i), records[i] });
			}
		} else {
			r_block.records.push_back(Array{ files.get_line(0), values->get_value() });
		}
		return r_last ? DataResult::create(Variant(), OK, String(), 0, 0, String(), files.warnings) : Ref<DataResult>();
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		const Array entry = p_block.records[p_record];
		if (type.get_type() == Variant::NIL) {
			object_line = request.shape == SHAPE_ONE ? int(entry[0]) : 0;
			r_object = entry[1];
			return Ref<DataResult>();
		}
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_untyped(entry[1], type, options->get_mapping());
		if (!result->is_ok()) {
			return DataResult::create(Variant(), result->get_error(), result->get_error_message(), entry[0], 0, result->get_error_variable());
		}
		_count_warnings(result->get_warnings());
		r_object = result->get_value();
		if (!has_converter) { // A converter may return an object that belongs to the game.
			const Variant value = request.shape == SHAPE_KEYED ? Dictionary(r_object).get_value_at_index(0) : r_object;
			const Object *object = value.get_validated_object();
			if (object && !object->is_ref_counted()) {
				uncounted.push_back(object->get_instance_id());
			}
		}
		return Ref<DataResult>();
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		Ref<DataResult> result;
		if (request.shape == SHAPE_KEYED) {
			result = _fill_dictionary(p_job);
		} else if (request.shape == SHAPE_LIST) {
			result = DataFormat::fill_target(p_job);
		} else {
			const Array built = p_job.built;
			result = _fill_object(built[0], p_job.target, options->get_mapping());
		}
		if (result.is_valid() && !result->is_ok()) {
			return DataResult::create(Variant(), result->get_error(), result->get_error_message(), object_line, 0, result->get_error_variable());
		}
		uncounted.clear();
		PackedStringArray warnings;
		if (result.is_valid()) {
			warnings = result->get_warnings();
		}
		for (const KeyValue<String, int> &kv : warning_counts) {
			warnings.push_back(kv.value > 0 ? kv.key + vformat(" in %d records", kv.value) : kv.key);
		}
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
	}

	// Nodes and classes with a converter are built on the main thread.
	bool can_build_on_worker() const {
		const Ref<Script> script = element_type;
		const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(element_type.get_type() == Variant::STRING ? String(element_type) : String());
		HashSet<StringName> seen;
		return !has_converter && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node"))) && !_has_inner_converter(request.element_layout, seen);
	}

	CSVReadFormat(const String &p_path, const Request &p_request, const Ref<CSVOptions> &p_options) :
			request(p_request), options(p_options), files(p_path, p_request, p_options) {
		if (request.shape == SHAPE_LIST) {
			element_type = _get_element_type(Array(request.type).get_element_type());
			type = element_type;
		} else if (request.shape == SHAPE_KEYED) {
			const Dictionary prototype = request.type;
			element_type = _get_element_type(prototype.get_value_type());
			type = prototype.is_typed() ? request.type : Variant();
		}
		has_converter = DataMapper::get_singleton()->has_converter(element_type);
	}

	virtual ~CSVReadFormat() {
		for (const ObjectID &id : uncounted) {
			if (Object *object = ObjectDB::get_instance(id)) {
				memdelete(object);
			}
		}
	}
};

Ref<LoadRequest> CSVDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = (p_options.is_valid() ? p_options : CSVOptions::get_default())->duplicate_for_request();
	Request request;
	String message;
	if (p_target.get_type() == Variant::ARRAY || p_target.get_type() == Variant::DICTIONARY || p_target.get_validated_object()) { // Else the request fails.
		_make_request(p_target, true, options, request, message);
	}
	// The worker gets the type of the target, not the target.
	if (request.shape == SHAPE_LIST) {
		Array prototype;
		prototype.set_typed(Array(p_target).get_element_type());
		request.type = prototype;
	} else if (request.shape == SHAPE_KEYED) {
		const Dictionary target = p_target;
		Dictionary prototype;
		prototype.set_typed(target.get_key_type(), target.get_value_type());
		request.type = prototype;
	} else {
		request.type = Variant();
	}
	_collect_layouts(request.element_layout, request);
	Vector<String> paths = { p_path };
	Vector<String> converted;
	Vector<String> names = _get_inner_names(p_path.get_file().get_basename(), request, options, converted);
	names.append_array(converted);
	for (const String &name : names) {
		paths.push_back(_get_inner_path(p_path, name));
	}
	CSVReadFormat *format = memnew(CSVReadFormat(p_path, request, options));
	return DataRequests::start_read(format, paths, p_target, options, Ref<DataLayout>(), options->is_build_on_worker() && format->can_build_on_worker());
}

void CSVDeserializer::_bind_methods() {
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("deserialize", "text", "type", "options"), &CSVDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &CSVDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &CSVDeserializer::deserialize_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &CSVDeserializer::deserialize_from_file_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("deserialize_tables_into", "tables", "target", "options"), &CSVDeserializer::deserialize_tables_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &CSVDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &CSVDeserializer::try_deserialize_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &CSVDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &CSVDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("try_deserialize_tables_into", "tables", "target", "options"), &CSVDeserializer::try_deserialize_tables_into, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &CSVDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<CSVOptions>()));
}
