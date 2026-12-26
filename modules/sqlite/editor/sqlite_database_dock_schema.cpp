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

// Fills the table from a statement SQLite has accepted; p_open is its opening parenthesis. False when a part has no field,
// `r_unknown` is then the first one.
static bool _dock_schema_read_body(const String &p_sql, const LocalVector<DockSchemaToken> &p_tokens, int p_open, SQLiteDatabaseDockSchema::TableSpec &r_table, String *r_unknown = nullptr) {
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
		if (!complete && r_unknown != nullptr && r_unknown->is_empty()) {
			*r_unknown = _dock_schema_text(p_sql, p_tokens, from, i);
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

String SQLiteDatabaseDockSchema::get_trigger_table(const String &p_sql) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_sql);
	for (uint32_t i = 0; i + 1 < tokens.size(); i++) {
		if (tokens[i].word == "ON") {
			const bool has_schema = i + 3 < tokens.size() && tokens[i + 2].kind == '.';
			return _dock_schema_name_of(p_sql, tokens[has_schema ? i + 3 : i + 1]);
		}
	}
	return String();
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

static bool _dock_schema_get_pragma(const Ref<SQLiteDatabase> &p_database, const String &p_name) {
	const TypedArray<Dictionary> rows = p_database->query("PRAGMA " + p_name + ";");
	return !rows.is_empty() && int64_t(Dictionary(rows[0])[p_name]) != 0;
}

static int64_t _dock_schema_get_version(const Ref<SQLiteDatabase> &p_database) {
	const TypedArray<Dictionary> rows = p_database->query("PRAGMA schema_version;");
	return rows.is_empty() ? int64_t(-1) : int64_t(Dictionary(rows[0])["schema_version"]);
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
	ERR_FAIL_COND_V(p_database.is_null(), ERR_INVALID_PARAMETER);
	const String new_name = p_new_name.strip_edges();
	const TypedArray<Dictionary> tables = p_database->query("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ? COLLATE NOCASE;", varray(p_table));
	if (tables.is_empty()) {
		r_message = vformat(TTR("The database has no table %s."), p_table);
		return ERR_DOES_NOT_EXIST;
	}
	// SQLite renames the table in memory and writes the statement of the copy: every rule stays, a foreign key to itself follows.
	const Ref<SQLiteDatabase> memory = _dock_schema_create_in_memory(Dictionary(tables[0])["sql"], r_message);
	if (memory.is_null()) {
		return ERR_INVALID_DATA;
	}
	TypedArray<Dictionary> renamed;
	if (memory->execute("ALTER TABLE " + quote(p_table) + " RENAME TO " + quote(new_name) + ";") == OK) {
		renamed = memory->query("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ?;", varray(new_name));
	}
	if (renamed.is_empty()) {
		r_message = memory->get_last_error_message();
		return ERR_INVALID_DATA;
	}
	PackedStringArray names;
	for (const ColumnSpec &spec : get_columns(p_database, p_table)) {
		names.push_back(quote(spec.name));
	}
	const String column_list = String(", ").join(names);
	PackedStringArray statements;
	statements.push_back(String(Dictionary(renamed[0])["sql"]) + ";");
	// OR ABORT: a rule with ON CONFLICT IGNORE or REPLACE must not drop rows.
	statements.push_back("INSERT OR ABORT INTO " + quote(new_name) + " (" + column_list + ") SELECT " + column_list + " FROM " + quote(p_table) + ";");
	// The indexes and triggers come along (#877): `<new table>_<name>` on the copy. Automatic indexes have no SQL.
	const TypedArray<Dictionary> objects = p_database->query("SELECT type, name, sql FROM sqlite_master WHERE tbl_name = ? AND type IN ('index', 'trigger') AND sql IS NOT NULL ORDER BY type, name;", varray(p_table));
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		const String copy = copy_object_sql(object["sql"], object["name"], p_table, new_name);
		if (copy.is_empty()) {
			r_message = vformat(TTR("The %s \"%s\" could not be copied."), String(object["type"]), String(object["name"]));
			return ERR_PARSE_ERROR;
		}
		statements.push_back(copy + ";");
	}
	// Rows that point to nothing are copied as they are.
	const bool foreign_keys = _dock_schema_get_pragma(p_database, "foreign_keys");
	p_database->execute("PRAGMA foreign_keys = OFF;");
	const Error err = _dock_schema_run(p_database, statements, r_message);
	if (foreign_keys) {
		p_database->execute("PRAGMA foreign_keys = ON;");
	}
	return err;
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

// `rowid` or another name of it when the rows have a rowid that no column of the new table holds, else empty (#1617).
static String _dock_schema_find_rowid(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_new_table) {
	const String rowid_sql = "SELECT 1 FROM pragma_table_list WHERE schema = 'main' AND type = 'table' AND wr = 0 AND name = ? COLLATE NOCASE;";
	const String key_sql = "SELECT 1 WHERE EXISTS (SELECT 1 FROM pragma_table_info(?) WHERE pk > 0) AND NOT EXISTS (SELECT 1 FROM pragma_index_list(?) WHERE origin = 'pk');";
	if (p_database->query(rowid_sql, varray(p_table)).is_empty() || p_database->query(rowid_sql, varray(p_new_table)).is_empty() || !p_database->query(key_sql, varray(p_new_table, p_new_table)).is_empty()) {
		return String();
	}
	for (const String &name : { String("rowid"), String("_rowid_"), String("oid") }) {
		if (p_database->query("SELECT 1 FROM pragma_table_xinfo(?) WHERE name = ? COLLATE NOCASE UNION ALL SELECT 1 FROM pragma_table_xinfo(?) WHERE name = ? COLLATE NOCASE;", varray(p_table, name, p_new_table, name)).is_empty()) {
			return name;
		}
	}
	return String();
}

// Runs a plan in one transaction (https://www.sqlite.org/lang_altertable.html#otheralter): the new table is made and filled, takes
// the place of the old one and gets its indexes, triggers and AUTOINCREMENT counter. Before the commit SQLite has to understand
// every view and trigger, and no foreign key may lose its target; else everything is rolled back (#1687). A plan without a
// `schema_version` is not compared with the database.
static Error _dock_schema_run_plan(const Ref<SQLiteDatabase> &p_database, const SQLiteDatabaseDockSchema::TableChangePlan &p_plan, String &r_message) {
	const LocalVector<DockSchemaToken> create_tokens = _dock_schema_tokenize(p_plan.create_sql);
	String temporary_name;
	int open = 0;
	r_message = _dock_schema_read_head(p_plan.create_sql, create_tokens, temporary_name, open);
	ERR_FAIL_COND_V(!r_message.is_empty(), ERR_INVALID_PARAMETER);
	const String table = SQLiteDatabaseDockSchema::quote(p_plan.table);
	const String temporary = SQLiteDatabaseDockSchema::quote(temporary_name);
	// Foreign keys cannot be switched inside a transaction. With `legacy_alter_table` SQLite leaves the views and triggers alone
	// while the table is missing.
	const bool foreign_keys = _dock_schema_get_pragma(p_database, "foreign_keys");
	const bool legacy_alter = _dock_schema_get_pragma(p_database, "legacy_alter_table");
	p_database->execute("PRAGMA foreign_keys = OFF; PRAGMA legacy_alter_table = ON;");

	auto run = [&](const String &p_sql, const Variant &p_params = Variant()) {
		const Error result = p_database->execute(p_sql, p_params);
		if (result != OK) {
			r_message = p_database->get_last_error_message();
		}
		return result;
	};
	Error err = run("BEGIN;");
	if (err == OK && p_plan.schema_version >= 0 && _dock_schema_get_version(p_database) != p_plan.schema_version) {
		err = ERR_BUSY;
		r_message = TTR("The database changed in the meantime. Nothing was changed here. Try again.");
	}
	HashMap<String, DockSchemaOrphans> before;
	TypedArray<Dictionary> counter;
	if (err == OK) {
		before = _dock_schema_count_orphans(p_database, p_plan.table);
		err = run(p_plan.create_sql);
	}
	if (err == OK && !p_plan.target_columns.is_empty()) {
		PackedStringArray targets;
		for (const String &column : p_plan.target_columns) {
			targets.push_back(SQLiteDatabaseDockSchema::quote(column));
		}
		PackedStringArray sources = p_plan.source_sql;
		const String rowid = _dock_schema_find_rowid(p_database, p_plan.table, temporary_name);
		if (!rowid.is_empty()) {
			targets.push_back(rowid);
			sources.push_back(rowid);
		}
		// OR ABORT: a rule with ON CONFLICT IGNORE or REPLACE must not drop rows.
		err = run("INSERT OR ABORT INTO " + temporary + " (" + String(", ").join(targets) + ") SELECT " + String(", ").join(sources) + " FROM " + table + ";");
	}
	if (err == OK) {
		if (!p_database->query("SELECT 1 FROM sqlite_master WHERE name = 'sqlite_sequence';").is_empty()) {
			counter = p_database->query("SELECT seq FROM sqlite_sequence WHERE name = ? COLLATE NOCASE;", varray(p_plan.table));
		}
		err = run("DROP TABLE " + table + "; ALTER TABLE " + temporary + " RENAME TO " + table + ";");
	}
	for (int i = 0; err == OK && i < p_plan.kept_sql.size(); i++) {
		const String &sql = p_plan.kept_sql[i];
		err = run(sql);
		if (err != OK) {
			// SQLite names only the column that is missing.
			const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(sql);
			int at = 0;
			while (at < int(tokens.size()) && tokens[at].word != "INDEX" && tokens[at].word != "TRIGGER") {
				at++;
			}
			const String name = at + 1 < int(tokens.size()) ? _dock_schema_name_of(sql, tokens[at + 1]) : sql;
			r_message = vformat(TTR("%s of the table %s needs what the change removes: %s"), name, p_plan.table, r_message);
		}
	}
	bool counts = false;
	for (const DockSchemaToken &token : create_tokens) {
		counts = counts || token.word == "AUTOINCREMENT";
	}
	if (err == OK && counts && !counter.is_empty()) {
		err = run("DELETE FROM sqlite_sequence WHERE name = ?;", varray(p_plan.table));
		if (err == OK) {
			err = run("INSERT INTO sqlite_sequence (name, seq) VALUES (?, ?);", varray(p_plan.table, Dictionary(counter[0])["seq"]));
		}
	}
	if (err == OK) {
		// A rename reads every view and trigger: SQLite names the first one that does not fit any more.
		err = run("PRAGMA legacy_alter_table = OFF; SAVEPOINT dock_check; ALTER TABLE " + table + " RENAME TO " + temporary + "; ROLLBACK TO dock_check; RELEASE dock_check;");
	}
	if (err == OK) {
		for (const KeyValue<String, DockSchemaOrphans> &after : _dock_schema_count_orphans(p_database, p_plan.table)) {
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

// The old column, or the conversion of its values when the new type stores them in another way.
static String _dock_schema_source_sql(const SQLiteDatabaseDockSchema::ColumnSpec &p_old, const String &p_type) {
	const bool same_kind = _dock_schema_affinity_key(p_old.type) == _dock_schema_affinity_key(p_type);
	return same_kind ? SQLiteDatabaseDockSchema::quote(p_old.name) : SQLiteDatabaseDockSchema::build_conversion_sql(p_old.name, p_type);
}

// ---- The plan of a rebuild (#1617) ----

using DockSchemaPart = SQLiteDatabaseDockSchema::TablePart;

struct DockSchemaObject {
	String type; // As in sqlite_master: table, index, view, trigger.
	String name;
	String table;
	String sql;

	String get_id() const { return type + " " + name; } // A trigger may have the name of a table.
};

static bool _dock_schema_same_name(const String &p_a, const String &p_b) {
	return p_a.nocasecmp_to(p_b) == 0;
}

static bool _dock_schema_is_virtual(const String &p_sql) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_sql);
	return tokens.size() > 1 && tokens[1].word == "VIRTUAL";
}

// Everything with a statement of its own; the shadow tables of a virtual table come with it.
static Vector<DockSchemaObject> _dock_schema_read_structure(const Ref<SQLiteDatabase> &p_database) {
	Vector<DockSchemaObject> structure;
	const TypedArray<Dictionary> rows = p_database->query(
			"SELECT type, name, tbl_name, sql FROM sqlite_master WHERE sql IS NOT NULL AND name NOT LIKE 'sqlite\\_%' ESCAPE '\\' "
			"AND NOT (type = 'table' AND name IN (SELECT name FROM pragma_table_list WHERE schema = 'main' AND type = 'shadow')) "
			"ORDER BY CASE type WHEN 'table' THEN 0 WHEN 'index' THEN 1 WHEN 'view' THEN 2 ELSE 3 END, rowid;");
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		DockSchemaObject object;
		object.type = row["type"];
		object.name = row["name"];
		object.table = row["tbl_name"];
		object.sql = row["sql"];
		structure.push_back(object);
	}
	return structure;
}

// The structure without any row in a database in memory. Null and a message when SQLite does not take a statement any more.
static Ref<SQLiteDatabase> _dock_schema_copy_structure(const Vector<DockSchemaObject> &p_structure, String &r_message) {
	Ref<SQLiteDatabase> memory;
	memory.instantiate();
	Error err = memory->open(":memory:");
	if (err == OK) {
		err = memory->execute("PRAGMA foreign_keys = OFF;");
	}
	for (int i = 0; err == OK && i < p_structure.size(); i++) {
		err = memory->execute(p_structure[i].sql);
		if (err != OK && _dock_schema_is_virtual(p_structure[i].sql)) {
			err = OK; // Its module is missing here. What reads it is found as broken.
		}
	}
	if (err != OK) {
		r_message = memory->get_last_error_message();
		return Ref<SQLiteDatabase>();
	}
	return memory;
}

// The rules in the `extra_sql` of a column, one per entry, each with its name.
static PackedStringArray _dock_schema_split_rules(const String &p_sql) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_sql);
	const int count = tokens.size();
	PackedStringArray rules;
	int from = 0;
	while (from < count) {
		const int rule = tokens[from].word == "CONSTRAINT" ? MIN(from + 2, count - 1) : from;
		const int end = _dock_schema_next_rule(tokens, rule, count);
		rules.push_back(_dock_schema_text(p_sql, tokens, from, end));
		from = end;
	}
	return rules;
}

