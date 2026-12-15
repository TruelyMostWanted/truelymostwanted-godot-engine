/**************************************************************************/
/*  sqlite_database_dock_schema.cpp                                       */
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

#include "sqlite_database_dock_schema.h"

#include "../sqlite_column.h"
#include "../sqlite_statement.h"

#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"

PackedStringArray SQLiteDatabaseDockSchema::get_type_names() {
	PackedStringArray names;
	names.push_back("TEXT");
	names.push_back("INTEGER");
	names.push_back("REAL");
	names.push_back("BLOB");
	names.push_back("NUMERIC");
	return names;
}

String SQLiteDatabaseDockSchema::quote(const String &p_identifier) {
	return "\"" + p_identifier.replace("\"", "\"\"") + "\"";
}

PackedStringArray SQLiteDatabaseDockSchema::get_database_extensions() {
	PackedStringArray extensions;
	extensions.push_back("db");
	extensions.push_back("sqlite");
	extensions.push_back("sqlite3");
	extensions.push_back("db3");
	return extensions;
}

bool SQLiteDatabaseDockSchema::is_database_file(const String &p_path) {
	return get_database_extensions().has(p_path.get_extension().to_lower());
}

String SQLiteDatabaseDockSchema::default_text_to_sql(const String &p_text) {
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return String();
	}
	const String upper = text.to_upper();
	if (upper == "NULL" || upper == "TRUE" || upper == "FALSE" || upper == "CURRENT_TIMESTAMP" || upper == "CURRENT_DATE" || upper == "CURRENT_TIME") {
		return upper;
	}
	if (text.is_valid_float()) {
		return text;
	}
	if (text.length() >= 2 && ((text.begins_with("'") && text.ends_with("'")) || (text.begins_with("(") && text.ends_with(")")))) {
		return text;
	}
	return "'" + text.replace("'", "''") + "'";
}

String SQLiteDatabaseDockSchema::default_sql_to_text(const String &p_sql) {
	if (p_sql.length() >= 2 && p_sql.begins_with("'") && p_sql.ends_with("'")) {
		return p_sql.substr(1, p_sql.length() - 2).replace("''", "'");
	}
	return p_sql;
}

static String _dock_schema_column_sql(const SQLiteDatabaseDockSchema::ColumnSpec &p_column, bool p_inline_key) {
	String sql = SQLiteDatabaseDockSchema::quote(p_column.name) + " " + (p_column.type.is_empty() ? String("TEXT") : p_column.type);
	if (p_inline_key) {
		sql += " PRIMARY KEY";
	}
	if (p_column.not_null) {
		sql += " NOT NULL";
	}
	if (!p_column.default_sql.is_empty()) {
		sql += " DEFAULT " + p_column.default_sql;
	}
	return sql;
}

String SQLiteDatabaseDockSchema::build_create_sql(const String &p_table, const Vector<ColumnSpec> &p_columns) {
	int key_count = 0;
	for (const ColumnSpec &column : p_columns) {
		key_count += column.key ? 1 : 0;
	}
	PackedStringArray parts;
	PackedStringArray keys;
	for (const ColumnSpec &column : p_columns) {
		parts.push_back(_dock_schema_column_sql(column, key_count == 1 && column.key));
		if (column.key) {
			keys.push_back(quote(column.name));
		}
	}
	if (key_count > 1) {
		parts.push_back("PRIMARY KEY (" + String(", ").join(keys) + ")");
	}
	return "CREATE TABLE " + quote(p_table) + " (" + String(", ").join(parts) + ");";
}

Vector<SQLiteDatabaseDockSchema::ColumnSpec> SQLiteDatabaseDockSchema::get_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	Vector<ColumnSpec> specs;
	ERR_FAIL_COND_V(p_database.is_null(), specs);
	const TypedArray<SQLiteColumn> columns = p_database->get_columns(p_table);
	for (int i = 0; i < columns.size(); i++) {
		const Ref<SQLiteColumn> column = columns[i];
		ColumnSpec spec;
		spec.name = column->get_name();
		spec.type = column->get_declared_type();
		spec.key = column->get_primary_key_index() > 0;
		spec.not_null = column->is_not_null();
		spec.default_sql = column->get_default_value();
		specs.push_back(spec);
	}
	return specs;
}

