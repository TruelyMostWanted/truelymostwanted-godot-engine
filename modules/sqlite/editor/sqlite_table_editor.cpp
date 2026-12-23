/**************************************************************************/
/*  sqlite_table_editor.cpp                                               */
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

#include "sqlite_table_editor.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/syntax_highlighter.h"
#include "scene/scene_string_names.h"

void SQLiteTableEditor::_bind_methods() {
	// The table, its name or the problem is another one now.
	ADD_SIGNAL(MethodInfo("table_changed"));
	ADD_SIGNAL(MethodInfo("advanced_toggled", PropertyInfo(Variant::BOOL, "open")));
}

// ---- The table ----

// SQL needs a name, also while the field of the window is empty.
SQLiteDatabaseDockSchema::TableSpec SQLiteTableEditor::_with_name(const TableSpec &p_table) {
	TableSpec named = p_table;
	if (named.name.is_empty()) {
		named.name = "new_table";
		named.typed_sql = String();
	}
	return named;
}

bool SQLiteTableEditor::_is_valid(const TableSpec &p_table, String &r_message) {
	const TableSpec named = _with_name(p_table);
	r_message = SQLiteDatabaseDockSchema::validate_table(Ref<SQLiteDatabase>(), named.name, named.columns);
	TableSpec ignored;
	return r_message.is_empty() && SQLiteDatabaseDockSchema::read_create_sql(SQLiteDatabaseDockSchema::build_create_sql(named), ignored, r_message) == OK;
}

Ref<SQLiteDatabase> SQLiteTableEditor::_open_database() const {
	Ref<SQLiteDatabase> database;
	if (!database_path.is_empty() && FileAccess::exists(database_path)) {
		database.instantiate();
		if (database->open(database_path, SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
			database.unref();
		}
	}
	return database;
}

bool SQLiteTableEditor::_is_sql_changed() const {
	return sql_edit->get_text() != opened_sql;
}

void SQLiteTableEditor::set_table(const TableSpec &p_table) {
	table = p_table;
	name_problem = String();
	list_error = String();
	if (advanced_open) {
		advanced_open = false;
		tabs->set_current_tab(TAB_LIST);
		emit_signal(SNAME("advanced_toggled"), false);
	}
	_validate();
}

SQLiteDatabaseDockSchema::TableSpec SQLiteTableEditor::get_table() const {
	return advanced_open ? sql_table : table;
}

void SQLiteTableEditor::set_database_path(const String &p_path) {
	if (database_path != p_path) {
		database_path = p_path;
		_validate();
	}
}

void SQLiteTableEditor::set_table_name(const String &p_name) {
	const String name = p_name.strip_edges();
	if (advanced_open || (name == table.name && name_problem.is_empty())) {
		return;
	}
	name_problem = String();
	TableSpec named = _with_name(table);
	const String old_name = named.name;
	const String new_name = name.is_empty() ? String("new_table") : name;
	String message;
	if (new_name.nocasecmp_to(old_name) == 0 || !_is_valid(named, message)) {
		// Nothing for SQLite to rename: it does not tell the case apart, or there is no table yet.
		for (ColumnSpec &column : named.columns) {
			if (column.references_table.nocasecmp_to(old_name) == 0) {
				column.references_table = new_name;
			}
		}
		named.typed_sql = name == table.name ? named.typed_sql : String();
		named.name = name;
		table = named;
	} else if (SQLiteDatabaseDockSchema::rename_table(named, new_name, message) == OK) {
		named.name = name;
		table = named;
	} else {
		name_problem = message;
	}
	_validate();
}

void SQLiteTableEditor::set_form_problem(const String &p_problem) {
	form_problem = p_problem;
	_validate();
}

void SQLiteTableEditor::set_left_out_names(const PackedStringArray &p_names, const String &p_class) {
	left_out_hint = p_names.is_empty() ? String() : vformat(TTR("Left out: %s. Saving a %s adds these columns again."), String(", ").join(p_names), p_class);
	_validate();
}

void SQLiteTableEditor::set_hint(const String &p_hint) {
	hint = p_hint;
	_validate();
}

void SQLiteTableEditor::_changed() {
	_validate();
	emit_signal(SNAME("table_changed"));
}

// ---- Changes in the list ----

// Takes the changed table. A statement that worked before and does not any more is refused, with the message of SQLite.
bool SQLiteTableEditor::_change(TableSpec p_table) {
	p_table.typed_sql = String();
	String message;
	String ignored;
	const bool refused = table.list_locked || (!p_table.columns.is_empty() && !_is_valid(p_table, message) && _is_valid(table, ignored));
	list_error = refused ? message : String();
	if (!refused) {
		table = p_table;
	}
	_changed();
	return !refused;
}

bool SQLiteTableEditor::append_column(const String &p_name) {
	TableSpec changed = table;
	ColumnSpec column;
	column.name = p_name.strip_edges();
	column.type = "TEXT";
	changed.columns.push_back(column);
	return _change(changed);
}

bool SQLiteTableEditor::rename_column(int p_index, const String &p_name) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	const String name = p_name.strip_edges();
	TableSpec changed = _with_name(table);
	String message;
	if (name.is_empty() || !_is_valid(table, message)) {
		// SQLite takes an empty name; _change() refuses it. A table that is not valid yet has no rename.
		changed.columns.write[p_index].name = name;
	} else if (SQLiteDatabaseDockSchema::rename_column(changed, p_index, name, message) != OK) {
		list_error = message;
		_changed();
		return false;
	}
	changed.name = table.name;
	return _change(changed);
}

