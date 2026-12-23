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

class CheckBox;
class EditorFileDialog;
class LineEdit;
class OptionButton;
class SQLiteTableEditor;

// The New Table dialog (#877, #1616): the database, the table name, where the columns come from (Empty, a DataLayout file, a
// Class, Entries), and the table itself in a SQLiteTableEditor, as a list or as SQL. Creates the table, and the database file
// when it does not exist. A database that cannot be written is refused with a hint.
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
	Ref<DataLayout> entries_layout;
	int source = COLUMNS_FROM_EMPTY; // Where the shown columns come from.
	int pending_from = COLUMNS_FROM_EMPTY;
	String class_path;
	String path_problem; // Why the database cannot be used.
	String source_problem; // Why the chosen file gave no columns; a change of the table clears it.

	LineEdit *database_edit = nullptr;
	LineEdit *table_edit = nullptr;
	OptionButton *from_option = nullptr;
	LineEdit *class_edit = nullptr;
	CheckBox *inherited_check = nullptr;
	SQLiteTableEditor *table_editor = nullptr;
	EditorFileDialog *file_dialog = nullptr;

	void _apply_style();
	void _check_path();
	void _update_problem();
	void _update_fields();
	void _database_edited();
	void _table_name_edited(const String &p_name);
	void _table_changed();
	void _advanced_toggled(bool p_open);
	void _from_selected(int p_index);
	void _file_selected(const String &p_path);
	void _file_canceled();
	void _class_path_entered();
	void _take_columns(int p_source, const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns);
	void _take_class();
	void _confirmed();
	String _get_database_path() const;
	String _get_form_problem() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Opens the dialog for a database (a path, maybe of a file that does not exist yet) and a suggested table name.
	void popup_for(const String &p_database_path, const String &p_table_name = String());
	// Entries of Save In SQLite Database: offered as "Entries" in Columns from, and taken at once when p_select is true.
	void set_entries_layout(const Ref<DataLayout> &p_layout, bool p_select = false);
	// The reason the dialog cannot create the table now, empty when it can.
	String get_problem() const;
	// A SQL declared type for a layout column: INTEGER, REAL, TEXT or BLOB.
	static String get_declared_type(Variant::Type p_type);
	// The columns of a layout; a column named `id` is the key, as in the mock-up of Create New Table.
	static Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns_from_layout(const Ref<DataLayout> &p_layout);

	SQLiteNewTableDialog();
};
