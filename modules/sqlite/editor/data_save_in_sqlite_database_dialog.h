/**************************************************************************/
/*  data_save_in_sqlite_database_dialog.h                                 */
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

#include "editor/data/data_transfer_request.h"
#include "scene/gui/dialogs.h"

class Button;
class EditorFileDialog;
class Label;
class LineEdit;
class VBoxContainer;

// Save In SQLite Database (#868): the shared part of Create New Table and Insert Into Table (`array-create-table.png`,
// `insert-into-table.png`). It turns the target (array, dictionary, resource, node tree) into flat rows with the same mapping as
// the code call, opens the database and writes the rows in one transaction. A database in `res://` is refused with a plain hint:
// the PCK of an exported game is read-only. The menu reaches it through DataSerializeMenuPlugin::set_sqlite_handler().
class DataSaveInSQLiteDatabaseDialog : public ConfirmationDialog {
	GDCLASS(DataSaveInSQLiteDatabaseDialog, ConfirmationDialog);

protected:
	DataTransferRequest request;
	Variant value;
	Array rows; // One Dictionary of column to plain value per entry (the main table; inner lists are not written here).
	PackedStringArray columns; // The variables of the entries, in order.
	String key_column; // The key of a Dictionary source; else empty.
	String target_name;

	LineEdit *source_edit = nullptr;
	LineEdit *database_edit = nullptr;
	Button *database_button = nullptr;
	Button *new_database_button = nullptr;
	Label *message_label = nullptr;
	EditorFileDialog *database_dialog = nullptr;
	bool database_new = false;

	// Source and Database rows, built by the subclass in the order its mock-up has them.
	void _add_source_row(VBoxContainer *p_parent);
	void _add_database_row(VBoxContainer *p_parent, bool p_with_new);
	// Fills value, rows and columns; the message says why not.
	bool _collect(String &r_message);
	// The database to start with: the last one used here, else the one open in the SQLite Database dock.
	static String get_default_database();
	static void remember_database(const String &p_path);
	Ref<SQLiteDatabase> _open_database(String &r_message) const;
	static String get_sql_type(const Variant &p_sample);
	// The path SQLiteDatabase opens: res:// is globalized (editor only); the folder is made.
	static String get_open_path(const String &p_path);
	static String quote_name(const String &p_name);
	static Variant to_sql_value(const Variant &p_value);

	virtual void _database_changed() {}
	void _database_text_changed(const String &p_text);
	void _browse_database();
	void _new_database();
	void _database_selected(const String &p_path);

	static void _bind_methods();

public:
	// The hint for a path that cannot hold the database; empty if it can.
	static String check_database_path(const String &p_path);
	// Why the database file (or, for a new file, its folder) takes no write; empty if it does.
	static String check_write_access(const String &p_path);
	// Flattens a value (array, dictionary, object) into one row per entry with the columns of the rows; false with r_message if it fits no table.
	static bool collect_rows(const Variant &p_value, String &r_key_column, Array &r_rows, PackedStringArray &r_columns, String &r_message);
	// Starts the dialog of the menu: `p_action` is DataSerializeMenuPlugin::SQLiteAction.
	static void open_from_menu(int p_kind, int64_t p_object, const StringName &p_property, int p_action);
	static void register_handler();

	virtual void popup_for(const DataTransferRequest &p_request);

	DataSaveInSQLiteDatabaseDialog();
};
