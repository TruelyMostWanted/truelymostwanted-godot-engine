/**************************************************************************/
/*  sqlite_table_editor.h                                                 */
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

#include "sqlite_database_dock_schema.h"
#include "sqlite_database_dock_style.h"

#include "scene/gui/box_container.h"

class Button;
class CodeEdit;
class Label;
class PopupMenu;
class PopupPanel;
class TabContainer;
class TextureRect;
class Tree;
class TreeItem;

// A new table as a list and as SQL (#1616): the tabs Column List and Advanced show the same table and both can be edited, the
// line below says what is wrong. Shared by the New Table window and Save In SQLite Database > Create New Table. It writes
// nothing: a window asks for get_problem() and get_table(), and runs the statement.
class SQLiteTableEditor : public VBoxContainer {
	GDCLASS(SQLiteTableEditor, VBoxContainer);

	using Key = SQLiteDatabaseDockSchema::Key;
	using ColumnSpec = SQLiteDatabaseDockSchema::ColumnSpec;
	using TableSpec = SQLiteDatabaseDockSchema::TableSpec;

	enum Tab {
		TAB_LIST,
		TAB_ADVANCED,
	};

	enum TreeColumn {
		TREE_COLUMN_REMOVE,
		TREE_COLUMN_NAME,
		TREE_COLUMN_TYPE,
		TREE_COLUMN_DEFAULT,
		TREE_COLUMN_NOT_NULL,
		TREE_COLUMN_KEY,
		TREE_COLUMN_REFERENCES,
		TREE_COLUMN_MAX,
	};

	enum MessageKind {
		MESSAGE_PLAIN,
		MESSAGE_HINT,
		MESSAGE_VALID,
		MESSAGE_WARNING,
		MESSAGE_ERROR,
	};

	SQLiteDatabaseDockStyle style;
	String database_path;
	TableSpec table; // The table of the list.
	String name_problem; // SQLite refuses the table name; `table` has the one before.
	String list_error; // Why the last change in the list was refused.
	bool advanced_open = false;
	String opened_sql; // The text Advanced started with: unchanged, the list stays as it is.
	TableSpec sql_table; // The table of the text in Advanced.
	String sql_error;
	String form_problem;
	String left_out_hint;
	String hint;
	String problem;

	TabContainer *tabs = nullptr;
	Tree *column_tree = nullptr;
	Button *add_button = nullptr;
	Label *rules_label = nullptr;
	CodeEdit *sql_edit = nullptr;
	TextureRect *message_icon = nullptr;
	Label *message_label = nullptr;
	PopupMenu *choice_menu = nullptr; // The choices of Data Type and Key.
	PopupPanel *reference_popup = nullptr;
	Tree *reference_list = nullptr;
	int choice_index = -1; // The column the open menu belongs to.
	int choice_column = -1;
	bool rebuild_queued = false;

	static TableSpec _with_name(const TableSpec &p_table);
	static bool _is_valid(const TableSpec &p_table, String &r_message);
	static String _get_key_text(Key p_key);
	static String _get_key_tooltip(Key p_key);
	static String _add_enum_hint(const String &p_sql, int p_line, const String &p_message);
	Ref<SQLiteDatabase> _open_database() const;
	bool _is_sql_changed() const;

	bool _change(TableSpec p_table);
	void _changed();
	void _validate();
	void _show_message(MessageKind p_kind, const String &p_text);
	void _read_sql();

	void _apply_style();
	void _queue_rebuild();
	void _rebuild_tree();
	void _fit_choice_columns();
	void _build_item(TreeItem *p_item, int p_index);
	void _cell_selected();
	void _item_edited();
	void _tree_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _add_pressed();
	void _popup_choice(bool p_arrow_clicked);
	void _popup_references(const Vector2i &p_position, int p_width);
	void _choice_picked(int p_id);
	void _reference_picked();
	void _reference_clicked(const Vector2 &p_position, MouseButton p_button);
	void _tab_changed(int p_tab);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Shows a table in Column List and closes Advanced.
	void set_table(const TableSpec &p_table);
	// The table of the open tab. Run `build_create_sql()` of it.
	TableSpec get_table() const;
	// The reason this table cannot be created now, empty when it can.
	String get_problem() const { return problem; }

	// The database whose tables References offers; it may not exist yet.
	void set_database_path(const String &p_path);
	// The table name typed in the window. The rules follow it.
	void set_table_name(const String &p_name);
	// A problem of the fields of the window, shown here and part of get_problem().
	void set_form_problem(const String &p_problem);
	// The properties of a class that are no columns (REQ-8), and a plain note of the window. Shown while nothing is wrong.
	void set_left_out_names(const PackedStringArray &p_names, const String &p_class);
	void set_hint(const String &p_hint);

	// Switches the tab. False when the text in Advanced has an error: then it stays open.
	bool set_advanced_open(bool p_open);
	bool is_advanced_open() const { return advanced_open; }
	void set_sql(const String &p_sql);
	String get_sql() const;

	// Changes in the list. False when SQLite refuses the new table: then nothing changes and the message says why.
	bool append_column(const String &p_name);
	bool rename_column(int p_index, const String &p_name);
	bool set_column_type(int p_index, const String &p_type);
	bool set_column_default(int p_index, const String &p_text);
	bool set_column_not_null(int p_index, bool p_not_null);
	bool set_column_key(int p_index, Key p_key);
	bool set_column_reference(int p_index, const String &p_table, const String &p_column);
	// Refused as well while get_rules_naming() has a rule.
	bool remove_column(int p_index);
	// The rules of the table and of the other columns that name the column.
	PackedStringArray get_rules_naming(int p_index) const;

	SQLiteTableEditor();
};
