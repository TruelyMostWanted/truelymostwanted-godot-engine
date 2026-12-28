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
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/syntax_highlighter.h"
#include "scene/scene_string_names.h"

// The smallest widths of the columns of the list, without the scale of the editor. Name takes the space that is left.
static const int COLUMN_WIDTHS[] = { 30, 110, 128, 100, 66, 118, 100 };

// As many lines as the planned height of the windows has room for (REQ-20). The tooltip has the whole text.
static void _limit_lines(Label *p_label, int p_lines) {
	// Before its first layout a wrapped label without a width puts every letter in its own line, and the window grows with it.
	p_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	p_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	p_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_WORD_ELLIPSIS);
	p_label->set_max_lines_visible(p_lines);
	p_label->set_mouse_filter(Control::MOUSE_FILTER_PASS);
}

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
	TableSpec read;
	if (!r_message.is_empty() || SQLiteDatabaseDockSchema::read_create_sql(SQLiteDatabaseDockSchema::build_create_sql(named), read, r_message) != OK) {
		return false;
	}
	// The SQL makes the columns of the list, no other ones (REQ-10).
	bool same = read.columns.size() == named.columns.size();
	for (int i = 0; same && i < named.columns.size(); i++) {
		same = read.columns[i].name == named.columns[i].name;
	}
	r_message = same ? String() : TTR("The SQL has other columns than the list.");
	return same;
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
	_queue_rebuild();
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
	_queue_rebuild();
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
	_queue_rebuild();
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
	SQLiteDatabaseDockSchema::set_key(changed.columns, p_index, p_key);
	ColumnSpec &column = changed.columns.write[p_index];
	if (column.is_primary() && !table.columns[p_index].is_primary()) {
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
	const PackedStringArray rules = get_rules_naming(p_index);
	if (!rules.is_empty()) {
		// The rule would be lost, or mean something else (REQ-17).
		list_error = vformat(TTR("A rule still names the column %s: %s. Change the rule in Advanced first."), table.columns[p_index].name, String(", ").join(rules));
		_changed();
		return false;
	}
	TableSpec changed = table;
	SQLiteDatabaseDockSchema::set_key(changed.columns, p_index, Key::NONE); // The rules of the key stay with the others.
	changed.columns.remove_at(p_index);
	return _change(changed);
}

PackedStringArray SQLiteTableEditor::get_rules_naming(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, table.columns.size(), PackedStringArray());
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
		return rules;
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
	const bool can_rename = SQLiteDatabaseDockSchema::rename_column(renamed, p_index, name, ignored) == OK;
	const PackedStringArray renamed_rules = can_rename ? rules_of(renamed) : PackedStringArray();
	PackedStringArray naming;
	for (int i = 0; i < rules.size(); i++) {
		// A table that is not valid yet has no rename: then the text of the rule decides.
		const bool names_it = renamed_rules.size() == rules.size() ? renamed_rules[i] != rules[i] : rules[i].containsn(table.columns[p_index].name);
		if (names_it) {
			naming.push_back(rules[i]);
		}
	}
	return naming;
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
		name_problem = String(); // The windows show the name of the table again.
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
			left_out_hint = String(); // It is no longer the table of the class.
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
	message_label->set_tooltip_text(p_text);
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

// ---- Column List ----

String SQLiteTableEditor::_get_key_text(Key p_key) {
	switch (p_key) {
		case Key::PRIMARY:
			return TTR("Primary Key");
		case Key::FOREIGN:
			return TTR("Foreign Key");
		case Key::PRIMARY_FOREIGN:
			return TTR("Primary + Foreign Key");
		default:
			return TTR("None");
	}
}

String SQLiteTableEditor::_get_key_tooltip(Key p_key) {
	switch (p_key) {
		case Key::PRIMARY:
			return TTR("The value names the row, for example its ID. No two rows share it.");
		case Key::FOREIGN:
			return TTR("The value points to a row of another table, for example the shop that sells this sword.");
		case Key::PRIMARY_FOREIGN:
			return TTR("Names the row and points to another table.");
		default:
			return TTR("A normal column.");
	}
}

// The tree changes inside its own signals: built again after them, once.
void SQLiteTableEditor::_queue_rebuild() {
	if (!rebuild_queued && is_inside_tree()) {
		rebuild_queued = true;
		callable_mp(this, &SQLiteTableEditor::_rebuild_tree).call_deferred();
	}
}

