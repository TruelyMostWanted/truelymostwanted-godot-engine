/**************************************************************************/
/*  sqlite_database_dock_rows.cpp                                         */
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

#include "sqlite_database_dock_rows.h"

#include "../sqlite_column.h"
#include "../sqlite_statement.h"
#include "sqlite_database_dock_schema.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"

static Variant::Type _dock_rows_type(SQLiteColumn::Affinity p_affinity) {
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

void SQLiteDatabaseDockRows::_bind_methods() {
}

Vector<String> SQLiteDatabaseDockRows::get_key_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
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

Ref<SQLiteDatabase> SQLiteDatabaseDockRows::open_connection(const String &p_path, SQLiteDatabase::OpenMode p_mode) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return Ref<SQLiteDatabase>();
	}
	// An own connection per read or write, closed right after: the file stays unlocked for the game and other tools.
	Ref<SQLiteDatabase> connection;
	connection.instantiate();
	return connection->open(p_path, p_mode) == OK ? connection : Ref<SQLiteDatabase>();
}

SQLiteDatabaseDockRows::Access SQLiteDatabaseDockRows::check_access(const String &p_path) {
	Access access;
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return access;
	}
	// Opened here, not through open_connection(): the message of a failed open names the reason (#877 O8).
	Ref<SQLiteDatabase> reader;
	reader.instantiate();
	if (reader->open(p_path, SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
		access.read_error = reader->get_last_error_message();
	} else if (reader->query("SELECT count(*) AS n FROM sqlite_master;").is_empty()) {
		access.read_error = reader->get_last_error_message();
	}
	reader->close();
	if (!access.read_error.is_empty()) {
		access.write_error = access.read_error;
		return access;
	}
	// The write lock is taken and given back at once: a write-protected file or another writer refuses it (#877 O9, O10).
	if (FileAccess::get_read_only_attribute(p_path)) {
		access.write_error = TTR("The file is read-only.");
		return access;
	}
	Ref<SQLiteDatabase> writer;
	writer.instantiate();
	if (writer->open(p_path, SQLiteDatabase::OPEN_MODE_READ_WRITE) != OK) {
		access.write_error = writer->get_last_error_message();
	} else if (writer->execute("BEGIN IMMEDIATE;") != OK) {
		access.write_error = writer->get_last_error_message();
	} else {
		writer->execute("ROLLBACK;");
	}
	writer->close();
	return access;
}

void SQLiteDatabaseDockRows::_changed() {
	pending_count = -1;
	if (changed_callback.is_valid()) {
		changed_callback.call();
	}
}

void SQLiteDatabaseDockRows::_rows_inserted(int p_row, int p_count) {
	if (applying) {
		return;
	}
	for (int i = 0; i < p_count; i++) {
		origin.insert(p_row, -1);
	}
}

void SQLiteDatabaseDockRows::_rows_removed(int p_row, int p_count) {
	if (applying) {
		return;
	}
	for (int i = 0; i < p_count && p_row < (int)origin.size(); i++) {
		origin.remove_at(p_row);
	}
}

uint64_t SQLiteDatabaseDockRows::get_change_mark(const String &p_path) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return 0;
	}
	uint64_t mark = hash_murmur3_one_64(file->get_length(), HASH_MURMUR3_SEED);
	mark = (mark << 32) | hash_murmur3_one_64(FileAccess::get_modified_time(p_path), uint32_t(mark));
	file->seek(24); // The file change counter of the SQLite header.
	uint32_t changes = hash_murmur3_one_32(file->get_32(), uint32_t(mark));
	const String wal = p_path + "-wal"; // In WAL mode other programs write into this file first.
	if (FileAccess::exists(wal)) {
		changes = hash_murmur3_one_64(FileAccess::get_modified_time(wal), changes);
		changes = hash_murmur3_one_64(FileAccess::get_size(wal), changes);
	}
	return MAX(mark ^ changes, uint64_t(1));
}

