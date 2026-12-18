/**************************************************************************/
/*  sqlite_data_table_codec.cpp                                           */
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

#include "sqlite_data_table_codec.h"

#include "sqlite_database.h"

#include "core/io/data_table.h"

#include <sqlite3.h>

// The row cursor of one table of a database (DataTableReader, DataTableView): INTEGER/REAL/TEXT/BOOLEAN columns, the
// key of a WITHOUT ROWID table with one primary key column, NULL as absent cells. Reads only: no writer.

static String _sqlite_name(const String &p_name) {
	return "\"" + p_name.replace("\"", "\"\"") + "\"";
}

static Variant::Type _sqlite_type_of_declared(const String &p_declared) {
	const String declared = p_declared.to_upper();
	if (declared.is_empty()) {
		return Variant::NIL;
	}
	// The Godot type names first: `PackedInt32Array` contains "INT".
	for (int type = 0; type < Variant::VARIANT_MAX; type++) {
		if (DataTable::is_data_type(Variant::Type(type)) && Variant::get_type_name(Variant::Type(type)) == p_declared) {
			return Variant::Type(type);
		}
	}
	if (declared.begins_with("BOOL")) {
		return Variant::BOOL;
	}
	if (declared.contains("INT")) {
		return Variant::INT;
	}
	if (declared.contains("REAL") || declared.contains("FLOAT") || declared.contains("DOUBLE")) {
		return Variant::FLOAT;
	}
	if (declared.contains("TEXT") || declared.contains("CHAR") || declared.contains("CLOB")) {
		return Variant::STRING;
	}
	return Variant::NIL;
}

static Error _sqlite_find_table(sqlite3 *p_db, DataTableCodecContext &r_context) {
	String table = r_context.table_name;
	sqlite3_stmt *statement = nullptr;
	if (sqlite3_prepare_v2(p_db, "SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' ORDER BY (name = ?) DESC, rowid LIMIT 1", -1, &statement, nullptr) != SQLITE_OK) {
		r_context.error = String::utf8(sqlite3_errmsg(p_db));
		return ERR_DATABASE_CANT_READ;
	}
	const CharString wanted = table.utf8();
	sqlite3_bind_text(statement, 1, wanted.get_data(), wanted.length(), SQLITE_TRANSIENT);
	if (sqlite3_step(statement) != SQLITE_ROW) {
		sqlite3_finalize(statement);
		r_context.error = "The database has no table.";
		return ERR_FILE_CORRUPT;
	}
	table = String::utf8((const char *)sqlite3_column_text(statement, 0));
	sqlite3_finalize(statement);
	r_context.table_name = table;

	const CharString table_utf8 = table.utf8();
	sqlite3_prepare_v2(p_db, "SELECT p.name, upper(p.type) = 'TEXT' OR (SELECT rtrim(upper(sql), ' ;' || char(9) || char(10) || char(13)) FROM sqlite_master WHERE type = 'table' AND name = ?1) LIKE '%) WITHOUT ROWID' "
							 "FROM pragma_table_info(?1) AS p WHERE p.pk = 1 AND (SELECT count(*) FROM pragma_table_info(?1) WHERE pk > 0) = 1",
			-1, &statement, nullptr);
	sqlite3_bind_text(statement, 1, table_utf8.get_data(), table_utf8.length(), SQLITE_TRANSIENT);
	if (sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 1) != 0) {
		r_context.key_column = String::utf8((const char *)sqlite3_column_text(statement, 0));
	}
	sqlite3_finalize(statement);
	return OK;
}

// A WITHOUT ROWID table finds its rows by the key: a row without a usable key (NULL, or text in an INTEGER key) cannot be kept.
static bool _sqlite_without_rowid(sqlite3 *p_db, const String &p_table) {
	sqlite3_stmt *statement = nullptr;
	bool without = false;
	if (sqlite3_prepare_v2(p_db, "SELECT rtrim(upper(sql), ' ;' || char(9) || char(10) || char(13)) LIKE '%) WITHOUT ROWID' FROM sqlite_master WHERE type = 'table' AND name = ?1", -1, &statement, nullptr) == SQLITE_OK) {
		const CharString name = p_table.utf8();
		sqlite3_bind_text(statement, 1, name.get_data(), name.length(), SQLITE_TRANSIENT);
		without = sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) != 0;
	}
	sqlite3_finalize(statement);
	return without;
}

static bool _sqlite_key_missing(sqlite3_stmt *p_statement, int p_column, Variant::Type p_type) {
	const int type = sqlite3_column_type(p_statement, p_column);
	return type == SQLITE_NULL || (p_type == Variant::INT && type != SQLITE_INTEGER);
}

static Ref<SQLiteDatabase> _sqlite_open(const String &p_path, SQLiteDatabase::OpenMode p_mode, DataTableCodecContext &r_context) {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	if (database->open(p_path, p_mode) != OK) {
		r_context.error = database->get_last_error_message();
		return Ref<SQLiteDatabase>();
	}
	return database;
}

