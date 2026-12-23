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

#include "core/io/data_layout.h"

class CreateDialog;
class EditorFileDialog;
class OptionButton;
class Tree;
class TreeItem;

// Save In SQLite Database > Create New Table (#868, `array-create-table.png`): database, table name, the columns filled from the
// entries (key, type, not empty, default) and "Create and Insert". The same columns the New Table dialog of the SQLite
// Database dock shows; they can be adjusted before the table is created. The table and all rows are written in one transaction.
class DataCreateTableDialog : public DataSaveInSQLiteDatabaseDialog {
	GDCLASS(DataCreateTableDialog, DataSaveInSQLiteDatabaseDialog);

	enum Column {
		COLUMN_NAME,
		COLUMN_TYPE,
		COLUMN_KEY,
		COLUMN_NOT_EMPTY,
		COLUMN_DEFAULT,
		COLUMN_MAX,
	};

	enum Source {
		SOURCE_ENTRIES,
		SOURCE_LAYOUT,
		SOURCE_CLASS,
		SOURCE_EMPTY,
	};

	Ref<DataLayout> layout; // Columns from a DataLayout file or a class.
	EditorFileDialog *layout_dialog = nullptr;
	CreateDialog *class_dialog = nullptr;
	LineEdit *table_edit = nullptr;
	OptionButton *source_choice = nullptr;
	Tree *column_tree = nullptr;
	Label *info_label = nullptr;
	Button *add_button_column = nullptr;
	Button *delete_button_column = nullptr;

	void _fill_columns(int p_source);
	TreeItem *_add_column_item(const String &p_name, const String &p_type, bool p_key, bool p_not_empty, const String &p_default);
	void _add_placeholder();
	bool _is_placeholder(const TreeItem *p_item) const;
	Vector<TreeItem *> _get_column_items() const;
	void _layout_selected(const String &p_path);
	void _class_selected();
	void _update();
	void _database_changed() override;
	void _table_changed(const String &p_text);
	void _source_selected(int p_index);
	void _add_column();
	void _delete_column();
	void _item_edited();
	void _item_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	// Key and Not empty are drawn as glyphs like the New Table dialog of the dock: the state is the cell metadata.
	static bool _is_on(const TreeItem *p_item, int p_column);
	static void _set_on(TreeItem *p_item, int p_column, bool p_on);
	void _confirmed();

public:
	// Creates the table and inserts the rows in one transaction; an existing table gives ERR_ALREADY_EXISTS and nothing is written.
	static Error create_and_insert(const Ref<SQLiteDatabase> &p_db, const String &p_table, const PackedStringArray &p_definitions, const PackedStringArray &p_names, const PackedStringArray &p_entry_columns, const Array &p_rows, int &r_inserted, String &r_message);

	virtual void popup_for(const DataTransferRequest &p_request) override;

	DataCreateTableDialog();
};