Error SQLiteDatabaseDockRows::load(const String &p_path, const String &p_table) {
	path = p_path;
	sql_table = p_table;
	change_mark = get_change_mark(p_path);
	key_columns.clear();
	sql_names.clear();
	read_only_columns.clear();
	affinities.clear();
	stored = Array();
	origin.clear();
	undo_stack.clear();
	redo_stack.clear();
	failed_row = -1;
	failed_message = String();
	view = false;
	loaded = false;
	pending_count = -1;

	applying = true;
	if (table.is_valid()) {
		table->disconnect(SNAME("rows_inserted"), callable_mp(this, &SQLiteDatabaseDockRows::_rows_inserted));
		table->disconnect(SNAME("rows_removed"), callable_mp(this, &SQLiteDatabaseDockRows::_rows_removed));
	}
	table.instantiate();

	LocalVector<Variant::Type> types;
	TypedArray<Dictionary> records;
	const Ref<SQLiteDatabase> connection = open_connection(path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	Error err = ERR_CANT_OPEN;
	if (connection.is_valid() && (connection->has_table(sql_table) || SQLiteDatabaseDockSchema::get_view_names(connection).has(sql_table))) {
		err = OK;
		view = SQLiteDatabaseDockSchema::get_view_names(connection).has(sql_table);
		if (!view) {
			key_columns = get_key_columns(connection, sql_table);
		}
		// pragma_table_info() lists the columns of views too.
		const TypedArray<Dictionary> info = connection->query("SELECT name, type FROM pragma_table_info(?) ORDER BY cid;", varray(sql_table));
		PackedStringArray select;
		PackedStringArray order;
		for (const String &key : key_columns) {
			select.push_back(SQLiteDatabaseDockSchema::quote(key));
			order.push_back(SQLiteDatabaseDockSchema::quote(key));
		}
		for (int i = 0; i < info.size(); i++) {
			const Dictionary column = info[i];
			sql_names.push_back(column["name"]);
			affinities.push_back(SQLiteColumn::get_affinity_for_type(column["type"]));
			types.push_back(_dock_rows_type(affinities[affinities.size() - 1]));
			select.push_back(SQLiteDatabaseDockSchema::quote(column["name"]));
			if (key_columns.is_empty()) {
				order.push_back(itos(i + 1)); // A view: by all its columns.
			}
		}
		if (!view) {
			// Rows in the order they were inserted (`sqlite-dock-rows.png`): by rowid, unless the table has none.
			const TypedArray<Dictionary> list = connection->query("SELECT wr FROM pragma_table_list WHERE schema = 'main' AND name = ?;", varray(sql_table));
			const bool without_rowid = !list.is_empty() && int64_t(Dictionary(list[0]).get("wr", 0)) != 0;
			for (const String alias : { "rowid", "_rowid_", "oid" }) {
				bool shadowed = false;
				for (const String &name : sql_names) {
					shadowed = shadowed || name.to_lower() == alias;
				}
				if (!without_rowid && !shadowed) {
					order.clear();
					order.push_back(alias);
					break;
				}
			}
		}
		const String order_sql = order.is_empty() ? String() : " ORDER BY " + String(", ").join(order);
		Ref<SQLiteStatement> statement = connection->prepare(vformat("SELECT %s FROM %s%s;", String(", ").join(select), SQLiteDatabaseDockSchema::quote(sql_table), order_sql));
		const int keys = key_columns.size();
		while (statement.is_valid() && statement->step() == SQLiteStatement::STEP_RESULT_ROW) {
			Array row;
			Dictionary record;
			for (int i = 0; i < statement->get_column_count(); i++) {
				const Variant value = statement->get_column_value(i);
				row.push_back(value);
				const int column = i - keys;
				if (column >= 0 && value.get_type() != Variant::NIL) {
					record[sql_names[column]] = value;
					// SQLite types are dynamic: a column with a value of another type shows its values as they are.
					if (types[column] != Variant::NIL && value.get_type() != types[column]) {
						types[column] = Variant::NIL;
					}
				}
			}
			stored.push_back(row);
			records.push_back(record);
		}
		statement.unref();
		connection->close();
	}

	for (uint32_t i = 0; i < sql_names.size(); i++) {
		table->add_column(sql_names[i], types[i]);
		read_only_columns.push_back(types[i] == Variant::PACKED_BYTE_ARRAY);
	}
	table->set_rows(records);
	for (int i = 0; i < table->get_row_count(); i++) {
		origin.push_back(i);
	}
	table->connect(SNAME("rows_inserted"), callable_mp(this, &SQLiteDatabaseDockRows::_rows_inserted));
	table->connect(SNAME("rows_removed"), callable_mp(this, &SQLiteDatabaseDockRows::_rows_removed));
	applying = false;
	loaded = err == OK;
	_changed();
	return err;
}

bool SQLiteDatabaseDockRows::is_key_column(int p_column) const {
	return p_column >= 0 && p_column < (int)sql_names.size() && key_columns.has(sql_names[p_column]);
}

bool SQLiteDatabaseDockRows::is_column_editable(int p_column) const {
	return !view && p_column >= 0 && p_column < (int)read_only_columns.size() && !read_only_columns[p_column];
}

bool SQLiteDatabaseDockRows::is_cell_editable(int p_row, int p_column) const {
	if (!is_column_editable(p_column)) {
		return false;
	}
	if (is_key_column(p_column)) {
		return p_row >= 0 && p_row < (int)origin.size() && origin[p_row] < 0;
	}
	return true;
}

void SQLiteDatabaseDockRows::_write_cell(int p_row, int p_column, const Variant &p_value, bool p_present) {
	applying = true;
	if (p_present) {
		table->set_cell(p_row, p_column, p_value);
	} else {
		table->erase_cell(p_row, p_column);
	}
	applying = false;
}

void SQLiteDatabaseDockRows::_apply_step(const Step &p_step, bool p_forward) {
	// KIND_INSERT forward and KIND_REMOVE backward put the row in; the others take it out.
	switch (p_step.kind) {
		case Step::KIND_CELL: {
			_write_cell(p_step.row, p_step.column, p_forward ? p_step.new_value : p_step.old_value, p_forward ? p_step.new_present : p_step.old_present);
		} break;
		case Step::KIND_INSERT:
		case Step::KIND_REMOVE: {
			const bool put_in = (p_step.kind == Step::KIND_INSERT) == p_forward;
			applying = true;
			if (put_in) {
				table->insert_row(p_step.row, p_step.values);
				origin.insert(p_step.row, p_step.kind == Step::KIND_REMOVE ? p_step.origin : -1);
			} else {
				table->remove_rows(p_step.row, 1);
				origin.remove_at(p_step.row);
			}
			applying = false;
		} break;
	}
}

void SQLiteDatabaseDockRows::_do_action(const Action &p_action) {
	if (p_action.is_empty()) {
		return;
	}
	undo_stack.push_back(p_action);
	if (undo_stack.size() > MAX_UNDO_ACTIONS) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	failed_row = -1;
	_changed();
}

String SQLiteDatabaseDockRows::convert_value(int p_column, const Variant &p_value, Variant &r_value) const {
	r_value = p_value;
	if (p_value.get_type() == Variant::NIL || p_column < 0 || p_column >= int(affinities.size())) {
		return String();
	}
	const String text = p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME ? String(p_value).strip_edges() : String();
	const bool is_text = p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME;
	switch (affinities[p_column]) {
		case SQLiteColumn::AFFINITY_INTEGER: {
			if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::BOOL) {
				r_value = int64_t(p_value);
				return String();
			}
			if (p_value.get_type() == Variant::FLOAT && double(p_value) == Math::floor(double(p_value))) {
				r_value = int64_t(double(p_value));
				return String();
			}
			if (is_text && text.is_valid_int()) {
				r_value = text.to_int();
				return String();
			}
			return vformat(TTR("\"%s\" is not a whole number: the column \"%s\" is INTEGER. Nothing was changed."), is_text ? String(p_value) : p_value.stringify(), sql_names[p_column]);
		}
		case SQLiteColumn::AFFINITY_REAL: {
			if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
				r_value = double(p_value);
				return String();
			}
			if (is_text && (text.is_valid_float() || text.is_valid_int())) {
				r_value = text.to_float();
				return String();
			}
			return vformat(TTR("\"%s\" is not a number: the column \"%s\" is REAL. Nothing was changed."), is_text ? String(p_value) : p_value.stringify(), sql_names[p_column]);
		}
		case SQLiteColumn::AFFINITY_TEXT: {
			if (p_value.get_type() != Variant::PACKED_BYTE_ARRAY) {
				r_value = is_text ? String(p_value) : p_value.stringify(); // `42` stays the text "42".
			}
			return String();
		}
		default:
			return String(); // NUMERIC and BLOB columns take any value, as SQLite does.
	}
}