String SQLiteDatabaseDockSchema::validate_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns) {
	const String name = p_table.strip_edges();
	if (name.is_empty()) {
		return TTR("Enter a table name.");
	}
	if (name.to_lower().begins_with("sqlite_")) {
		return TTR("Table names starting with sqlite_ are reserved.");
	}
	if (p_database.is_valid() && p_database->is_open() && p_database->has_table(name)) {
		return vformat(TTR("The database has a table named %s already."), name);
	}
	if (p_columns.is_empty()) {
		return TTR("Add at least one column.");
	}
	HashSet<String> seen;
	for (const ColumnSpec &column : p_columns) {
		const String column_name = column.name.strip_edges();
		if (column_name.is_empty()) {
			return TTR("Every column needs a name.");
		}
		if (seen.has(column_name.to_lower())) {
			return vformat(TTR("The column name %s is used twice."), column_name);
		}
		seen.insert(column_name.to_lower());
	}
	return String();
}

PackedStringArray SQLiteDatabaseDockSchema::get_view_names(const Ref<SQLiteDatabase> &p_database) {
	PackedStringArray names;
	ERR_FAIL_COND_V(p_database.is_null(), names);
	const TypedArray<Dictionary> info = p_database->query("SELECT name FROM sqlite_master WHERE type = 'view' ORDER BY rowid;");
	for (int i = 0; i < info.size(); i++) {
		names.push_back(String(Dictionary(info[i])["name"]));
	}
	return names;
}

static PackedStringArray _dock_schema_object_names(const Ref<SQLiteDatabase> &p_database, const String &p_type, const String &p_table) {
	PackedStringArray names;
	ERR_FAIL_COND_V(p_database.is_null(), names);
	const TypedArray<Dictionary> info = p_database->query("SELECT name FROM sqlite_master WHERE type = ? AND tbl_name = ? AND name NOT LIKE 'sqlite_%' ORDER BY name;", varray(p_type, p_table));
	for (int i = 0; i < info.size(); i++) {
		names.push_back(String(Dictionary(info[i])["name"]));
	}
	return names;
}

PackedStringArray SQLiteDatabaseDockSchema::get_index_names(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	return _dock_schema_object_names(p_database, "index", p_table);
}

PackedStringArray SQLiteDatabaseDockSchema::get_trigger_names(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	return _dock_schema_object_names(p_database, "trigger", p_table);
}

// Runs the statements in one transaction; any error rolls everything back.
static Error _dock_schema_run(const Ref<SQLiteDatabase> &p_database, const PackedStringArray &p_statements, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null(), ERR_INVALID_PARAMETER);
	r_message = String();
	Error err = p_database->begin_transaction();
	for (int i = 0; err == OK && i < p_statements.size(); i++) {
		err = p_database->execute(p_statements[i]);
	}
	if (err == OK) {
		err = p_database->commit();
	}
	if (err != OK) {
		r_message = p_database->get_last_error_message();
		if (p_database->is_in_transaction()) {
			p_database->rollback();
		}
	}
	return err;
}

Error SQLiteDatabaseDockSchema::create_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, String &r_message) {
	PackedStringArray statements;
	statements.push_back(build_create_sql(p_table.strip_edges(), p_columns));
	return _dock_schema_run(p_database, statements, r_message);
}

Error SQLiteDatabaseDockSchema::rename_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_new_name, String &r_message) {
	PackedStringArray statements;
	statements.push_back("ALTER TABLE " + quote(p_table) + " RENAME TO " + quote(p_new_name.strip_edges()) + ";");
	return _dock_schema_run(p_database, statements, r_message);
}

