/**************************************************************************/
/*  sqlite_serializer.cpp                                                 */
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

#include "sqlite_serializer.h"

#include "sqlite_column.h"

#include "core/crypto/crypto_core.h"
#include "core/io/data_layout_column.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_set.h"

#include <sqlite3.h>

// The key of a Dictionary of records without `options.key` is the generated column `key` (#828). The rows carry it under
// this name first, so a variable named `key` still collides.
static const char *const GENERATED_KEY = "__key";

namespace {
struct TableColumn {
	String name;
	String declared;
	bool key = false;
};

struct TablePlan {
	String name;
	LocalVector<TableColumn> columns;
	Array rows;
};

// Everything a write needs from the objects, built on the main thread; the SQL part may run on a worker.
struct WritePlan {
	String main;
	bool user_key = false; // `options.key` names the key: an existing table must have it as its primary key.
	LocalVector<TablePlan> tables;
	PackedStringArray warnings;
	// The insert position; a request writes block by block.
	uint32_t next_table = 0;
	int next_row = 0;
	sqlite3_stmt *stmt = nullptr;
	bool nan = false;
};

enum ReadShape {
	READ_PLAIN,
	READ_LIST,
	READ_KEYED,
	READ_ONE,
};

// What a read asks for, decided on the main thread.
struct ReadSpec {
	ReadShape shape = READ_PLAIN;
	bool into = false;
	Variant type; // The type or the target.
	bool all_inner = true; // No type: every `<table>.*` table.
	PackedStringArray inner; // With a type: the inner tables of the type.
};

struct ReadTables {
	Dictionary tables; // name -> Array of rows
	String key;
	bool generated_key = false;
	PackedStringArray warnings;
	// The read position; a request reads block by block.
	LocalVector<String> names; // Database names, the main table first.
	LocalVector<String> entries; // The names in `tables`: `<table>.<variable>` after the argument.
	LocalVector<bool> without_rowid;
	uint32_t next_table = 0;
	sqlite3_stmt *stmt = nullptr;
	HashSet<String> bools;
	Array rows;
	int64_t row_total = 0; // The rows of every table at the start (#861: the ratio of a request).
};
} //namespace

static Ref<DataResult> _fail(Error p_error, const String &p_message, const String &p_variable = String(), const PackedStringArray &p_warnings = PackedStringArray()) {
	return DataResult::create(Variant(), p_error, p_message, 0, 0, p_variable, p_warnings);
}

static Ref<DataResult> _failure_of(const Ref<DataResult> &p_result, const PackedStringArray &p_warnings = PackedStringArray()) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line(), p_result->get_error_column(), p_result->get_error_variable(), warnings);
}

static Variant _value_or_print(const Ref<DataResult> &p_result, const char *p_call) {
	if (!p_result->is_ok()) {
		ERR_PRINT(vformat("%s(): %s", p_call, p_result->get_error_message()));
		return Variant();
	}
	return p_result->get_value();
}

static String _quote(const String &p_name) {
	return "\"" + p_name.replace("\"", "\"\"") + "\"";
}

// ---- The connection (raw handle: a request uses it on a worker while the public calls are busy) ----

static Error _exec(sqlite3 *p_db, const String &p_sql, String &r_message) {
	char *error = nullptr;
	const int result = sqlite3_exec(p_db, p_sql.utf8().get_data(), nullptr, nullptr, &error);
	if (result != SQLITE_OK) {
		r_message = error != nullptr ? String::utf8(error) : String::utf8(sqlite3_errstr(result));
		sqlite3_free(error);
		return SQLiteDatabase::sqlite_result_to_error(result);
	}
	return OK;
}

static Error _query(sqlite3 *p_db, const String &p_sql, const Variant &p_params, Array &r_rows, String &r_message) {
	const CharString sql = p_sql.utf8();
	sqlite3_stmt *stmt = nullptr;
	int result = sqlite3_prepare_v2(p_db, sql.get_data(), sql.length(), &stmt, nullptr);
	if (result != SQLITE_OK) {
		r_message = String::utf8(sqlite3_errmsg(p_db));
		return SQLiteDatabase::sqlite_result_to_error(result);
	}
	const Error bind_error = SQLiteDatabase::bind_parameters(stmt, p_params, r_message);
	if (bind_error != OK) {
		sqlite3_finalize(stmt);
		return bind_error;
	}
	const int count = sqlite3_column_count(stmt);
	while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
		Dictionary row;
		for (int i = 0; i < count; i++) {
			row[String::utf8(sqlite3_column_name(stmt, i))] = SQLiteDatabase::column_to_variant(stmt, i);
		}
		r_rows.push_back(row);
	}
	sqlite3_finalize(stmt);
	if (result != SQLITE_DONE) {
		r_message = String::utf8(sqlite3_errmsg(p_db));
		return SQLiteDatabase::sqlite_result_to_error(result);
	}
	return OK;
}

// The user tables of the main schema: name -> true for a WITHOUT ROWID table.
static Error _table_list(sqlite3 *p_db, HashMap<String, bool> &r_tables, String &r_message) {
	Array rows;
	const Error err = _query(p_db, "SELECT name, wr FROM pragma_table_list WHERE schema = 'main' AND type = 'table' AND name NOT LIKE 'sqlite\\_%' ESCAPE '\\';", Variant(), rows, r_message);
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		r_tables[String(row["name"])] = int64_t(row["wr"]) != 0;
	}
	return err;
}

static Error _table_info(sqlite3 *p_db, const String &p_table, Array &r_columns, String &r_message) {
	return _query(p_db, "SELECT name, type, \"notnull\", dflt_value, pk FROM pragma_table_info(?) ORDER BY cid;", varray(p_table), r_columns, r_message);
}

static bool _find_table(const HashMap<String, bool> &p_tables, const String &p_name, String &r_name) {
	for (const KeyValue<String, bool> &entry : p_tables) {
		if (entry.key.nocasecmp_to(p_name) == 0) {
			r_name = entry.key;
			return true;
		}
	}
	return false;
}

// The arguments every call checks first (#861).
static Ref<DataResult> _check_arguments(const Ref<SQLiteDatabase> &p_db, const String &p_table, bool p_write) {
	if (p_db.is_null() || !p_db->is_open()) {
		return _fail(ERR_UNCONFIGURED, "The database is not open.");
	}
	if (p_db->is_held()) {
		p_db->set_error(ERR_BUSY, "A data request holds the database.");
		return _fail(ERR_BUSY, "A data request holds the database until it has finished, failed or was canceled.");
	}
	if (p_table.is_empty() || p_table.contains_char('.') || p_table.to_lower().begins_with("sqlite_")) {
		return _fail(ERR_INVALID_PARAMETER, vformat("\"%s\" is no table name: it is empty, holds a \".\" or starts with \"sqlite_\".", p_table));
	}
	if (p_write && (p_db->get_open_mode() == SQLiteDatabase::OPEN_MODE_READ_ONLY || sqlite3_db_readonly(p_db->get_handle(), "main") == 1)) {
		return _fail(pick_specific_error(ERR_READ_ONLY, ERR_FILE_CANT_WRITE), "The database is read-only.");
	}
	return Ref<DataResult>();
}

// ---- Declared types ----

