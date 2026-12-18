/**************************************************************************/
/*  data_insert_into_table_dialog.h                                       */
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

class CheckBox;
class Tree;

// Save In SQLite Database > Insert Into Table (#868, `insert-into-table.png`): lists the tables of the database. A table fits when
// it has a column for every variable of the entries; the others are grayed with the missing columns and cannot be picked. A row
// whose key exists is skipped and reported, or replaced (a choice of the dialog). All rows are written in one transaction.
class DataInsertIntoTableDialog : public DataSaveInSQLiteDatabaseDialog {
	GDCLASS(DataInsertIntoTableDialog, DataSaveInSQLiteDatabaseDialog);

	struct TableInfo {
		String name;
		PackedStringArray table_columns;
		String key; // The primary key column the entries have a value for; else empty.
		bool fits = false;
	};

	Vector<TableInfo> tables;
	Tree *table_tree = nullptr;
	CheckBox *skip_radio = nullptr;
	CheckBox *replace_radio = nullptr;
	Label *summary_label = nullptr;
	bool updating = false;

	void _load_tables();
	void _update();
	PackedStringArray _existing_keys(const Ref<SQLiteDatabase> &p_db, const TableInfo &p_table) const;
	void _database_changed() override;
	void _table_selected();
	void _mode_toggled(bool p_on, int p_which);
	void _confirmed();

public:
	// The variables of the entries that the table has no column for; empty if it fits.
	static PackedStringArray get_missing_columns(const PackedStringArray &p_table_columns, const PackedStringArray &p_entry_columns);
	// The values of the key column that already exist in the table; empty if the key is empty.
	static PackedStringArray get_existing_keys(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_key);
	// Writes the rows in one transaction; with a key that exists, skipped (r_skipped) or replaced. On error: rolled back, r_message is the reason.
	static Error insert_rows(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_key, const PackedStringArray &p_columns, const Array &p_rows, bool p_replace, int &r_inserted, int &r_skipped, PackedStringArray &r_skipped_keys, String &r_message);

	virtual void popup_for(const DataTransferRequest &p_request) override;

	DataInsertIntoTableDialog();
};