Error SQLiteDatabaseDockSchema::duplicate_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_new_name, String &r_message) {
	const Vector<ColumnSpec> specs = get_columns(p_database, p_table);
	PackedStringArray names;
	for (const ColumnSpec &spec : specs) {
		names.push_back(quote(spec.name));
	}
	const String column_list = String(", ").join(names);
	const String target = quote(p_new_name.strip_edges());
	PackedStringArray statements;
	statements.push_back(build_create_sql(p_new_name.strip_edges(), specs));
	statements.push_back("INSERT INTO " + target + " (" + column_list + ") SELECT " + column_list + " FROM " + quote(p_table) + ";");
	// The indexes and triggers come along (#877): `<new table>_<name>` on the copy. Automatic indexes have no SQL.
	const TypedArray<Dictionary> objects = p_database->query("SELECT type, name, sql FROM sqlite_master WHERE tbl_name = ? AND type IN ('index', 'trigger') AND sql IS NOT NULL ORDER BY type, name;", varray(p_table));
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		const String copy = copy_object_sql(object["sql"], object["name"], p_table, p_new_name.strip_edges());
		if (copy.is_empty()) {
			r_message = vformat(TTR("The %s \"%s\" could not be copied."), String(object["type"]), String(object["name"]));
			return ERR_PARSE_ERROR;
		}
		statements.push_back(copy + ";");
	}
	return _dock_schema_run(p_database, statements, r_message);
}

static int _dock_schema_find_name(const String &p_sql, const String &p_name, int p_from) {
	// The name as a word, plain or quoted with "", `` or [].
	const String upper = p_sql.to_upper();
	const String name = p_name.to_upper();
	const String forms[] = { "\"" + name.replace("\"", "\"\"") + "\"", "`" + name + "`", "[" + name + "]", name };
	for (const String &form : forms) {
		int at = upper.find(form, p_from);
		while (at != -1) {
			const int end = at + form.length();
			const bool word_before = at > 0 && (is_ascii_alphanumeric_char(upper[at - 1]) || upper[at - 1] == '_');
			const bool word_after = end < upper.length() && (is_ascii_alphanumeric_char(upper[end]) || upper[end] == '_');
			if (form[0] != name[0] || (!word_before && !word_after)) {
				return at | (form.length() << 20);
			}
			at = upper.find(form, at + 1);
		}
	}
	return -1;
}

// Replaces every name of p_table in a trigger body by p_new_table: plain or quoted names, never inside text, comments
// or after a dot (`new.items` is a column).
static String _dock_schema_rename_table_in_body(const String &p_body, const String &p_table, const String &p_new_table) {
	const String table = p_table.to_lower();
	String out;
	int i = 0;
	const int length = p_body.length();
	auto after_dot = [&]() {
		for (int k = out.length() - 1; k >= 0; k--) {
			if (!is_whitespace(out[k])) {
				return out[k] == '.';
			}
		}
		return false;
	};
	while (i < length) {
		const char32_t c = p_body[i];
		if (c == '\'') {
			int end = i + 1;
			while (end < length && !(p_body[end] == '\'' && (end + 1 >= length || p_body[end + 1] != '\''))) {
				end += p_body[end] == '\'' ? 2 : 1;
			}
			out += p_body.substr(i, end + 1 - i);
			i = end + 1;
		} else if (c == '-' && i + 1 < length && p_body[i + 1] == '-') {
			const int end = p_body.find_char('\n', i);
			const int stop = end < 0 ? length : end;
			out += p_body.substr(i, stop - i);
			i = stop;
		} else if (c == '/' && i + 1 < length && p_body[i + 1] == '*') {
			const int end = p_body.find("*/", i + 2);
			const int stop = end < 0 ? length : end + 2;
			out += p_body.substr(i, stop - i);
			i = stop;
		} else if (c == '"' || c == '`' || c == '[') {
			const char32_t close = c == '[' ? ']' : c;
			int end = i + 1;
			while (end < length && p_body[end] != close) {
				end++;
			}
			const String name = p_body.substr(i + 1, end - i - 1);
			const bool match = name.to_lower() == table && !after_dot();
			out += match ? SQLiteDatabaseDockSchema::quote(p_new_table) : p_body.substr(i, end + 1 - i);
			i = end + 1;
		} else if (is_ascii_alphabet_char(c) || c == '_') {
			int end = i + 1;
			while (end < length && (is_ascii_alphanumeric_char(p_body[end]) || p_body[end] == '_' || p_body[end] == '$')) {
				end++;
			}
			const String word = p_body.substr(i, end - i);
			const bool match = word.to_lower() == table && !after_dot();
			out += match ? SQLiteDatabaseDockSchema::quote(p_new_table) : word;
			i = end;
		} else {
			out += c;
			i++;
		}
	}
	return out;
}