String SQLiteSerializer::get_declared_type(Variant::Type p_type, DataLayoutColumn::ColumnKind p_kind, bool p_part, const DataMapper::Settings &p_settings) {
	switch (p_kind) {
		case DataLayoutColumn::KIND_ENUM:
		case DataLayoutColumn::KIND_FLAGS:
			return String(p_settings.enum_form == DataMapperOptions::ENUM_FORM_NUMBER ? "INTEGER " : "TEXT ") + (p_kind == DataLayoutColumn::KIND_ENUM ? "enum" : "flags");
		case DataLayoutColumn::KIND_RESOURCE_PATH:
			return "TEXT resource_path";
		case DataLayoutColumn::KIND_NODE_PATH:
			return "TEXT node_path";
		default:
			break;
	}
	const String word = SQLiteDatabase::get_type_word(p_type);
	if (p_part) {
		return String(DataMapper::has_integer_parts(p_type) ? "INTEGER " : "REAL ") + word;
	}
	switch (p_type) {
		case Variant::NIL:
			return String();
		case Variant::INT:
			return "INTEGER";
		case Variant::FLOAT:
			return "REAL";
		case Variant::STRING:
			return "TEXT";
		case Variant::PACKED_BYTE_ARRAY:
			return "BLOB";
		case Variant::BOOL:
			return "INTEGER bool";
		default:
			break;
	}
	// Text forms (#826). `TEXT packed_int32_array` would get INTEGER affinity ("INT"): such a list is `TEXT array` (#861 Q3).
	const String declared = "TEXT " + word;
	return SQLiteColumn::get_affinity_for_type(declared) == SQLiteColumn::AFFINITY_TEXT ? declared : String("TEXT array");
}

static Ref<DataLayoutColumn> _find_column(const Ref<DataLayout> &p_layout, const String &p_name) {
	if (p_layout.is_null()) {
		return Ref<DataLayoutColumn>();
	}
	const String wanted = p_name.to_snake_case();
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_valid() && String(column->get_name()).to_snake_case() == wanted) {
			return column;
		}
	}
	return Ref<DataLayoutColumn>();
}

// The layout of the records of a table: the main layout, or the class of the list `<main>.<path>` inside it.
static Ref<DataLayout> _layout_of_table(const Ref<DataLayout> &p_main_layout, const String &p_main, const String &p_table, const Ref<DataMapperOptions> &p_mapping) {
	if (p_table == p_main) {
		return p_main_layout;
	}
	Ref<DataLayout> layout = p_main_layout;
	const Vector<String> path = DataMapper::split_column(p_table.substr(p_main.length() + 1));
	for (int i = 0; i < path.size() && layout.is_valid(); i++) {
		const Ref<DataLayoutColumn> column = _find_column(layout, path[i]);
		if (column.is_null() || column->get_object_class() == StringName()) {
			return Ref<DataLayout>();
		}
		layout = DataLayout::create_from_class(String(column->get_object_class()), p_mapping);
	}
	return layout;
}

// The declared type by the first value of a column the layout does not know (records of a Dictionary, generated columns).
static String _declared_by_values(const Array &p_rows, const String &p_column) {
	for (int i = 0; i < p_rows.size(); i++) {
		const Variant value = Dictionary(p_rows[i]).get(p_column, Variant());
		switch (value.get_type()) {
			case Variant::NIL:
				continue;
			case Variant::INT:
				return "INTEGER";
			case Variant::FLOAT:
				return "REAL";
			case Variant::BOOL:
				return "INTEGER bool";
			default:
				return "TEXT";
		}
	}
	return String();
}

static String _declared_of_column(const Ref<DataLayout> &p_layout, const String &p_column, const Array &p_rows, const DataMapper::Settings &p_settings, const Ref<DataMapperOptions> &p_mapping) {
	const Vector<String> segments = DataMapper::split_column(p_column);
	Ref<DataLayout> layout = p_layout;
	for (int i = 0; i < segments.size(); i++) {
		const Ref<DataLayoutColumn> column = _find_column(layout, segments[i]);
		if (column.is_null()) {
			break;
		}
		const Variant::Type type = column->get_value_type();
		const bool last = i == segments.size() - 1;
		if (last) {
			return SQLiteSerializer::get_declared_type(type, column->get_effective_kind(), false, p_settings);
		}
		if (DataMapper::has_parts(type) || type == Variant::COLOR) {
			return SQLiteSerializer::get_declared_type(type, DataLayoutColumn::KIND_NONE, true, p_settings);
		}
		if (type != Variant::OBJECT || column->get_object_class() == StringName()) {
			break;
		}
		layout = DataLayout::create_from_class(String(column->get_object_class()), p_mapping);
	}
	return _declared_by_values(p_rows, p_column);
}

// ---- Writing ----