// The comments between the tokens of a statement: the list does not keep them.
static PackedStringArray _dock_schema_get_comments(const String &p_sql) {
	PackedStringArray comments;
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_sql);
	int from = 0;
	for (int i = 0; i <= int(tokens.size()); i++) {
		const int end = i < int(tokens.size()) ? tokens[i].start : p_sql.length();
		int at = from;
		while (at < end) {
			if (_dock_schema_is_space(p_sql[at])) {
				at++;
				continue;
			}
			const bool line = p_sql[at] == '-';
			const int close = line ? p_sql.find_char('\n', at) : p_sql.find("*/", at + 2);
			const int stop = close < 0 ? end : MIN(end, close + (line ? 0 : 2));
			comments.push_back(p_sql.substr(at, stop - at).strip_edges());
			at = MAX(stop, at + 1);
		}
		from = i < int(tokens.size()) ? tokens[i].end : end;
	}
	return comments;
}

static bool _dock_schema_is_generated(const String &p_rule) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_rule);
	const uint32_t at = tokens.size() > 2 && tokens[0].word == "CONSTRAINT" ? 2 : 0;
	return at < tokens.size() && (tokens[at].word == "GENERATED" || tokens[at].word == "AS");
}

static String _dock_schema_reference_sql(const SQLiteDatabaseDockSchema::ColumnSpec &p_column) {
	const String target = p_column.references_column.is_empty() ? String() : "(" + _dock_schema_write_name(p_column.references_column) + ")";
	return _dock_schema_rule_sql("REFERENCES " + _dock_schema_write_name(p_column.references_table) + target, p_column.references_extra);
}

