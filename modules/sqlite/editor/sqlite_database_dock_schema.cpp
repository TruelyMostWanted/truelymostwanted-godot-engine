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
#include "../sqlite_options.h"
#include "../sqlite_serializer.h"
#include "../sqlite_statement.h"

#include "core/io/data_layout.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"

#include <sqlite3.h>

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

static bool _dock_schema_is_one_value(const String &p_text);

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
	if (_dock_schema_is_one_value(text)) {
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

// ---- A new table as list and as SQL (#1616) ----

// One token of an SQL text, comments left out. `kind` is the character of an operator, or one of the letters below.
struct DockSchemaToken {
	static constexpr char32_t WORD = 'w';
	static constexpr char32_t QUOTED = 'q'; // A name in "", `` or [].
	static constexpr char32_t LITERAL = 'l'; // A number, a text or a blob.
	char32_t kind = 0;
	int start = 0;
	int end = 0;
	String word; // Upper case, only for WORD: a quoted name is never a keyword.
};

// The white space of SQLite. A no-break space, as copied from a web page, is part of a name there.
static bool _dock_schema_is_space(char32_t p_char) {
	return p_char == ' ' || p_char == '\t' || p_char == '\n' || p_char == '\f' || p_char == '\r';
}

static bool _dock_schema_is_name_char(char32_t p_char) {
	return is_ascii_alphanumeric_char(p_char) || p_char == '_' || p_char == '$' || p_char >= 0x80;
}

static LocalVector<DockSchemaToken> _dock_schema_tokenize(const String &p_sql) {
	LocalVector<DockSchemaToken> tokens;
	const int length = p_sql.length();
	auto end_of_quote = [&](int p_from) {
		const char32_t close = p_sql[p_from] == '[' ? ']' : p_sql[p_from];
		int end = p_from + 1;
		while (end < length && (p_sql[end] != close || (close != ']' && end + 1 < length && p_sql[end + 1] == close))) {
			end += p_sql[end] == close ? 2 : 1;
		}
		return MIN(end + 1, length);
	};
	int i = 0;
	while (i < length) {
		const char32_t c = p_sql[i];
		const char32_t next = i + 1 < length ? p_sql[i + 1] : 0;
		if (_dock_schema_is_space(c)) {
			i++;
			continue;
		}
		// As the last two characters `/*` is no comment for SQLite.
		if ((c == '-' && next == '-') || (c == '/' && next == '*' && i + 2 < length)) {
			const int end = c == '-' ? p_sql.find_char('\n', i) : p_sql.find("*/", i + 2);
			i = end < 0 ? length : end + (c == '-' ? 1 : 2);
			continue;
		}
		DockSchemaToken token;
		token.start = i;
		token.end = i + 1;
		if (c == '\'' || ((c == 'x' || c == 'X') && next == '\'')) {
			token.kind = DockSchemaToken::LITERAL;
			token.end = end_of_quote(c == '\'' ? i : i + 1);
		} else if (c == '"' || c == '`' || c == '[') {
			token.kind = DockSchemaToken::QUOTED;
			token.end = end_of_quote(i);
		} else if (is_digit(c) || (c == '.' && is_digit(next))) {
			token.kind = DockSchemaToken::LITERAL;
			const bool hex = c == '0' && (next == 'x' || next == 'X');
			while (token.end < length) {
				const char32_t d = p_sql[token.end];
				const bool exponent_sign = !hex && (d == '+' || d == '-') && (p_sql[token.end - 1] == 'e' || p_sql[token.end - 1] == 'E');
				if (!_dock_schema_is_name_char(d) && d != '.' && !exponent_sign) {
					break;
				}
				token.end++;
			}
		} else if (_dock_schema_is_name_char(c)) {
			token.kind = DockSchemaToken::WORD;
			while (token.end < length && _dock_schema_is_name_char(p_sql[token.end])) {
				token.end++;
			}
			token.word = p_sql.substr(i, token.end - i).to_upper();
		} else {
			token.kind = c;
		}
		i = token.end;
		tokens.push_back(token);
	}
	return tokens;
}

// The text of the tokens [p_from, p_to) as written; a line break or a comment between two tokens becomes one space.
static String _dock_schema_text(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_from, int p_to) {
	String text;
	for (int i = p_from; i < p_to; i++) {
		const DockSchemaToken &token = p_tokens[i];
		if (i > p_from) {
			const String gap = p_sql.substr(p_tokens[i - 1].end, token.start - p_tokens[i - 1].end);
			text += gap.lstrip(" ").is_empty() ? gap : String(" ");
		}
		text += p_sql.substr(token.start, token.end - token.start);
	}
	return text;
}

// The name a token stands for: `"a""b"` is a"b.
static String _dock_schema_name_of(const String &p_sql, const DockSchemaToken &p_token) {
	const String text = p_sql.substr(p_token.start, p_token.end - p_token.start);
	if (p_token.kind == DockSchemaToken::WORD || text.length() < 2) {
		return text;
	}
	const String quote = text.left(1);
	const String inner = text.substr(1, text.length() - 2);
	return quote == "[" ? inner : inner.replace(quote + quote, quote);
}

// A name as people write it: quoted only when SQLite needs it.
static String _dock_schema_write_name(const String &p_name) {
	const CharString utf8 = p_name.utf8();
	bool plain = !p_name.is_empty() && !is_digit(p_name[0]) && p_name[0] != '$';
	for (int i = 0; i < p_name.length(); i++) {
		plain = plain && _dock_schema_is_name_char(p_name[i]);
	}
	const String upper = p_name.to_upper();
	plain = plain && upper != "TRUE" && upper != "FALSE" && sqlite3_keyword_check(utf8.get_data(), utf8.length()) == 0;
	return plain ? p_name : SQLiteDatabaseDockSchema::quote(p_name);
}

static int _dock_schema_find_column(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns, const String &p_name) {
	for (int i = 0; i < p_columns.size(); i++) {
		if (p_columns[i].name.nocasecmp_to(p_name) == 0) {
			return i;
		}
	}
	return -1;
}

// Whether the text is one text in '...' or one closed pair of brackets, with nothing behind it.
static bool _dock_schema_is_one_value(const String &p_text) {
	if (p_text.length() < 2) {
		return false;
	}
	if (p_text.begins_with("'") && p_text.ends_with("'")) {
		return !p_text.substr(1, p_text.length() - 2).replace("''", "").contains_char('\'');
	}
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_text);
	if (tokens.is_empty() || tokens[0].kind != '(') {
		return false;
	}
	int depth = 0;
	for (const DockSchemaToken &token : tokens) {
		depth += token.kind == '(' ? 1 : (token.kind == ')' ? -1 : 0);
		if (depth == 0) {
			return token.end == p_text.length();
		}
	}
	return false;
}