bool SQLiteDatabaseDockRows::set_cell(int p_row, int p_column, const Variant &p_value, bool p_present) {
	ERR_FAIL_COND_V(p_row < 0 || p_row >= table->get_row_count() || p_column < 0 || p_column >= table->get_column_count(), false);
	Variant value = p_value;
	refused_message = p_present ? convert_value(p_column, p_value, value) : String();
	if (!refused_message.is_empty()) {
		return false; // The cell keeps its old value.
	}
	Step step;
	step.kind = Step::KIND_CELL;
	step.row = p_row;
	step.column = p_column;
	step.old_present = table->has_cell(p_row, p_column);
	step.old_value = step.old_present ? table->get_cell(p_row, p_column) : Variant();
	step.new_present = p_present;
	step.new_value = value;
	if (step.old_present == step.new_present && (!step.old_present || (step.old_value.get_type() == step.new_value.get_type() && step.old_value == step.new_value))) {
		return false;
	}
	_apply_step(step, true);
	Action action;
	action.push_back(step);
	_do_action(action);
	return true;
}

bool SQLiteDatabaseDockRows::set_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	ERR_FAIL_COND_V(p_rows.size() != p_columns.size() || p_rows.size() != p_values.size(), false);
	refused_message = String();
	Action action;
	for (int i = 0; i < p_rows.size(); i++) {
		const int row = p_rows[i];
		const int column = p_columns[i];
		if (!is_cell_editable(row, column)) {
			continue;
		}
		Step step;
		step.kind = Step::KIND_CELL;
		step.row = row;
		step.column = column;
		step.old_present = table->has_cell(row, column);
		step.old_value = step.old_present ? table->get_cell(row, column) : Variant();
		Variant value;
		const String refused = convert_value(column, p_values[i], value);
		if (!refused.is_empty()) {
			refused_message = refused; // A pasted value that does not fit is left out; the others are taken.
			continue;
		}
		step.new_present = value.get_type() != Variant::NIL;
		step.new_value = value;
		if (step.old_present == step.new_present && (!step.old_present || (step.old_value.get_type() == step.new_value.get_type() && step.old_value == step.new_value))) {
			continue;
		}
		_apply_step(step, true);
		action.push_back(step);
	}
	_do_action(action);
	return !action.is_empty();
}