void SQLiteTableEditor::_rebuild_tree() {
	rebuild_queued = false;
	if (!is_inside_tree()) {
		return;
	}
	const TreeItem *selected = column_tree->get_selected();
	const int selected_index = selected ? int(selected->get_metadata(TREE_COLUMN_REMOVE)) : -1;
	const int selected_column = column_tree->get_selected_column();
	column_tree->clear();
	TreeItem *root = column_tree->create_item();
	for (int i = 0; i < table.columns.size(); i++) {
		_build_item(column_tree->create_item(root), i);
	}
	if (!table.list_locked) {
		// The row to type a new column in.
		TreeItem *placeholder = column_tree->create_item(root);
		placeholder->set_metadata(TREE_COLUMN_REMOVE, table.columns.size());
		placeholder->set_text(TREE_COLUMN_NAME, TTR("new column..."));
		placeholder->set_editable(TREE_COLUMN_NAME, true);
		placeholder->set_expand_right(TREE_COLUMN_NAME, true); // Its text runs on over the empty cells: a wider column makes the list scroll.
		placeholder->set_custom_color(TREE_COLUMN_NAME, style.text_faint);
		placeholder->set_tooltip_text(TREE_COLUMN_NAME, TTR("Type a name to add a column."));
		for (int i = 0; i < TREE_COLUMN_MAX; i++) {
			placeholder->set_selectable(i, i == TREE_COLUMN_NAME);
		}
	}
	// The selection stays, and a long list stays at it.
	if (selected_index >= 0 && selected_index < root->get_child_count() && selected_column >= 0) {
		TreeItem *item = root->get_child(selected_index);
		if (item->is_selectable(selected_column)) {
			item->select(selected_column);
			column_tree->scroll_to_item(item);
		}
	}
	_cell_selected();
	_fit_choice_columns();

	add_button->set_disabled(table.list_locked);
	PackedStringArray rules = table.extra_sql;
	if (!table.options.is_empty()) {
		rules.push_back(table.options);
	}
	if (table.list_locked) {
		rules_label->set_text(TTR("This table can only be edited in Advanced."));
	} else {
		rules_label->set_text(vformat(TTR("Table rules: %s. Edit them in Advanced."), String(", ").join(rules)));
	}
	rules_label->set_tooltip_text(rules_label->get_text());
	rules_label->set_visible(table.list_locked || !rules.is_empty());
}

