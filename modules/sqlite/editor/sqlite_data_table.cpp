/**************************************************************************/
/*  sqlite_data_table.cpp                                                 */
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

#include "sqlite_data_table.h"

#include "../sqlite_column.h"
#include "../sqlite_statement.h"
#include "database_editor.h"

#include "core/io/file_access.h"

// Identifiers are quoted; values are always bound parameters.
static String _sqlite_data_table_quote(const String &p_identifier) {
	return "\"" + p_identifier.replace("\"", "\"\"") + "\"";
}

static Variant::Type _sqlite_data_table_type(SQLiteColumn::Affinity p_affinity) {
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

void SQLiteDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<SQLiteDatabase> database = p_resource;
	if (database.is_null()) {
		return;
	}
	const Ref<SQLiteDatabase> connection = _open(_get_path(p_resource), SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_null()) {
		return;
	}
	PackedStringArray names = connection->get_table_names();
	names.append_array(DatabaseEditor::get_view_names(connection));
	for (const String &table_name : names) {
		Location found;
		found.kind = SNAME("sqlite");
		found.key = table_name;
		found.name = table_name;
		const TypedArray<Dictionary> count = connection->query("SELECT COUNT(*) AS n FROM " + _sqlite_data_table_quote(table_name) + ";");
		found.row_count = count.is_empty() ? 0 : int(Dictionary(count[0])["n"]);
		r_locations.push_back(found);
	}
	connection->close();
}

String SQLiteDataTable::_get_path(const Ref<Resource> &p_resource) {
	const SQLiteDatabase *database = Object::cast_to<SQLiteDatabase>(p_resource.ptr());
	if (!database) {
		return String();
	}
	return database->get_path().is_empty() ? database->get_database_path() : database->get_path();
}

Ref<SQLiteDatabase> SQLiteDataTable::_open(const String &p_path, SQLiteDatabase::OpenMode p_mode) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return Ref<SQLiteDatabase>();
	}
	// An own connection per read or write, closed right after: the file stays unlocked for the game and other tools.
	Ref<SQLiteDatabase> connection;
	connection.instantiate();
	return connection->open(p_path, p_mode) == OK ? connection : Ref<SQLiteDatabase>();
}

void SQLiteDataTable::_load() {
	// The pending edits stay across reloads (a hint schema, `changed`) while the file is unchanged.
	const String new_path = _get_path(resource);
	if (new_path != path || String(location.key) != table || is_outdated()) {
		_clear_changes();
	}
	path = new_path;
	table = String(location.key);
	blocks.clear();
	block_order.clear();
	key_columns.clear();
	sql_names.clear();
	stored_columns.clear();
	stored_rows = 0;
	view = false;
	TypedArray<DataTableColumn> fields;
	const Ref<SQLiteDatabase> connection = _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_valid()) {
		view = DatabaseEditor::get_view_names(connection).has(table);
		if (!view) {
			key_columns = DatabaseEditor::get_key_columns(connection, table);
		}
		// pragma_table_info() lists the columns of views too.
		const TypedArray<Dictionary> info = connection->query("SELECT name, type FROM pragma_table_info(?) ORDER BY cid;", varray(table));
		for (int i = 0; i < info.size(); i++) {
			const Dictionary row = info[i];
			sql_names.push_back(row["name"]);
			stored_columns.push_back(i);
			fields.push_back(_make_field(String(row["name"]), _sqlite_data_table_type(SQLiteColumn::get_affinity_for_type(row["type"]))));
		}
		const TypedArray<Dictionary> count = connection->query("SELECT COUNT(*) AS n FROM " + _sqlite_data_table_quote(table) + ";");
		stored_rows = count.is_empty() ? 0 : int(Dictionary(count[0])["n"]);
		connection->close();
		read_time = FileAccess::get_modified_time(path);
	}
	_set_columns(fields);
}