// DataTableReader: the rows of one table, one sqlite3_step() per row. Seeking prepares the SELECT again with an OFFSET.
class SQLiteRowCursor : public DataTableRowCursor {
	Ref<SQLiteDatabase> database;
	sqlite3_stmt *statement = nullptr;
	CharString select;
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	int64_t row_count = 0;
	int64_t row = 0;
	int key_index = -1;
	String table_name;
	int result = SQLITE_DONE;

	Error _fail(DataTableCodecContext &r_context) {
		r_context.error = String::utf8(sqlite3_errmsg(database->get_handle()));
		return ERR_DATABASE_CANT_READ;
	}

	Error _start(int64_t p_offset, DataTableCodecContext &r_context) {
		sqlite3_finalize(statement);
		statement = nullptr;
		if (sqlite3_prepare_v2(database->get_handle(), select.get_data(), -1, &statement, nullptr) != SQLITE_OK) {
			return _fail(r_context);
		}
		sqlite3_bind_int64(statement, 1, p_offset);
		row = p_offset;
		result = sqlite3_step(statement);
		return result == SQLITE_ROW || result == SQLITE_DONE ? OK : _fail(r_context);
	}

public:
	Error open(const String &p_path, DataTableCodecContext &r_context) {
		database = _sqlite_open(p_path, SQLiteDatabase::OPEN_MODE_READ_ONLY, r_context);
		if (database.is_null()) {
			return ERR_CANT_OPEN;
		}
		Error err = _sqlite_find_table(database->get_handle(), r_context);
		if (err != OK) {
			return err;
		}
		const String table = _sqlite_name(r_context.table_name);
		const CharString count = ("SELECT COUNT(*) FROM " + table).utf8();
		if (sqlite3_prepare_v2(database->get_handle(), count.get_data(), -1, &statement, nullptr) != SQLITE_OK || sqlite3_step(statement) != SQLITE_ROW) {
			return _fail(r_context);
		}
		row_count = sqlite3_column_int64(statement, 0);
		select = ("SELECT * FROM " + table + " LIMIT -1 OFFSET ?").utf8();
		err = _start(0, r_context);
		if (err != OK) {
			return err;
		}
		for (int column = 0; column < sqlite3_column_count(statement); column++) {
			const char *declared = sqlite3_column_decltype(statement, column);
			names.push_back(String::utf8(sqlite3_column_name(statement, column)));
			types.push_back(_sqlite_type_of_declared(declared ? String::utf8(declared) : String()));
		}
		table_name = r_context.table_name;
		if (r_context.key_column != StringName() && _sqlite_without_rowid(database->get_handle(), table_name)) {
			key_index = names.find(r_context.key_column);
		}
		return OK;
	}

	virtual int get_column_count() const override { return names.size(); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return types[p_column]; }
	virtual int64_t get_row_count() const override { return row_count; }
	virtual bool is_eof() const override { return result != SQLITE_ROW; }

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (result != SQLITE_ROW) {
			return ERR_FILE_EOF;
		}
		if (key_index != -1 && _sqlite_key_missing(statement, key_index, types[key_index])) {
			r_context.error = vformat("Table \"%s\", row %d: the key column \"%s\" of a WITHOUT ROWID table has no key.", table_name, row, names[key_index]);
			return ERR_INVALID_DATA;
		}
		row++;
		r_sink.add_row();
		for (uint32_t column = 0; column < names.size(); column++) {
			if (sqlite3_column_type(statement, column) != SQLITE_NULL) {
				const Variant value = SQLiteDatabase::column_to_variant(statement, column);
				r_sink.set_cell(column, types[column] == Variant::BOOL ? Variant((int64_t)value != 0) : value);
			}
		}
		result = sqlite3_step(statement);
		return result == SQLITE_ROW || result == SQLITE_DONE ? OK : _fail(r_context);
	}

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		if (p_row > row_count) {
			r_context.error = vformat("Row %d is outside the %d rows.", p_row, row_count);
			return ERR_PARAMETER_RANGE_ERROR;
		}
		return _start(p_row, r_context);
	}

	virtual ~SQLiteRowCursor() override {
		sqlite3_finalize(statement);
		if (database.is_valid()) {
			database->close();
		}
	}
};

static DataTableRowCursor *_sqlite_open_cursor(const String &p_path, DataTableCodecContext &r_context) {
	SQLiteRowCursor *cursor = memnew(SQLiteRowCursor);
	if (cursor->open(p_path, r_context) != OK) {
		memdelete(cursor);
		return nullptr;
	}
	return cursor;
}

void register_sqlite_data_table_codec() {
	DataTable::register_row_cursor("db,sqlite,sqlite3", &_sqlite_open_cursor);
}

void unregister_sqlite_data_table_codec() {
	DataTable::unregister_row_cursor("db,sqlite,sqlite3");
}