// The names of one record, flattened as the tables do (`reward.gold`), against the names the flat tables reserve.
static bool _find_reserved(const Variant &p_record, const String &p_prefix, String &r_variable) {
	if (p_record.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary record = p_record;
	for (const Variant &key : record.get_key_list()) {
		const String name = String(key);
		if (DataMapper::is_reserved_name(name)) {
			r_variable = p_prefix + name;
			return true;
		}
		const Variant &value = record[key];
		if (_find_reserved(value, p_prefix + name + ".", r_variable)) {
			return true;
		}
		if (value.get_type() == Variant::ARRAY) {
			const Array list = value;
			for (int i = 0; i < list.size(); i++) {
				if (_find_reserved(list[i], p_prefix + name + "[" + itos(i) + "].", r_variable)) {
					return true;
				}
			}
		}
	}
	return false;
}

// The class of the records of a value: a script, a class name, or null for plain records.
static Variant _record_class(const Variant &p_value) {
	Object *sample = nullptr;
	if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		if (array.is_typed() && array.get_typed_builtin() == Variant::OBJECT) {
			const Variant script = array.get_typed_script();
			if (script.get_type() == Variant::OBJECT && script.get_validated_object() != nullptr) {
				return script;
			}
			return String(array.get_typed_class_name());
		}
		if (!array.is_empty()) {
			sample = array[0].get_validated_object();
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		if (dictionary.get_typed_value_builtin() == Variant::OBJECT) {
			const Variant script = dictionary.get_typed_value_script();
			if (script.get_type() == Variant::OBJECT && script.get_validated_object() != nullptr) {
				return script;
			}
			return String(dictionary.get_typed_value_class_name());
		}
		if (!dictionary.is_empty()) {
			sample = dictionary.values()[0].get_validated_object();
		}
	} else if (p_value.get_type() == Variant::OBJECT) {
		sample = p_value.get_validated_object();
	}
	if (sample == nullptr) {
		return Variant();
	}
	const Ref<Script> script = sample->get_script();
	return script.is_valid() ? Variant(script) : Variant(String(sample->get_class_name()));
}

static void _rename_generated_key(Array &r_rows) {
	for (int i = 0; i < r_rows.size(); i++) {
		const Dictionary row = r_rows[i];
		Dictionary renamed;
		for (const Variant &key : row.get_key_list()) {
			renamed[String(key) == GENERATED_KEY ? Variant("key") : key] = row[key];
		}
		r_rows[i] = renamed;
	}
}

// A record class whose variables become columns: a script class or an engine class that is no Resource (those are paths).
static bool _is_record_class(const StringName &p_class) {
	return !p_class.is_empty() && !(ClassDB::class_exists(p_class) && ClassDB::is_parent_class(p_class, "Resource"));
}

// The shape of the mapper, completed from the class layout where the mapper leaves a variable open: an engine class below the
// top (a record or a list of records) and a color written as parts. Columns and inner tables come from the class, never from
// the data, so an empty list or a null object gives the same tables as a full one (#861).
static Variant _complete_shape(const Variant &p_shape, const Ref<DataLayout> &p_layout, const DataMapper::Settings &p_settings, const Ref<DataMapperOptions> &p_mapping, int p_depth) {
	if (p_shape.get_type() != Variant::DICTIONARY || p_layout.is_null() || p_depth > 16) {
		return p_shape;
	}
	DataMapper::Settings nested = p_settings;
	nested.selection = nullptr; // The selection names the variables of the top class only.
	Dictionary shape = Dictionary(p_shape).duplicate();
	for (const Variant &name : shape.get_key_list()) {
		const Ref<DataLayoutColumn> column = _find_column(p_layout, String(name));
		if (column.is_null()) {
			continue;
		}
		const Variant part = shape[name];
		const Variant::Type type = column->get_value_type();
		const StringName object_class = column->get_object_class();
		if (type == Variant::COLOR && p_settings.color_form == DataMapperOptions::COLOR_FORM_PARTS) {
			Dictionary parts;
			parts["r"] = Variant();
			parts["g"] = Variant();
			parts["b"] = Variant();
			parts["a"] = Variant();
			shape[name] = parts;
		} else if (type == Variant::OBJECT && column->get_effective_kind() == DataLayoutColumn::KIND_NONE && _is_record_class(object_class)) {
			const Variant inner = part.get_type() == Variant::DICTIONARY ? part : DataMapper::get_singleton()->get_shape(String(object_class), nested);
			if (inner.get_type() == Variant::DICTIONARY) {
				shape[name] = _complete_shape(inner, DataLayout::create_from_class(String(object_class), p_mapping), p_settings, p_mapping, p_depth + 1);
			}
		} else if (type == Variant::ARRAY && _is_record_class(object_class)) {
			const bool known = part.get_type() == Variant::ARRAY && !Array(part).is_empty();
			const Variant inner = known ? Array(part)[0] : DataMapper::get_singleton()->get_shape(String(object_class), nested);
			if (inner.get_type() == Variant::DICTIONARY) {
				Array list;
				list.push_back(_complete_shape(inner, DataLayout::create_from_class(String(object_class), p_mapping), p_settings, p_mapping, p_depth + 1));
				shape[name] = list;
			}
		}
	}
	return shape;
}

// A column the shape names as one value, while the rows spread it into `<column>.<part>` columns or an inner table
// `<table>.<column>` (an engine class below the top has no shape).
static bool _is_spread(const String &p_column, const PackedStringArray &p_columns, const String &p_table, const Dictionary &p_tables) {
	if (p_tables.has(p_table + "." + p_column)) {
		return true;
	}
	const String prefix = p_column + ".";
	for (const String &column : p_columns) {
		if (column.begins_with(prefix)) {
			return true;
		}
	}
	return false;
}

// The tables, columns and declared types of a value. Main thread: objects and scripts are read here.
static Ref<DataResult> _make_plan(const Variant &p_value, const String &p_table, const Ref<SQLiteOptions> &p_options, WritePlan &r_plan) {
	DataMapper *mapper = DataMapper::get_singleton();
	const DataMapper::Settings settings = p_options->get_mapper_settings();
	const Ref<DataMapperOptions> mapping = p_options->get_mapping();

	// The records: a list, a keyed Dictionary (every value a record) or one record.
	Array source;
	Array keys;
	bool keyed = false;
	if (p_value.get_type() == Variant::ARRAY) {
		source = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		keyed = true;
		for (const Variant &key : dictionary.get_key_list()) {
			const Variant::Type type = dictionary[key].get_type();
			keyed = keyed && (type == Variant::DICTIONARY || type == Variant::OBJECT);
		}
		keyed = keyed && (!dictionary.is_empty() || dictionary.get_typed_value_builtin() == Variant::OBJECT);
		if (keyed) {
			for (const Variant &key : dictionary.get_key_list()) {
				keys.push_back(key);
				source.push_back(dictionary[key]);
			}
		} else {
			source.push_back(p_value);
		}
	} else if (p_value.get_type() == Variant::OBJECT && p_value.get_validated_object() != nullptr) {
		source.push_back(p_value);
	} else {
		return _fail(ERR_INVALID_PARAMETER, "A table holds a list of records, a Dictionary of records or one record.");
	}

	Array rows;
	for (int i = 0; i < source.size(); i++) {
		Ref<DataResult> result;
		result.instantiate();
		const Variant plain = mapper->value_to_plain(source[i], PropertyInfo(), settings, vformat("[%d]", i), result.ptr());
		if (!result->is_ok()) {
			return _failure_of(result);
		}
		r_plan.warnings.append_array(result->get_warnings());
		rows.push_back(plain);
	}

	String key = p_options->get_key();
	r_plan.user_key = !key.is_empty();
	if (keyed && key.is_empty()) {
		key = GENERATED_KEY;
	}
	for (int i = 0; i < rows.size(); i++) {
		String variable;
		if (_find_reserved(rows[i], "", variable)) {
			return _fail(ERR_DUPLICATE_SYMBOL, vformat("The variable \"%s\" collides with a generated column (key, index, parent, value).", variable), variable);
		}
		if (keyed) {
			Dictionary record = rows[i].get_type() == Variant::DICTIONARY ? Dictionary(rows[i]).duplicate() : Dictionary();
			if (!record.has(key)) {
				Dictionary with_key;
				with_key[key] = keys[i];
				for (const Variant &name : record.get_key_list()) {
					with_key[name] = record[name];
				}
				record = with_key;
			}
			rows[i] = record;
		}
	}

	const Variant record_class = _record_class(p_value);
	const Ref<DataLayout> layout = record_class.get_type() == Variant::NIL ? Ref<DataLayout>() : DataLayout::create_from_class(record_class, mapping);
	const Variant shape = record_class.get_type() == Variant::NIL ? Variant() : _complete_shape(mapper->get_shape(record_class, settings), layout, settings, mapping, 0);
	if (r_plan.user_key) {
		const bool in_rows = !rows.is_empty() && rows[0].get_type() == Variant::DICTIONARY && Dictionary(rows[0]).has(key);
		if (!in_rows && (!rows.is_empty() || _find_column(layout, key).is_null())) {
			return _fail(ERR_INVALID_PARAMETER, vformat("The key \"%s\" names no variable of the records.", key), key);
		}
	}

	Dictionary columns;
	Dictionary tables = mapper->values_to_tables(rows, p_table, key, shape, &columns);
	if (tables.is_empty()) {
		return _fail(ERR_INVALID_DATA, "The values do not fit a table.");
	}
	r_plan.main = p_table;
	for (const Variant &name_variant : tables.get_key_list()) {
		const String name = name_variant;
		TablePlan table;
		table.name = name;
		table.rows = tables[name_variant];
		const bool main = name == p_table;
		if (main && key == GENERATED_KEY) {
			_rename_generated_key(table.rows);
		}
		const Ref<DataLayout> table_layout = _layout_of_table(layout, p_table, name, mapping);
		const PackedStringArray names = columns.get(name_variant, PackedStringArray());
		for (String column_name : names) {
			if (_is_spread(column_name, names, name, tables)) {
				continue;
			}
			TableColumn column;
			const bool generated = column_name == GENERATED_KEY && main;
			if (generated) {
				column_name = "key";
			}
			column.name = column_name;
			column.key = main && (generated || (!key.is_empty() && column_name == key));
			if (column_name == "index" || column_name == "parent" || generated) {
				column.declared = _declared_by_values(table.rows, column_name);
				const bool child_of_main = name.begins_with(p_table + ".") && DataMapper::split_column(name.substr(p_table.length() + 1)).size() == 1;
				if (column.declared.is_empty() && column_name == "parent" && r_plan.user_key && child_of_main) {
					// An empty inner table: the parent column takes the type of the key it points to, as a full one would.
					column.declared = _declared_of_column(layout, key, rows, settings, mapping).get_slicec(' ', 0);
				}
				if (column.declared.is_empty()) {
					column.declared = "INTEGER";
				}
			} else {
				column.declared = _declared_of_column(table_layout, column_name, table.rows, settings, mapping);
			}
			if (column.key && (column.declared == "INTEGER" || column.declared.is_empty())) {
				column.declared = "INTEGER int"; // Never a rowid alias (#861 N1).
			}
			table.columns.push_back(column);
		}
		if (table.columns.is_empty() && main) {
			return _fail(ERR_INVALID_PARAMETER, "The value names no columns: an empty list needs a typed Array.");
		}
		r_plan.tables.push_back(table);
	}
	return Ref<DataResult>();
}

static Error _bind_cell(sqlite3_stmt *p_stmt, int p_index, const Variant &p_value, const String &p_declared, bool &r_nan) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			if (Math::is_nan(double(p_value))) {
				r_nan = true;
				return SQLiteDatabase::bind_variant(p_stmt, p_index, Variant());
			}
			break;
		case Variant::STRING:
			if (p_declared == "BLOB") {
				const CharString base64 = String(p_value).utf8();
				PackedByteArray bytes;
				bytes.resize(base64.length());
				size_t length = 0;
				if (base64.length() > 0 && CryptoCore::b64_decode(bytes.ptrw(), bytes.size(), &length, (const uint8_t *)base64.get_data(), base64.length()) == OK) {
					bytes.resize(length);
					return SQLiteDatabase::bind_variant(p_stmt, p_index, bytes);
				}
				return SQLiteDatabase::bind_variant(p_stmt, p_index, PackedByteArray());
			}
			break;
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::STRING_NAME:
		case Variant::PACKED_BYTE_ARRAY:
			break;
		default:
			return SQLiteDatabase::bind_variant(p_stmt, p_index, String(p_value));
	}
	return SQLiteDatabase::bind_variant(p_stmt, p_index, p_value);
}