int SQLiteDataTable::_get_offset(int p_row) const {
	if (p_row >= stored_rows - (int)deleted.size()) {
		return -1;
	}
	// The number of deleted offsets before the row's offset: the first `j` with deleted[j] - j > p_row (the
	// stored rows before deleted[j] that are not deleted).
	int low = 0;
	int high = (int)deleted.size();
	while (low < high) {
		const int mid = (low + high) / 2;
		if (deleted[mid] - mid > p_row) {
			high = mid;
		} else {
			low = mid + 1;
		}
	}
	return p_row + low;
}

Array SQLiteDataTable::_get_stored_row(int p_offset) const {
	const int block = p_offset / BLOCK_ROWS;
	if (!blocks.has(block)) {
		if ((int)block_order.size() >= MAX_BLOCKS) {
			blocks.erase(block_order[0]);
			block_order.remove_at(0);
		}
		Array block_rows;
		const Ref<SQLiteDatabase> connection = _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
		if (connection.is_valid()) {
			PackedStringArray select;
			PackedStringArray order;
			for (const String &key : key_columns) {
				select.push_back(_sqlite_data_table_quote(key));
				order.push_back(_sqlite_data_table_quote(key));
			}
			for (const String &column_name : sql_names) {
				select.push_back(_sqlite_data_table_quote(column_name));
			}
			// The keys order the rows, so blocks neither repeat nor skip rows; a view by all its columns.
			for (int i = 0; order.is_empty() && i < (int)sql_names.size(); i++) {
				order.push_back(itos(i + 1));
			}
			const String order_sql = order.is_empty() ? String() : " ORDER BY " + String(", ").join(order);
			Ref<SQLiteStatement> statement = connection->prepare(vformat("SELECT %s FROM %s%s LIMIT ?1 OFFSET ?2;", String(", ").join(select), _sqlite_data_table_quote(table), order_sql));
			if (statement.is_valid() && statement->bind_values(varray(BLOCK_ROWS, int64_t(block) * BLOCK_ROWS)) == OK) {
				while (statement->step() == SQLiteStatement::STEP_RESULT_ROW) {
					Array row;
					for (int i = 0; i < statement->get_column_count(); i++) {
						row.push_back(statement->get_column_value(i));
					}
					block_rows.push_back(row);
				}
			}
			statement.unref();
			connection->close();
		}
		blocks[block] = block_rows;
		block_order.push_back(block);
	}
	const Array &block_rows = blocks[block];
	const int index = p_offset % BLOCK_ROWS;
	return index < block_rows.size() ? Array(block_rows[index]) : Array();
}

Array SQLiteDataTable::_get_key(int p_offset) const {
	const Array row = _get_stored_row(p_offset);
	return row.slice(0, MIN(row.size(), (int)key_columns.size()));
}

bool SQLiteDataTable::_get_value(int p_row, int p_column, Variant &r_value) const {
	const int offset = _get_offset(p_row);
	const String &column_name = sql_names[p_column];
	if (offset < 0) {
		r_value = Dictionary(inserts[p_row - (stored_rows - (int)deleted.size())]).get(column_name, Variant());
	} else {
		const Variant *pending = updates.getptr(_get_key(offset));
		if (pending && Dictionary(*pending).has(column_name)) {
			r_value = Dictionary(*pending)[column_name];
		} else {
			const Array row = _get_stored_row(offset);
			const int index = key_columns.size() + stored_columns[p_column];
			r_value = stored_columns[p_column] >= 0 && index < row.size() ? row[index] : Variant();
		}
	}
	return r_value.get_type() != Variant::NIL;
}

Variant SQLiteDataTable::_get_cell(int p_row, int p_column) const {
	Variant value;
	_get_value(p_row, p_column, value);
	return value;
}

bool SQLiteDataTable::_has_cell(int p_row, int p_column) const {
	Variant value;
	return _get_value(p_row, p_column, value);
}

void SQLiteDataTable::_set_value(int p_row, int p_column, const Variant &p_value) {
	ERR_FAIL_COND_MSG(view, "A view is read only.");
	ERR_FAIL_COND_MSG(stored_columns[p_column] < 0, "The column is not in the database: add it with SQL.");
	const int offset = _get_offset(p_row);
	if (offset < 0) {
		Dictionary inserted = inserts[p_row - (stored_rows - (int)deleted.size())];
		inserted[sql_names[p_column]] = p_value;
		return;
	}
	const Array key = _get_key(offset);
	if (!updates.has(key)) {
		updates[key] = Dictionary();
	}
	Dictionary updated = updates[key];
	updated[sql_names[p_column]] = p_value;
}