// `PRIMARY KEY` or `REFERENCES ...` with its extra text: a name in front (`CONSTRAINT pk`), the rest behind.
static String _dock_schema_rule_sql(const String &p_rule, const String &p_extra) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_extra);
	const int count = tokens.size();
	const int name_end = count >= 2 && tokens[0].word == "CONSTRAINT" ? 2 : 0;
	const String name = name_end > 0 ? _dock_schema_text(p_extra, tokens, 0, name_end) + " " : String();
	return name + p_rule + (count > name_end ? " " : "") + _dock_schema_text(p_extra, tokens, name_end, count);
}

// The extra text of a key in a key of two or more columns: that has no AUTOINCREMENT and no order.
static String _dock_schema_shared_key_extra(const String &p_extra) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_extra);
	const int count = tokens.size();
	PackedStringArray parts;
	int from = 0;
	for (int i = count >= 2 && tokens[0].word == "CONSTRAINT" ? 2 : 0; i <= count; i++) {
		if (i == count || tokens[i].word == "AUTOINCREMENT" || tokens[i].word == "ASC" || tokens[i].word == "DESC") {
			if (i > from) {
				parts.push_back(_dock_schema_text(p_extra, tokens, from, i));
			}
			from = i + 1;
		}
	}
	return String(" ").join(parts);
}

// The columns of the primary key by `key_order`, those without one last.
static Vector<int> _dock_schema_get_keys(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns) {
	Vector<int> keys;
	auto order_of = [&](int p_index) {
		const int order = p_columns[p_index].key_order;
		return order > 0 ? order : INT_MAX;
	};
	for (int i = 0; i < p_columns.size(); i++) {
		if (p_columns[i].is_primary()) {
			int at = keys.size();
			while (at > 0 && order_of(keys[at - 1]) > order_of(i)) {
				at--;
			}
			keys.insert(at, i);
		}
	}
	return keys;
}

void SQLiteDatabaseDockSchema::set_key(Vector<ColumnSpec> &r_columns, int p_column, Key p_key) {
	ERR_FAIL_INDEX(p_column, r_columns.size());
	Vector<int> keys = _dock_schema_get_keys(r_columns);
	ColumnSpec *columns = r_columns.ptrw();
	ColumnSpec &column = columns[p_column];
	const bool was_primary = column.is_primary();
	column.key = p_key;
	if (column.is_primary() && !was_primary) {
		keys.push_back(p_column);
	} else if (!column.is_primary()) {
		keys.erase(p_column);
		if (was_primary && !keys.is_empty() && columns[keys[0]].key_extra.is_empty()) {
			columns[keys[0]].key_extra = _dock_schema_shared_key_extra(column.key_extra);
		}
		column.key_extra = String();
		column.key_order = 0;
	}
	for (int i = 0; i < keys.size(); i++) {
		columns[keys[i]].key_order = i + 1;
	}
}

PackedStringArray SQLiteDatabaseDockSchema::get_hidden_rules(const TableSpec &p_table, int p_column) {
	PackedStringArray rules;
	ERR_FAIL_INDEX_V(p_column, p_table.columns.size(), rules);
	const ColumnSpec &column = p_table.columns[p_column];
	const bool shared = _dock_schema_get_keys(p_table.columns).size() > 1;
	for (const String &rule : { shared ? _dock_schema_shared_key_extra(column.key_extra) : column.key_extra, column.references_extra, column.extra_sql }) {
		if (!rule.is_empty()) {
			rules.push_back(rule);
		}
	}
	return rules;
}

static String _dock_schema_column_sql(const SQLiteDatabaseDockSchema::ColumnSpec &p_column, bool p_inline_key) {
	String sql = _dock_schema_write_name(p_column.name) + (p_column.type.is_empty() ? "" : " ") + p_column.type;
	if (p_inline_key) {
		sql += " " + _dock_schema_rule_sql("PRIMARY KEY", p_column.key_extra);
	}
	if (p_column.not_null) {
		sql += " NOT NULL";
	}
	if (!p_column.default_sql.is_empty()) {
		sql += " DEFAULT " + p_column.default_sql;
	}
	if (p_column.is_foreign() && !p_column.references_table.is_empty()) {
		const String target = p_column.references_column.is_empty() ? String() : "(" + _dock_schema_write_name(p_column.references_column) + ")";
		sql += " " + _dock_schema_rule_sql("REFERENCES " + _dock_schema_write_name(p_column.references_table) + target, p_column.references_extra);
	}
	return sql + (p_column.extra_sql.is_empty() ? "" : " ") + p_column.extra_sql;
}