// A foreign key as it is written: at a column, or as a rule of the table.
struct DockSchemaReference {
	String table; // The table it points to.
	PackedStringArray targets; // Empty: the key of that table.
	int size = 1; // Its number of columns.
	int column = -1;
	int rule = -1;
	String sql;
};

static Vector<DockSchemaReference> _dock_schema_get_references(const SQLiteDatabaseDockSchema::TableSpec &p_table) {
	Vector<DockSchemaReference> references;
	for (int i = 0; i < p_table.columns.size(); i++) {
		const SQLiteDatabaseDockSchema::ColumnSpec &column = p_table.columns[i];
		if (column.is_foreign()) {
			DockSchemaReference reference;
			reference.table = column.references_table;
			if (!column.references_column.is_empty()) {
				reference.targets.push_back(column.references_column);
			}
			reference.column = i;
			reference.sql = _dock_schema_reference_sql(column);
			references.push_back(reference);
		}
	}
	for (int i = 0; i < p_table.extra_sql.size(); i++) {
		const String &sql = p_table.extra_sql[i];
		const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(sql);
		const int count = tokens.size();
		int at = count > 2 && tokens[0].word == "CONSTRAINT" ? 2 : 0;
		if (at >= count || tokens[at].word != "FOREIGN") {
			continue;
		}
		DockSchemaReference reference;
		reference.rule = i;
		reference.sql = sql;
		// The names in the parentheses that open at p_open.
		auto read_names = [&](int p_open, PackedStringArray &r_names) {
			int name = p_open + 1;
			while (name < count && tokens[name].kind != ')') {
				if (tokens[name].kind != ',') {
					r_names.push_back(_dock_schema_name_of(sql, tokens[name]));
				}
				name++;
			}
			return name + 1;
		};
		PackedStringArray own;
		at = read_names(at + 2, own); // FOREIGN KEY (
		reference.size = own.size();
		if (at + 1 >= count || tokens[at].word != "REFERENCES") {
			continue;
		}
		reference.table = _dock_schema_name_of(sql, tokens[at + 1]);
		if (at + 2 < count && tokens[at + 2].kind == '(') {
			read_names(at + 2, reference.targets);
		}
		references.push_back(reference);
	}
	return references;
}