bool SQLiteTableEditor::set_column_type(int p_index, const String &p_type) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	TableSpec changed = table;
	changed.columns.write[p_index].type = p_type;
	return _change(changed);
}

bool SQLiteTableEditor::set_column_default(int p_index, const String &p_text) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	TableSpec changed = table;
	changed.columns.write[p_index].default_sql = SQLiteDatabaseDockSchema::default_text_to_sql(p_text);
	return _change(changed);
}

bool SQLiteTableEditor::set_column_not_null(int p_index, bool p_not_null) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	TableSpec changed = table;
	changed.columns.write[p_index].not_null = p_not_null;
	return _change(changed);
}

bool SQLiteTableEditor::set_column_key(int p_index, Key p_key) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	TableSpec changed = table;
	ColumnSpec &column = changed.columns.write[p_index];
	const bool was_primary = column.is_primary();
	column.key = p_key;
	if (!column.is_primary()) {
		column.key_order = 0;
		column.key_extra = String();
	} else if (!was_primary) {
		column.not_null = true; // As before #1616: a key is not empty.
	}
	if (!column.is_foreign()) {
		column.references_table = String();
		column.references_column = String();
		column.references_extra = String();
	}
	return _change(changed);
}

bool SQLiteTableEditor::set_column_reference(int p_index, const String &p_table, const String &p_column) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	TableSpec changed = table;
	changed.columns.write[p_index].references_table = p_table;
	changed.columns.write[p_index].references_column = p_column;
	return _change(changed);
}

bool SQLiteTableEditor::remove_column(int p_index) {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	if (!can_remove_column(p_index)) {
		return false;
	}
	TableSpec changed = table;
	changed.columns.remove_at(p_index);
	return _change(changed);
}

bool SQLiteTableEditor::can_remove_column(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), false);
	if (table.list_locked) {
		return false;
	}
	auto rules_of = [p_index](const TableSpec &p_table) {
		PackedStringArray rules = p_table.extra_sql;
		for (int i = 0; i < p_table.columns.size(); i++) {
			if (i != p_index && !p_table.columns[i].extra_sql.is_empty()) {
				rules.push_back(p_table.columns[i].extra_sql);
			}
		}
		return rules;
	};
	const PackedStringArray rules = rules_of(table);
	if (rules.is_empty()) {
		return true;
	}
	// SQLite carries a new name into every rule that means the column. It does not refuse a rule on a missing column: it reads
	// CHECK ("price" > 0) as text then.
	String name = "renamed_column";
	for (int i = 0; i < table.columns.size(); i++) {
		if (table.columns[i].name.nocasecmp_to(name) == 0) {
			name += "_";
			i = -1;
		}
	}
	TableSpec renamed = _with_name(table);
	String ignored;
	return SQLiteDatabaseDockSchema::rename_column(renamed, p_index, name, ignored) == OK && rules_of(renamed) == rules;
}

