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
#include "csv_request.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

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
	return OK;
}

// A table that holds a list of objects inside a record: its name `<variable>` and the layout of the objects.
static void _collect_inner(const String &p_prefix, const Ref<DataLayout> &p_layout, const Ref<DataMapperOptions> &p_mapping, int p_depth, Vector<String> &r_names) {
	if (p_layout.is_null() || p_depth > 8) {
		return;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null() || column->get_value_type() != Variant::ARRAY || column->get_object_class() == StringName()) {
			continue;
		}
		const String name = p_prefix + "." + String(column->get_name());
		r_names.push_back(name);
		_collect_inner(name, DataLayout::create_from_class(String(column->get_object_class()), p_mapping), p_mapping, p_depth + 1, r_names);
	}
}

// The empty value of a column the layout types as a text, a list or a date: CSV writes that value as an empty cell (#814).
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

// The layout of the class of the objects below `p_path` (the variables from the record of `p_layout` down to them).
// Null when a variable on the way holds no object of a known class, or one of a class with a converter: it alone reads the values.
static Ref<DataLayout> _object_layout(const Ref<DataLayout> &p_layout, const Vector<String> &p_path) {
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
				const bool holds_object = column->get_value_type() == Variant::OBJECT || column->get_value_type() == Variant::ARRAY;
				if (holds_object && column->get_kind() != DataLayoutColumn::KIND_NODE_PATH) {
					object_class = column->get_object_class();
				}
				break;
			}
		}
		if (object_class == StringName() || !(ClassDB::class_exists(object_class) || ScriptServer::is_global_class(object_class))) {
			return Ref<DataLayout>();
		}
		if (DataMapper::get_singleton()->has_converter(object_class)) {
			return Ref<DataLayout>();
		}
		layout = DataLayout::create_from_class(String(object_class));
	}
	return layout;
}

// The empty value of a column of an object inside (`reward.at`), by the class of the object; null when it has none.
static Variant _inner_empty_value(const Ref<DataLayout> &p_layout, const String &p_column) {
	Vector<String> path = DataMapper::split_column(p_column);
	const String variable = path[path.size() - 1].to_snake_case();
	path.resize(path.size() - 1);
	const HashMap<String, Variant> values = _empty_cell_values(_object_layout(p_layout, path));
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

// All records of a reader as rows. An empty cell of a text, list or date column of `p_layout` reads as the empty value, also
// in an object inside, unless all cells of that object are empty (the object is null); any other empty cell is left out (the
// variable keeps its class default). `p_type_layout`: the class of the rows, null without a type; it alone types the objects
// inside, because without a type their filled cells stay text.
static Ref<DataResult> _read_rows(const Ref<CSVReader> &p_reader, const Ref<DataLayout> &p_layout, const Ref<DataLayout> &p_type_layout, Array &r_rows, bool p_inner_table = false) {
	if (!p_inner_table && p_layout.is_valid() && !p_reader->refuse_similar_names()) {
		return p_reader->get_result();
	}
	const HashMap<String, Variant> empty_values = _empty_cell_values(p_layout);
	HashMap<String, EmptyCell> empty_cells; // By column, filled at its first empty cell.
	while (true) {
		const Array batch = p_reader->read_records(1024);
		if (batch.is_empty()) {
			break;
		}
		for (int i = 0; i < batch.size(); i++) {
			const Dictionary record = batch[i];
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
				if (!empty_cells.has(column)) {
					EmptyCell cell;
					if (const Variant *empty = empty_values.getptr(column.to_snake_case())) {
						cell.value = *empty;
					} else if (p_type_layout.is_valid() && column.contains_char('.')) {
						cell.value = _inner_empty_value(p_type_layout, column);
						cell.in_object = true;
					}
					empty_cells.insert(column, cell);
				}
				const EmptyCell &empty_cell = empty_cells[column];
				if (empty_cell.value.get_type() != Variant::NIL && (!empty_cell.in_object || _has_object_text(record, column))) {
					row[key] = empty_cell.value.duplicate(); // A list in a Variant is shared: each record gets its own.
				}
			}
			r_rows.push_back(row);
		}
	}
	return p_reader->get_result();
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
static Ref<DataResult> _table_rows(const String &p_name, const Variant &p_table, const Ref<CSVOptions> &p_options, const Ref<DataLayout> &p_typing, const Ref<DataLayout> &p_type_layout, bool p_inner_table, Array &r_rows, PackedStringArray &r_warnings, bool &r_flat) {
	if (p_table.get_type() == Variant::ARRAY) {
		r_rows = p_table;
		return DataResult::create(Variant(), OK);
	}
	if (p_table.get_type() != Variant::STRING) {
		return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" is neither CSV text nor a list of records.", p_name));
	}
	const Ref<CSVReader> reader = CSVReader::open_text(p_table, p_options);
	const Ref<DataResult> result = _read_rows(reader, p_typing, p_type_layout, r_rows, p_inner_table);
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
static Ref<DataResult> _values_of(const Dictionary &p_tables, const Request &p_request, const Ref<CSVOptions> &p_options, const Ref<DataLayout> &p_layout) {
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
		// The layout that types the empty cells: the given one, else the one of the type (#814).
		Ref<DataLayout> typing;
		Ref<DataLayout> type_layout = p_request.element_layout;
		if (name == main_name) {
			typing = p_layout.is_valid() ? p_layout : (p_options->get_layout().is_valid() ? p_options->get_layout() : p_request.element_layout);
		} else if (p_tables[key].get_type() == Variant::STRING) {
			// An inner table holds the objects of a list: their class types its cells.
			typing = _object_layout(p_request.element_layout, DataMapper::split_column(name.substr(main_name.length() + 1)));
			type_layout = typing;
		}
		Array rows;
		const Ref<DataResult> result = _table_rows(name, p_tables[key], table_options, typing, type_layout, name != main_name, rows, warnings, flat);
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
		HashSet<String> seen;
		for (int i = 0; i < main_rows.size(); i++) {
			const Dictionary row = main_rows[i];
			if (!row.has(key)) {
				return _fail(generated_key ? ERR_INVALID_DATA : ERR_INVALID_PARAMETER, vformat("The file has no column \"%s\".", key), key);
			}
			const String value = String(row[key]);
			if (seen.has(value)) {
				return _fail(ERR_DUPLICATE_SYMBOL, vformat("The key \"%s\" appears twice in the column \"%s\".", value, key), key);
			}
			seen.insert(value);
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
		converted = mapper->try_from_values_into(DataMapper::unwrap_value_records(p_values->get_value(), p_request.type), p_request.type, p_options->get_mapping());
		if (converted->is_ok()) {
			converted = DataResult::create(Variant(), OK, String(), 0, 0, String(), converted->get_warnings());
		}
	} else {
		converted = mapper->try_from_values(DataMapper::unwrap_value_records(p_values->get_value(), p_request.type), p_request.type, p_options->get_mapping());
	}
	if (!converted->is_ok()) {
		return DataResult::create(Variant(), converted->get_error(), converted->get_error_message(), converted->get_error_line(), converted->get_error_column(), converted->get_error_variable(), converted->get_warnings());
	}
	PackedStringArray warnings = p_values->get_warnings();
	warnings.append_array(converted->get_warnings());
	return DataResult::create(converted->get_value(), OK, String(), 0, 0, String(), warnings);
}