// The bytes a cell takes in the file, as sqlite3_column_bytes() counts text and blobs; a number counts 8.
static int64_t _cell_bytes(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return 0;
		case Variant::STRING:
			return String(p_value).length();
		case Variant::PACKED_BYTE_ARRAY:
			return PackedByteArray(p_value).size();
		default:
			return 8;
	}
}

static void _insert_close(WritePlan &r_plan) {
	if (r_plan.stmt != nullptr) {
		sqlite3_finalize(r_plan.stmt);
		r_plan.stmt = nullptr;
	}
}

// One block of inserts (#864): every table in turn, until the sum of the cell bytes reaches `p_budget`.
static Error _insert_block(sqlite3 *p_db, WritePlan &r_plan, int64_t p_budget, int64_t &r_rows, String &r_message) {
	int64_t bytes = 0;
	while (r_plan.next_table < r_plan.tables.size()) {
		const TablePlan &table = r_plan.tables[r_plan.next_table];
		if (r_plan.next_row >= table.rows.size()) {
			_insert_close(r_plan);
			if (r_plan.nan) {
				r_plan.warnings.push_back(vformat("Table \"%s\": a NaN float is stored as NULL.", table.name));
				r_plan.nan = false;
			}
			r_plan.next_table++;
			r_plan.next_row = 0;
			continue;
		}
		if (bytes >= p_budget) {
			return OK; // The block is full; the statement stays prepared for the next one.
		}
		if (r_plan.stmt == nullptr) {
			String sql = "INSERT INTO " + _quote(table.name) + " (";
			String values = ") VALUES (";
			for (uint32_t i = 0; i < table.columns.size(); i++) {
				sql += (i > 0 ? ", " : "") + _quote(table.columns[i].name);
				values += i > 0 ? ", ?" : "?";
			}
			const CharString text = (sql + values + ");").utf8();
			if (sqlite3_prepare_v2(p_db, text.get_data(), text.length(), &r_plan.stmt, nullptr) != SQLITE_OK) {
				r_message = String::utf8(sqlite3_errmsg(p_db));
				_insert_close(r_plan);
				return ERR_DATABASE_CANT_WRITE;
			}
		}
		const int row = r_plan.next_row;
		const Dictionary cells = table.rows[row];
		for (uint32_t i = 0; i < table.columns.size(); i++) {
			const Variant value = cells.get(table.columns[i].name, Variant());
			bytes += _cell_bytes(value);
			const Error bound = _bind_cell(r_plan.stmt, i + 1, value, table.columns[i].declared, r_plan.nan);
			if (bound != OK) {
				r_message = vformat("Table \"%s\", row %d: a value cannot be stored.", table.name, row);
				_insert_close(r_plan);
				return bound;
			}
		}
		const int result = sqlite3_step(r_plan.stmt);
		if (result != SQLITE_DONE) {
			r_message = vformat("Table \"%s\", row %d: %s", table.name, row, String::utf8(sqlite3_errmsg(p_db)));
			_insert_close(r_plan);
			return result == SQLITE_CONSTRAINT ? ERR_INVALID_DATA : ERR_DATABASE_CANT_WRITE;
		}
		sqlite3_reset(r_plan.stmt);
		r_plan.next_row++;
		r_rows++;
	}
	return OK;
}

static int64_t _plan_rows(const WritePlan &p_plan) {
	int64_t rows = 0;
	for (const TablePlan &table : p_plan.tables) {
		rows += table.rows.size();
	}
	return rows;
}

