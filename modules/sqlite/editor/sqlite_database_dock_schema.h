/**************************************************************************/
/*  sqlite_database_dock_schema.h                                         */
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

#pragma once

#include "../sqlite_database.h"

// The structure logic of the SQLite Database dock (#877), without any UI: tables and columns as SQL, the rebuild of a
// table, and the classification of statements. Every call that writes runs in one transaction and rolls back on an
// error; `r_message` is then SQLite's message. Identifiers are quoted, values are bound.
class SQLiteDatabaseDockSchema {
public:
	enum class Key {
		NONE,
		PRIMARY,
		FOREIGN,
		PRIMARY_FOREIGN,
	};

	// One column of a table as the dock and the Create Table window edit it (#1616).
	struct ColumnSpec {
		String name;
		String type; // As written, for example `DECIMAL(10, 2)`. Empty: no type.
		String default_sql; // SQL text as in `DEFAULT <default_sql>`; empty: none.
		bool not_null = false;
		Key key = Key::NONE;
		int key_order = 0; // The place in the primary key, from 1; 0: not in it. set_key() keeps it right.
		// Rules the list keeps but does not show. The first two start with `CONSTRAINT <name>` when the rule has a name.
		String key_extra; // After PRIMARY KEY, for example `AUTOINCREMENT`; used only with a primary key.
		String references_table;
		String references_column; // Empty when the statement names only the table.
		String references_extra; // For example `ON DELETE CASCADE`; used only with a foreign key.
		String extra_sql; // For example `CHECK (price >= 0)`.

		bool is_primary() const { return key == Key::PRIMARY || key == Key::PRIMARY_FOREIGN; }
		bool is_foreign() const { return key == Key::FOREIGN || key == Key::PRIMARY_FOREIGN; }
	};

	// A new table, shared by the column list and the SQL of the Create Table window (#1616).
	struct TableSpec {
		String name;
		Vector<ColumnSpec> columns;
		PackedStringArray extra_sql; // The rules of the table, one per entry: `UNIQUE (price, shop_id)`.
		String options; // After the closing parenthesis: `STRICT, WITHOUT ROWID`.
		String typed_sql; // The text as typed. Clear it after a change in the list, then the statement is built anew.
		bool list_locked = false; // The list cannot rebuild this statement and is read-only.
	};

	// A column a foreign key can point to.
	struct ReferenceTarget {
		String table;
		String column;
		bool primary = false; // Else UNIQUE.
	};

	// How many values a type change cannot convert, and some of them as text ("n/a" quoted).
	struct ConversionReport {
		int64_t total = 0;
		int64_t lost = 0;
		PackedStringArray examples;
	};

	// What a change of a table takes away, or what stands in its way (#1617).
	struct TablePart {
		enum class Kind {
			RULE,
			INDEX,
			TRIGGER,
			VIEW,
			FOREIGN_KEY,
			COLUMN,
			COMMENT,
			TABLE,
		};

		Kind kind = Kind::RULE;
		String name; // Empty for a rule without a name; the other table of a FOREIGN_KEY.
		String sql; // Its full text.
	};

	// A rebuild that was tried in memory and has not run yet: what the question shows is exactly what runs after the OK (#1617).
	struct TableChangePlan {
		String table;
		String create_sql; // The new table, still under a temporary name.
		PackedStringArray target_columns;
		PackedStringArray source_sql; // Per target column the old column, or the conversion to its new type.
		PackedStringArray kept_sql; // The indexes and triggers to make again.
		Vector<TablePart> removed; // Goes with the OK. Empty: all rules stay.
		Vector<TablePart> blocked_by; // Parts of others that need the column or the key. Not empty: refused.
		String refusal; // Why the table cannot be rebuilt. Empty: it can.
		int64_t schema_version = -1; // `PRAGMA schema_version` when the plan was made.

		bool is_possible() const { return blocked_by.is_empty() && refusal.is_empty(); }
	};

	struct Statement {
		String sql;
		bool changes = false; // Writes data or structure.
		bool transaction = false; // BEGIN, COMMIT, ROLLBACK, SAVEPOINT, RELEASE, END.
	};

	// The type names the dock offers, in the order of its menus.
	static PackedStringArray get_type_names();
	static String quote(const String &p_identifier);
	// The file extensions of a database, without the dot: db, sqlite, sqlite3, db3.
	static PackedStringArray get_database_extensions();
	static bool is_database_file(const String &p_path);

	// A default typed in a cell as SQL: numbers, NULL, TRUE, FALSE, CURRENT_*, one quoted text and one closed pair of brackets
	// stay as they are, other text is quoted as a string. Empty text: no default.
	static String default_text_to_sql(const String &p_text);
	// The reverse for display: `'abc'` as `abc`.
	static String default_sql_to_text(const String &p_sql);