// Whether a foreign key finds its key in p_table. SQLite decides, with a child table made for the question.
static bool _dock_schema_has_key_for(const Ref<SQLiteDatabase> &p_memory, const String &p_table, const DockSchemaReference &p_reference) {
	PackedStringArray columns;
	for (int i = 0; i < p_reference.size; i++) {
		columns.push_back("c" + itos(i));
	}
	PackedStringArray targets;
	for (const String &target : p_reference.targets) {
		targets.push_back(SQLiteDatabaseDockSchema::quote(target));
	}
	const String list = String(", ").join(columns);
	const String target_list = targets.is_empty() ? String() : " (" + String(", ").join(targets) + ")";
	if (p_memory->execute("CREATE TABLE dock__child (" + list + ", FOREIGN KEY (" + list + ") REFERENCES " + SQLiteDatabaseDockSchema::quote(p_table) + target_list + ");") != OK) {
		return false;
	}
	const bool found = !p_memory->query("SELECT count(*) FROM pragma_foreign_key_check('dock__child');").is_empty();
	p_memory->execute("DROP TABLE dock__child;");
	return found;
}

// What uses a column of a table, by place: rules in the spec of the table, everything else by its id.
struct DockSchemaUses {
	HashSet<int> references; // Columns whose foreign key to the table itself points to the column.
	HashSet<String> column_rules; // "<column>:<rule>", see _dock_schema_split_rules().
	HashSet<int> table_rules;
	HashSet<String> objects;
};

static bool _dock_schema_read_spec(const Ref<SQLiteDatabase> &p_database, const String &p_table, SQLiteDatabaseDockSchema::TableSpec &r_spec) {
	const TypedArray<Dictionary> rows = p_database->query("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ? COLLATE NOCASE;", varray(p_table));
	if (rows.is_empty()) {
		return false;
	}
	const String sql = Dictionary(rows[0])["sql"];
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(sql);
	int open = 0;
	return _dock_schema_read_head(sql, tokens, r_spec.name, open).is_empty() && _dock_schema_read_body(sql, tokens, open, r_spec);
}

// Runs p_rename on the structure in memory. A view or trigger that stops it is noted in r_objects and left out of the next try. What
// needs a view that is left out stops it too, so it is noted the same way. Null and a message: something was broken before.
static Ref<SQLiteDatabase> _dock_schema_rename_in_copy(Vector<DockSchemaObject> &r_structure, const String &p_rename, HashSet<String> &r_objects, String &r_message) {
	bool view_left_out = false;
	while (true) {
		for (int i = r_structure.size() - 1; i >= 0; i--) {
			if (r_structure[i].type != "view" || !r_objects.has(r_structure[i].get_id())) {
				continue;
			}
			view_left_out = true;
			for (int j = r_structure.size() - 1; j > i; j--) { // The triggers stand behind the views.
				if (r_structure[j].type == "trigger" && _dock_schema_same_name(r_structure[j].table, r_structure[i].name)) {
					r_objects.insert(r_structure[j].get_id());
					r_structure.remove_at(j);
				}
			}
			r_structure.remove_at(i);
		}
		const Ref<SQLiteDatabase> memory = _dock_schema_copy_structure(r_structure, r_message);
		if (memory.is_null() || memory->execute(p_rename) == OK) {
			return memory;
		}
		r_message = memory->get_last_error_message();
		int stopped = -1;
		for (int i = 0; i < r_structure.size(); i++) {
			const String start = "error in " + r_structure[i].get_id();
			if (r_message.begins_with(start + " after rename: ") || (view_left_out && r_message.begins_with(start + ": "))) {
				stopped = i;
			}
		}
		if (stopped < 0) {
			return Ref<SQLiteDatabase>(); // Broken before: SQLite names it.
		}
		r_objects.insert(r_structure[stopped].get_id());
		if (r_structure[stopped].type != "view") {
			r_structure.remove_at(stopped);
		}
	}
}