String SQLiteDatabaseDockSchema::build_create_sql(const TableSpec &p_table) {
	if (!p_table.typed_sql.is_empty()) {
		return p_table.typed_sql;
	}
	const Vector<int> keys = _dock_schema_get_keys(p_table.columns);
	PackedStringArray parts;
	for (int i = 0; i < p_table.columns.size(); i++) {
		parts.push_back(_dock_schema_column_sql(p_table.columns[i], keys.size() == 1 && keys[0] == i));
	}
	if (keys.size() > 1) {
		PackedStringArray names;
		String extra;
		for (const int key : keys) {
			names.push_back(_dock_schema_write_name(p_table.columns[key].name));
			extra = extra.is_empty() ? _dock_schema_shared_key_extra(p_table.columns[key].key_extra) : extra;
		}
		parts.push_back(_dock_schema_rule_sql("PRIMARY KEY (" + String(", ").join(names) + ")", extra));
	}
	parts.append_array(p_table.extra_sql);
	return "CREATE TABLE " + _dock_schema_write_name(p_table.name) + " (\n    " + String(",\n    ").join(parts) + "\n)" + (p_table.options.is_empty() ? "" : " ") + p_table.options + ";";
}

String SQLiteDatabaseDockSchema::build_create_sql(const String &p_table, const Vector<ColumnSpec> &p_columns) {
	TableSpec table;
	table.name = p_table;
	table.columns = p_columns;
	for (ColumnSpec &column : table.columns) {
		column.type = column.type.is_empty() ? String("TEXT") : column.type;
	}
	return build_create_sql(table);
}

// Whether the token starts a rule of a column. `SET NULL`, `SET DEFAULT`, `DEFAULT NULL` and `NOT DEFERRABLE` do not.
static bool _dock_schema_starts_rule(const LocalVector<DockSchemaToken> &p_tokens, int p_index) {
	const String &word = p_tokens[p_index].word;
	const String previous = p_index > 0 ? p_tokens[p_index - 1].word : String();
	const String next = p_index + 1 < int(p_tokens.size()) ? p_tokens[p_index + 1].word : String();
	if (word == "NOT") {
		return next == "NULL";
	}
	if (word == "NULL") {
		return previous != "NOT" && previous != "SET" && previous != "DEFAULT";
	}
	if (word == "DEFAULT") {
		return previous != "SET";
	}
	if (word == "GENERATED") {
		return next == "ALWAYS";
	}
	if (word == "AS") {
		return previous != "ALWAYS";
	}
	return word == "CONSTRAINT" || word == "PRIMARY" || word == "UNIQUE" || word == "CHECK" || word == "REFERENCES" || word == "COLLATE";
}

// The next rule of a column after p_from, outside parentheses, or p_to.
static int _dock_schema_next_rule(const LocalVector<DockSchemaToken> &p_tokens, int p_from, int p_to) {
	int depth = 0;
	for (int i = p_from; i < p_to; i++) {
		if (i > p_from && depth == 0 && _dock_schema_starts_rule(p_tokens, i)) {
			return i;
		}
		depth += p_tokens[i].kind == '(' ? 1 : (p_tokens[i].kind == ')' ? -1 : 0);
	}
	return p_to;
}

static void _dock_schema_set_primary(SQLiteDatabaseDockSchema::ColumnSpec &r_column, int p_order, const String &p_extra) {
	r_column.key = r_column.is_foreign() ? SQLiteDatabaseDockSchema::Key::PRIMARY_FOREIGN : SQLiteDatabaseDockSchema::Key::PRIMARY;
	r_column.key_order = p_order;
	r_column.key_extra = p_extra.strip_edges();
}

// `REFERENCES table [(column)] ...` in the tokens [p_from, p_to). False when the column has a foreign key already.
static bool _dock_schema_read_reference(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_from, int p_to, const String &p_name, SQLiteDatabaseDockSchema::ColumnSpec &r_column) {
	if (r_column.is_foreign() || p_from + 1 >= p_to) {
		return false;
	}
	int rest = p_from + 2;
	if (rest + 2 < p_to && p_tokens[rest].kind == '(') {
		if (p_tokens[rest + 2].kind != ')') {
			return false;
		}
		r_column.references_column = _dock_schema_name_of(p_sql, p_tokens[rest + 1]);
		rest += 3;
	}
	r_column.references_table = _dock_schema_name_of(p_sql, p_tokens[p_from + 1]);
	r_column.references_extra = (p_name + _dock_schema_text(p_sql, p_tokens, rest, p_to)).strip_edges();
	r_column.key = r_column.is_primary() ? SQLiteDatabaseDockSchema::Key::PRIMARY_FOREIGN : SQLiteDatabaseDockSchema::Key::FOREIGN;
	return true;
}

// One column definition. False when a part of it has no field.
static bool _dock_schema_read_column(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_from, int p_to, SQLiteDatabaseDockSchema::ColumnSpec &r_column) {
	bool complete = true;
	int i = _dock_schema_next_rule(p_tokens, p_from, p_to);
	r_column.name = _dock_schema_name_of(p_sql, p_tokens[p_from]);
	r_column.type = _dock_schema_text(p_sql, p_tokens, p_from + 1, i);
	while (i < p_to) {
		String name;
		if (p_tokens[i].word == "CONSTRAINT") {
			const int named = i;
			i += 2;
			if (i >= p_to || p_tokens[i].word == "CONSTRAINT" || !_dock_schema_starts_rule(p_tokens, i)) {
				return false;
			}
			name = _dock_schema_text(p_sql, p_tokens, named, i) + " ";
		}
		const int end = _dock_schema_next_rule(p_tokens, i, p_to);
		const String &word = p_tokens[i].word;
		if (word == "PRIMARY") {
			_dock_schema_set_primary(r_column, 1, name + _dock_schema_text(p_sql, p_tokens, i + 2, end));
		} else if (word == "NOT") {
			complete = complete && name.is_empty() && end == i + 2;
			r_column.not_null = true;
		} else if (word == "DEFAULT") {
			complete = complete && name.is_empty() && r_column.default_sql.is_empty();
			r_column.default_sql = _dock_schema_text(p_sql, p_tokens, i + 1, end);
		} else if (word == "REFERENCES") {
			complete = _dock_schema_read_reference(p_sql, p_tokens, i, end, name, r_column) && complete;
		} else {
			r_column.extra_sql += (r_column.extra_sql.is_empty() ? "" : " ") + name + _dock_schema_text(p_sql, p_tokens, i, end);
		}
		i = end;
	}
	return complete;
}

