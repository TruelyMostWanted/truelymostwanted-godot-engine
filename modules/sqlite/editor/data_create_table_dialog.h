/**************************************************************************/
/*  data_create_table_dialog.h                                            */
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

#include "data_save_in_sqlite_database_dialog.h"
#include "sqlite_database_dock_schema.h"

#include "core/io/data_layout.h"

class CheckBox;
class CreateDialog;
class EditorFileDialog;
class OptionButton;
class SQLiteTableEditor;

// Save In SQLite Database > Create New Table (#868, #1616): database, table name, the columns filled from the entries and
// "Create and Insert". The table is edited in the SQLiteTableEditor the New Table dialog of the SQLite Database dock shows
// too, as a list or as SQL. The table and all rows are written in one transaction.
class DataCreateTableDialog : public DataSaveInSQLiteDatabaseDialog {
	GDCLASS(DataCreateTableDialog, DataSaveInSQLiteDatabaseDialog);

	using ColumnSpec = SQLiteDatabaseDockSchema::ColumnSpec;
	using TableSpec = SQLiteDatabaseDockSchema::TableSpec;

	enum Source {
		SOURCE_ENTRIES,
		SOURCE_LAYOUT,
		SOURCE_CLASS,
		SOURCE_EMPTY,
	};

	int source = SOURCE_ENTRIES; // Where the shown columns come from.
	String class_type;
	String path_problem; // Why the database cannot be used.
	String source_problem; // Why the class gave no columns; a change of the table clears it.

	EditorFileDialog *layout_dialog = nullptr;
	CreateDialog *class_dialog = nullptr;
	LineEdit *table_edit = nullptr;
	OptionButton *source_choice = nullptr;
	CheckBox *inherited_check = nullptr;
	SQLiteTableEditor *table_editor = nullptr;

	void _take_columns(int p_source, Vector<ColumnSpec> p_columns);
	void _take_entries();
	void _take_class();
	void _layout_selected(const String &p_path);
	void _class_selected();
	void _source_canceled();
	void _source_selected(int p_index);
	void _database_changed() override;
	void _table_name_edited(const String &p_name);
	void _table_changed();
	void _advanced_toggled(bool p_open);
	void _update_fields();
	void _check_path();
	void _update_problem();
	void _confirmed();

public:
	// Creates the table and inserts the rows in one transaction; an existing table gives ERR_ALREADY_EXISTS and nothing is written.
	static Error create_and_insert(const Ref<SQLiteDatabase> &p_db, const SQLiteDatabaseDockSchema::TableSpec &p_table, const PackedStringArray &p_entry_columns, const Array &p_rows, int &r_inserted, String &r_message);

	virtual void popup_for(const DataTransferRequest &p_request) override;

	DataCreateTableDialog();
};