// The tables of a write: check, create, add columns, empty. Inside the SAVEPOINT or the request transaction; the rows follow.
static Error _apply_schema(sqlite3 *p_db, WritePlan &p_plan, String &r_message) {
	HashMap<String, bool> existing;
	Error err = _table_list(p_db, existing, r_message);
	if (err != OK) {
		return err;
	}
	// Pass 1: check every existing table before anything changes.
	struct Change {
		String table;
		String sql;
		String added;
	};
	LocalVector<Change> changes;
	for (TablePlan &table : p_plan.tables) {
		String found;
		if (!_find_table(existing, table.name, found)) {
			String sql = "CREATE TABLE " + _quote(table.name) + " (";
			for (uint32_t i = 0; i < table.columns.size(); i++) {
				const TableColumn &column = table.columns[i];
				sql += (i > 0 ? ", " : "") + _quote(column.name) + (column.declared.is_empty() ? String() : " " + column.declared) + (column.key ? " PRIMARY KEY NOT NULL" : "");
			}
			changes.push_back({ table.name, sql + ");", String() });
			continue;
		}
		table.name = found;
		Array info;
		err = _table_info(p_db, found, info, r_message);
		if (err != OK) {
			return err;
		}
		HashMap<String, Dictionary> by_name;
		PackedStringArray primary;
		for (int i = 0; i < info.size(); i++) {
			const Dictionary column = info[i];
			by_name[String(column["name"]).to_lower()] = column;
			if (int64_t(column["pk"]) > 0) {
				primary.push_back(String(column["name"]).to_lower());
			}
		}
		HashSet<String> ours;
		for (const TableColumn &column : table.columns) {
			const String lower = column.name.to_lower();
			ours.insert(lower);
			if (!by_name.has(lower)) {
				if (column.key) {
					r_message = vformat("The table \"%s\" has no key column \"%s\".", found, column.name);
					return ERR_INVALID_DATA;
				}
				changes.push_back({ found, "ALTER TABLE " + _quote(found) + " ADD COLUMN " + _quote(column.name) + (column.declared.is_empty() ? String() : " " + column.declared) + ";", column.name });
				continue;
			}
			if (column.key && p_plan.user_key && (primary.size() != 1 || primary[0] != lower)) {
				r_message = vformat("The table \"%s\" has another primary key than \"%s\".", found, column.name);
				return ERR_INVALID_DATA;
			}
			const String declared = by_name[lower]["type"];
			if (!column.declared.is_empty() && !declared.is_empty() && SQLiteColumn::get_affinity_for_type(declared) != SQLiteColumn::get_affinity_for_type(column.declared)) {
				r_message = vformat("The column \"%s\" of the table \"%s\" is declared \"%s\", the value needs \"%s\".", column.name, found, declared, column.declared);
				return ERR_INVALID_DATA;
			}
		}
		for (const KeyValue<String, Dictionary> &entry : by_name) {
			if (!ours.has(entry.key) && int64_t(entry.value["notnull"]) != 0 && entry.value["dflt_value"].get_type() == Variant::NIL && int64_t(entry.value["pk"]) == 0) {
				r_message = vformat("The table \"%s\" has the column \"%s\" that the value does not fill, NOT NULL without a default.", found, String(entry.value["name"]));
				return ERR_INVALID_DATA;
			}
		}
	}
	// Pass 2: create, add the missing columns, empty the table and its inner tables, insert.
	for (const Change &change : changes) {
		err = _exec(p_db, change.sql, r_message);
		if (err != OK) {
			return ERR_DATABASE_CANT_WRITE;
		}
		if (!change.added.is_empty()) {
			p_plan.warnings.push_back(vformat("The table \"%s\" had no column \"%s\": it was added.", change.table, change.added));
		}
	}
	const String prefix = p_plan.main.to_lower() + ".";
	for (const KeyValue<String, bool> &entry : existing) {
		const String lower = entry.key.to_lower();
		bool empty_it = lower == p_plan.main.to_lower();
		if (!empty_it && lower.begins_with(prefix)) {
			Array info;
			if (_table_info(p_db, entry.key, info, r_message) == OK) {
				for (int i = 0; i < info.size() && !empty_it; i++) {
					empty_it = String(Dictionary(info[i])["name"]) == "parent";
				}
			}
		}
		if (empty_it) {
			err = _exec(p_db, "DELETE FROM " + _quote(entry.key) + ";", r_message);
			if (err != OK) {
				return ERR_DATABASE_CANT_WRITE;
			}
		}
	}
	return OK;
}

// The SQL part of a write in one go.
static Error _apply_plan(sqlite3 *p_db, WritePlan &p_plan, String &r_message) {
	const Error err = _apply_schema(p_db, p_plan, r_message);
	if (err != OK) {
		return err;
	}
	int64_t rows = 0;
	return _insert_block(p_db, p_plan, INT64_MAX, rows, r_message);
}

static Ref<DataResult> _serialize(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options) {
	const Ref<DataResult> invalid = _check_arguments(p_db, p_table, true);
	if (invalid.is_valid()) {
		return invalid;
	}
	WritePlan plan;
	const Ref<DataResult> failed = _make_plan(p_value, p_table, p_options, plan);
	if (failed.is_valid()) {
		return failed;
	}
	sqlite3 *db = p_db->get_handle();
	String message;
	Error err = _exec(db, "SAVEPOINT truely_sqlite_write;", message);
	if (err == OK) {
		err = _apply_plan(db, plan, message);
		String ignored;
		if (err != OK) {
			_exec(db, "ROLLBACK TO truely_sqlite_write;", ignored);
		}
		const Error released = _exec(db, "RELEASE truely_sqlite_write;", err == OK ? message : ignored);
		err = err != OK ? err : released;
	}
	p_db->set_error(err, message);
	if (err != OK) {
		return _fail(err, message, String(), plan.warnings);
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), plan.warnings);
}

Error SQLiteSerializer::serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options) {
	const Ref<DataResult> result = _serialize(p_db, p_table, p_value, SQLiteOptions::resolve(p_options));
	_value_or_print(result, "SQLiteSerializer.serialize_to_table");
	return result->get_error();
}

Ref<DataResult> SQLiteSerializer::try_serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options) {
	return _serialize(p_db, p_table, p_value, SQLiteOptions::resolve(p_options));
}

// ---- Reading ----

// The inner tables of a type: every list of objects, also inside an object, as `<table>.<variable>`.
static void _layout_inner(const Ref<DataLayout> &p_layout, const String &p_table, const String &p_prefix, const Ref<DataMapperOptions> &p_mapping, int p_depth, PackedStringArray &r_names) {
	if (p_layout.is_null() || p_depth > 8) {
		return;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null() || column->get_object_class() == StringName()) {
			continue;
		}
		const Ref<DataLayout> inner = DataLayout::create_from_class(String(column->get_object_class()), p_mapping);
		const String name = p_prefix + DataMapper::escape_name(String(column->get_name()));
		if (column->get_value_type() == Variant::ARRAY) {
			r_names.push_back(p_table + "." + name);
			_layout_inner(inner, p_table + "." + name, String(), p_mapping, p_depth + 1, r_names);
		} else if (column->get_value_type() == Variant::OBJECT) {
			_layout_inner(inner, p_table, name + ".", p_mapping, p_depth + 1, r_names);
		}
	}
}

