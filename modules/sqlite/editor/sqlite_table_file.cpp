/**************************************************************************/
/*  sqlite_table_file.cpp                                                 */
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

#include "sqlite_table_file.h"

#include "../sqlite_column.h"
#include "../sqlite_statement.h"

#include "core/io/file_access.h"

// Identifiers are quoted; values are always bound parameters.
static String _sqlite_table_file_quote(const String &p_identifier) {
	return "\"" + p_identifier.replace("\"", "\"\"") + "\"";
}

static Variant::Type _sqlite_table_file_type(SQLiteColumn::Affinity p_affinity) {
	switch (p_affinity) {
		case SQLiteColumn::AFFINITY_INTEGER:
			return Variant::INT;
		case SQLiteColumn::AFFINITY_REAL:
			return Variant::FLOAT;
		case SQLiteColumn::AFFINITY_TEXT:
			return Variant::STRING;
		case SQLiteColumn::AFFINITY_BLOB:
			return Variant::PACKED_BYTE_ARRAY;
		default:
			return Variant::NIL; // NUMERIC holds integers, reals and text.
	}
}

void SQLiteTableFile::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<SQLiteDatabase> database = p_resource;
	if (database.is_null()) {
		return;
	}
	const Ref<SQLiteDatabase> connection = _open(_get_path(p_resource), SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_null()) {
		return;
	}
	PackedStringArray names = connection->get_table_names();
	names.append_array(SQLiteTableFile::get_view_names(connection));
	for (const String &db_table : names) {
		Location found;
		found.kind = SNAME("sqlite");
		found.key = db_table;
		found.name = db_table;
		const TypedArray<Dictionary> count = connection->query("SELECT COUNT(*) AS n FROM " + _sqlite_table_file_quote(db_table) + ";");
		found.row_count = count.is_empty() ? 0 : int(Dictionary(count[0])["n"]);
		r_locations.push_back(found);
	}
	connection->close();
}

Error SQLiteTableFile::apply_changes(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<String> &p_key_columns, const Array &p_changes, Variant &r_failed_row, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null() || p_key_columns.is_empty() || p_changes.size() != 3, ERR_INVALID_PARAMETER);
	const Dictionary changed_rows = p_changes[0];
	const Dictionary deleted_rows = p_changes[1];
	const Array new_rows = p_changes[2];
	r_failed_row = Variant();
	r_message = String();

	const String table_sql = _sqlite_table_file_quote(p_table);
	String where;
	for (const String &key : p_key_columns) {
		// IS also matches NULL keys, which rowid tables allow in the primary key.
		where += (where.is_empty() ? "" : " AND ") + _sqlite_table_file_quote(key) + " IS ?";
	}

	// Inside the caller's transaction (Save of several tables), the caller commits or rolls back.
	const bool own_transaction = !p_database->is_in_transaction();
	Error err = own_transaction ? p_database->begin_transaction() : OK;
	for (const KeyValue<Variant, Variant> &row : deleted_rows) {
		if (err != OK) {
			break;
		}
		err = p_database->execute("DELETE FROM " + table_sql + " WHERE " + where + ";", row.key);
		r_failed_row = row.key;
	}
	for (const KeyValue<Variant, Variant> &row : changed_rows) {
		const Dictionary values = row.value;
		if (err != OK) {
			break;
		}
		if (deleted_rows.has(row.key) || values.is_empty()) {
			continue;
		}
		String assignments;
		Array params;
		for (const KeyValue<Variant, Variant> &value : values) {
			assignments += (assignments.is_empty() ? "" : ", ") + _sqlite_table_file_quote(value.key) + " = ?";
			params.push_back(value.value);
		}
		params.append_array(row.key);
		err = p_database->execute("UPDATE " + table_sql + " SET " + assignments + " WHERE " + where + ";", params);
		r_failed_row = row.key;
	}
	for (int i = 0; err == OK && i < new_rows.size(); i++) {
		const Dictionary values = new_rows[i];
		String names;
		String marks;
		Array params;
		for (const KeyValue<Variant, Variant> &value : values) {
			names += (names.is_empty() ? "" : ", ") + _sqlite_table_file_quote(value.key);
			marks += marks.is_empty() ? "?" : ", ?";
			params.push_back(value.value);
		}
		const String sql = values.is_empty() ? "INSERT INTO " + table_sql + " DEFAULT VALUES;" : vformat("INSERT INTO %s (%s) VALUES (%s);", table_sql, names, marks);
		err = p_database->execute(sql, params);
		r_failed_row = i;
	}
	if (err == OK && own_transaction) {
		err = p_database->commit();
		r_failed_row = Variant();
	}
	if (err != OK) {
		r_message = p_database->get_last_error_message();
		if (own_transaction) {
			p_database->rollback();
		}
		return err;
	}
	r_failed_row = Variant();
	return OK;
}