String SQLiteDatabaseDockSchema::copy_object_sql(const String &p_sql, const String &p_name, const String &p_table, const String &p_new_table) {
	// `CREATE [UNIQUE] INDEX [IF NOT EXISTS] name ON table ...` or `CREATE [TEMP] TRIGGER [IF NOT EXISTS] name ... ON table ...`.
	const int name_hit = _dock_schema_find_name(p_sql, p_name, 0);
	if (name_hit < 0) {
		return String();
	}
	const int name_at = name_hit & 0xFFFFF;
	const int name_end = name_at + (name_hit >> 20);
	const String upper = p_sql.to_upper();
	const int on_at = upper.find(" ON ", name_end);
	if (on_at < 0) {
		return String();
	}
	const int table_hit = _dock_schema_find_name(p_sql, p_table, on_at + 4);
	if (table_hit < 0 || (table_hit & 0xFFFFF) > on_at + 4 + 1) {
		return String();
	}
	const int table_at = table_hit & 0xFFFFF;
	const int table_end = table_at + (table_hit >> 20);
	// A trigger body that names the original table acts on the copy (#825): `UPDATE items` becomes `UPDATE "items_copy"`.
	const bool trigger = upper.substr(0, name_at).contains("TRIGGER");
	const String rest = trigger ? _dock_schema_rename_table_in_body(p_sql.substr(table_end), p_table, p_new_table) : p_sql.substr(table_end);
	return p_sql.substr(0, name_at) + quote(p_new_table + "_" + p_name) + p_sql.substr(name_end, table_at - name_end) + quote(p_new_table) + rest;
}

Error SQLiteDatabaseDockSchema::delete_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, String &r_message) {
	PackedStringArray statements;
	statements.push_back("DROP TABLE " + quote(p_table) + ";");
	return _dock_schema_run(p_database, statements, r_message);
}

Error SQLiteDatabaseDockSchema::add_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const ColumnSpec &p_column, String &r_message) {
	ColumnSpec spec = p_column;
	spec.name = spec.name.strip_edges();
	spec.key = false; // A key is added by rebuilding the table.
	PackedStringArray statements;
	statements.push_back("ALTER TABLE " + quote(p_table) + " ADD COLUMN " + _dock_schema_column_sql(spec, false) + ";");
	return _dock_schema_run(p_database, statements, r_message);
}

Error SQLiteDatabaseDockSchema::rename_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, const String &p_new_name, String &r_message) {
	PackedStringArray statements;
	statements.push_back("ALTER TABLE " + quote(p_table) + " RENAME COLUMN " + quote(p_column) + " TO " + quote(p_new_name.strip_edges()) + ";");
	return _dock_schema_run(p_database, statements, r_message);
}

Error SQLiteDatabaseDockSchema::delete_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, String &r_message) {
	Vector<ColumnSpec> specs = get_columns(p_database, p_table);
	PackedStringArray old_names;
	bool is_key = false;
	for (int i = 0; i < specs.size(); i++) {
		if (specs[i].name == p_column) {
			is_key = specs[i].key;
			specs.remove_at(i);
			break;
		}
	}
	for (const ColumnSpec &spec : specs) {
		old_names.push_back(spec.name);
	}
	if (is_key) {
		// DROP COLUMN refuses a key column; the table is built again without it.
		return rebuild_table(p_database, p_table, specs, old_names, r_message);
	}
	PackedStringArray statements;
	statements.push_back("ALTER TABLE " + quote(p_table) + " DROP COLUMN " + quote(p_column) + ";");
	return _dock_schema_run(p_database, statements, r_message);
}

static String _dock_schema_affinity_key(const String &p_type) {
	switch (SQLiteColumn::get_affinity_for_type(p_type)) {
		case SQLiteColumn::AFFINITY_INTEGER:
			return "INTEGER";
		case SQLiteColumn::AFFINITY_REAL:
			return "REAL";
		case SQLiteColumn::AFFINITY_TEXT:
			return "TEXT";
		case SQLiteColumn::AFFINITY_BLOB:
			return "BLOB";
		default:
			return "NUMERIC";
	}
}