static Ref<DataResult> _make_read_spec(const Variant &p_type, bool p_into, const Ref<SQLiteOptions> &p_options, const String &p_table, ReadSpec &r_spec) {
	r_spec.into = p_into;
	r_spec.type = p_type;
	Variant record_class;
	switch (p_type.get_type()) {
		case Variant::NIL:
			if (p_into) {
				return _fail(ERR_INVALID_PARAMETER, "The target is null.");
			}
			r_spec.shape = READ_PLAIN;
			return Ref<DataResult>();
		case Variant::INT: {
			const int64_t builtin = p_type;
			if (builtin != Variant::ARRAY && builtin != Variant::DICTIONARY) {
				return _fail(ERR_INVALID_PARAMETER, "A table holds records: the type is a class, a typed Array or a typed Dictionary.");
			}
			r_spec.shape = builtin == Variant::ARRAY ? READ_LIST : READ_KEYED;
			return Ref<DataResult>();
		}
		case Variant::ARRAY:
			r_spec.shape = READ_LIST;
			record_class = _record_class(Array(p_type).is_typed() ? p_type : Variant());
			break;
		case Variant::DICTIONARY:
			r_spec.shape = READ_KEYED;
			record_class = _record_class(Dictionary(p_type).is_typed_value() ? p_type : Variant());
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			r_spec.shape = READ_ONE;
			record_class = String(p_type);
			break;
		case Variant::OBJECT: {
			r_spec.shape = READ_ONE;
			Object *object = p_type.get_validated_object();
			if (object == nullptr) {
				return _fail(ERR_INVALID_PARAMETER, "The type or target is a freed object.");
			}
			record_class = Object::cast_to<Script>(object) != nullptr ? p_type : _record_class(p_type);
		} break;
		default:
			return _fail(ERR_INVALID_PARAMETER, "The type is not a script class, a class name, a typed Array or Dictionary, or a typed target.");
	}
	if (record_class.get_type() != Variant::NIL) {
		const Ref<DataLayout> layout = DataLayout::create_from_class(record_class, p_options->get_mapping());
		if (layout.is_valid()) {
			r_spec.all_inner = false;
			_layout_inner(layout, p_table, String(), p_options->get_mapping(), 0, r_spec.inner);
		}
	}
	return Ref<DataResult>();
}

static bool _is_bool_type(const String &p_declared) {
	const String declared = p_declared.strip_edges();
	return declared.ends_with(" bool") || declared.to_upper().begins_with("BOOL");
}

// One block of rows (#864): every table in turn, until the sum of the cell bytes reaches `p_budget`. A number counts 8
// bytes: sqlite3_column_bytes() would turn it into text first.
static Error _read_block(sqlite3 *p_db, ReadTables &r_read, int64_t p_budget, int64_t &r_rows, String &r_message) {
	int64_t bytes = 0;
	while (r_read.next_table < r_read.names.size()) {
		const String &name = r_read.names[r_read.next_table];
		if (r_read.stmt == nullptr) {
			Array info;
			Error err = _table_info(p_db, name, info, r_message);
			if (err != OK) {
				return err;
			}
			r_read.bools.clear();
			for (int i = 0; i < info.size(); i++) {
				const Dictionary column = info[i];
				if (_is_bool_type(column["type"])) {
					r_read.bools.insert(column["name"]);
				}
			}
			// Rowid order is the insertion order; a WITHOUT ROWID table (0.3.2) is read in key order.
			const CharString sql = ("SELECT * FROM " + _quote(name) + (r_read.without_rowid[r_read.next_table] ? String(";") : String(" ORDER BY _rowid_;"))).utf8();
			const int prepared = sqlite3_prepare_v2(p_db, sql.get_data(), sql.length(), &r_read.stmt, nullptr);
			if (prepared != SQLITE_OK) {
				r_message = String::utf8(sqlite3_errmsg(p_db));
				return SQLiteDatabase::sqlite_result_to_error(prepared);
			}
			r_read.rows = Array();
		}
		const int count = sqlite3_column_count(r_read.stmt);
		int result = SQLITE_ROW;
		while (bytes < p_budget && (result = sqlite3_step(r_read.stmt)) == SQLITE_ROW) {
			Dictionary cells;
			for (int i = 0; i < count; i++) {
				const int type = sqlite3_column_type(r_read.stmt, i);
				if (type == SQLITE_NULL) {
					continue; // The variable keeps its class default.
				}
				const String column = String::utf8(sqlite3_column_name(r_read.stmt, i));
				const Variant value = SQLiteDatabase::column_to_variant(r_read.stmt, i);
				bytes += (type == SQLITE_TEXT || type == SQLITE_BLOB) ? sqlite3_column_bytes(r_read.stmt, i) : 8;
				if (value.get_type() == Variant::PACKED_BYTE_ARRAY) {
					const PackedByteArray data = value;
					cells[column] = CryptoCore::b64_encode_str(data.ptr(), data.size());
				} else if (value.get_type() == Variant::INT && r_read.bools.has(column)) {
					cells[column] = int64_t(value) != 0;
				} else {
					cells[column] = value;
				}
			}
			r_read.rows.push_back(cells);
			r_rows++;
		}
		if (result == SQLITE_ROW) {
			return OK; // The block is full; the statement stays open for the next one.
		}
		sqlite3_finalize(r_read.stmt);
		r_read.stmt = nullptr;
		if (result != SQLITE_DONE) {
			r_message = String::utf8(sqlite3_errmsg(p_db));
			return SQLiteDatabase::sqlite_result_to_error(result);
		}
		r_read.tables[r_read.entries[r_read.next_table]] = r_read.rows;
		r_read.rows = Array();
		r_read.next_table++;
	}
	return OK;
}

static void _read_close(ReadTables &r_read) {
	if (r_read.stmt != nullptr) {
		sqlite3_finalize(r_read.stmt);
		r_read.stmt = nullptr;
	}
}

// The tables of a read and its key; `p_count` also counts their rows (a request). The rows follow in blocks.
static Ref<DataResult> _read_open(sqlite3 *p_db, const String &p_table, const ReadSpec &p_spec, const Ref<SQLiteOptions> &p_options, bool p_count, ReadTables &r_read) {
	HashMap<String, bool> existing;
	String message;
	Error err = _table_list(p_db, existing, message);
	if (err != OK) {
		return _fail(err, message);
	}
	String main;
	if (!_find_table(existing, p_table, main)) {
		return _fail(ERR_FILE_NOT_FOUND, vformat("No table \"%s\" in the database.", p_table));
	}
	LocalVector<String> names;
	names.push_back(main);
	if (p_spec.all_inner) {
		for (const KeyValue<String, bool> &entry : existing) {
			if (entry.key.to_lower().begins_with(main.to_lower() + ".")) {
				names.push_back(entry.key);
			}
		}
	} else {
		for (const String &inner : p_spec.inner) {
			String found;
			if (!_find_table(existing, inner, found)) {
				return _fail(ERR_FILE_NOT_FOUND, vformat("The inner table \"%s\" of the type is missing.", inner));
			}
			names.push_back(found);
		}
	}
	for (const String &name : names) {
		r_read.names.push_back(name);
		// The mapper names inner tables after the argument: `<table>.<variable>`.
		r_read.entries.push_back(name == main ? p_table : p_table + name.substr(main.length()));
		r_read.without_rowid.push_back(existing[name]);
		if (p_count) {
			Array counted;
			err = _query(p_db, "SELECT count(*) AS n FROM " + _quote(name) + ";", Variant(), counted, message);
			if (err != OK) {
				return _fail(err, message);
			}
			r_read.row_total += int64_t(Dictionary(counted[0])["n"]);
		}
	}
	// The key: `options.key`; a Dictionary without it takes the single primary key column of the table.
	r_read.key = p_options->get_key();
	if (r_read.key.is_empty() && p_spec.shape == READ_KEYED) {
		Array info;
		_table_info(p_db, main, info, message);
		PackedStringArray primary;
		for (int i = 0; i < info.size(); i++) {
			if (int64_t(Dictionary(info[i])["pk"]) > 0) {
				primary.push_back(Dictionary(info[i])["name"]);
			}
		}
		if (primary.size() != 1) {
			return _fail(ERR_INVALID_PARAMETER, vformat("The table \"%s\" has no single primary key column: set SQLiteOptions.key.", main));
		}
		r_read.key = primary[0];
		r_read.generated_key = r_read.key == "key";
	}
	return Ref<DataResult>();
}

