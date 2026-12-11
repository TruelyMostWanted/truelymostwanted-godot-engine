/**************************************************************************/
/*  sqlite_database_dock_prompts.h                                        */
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

#include "scene/gui/dialogs.h"

class Label;
class LineEdit;
class OptionButton;

// "Change Type" of a column (mock-up `sqlite-prompts.png`, left): the old and the new type, and what the rebuild of the
// table costs: how many values do not convert and become NULL, and that UNIQUE, CHECK and FOREIGN KEY clauses are lost.
class SQLiteDatabaseDockChangeTypeDialog : public ConfirmationDialog {
	GDCLASS(SQLiteDatabaseDockChangeTypeDialog, ConfirmationDialog);

	SQLiteDatabaseDockStyle style;
	String database_path;
	String table;
	String column;
	Label *from_label = nullptr;
	Label *to_label = nullptr;
	LineEdit *from_edit = nullptr;
	OptionButton *to_option = nullptr;
	Label *rebuild_label = nullptr;
	Label *lost_label = nullptr;
	Label *clauses_label = nullptr;
	Label *undo_label = nullptr;

	void _update();
	void _apply_style();
	void _confirmed();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void popup_for(const String &p_database_path, const String &p_table, const String &p_column, const String &p_type);

	SQLiteDatabaseDockChangeTypeDialog();
};

// "Unsaved rows" (mock-up `sqlite-prompts.png`, right): pending row changes are saved or discarded before a change of
// the columns or a statement that changes data runs.
class SQLiteDatabaseDockUnsavedDialog : public ConfirmationDialog {
	GDCLASS(SQLiteDatabaseDockUnsavedDialog, ConfirmationDialog);

	SQLiteDatabaseDockStyle style;
	Label *message_label = nullptr;
	Label *note_label = nullptr;
	Button *discard_button = nullptr;

	void _apply_style();
	void _discard_pressed();
	void _save_confirmed();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// "save_requested" after Save and Continue, "discard_requested" after Discard; Cancel only closes.
	void popup_for(const String &p_table, int p_pending);

	SQLiteDatabaseDockUnsavedDialog();
};