static bool _needs_inner_tables(const Request &p_request, const Ref<CSVOptions> &p_options) {
	Vector<String> names;
	_collect_inner("data", p_request.element_layout, p_options->get_mapping(), 0, names);
	return !names.is_empty();
}

static Ref<DataResult> _from_text(const String &p_text, const Variant &p_type, bool p_into, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, options, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	if (_needs_inner_tables(request, options)) {
		return _fail(ERR_INVALID_PARAMETER, "The type holds a list of objects inside a record (inner tables): use deserialize_tables_into() or a file call.");
	}
	Dictionary tables;
	tables["data"] = p_text;
	return _apply(_values_of(tables, request, options, request.shape == SHAPE_PLAIN ? options->get_layout() : Ref<DataLayout>()), request, options);
}

static Ref<DataResult> _from_file(const String &p_path, const Variant &p_type, bool p_into, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, options, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	if (!FileAccess::exists(p_path)) {
		return _fail(ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", p_path));
	}
	// The layout: the one assigned to the options, else the layout file next to the data.
	Ref<DataLayout> layout = options->get_layout();
	PackedStringArray warnings;
	if (layout.is_null() && CSVLayoutFile::exists(p_path) && (request.shape == SHAPE_PLAIN || !options->has_header())) {
		const Ref<DataResult> loaded = CSVLayoutFile::load(p_path);
		if (!loaded->is_ok()) {
			return loaded;
		}
		layout = loaded->get_value();
		warnings.append_array(loaded->get_warnings());
	}
	const String base = p_path.get_file().get_basename();
	const String directory = p_path.get_base_dir();
	const String extension = p_path.get_extension();
	Vector<String> names;
	_collect_inner(base, request.element_layout, options->get_mapping(), 0, names);

	// The main file streams through a reader; inner tables are read whole.
	Dictionary tables;
	Ref<CSVOptions> main_options = options;
	if (options->get_layout() != layout) {
		main_options = options->duplicate();
		main_options->set_layout(layout);
	}
	const Ref<CSVReader> reader = CSVReader::open(p_path, main_options);
	Array main_rows;
	const Ref<DataResult> read = _read_rows(reader, layout.is_valid() ? layout : request.element_layout, request.element_layout, main_rows);
	if (!read->is_ok()) {
		return DataResult::create(Variant(), read->get_error(), vformat("\"%s\": %s", p_path, read->get_error_message()), read->get_error_line(), read->get_error_column());
	}
	tables[base] = main_rows;
	// Without a type the inner tables are the files `<base>.<variable>.<ext>` next to the data, when its rows carry an index.
	HashSet<String> found_names;
	if (names.is_empty() && request.element_layout.is_null() && _has_column(main_rows, "index")) {
		for (const String &file : DirAccess::get_files_at(directory.is_empty() ? String(".") : directory)) {
			if (file != p_path.get_file() && file.begins_with(base + ".") && file.get_extension() == extension && !file.get_basename().ends_with("_data_layout")) {
				names.push_back(file.get_basename());
				found_names.insert(file.get_basename());
			}
		}
		names.sort();
	}
	for (const String &name : names) {
		const String inner_path = (directory.is_empty() ? String() : directory + "/") + name + "." + extension;
		if (!FileAccess::exists(inner_path)) {
			return _fail(ERR_FILE_NOT_FOUND, vformat("The inner table file \"%s\" is missing.", inner_path));
		}
		Ref<CSVOptions> inner_options = options->duplicate();
		inner_options->set_layout(Ref<DataLayout>());
		inner_options->set_header(true);
		const Ref<CSVReader> inner_reader = CSVReader::open(inner_path, inner_options);
		Array inner_rows;
		const Ref<DataLayout> object_layout = _object_layout(request.element_layout, DataMapper::split_column(name.substr(base.length() + 1)));
		const Ref<DataResult> inner_read = _read_rows(inner_reader, object_layout, object_layout, inner_rows, true);
		if (!inner_read->is_ok()) {
			return DataResult::create(Variant(), inner_read->get_error(), vformat("\"%s\": %s", inner_path, inner_read->get_error_message()), inner_read->get_error_line(), inner_read->get_error_column());
		}
		if (found_names.has(name) && !_has_column(inner_rows, "parent")) {
			continue; // A file of the same name that is no inner table, such as `data.old.csv`.
		}
		if (request.shape == SHAPE_PLAIN && options->get_layout().is_null() && CSVLayoutFile::exists(inner_path)) {
			// The layout file of the inner table types its cells, as the one of the main table does.
			const Ref<DataResult> inner_layout = CSVLayoutFile::load(inner_path);
			if (!inner_layout->is_ok()) {
				return inner_layout;
			}
			const Ref<DataResult> typed = Ref<DataLayout>(inner_layout->get_value())->convert_values(inner_rows);
			if (!typed->is_ok()) {
				return _fail(typed->get_error(), vformat("\"%s\": %s", inner_path, typed->get_error_message()), typed->get_error_variable());
			}
			warnings.append_array(typed->get_warnings());
			inner_rows = typed->get_value();
		}
		tables[name] = inner_rows;
	}
	Ref<DataResult> values = _values_of(tables, request, options, request.shape == SHAPE_PLAIN ? layout : Ref<DataLayout>());
	if (values->is_ok()) {
		warnings.append_array(read->get_warnings());
		warnings.append_array(values->get_warnings());
		Variant value = values->get_value();
		if (request.shape == SHAPE_PLAIN && tables.size() > 1 && value.get_type() == Variant::ARRAY && Array(value).size() == 1 && Array(value)[0].get_type() == Variant::DICTIONARY) {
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
	return _apply(_values_of(p_tables, request, options, Ref<DataLayout>()), request, options);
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

namespace {
// The file is read and parsed on the worker; objects are built on the main thread unless `build_on_worker` is set and the
// target is no Node.
class DeserializeWork : public CSVRequestWork {
	String path;
	Variant target;
	Ref<CSVOptions> options;

public:
	virtual bool run_worker() override {
		result = _from_file(path, target, true, options);
		return false;
	}
	DeserializeWork(const String &p_path, const Variant &p_target, const Ref<CSVOptions> &p_options) :
			path(p_path), target(p_target), options(p_options) {}
};
} //namespace

Ref<LoadRequest> CSVDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = (p_options.is_valid() ? p_options : CSVOptions::get_default())->duplicate_for_request();
	// A Node, or a script object, is filled on the main thread; a typed Array or Dictionary may be filled on the worker.
	const bool worker = options->is_build_on_worker() && (p_target.get_type() == Variant::ARRAY || p_target.get_type() == Variant::DICTIONARY);
	return CSVRequest::start(p_path, memnew(DeserializeWork(p_path, p_target, options)), worker);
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