void SQLiteDataTable::_insert_rows(int p_row, int p_count) {
	ERR_FAIL_COND_MSG(view, "A view is read only.");
	// After the stored rows: the database orders the rows by key.
	ERR_FAIL_COND_MSG(p_row != _get_source_row_count(), "New rows of a database table are added at its end only.");
	for (int i = 0; i < p_count; i++) {
		inserts.push_back(Dictionary());
	}
}

void SQLiteDataTable::_remove_rows(int p_row, int p_count) {
	ERR_FAIL_COND_MSG(view, "A view is read only.");
	const int visible = stored_rows - (int)deleted.size();
	// New rows: they follow the stored rows.
	for (int row = MAX(p_row, visible); row < p_row + p_count; row++) {
		inserts.remove_at(MAX(p_row, visible) - visible);
	}
	// Stored rows: their offsets ascend, merged into `deleted` once.
	LocalVector<int> removed;
	for (int row = p_row; row < MIN(p_row + p_count, visible); row++) {
		removed.push_back(_get_offset(row));
		if (!updates.is_empty()) {
			updates.erase(_get_key(removed[removed.size() - 1]));
		}
	}
	if (removed.is_empty()) {
		return;
	}
	LocalVector<int> merged;
	merged.reserve(deleted.size() + removed.size());
	uint32_t from_deleted = 0;
	uint32_t from_removed = 0;
	while (from_deleted < deleted.size() || from_removed < removed.size()) {
		const bool take_deleted = from_removed >= removed.size() || (from_deleted < deleted.size() && deleted[from_deleted] < removed[from_removed]);
		merged.push_back(take_deleted ? deleted[from_deleted++] : removed[from_removed++]);
	}
	deleted = merged;
}

void SQLiteDataTable::_insert_column(int p_column) {
	if (loading) {
		return;
	}
	// Shown empty; ALTER TABLE adds a column to the database (DatabaseEditor's SQL).
	sql_names.insert(p_column, get_column_name(p_column));
	stored_columns.insert(p_column, -1);
}

void SQLiteDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	sql_names.remove_at(p_column);
	stored_columns.remove_at(p_column);
}

void SQLiteDataTable::_rename_column(int p_column, const StringName &p_name) {
	// Only the title: the edits keep writing the SQL name.
}

PackedInt32Array SQLiteDataTable::_get_sorted_rows(int p_column, SortOrder p_order) const {
	// ORDER BY in the database: the stored rows in the order of the column (NULL last), then the new rows. Not
	// for views (no key orders their rows) and not when pending edits change the column.
	bool edited = false;
	for (const KeyValue<Variant, Variant> &kv : updates) {
		edited = edited || Dictionary(kv.value).has(sql_names[p_column]);
	}
	PackedInt32Array order;
	const Ref<SQLiteDatabase> connection = stored_columns[p_column] < 0 || key_columns.is_empty() || edited ? Ref<SQLiteDatabase>() : _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (connection.is_valid()) {
		PackedStringArray keys;
		for (const String &key : key_columns) {
			keys.push_back(_sqlite_data_table_quote(key));
		}
		const String over = "ORDER BY " + String(", ").join(keys);
		const String column_sql = _sqlite_data_table_quote(sql_names[p_column]);
		const TypedArray<Dictionary> rows = connection->query(vformat("SELECT n FROM (SELECT row_number() OVER (%s) - 1 AS n, %s AS v FROM %s) ORDER BY v IS NULL, v %s, n;", over, column_sql, _sqlite_data_table_quote(table), p_order == SORT_ORDER_DESCENDING ? "DESC" : "ASC"));
		connection->close();
		const LocalVector<int> visible_rows = _get_visible_rows();
		for (int i = 0; i < rows.size(); i++) {
			const int offset = Dictionary(rows[i])["n"];
			if (offset >= 0 && offset < stored_rows && visible_rows[offset] >= 0) {
				order.push_back(visible_rows[offset]);
			}
		}
		for (int i = 0; i < inserts.size(); i++) {
			order.push_back(stored_rows - (int)deleted.size() + i);
		}
	}
	if (order.size() != get_row_count()) {
		return EditorDataTable::_get_sorted_rows(p_column, p_order); // Not stored yet, or the file changed.
	}
	return order;
}