String SQLiteDatabaseDockSchema::build_convertible_sql(const String &p_column, const String &p_type) {
	const String c = quote(p_column);
	const String affinity = _dock_schema_affinity_key(p_type);
	if (affinity == "TEXT" || affinity == "BLOB") {
		return "1";
	}
	const String trimmed = "trim(" + c + ")";
	const String digits = "ltrim(" + trimmed + ", '+-')";
	const String sign_ok = "length(" + trimmed + ") - length(" + digits + ") <= 1 AND " + digits + " <> ''";
	if (affinity == "INTEGER") {
		return "(typeof(" + c + ") = 'integer' OR (typeof(" + c + ") = 'real' AND " + c + " = CAST(" + c + " AS INTEGER)) OR (typeof(" + c + ") = 'text' AND " + sign_ok + " AND " + digits + " NOT GLOB '*[^0-9]*'))";
	}
	// REAL and NUMERIC: one decimal point at most.
	return "(typeof(" + c + ") IN ('integer', 'real') OR (typeof(" + c + ") = 'text' AND " + sign_ok + " AND " + digits + " NOT GLOB '*[^0-9.]*' AND " + digits + " <> '.' AND length(" + digits + ") - length(replace(" + digits + ", '.', '')) <= 1))";
}

String SQLiteDatabaseDockSchema::build_conversion_sql(const String &p_column, const String &p_type) {
	const String c = quote(p_column);
	return "CASE WHEN " + c + " IS NULL THEN NULL WHEN " + build_convertible_sql(p_column, p_type) + " THEN CAST(" + c + " AS " + p_type + ") ELSE NULL END";
}

SQLiteDatabaseDockSchema::ConversionReport SQLiteDatabaseDockSchema::check_conversion(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, const String &p_type) {
	ConversionReport report;
	ERR_FAIL_COND_V(p_database.is_null(), report);
	const String c = quote(p_column);
	const String convertible = build_convertible_sql(p_column, p_type);
	const TypedArray<Dictionary> counts = p_database->query("SELECT COUNT(*) AS total, SUM(CASE WHEN " + c + " IS NOT NULL AND NOT " + convertible + " THEN 1 ELSE 0 END) AS lost FROM " + quote(p_table) + ";");
	if (!counts.is_empty()) {
		const Dictionary row = counts[0];
		report.total = row["total"];
		report.lost = row["lost"];
	}
	if (report.lost > 0) {
		const TypedArray<Dictionary> examples = p_database->query("SELECT DISTINCT CAST(" + c + " AS TEXT) AS v FROM " + quote(p_table) + " WHERE " + c + " IS NOT NULL AND NOT " + convertible + " LIMIT 3;");
		for (int i = 0; i < examples.size(); i++) {
			report.examples.push_back("\"" + String(Dictionary(examples[i])["v"]).replace("\"", "\\\"") + "\"");
		}
	}
	return report;
}