int SQLiteDatabaseDockRows::add_row(int p_at) {
	const int at = CLAMP(p_at, 0, table->get_row_count());
	Step step;
	step.kind = Step::KIND_INSERT;
	step.row = at;
	_apply_step(step, true);
	Action action;
	action.push_back(step);
	_do_action(action);
	return at;
}

void SQLiteDatabaseDockRows::duplicate_rows(const PackedInt32Array &p_rows) {
	Vector<int> rows;
	for (int row : p_rows) {
		if (row >= 0 && row < table->get_row_count()) {
			rows.push_back(row);
		}
	}
	rows.sort();
	Action action;
	// From the last row up: the rows above keep their numbers.
	for (int i = rows.size() - 1; i >= 0; i--) {
		Step step;
		step.kind = Step::KIND_INSERT;
		step.row = rows[i] + 1;
		step.values = table->get_row(rows[i]);
		for (const String &key : key_columns) {
			step.values.erase(key); // A copy of a key would collide; the key is typed in the copy.
		}
		_apply_step(step, true);
		action.push_back(step);
	}
	_do_action(action);
}

void SQLiteDatabaseDockRows::remove_rows(const PackedInt32Array &p_rows) {
	Vector<int> rows;
	for (int row : p_rows) {
		if (row >= 0 && row < table->get_row_count()) {
			rows.push_back(row);
		}
	}
	rows.sort();
	Action action;
	for (int i = rows.size() - 1; i >= 0; i--) {
		Step step;
		step.kind = Step::KIND_REMOVE;
		step.row = rows[i];
		step.values = table->get_row(rows[i]);
		step.origin = origin[rows[i]];
		_apply_step(step, true);
		action.push_back(step);
	}
	_do_action(action);
}