// One rule of the table: the primary key and a foreign key of one column go to their columns, the rest stays as text. False
// when a part of the rule has no field.
static bool _dock_schema_read_table_rule(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_from, int p_to, SQLiteDatabaseDockSchema::TableSpec &r_table) {
	int i = p_from;
	String name;
	if (p_tokens[i].word == "CONSTRAINT" && i + 2 < p_to) {
		i += 2;
		name = _dock_schema_text(p_sql, p_tokens, p_from, i) + " ";
	}
	if (p_tokens[i].word == "PRIMARY") {
		int order = 0;
		int first = -1;
		i += 3; // PRIMARY KEY (
		while (i < p_to && p_tokens[i].kind != ')') {
			const int column = _dock_schema_find_column(r_table.columns, _dock_schema_name_of(p_sql, p_tokens[i]));
			if (column < 0 || i + 1 >= p_to || r_table.columns[column].is_primary()) {
				return false;
			}
			_dock_schema_set_primary(r_table.columns.write[column], ++order, String());
			first = first < 0 ? column : first;
			i++;
			if (p_tokens[i].word == "AUTOINCREMENT") {
				name += "AUTOINCREMENT";
				i++;
			} else if (p_tokens[i].kind == ',') {
				i++;
			} else if (p_tokens[i].kind != ')') {
				return false; // COLLATE, ASC or DESC.
			}
		}
		const int rest = i + 1;
		if (first < 0 || (rest < p_to && (p_to != rest + 3 || p_tokens[rest].word != "ON"))) {
			return false; // Another rule without a comma in front.
		}
		const String conflict = _dock_schema_text(p_sql, p_tokens, rest, p_to);
		const bool counted = name.ends_with("AUTOINCREMENT");
		_dock_schema_set_primary(r_table.columns.write[first], 1, counted ? name.trim_suffix("AUTOINCREMENT") + conflict + " AUTOINCREMENT" : name + conflict);
		return true;
	}
	if (p_tokens[i].word == "FOREIGN" && i + 6 < p_to && p_tokens[i + 4].kind == ')') {
		const int column = _dock_schema_find_column(r_table.columns, _dock_schema_name_of(p_sql, p_tokens[i + 3]));
		const bool alone = _dock_schema_next_rule(p_tokens, i + 5, p_to) == p_to; // No other rule without a comma in front.
		if (column >= 0 && alone && _dock_schema_read_reference(p_sql, p_tokens, i + 5, p_to, name, r_table.columns.write[column])) {
			return true;
		}
		if (!alone) {
			return false;
		}
	}
	r_table.extra_sql.push_back(_dock_schema_text(p_sql, p_tokens, p_from, p_to));
	// A comma between two rules may be missing: the list would not show a key in this text.
	int depth = 0;
	for (int at = i; at < p_to; at++) {
		if (at > i && depth == 0 && (p_tokens[at].word == "PRIMARY" || p_tokens[at].word == "FOREIGN")) {
			return false;
		}
		depth += p_tokens[at].kind == '(' ? 1 : (p_tokens[at].kind == ')' ? -1 : 0);
	}
	return true;
}

// Fills the table from a statement SQLite has accepted; p_open is its opening parenthesis. False when a part has no field.
static bool _dock_schema_read_body(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_open, SQLiteDatabaseDockSchema::TableSpec &r_table) {
	bool complete = true;
	bool rules = false;
	int depth = 0;
	int from = p_open + 1;
	int i = p_open;
	for (; i < int(p_tokens.size()); i++) {
		const char32_t kind = p_tokens[i].kind;
		depth += kind == '(' ? 1 : (kind == ')' ? -1 : 0);
		if (depth > 1 || (depth == 1 && kind != ',') || from >= i) {
			continue;
		}
		const String &word = p_tokens[from].word;
		rules = rules || word == "CONSTRAINT" || word == "PRIMARY" || word == "UNIQUE" || word == "CHECK" || word == "FOREIGN";
		if (rules) {
			complete = _dock_schema_read_table_rule(p_sql, p_tokens, from, i, r_table) && complete;
		} else {
			SQLiteDatabaseDockSchema::ColumnSpec column;
			complete = _dock_schema_read_column(p_sql, p_tokens, from, i, column) && complete;
			r_table.columns.push_back(column);
		}
		from = i + 1;
		if (depth == 0) {
			break;
		}
	}
	int end = i + 1;
	while (end < int(p_tokens.size()) && p_tokens[end].kind != ';') {
		end++;
	}
	r_table.options = _dock_schema_text(p_sql, p_tokens, i + 1, end);
	return complete;
}

// The first words of a statement for a message: `CREATE UNIQUE INDEX`, `SELECT`.
static String _dock_schema_statement_name(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_from) {
	String name = _dock_schema_text(p_sql, p_tokens, p_from, p_from + 1).to_upper();
	for (int i = p_from + 1; name.begins_with("CREATE") && i < MIN(p_from + 3, int(p_tokens.size())) && !p_tokens[i].word.is_empty(); i++) {
		const String &word = p_tokens[i].word;
		name += " " + word;
		if (word == "TABLE" || word == "INDEX" || word == "VIEW" || word == "TRIGGER") {
			break;
		}
	}
	return name;
}

