/**************************************************************************/
/*  sqlite_data_table_panel.h                                             */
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

#include "../sqlite_database.h"

#include "editor/data/data_table_editor.h"

class ConfirmationDialog;
class DatabaseTableDialog;
class Label;
class LineEdit;
class MenuButton;
class TextEdit;
class Tree;

// The SQLite part of the Data Tables dock (#437, #481): the tabs SQL (read-only queries, and SQL that changes the
// database in one transaction) and Keys (primary and foreign keys of the shown table), the Database menu (edit,
// rename and delete tables and views, add a column, set a cell to NULL, revert the pending edits), and Save: the
// pending edits of all tables in one transaction. Row edits stay pending per table (shown in the accent color,
// one undo history per database) until Save.
class SQLiteDataTablePanel : public DataTableEditorExtension {
	GDCLASS(SQLiteDataTablePanel, DataTableEditorExtension);

	enum DatabaseMenuItem {
		MENU_EDIT,
		MENU_ADD_COLUMN,
		MENU_RENAME,
		MENU_DELETE,
		MENU_SET_NULL,
		MENU_REVERT,
	};

	DataTableEditor *dock = nullptr;
	Ref<Resource> resource; // The shown database; null while the shown file is not one.
	Ref<DataFileTable> table; // The shown table or view.
	String info_key; // The database and table the Keys tab and `view` are read for.
	bool info_dirty = true;
	bool view = false; // The shown table is a view: rows are read-only.

	MenuButton *database_menu = nullptr;
	VBoxContainer *keys_panel = nullptr;
	Tree *keys_tree = nullptr;
	Label *keys_label = nullptr;
	TextEdit *sql_edit = nullptr;
	Tree *query_tree = nullptr;
	Label *sql_status = nullptr;
	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_edit = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;
	DatabaseTableDialog *table_dialog = nullptr;

	String _get_path() const;
	Ref<SQLiteDatabase> _open(SQLiteDatabase::OpenMode p_mode, Label *p_status) const;
	bool _has_pending() const;
	bool _has_pending_table() const;
	void _update_info();
	void _update_menu();
	void _changed(const String &p_message, const Variant &p_key);
	void _database_menu_pressed(int p_id);
	void _run_query();
	void _run_sql();
	void _rename_confirmed();
	void _delete_confirmed();
	void _table_dialog_applied(const String &p_message);
	void _sql_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);

public:
	virtual bool handles(const Ref<Resource> &p_resource) const override;
	virtual void file_changed(const Ref<Resource> &p_resource, const Ref<DataFileTable> &p_table) override;
	virtual Error save(const Ref<Resource> &p_resource, const Vector<Ref<DataFileTable>> &p_tables, String &r_message) override;

	static DataTableEditorExtension *create(DataTableEditor *p_dock);

	explicit SQLiteDataTablePanel(DataTableEditor *p_dock);
};