// The tree draws the arrow of a choice over the end of its text: the column is as wide as both. A list that gets too wide
// scrolls.
void SQLiteTableEditor::_fit_choice_columns() {
	const Ref<Font> font = column_tree->get_theme_font(SceneStringName(font));
	const int font_size = column_tree->get_theme_font_size(SceneStringName(font_size));
	int beside_text = column_tree->get_theme_icon(SNAME("select_arrow"))->get_width() + 2 * EDSCALE;
	for (const char *margin : { "h_separation", "inner_item_margin_left", "inner_item_margin_right" }) {
		beside_text += column_tree->get_theme_constant(margin);
	}
	for (const TreeColumn column : { TREE_COLUMN_TYPE, TREE_COLUMN_KEY, TREE_COLUMN_REFERENCES }) {
		int width = COLUMN_WIDTHS[column] * EDSCALE;
		for (const TreeItem *item = column_tree->get_root()->get_first_child(); item; item = item->get_next()) {
			width = MAX(width, int(Math::ceil(font->get_string_size(item->get_text(column), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width)) + beside_text);
		}
		column_tree->set_column_custom_minimum_width(column, width);
	}
}

void SQLiteTableEditor::_build_item(TreeItem *p_item, int p_index) {
	const ColumnSpec &column = table.columns[p_index];
	const bool editable = !table.list_locked;
	const Color warning = get_theme_color(SceneStringName(font_color), SNAME("FileDataWarningLabel"));
	p_item->set_metadata(TREE_COLUMN_REMOVE, p_index);
	p_item->set_selectable(TREE_COLUMN_REMOVE, editable);
	if (editable) {
		p_item->add_button(TREE_COLUMN_REMOVE, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove this column"));
	}

	p_item->set_text(TREE_COLUMN_NAME, column.name);
	p_item->set_editable(TREE_COLUMN_NAME, editable);
	const PackedStringArray rules = SQLiteDatabaseDockSchema::get_hidden_rules(table, p_index);
	if (!rules.is_empty()) {
		const String tooltip = vformat(TTR("More rules: %s"), String(", ").join(rules)) + "\n" + TTR("Kept as they are. Edit them in Advanced.");
		p_item->add_button(TREE_COLUMN_NAME, get_editor_theme_icon(SNAME("NodeInfo")), 0, false, tooltip);
		p_item->set_button_color(TREE_COLUMN_NAME, 0, warning);
		p_item->set_tooltip_text(TREE_COLUMN_NAME, tooltip);
	}

	// Not a range cell: it splits its text at commas, and DECIMAL(10, 2) has one.
	p_item->set_cell_mode(TREE_COLUMN_TYPE, TreeItem::CELL_MODE_CUSTOM);
	p_item->set_text(TREE_COLUMN_TYPE, column.type);
	p_item->set_editable(TREE_COLUMN_TYPE, editable);

	p_item->set_text(TREE_COLUMN_DEFAULT, SQLiteDatabaseDockSchema::default_sql_to_text(column.default_sql));
	p_item->set_editable(TREE_COLUMN_DEFAULT, editable);

	p_item->set_cell_mode(TREE_COLUMN_NOT_NULL, TreeItem::CELL_MODE_CHECK);
	p_item->set_checked(TREE_COLUMN_NOT_NULL, column.not_null);
	p_item->set_editable(TREE_COLUMN_NOT_NULL, editable);
	p_item->set_tooltip_text(TREE_COLUMN_NOT_NULL, TTR("The value must not be empty."));

	p_item->set_cell_mode(TREE_COLUMN_KEY, TreeItem::CELL_MODE_CUSTOM);
	p_item->set_text(TREE_COLUMN_KEY, _get_key_text(column.key));
	p_item->set_editable(TREE_COLUMN_KEY, editable);
	p_item->set_tooltip_text(TREE_COLUMN_KEY, _get_key_tooltip(column.key));

	p_item->set_tooltip_text(TREE_COLUMN_REFERENCES, TTR("The table and column the foreign key points to."));
	if (column.is_foreign()) {
		p_item->set_cell_mode(TREE_COLUMN_REFERENCES, TreeItem::CELL_MODE_CUSTOM);
		p_item->set_editable(TREE_COLUMN_REFERENCES, editable);
		if (column.references_table.is_empty()) {
			p_item->set_text(TREE_COLUMN_REFERENCES, TTR("Pick..."));
			p_item->set_custom_color(TREE_COLUMN_REFERENCES, warning);
		} else {
			p_item->set_text(TREE_COLUMN_REFERENCES, column.references_table + (column.references_column.is_empty() ? "" : ".") + column.references_column);
		}
	} else {
		p_item->set_text(TREE_COLUMN_REFERENCES, U"–");
		p_item->set_custom_color(TREE_COLUMN_REFERENCES, style.text_faint);
	}
}

// The row of the selected cell has a lighter tint of its color; the cell itself shows where the keys work.
void SQLiteTableEditor::_cell_selected() {
	const Ref<StyleBoxFlat> box = column_tree->get_theme_stylebox(SNAME("selected"));
	TreeItem *selected = column_tree->get_selected();
	for (TreeItem *item = column_tree->get_root()->get_first_child(); item; item = item->get_next()) {
		for (int i = 0; i < TREE_COLUMN_MAX; i++) {
			if (item == selected && box.is_valid()) {
				item->set_custom_bg_color(i, Color(box->get_bg_color(), box->get_bg_color().a * 0.6));
			} else {
				item->clear_custom_bg_color(i);
			}
		}
	}
}

void SQLiteTableEditor::_item_edited() {
	const TreeItem *item = column_tree->get_edited();
	ERR_FAIL_NULL(item);
	const int index = item->get_metadata(TREE_COLUMN_REMOVE);
	const int column = column_tree->get_edited_column();
	const String text = column == TREE_COLUMN_DEFAULT ? item->get_text(column) : item->get_text(column).strip_edges();
	if (index >= table.columns.size()) {
		// The row of a new column: a name makes one.
		if (!text.is_empty() && text != TTR("new column...")) {
			append_column(text);
		} else {
			_queue_rebuild();
		}
	} else if (column == TREE_COLUMN_NAME && text != table.columns[index].name) {
		rename_column(index, text);
	} else if (column == TREE_COLUMN_DEFAULT && text != SQLiteDatabaseDockSchema::default_sql_to_text(table.columns[index].default_sql)) {
		set_column_default(index, text);
	} else if (column == TREE_COLUMN_NOT_NULL) {
		set_column_not_null(index, item->is_checked(TREE_COLUMN_NOT_NULL));
	}
}

void SQLiteTableEditor::_tree_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	const TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (item && p_column == TREE_COLUMN_REMOVE && p_button == MouseButton::LEFT) {
		remove_column(item->get_metadata(TREE_COLUMN_REMOVE));
	}
}

void SQLiteTableEditor::_add_pressed() {
	int number = table.columns.size() + 1;
	String name;
	bool taken = true;
	while (taken) {
		name = vformat("column_%d", number++);
		taken = false;
		for (const ColumnSpec &column : table.columns) {
			taken = taken || column.name.nocasecmp_to(name) == 0;
		}
	}
	append_column(name);
}

// ---- The menus ----

void SQLiteTableEditor::_popup_choice(bool p_arrow_clicked) {
	TreeItem *item = column_tree->get_edited();
	ERR_FAIL_NULL(item);
	choice_index = item->get_metadata(TREE_COLUMN_REMOVE);
	choice_column = column_tree->get_edited_column();
	ERR_FAIL_INDEX(choice_index, table.columns.size());
	// Not `get_custom_popup_rect()`: after a click with the mouse it lies one row lower than after a key.
	const Rect2 cell = column_tree->get_item_rect(item, choice_column);
	const Vector2i position = column_tree->get_screen_position() + cell.position + Vector2(0, cell.size.height);
	if (choice_column == TREE_COLUMN_REFERENCES) {
		_popup_references(position, cell.size.width);
		return;
	}
	choice_menu->clear();
	if (choice_column == TREE_COLUMN_TYPE) {
		for (const String &type : SQLiteDatabaseDockSchema::get_type_names()) {
			choice_menu->add_item(type);
		}
	} else {
		for (const Key key : { Key::NONE, Key::PRIMARY, Key::FOREIGN, Key::PRIMARY_FOREIGN }) {
			choice_menu->add_item(_get_key_text(key), int(key));
			choice_menu->set_item_tooltip(-1, _get_key_tooltip(key));
		}
	}
	choice_menu->reset_size();
	choice_menu->set_position(position);
	choice_menu->popup();
}

void SQLiteTableEditor::_choice_picked(int p_id) {
	if (choice_index < 0 || choice_index >= table.columns.size()) {
		return;
	}
	if (choice_column == TREE_COLUMN_TYPE) {
		set_column_type(choice_index, SQLiteDatabaseDockSchema::get_type_names()[p_id]);
	} else if (Key(p_id) != table.columns[choice_index].key) {
		set_column_key(choice_index, Key(p_id));
	}
}

// Two columns as in the mock-up, a PopupMenu has only one.
void SQLiteTableEditor::_popup_references(const Vector2i &p_position, int p_width) {
	const Ref<SQLiteDatabase> database = _open_database();
	const TableSpec named = _with_name(table);
	const Vector<SQLiteDatabaseDockSchema::ReferenceTarget> targets = SQLiteDatabaseDockSchema::get_reference_targets(database, named);
	if (database.is_valid()) {
		database->close();
	}
	const ColumnSpec &column = table.columns[choice_index];
	reference_list->clear();
	TreeItem *root = reference_list->create_item();
	for (const SQLiteDatabaseDockSchema::ReferenceTarget &target : targets) {
		TreeItem *item = reference_list->create_item(root);
		item->set_text(0, target.table + "." + target.column);
		item->set_metadata(0, target.table);
		item->set_metadata(1, target.column);
		item->set_text(1, target.table == named.name ? TTR("This table") : (target.primary ? TTR("Primary Key") : TTR("Unique")));
		item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_custom_color(1, style.text_faint);
		if (target.table == column.references_table && target.column == column.references_column) {
			item->select(0);
		}
	}
	if (targets.is_empty()) {
		TreeItem *item = reference_list->create_item(root);
		item->set_text(0, TTR("No table has a primary key or a UNIQUE column yet."));
		item->set_custom_color(0, style.text_faint);
		item->set_selectable(0, false);
		item->set_selectable(1, false);
	}
	// As high as its rows, a long list scrolls.
	const bool is_long = targets.size() > 12;
	reference_list->set_v_scroll_enabled(is_long);
	reference_list->set_custom_minimum_size(Size2(MAX(p_width, int(222 * EDSCALE)), is_long ? 320 * EDSCALE : 0));
	reference_popup->reset_size();
	Vector2i position = p_position;
	if (!is_layout_rtl()) {
		// Wider than its cell, the last one of the row: it grows to the left and stays inside the window.
		position.x -= MAX(0, reference_popup->get_size().width - p_width);
	}
	reference_popup->set_position(position);
	reference_popup->popup();
	reference_list->grab_focus();
}

void SQLiteTableEditor::_reference_picked() {
	const TreeItem *item = reference_list->get_selected();
	if (!item || choice_index < 0 || choice_index >= table.columns.size()) {
		return;
	}
	const String target = item->get_metadata(0);
	const String column = item->get_metadata(1);
	reference_popup->hide();
	set_column_reference(choice_index, target, column);
}

void SQLiteTableEditor::_reference_clicked(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::LEFT) {
		_reference_picked();
	}
}