void SQLiteDatabaseDockRows::set_null(const PackedInt32Array &p_rows, int p_column) {
	Action action;
	for (int row : p_rows) {
		if (!is_cell_editable(row, p_column) || !table->has_cell(row, p_column)) {
			continue;
		}
		Step step;
		step.kind = Step::KIND_CELL;
		step.row = row;
		step.column = p_column;
		step.old_present = true;
		step.old_value = table->get_cell(row, p_column);
		step.new_present = false;
		_apply_step(step, true);
		action.push_back(step);
	}
	_do_action(action);
}

bool SQLiteDatabaseDockRows::undo() {
	if (undo_stack.is_empty()) {
		return false;
	}
	const Action action = undo_stack[undo_stack.size() - 1];
	undo_stack.resize(undo_stack.size() - 1);
	for (int i = action.size() - 1; i >= 0; i--) {
		_apply_step(action[i], false);
	}
	redo_stack.push_back(action);
	failed_row = -1;
	_changed();
	return true;
}

bool SQLiteDatabaseDockRows::redo() {
	if (redo_stack.is_empty()) {
		return false;
	}
	const Action action = redo_stack[redo_stack.size() - 1];
	redo_stack.resize(redo_stack.size() - 1);
	for (const Step &step : action) {
		_apply_step(step, true);
	}
	undo_stack.push_back(action);
	failed_row = -1;
	_changed();
	return true;
}

bool SQLiteDatabaseDockRows::_is_changed_cell(int p_row, int p_column) const {
	if (p_row >= (int)origin.size() || origin[p_row] < 0 || origin[p_row] >= stored.size()) {
		return false;
	}
	const Variant value = table->has_cell(p_row, p_column) ? table->get_cell(p_row, p_column) : Variant();
	const Variant old_value = Array(stored[origin[p_row]])[key_columns.size() + p_column];
	return value.get_type() != old_value.get_type() || value != old_value;
}

bool SQLiteDatabaseDockRows::_is_changed_row(int p_row) const {
	for (int column = 0; column < table->get_column_count(); column++) {
		if (_is_changed_cell(p_row, column)) {
			return true;
		}
	}
	return false;
}

bool SQLiteDatabaseDockRows::is_cell_pending(int p_row, int p_column) const {
	if (p_row < 0 || p_row >= (int)origin.size()) {
		return false;
	}
	return origin[p_row] < 0 || origin[p_row] >= stored.size() || _is_changed_cell(p_row, p_column);
}

int SQLiteDatabaseDockRows::get_pending_count() const {
	if (!loaded) {
		return 0;
	}
	if (pending_count >= 0) {
		return pending_count;
	}
	int count = 0;
	LocalVector<uint8_t> present;
	present.resize_initialized(stored.size());
	for (int row = 0; row < table->get_row_count(); row++) {
		if (origin[row] < 0 || origin[row] >= stored.size()) {
			count++;
			continue;
		}
		present[origin[row]] = 1;
		count += _is_changed_row(row) ? 1 : 0;
	}
	for (uint32_t i = 0; i < present.size(); i++) {
		count += present[i] ? 0 : 1;
	}
	pending_count = count;
	return count;
}