// Lets SQLite rename the column twice in memory: every text that differs between the two uses it. The first rename also turns
// "text" into 'text', so the text before it is no measure. A view that reads the column through `SELECT *` stops the rename.
// False with an empty message: the statement of the table cannot be compared.
static bool _dock_schema_find_uses(Vector<DockSchemaObject> p_structure, const SQLiteDatabaseDockSchema::TableSpec &p_table, const String &p_column, DockSchemaUses &r_uses, String &r_message) {
	const String alter = "ALTER TABLE " + SQLiteDatabaseDockSchema::quote(p_table.name) + " RENAME COLUMN ";
	String probe = "dock__probe";
	while (_dock_schema_find_column(p_table.columns, probe + "1") >= 0 || _dock_schema_find_column(p_table.columns, probe + "2") >= 0) {
		probe += "_";
	}
	const String rename = alter + SQLiteDatabaseDockSchema::quote(p_column) + " TO " + SQLiteDatabaseDockSchema::quote(probe + "1") + ";";
	const Ref<SQLiteDatabase> memory = _dock_schema_rename_in_copy(p_structure, rename, r_uses.objects, r_message);
	if (memory.is_null()) {
		return false;
	}

	const String objects_sql = "SELECT type || ' ' || name AS id, sql FROM sqlite_master WHERE type <> 'table' AND sql IS NOT NULL ORDER BY rowid;";
	SQLiteDatabaseDockSchema::TableSpec first;
	SQLiteDatabaseDockSchema::TableSpec second;
	bool complete = _dock_schema_read_spec(memory, p_table.name, first);
	const TypedArray<Dictionary> first_objects = memory->query(objects_sql);
	if (memory->execute(alter + SQLiteDatabaseDockSchema::quote(probe + "1") + " TO " + SQLiteDatabaseDockSchema::quote(probe + "2") + ";") != OK) {
		r_message = memory->get_last_error_message();
		return false;
	}
	complete = _dock_schema_read_spec(memory, p_table.name, second) && complete;
	const TypedArray<Dictionary> second_objects = memory->query(objects_sql);
	r_message = String();
	if (!complete || first.columns.size() != p_table.columns.size() || second.columns.size() != p_table.columns.size() || first.extra_sql.size() != p_table.extra_sql.size() || second.extra_sql.size() != p_table.extra_sql.size() || first_objects.size() != second_objects.size()) {
		return false;
	}
	for (int i = 0; i < first_objects.size(); i++) {
		if (Dictionary(first_objects[i])["sql"] != Dictionary(second_objects[i])["sql"]) {
			r_uses.objects.insert(Dictionary(first_objects[i])["id"]);
		}
	}
	for (int i = 0; i < p_table.extra_sql.size(); i++) {
		if (first.extra_sql[i] != second.extra_sql[i]) {
			r_uses.table_rules.insert(i);
		}
	}
	for (int i = 0; i < p_table.columns.size(); i++) {
		if (first.columns[i].references_column != second.columns[i].references_column) {
			r_uses.references.insert(i);
		}
		const PackedStringArray first_rules = _dock_schema_split_rules(first.columns[i].extra_sql);
		const PackedStringArray second_rules = _dock_schema_split_rules(second.columns[i].extra_sql);
		if (first_rules.size() != second_rules.size() || first_rules.size() != _dock_schema_split_rules(p_table.columns[i].extra_sql).size()) {
			return false;
		}
		for (int j = 0; j < first_rules.size(); j++) {
			if (first_rules[j] != second_rules[j]) {
				r_uses.column_rules.insert(itos(i) + ":" + itos(j));
			}
		}
	}
	// Once more without the views found by their text: what needs them, is found too.
	return _dock_schema_rename_in_copy(p_structure, rename, r_uses.objects, r_message).is_valid();
}

static void _dock_schema_add_part(Vector<DockSchemaPart> &r_parts, DockSchemaPart::Kind p_kind, const String &p_name, const String &p_sql) {
	DockSchemaPart part;
	part.kind = p_kind;
	part.name = p_name;
	part.sql = p_sql;
	r_parts.push_back(part);
}

// The rules of a table as text, sorted, without the primary key.
static PackedStringArray _dock_schema_get_rules(const SQLiteDatabaseDockSchema::TableSpec &p_table) {
	PackedStringArray rules = p_table.extra_sql;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : p_table.columns) {
		rules.append_array(_dock_schema_split_rules(column.extra_sql));
		if (column.is_foreign()) {
			rules.push_back(_dock_schema_reference_sql(column));
		}
	}
	rules.sort();
	return rules;
}

// The key as it is written: `PRIMARY KEY AUTOINCREMENT` or `PRIMARY KEY (a, b)`. Empty without one.
static String _dock_schema_key_sql(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns) {
	const Vector<int> keys = _dock_schema_get_keys(p_columns);
	if (keys.is_empty()) {
		return String();
	}
	if (keys.size() == 1) {
		return _dock_schema_rule_sql("PRIMARY KEY", p_columns[keys[0]].key_extra);
	}
	PackedStringArray names;
	String extra;
	for (const int key : keys) {
		names.push_back(_dock_schema_write_name(p_columns[key].name));
		extra = extra.is_empty() ? _dock_schema_shared_key_extra(p_columns[key].key_extra) : extra;
	}
	return _dock_schema_rule_sql("PRIMARY KEY (" + String(", ").join(names) + ")", extra);
}

// The options of a table without `WITHOUT ROWID`.
static String _dock_schema_rowid_options(const String &p_options) {
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(p_options);
	const int count = tokens.size();
	PackedStringArray options;
	int from = 0;
	for (int i = 0; i <= count; i++) {
		if (i == count || tokens[i].kind == ',') {
			if (i > from && tokens[from].word != "WITHOUT") {
				options.push_back(_dock_schema_text(p_options, tokens, from, i));
			}
			from = i + 1;
		}
	}
	return String(", ").join(options);
}

static bool _dock_schema_has_token(const String &p_sql, const String &p_word) {
	for (const DockSchemaToken &token : _dock_schema_tokenize(p_sql)) {
		if (token.word == p_word) {
			return true;
		}
	}
	return false;
}

// The names of the primary key in its order.
static PackedStringArray _dock_schema_key_names(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns) {
	PackedStringArray names;
	for (const int key : _dock_schema_get_keys(p_columns)) {
		names.push_back(p_columns[key].name.to_lower());
	}
	return names;
}