// The values of the rows, then the objects of the type or the target. Main thread unless `build_on_worker`.
static Ref<DataResult> _build_values(const ReadTables &p_read, const String &p_table, const ReadSpec &p_spec, const Ref<SQLiteOptions> &p_options) {
	const Array main_rows = p_read.tables[p_table];
	if (!p_read.key.is_empty()) {
		HashSet<String> seen;
		for (int i = 0; i < main_rows.size(); i++) {
			const Dictionary row = main_rows[i];
			if (!row.has(p_read.key)) {
				return _fail(ERR_INVALID_PARAMETER, vformat("The table has no value in the key column \"%s\" (row %d).", p_read.key, i), p_read.key);
			}
			const String value = row[p_read.key];
			if (seen.has(value)) {
				return _fail(ERR_DUPLICATE_SYMBOL, vformat("The key \"%s\" appears twice in the column \"%s\".", value, p_read.key), p_read.key);
			}
			seen.insert(value);
		}
	}
	const Variant values = DataMapper::get_singleton()->tables_to_values(p_read.tables, p_table, p_read.key);
	if (values.get_type() == Variant::NIL) {
		return _fail(ERR_FILE_NOT_FOUND, "The tables do not fit together (a missing inner table or a row without a parent).");
	}
	Variant plain = values;
	switch (p_spec.shape) {
		case READ_KEYED: {
			if (p_read.generated_key && values.get_type() == Variant::DICTIONARY) {
				const Dictionary keyed = values;
				for (const Variant &record_key : keyed.get_key_list()) {
					if (keyed[record_key].get_type() == Variant::DICTIONARY) {
						Dictionary record = keyed[record_key];
						record.erase("key");
					}
				}
			}
		} break;
		case READ_ONE: {
			const Array list = values.get_type() == Variant::DICTIONARY ? Dictionary(values).values() : Array(values);
			if (list.size() != 1) {
				return _fail(ERR_INVALID_DATA, vformat("The table holds %d rows, the type is one record: ask for an Array or a Dictionary.", list.size()));
			}
			plain = list[0];
		} break;
		default: {
			if (values.get_type() == Variant::DICTIONARY) { // A key on a list: keep the row order.
				plain = Dictionary(values).values();
			}
		} break;
	}
	if (p_spec.shape == READ_PLAIN) {
		return DataResult::create(plain, OK, String(), 0, 0, String(), p_read.warnings);
	}
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DataResult> converted = p_spec.into ? mapper->try_from_values_into(plain, p_spec.type, p_options->get_mapping()) : mapper->try_from_values(plain, p_spec.type, p_options->get_mapping());
	if (!converted->is_ok()) {
		return _failure_of(converted, p_read.warnings);
	}
	PackedStringArray warnings = p_read.warnings;
	warnings.append_array(converted->get_warnings());
	return DataResult::create(p_spec.into ? Variant() : converted->get_value(), OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _deserialize(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_type, bool p_into, const Ref<SQLiteOptions> &p_options) {
	const Ref<DataResult> invalid = _check_arguments(p_db, p_table, false);
	if (invalid.is_valid()) {
		return invalid;
	}
	ReadSpec spec;
	Ref<DataResult> failed = _make_read_spec(p_type, p_into, p_options, p_table, spec);
	if (failed.is_valid()) {
		return failed;
	}
	ReadTables read;
	failed = _read_open(p_db->get_handle(), p_table, spec, p_options, false, read);
	if (failed.is_valid()) {
		return failed;
	}
	String message;
	int64_t rows = 0;
	const Error err = _read_block(p_db->get_handle(), read, INT64_MAX, rows, message);
	_read_close(read);
	if (err != OK) {
		return _fail(err, message);
	}
	return _build_values(read, p_table, spec, p_options);
}

Variant SQLiteDeserializer::deserialize_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_type, const Ref<SQLiteOptions> &p_options) {
	return _value_or_print(_deserialize(p_db, p_table, p_type, false, SQLiteOptions::resolve(p_options)), "SQLiteDeserializer.deserialize_table");
}

Error SQLiteDeserializer::deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options) {
	const Ref<DataResult> result = _deserialize(p_db, p_table, p_target, true, SQLiteOptions::resolve(p_options));
	_value_or_print(result, "SQLiteDeserializer.deserialize_table_into");
	return result->get_error();
}

Ref<DataResult> SQLiteDeserializer::try_deserialize_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_type, const Ref<SQLiteOptions> &p_options) {
	return _deserialize(p_db, p_table, p_type, false, SQLiteOptions::resolve(p_options));
}

Ref<DataResult> SQLiteDeserializer::try_deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options) {
	return _deserialize(p_db, p_table, p_target, true, SQLiteOptions::resolve(p_options));
}

// ---- Requests (#864) ----

// The block size of #864 (`DATA_BLOCK_BYTES`); core/io/data_stream.h will own it.
static constexpr int64_t DATA_BLOCK_BYTES = 1 << 20;

// A request holds the database from its start until COMMIT or ROLLBACK ran on the main thread; every other call is busy
// (ERR_BUSY). The SQL runs inside BEGIN in blocks of rows (#861): one worker task per block (a main-thread slice without
// threads), and the main thread queues the next block after the previous one ended, so the main thread and a worker
// never use the connection at the same time. `cancel()` takes effect at the next block boundary: ROLLBACK, then the
// hold ends. The objects are mapped on the main thread unless `build_on_worker`.
namespace {
struct SQLiteJob {
	Ref<LoadRequest> request;
	Ref<SQLiteDatabase> db;
	Ref<SQLiteOptions> options;
	String table;
	bool reading = false;
	bool held = false;
	bool began = false;
	bool done = false; // Every row is read or written.
	int64_t row_total = 0;
	int64_t rows_done = 0;
	WritePlan plan;
	ReadSpec spec;
	ReadTables read;
	Ref<DataResult> result;
};
} //namespace

static void _queue_block(SQLiteJob *p_job);