LocalVector<int> SQLiteDataTable::_get_visible_rows() const {
	// The visible row of each stored offset (-1: deleted), with one pass over `deleted`.
	LocalVector<int> visible_rows;
	visible_rows.resize(stored_rows);
	uint32_t next_deleted = 0;
	for (int offset = 0; offset < stored_rows; offset++) {
		const bool removed = next_deleted < deleted.size() && deleted[next_deleted] == offset;
		visible_rows[offset] = removed ? -1 : offset - (int)next_deleted;
		next_deleted += removed ? 1 : 0;
	}
	return visible_rows;
}

bool SQLiteDataTable::find_rows(const String &p_text, int p_column, PackedInt32Array &r_rows) const {
	// LIKE in the database (case-insensitive for ASCII letters) instead of reading every block on the main thread.
	// Pending values are matched in memory: an updated row by its key, the new rows here.
	const String pattern = "%" + p_text.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + "%";
	const auto matches = [&](const Dictionary &p_values) {
		for (int column = 0; column < (int)sql_names.size(); column++) {
			const Variant *value = (p_column < 0 || column == p_column) ? p_values.getptr(sql_names[column]) : nullptr;
			if (value && value->get_type() != Variant::NIL && value->stringify().containsn(p_text)) {
				return true;
			}
		}
		return false;
	};
	PackedStringArray conditions;
	PackedStringArray order;
	Array binds;
	binds.push_back(pattern);
	for (int column = 0; column < (int)sql_names.size(); column++) {
		if (stored_columns[column] >= 0) {
			if (p_column < 0 || column == p_column) {
				conditions.push_back(_sqlite_data_table_quote(sql_names[column]) + " LIKE ?1 ESCAPE '\\'");
			}
			if (key_columns.is_empty()) {
				order.push_back(_sqlite_data_table_quote(sql_names[column])); // A view: by all columns, like the blocks.
			}
		}
	}
	for (const String &key : key_columns) {
		order.push_back(_sqlite_data_table_quote(key));
	}
	for (const KeyValue<Variant, Variant> &kv : updates) {
		const Array key = kv.key;
		if (!matches(kv.value) || key.size() != key_columns.size()) {
			continue;
		}
		PackedStringArray equal;
		for (int i = 0; i < key.size(); i++) {
			binds.push_back(key[i]);
			equal.push_back(vformat("%s IS ?%d", _sqlite_data_table_quote(key_columns[i]), binds.size()));
		}
		conditions.push_back("(" + String(" AND ").join(equal) + ")");
	}
	const Ref<SQLiteDatabase> connection = conditions.is_empty() || order.is_empty() ? Ref<SQLiteDatabase>() : _open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	Ref<SQLiteStatement> statement = connection.is_valid() ? connection->prepare(vformat("SELECT \"__truely_row\" FROM (SELECT row_number() OVER (ORDER BY %s) - 1 AS \"__truely_row\", * FROM %s) WHERE %s ORDER BY 1;", String(", ").join(order), _sqlite_data_table_quote(table), String(" OR ").join(conditions))) : Ref<SQLiteStatement>();
	if (connection.is_valid() && (statement.is_null() || statement->bind_values(binds) != OK)) {
		connection->close();
		return false; // The grid reads the cells.
	}
	r_rows.clear();
	const LocalVector<int> visible_rows = _get_visible_rows();
	while (statement.is_valid() && statement->step() == SQLiteStatement::STEP_RESULT_ROW) {
		const int offset = statement->get_column_value(0);
		if (offset >= 0 && offset < stored_rows && visible_rows[offset] >= 0) {
			r_rows.push_back(visible_rows[offset]);
		}
	}
	statement.unref();
	if (connection.is_valid()) {
		connection->close();
	}
	for (int i = 0; i < inserts.size(); i++) {
		if (matches(inserts[i])) {
			r_rows.push_back(stored_rows - (int)deleted.size() + i);
		}
	}
	return true;
}