// ---- Advanced ----

// Someone who writes MySQL gets only `near "'blade'": syntax error` from SQLite.
String SQLiteTableEditor::_add_enum_hint(const String &p_sql, int p_line, const String &p_message) {
	const PackedStringArray lines = p_sql.split("\n");
	if (p_line < 0 || p_line >= lines.size()) {
		return p_message;
	}
	const String text = String("\n").join(lines.slice(0, p_line + 1));
	for (int at = text.findn("enum"); at >= 0; at = text.findn("enum", at + 4)) {
		const bool starts = at == 0 || !is_ascii_identifier_char(text[at - 1]);
		if (starts && text.substr(at + 4).strip_edges().begins_with("(")) {
			return p_message + ". " + TTR("SQLite has no ENUM type, use TEXT.");
		}
	}
	return p_message;
}

void SQLiteTableEditor::_read_sql() {
	if (!advanced_open) {
		return; // The signal of the text edit comes late.
	}
	const String sql = sql_edit->get_text();
	int line = -1;
	TableSpec read;
	const Error err = SQLiteDatabaseDockSchema::read_create_sql(sql, read, sql_error, &line);
	if (err == OK) {
		sql_table = read;
	} else {
		sql_error = _add_enum_hint(sql, line, sql_error);
	}
	for (int i = 0; i < sql_edit->get_line_count(); i++) {
		sql_edit->set_line_background_color(i, i == line ? style.bad_background : Color(0, 0, 0, 0));
	}
	_validate();
	emit_signal(SNAME("table_changed"));
}

bool SQLiteTableEditor::set_advanced_open(bool p_open) {
	if (p_open == advanced_open) {
		return true;
	}
	if (p_open) {
		list_error = String();
		advanced_open = true;
		opened_sql = table.columns.is_empty() ? String() : SQLiteDatabaseDockSchema::build_create_sql(_with_name(table));
		sql_table = _with_name(table);
		sql_edit->set_text(opened_sql);
		sql_edit->clear_undo_history();
		_read_sql();
	} else {
		if (_is_sql_changed()) {
			if (!sql_error.is_empty()) {
				tabs->set_current_tab(TAB_ADVANCED);
				return false;
			}
			table = sql_table;
			name_problem = String();
		}
		advanced_open = false;
		_changed();
	}
	tabs->set_current_tab(p_open ? TAB_ADVANCED : TAB_LIST);
	emit_signal(SNAME("advanced_toggled"), p_open);
	return true;
}

void SQLiteTableEditor::set_sql(const String &p_sql) {
	ERR_FAIL_COND(!advanced_open);
	sql_edit->set_text(p_sql);
	_read_sql();
}

String SQLiteTableEditor::get_sql() const {
	return sql_edit->get_text();
}

void SQLiteTableEditor::_tab_changed(int p_tab) {
	set_advanced_open(p_tab == TAB_ADVANCED);
}

// ---- The line below ----