Error SQLiteDatabaseDockSchema::rebuild_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, const PackedStringArray &p_old_names, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null() || p_old_names.size() != p_columns.size(), ERR_INVALID_PARAMETER);
	r_message = String();
	const Vector<ColumnSpec> old_specs = get_columns(p_database, p_table);

	// Indexes and triggers of the table are created again after the rebuild; one that names a lost column is skipped.
	PackedStringArray extras;
	const TypedArray<Dictionary> objects = p_database->query("SELECT sql FROM sqlite_master WHERE tbl_name = ? AND type IN ('index', 'trigger') AND sql IS NOT NULL;", varray(p_table));
	for (int i = 0; i < objects.size(); i++) {
		extras.push_back(String(Dictionary(objects[i])["sql"]));
	}

	String temporary = p_table + "__rebuild";
	while (p_database->has_table(temporary)) {
		temporary += "_";
	}
	PackedStringArray targets;
	PackedStringArray sources;
	for (int i = 0; i < p_columns.size(); i++) {
		if (p_old_names[i].is_empty()) {
			continue;
		}
		String old_type;
		for (const ColumnSpec &old_spec : old_specs) {
			if (old_spec.name == p_old_names[i]) {
				old_type = old_spec.type;
			}
		}
		targets.push_back(quote(p_columns[i].name));
		const bool same_kind = _dock_schema_affinity_key(old_type) == _dock_schema_affinity_key(p_columns[i].type);
		sources.push_back(same_kind ? quote(p_old_names[i]) : build_conversion_sql(p_old_names[i], p_columns[i].type));
	}

	// Foreign keys are checked per statement and cannot be switched inside a transaction.
	bool foreign_keys = false;
	const TypedArray<Dictionary> pragma = p_database->query("PRAGMA foreign_keys;");
	if (!pragma.is_empty()) {
		foreign_keys = int64_t(Dictionary(pragma[0])["foreign_keys"]) != 0;
	}
	if (foreign_keys) {
		p_database->execute("PRAGMA foreign_keys = OFF;");
	}

	PackedStringArray statements;
	statements.push_back(build_create_sql(temporary, p_columns));
	if (!targets.is_empty()) {
		statements.push_back("INSERT INTO " + quote(temporary) + " (" + String(", ").join(targets) + ") SELECT " + String(", ").join(sources) + " FROM " + quote(p_table) + ";");
	}
	statements.push_back("DROP TABLE " + quote(p_table) + ";");
	statements.push_back("ALTER TABLE " + quote(temporary) + " RENAME TO " + quote(p_table) + ";");
	Error err = _dock_schema_run(p_database, statements, r_message);
	if (err == OK) {
		for (const String &extra : extras) {
			p_database->execute(extra);
		}
	}
	if (foreign_keys) {
		p_database->execute("PRAGMA foreign_keys = ON;");
	}
	return err;
}

// The first word of a statement after spaces and comments, upper case.
static String _dock_schema_first_word(const String &p_sql) {
	int i = 0;
	const int n = p_sql.length();
	while (i < n) {
		const char32_t c = p_sql[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			i++;
		} else if (c == '-' && i + 1 < n && p_sql[i + 1] == '-') {
			while (i < n && p_sql[i] != '\n') {
				i++;
			}
		} else if (c == '/' && i + 1 < n && p_sql[i + 1] == '*') {
			i += 2;
			while (i + 1 < n && !(p_sql[i] == '*' && p_sql[i + 1] == '/')) {
				i++;
			}
			i += 2;
		} else {
			break;
		}
	}
	int j = i;
	while (j < n && (is_ascii_alphanumeric_char(p_sql[j]) || p_sql[j] == '_')) {
		j++;
	}
	return p_sql.substr(i, j - i).to_upper();
}

static bool _dock_schema_has_word(const String &p_upper_sql, const String &p_word) {
	int from = 0;
	while (true) {
		const int at = p_upper_sql.find(p_word, from);
		if (at < 0) {
			return false;
		}
		const bool before = at == 0 || !(is_ascii_alphanumeric_char(p_upper_sql[at - 1]) || p_upper_sql[at - 1] == '_');
		const int end = at + p_word.length();
		const bool after = end >= p_upper_sql.length() || !(is_ascii_alphanumeric_char(p_upper_sql[end]) || p_upper_sql[end] == '_');
		if (before && after) {
			return true;
		}
		from = at + 1;
	}
}

static SQLiteDatabaseDockSchema::Statement _dock_schema_classify(const String &p_sql) {
	SQLiteDatabaseDockSchema::Statement statement;
	statement.sql = p_sql;
	const String word = _dock_schema_first_word(p_sql);
	if (word == "BEGIN" || word == "COMMIT" || word == "END" || word == "ROLLBACK" || word == "SAVEPOINT" || word == "RELEASE") {
		statement.transaction = true;
	} else if (word == "SELECT" || word == "EXPLAIN" || word == "VALUES") {
		statement.changes = false;
	} else if (word == "WITH") {
		const String upper = p_sql.to_upper();
		statement.changes = _dock_schema_has_word(upper, "INSERT") || _dock_schema_has_word(upper, "UPDATE") || _dock_schema_has_word(upper, "DELETE") || _dock_schema_has_word(upper, "REPLACE");
	} else if (word == "PRAGMA") {
		statement.changes = p_sql.contains("=");
	} else {
		statement.changes = true;
	}
	return statement;
}