Vector<String> SQLiteTableFile::get_key_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	Vector<String> keys;
	ERR_FAIL_COND_V(p_database.is_null(), keys);
	PackedStringArray names;
	const TypedArray<Dictionary> info = p_database->query("SELECT name, pk FROM pragma_table_info(?) ORDER BY pk;", varray(p_table));
	for (int i = 0; i < info.size(); i++) {
		const Dictionary row = info[i];
		names.push_back(String(row["name"]).to_lower());
		if (int64_t(row["pk"]) > 0) {
			keys.push_back(String(row["name"]));
		}
	}
	if (keys.is_empty()) {
		// A column named "rowid" hides the rowid; SQLite has two more names for it.
		for (const String alias : { "rowid", "_rowid_", "oid" }) {
			if (!names.has(alias)) {
				keys.push_back(alias);
				break;
			}
		}
	}
	return keys;
}

PackedStringArray SQLiteTableFile::get_view_names(const Ref<SQLiteDatabase> &p_database) {
	PackedStringArray names;
	ERR_FAIL_COND_V(p_database.is_null(), names);
	const TypedArray<Dictionary> info = p_database->query("SELECT name FROM pragma_table_list WHERE schema = 'main' AND type = 'view' ORDER BY name;");
	for (int i = 0; i < info.size(); i++) {
		names.push_back(String(Dictionary(info[i])["name"]));
	}
	return names;
}

String SQLiteTableFile::_get_path(const Ref<Resource> &p_resource) {
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_resource.ptr());
	if (!database) {
		return String();
	}
	return database->get_path().is_empty() ? database->get_database_path() : database->get_path();
}

Ref<SQLiteDatabase> SQLiteTableFile::_open(const String &p_path, SQLiteDatabase::OpenMode p_mode) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return Ref<SQLiteDatabase>();
	}
	// An own connection per read or write, closed right after: the file stays unlocked for the game and other tools.
	Ref<SQLiteDatabase> connection;
	connection.instantiate();
	return connection->open(p_path, p_mode) == OK ? connection : Ref<SQLiteDatabase>();
}

void SQLiteTableFile::_load() {
	path = _get_path(resource);
	sql_table = String(location.key);
	key_columns.clear();
	sql_names.clear();
	stored = Array();
	failed_row = -1;
	failed_message = String();
	view = false;
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	Array rows;
	const Ref<SQLiteDatabase> connection = _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_valid()) {
		view = SQLiteTableFile::get_view_names(connection).has(sql_table);
		if (!view) {
			key_columns = SQLiteTableFile::get_key_columns(connection, sql_table);
		}
		// pragma_table_info() lists the columns of views too.
		const TypedArray<Dictionary> info = connection->query("SELECT name, type FROM pragma_table_info(?) ORDER BY cid;", varray(sql_table));
		PackedStringArray select;
		PackedStringArray order;
		for (const String &key : key_columns) {
			select.push_back(_sqlite_table_file_quote(key));
			order.push_back(_sqlite_table_file_quote(key));
		}
		for (int i = 0; i < info.size(); i++) {
			const Dictionary column = info[i];
			sql_names.push_back(column["name"]);
			names.push_back(String(column["name"]));
			types.push_back(_sqlite_table_file_type(SQLiteColumn::get_affinity_for_type(column["type"])));
			select.push_back(_sqlite_table_file_quote(column["name"]));
			// The keys order the rows; a view by all its columns.
			if (key_columns.is_empty()) {
				order.push_back(itos(i + 1));
			}
		}
		const String order_sql = order.is_empty() ? String() : " ORDER BY " + String(", ").join(order);
		Ref<SQLiteStatement> statement = connection->prepare(vformat("SELECT %s FROM %s%s;", String(", ").join(select), _sqlite_table_file_quote(sql_table), order_sql));
		while (statement.is_valid() && statement->step() == SQLiteStatement::STEP_RESULT_ROW) {
			Array row;
			Dictionary record;
			for (int i = 0; i < statement->get_column_count(); i++) {
				const Variant value = statement->get_column_value(i);
				row.push_back(value);
				const int column = i - (int)key_columns.size();
				if (column >= 0 && value.get_type() != Variant::NIL) {
					record[sql_names[column]] = value;
					// SQLite types are dynamic: a column with a value of another type keeps the values as they are.
					if (types[column] != Variant::NIL && value.get_type() != types[column]) {
						types[column] = Variant::NIL;
					}
				}
			}
			stored.push_back(row);
			rows.push_back(record);
		}
		statement.unref();
		connection->close();
		read_time = FileAccess::get_modified_time(path);
	}
	_fill(names, types, rows);
}

