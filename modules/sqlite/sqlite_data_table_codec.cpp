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
#include "core/io/data_table_column.h"
#include "core/string/string_builder.h"

#include <sqlite3.h>

// One table of a database: `CREATE TABLE <table_name>` with the column types (INT -> INTEGER, FLOAT -> REAL, STRING ->
// TEXT, BOOL -> BOOLEAN, other Godot types by their name, stored as text), the key column as PRIMARY KEY, absent cells
// as NULL. to_text() writes the same as an SQL script; to_bytes() and create_from_bytes() use the database file image.

static String _sqlite_name(const String &p_name) {
	return "\"" + p_name.replace("\"", "\"\"") + "\"";
}

static String _sqlite_declared_type(Variant::Type p_type) {
	switch (p_type) {
		case Variant::NIL:
			return String();
		case Variant::INT:
			return "INTEGER";
		case Variant::FLOAT:
			return "REAL";
		case Variant::STRING:
		case Variant::STRING_NAME:
			return "TEXT";
		case Variant::BOOL:
			return "BOOLEAN";
		default:
			return Variant::get_type_name(p_type);
	}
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

static String _sqlite_create_statement(const DataTableRowSource &p_source, const DataTableCodecContext &p_context, bool p_if_not_exists) {
	String sql = p_if_not_exists ? "CREATE TABLE IF NOT EXISTS " : "CREATE TABLE ";
	sql += _sqlite_name(p_context.get_table_name_or_default()) + " (";
	bool keyed = false;
	for (int column = 0; column < p_source.get_column_count(); column++) {
		if (column > 0) {
			sql += ", ";
		}
		sql += _sqlite_name(p_source.get_column_name(column));
		const String declared = _sqlite_declared_type(p_source.get_column_type(column));
		if (!declared.is_empty()) {
			sql += " " + declared;
		}
		if (p_context.key_column != StringName() && p_source.get_column_name(column) == p_context.key_column) {
			sql += " PRIMARY KEY";
			keyed = true;
		}
	}
	// A keyed table has no rowid: reading it back tells its key column from a rowid id (`INTEGER PRIMARY KEY`).
	return sql + (keyed ? ") WITHOUT ROWID" : ")");
}

static Error _sqlite_fail(sqlite3 *p_db, DataTableCodecContext &r_context) {
	r_context.error = String::utf8(sqlite3_errmsg(p_db));
	return ERR_DATABASE_CANT_WRITE;
}

static Error _sqlite_write_rows(sqlite3 *p_db, const DataTableRowSource &p_source, DataTableCodecContext &r_context, bool p_replace) {
	if (p_source.get_column_count() == 0) {
		r_context.error = "A table without columns cannot be written as SQLite.";
		return ERR_INVALID_DATA;
	}
	const String table = _sqlite_name(r_context.get_table_name_or_default());
	String sql = "BEGIN;";
	if (p_replace) {
		sql += "DROP TABLE IF EXISTS " + table + ";";
	}
	sql += _sqlite_create_statement(p_source, r_context, !p_replace) + ";";
	if (sqlite3_exec(p_db, sql.utf8().get_data(), nullptr, nullptr, nullptr) != SQLITE_OK) {
		const Error err = _sqlite_fail(p_db, r_context);
		sqlite3_exec(p_db, "ROLLBACK;", nullptr, nullptr, nullptr);
		return err;
	}
	const int column_count = p_source.get_column_count();
	String insert = "INSERT INTO " + table + " (";
	String values = ") VALUES (";
	for (int column = 0; column < column_count; column++) {
		insert += (column > 0 ? ", " : "") + _sqlite_name(p_source.get_column_name(column));
		values += column > 0 ? ", ?" : "?";
	}
	const CharString insert_utf8 = (insert + values + ")").utf8();
	sqlite3_stmt *statement = nullptr;
	if (column_count > 0 && sqlite3_prepare_v2(p_db, insert_utf8.get_data(), -1, &statement, nullptr) != SQLITE_OK) {
		const Error err = _sqlite_fail(p_db, r_context);
		sqlite3_exec(p_db, "ROLLBACK;", nullptr, nullptr, nullptr);
		return err;
	}
	Variant value;
	for (int row = 0; statement && row < p_source.get_row_count(); row++) {
		for (int column = 0; column < column_count; column++) {
			if (!p_source.get_cell(row, column, value)) {
				sqlite3_bind_null(statement, column + 1);
				continue;
			}
			switch (value.get_type()) {
				case Variant::BOOL:
					sqlite3_bind_int64(statement, column + 1, (bool)value ? 1 : 0);
					break;
				case Variant::INT:
					sqlite3_bind_int64(statement, column + 1, (int64_t)value);
					break;
				case Variant::FLOAT:
					sqlite3_bind_double(statement, column + 1, (double)value);
					break;
				case Variant::NIL:
					sqlite3_bind_null(statement, column + 1);
					break;
				default: {
					const CharString text = DataTable::value_to_text(value).utf8();
					sqlite3_bind_text(statement, column + 1, text.get_data(), text.length(), SQLITE_TRANSIENT);
				} break;
			}
		}
		if (sqlite3_step(statement) != SQLITE_DONE) {
			const Error err = _sqlite_fail(p_db, r_context);
			sqlite3_finalize(statement);
			sqlite3_exec(p_db, "ROLLBACK;", nullptr, nullptr, nullptr);
			return err;
		}
		sqlite3_reset(statement);
	}
	sqlite3_finalize(statement);
	if (sqlite3_exec(p_db, "COMMIT;", nullptr, nullptr, nullptr) != SQLITE_OK) {
		return _sqlite_fail(p_db, r_context);
	}
	return OK;
}

// The table `table_name`, else the first table of the database, into `r_context.table_name`; its single primary key into
// `r_context.key_column` when the table has no rowid or the key is TEXT (a rowid `INTEGER PRIMARY KEY` id stays a column).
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

static Error _sqlite_read_rows(sqlite3 *p_db, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	const Error err = _sqlite_find_table(p_db, r_context);
	if (err != OK) {
		return err;
	}
	sqlite3_stmt *statement = nullptr;
	const CharString select = ("SELECT * FROM " + _sqlite_name(r_context.table_name)).utf8();
	if (sqlite3_prepare_v2(p_db, select.get_data(), -1, &statement, nullptr) != SQLITE_OK) {
		r_context.error = String::utf8(sqlite3_errmsg(p_db));
		return ERR_DATABASE_CANT_READ;
	}
	const int column_count = sqlite3_column_count(statement);
	LocalVector<int> columns;
	LocalVector<Variant::Type> types;
	for (int column = 0; column < column_count; column++) {
		const char *declared = sqlite3_column_decltype(statement, column);
		const Variant::Type type = _sqlite_type_of_declared(declared ? String::utf8(declared) : String());
		types.push_back(type);
		columns.push_back(r_sink.add_column(String::utf8(sqlite3_column_name(statement, column)), type));
	}
	int key_index = -1;
	if (r_context.key_column != StringName() && _sqlite_without_rowid(p_db, r_context.table_name)) {
		for (int column = 0; column < column_count; column++) {
			if (StringName(String::utf8(sqlite3_column_name(statement, column))) == r_context.key_column) {
				key_index = column;
			}
		}
	}
	int64_t row = 0;
	int result = sqlite3_step(statement);
	while (result == SQLITE_ROW) {
		if (key_index != -1 && _sqlite_key_missing(statement, key_index, types[key_index])) {
			r_context.error = vformat("Table \"%s\", row %d: the key column \"%s\" of a WITHOUT ROWID table has no key.", r_context.table_name, row, r_context.key_column);
			sqlite3_finalize(statement);
			return ERR_INVALID_DATA;
		}
		row++;
		r_sink.add_row();
		for (int column = 0; column < column_count; column++) {
			if (sqlite3_column_type(statement, column) == SQLITE_NULL) {
				continue;
			}
			const Variant value = SQLiteDatabase::column_to_variant(statement, column);
			r_sink.set_cell(columns[column], types[column] == Variant::BOOL ? Variant((int64_t)value != 0) : value);
		}
		result = sqlite3_step(statement);
	}
	sqlite3_finalize(statement);
	if (result != SQLITE_DONE) {
		r_context.error = String::utf8(sqlite3_errmsg(p_db));
		return ERR_DATABASE_CANT_READ;
	}
	return OK;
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

static Error _sqlite_read_file(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	const Ref<SQLiteDatabase> database = _sqlite_open(p_path, SQLiteDatabase::OPEN_MODE_READ_ONLY, r_context);
	return database.is_valid() ? _sqlite_read_rows(database->get_handle(), r_context, r_sink) : ERR_CANT_OPEN;
}

static Error _sqlite_write_file(const DataTableRowSource &p_source, DataTableCodecContext &r_context, const String &p_path) {
	const Ref<SQLiteDatabase> database = _sqlite_open(p_path, SQLiteDatabase::OPEN_MODE_CREATE, r_context);
	// A write always replaces the table (#861 Q4): no append in 0.3.3.
	return database.is_valid() ? _sqlite_write_rows(database->get_handle(), p_source, r_context, true) : ERR_CANT_OPEN;
}

static Error _sqlite_get_table_names(const String &p_path, DataTableCodecContext &r_context, PackedStringArray &r_names) {
	const Ref<SQLiteDatabase> database = _sqlite_open(p_path, SQLiteDatabase::OPEN_MODE_READ_ONLY, r_context);
	if (database.is_null()) {
		return ERR_CANT_OPEN;
	}
	r_names = database->get_table_names();
	database->close();
	return OK;
}

static Error _sqlite_read_bytes(const PackedByteArray &p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	const Ref<SQLiteDatabase> database = _sqlite_open(":memory:", SQLiteDatabase::OPEN_MODE_CREATE, r_context);
	if (database.is_null()) {
		return ERR_CANT_OPEN;
	}
	unsigned char *image = (unsigned char *)sqlite3_malloc64(p_bytes.size());
	ERR_FAIL_NULL_V(image, ERR_OUT_OF_MEMORY);
	memcpy(image, p_bytes.ptr(), p_bytes.size());
	if (sqlite3_deserialize(database->get_handle(), "main", image, p_bytes.size(), p_bytes.size(), SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE) != SQLITE_OK) {
		r_context.error = String::utf8(sqlite3_errmsg(database->get_handle()));
		return ERR_FILE_CORRUPT;
	}
	return _sqlite_read_rows(database->get_handle(), r_context, r_sink);
}

static Error _sqlite_write_bytes(const DataTableRowSource &p_source, DataTableCodecContext &r_context, PackedByteArray &r_bytes) {
	const Ref<SQLiteDatabase> database = _sqlite_open(":memory:", SQLiteDatabase::OPEN_MODE_CREATE, r_context);
	if (database.is_null()) {
		return ERR_CANT_OPEN;
	}
	const Error err = _sqlite_write_rows(database->get_handle(), p_source, r_context, true);
	if (err != OK) {
		return err;
	}
	sqlite3_int64 size = 0;
	unsigned char *image = sqlite3_serialize(database->get_handle(), "main", &size, 0);
	ERR_FAIL_NULL_V(image, ERR_OUT_OF_MEMORY);
	r_bytes.resize(size);
	memcpy(r_bytes.ptrw(), image, size);
	sqlite3_free(image);
	return OK;
}

static int _sqlite_authorize(void *, int p_action, const char *p_table, const char *, const char *, const char *) {
	switch (p_action) {
		case SQLITE_UPDATE: // CREATE TABLE updates the schema table.
			return p_table && String(p_table).begins_with("sqlite_") ? SQLITE_OK : SQLITE_DENY;
		case SQLITE_CREATE_TABLE:
		case SQLITE_CREATE_INDEX:
		case SQLITE_INSERT:
		case SQLITE_SELECT:
		case SQLITE_READ:
			return SQLITE_OK;
		default:
			return SQLITE_DENY;
	}
}

static Error _sqlite_read_text(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	const Ref<SQLiteDatabase> database = _sqlite_open(":memory:", SQLiteDatabase::OPEN_MODE_CREATE, r_context);
	if (database.is_null()) {
		return ERR_CANT_OPEN;
	}
	// Text from a file or a download is no trusted script: only CREATE TABLE, INSERT and SELECT run (no ATTACH, PRAGMA, ...).
	sqlite3_set_authorizer(database->get_handle(), &_sqlite_authorize, nullptr);
	const int result = sqlite3_exec(database->get_handle(), p_text.utf8().get_data(), nullptr, nullptr, nullptr);
	sqlite3_set_authorizer(database->get_handle(), nullptr, nullptr);
	if (result != SQLITE_OK) {
		r_context.error = result == SQLITE_AUTH ? String("The SQL text may only hold CREATE TABLE, INSERT and SELECT statements.") : String::utf8(sqlite3_errmsg(database->get_handle()));
		return ERR_PARSE_ERROR;
	}
	return _sqlite_read_rows(database->get_handle(), r_context, r_sink);
}

static void _sqlite_literal(StringBuilder &r_sql, const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			r_sql += "NULL";
			break;
		case Variant::BOOL:
			r_sql += (bool)p_value ? "1" : "0";
			break;
		case Variant::INT:
			r_sql += itos(p_value);
			break;
		case Variant::FLOAT: {
			const double number = p_value;
			if (Math::is_nan(number)) {
				r_sql += "NULL";
			} else if (Math::is_inf(number)) {
				r_sql += number > 0 ? "9e999" : "-9e999";
			} else {
				r_sql += String::num_scientific(number);
			}
		} break;
		default:
			r_sql += "'" + DataTable::value_to_text(p_value).replace("'", "''") + "'";
			break;
	}
}

static Error _sqlite_write_text(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	const String table = _sqlite_name(r_context.get_table_name_or_default());
	const int column_count = p_source.get_column_count();
	if (column_count == 0) {
		r_context.error = "A table without columns cannot be written as SQLite.";
		return ERR_INVALID_DATA;
	}
	StringBuilder sql;
	sql += _sqlite_create_statement(p_source, r_context, false) + ";\n";
	Variant value;
	for (int row = 0; row < p_source.get_row_count(); row++) {
		sql += "INSERT INTO " + table + " VALUES (";
		for (int column = 0; column < column_count; column++) {
			if (column > 0) {
				sql += ", ";
			}
			_sqlite_literal(sql, p_source.get_cell(row, column, value) ? value : Variant());
		}
		sql += ");\n";
	}
	r_text = sql.as_string();
	return OK;
}

void register_sqlite_data_table_codec() {
	DataTableCodec codec;
	codec.extensions = "db,sqlite,sqlite3";
	codec.flat = true;
	codec.read_text = &_sqlite_read_text;
	codec.write_text = &_sqlite_write_text;
	codec.read_bytes = &_sqlite_read_bytes;
	codec.write_bytes = &_sqlite_write_bytes;
	codec.read_file = &_sqlite_read_file;
	codec.write_file = &_sqlite_write_file;
	codec.get_table_names = &_sqlite_get_table_names;
	DataTable::register_codec(DataTable::FORMAT_SQLITE, codec);
	DataTable::register_row_cursor(codec.extensions, &_sqlite_open_cursor);
}

void unregister_sqlite_data_table_codec() {
	DataTable::unregister_row_cursor("db,sqlite,sqlite3");
	DataTable::unregister_codec(DataTable::FORMAT_SQLITE);
}