// Checks that the text is one plain CREATE TABLE statement, before SQLite sees it. Returns what else it found, or empty;
// `r_open` is the token after the table name.
static String _dock_schema_read_head(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, String &r_name, int &r_open) {
	const int count = p_tokens.size();
	const String statement = _dock_schema_statement_name(p_sql, p_tokens, 0);
	if (statement != "CREATE TABLE") {
		return statement;
	}
	int i = 2;
	if (i + 1 < count && p_tokens[i].word == "IF" && p_tokens[i + 1].word == "NOT") {
		i += 3;
	}
	if (i + 2 < count && p_tokens[i + 1].kind == '.') {
		if (_dock_schema_name_of(p_sql, p_tokens[i]).to_lower() == "temp") {
			return "CREATE TEMP TABLE";
		}
		i += 2;
	}
	r_name = i < count ? _dock_schema_name_of(p_sql, p_tokens[i]) : String();
	r_open = i + 1;
	if (r_open < count && p_tokens[r_open].word == "AS") {
		return "CREATE TABLE ... AS SELECT";
	}
	bool ended = false;
	for (; i < count; i++) {
		if (ended && p_tokens[i].kind != ';') {
			const String second = _dock_schema_statement_name(p_sql, p_tokens, i);
			return second == statement ? String("a second CREATE TABLE") : second;
		}
		ended = ended || p_tokens[i].kind == ';';
	}
	return String();
}

// Runs the first statement of the text in an empty database in memory. Null and the message of SQLite on an error.
static Ref<SQLiteDatabase> _dock_schema_create_in_memory(const String &p_sql, String &r_message, int *r_error_line = nullptr) {
	Ref<SQLiteDatabase> database;
	database.instantiate();
	Error err = database->open(":memory:");
	if (err == OK) {
		Ref<SQLiteStatement> statement = database->prepare(p_sql);
		if (statement.is_null()) {
			err = FAILED;
			const int offset = sqlite3_error_offset(database->get_handle());
			if (r_error_line != nullptr && offset >= 0) {
				*r_error_line = String::utf8(p_sql.utf8().get_data(), offset).count("\n");
			}
		} else if (statement->step() == SQLiteStatement::STEP_RESULT_ERROR) {
			err = FAILED;
		}
	}
	if (err != OK) {
		r_message = database->get_last_error_message();
		database->close();
		return Ref<SQLiteDatabase>();
	}
	return database;
}

// What SQLite knows about a table, to compare two of them: columns, keys, indexes and options, not the CHECK rules.
static String _dock_schema_describe(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	const char *queries[] = {
		"SELECT wr, strict FROM pragma_table_list WHERE schema = 'main' AND name = ? COLLATE NOCASE;",
		"SELECT name, upper(type), \"notnull\", dflt_value IS NULL, pk, hidden FROM pragma_table_xinfo(?);",
		"SELECT seq, \"table\", \"from\", \"to\", on_update, on_delete, \"match\" FROM pragma_foreign_key_list(?) ORDER BY 2, 3, 4, 1;",
		"SELECT il.origin, (SELECT group_concat(ix.cid || ' ' || ix.\"desc\" || ' ' || ix.coll) FROM pragma_index_xinfo(il.name) AS ix) AS cells FROM pragma_index_list(?) AS il ORDER BY 1, 2;",
	};
	String text;
	for (const char *query : queries) {
		text += Variant(p_database->query(query, varray(p_table))).stringify() + "\n";
	}
	return text;
}

Error SQLiteDatabaseDockSchema::read_create_sql(const String &p_sql, TableSpec &r_table, String &r_message, int *r_error_line) {
	r_message = String();
	if (r_error_line != nullptr) {
		*r_error_line = -1;
	}
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_sql);
	if (tokens.is_empty()) {
		r_message = TTR("Enter a CREATE TABLE statement.");
		return ERR_INVALID_DATA;
	}
	TableSpec table;
	int open = 0;
	const String found = _dock_schema_read_head(p_sql, tokens, table.name, open);
	if (!found.is_empty()) {
		r_message = vformat(TTR("Only one CREATE TABLE statement is allowed here. Found: %s."), found);
		return ERR_INVALID_DATA;
	}
	const Ref<SQLiteDatabase> database = _dock_schema_create_in_memory(p_sql, r_message, r_error_line);
	if (database.is_null()) {
		return ERR_PARSE_ERROR;
	}
	const bool complete = _dock_schema_read_body(p_sql, tokens, open, table);

	// The safety net: the statement built from the list has to make the same table and to read the same again.
	const String rebuilt_sql = build_create_sql(table);
	String ignored;
	const Ref<SQLiteDatabase> rebuilt = _dock_schema_create_in_memory(rebuilt_sql, ignored);
	table.list_locked = !complete || rebuilt.is_null() || _dock_schema_describe(database, table.name) != _dock_schema_describe(rebuilt, table.name);
	if (!table.list_locked) {
		const LocalVector<DockSchemaToken> rebuilt_tokens = _dock_schema_tokenize(rebuilt_sql);
		TableSpec again;
		const bool plain = _dock_schema_read_head(rebuilt_sql, rebuilt_tokens, again.name, open).is_empty();
		table.list_locked = !plain || !_dock_schema_read_body(rebuilt_sql, rebuilt_tokens, open, again) || build_create_sql(again) != rebuilt_sql;
	}
	table.typed_sql = p_sql;
	r_table = table;
	return OK;
}