void SQLiteTableFile::_get_changes(Dictionary &r_updates, PackedInt32Array &r_deleted, Array &r_inserts) const {
	const int keys = key_columns.size();
	LocalVector<uint8_t> present;
	present.resize_initialized(stored.size());
	LocalVector<int> columns;
	for (const String &sql_name : sql_names) {
		columns.push_back(table->find_column(sql_name));
	}
	for (int row = 0; row < table->get_row_count(); row++) {
		const int offset = origin[row];
		if (offset < 0 || offset >= stored.size()) {
			Dictionary inserted;
			for (uint32_t i = 0; i < columns.size(); i++) {
				if (columns[i] >= 0 && table->has_cell(row, columns[i])) {
					inserted[sql_names[i]] = table->get_cell(row, columns[i]);
				}
			}
			r_inserts.push_back(inserted);
			continue;
		}
		present[offset] = 1;
		const Array stored_row = stored[offset];
		Dictionary changed;
		for (uint32_t i = 0; i < columns.size(); i++) {
			const Variant value = columns[i] >= 0 && table->has_cell(row, columns[i]) ? table->get_cell(row, columns[i]) : Variant();
			const Variant old_value = stored_row[keys + i];
			if (value.get_type() != old_value.get_type() || value != old_value) {
				changed[sql_names[i]] = value;
			}
		}
		if (!changed.is_empty()) {
			r_updates[stored_row.slice(0, keys)] = changed;
		}
	}
	for (int offset = 0; offset < stored.size(); offset++) {
		if (!present[offset]) {
			r_deleted.push_back(offset);
		}
	}
}

bool SQLiteTableFile::has_changes() const {
	Dictionary updates;
	PackedInt32Array deleted;
	Array inserts;
	_get_changes(updates, deleted, inserts);
	return !updates.is_empty() || !deleted.is_empty() || !inserts.is_empty();
}