	// The statement of a table: `typed_sql` as it is, else one column per line with every rule.
	static String build_create_sql(const TableSpec &p_table);
	static String build_create_sql(const String &p_table, const Vector<ColumnSpec> &p_columns);
	// Reads exactly one CREATE TABLE statement; SQLite checks it in an empty database in memory, no file is touched. On an
	// error `r_table` stays as it was and `r_error_line` is the line of the error from 0, or -1 when it has none.
	static Error read_create_sql(const String &p_sql, TableSpec &r_table, String &r_message, int *r_error_line = nullptr);
	// Changes the key of a column. The name and ON CONFLICT of a key of several columns stay with the columns left in it.
	static void set_key(Vector<ColumnSpec> &r_columns, int p_column, Key p_key);
	// The rules of a column the list keeps but does not show, as they are in the SQL.
	static PackedStringArray get_hidden_rules(const TableSpec &p_table, int p_column);
	// Renames in a table that is not created yet: SQLite carries the new name into the rules. An error changes nothing.
	static Error rename_table(TableSpec &r_table, const String &p_new_name, String &r_message);
	static Error rename_column(TableSpec &r_table, int p_column, const String &p_new_name, String &r_message);
	// The columns saving needs for objects of a class (a Script or a class name), with `id` as the primary key. Without
	// `p_inherited` only the properties of the class itself, `r_left_out` names the others.
	static Error get_class_columns(const Variant &p_class, bool p_inherited, Vector<ColumnSpec> &r_columns, PackedStringArray &r_left_out, String &r_message);
	// The single primary keys and UNIQUE columns of the database (may be null), then those of the new table.
	static Vector<ReferenceTarget> get_reference_targets(const Ref<SQLiteDatabase> &p_database, const TableSpec &p_table);
	// An error when a foreign key has no target. OK with a message is a warning: a target is missing in the database (may be null).
	static Error check_references(const Ref<SQLiteDatabase> &p_database, const TableSpec &p_table, String &r_message);
	static Vector<ColumnSpec> get_columns(const Ref<SQLiteDatabase> &p_database, const String &p_table);
	// A reason a table name or the columns cannot be created, empty when they can.
	static String validate_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns);
	// The views, sorted by name; indexes and triggers of one table (names only).
	static PackedStringArray get_view_names(const Ref<SQLiteDatabase> &p_database);
	static PackedStringArray get_index_names(const Ref<SQLiteDatabase> &p_database, const String &p_table);
	static PackedStringArray get_trigger_names(const Ref<SQLiteDatabase> &p_database, const String &p_table);

	static Error create_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, String &r_message);
	static Error rename_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_new_name, String &r_message);
	// The SQL of an index or trigger of `p_table` for the copy `p_new_table`: named `<new table>_<name>`, on the copy. Empty
	// when the SQL is not of that shape. A trigger body that names `p_table` names the copy.
	static String copy_object_sql(const String &p_sql, const String &p_name, const String &p_table, const String &p_new_table);
	static Error duplicate_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_new_name, String &r_message);
	static Error delete_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, String &r_message);
	static Error add_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const ColumnSpec &p_column, String &r_message);
	static Error rename_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, const String &p_new_name, String &r_message);
	static Error delete_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, String &r_message);
	// Builds the table again with `p_columns` (in the new order, with new keys, not empty and defaults) in one transaction. A
	// column with the `old_names` entry at the same index keeps its values: the old name, empty for a new column. `p_convert`
	// casts the values to the new type, values that do not convert become NULL.
	static Error rebuild_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, const PackedStringArray &p_old_names, String &r_message);

	// Tries a rebuild with `p_columns` on the structure in memory. Nothing is written and no row is read. `p_old_names` holds the
	// name of each column today, empty for a new one; a column missing there is deleted. Only what differs from get_columns()
	// changes. A table that is missing or cannot be written back exactly gives a `refusal`.
	static TableChangePlan plan_rebuild(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, const PackedStringArray &p_old_names);
	static TableChangePlan plan_delete_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column);
	// Runs a plan in one transaction, an error changes nothing. ERR_UNAVAILABLE: the plan is refused or blocked. ERR_BUSY: the
	// structure of the database changed since the plan, or another program is writing.
	static Error rebuild_table(const Ref<SQLiteDatabase> &p_database, const TableChangePlan &p_plan, String &r_message);

	// What changing a column to p_type loses (nothing is changed).
	static ConversionReport check_conversion(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column, const String &p_type);
	// SQL for a value of the column cast to the type, NULL where it does not convert.
	static String build_conversion_sql(const String &p_column, const String &p_type);
	static String build_convertible_sql(const String &p_column, const String &p_type);

	// Splits a script at the semicolons that end a statement (not those in text, quoted names, comments or a trigger body).
	static Vector<Statement> split_statements(const String &p_script);

	static constexpr int RESULT_PAGE_SIZE = 10000;
	struct ScriptResult {
		String error; // Empty on success; else SQLite's message and the statement that failed.
		bool has_rows = false; // The last statement that returns rows gives the result.
		PackedStringArray columns; // Unique names: a second `id` is `id (2)`.
		TypedArray<Dictionary> rows; // One page: rows p_offset .. p_offset + RESULT_PAGE_SIZE - 1.
		int64_t total_rows = 0;
		String result_sql; // The statement of the result, read again by read_page().
		int64_t changed_rows = 0;
	};
	// Runs a script as one transaction (#825 decision 8): an error anywhere rolls every statement back and names the
	// statement. BEGIN, COMMIT and END of the script are skipped, so they cannot split it; ROLLBACK rolls the whole script
	// back; SAVEPOINT, RELEASE and ROLLBACK TO run inside it. A script of only VACUUM runs without a transaction; VACUUM
	// among other statements is refused and nothing runs.
	static ScriptResult run_script(const Ref<SQLiteDatabase> &p_connection, const Vector<Statement> &p_statements);
	// One page of the rows of one statement that returns rows, with the total count.
	static ScriptResult read_page(const Ref<SQLiteDatabase> &p_connection, const String &p_sql, int64_t p_offset);
	// True when the script needs the question "this changes data": a statement that changes and is no transaction control.
	static bool script_changes_data(const Vector<Statement> &p_statements);
};