// Lets SQLite run `ALTER TABLE <name> <p_change>` on the new table in memory and takes the names and rules from the result.
static Error _dock_schema_alter(SQLiteDatabaseDockSchema::TableSpec &r_table, const String &p_change, String &r_message) {
	r_message = TTR("This table can only be edited in Advanced.");
	if (r_table.list_locked) {
		return ERR_LOCKED; // The list does not hold every rule.
	}
	SQLiteDatabaseDockSchema::TableSpec table = r_table;
	table.typed_sql = String();
	const Ref<SQLiteDatabase> database = _dock_schema_create_in_memory(SQLiteDatabaseDockSchema::build_create_sql(table), r_message);
	if (database.is_null()) {
		return ERR_INVALID_DATA;
	}
	if (database->execute("ALTER TABLE " + SQLiteDatabaseDockSchema::quote(table.name) + " " + p_change + ";") != OK) {
		r_message = database->get_last_error_message();
		return ERR_INVALID_DATA;
	}
	const TypedArray<Dictionary> rows = database->query("SELECT sql FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite\\_%' ESCAPE '\\';");
	ERR_FAIL_COND_V(rows.size() != 1, ERR_BUG);
	const String sql = Dictionary(rows[0])["sql"];
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(sql);
	SQLiteDatabaseDockSchema::TableSpec changed;
	int open = 0;
	if (!_dock_schema_read_head(sql, tokens, changed.name, open).is_empty() || !_dock_schema_read_body(sql, tokens, open, changed) || changed.columns.size() != table.columns.size()) {
		return ERR_INVALID_DATA;
	}
	// Only what holds names: a foreign key without a target yet is not in the statement and stays as it is.
	table.name = changed.name;
	table.extra_sql = changed.extra_sql;
	for (int i = 0; i < table.columns.size(); i++) {
		SQLiteDatabaseDockSchema::ColumnSpec &column = table.columns.write[i];
		column.name = changed.columns[i].name;
		column.extra_sql = changed.columns[i].extra_sql;
		if (column.is_foreign()) {
			column.references_table = changed.columns[i].references_table;
			column.references_column = changed.columns[i].references_column;
		}
	}
	r_table = table;
	r_message = String();
	return OK;
}

Error SQLiteDatabaseDockSchema::rename_table(TableSpec &r_table, const String &p_new_name, String &r_message) {
	return _dock_schema_alter(r_table, "RENAME TO " + _dock_schema_write_name(p_new_name.strip_edges()), r_message);
}

Error SQLiteDatabaseDockSchema::rename_column(TableSpec &r_table, int p_column, const String &p_new_name, String &r_message) {
	ERR_FAIL_INDEX_V(p_column, r_table.columns.size(), ERR_INVALID_PARAMETER);
	return _dock_schema_alter(r_table, "RENAME COLUMN " + quote(r_table.columns[p_column].name) + " TO " + _dock_schema_write_name(p_new_name.strip_edges()), r_message);
}

// The properties a class takes from its base classes, in snake_case. No object is made: a base class may be abstract.
static HashSet<String> _dock_schema_inherited_names(const Ref<Script> &p_script, const StringName &p_class) {
	List<PropertyInfo> properties;
	if (p_script.is_valid()) {
		const Ref<Script> base = p_script->get_base_script();
		if (base.is_valid()) {
			base->get_script_property_list(&properties);
		}
		ClassDB::get_property_list(p_script->get_instance_base_type(), &properties);
	} else {
		ClassDB::get_property_list(ClassDB::get_parent_class(p_class), &properties);
	}
	HashSet<String> names;
	for (const PropertyInfo &property : properties) {
		if (property.usage & PROPERTY_USAGE_STORAGE) { // No group or category.
			names.insert(String(property.name).to_snake_case());
		}
	}
	return names;
}

Error SQLiteDatabaseDockSchema::get_class_columns(const Variant &p_class, bool p_inherited, Vector<ColumnSpec> &r_columns, PackedStringArray &r_left_out, String &r_message) {
	r_message = String();
	Ref<Script> script = p_class;
	StringName class_name = script.is_valid() ? script->get_instance_base_type() : StringName(String(p_class));
	String title = class_name;
	if (script.is_null() && ScriptServer::is_global_class(class_name)) {
		script = ResourceLoader::load(ScriptServer::get_global_class_path(class_name));
		class_name = ScriptServer::get_global_class_native_base(class_name);
	}
	if (script.is_valid() && p_class.get_type() == Variant::OBJECT) {
		title = script->get_global_name().is_empty() ? script->get_path().get_file().get_basename() : String(script->get_global_name());
	}
	if (script.is_null() && (ScriptServer::is_global_class(title) || !ClassDB::class_exists(class_name))) {
		r_message = vformat(TTR("%s has no columns to take."), title);
		return ERR_INVALID_PARAMETER;
	}

	const Ref<SQLiteOptions> options = SQLiteOptions::create_from_project_settings();
	PackedStringArray left_out;
	if (!p_inherited) {
		const Ref<DataLayout> layout = DataLayout::create_from_class(script.is_valid() ? Variant(script) : Variant(String(class_name)));
		if (layout.is_null()) {
			r_message = vformat(TTR("%s has no columns to take."), title);
			return ERR_INVALID_DATA;
		}
		const HashSet<String> inherited = _dock_schema_inherited_names(script, class_name);
		PackedStringArray own;
		const TypedArray<DataLayoutColumn> layout_columns = layout->get_columns();
		for (int i = 0; i < layout_columns.size(); i++) {
			const String name = Ref<DataLayoutColumn>(layout_columns[i])->get_name();
			(inherited.has(name) ? left_out : own).push_back(name);
		}
		if (own.is_empty()) {
			r_message = vformat(TTR("%s has no properties of its own."), title);
			return ERR_INVALID_DATA; // An empty selection would take all of them.
		}
		Ref<PropertySelection> selection;
		selection.instantiate();
		selection->set_properties(own);
		options->get_mapping()->set_selection(selection);
	}

	// Saving makes the table, so the columns are always the ones saving needs.
	Ref<SQLiteDatabase> database;
	database.instantiate();
	if (database->open(":memory:") != OK) {
		r_message = database->get_last_error_message();
		return ERR_CANT_OPEN;
	}
	Array objects;
	objects.set_typed(Variant::OBJECT, class_name, script);
	const Ref<DataResult> saved = SQLiteSerializer::try_serialize_to_table(database, "entries", objects, options);
	if (!saved->is_ok()) {
		r_message = saved->get_error_message();
		return saved->get_error();
	}
	r_columns = get_columns(database, "entries");
	for (ColumnSpec &column : r_columns) {
		if (column.name.to_lower() == "id") {
			column.key = Key::PRIMARY; // Preselected; the user can still pick another key.
			column.key_order = 1;
			column.not_null = true;
		}
	}
	r_left_out = left_out;
	return OK;
}