void SQLiteTableEditor::_validate() {
	const Ref<SQLiteDatabase> database = _open_database();
	String message;
	MessageKind kind = MESSAGE_WARNING;
	// The foreign key without a target is not in the text: an unchanged text means the table of the list.
	const TableSpec checked = _with_name(advanced_open && _is_sql_changed() ? sql_table : table);
	if (advanced_open && !sql_error.is_empty()) {
		problem = sql_error;
		kind = MESSAGE_ERROR;
	} else if (!form_problem.is_empty()) {
		problem = form_problem;
	} else if (!advanced_open && !name_problem.is_empty()) {
		problem = name_problem;
		kind = MESSAGE_ERROR;
	} else if (!advanced_open && !_is_valid(table, problem)) {
		kind = table.columns.is_empty() ? MESSAGE_WARNING : MESSAGE_ERROR;
	} else if (SQLiteDatabaseDockSchema::check_references(database, checked, message) != OK) {
		problem = message;
	} else {
		problem = String();
	}
	if (database.is_valid()) {
		database->close();
	}

	if (!advanced_open && !list_error.is_empty()) {
		_show_message(MESSAGE_ERROR, list_error);
	} else if (!problem.is_empty()) {
		_show_message(kind, problem);
	} else if (!message.is_empty()) {
		_show_message(MESSAGE_WARNING, message);
	} else if (advanced_open) {
		_show_message(MESSAGE_VALID, vformat(TTRN("Valid: table %s with %d column.", "Valid: table %s with %d columns.", sql_table.columns.size()), sql_table.name, sql_table.columns.size()));
	} else if (!left_out_hint.is_empty()) {
		_show_message(MESSAGE_HINT, left_out_hint + (hint.is_empty() ? "" : "\n") + hint);
	} else {
		_show_message(MESSAGE_PLAIN, hint);
	}
}

void SQLiteTableEditor::_show_message(MessageKind p_kind, const String &p_text) {
	message_label->set_text(p_text);
	if (!is_inside_tree()) {
		return;
	}
	static const char *icons[] = { "", "NodeInfo", "", "StatusWarning", "StatusError" };
	static const char *variations[] = { "FileDataDimLabel", "FileDataDimLabel", "FileDataLabel", "FileDataWarningLabel", "FileDataBadLabel" };
	const String icon = icons[p_kind];
	message_icon->set_visible(!icon.is_empty() && !p_text.is_empty());
	message_icon->set_texture(icon.is_empty() ? Ref<Texture2D>() : get_editor_theme_icon(icon));
	SQLiteDatabaseDockStyle::style_label(message_label, variations[p_kind]);
	if (p_kind == MESSAGE_VALID) {
		message_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("success_color"), EditorStringName(Editor)));
	} else {
		message_label->remove_theme_color_override(SceneStringName(font_color));
	}
}

// ---- Style ----

void SQLiteTableEditor::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	sql_edit->set_theme_type_variation(SNAME("FileDataQueryEdit"));
	sql_edit->set_syntax_highlighter(style.make_sql_highlighter(true));
}

void SQLiteTableEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_apply_style();
			_validate();
		} break;
	}
}

SQLiteTableEditor::SQLiteTableEditor() {
	set_v_size_flags(SIZE_EXPAND_FILL);

	tabs = memnew(TabContainer);
	tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	tabs->set_use_hidden_tabs_for_min_size(true); // The window keeps its size.
	add_child(tabs);

	VBoxContainer *list_page = memnew(VBoxContainer);
	list_page->set_name("ColumnList");
	tabs->add_child(list_page);
	tabs->set_tab_title(TAB_LIST, TTR("Column List"));

	sql_edit = memnew(CodeEdit);
	sql_edit->set_name("Advanced");
	sql_edit->set_draw_line_numbers(true);
	sql_edit->set_line_folding_enabled(false);
	sql_edit->set_indent_using_spaces(true);
	sql_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteTableEditor::_read_sql));
	tabs->add_child(sql_edit);
	tabs->set_tab_title(TAB_ADVANCED, TTR("Advanced"));
	tabs->connect("tab_changed", callable_mp(this, &SQLiteTableEditor::_tab_changed));

	// Two lines high also when it is empty: the window keeps its size.
	HBoxContainer *message_row = memnew(HBoxContainer);
	message_row->set_custom_minimum_size(Size2(0, 40) * EDSCALE);
	add_child(message_row);
	message_icon = memnew(TextureRect);
	message_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	message_icon->hide();
	message_row->add_child(message_icon);
	message_label = memnew(Label);
	message_label->set_h_size_flags(SIZE_EXPAND_FILL);
	message_label->set_v_size_flags(SIZE_SHRINK_CENTER);
	message_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message_row->add_child(message_label);

	_validate();
}