// ---- Style ----

void SQLiteTableEditor::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	SQLiteDatabaseDockStyle::style_tree(column_tree, false);
	SQLiteDatabaseDockStyle::style_tree(reference_list, true);
	SQLiteDatabaseDockStyle::style_button(add_button);
	SQLiteDatabaseDockStyle::style_label(rules_label, SNAME("FileDataDimLabel"));
	sql_edit->set_theme_type_variation(SNAME("FileDataQueryEdit"));
	sql_edit->set_syntax_highlighter(style.make_sql_highlighter(true));
}

void SQLiteTableEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_apply_style();
			_queue_rebuild();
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

	column_tree = memnew(Tree);
	column_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	column_tree->set_custom_minimum_size(Size2(0, 80) * EDSCALE); // Gives its space to the lines below: the window keeps its size.
	column_tree->set_columns(TREE_COLUMN_MAX);
	column_tree->set_hide_root(true);
	column_tree->set_column_titles_visible(true);
	const struct {
		TreeColumn column;
		String title;
	} titles[] = {
		{ TREE_COLUMN_REMOVE, String() },
		{ TREE_COLUMN_NAME, TTR("Column Name") },
		{ TREE_COLUMN_TYPE, TTR("Data Type") },
		{ TREE_COLUMN_DEFAULT, TTR("Default Value") },
		{ TREE_COLUMN_NOT_NULL, TTR("Not Null") },
		{ TREE_COLUMN_KEY, TTR("Key") },
		{ TREE_COLUMN_REFERENCES, TTR("References") },
	};
	for (const auto &title : titles) {
		column_tree->set_column_title(title.column, title.title);
		column_tree->set_column_title_alignment(title.column, HORIZONTAL_ALIGNMENT_LEFT);
		column_tree->set_column_custom_minimum_width(title.column, COLUMN_WIDTHS[title.column] * EDSCALE);
		column_tree->set_column_expand(title.column, title.column == TREE_COLUMN_NAME);
		column_tree->set_column_clip_content(title.column, true);
	}
	column_tree->connect("cell_selected", callable_mp(this, &SQLiteTableEditor::_cell_selected));
	column_tree->connect("item_edited", callable_mp(this, &SQLiteTableEditor::_item_edited));
	column_tree->connect("button_clicked", callable_mp(this, &SQLiteTableEditor::_tree_button_clicked));
	column_tree->connect("custom_popup_edited", callable_mp(this, &SQLiteTableEditor::_popup_choice));
	list_page->add_child(column_tree);

	add_button = memnew(Button(String(U"+ ") + TTR("Column")));
	add_button->set_h_size_flags(SIZE_SHRINK_BEGIN);
	add_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteTableEditor::_add_pressed));
	list_page->add_child(add_button);

	rules_label = memnew(Label);
	_limit_lines(rules_label, 2);
	rules_label->hide();
	list_page->add_child(rules_label);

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
	_limit_lines(message_label, 3);
	message_row->add_child(message_label);

	choice_menu = memnew(PopupMenu);
	choice_menu->connect(SceneStringName(id_pressed), callable_mp(this, &SQLiteTableEditor::_choice_picked));
	add_child(choice_menu);

	reference_popup = memnew(PopupPanel);
	reference_popup->set_theme_type_variation("FileDataTargetPopup");
	add_child(reference_popup);
	reference_list = memnew(Tree);
	reference_list->set_columns(2);
	reference_list->set_hide_root(true);
	reference_list->set_select_mode(Tree::SELECT_ROW);
	reference_list->set_h_scroll_enabled(false); // Its bar would keep an empty space below the last target. A long name ends with "…".
	reference_list->connect("item_activated", callable_mp(this, &SQLiteTableEditor::_reference_picked));
	reference_list->connect("item_mouse_selected", callable_mp(this, &SQLiteTableEditor::_reference_clicked));
	reference_popup->add_child(reference_list);

	_validate();
}