Vector<SQLiteDatabaseDockSchema::Statement> SQLiteDatabaseDockSchema::split_statements(const String &p_script) {
	Vector<Statement> statements;
	const int n = p_script.length();
	int start = 0;
	int i = 0;
	String last_word;
	String word;
	bool trigger = false;
	bool checked_trigger = false;

	auto flush = [&](int p_end) {
		const String sql = p_script.substr(start, p_end - start).strip_edges();
		// A piece with only comments has no first word.
		if (!sql.is_empty() && !_dock_schema_first_word(sql).is_empty()) {
			statements.push_back(_dock_schema_classify(sql));
		}
		start = p_end;
		trigger = false;
		checked_trigger = false;
		last_word = String();
		word = String();
	};

	while (i < n) {
		const char32_t c = p_script[i];
		const bool word_char = is_ascii_alphanumeric_char(c) || c == '_';
		if (word_char) {
			word += String::chr(c);
			i++;
			continue;
		}
		if (!word.is_empty()) {
			last_word = word.to_upper();
			if (!checked_trigger && (last_word == "TRIGGER")) {
				const String head = _dock_schema_first_word(p_script.substr(start, i - start));
				trigger = head == "CREATE";
			}
			word = String();
			checked_trigger = checked_trigger || last_word == "TRIGGER";
		}
		if (c == '\'' || c == '"' || c == '`') {
			i++;
			while (i < n) {
				if (p_script[i] == c) {
					if (i + 1 < n && p_script[i + 1] == c) {
						i += 2;
						continue;
					}
					break;
				}
				i++;
			}
			i++;
			last_word = String();
		} else if (c == '[') {
			while (i < n && p_script[i] != ']') {
				i++;
			}
			i++;
			last_word = String();
		} else if (c == '-' && i + 1 < n && p_script[i + 1] == '-') {
			while (i < n && p_script[i] != '\n') {
				i++;
			}
		} else if (c == '/' && i + 1 < n && p_script[i + 1] == '*') {
			i += 2;
			while (i + 1 < n && !(p_script[i] == '*' && p_script[i + 1] == '/')) {
				i++;
			}
			i += 2;
		} else if (c == ';') {
			i++;
			if (!trigger || last_word == "END") {
				flush(i);
			}
		} else {
			i++;
		}
	}
	flush(n);
	return statements;
}

bool SQLiteDatabaseDockSchema::script_changes_data(const Vector<Statement> &p_statements) {
	for (const Statement &statement : p_statements) {
		if (statement.changes && !statement.transaction) {
			return true;
		}
	}
	return false;
}

// Steps a prepared statement that returns rows: keeps the page from p_offset and counts every row.
static Error _dock_schema_read_rows(const Ref<SQLiteDatabase> &p_connection, const Ref<SQLiteStatement> &p_prepared, int64_t p_offset, SQLiteDatabaseDockSchema::ScriptResult &r_result) {
	const int column_count = p_prepared->get_column_count();
	r_result.columns.clear();
	for (int i = 0; i < column_count; i++) {
		const String base = p_prepared->get_column_name(i);
		String name = base;
		for (int n = 2; r_result.columns.has(name); n++) {
			name = vformat("%s (%d)", base, n);
		}
		r_result.columns.push_back(name);
	}
	r_result.rows.clear();
	r_result.total_rows = 0;
	SQLiteStatement::StepResult step = p_prepared->step();
	while (step == SQLiteStatement::STEP_RESULT_ROW) {
		if (r_result.total_rows >= p_offset && r_result.total_rows < p_offset + SQLiteDatabaseDockSchema::RESULT_PAGE_SIZE) {
			Dictionary row;
			for (int i = 0; i < column_count; i++) {
				const Variant value = p_prepared->get_column_value(i);
				if (value.get_type() != Variant::NIL) {
					row[r_result.columns[i]] = value;
				}
			}
			r_result.rows.push_back(row);
		}
		r_result.total_rows++;
		step = p_prepared->step();
	}
	if (step == SQLiteStatement::STEP_RESULT_ERROR) {
		r_result.error = p_connection->get_last_error_message();
		return FAILED;
	}
	r_result.has_rows = true;
	return OK;
}

