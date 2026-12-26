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
class PanelContainer;
class ScrollContainer;
class VBoxContainer;

// The part of a dialog that shows what a rebuild costs (#1617, mock-up #1692): "All rules stay.", the list of what goes, or who
// needs the column, or what the dock does not understand, or the reason of a refusal. One line per part, its tooltip is the full SQL;
// more than six scroll.
struct SQLiteDatabaseDockPlanView {
	Label *head_label = nullptr;
	PanelContainer *list_panel = nullptr;
	ScrollContainer *list_scroll = nullptr;
	VBoxContainer *list = nullptr;
	Label *note_label = nullptr;
	Label *undo_label = nullptr;
	bool all_stay = false;
	SQLiteDatabaseDockStyle style;

	void make(VBoxContainer *p_body);
	void show_plan(const SQLiteDatabaseDockSchema::TableChangePlan &p_plan);
	void set_visible(bool p_visible);
	void apply_style(const SQLiteDatabaseDockStyle &p_style);

	// A plan that cannot run leaves only Close: the main button, so Enter closes too.
	static void set_buttons(ConfirmationDialog *p_dialog, bool p_possible, const String &p_ok_text);

private:
	void _add_line(const SQLiteDatabaseDockSchema::TablePart &p_part, bool p_of_others);
	void _style_lines();
};

// The question before a rebuild of a table (#1617): moving a column, a new key, not empty, default, and deleting a column. It
// shows a plan and runs nothing: "confirmed" is the answer, also after Close, so check TableChangePlan::is_possible().
class SQLiteDatabaseDockRebuildDialog : public ConfirmationDialog {
	GDCLASS(SQLiteDatabaseDockRebuildDialog, ConfirmationDialog);

	Label *reason_label = nullptr;
	Label *warning_label = nullptr;
	SQLiteDatabaseDockPlanView plan_view;

	void _apply_style();

protected:
	void _notification(int p_what);

public:
	// `p_reason` says what changes, or for a blocked plan what cannot change.
	void popup_for(const String &p_title, const String &p_reason, const String &p_ok_text, const SQLiteDatabaseDockSchema::TableChangePlan &p_plan);

	SQLiteDatabaseDockRebuildDialog();
};

// "Change Type" of a column (mock-ups `sqlite-prompts.png`, left, and `change-type.png`): the old and the new type, and what the
// rebuild of the table costs: how many values do not convert and become NULL, and which rules cannot stay. "confirmed" is the
// answer, get_plan() is what runs then.
class SQLiteDatabaseDockChangeTypeDialog : public ConfirmationDialog {
	GDCLASS(SQLiteDatabaseDockChangeTypeDialog, ConfirmationDialog);

	SQLiteDatabaseDockStyle style;
	String database_path;
	String table;
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	String column;
	SQLiteDatabaseDockSchema::TableChangePlan plan;
	int64_t schema_version = -1; // Of the first plan: a change while the dialog is open is then seen too.
	Label *from_label = nullptr;
	Label *to_label = nullptr;
	LineEdit *from_edit = nullptr;
	OptionButton *to_option = nullptr;
	Label *rebuild_label = nullptr;
	Label *lost_label = nullptr;
	SQLiteDatabaseDockPlanView plan_view;

	void _update();
	void _apply_style();

protected:
	void _notification(int p_what);

public:
	void popup_for(const String &p_database_path, const String &p_table, const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns, const String &p_column);
	SQLiteDatabaseDockSchema::TableChangePlan get_plan() const { return plan; }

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