static void _finish_job(SQLiteJob *p_job) {
	const bool canceled = p_job->request->get_state() == LoadRequest::STATE_CANCELED;
	_read_close(p_job->read);
	_insert_close(p_job->plan);
	if (p_job->began) {
		const bool ok = p_job->result.is_null() || p_job->result->is_ok();
		String message;
		if (ok && !canceled) {
			const Error err = _exec(p_job->db->get_handle(), "COMMIT;", message);
			if (err != OK) {
				String ignored;
				_exec(p_job->db->get_handle(), "ROLLBACK;", ignored);
				p_job->result = _fail(err, message);
			}
		} else {
			_exec(p_job->db->get_handle(), "ROLLBACK;", message);
		}
	}
	if (p_job->held) {
		p_job->db->set_held_by(ObjectID());
	}
	if (!canceled) {
		if (p_job->result.is_null()) {
			if (p_job->reading) {
				p_job->result = _build_values(p_job->read, p_job->table, p_job->spec, p_job->options);
			} else {
				p_job->result = DataResult::create(Variant(), OK, String(), 0, 0, String(), p_job->plan.warnings);
			}
		}
		p_job->request->finish(p_job->result->get_error(), p_job->result);
	}
	memdelete(p_job);
}

// Main thread, after each block: the end, or the progress and the next block.
static void _block_done(int64_t p_job) {
	SQLiteJob *job = (SQLiteJob *)(intptr_t)p_job;
	if (job->done || job->result.is_valid() || job->request->get_state() == LoadRequest::STATE_CANCELED) {
		_finish_job(job);
		return;
	}
	job->request->set_total_count(int(MIN(MAX(job->row_total, int64_t(1)), int64_t(INT32_MAX))));
	job->request->set_completed_count(int(MIN(job->rows_done, int64_t(INT32_MAX))));
	_queue_block(job);
}

// One block on a worker: BEGIN and the tables first, then rows until DATA_BLOCK_BYTES.
static void _run_block(SQLiteJob *p_job) {
	if (p_job->result.is_null()) {
		sqlite3 *db = p_job->db->get_handle();
		String message;
		Error err = OK;
		if (!p_job->began) {
			err = _exec(db, "BEGIN;", message);
			if (err == OK) {
				p_job->began = true;
				if (p_job->reading) {
					p_job->result = _read_open(db, p_job->table, p_job->spec, p_job->options, true, p_job->read);
					p_job->row_total = p_job->read.row_total;
				} else {
					err = _apply_schema(db, p_job->plan, message);
					p_job->row_total = _plan_rows(p_job->plan);
				}
			}
		}
		if (err == OK && p_job->result.is_null()) {
			if (p_job->reading) {
				err = _read_block(db, p_job->read, DATA_BLOCK_BYTES, p_job->rows_done, message);
				p_job->done = err == OK && p_job->read.next_table >= p_job->read.names.size();
				if (p_job->done && p_job->options->is_build_on_worker()) {
					p_job->result = _build_values(p_job->read, p_job->table, p_job->spec, p_job->options);
				}
			} else {
				err = _insert_block(db, p_job->plan, DATA_BLOCK_BYTES, p_job->rows_done, message);
				p_job->done = err == OK && p_job->plan.next_table >= p_job->plan.tables.size();
			}
		}
		if (err != OK && p_job->result.is_null()) {
			p_job->result = _fail(err, message, String(), p_job->plan.warnings);
		}
	}
	MessageQueue::get_singleton()->push_callable(callable_mp_static(&_block_done).bind((int64_t)(intptr_t)p_job));
}

#ifdef THREADS_ENABLED
static void _block_task(void *p_job) {
	_run_block((SQLiteJob *)p_job);
}
#else
static void _block_slice(int64_t p_job) {
	_run_block((SQLiteJob *)(intptr_t)p_job);
}
#endif

static void _queue_block(SQLiteJob *p_job) {
#ifdef THREADS_ENABLED
	WorkerThreadPool::get_singleton()->add_native_task(&_block_task, p_job, false, "SQLite request block");
#else
	MessageQueue::get_singleton()->push_callable(callable_mp_static(&_block_slice).bind((int64_t)(intptr_t)p_job));
#endif
}

// The main-thread part of the start: the checks, the hold, then the first block. A failure reaches the caller through
// `failed`.
static Ref<LoadRequest> _start_job(SQLiteJob *p_job, const StringName &p_name) {
	p_job->request = LoadRequest::create_custom(p_name, 1);
	const Ref<LoadRequest> request = p_job->request;
	request->start();
	if (p_job->result.is_null()) {
		if (p_job->db->is_in_transaction()) {
			p_job->result = _fail(ERR_BUSY, "The database is in a transaction of the caller: a request needs its own.");
		} else {
			p_job->db->set_held_by(request->get_instance_id());
			p_job->held = true;
		}
	}
	_queue_block(p_job);
	return request;
}

Ref<LoadRequest> SQLiteSerializer::request_serialize_to_table(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_value, const Ref<SQLiteOptions> &p_options) {
	SQLiteJob *job = memnew(SQLiteJob);
	job->db = p_db;
	job->table = p_table;
	job->options = Ref<SQLiteOptions>(SQLiteOptions::resolve(p_options)->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
	job->result = _check_arguments(p_db, p_table, true);
	if (job->result.is_null()) {
		job->result = _make_plan(p_value, p_table, job->options, job->plan);
	}
	return _start_job(job, "serialize");
}

Ref<LoadRequest> SQLiteDeserializer::request_deserialize_table_into(const Ref<SQLiteDatabase> &p_db, const String &p_table, const Variant &p_target, const Ref<SQLiteOptions> &p_options) {
	SQLiteJob *job = memnew(SQLiteJob);
	job->db = p_db;
	job->table = p_table;
	job->reading = true;
	job->options = Ref<SQLiteOptions>(SQLiteOptions::resolve(p_options)->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
	job->result = _check_arguments(p_db, p_table, false);
	if (job->result.is_null()) {
		job->result = _make_read_spec(p_target, true, job->options, p_table, job->spec);
	}
	return _start_job(job, "deserialize");
}

void SQLiteSerializer::_bind_methods() {
	ClassDB::bind_static_method("SQLiteSerializer", D_METHOD("serialize_to_table", "db", "table", "value", "options"), &SQLiteSerializer::serialize_to_table, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteSerializer", D_METHOD("try_serialize_to_table", "db", "table", "value", "options"), &SQLiteSerializer::try_serialize_to_table, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteSerializer", D_METHOD("request_serialize_to_table", "db", "table", "value", "options"), &SQLiteSerializer::request_serialize_to_table, DEFVAL(Ref<SQLiteOptions>()));
}

void SQLiteDeserializer::_bind_methods() {
	ClassDB::bind_static_method("SQLiteDeserializer", D_METHOD("deserialize_table", "db", "table", "type", "options"), &SQLiteDeserializer::deserialize_table, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteDeserializer", D_METHOD("deserialize_table_into", "db", "table", "target", "options"), &SQLiteDeserializer::deserialize_table_into, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteDeserializer", D_METHOD("try_deserialize_table", "db", "table", "type", "options"), &SQLiteDeserializer::try_deserialize_table, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteDeserializer", D_METHOD("try_deserialize_table_into", "db", "table", "target", "options"), &SQLiteDeserializer::try_deserialize_table_into, DEFVAL(Ref<SQLiteOptions>()));
	ClassDB::bind_static_method("SQLiteDeserializer", D_METHOD("request_deserialize_table_into", "db", "table", "target", "options"), &SQLiteDeserializer::request_deserialize_table_into, DEFVAL(Ref<SQLiteOptions>()));
}