// Gives the columns the key p_names (lower case, in order).
static void _dock_schema_apply_key(Vector<SQLiteDatabaseDockSchema::ColumnSpec> &r_columns, const PackedStringArray &p_names) {
	// First what joins, then what leaves: so the name and ON CONFLICT of the key find a column that stays.
	for (const bool joins : { true, false }) {
		for (int i = 0; i < r_columns.size(); i++) {
			const bool wanted = p_names.has(r_columns[i].name.to_lower());
			if (wanted == joins && wanted != r_columns[i].is_primary()) {
				const bool foreign = r_columns[i].is_foreign();
				SQLiteDatabaseDockSchema::set_key(r_columns, i, wanted ? (foreign ? SQLiteDatabaseDockSchema::Key::PRIMARY_FOREIGN : SQLiteDatabaseDockSchema::Key::PRIMARY) : (foreign ? SQLiteDatabaseDockSchema::Key::FOREIGN : SQLiteDatabaseDockSchema::Key::NONE));
			}
		}
	}
	for (SQLiteDatabaseDockSchema::ColumnSpec &column : r_columns) {
		column.key_order = p_names.find(column.name.to_lower()) + 1;
	}
}

SQLiteDatabaseDockSchema::TableChangePlan SQLiteDatabaseDockSchema::plan_delete_column(const Ref<SQLiteDatabase> &p_database, const String &p_table, const String &p_column) {
	Vector<ColumnSpec> columns;
	if (p_database.is_valid() && p_database->is_open() && p_database->has_table(p_table)) {
		columns = get_columns(p_database, p_table);
		const int column = _dock_schema_find_column(columns, p_column);
		if (column < 0) {
			TableChangePlan plan;
			plan.table = p_table;
			plan.refusal = vformat(TTR("The table %s has no column %s."), p_table, p_column);
			return plan;
		}
		columns.remove_at(column);
	}
	PackedStringArray old_names;
	for (const ColumnSpec &column : columns) {
		old_names.push_back(column.name);
	}
	return plan_rebuild(p_database, p_table, columns, old_names);
}