// The single-column primary key and the UNIQUE columns of one table. A partial index, an index on an expression and one with
// another collation than its column cannot be the target of a foreign key.
static void _dock_schema_add_targets(const Ref<SQLiteDatabase> &p_database, const String &p_table, Vector<SQLiteDatabaseDockSchema::ReferenceTarget> &r_targets) {
	HashSet<String> unique;
	const TypedArray<Dictionary> indexes = p_database->query("SELECT min(ix.name) AS name, min(ix.coll) AS coll FROM pragma_index_list(?) AS il, pragma_index_xinfo(il.name) AS ix WHERE il.\"unique\" = 1 AND il.partial = 0 AND ix.key = 1 GROUP BY il.name HAVING count(*) = 1 AND min(ix.cid) >= 0;", varray(p_table));
	for (int i = 0; i < indexes.size(); i++) {
		const Dictionary index = indexes[i];
		const String column = index["name"];
		const char *collation = nullptr;
		sqlite3_table_column_metadata(p_database->get_handle(), "main", p_table.utf8().get_data(), column.utf8().get_data(), nullptr, &collation, nullptr, nullptr, nullptr);
		if (String(index["coll"]).nocasecmp_to(String::utf8(collation)) == 0) {
			unique.insert(column);
		}
	}
	const Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns = SQLiteDatabaseDockSchema::get_columns(p_database, p_table);
	int keys = 0;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : columns) {
		keys += column.is_primary() ? 1 : 0;
	}
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : columns) {
		SQLiteDatabaseDockSchema::ReferenceTarget target;
		target.table = p_table;
		target.column = column.name;
		target.primary = keys == 1 && column.is_primary();
		if (target.primary || unique.has(column.name)) {
			r_targets.push_back(target);
		}
	}
}

Vector<SQLiteDatabaseDockSchema::ReferenceTarget> SQLiteDatabaseDockSchema::get_reference_targets(const Ref<SQLiteDatabase> &p_database, const TableSpec &p_table) {
	Vector<ReferenceTarget> targets;
	if (p_database.is_valid() && p_database->is_open()) {
		for (const String &table : p_database->get_table_names()) {
			_dock_schema_add_targets(p_database, table, targets);
		}
	}
	String ignored;
	const Ref<SQLiteDatabase> own = _dock_schema_create_in_memory(build_create_sql(p_table), ignored);
	if (own.is_valid()) {
		_dock_schema_add_targets(own, p_table.name, targets);
	}
	return targets;
}

Error SQLiteDatabaseDockSchema::check_references(const Ref<SQLiteDatabase> &p_database, const TableSpec &p_table, String &r_message) {
	r_message = String();
	for (const ColumnSpec &column : p_table.columns) {
		if (column.is_foreign() && column.references_table.is_empty()) {
			r_message = vformat(TTR("Pick what %s references."), column.name);
			return ERR_INVALID_DATA;
		}
	}
	String ignored;
	const Ref<SQLiteDatabase> own = _dock_schema_create_in_memory(build_create_sql(p_table), ignored);
	if (own.is_null()) {
		return OK; // SQLite says what is wrong when the statement is read or run.
	}
	// SQLite lists the foreign keys, also those of several columns.
	PackedStringArray warnings;
	const TypedArray<Dictionary> keys = own->query("SELECT \"table\" AS target, \"to\" AS cell FROM pragma_foreign_key_list(?) ORDER BY id DESC, seq;", varray(p_table.name));
	for (int i = 0; i < keys.size(); i++) {
		const Dictionary key = keys[i];
		const String target = key["target"];
		const bool self = target.nocasecmp_to(p_table.name) == 0;
		String warning;
		if (!self && (p_database.is_null() || !p_database->has_table(target))) {
			warning = vformat(TTR("The database has no table %s yet. Create it before you add rows."), target);
		} else if (key["cell"].get_type() != Variant::NIL && _dock_schema_find_column(self ? p_table.columns : get_columns(p_database, target), key["cell"]) < 0) {
			warning = vformat(TTR("The table %s has no column %s yet. Add it before you add rows."), target, String(key["cell"]));
		}
		if (!warning.is_empty() && !warnings.has(warning)) {
			warnings.push_back(warning);
		}
	}
	r_message = String("\n").join(warnings);
	return OK;
}

// SQLite returns a default without the parentheses around it: `datetime('now')` for `DEFAULT (datetime('now'))` (#1687).
static String _dock_schema_default_from_info(const String &p_default) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_default);
	const bool is_signed = tokens.size() == 2 && (tokens[0].kind == '-' || tokens[0].kind == '+') && tokens[1].kind == DockSchemaToken::LITERAL;
	return tokens.size() <= 1 || is_signed ? p_default : "(" + p_default + ")";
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
		spec.key_order = column->get_primary_key_index();
		spec.key = spec.key_order > 0 ? Key::PRIMARY : Key::NONE;
		spec.not_null = column->is_not_null();
		spec.default_sql = _dock_schema_default_from_info(column->get_default_value());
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
	spec.key = Key::NONE; // A key is added by rebuilding the table.
	spec.type = spec.type.is_empty() ? String("TEXT") : spec.type;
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
			is_key = specs[i].is_primary();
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

static bool _dock_schema_get_pragma(const Ref<SQLiteDatabase> &p_database, const String &p_name) {
	const TypedArray<Dictionary> rows = p_database->query("PRAGMA " + p_name + ";");
	return !rows.is_empty() && int64_t(Dictionary(rows[0])[p_name]) != 0;
}