SQLiteDatabaseDockSchema::ScriptResult SQLiteDatabaseDockSchema::run_script(const Ref<SQLiteDatabase> &p_connection, const Vector<Statement> &p_statements) {
	ScriptResult result;
	ERR_FAIL_COND_V(p_connection.is_null(), result);
	// SQLite refuses VACUUM inside a transaction: a script of only VACUUM runs without one, VACUUM among other statements
	// is refused before anything runs (#825).
	int vacuums = 0;
	for (const Statement &statement : p_statements) {
		vacuums += _dock_schema_first_word(statement.sql) == "VACUUM" ? 1 : 0;
	}
	if (vacuums > 0 && vacuums < p_statements.size()) {
		result.error = TTR("VACUUM cannot run inside a script, because the script is one transaction. Nothing was run. Run VACUUM on its own.");
		return result;
	}
	const bool changes = script_changes_data(p_statements) && vacuums == 0;
	if (changes && p_connection->begin_transaction() != OK) {
		result.error = p_connection->get_last_error_message();
		return result;
	}
	for (int i = 0; i < p_statements.size(); i++) {
		const Statement &statement = p_statements[i];
		if (statement.transaction) {
			const String upper = statement.sql.strip_edges().to_upper();
			const String word = upper.get_slicec(' ', 0).trim_suffix(";");
			if (word == "BEGIN" || word == "COMMIT" || word == "END") {
				continue; // The whole script is the transaction.
			}
			if (word == "ROLLBACK" && !upper.contains(" TO ")) {
				// The script asks to keep nothing: every statement of it is rolled back.
				if (p_connection->is_in_transaction()) {
					p_connection->rollback();
				}
				result = ScriptResult();
				result.error = vformat(TTR("Statement %d is ROLLBACK: nothing of the script was kept."), i + 1);
				return result;
			}
			// SAVEPOINT, RELEASE and ROLLBACK TO run inside the transaction of the script.
		}
		ScriptResult rows;
		Ref<SQLiteStatement> prepared = p_connection->prepare(statement.sql);
		Error err = OK;
		if (prepared.is_null()) {
			err = FAILED;
			rows.error = p_connection->get_last_error_message();
		} else if (prepared->get_column_count() == 0) {
			prepared.unref();
			err = p_connection->execute(statement.sql);
			if (err != OK) {
				rows.error = p_connection->get_last_error_message();
			} else {
				result.changed_rows += p_connection->get_changes();
			}
		} else {
			err = _dock_schema_read_rows(p_connection, prepared, 0, rows);
			if (err == OK) {
				const int64_t changed = result.changed_rows;
				result = rows;
				result.changed_rows = changed;
				result.result_sql = statement.sql;
			}
		}
		if (err != OK) {
			if (p_connection->is_in_transaction()) {
				p_connection->rollback();
			}
			const String sql = statement.sql.strip_edges();
			result = ScriptResult();
			result.error = vformat(TTR("Statement %d failed, nothing of the script was kept: %s\n%s"), i + 1, rows.error, sql.length() > 80 ? sql.substr(0, 80) + U"…" : sql);
			return result;
		}
	}
	if (p_connection->is_in_transaction() && p_connection->commit() != OK) {
		result = ScriptResult();
		result.error = p_connection->get_last_error_message();
		p_connection->rollback();
	}
	return result;
}

SQLiteDatabaseDockSchema::ScriptResult SQLiteDatabaseDockSchema::read_page(const Ref<SQLiteDatabase> &p_connection, const String &p_sql, int64_t p_offset) {
	ScriptResult result;
	ERR_FAIL_COND_V(p_connection.is_null(), result);
	const Ref<SQLiteStatement> prepared = p_connection->prepare(p_sql);
	if (prepared.is_null() || prepared->get_column_count() == 0) {
		result.error = p_connection->get_last_error_message();
		return result;
	}
	if (_dock_schema_read_rows(p_connection, prepared, MAX<int64_t>(p_offset, 0), result) == OK) {
		result.result_sql = p_sql;
	}
	return result;
}