Error SQLiteTableFile::save_tables(const String &p_path, const Vector<Ref<DataFileTable>> &p_tables, String &r_message, String &r_failed_table) {
	r_message = String();
	r_failed_table = String();
	const Ref<SQLiteDatabase> connection = _open(p_path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	if (connection.is_null()) {
		r_message = TTR("The database can't be opened for writing.");
		return ERR_CANT_OPEN;
	}
	Error err = connection->begin_transaction();
	if (err == OK) {
		// Foreign keys are checked at COMMIT: the tables are written in any order.
		err = connection->execute("PRAGMA defer_foreign_keys = ON;");
	}
	for (const Ref<DataFileTable> &opened : p_tables) {
		SQLiteTableFile *file = Object::cast_to<SQLiteTableFile>(opened.ptr());
		if (err != OK || !file) {
			break;
		}
		err = file->save_changes(r_message, connection);
		r_failed_table = err != OK ? opened->get_location().name : r_failed_table;
	}
	if (err == OK) {
		err = connection->commit();
	}
	if (err != OK) {
		if (r_message.is_empty()) {
			r_message = connection->get_last_error_message();
		}
		if (connection->is_in_transaction()) {
			connection->rollback();
		}
	}
	connection->close();
	if (err == OK) {
		for (const Ref<DataFileTable> &opened : p_tables) {
			SQLiteTableFile *file = Object::cast_to<SQLiteTableFile>(opened.ptr());
			if (file) {
				file->discard_changes();
			}
		}
	}
	return err;
}

Error SQLiteTableFile::save_changes(String &r_message, const Ref<SQLiteDatabase> &p_connection) {
	r_message = String();
	Dictionary updates;
	PackedInt32Array deleted;
	Array inserts;
	_get_changes(updates, deleted, inserts);
	if (updates.is_empty() && deleted.is_empty() && inserts.is_empty()) {
		return OK;
	}
	const Ref<SQLiteDatabase> connection = p_connection.is_valid() ? p_connection : _open(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	ERR_FAIL_COND_V_MSG(connection.is_null(), ERR_CANT_OPEN, vformat("Can't open the database \"%s\".", path));
	Dictionary deletes;
	for (int offset : deleted) {
		deletes[Array(stored[offset]).slice(0, key_columns.size())] = true;
	}
	Array changes;
	changes.push_back(updates);
	changes.push_back(deletes);
	changes.push_back(inserts);
	Variant failed;
	const Error err = SQLiteTableFile::apply_changes(connection, sql_table, key_columns, changes, failed, r_message);
	if (!p_connection.is_valid()) {
		connection->close();
	}
	if (err != OK) {
		// The failed row: a stored row by its key, a new row by its number among the new rows.
		failed_row = -1;
		int new_rows = 0;
		for (int row = 0; row < table->get_row_count() && failed.get_type() != Variant::NIL; row++) {
			const bool is_new = origin[row] < 0 || origin[row] >= stored.size();
			if (failed.get_type() == Variant::ARRAY ? (!is_new && Array(stored[origin[row]]).slice(0, key_columns.size()) == Array(failed)) : (is_new && new_rows++ == int(failed))) {
				failed_row = row;
				break;
			}
		}
		failed_message = r_message;
		table->emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
		return err;
	}
	if (!p_connection.is_valid()) {
		reload();
	}
	return OK;
}

void SQLiteTableFile::discard_changes() {
	reload();
}

Variant SQLiteTableFile::get_undo_snapshot() {
	Dictionary snapshot;
	snapshot["rows"] = table->get_rows();
	snapshot["origin"] = PackedInt32Array(origin);
	return snapshot;
}

bool SQLiteTableFile::restore_undo_snapshot(const Variant &p_snapshot) {
	const Dictionary snapshot = p_snapshot;
	ERR_FAIL_COND_V(!snapshot.has("rows") || !snapshot.has("origin"), false);
	loading = true;
	table->set_rows(snapshot["rows"]);
	origin.clear();
	for (int offset : PackedInt32Array(snapshot["origin"])) {
		origin.push_back(offset);
	}
	failed_row = -1;
	table->emit_changed();
	loading = false;
	return true;
}

bool SQLiteTableFile::is_outdated() const {
	return read_time != 0 && FileAccess::exists(path) && FileAccess::get_modified_time(path) != read_time;
}

bool SQLiteTableFile::is_column_read_only(int p_column) const {
	const String column_name = table->get_column_name(p_column);
	return view || key_columns.has(column_name) || !sql_names.has(column_name);
}

DataFileTable::CellState SQLiteTableFile::get_cell_state(int p_row, int p_column) const {
	const CellState state = DataFileTable::get_cell_state(p_row, p_column);
	if (state != CELL_STATE_NONE || p_row >= (int)origin.size()) {
		return state;
	}
	if (p_row == failed_row) {
		return CELL_STATE_INVALID;
	}
	const int offset = origin[p_row];
	if (offset < 0 || offset >= stored.size()) {
		return CELL_STATE_MODIFIED;
	}
	const int index = sql_names.find(String(table->get_column_name(p_column)));
	if (index < 0) {
		return CELL_STATE_NONE;
	}
	const Variant value = table->has_cell(p_row, p_column) ? table->get_cell(p_row, p_column) : Variant();
	const Variant old_value = Array(stored[offset])[key_columns.size() + index];
	return value.get_type() != old_value.get_type() || value != old_value ? CELL_STATE_MODIFIED : CELL_STATE_NONE;
}

String SQLiteTableFile::get_cell_message(int p_row, int p_column) const {
	const String message = DataFileTable::get_cell_message(p_row, p_column);
	if (!message.is_empty()) {
		return message;
	}
	switch (get_cell_state(p_row, p_column)) {
		case CELL_STATE_INVALID:
			return failed_message;
		case CELL_STATE_MODIFIED:
			return TTR("Not saved yet.");
		default:
			return String();
	}
}