// The foreign keys of a table and of every table that points to it: the rows without a target, or -1 and the message of
// SQLite when a foreign key points to columns that are no key.
struct DockSchemaOrphans {
	int64_t count = 0;
	String message;
};

static HashMap<String, DockSchemaOrphans> _dock_schema_count_orphans(const Ref<SQLiteDatabase> &p_database, const String &p_table) {
	HashMap<String, DockSchemaOrphans> orphans;
	const TypedArray<Dictionary> tables = p_database->query("SELECT DISTINCT m.name AS name FROM sqlite_master AS m JOIN pragma_foreign_key_list(m.name) AS f WHERE m.type = 'table' AND (f.\"table\" = ? COLLATE NOCASE OR m.name = ? COLLATE NOCASE);", varray(p_table, p_table));
	for (int i = 0; i < tables.size(); i++) {
		const String name = Dictionary(tables[i])["name"];
		const TypedArray<Dictionary> rows = p_database->query("SELECT count(*) AS n FROM pragma_foreign_key_check(?);", varray(name));
		DockSchemaOrphans found;
		if (rows.is_empty()) {
			found.count = -1;
			found.message = p_database->get_last_error_message();
		} else {
			found.count = Dictionary(rows[0])["n"];
		}
		orphans[name] = found;
	}
	return orphans;
}

// Runs a rebuild in one transaction (https://www.sqlite.org/lang_altertable.html#otheralter): p_statements make and fill
// p_temporary, it takes the place of p_table, p_kept_sql makes the indexes and triggers again. Before the commit SQLite has to
// understand every view and trigger, and no foreign key may lose its target; else everything is rolled back (#1687).
static Error _dock_schema_replace_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_temporary, const PackedStringArray &p_statements, const PackedStringArray &p_kept_sql, String &r_message) {
	const String table = SQLiteDatabaseDockSchema::quote(p_table);
	const String temporary = SQLiteDatabaseDockSchema::quote(p_temporary);
	// Foreign keys cannot be switched inside a transaction. With `legacy_alter_table` SQLite leaves the views and triggers alone
	// while the table is missing.
	const bool foreign_keys = _dock_schema_get_pragma(p_database, "foreign_keys");
	const bool legacy_alter = _dock_schema_get_pragma(p_database, "legacy_alter_table");
	p_database->execute("PRAGMA foreign_keys = OFF; PRAGMA legacy_alter_table = ON;");

	r_message = String();
	auto run = [&](const String &p_sql) {
		const Error result = p_database->execute(p_sql);
		if (result != OK) {
			r_message = p_database->get_last_error_message();
		}
		return result;
	};
	Error err = run("BEGIN;");
	HashMap<String, DockSchemaOrphans> before;
	if (err == OK) {
		before = _dock_schema_count_orphans(p_database, p_table);
	}
	for (int i = 0; err == OK && i < p_statements.size(); i++) {
		err = run(p_statements[i]);
	}
	if (err == OK) {
		err = run("DROP TABLE " + table + "; ALTER TABLE " + temporary + " RENAME TO " + table + ";");
	}
	for (int i = 0; err == OK && i < p_kept_sql.size(); i++) {
		err = run(p_kept_sql[i]);
		if (err != OK) {
			// SQLite names only the column that is missing.
			const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_kept_sql[i]);
			int at = 0;
			while (at < int(tokens.size()) && tokens[at].word != "INDEX" && tokens[at].word != "TRIGGER") {
				at++;
			}
			const String name = at + 1 < int(tokens.size()) ? _dock_schema_name_of(p_kept_sql[i], tokens[at + 1]) : p_kept_sql[i];
			r_message = vformat(TTR("%s of the table %s needs what the change removes: %s"), name, p_table, r_message);
		}
	}
	if (err == OK) {
		// A rename reads every view and trigger: SQLite names the first one that does not fit any more.
		err = run("PRAGMA legacy_alter_table = OFF; SAVEPOINT dock_check; ALTER TABLE " + table + " RENAME TO " + temporary + "; ROLLBACK TO dock_check; RELEASE dock_check;");
	}
	if (err == OK) {
		for (const KeyValue<String, DockSchemaOrphans> &after : _dock_schema_count_orphans(p_database, p_table)) {
			const DockSchemaOrphans *old = before.getptr(after.key);
			const int64_t old_count = old ? old->count : 0;
			if (old_count < 0 || (after.value.count >= 0 && after.value.count <= old_count)) {
				continue; // As before the rebuild.
			}
			err = ERR_INVALID_DATA;
			r_message = after.value.count < 0 ? after.value.message : vformat(TTR("Rows of the table %s would point to rows that do not exist."), after.key);
			break;
		}
	}
	if (err == OK) {
		err = run("COMMIT;");
	}
	if (err != OK && p_database->is_in_transaction()) {
		p_database->rollback();
	}
	p_database->execute(String("PRAGMA legacy_alter_table = ") + (legacy_alter ? "ON" : "OFF") + "; PRAGMA foreign_keys = " + (foreign_keys ? "ON" : "OFF") + ";");
	return err;
}

Error SQLiteDatabaseDockSchema::rebuild_table(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, const PackedStringArray &p_old_names, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null() || p_old_names.size() != p_columns.size(), ERR_INVALID_PARAMETER);
	const Vector<ColumnSpec> old_specs = get_columns(p_database, p_table);

	// Indexes and triggers of the table are created again after the rebuild; one that names a lost column stops it.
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

	PackedStringArray statements;
	statements.push_back(build_create_sql(temporary, p_columns));
	if (!targets.is_empty()) {
		statements.push_back("INSERT INTO " + quote(temporary) + " (" + String(", ").join(targets) + ") SELECT " + String(", ").join(sources) + " FROM " + quote(p_table) + ";");
	}
	return _dock_schema_replace_table(p_database, p_table, temporary, statements, extras, r_message);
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