Error SQLiteDatabaseDockRows::write(const Ref<SQLiteDatabase> &p_connection, String &r_message) {
	ERR_FAIL_COND_V(p_connection.is_null() || key_columns.is_empty(), ERR_INVALID_PARAMETER);
	r_message = String();
	failed_row = -1;
	const int keys = key_columns.size();
	const String table_sql = SQLiteDatabaseDockSchema::quote(sql_table);
	String where;
	for (const String &key : key_columns) {
		// IS also matches NULL keys, which rowid tables allow in the primary key.
		where += (where.is_empty() ? "" : " AND ") + SQLiteDatabaseDockSchema::quote(key) + " IS ?";
	}

	LocalVector<uint8_t> present;
	present.resize_initialized(stored.size());
	for (int row = 0; row < table->get_row_count(); row++) {
		if (origin[row] >= 0 && origin[row] < stored.size()) {
			present[origin[row]] = 1;
		}
	}

	Error err = OK;
	for (int offset = 0; err == OK && offset < stored.size(); offset++) {
		if (!present[offset]) {
			err = p_connection->execute("DELETE FROM " + table_sql + " WHERE " + where + ";", Array(stored[offset]).slice(0, keys));
		}
	}
	for (int row = 0; err == OK && row < table->get_row_count(); row++) {
		const int offset = origin[row];
		if (offset < 0 || offset >= stored.size()) {
			continue;
		}
		String assignments;
		Array params;
		for (int column = 0; column < table->get_column_count(); column++) {
			if (!_is_changed_cell(row, column)) {
				continue;
			}
			assignments += (assignments.is_empty() ? "" : ", ") + SQLiteDatabaseDockSchema::quote(sql_names[column]) + " = ?";
			params.push_back(table->has_cell(row, column) ? table->get_cell(row, column) : Variant());
		}
		if (assignments.is_empty()) {
			continue;
		}
		params.append_array(Array(stored[offset]).slice(0, keys));
		err = p_connection->execute("UPDATE " + table_sql + " SET " + assignments + " WHERE " + where + ";", params);
		failed_row = err == OK ? -1 : row;
	}
	// A primary key SQLite does not fill itself (all but a single INTEGER PRIMARY KEY) must be typed in a new row:
	// SQLite would store NULL in it (#877).
	PackedStringArray typed_keys;
	if (err == OK) {
		const TypedArray<Dictionary> info = p_connection->query("SELECT name, type, pk FROM pragma_table_info(?);", varray(sql_table));
		int pk_count = 0;
		for (int i = 0; i < info.size(); i++) {
			pk_count += int64_t(Dictionary(info[i])["pk"]) > 0 ? 1 : 0;
		}
		for (int i = 0; i < info.size(); i++) {
			const Dictionary column = info[i];
			if (int64_t(column["pk"]) > 0 && !(pk_count == 1 && String(column["type"]).to_upper() == "INTEGER")) {
				typed_keys.push_back(column["name"]);
			}
		}
	}
	String refusal;
	for (int row = 0; err == OK && row < table->get_row_count(); row++) {
		if (origin[row] >= 0 && origin[row] < stored.size()) {
			continue;
		}
		for (int column = 0; column < table->get_column_count() && refusal.is_empty(); column++) {
			if (typed_keys.has(sql_names[column]) && (!table->has_cell(row, column) || table->get_cell(row, column).get_type() == Variant::NIL)) {
				refusal = vformat(TTR("Row %d has no value in the key column \"%s\". Type a key, then save again."), row + 1, sql_names[column]);
			}
		}
		if (!refusal.is_empty()) {
			err = ERR_INVALID_DATA;
			failed_row = row;
			break;
		}
		PackedStringArray names;
		PackedStringArray marks;
		Array params;
		for (int column = 0; column < table->get_column_count(); column++) {
			if (table->has_cell(row, column)) {
				names.push_back(SQLiteDatabaseDockSchema::quote(sql_names[column]));
				marks.push_back("?");
				params.push_back(table->get_cell(row, column));
			}
		}
		const String sql = names.is_empty() ? "INSERT INTO " + table_sql + " DEFAULT VALUES;" : vformat("INSERT INTO %s (%s) VALUES (%s);", table_sql, String(", ").join(names), String(", ").join(marks));
		err = p_connection->execute(sql, params);
		failed_row = err == OK ? -1 : row;
	}
	if (err != OK) {
		r_message = refusal.is_empty() ? p_connection->get_last_error_message() : refusal;
		failed_message = r_message;
		table->emit_signal(SNAME("cells_changed"), 0, 0, table->get_row_count(), table->get_column_count());
		_changed();
	}
	return err;
}

void SQLiteDatabaseDockRows::discard() {
	reload();
}