SQLiteDatabaseDockSchema::TableChangePlan SQLiteDatabaseDockSchema::plan_rebuild(const Ref<SQLiteDatabase> &p_database, const String &p_table, const Vector<ColumnSpec> &p_columns, const PackedStringArray &p_old_names) {
	using Kind = TablePart::Kind;
	TableChangePlan plan;
	plan.table = p_table;
	auto refuse = [&](const String &p_reason) {
		plan.refusal = p_reason.is_empty() ? TTR("The database can't be read.") : p_reason;
		return plan;
	};
	auto refuse_part = [&](const String &p_part) {
		plan.refusal_is_part = true;
		return refuse(p_part);
	};
	if (p_database.is_null() || !p_database->is_open()) {
		return refuse(String());
	}

	// The structure as it is. The version is read first: a change right after it is seen by rebuild_table().
	plan.schema_version = _dock_schema_get_version(p_database);
	const Vector<DockSchemaObject> structure = _dock_schema_read_structure(p_database);
	String sql;
	for (const DockSchemaObject &object : structure) {
		if (object.type == "table" && _dock_schema_same_name(object.name, p_table)) {
			plan.table = object.name;
			sql = object.sql;
		}
	}
	if (sql.is_empty()) {
		return refuse(vformat(TTR("The database has no table %s."), p_table));
	}
	const LocalVector<DockSchemaToken> tokens = _dock_schema_tokenize(sql);
	if (_dock_schema_is_virtual(sql)) {
		String module;
		for (uint32_t i = 0; i + 1 < tokens.size() && module.is_empty(); i++) {
			module = tokens[i].word == "USING" ? _dock_schema_name_of(sql, tokens[i + 1]) : String();
		}
		return refuse_part("CREATE VIRTUAL TABLE ... USING " + module);
	}
	TableSpec old_table;
	String message;
	if (read_create_sql(sql, old_table, message) != OK) {
		return refuse(message);
	}
	if (old_table.list_locked) {
		TableSpec ignored;
		int open = 0;
		String unknown;
		if (_dock_schema_read_head(sql, tokens, ignored.name, open).is_empty()) {
			_dock_schema_read_body(sql, tokens, open, ignored, &unknown);
		}
		return refuse_part(unknown.is_empty() ? sql : unknown);
	}
	old_table.name = plan.table;

	// What the caller changes, measured against the columns the dock shows. `visible` leads from there into the statement.
	const Vector<ColumnSpec> shown = get_columns(p_database, plan.table);
	if (p_columns.is_empty()) {
		return refuse(vformat(TTR("The table %s needs at least one column."), plan.table));
	}
	if (p_old_names.size() != p_columns.size()) {
		return refuse(TTR("Every column needs its old name."));
	}
	Vector<int> visible;
	for (const ColumnSpec &column : shown) {
		visible.push_back(_dock_schema_find_column(old_table.columns, column.name));
		if (visible[visible.size() - 1] < 0) {
			return refuse_part(sql);
		}
	}
	Vector<ColumnSpec> changed; // The columns of the caller, with the rules of the statement.
	HashSet<int> kept_columns;
	for (int i = 0; i < p_columns.size(); i++) {
		const ColumnSpec &wanted = p_columns[i];
		if (p_old_names[i].is_empty()) {
			ColumnSpec added = wanted;
			added.key = added.is_foreign() ? Key::FOREIGN : Key::NONE; // The key is set below.
			changed.push_back(added);
			continue;
		}
		const int old = _dock_schema_find_column(shown, p_old_names[i]);
		if (old < 0 || kept_columns.has(visible[old])) {
			return refuse(vformat(TTR("The table %s has no column %s."), plan.table, p_old_names[i]));
		}
		if (wanted.name != shown[old].name) {
			return refuse(vformat(TTR("Rename the column %s on its own."), shown[old].name));
		}
		kept_columns.insert(visible[old]);
		ColumnSpec column = old_table.columns[visible[old]];
		column.type = wanted.type == shown[old].type ? column.type : wanted.type;
		column.not_null = wanted.not_null == shown[old].not_null ? column.not_null : wanted.not_null;
		column.default_sql = wanted.default_sql == shown[old].default_sql ? column.default_sql : wanted.default_sql;
		changed.push_back(column);
		plan.target_columns.push_back(column.name);
		plan.source_sql.push_back(_dock_schema_source_sql(shown[old], wanted.type));
	}

	// Everything that uses a deleted column. A generated column that reads it is deleted too, and may be used itself.
	Vector<int> deleted;
	for (const int column : visible) {
		if (!kept_columns.has(column)) {
			deleted.push_back(column);
		}
	}
	const int asked = deleted.size();
	DockSchemaUses uses;
	for (int i = 0; i < deleted.size(); i++) {
		if (!_dock_schema_find_uses(structure, old_table, old_table.columns[deleted[i]].name, uses, message)) {
			return message.is_empty() ? refuse_part(sql) : refuse(message);
		}
		for (int j = 0; j < old_table.columns.size(); j++) {
			const PackedStringArray rules = _dock_schema_split_rules(old_table.columns[j].extra_sql);
			for (int k = 0; k < rules.size(); k++) {
				if (!deleted.has(j) && uses.column_rules.has(itos(j) + ":" + itos(k)) && _dock_schema_is_generated(rules[k])) {
					deleted.push_back(j);
				}
			}
		}
	}

	// The new table. A generated column, which the dock does not show, keeps its place among the others.
	TableSpec new_table;
	new_table.name = plan.table;
	new_table.options = old_table.options;
	int next = 0;
	for (int i = 0; i < old_table.columns.size(); i++) {
		if (visible.has(i)) {
			if (kept_columns.has(i)) {
				new_table.columns.push_back(changed[next++]);
			}
		} else if (!deleted.has(i)) {
			new_table.columns.push_back(old_table.columns[i]);
		}
	}
	while (next < changed.size()) {
		new_table.columns.push_back(changed[next++]);
	}

	// The key: unchanged as long as the caller names the same columns in the same order. A deleted column takes the whole key with
	// it: what is left of it would be a new rule, and rows that are unique only together would not fit it.
	const PackedStringArray old_key = _dock_schema_key_names(old_table.columns);
	PackedStringArray new_key = _dock_schema_key_names(p_columns);
	const String old_key_sql = _dock_schema_key_sql(old_table.columns);
	bool key_deleted = false;
	PackedStringArray left_key = old_key;
	for (const int column : deleted) {
		key_deleted = key_deleted || old_table.columns[column].is_primary();
		left_key.erase(old_table.columns[column].name.to_lower());
	}
	if (key_deleted) {
		_dock_schema_apply_key(new_table.columns, PackedStringArray()); // Its name and ON CONFLICT go too.
		if (new_key == left_key) {
			new_key.clear(); // The caller names no new key.
		}
	}
	if (key_deleted || old_key != new_key) {
		_dock_schema_apply_key(new_table.columns, new_key);
	}
	const Vector<int> keys = _dock_schema_get_keys(new_table.columns);
	plan.key_lost = key_deleted && old_key.size() > 1 && keys.is_empty();
	if (keys.size() == 1 && new_table.columns[keys[0]].type.to_upper() != "INTEGER" && _dock_schema_has_token(new_table.columns[keys[0]].key_extra, "AUTOINCREMENT")) {
		ColumnSpec &key = new_table.columns.write[keys[0]];
		key.key_extra = _dock_schema_shared_key_extra(key.key_extra); // SQLite allows AUTOINCREMENT only on one INTEGER key.
	}
	const String new_key_sql = _dock_schema_key_sql(new_table.columns);
	if (key_deleted) {
		_dock_schema_add_part(plan.removed, Kind::RULE, String(), old_key_sql);
	} else {
		for (const String &word : { String("AUTOINCREMENT"), String("DESC") }) {
			if (_dock_schema_has_token(old_key_sql, word) && !_dock_schema_has_token(new_key_sql, word)) {
				_dock_schema_add_part(plan.removed, Kind::RULE, String(), word);
			}
		}
	}
	if (keys.is_empty() && _dock_schema_has_token(old_table.options, "WITHOUT")) {
		new_table.options = _dock_schema_rowid_options(old_table.options); // SQLite allows WITHOUT ROWID only with a key.
		_dock_schema_add_part(plan.removed, Kind::RULE, String(), "WITHOUT ROWID");
	}

	// The rules that go: all of a deleted column, and those that use one.
	PackedStringArray expected_rules = _dock_schema_get_rules(old_table);
	for (int i = 0; i < old_table.columns.size(); i++) {
		const ColumnSpec &column = old_table.columns[i];
		const bool gone = deleted.has(i);
		const bool follows = deleted.find(i) >= asked; // A generated column: its rules stand in its own line.
		if (follows) {
			_dock_schema_add_part(plan.removed, Kind::COLUMN, column.name, _dock_schema_column_sql(column, false));
		}
		const int at = gone ? -1 : _dock_schema_find_column(new_table.columns, column.name);
		if (column.is_foreign() && (gone || uses.references.has(i))) {
			const String reference = _dock_schema_reference_sql(column);
			_dock_schema_add_part(plan.removed, Kind::RULE, String(), reference);
			expected_rules.erase(reference);
			if (at >= 0) {
				ColumnSpec &target = new_table.columns.write[at];
				target.key = target.is_primary() ? Key::PRIMARY : Key::NONE;
			}
		}
		const PackedStringArray rules = _dock_schema_split_rules(column.extra_sql);
		PackedStringArray staying;
		for (int j = 0; j < rules.size(); j++) {
			if (!gone && !uses.column_rules.has(itos(i) + ":" + itos(j))) {
				staying.push_back(rules[j]);
				continue;
			}
			expected_rules.erase(rules[j]);
			if (!follows && rules[j].to_upper() != "NULL") {
				_dock_schema_add_part(plan.removed, Kind::RULE, String(), rules[j]);
			}
		}
		if (at >= 0 && staying.size() != rules.size()) {
			new_table.columns.write[at].extra_sql = String(" ").join(staying);
		}
	}
	for (int i = 0; i < old_table.extra_sql.size(); i++) {
		if (uses.table_rules.has(i)) {
			_dock_schema_add_part(plan.removed, Kind::RULE, String(), old_table.extra_sql[i]);
			expected_rules.erase(old_table.extra_sql[i]);
		} else {
			new_table.extra_sql.push_back(old_table.extra_sql[i]);
		}
	}
	for (int i = 0; i < p_columns.size(); i++) {
		if (p_old_names[i].is_empty()) {
			TableSpec added;
			added.columns.push_back(p_columns[i]);
			expected_rules.append_array(_dock_schema_get_rules(added));
		}
	}

	// The indexes and triggers of the table go or stay, what belongs to others stands in the way.
	Vector<TablePart> removed_objects;
	for (const DockSchemaObject &object : structure) {
		const bool own = object.type != "view" && _dock_schema_same_name(object.table, plan.table);
		if (object.type == "table") {
			continue;
		}
		const Kind kind = object.type == "view" ? Kind::VIEW : (object.type == "index" ? Kind::INDEX : Kind::TRIGGER);
		if (uses.objects.has(object.get_id())) {
			_dock_schema_add_part(own ? removed_objects : plan.blocked_by, kind, object.name, object.sql);
		} else if (own) {
			plan.kept_sql.push_back(object.sql + ";");
		}
	}

	// The foreign keys that point to this table and lose their key. One of the table itself goes too, another one stands in the way.
	const Ref<SQLiteDatabase> old_memory = _dock_schema_copy_structure(structure, message);
	Ref<SQLiteDatabase> new_memory = _dock_schema_create_in_memory(build_create_sql(new_table), message);
	if (old_memory.is_null() || new_memory.is_null()) {
		return refuse(message);
	}
	for (const String &kept : plan.kept_sql) {
		if (_dock_schema_tokenize(kept)[1].word != "TRIGGER") {
			new_memory->execute(kept); // A unique index is a key too.
		}
	}
	for (const DockSchemaObject &object : structure) {
		const bool own = object.name == plan.table;
		TableSpec other;
		if (object.type != "table" || _dock_schema_is_virtual(object.sql)) {
			continue;
		}
		if (own) {
			other = new_table;
		} else {
			_dock_schema_read_spec(old_memory, object.name, other);
		}
		const Vector<DockSchemaReference> references = _dock_schema_get_references(other);
		for (int i = references.size() - 1; i >= 0; i--) { // From the last: a rule is taken out by its index.
			const DockSchemaReference &reference = references[i];
			if (!_dock_schema_same_name(reference.table, plan.table) || !_dock_schema_has_key_for(old_memory, plan.table, reference) || _dock_schema_has_key_for(new_memory, plan.table, reference)) {
				continue;
			}
			if (!own) {
				_dock_schema_add_part(plan.blocked_by, Kind::FOREIGN_KEY, object.name, reference.sql);
				continue;
			}
			_dock_schema_add_part(plan.removed, Kind::RULE, String(), reference.sql);
			expected_rules.erase(reference.sql);
			if (reference.rule >= 0) {
				new_table.extra_sql.remove_at(reference.rule);
			} else {
				ColumnSpec &column = new_table.columns.write[reference.column];
				column.key = column.is_primary() ? Key::PRIMARY : Key::NONE;
			}
		}
	}
	plan.removed.append_array(removed_objects);
	for (const String &comment : _dock_schema_get_comments(sql)) {
		_dock_schema_add_part(plan.removed, Kind::COMMENT, String(), comment);
	}

	// The safety net: the statement is read back and has to hold exactly the rules that are not named, then the whole plan runs in
	// memory.
	bool taken = true;
	new_table.name = plan.table + "__rebuild";
	while (taken) {
		taken = false;
		for (const DockSchemaObject &object : structure) {
			taken = taken || _dock_schema_same_name(object.name, new_table.name);
		}
		new_table.name += taken ? "_" : "";
	}
	plan.create_sql = build_create_sql(new_table);
	TableSpec again;
	if (read_create_sql(plan.create_sql, again, message) != OK) {
		return refuse(message);
	}
	expected_rules.sort();
	if (again.list_locked || _dock_schema_get_rules(again) != expected_rules || _dock_schema_key_sql(again.columns) != new_key_sql) {
		return refuse_part(sql);
	}
	if (plan.blocked_by.is_empty()) {
		TableChangePlan trial = plan;
		trial.schema_version = -1;
		if (_dock_schema_run_plan(old_memory, trial, message) != OK) {
			return refuse(message);
		}
	}
	return plan;
}

Error SQLiteDatabaseDockSchema::rebuild_table(const Ref<SQLiteDatabase> &p_database, const TableChangePlan &p_plan, String &r_message) {
	ERR_FAIL_COND_V(p_database.is_null(), ERR_INVALID_PARAMETER);
	if (!p_plan.is_possible() || p_plan.create_sql.is_empty()) {
		r_message = p_plan.refusal.is_empty() ? TTR("Other parts of the database use it.") : p_plan.refusal;
		return ERR_UNAVAILABLE;
	}
	return _dock_schema_run_plan(p_database, p_plan, r_message);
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