Error SQLiteDataTable::save_changes(String &r_message, const Ref<SQLiteDatabase> &p_connection) {
	r_message = String();
	if (!has_changes()) {
		return OK;
	}
	const Ref<SQLiteDatabase> connection = p_connection.is_valid() ? p_connection : _open(path, SQLiteDatabase::OPEN_MODE_READ_WRITE);
	ERR_FAIL_COND_V_MSG(connection.is_null(), ERR_CANT_OPEN, vformat("Can't open the database \"%s\".", path));
	Dictionary deletes;
	for (int offset : deleted) {
		deletes[_get_key(offset)] = true;
	}
	Array changes;
	changes.push_back(updates);
	changes.push_back(deletes);
	changes.push_back(inserts);
	Variant failed;
	const Error err = DatabaseEditor::apply_changes(connection, table, key_columns, changes, failed, r_message);
	if (p_connection.is_valid()) {
		// In the caller's transaction: it commits and then calls discard_changes(), or rolls back.
		if (err != OK) {
			failed_row = failed;
			failed_message = r_message;
			emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
		}
		return err;
	}
	connection->close();
	if (err != OK) {
		failed_row = failed;
		failed_message = r_message;
		emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
		return err;
	}
	_clear_changes();
	reload();
	return OK;
}

void SQLiteDataTable::_clear_changes() {
	updates.clear();
	deleted.clear();
	inserts = Array();
	failed_row = Variant();
	failed_message = String();
}

void SQLiteDataTable::discard_changes() {
	_clear_changes();
	reload();
}

Variant SQLiteDataTable::get_undo_snapshot() const {
	PackedInt32Array deleted_offsets;
	for (int offset : deleted) {
		deleted_offsets.push_back(offset);
	}
	Array snapshot;
	snapshot.push_back(updates.duplicate(true));
	snapshot.push_back(deleted_offsets);
	snapshot.push_back(inserts.duplicate(true));
	return snapshot;
}

bool SQLiteDataTable::restore_undo_snapshot(const Variant &p_snapshot) {
	const Array snapshot = p_snapshot;
	ERR_FAIL_COND_V(snapshot.size() != 3, false);
	_clear_changes();
	updates = Dictionary(snapshot[0]).duplicate(true);
	for (int offset : PackedInt32Array(snapshot[1])) {
		deleted.push_back(offset);
	}
	inserts = Array(snapshot[2]).duplicate(true);
	reload();
	return true;
}

bool SQLiteDataTable::is_outdated() const {
	return read_time != 0 && FileAccess::exists(path) && FileAccess::get_modified_time(path) != read_time;
}

bool SQLiteDataTable::is_column_read_only(int p_column) const {
	return view || key_columns.has(sql_names[p_column]);
}

EditorDataTable::CellState SQLiteDataTable::get_cell_state(int p_row, int p_column) const {
	const CellState state = EditorDataTable::get_cell_state(p_row, p_column);
	if (state != CELL_STATE_NONE) {
		return state;
	}
	const int offset = _get_offset(p_row);
	const int insert = offset < 0 ? p_row - (stored_rows - (int)deleted.size()) : -1;
	const Variant row_id = offset < 0 ? Variant(insert) : Variant(_get_key(offset));
	if (failed_row.get_type() != Variant::NIL && failed_row == row_id) {
		return CELL_STATE_INVALID;
	}
	if (offset < 0) {
		return CELL_STATE_MODIFIED;
	}
	const Variant *pending = updates.getptr(row_id);
	return pending && Dictionary(*pending).has(sql_names[p_column]) ? CELL_STATE_MODIFIED : CELL_STATE_NONE;
}

String SQLiteDataTable::get_cell_message(int p_row, int p_column) const {
	const String message = EditorDataTable::get_cell_message(p_row, p_column);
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
