/**************************************************************************/
/*  sqlite_new_table_dialog.h                                             */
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

#include "core/io/data_layout.h"
#include "scene/gui/dialogs.h"

class EditorFileDialog;
class Label;
class LineEdit;
class OptionButton;
class Tree;
class TreeItem;

// The New Table dialog (#877, mock-up `sqlite-new-table.png`): the database, the table name, where the columns come
// from (Empty, a DataLayout file, a Class, Entries), and the columns with type, key, not empty and default. Creates the
// table, and the database file when it does not exist. A database in res:// is refused with a hint: its files are read-only
// in the engine. Also used by Save In SQLite Database (#868), which sets the Entries.
class SQLiteNewTableDialog : public ConfirmationDialog {
	GDCLASS(SQLiteNewTableDialog, ConfirmationDialog);

public:
	enum ColumnsFrom {
		COLUMNS_FROM_EMPTY,
		COLUMNS_FROM_LAYOUT_FILE,
		COLUMNS_FROM_CLASS,
		COLUMNS_FROM_ENTRIES,
	};

private:
	enum TreeColumn {
		TREE_COLUMN_NAME,
		TREE_COLUMN_TYPE,
		TREE_COLUMN_KEY,
		TREE_COLUMN_NOT_NULL,
		TREE_COLUMN_DEFAULT,
		TREE_COLUMN_MAX,
	};

	SQLiteDatabaseDockStyle style;
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	Ref<DataLayout> entries_layout;

	LineEdit *database_edit = nullptr;
	LineEdit *table_edit = nullptr;
	OptionButton *from_option = nullptr;
	Label *from_hint = nullptr;
	Tree *column_tree = nullptr;
	Button *add_button = nullptr;
	Button *delete_button = nullptr;
	Label *message_label = nullptr;
	EditorFileDialog *file_dialog = nullptr;
	int pending_from = COLUMNS_FROM_EMPTY;

	void _apply_style();
	void _rebuild_tree();
	void _validate();
	void _item_edited();
	void _item_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _add_column();
	void _delete_column();
	void _from_selected(int p_index);
	void _file_selected(const String &p_path);
	void _set_columns_from_layout(const Ref<DataLayout> &p_layout);
	void _confirmed();
	String _get_database_path() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Opens the dialog for a database (a path, maybe of a file that does not exist yet) and a suggested table name.
	void popup_for(const String &p_database_path, const String &p_table_name = String());
	// Entries of Save In SQLite Database: offered as "Entries" in Columns from, and taken at once when p_select is true.
	void set_entries_layout(const Ref<DataLayout> &p_layout, bool p_select = false);
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> get_columns() const { return columns; }
	String get_table_name() const;
	// The reason the dialog cannot create the table now, empty when it can.
	String get_problem() const;
	// A SQL declared type for a layout column: INTEGER, REAL, TEXT or BLOB.
	static String get_declared_type(Variant::Type p_type);
	// The columns of a layout; a column named `id` is the key, as in the mock-up of Create New Table.
	static Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns_from_layout(const Ref<DataLayout> &p_layout);

	SQLiteNewTableDialog();
};
