/**************************************************************************/
/*  sqlite_database_dock.h                                                */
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

#include "sqlite_database_dock_prompts.h"
#include "sqlite_database_dock_rows.h"
#include "sqlite_database_dock_schema.h"
#include "sqlite_database_dock_style.h"
#include "sqlite_new_table_dialog.h"

#include "core/templates/hash_map.h"
#include "editor/docks/editor_dock.h"
#include "scene/gui/data_table_grid.h"

class ButtonGroup;
class CodeEdit;
class ConfirmationDialog;
class EditorFileDialog;
class HSplitContainer;
class Label;
class LineEdit;
class MenuButton;
class PanelContainer;
class PopupMenu;
class Tree;
class VBoxContainer;

// A grid of the SQLite Database dock. The Rows tab shows the rows of a table with their pending cells, the Columns tab the
// structure as text cells, the Query tab a result; the grid has no edits of its own (`commit_edits` is off): the dock
// writes them through SQLiteDatabaseDockRows.
class SQLiteDatabaseDockGrid : public DataTableGrid {
	GDCLASS(SQLiteDatabaseDockGrid, DataTableGrid);

	Ref<SQLiteDatabaseDockRows> rows;
	PackedStringArray titles;
	PackedStringArray title_suffixes; // The type and the key mark, drawn small after the name.
	SQLiteDatabaseDockStyle style;
	int default_column = -1; // The Columns tab: the column with the defaults, "none" and "NULL" drawn dim.

protected:
	virtual String _get_column_title(int p_column) const override;
	virtual String _get_column_title_suffix(int p_column) const override;
	virtual String _get_cell_text(int p_row, int p_column) const override;
	virtual bool _is_cell_italic(int p_row, int p_column) const override;
	virtual bool _is_cell_editable(int p_row, int p_column) const override;
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual Color _get_cell_font_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;

public:
	void set_rows(const Ref<SQLiteDatabaseDockRows> &p_rows) { rows = p_rows; }
	void set_titles(const PackedStringArray &p_titles, const PackedStringArray &p_suffixes = PackedStringArray()) {
		titles = p_titles;
		title_suffixes = p_suffixes;
		// A column is at least as wide as its title (`sqlite-dock-rows.png`: "unit TEXT" whole).
		reset_auto_column_widths();
	}
	void set_style(const SQLiteDatabaseDockStyle &p_style) { style = p_style; }
	void set_default_column(int p_column) { default_column = p_column; }
};

// The SQLite Database dock (#877, mock-ups `sqlite-dock-*.png`): Databases and Tables on the left; Rows, Columns and
// Query on the right; an empty database offers Create Table. Rows are edited as pending changes and written with Save
// (Ctrl+S) in one transaction; changes of tables and columns run at once after their dialog and cannot be undone.
// Opens when a database file is created or double-clicked, with or without tables. No View Mode and Edit Mode.
class SQLiteDatabaseDock : public EditorDock {
	GDCLASS(SQLiteDatabaseDock, EditorDock);

	enum Page {
		PAGE_ROWS,
		PAGE_COLUMNS,
		PAGE_QUERY,
		PAGE_MAX,
	};

	// What the name dialog does with the text.
	enum NameAction {
		NAME_RENAME_TABLE,
		NAME_DUPLICATE_TABLE,
		NAME_ADD_COLUMN,
		NAME_RENAME_COLUMN,
	};

	enum DatabaseFileAction {
		FILE_ACTION_NEW,
		FILE_ACTION_OPEN,
	};

	struct Database {
		String path;
		String table; // The shown table or view.
		HashMap<String, Ref<SQLiteDatabaseDockRows>> rows; // Tables with rows read, their pending changes stay.
		uint64_t change_mark = 0; // SQLiteDatabaseDockRows::get_change_mark() when the editor lost the focus; 0 before.
		String read_error; // Why the tables cannot be read (locked, not a database), shown once per error.
		String write_error; // Why nothing can be written now (write-protected, another writer): editing is off (#877 O9, O10).
		PackedStringArray tables; // The tables and views of the last read: listed while the file is locked (#877).
		PackedStringArray views;
	};

	static constexpr int HISTORY_SIZE = 20;
	static inline SQLiteDatabaseDock *singleton = nullptr;

	Vector<Database> databases;
	int current = -1;
	PackedStringArray table_names; // Tables and views of the shown database.
	PackedStringArray view_names;
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> column_specs; // The columns of the shown table.
	PackedStringArray history;
	NameAction name_action = NAME_RENAME_TABLE;
	DatabaseFileAction file_action = FILE_ACTION_NEW;
	Callable continue_after_save;
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> pending_columns; // A rebuild waiting for the question.
	PackedStringArray pending_old_names;
	SQLiteDatabaseDockSchema::TableChangePlan pending_plan; // What the open question shows, it runs after the OK.
	String pending_script;
	SQLiteDatabaseDockStyle style;
	Page page = PAGE_ROWS;
	String database_filter;
	String table_filter;
	bool updating = false;
	String name_target; // The table or column the name dialog works on.
	String unsaved_table; // The scope of the open question: a table, empty for the database.
	int pending_select_column = -1;

	// Panels and bars of the mock-up layout.
	PanelContainer *left_panel = nullptr;
	PanelContainer *right_panel = nullptr;
	PanelContainer *database_head = nullptr;
	PanelContainer *table_head = nullptr;
	PanelContainer *tab_bar = nullptr;
	PanelContainer *rows_toolbar = nullptr;
	PanelContainer *columns_toolbar = nullptr;
	PanelContainer *query_toolbar = nullptr;
	PanelContainer *rows_status_bar = nullptr;
	PanelContainer *columns_note_bar = nullptr;
	PanelContainer *query_status_bar = nullptr;
	Label *database_head_label = nullptr;
	Label *table_head_label = nullptr;

	// Left.
	LineEdit *database_filter_edit = nullptr;
	Tree *database_tree = nullptr;
	Button *database_add_button = nullptr;
	Button *database_open_button = nullptr;
	LineEdit *table_filter_edit = nullptr;
	Tree *table_tree = nullptr;
	Button *table_add_button = nullptr;
	Button *table_rename_button = nullptr;
	Button *table_duplicate_button = nullptr;
	Button *table_delete_button = nullptr;
	PopupMenu *table_menu = nullptr;
	Label *no_tables_label = nullptr;

	// Right.
	VBoxContainer *content_box = nullptr; // Tabs and pages.
	VBoxContainer *empty_box = nullptr; // An empty database, or none.
	Label *empty_label = nullptr;
	Label *empty_hint_label = nullptr;
	Button *create_table_button = nullptr;
	Button *tab_buttons[PAGE_MAX] = {};
	Ref<ButtonGroup> tab_group;
	VBoxContainer *pages[PAGE_MAX] = {};

	// Rows.
	Button *add_row_button = nullptr;
	Button *duplicate_row_button = nullptr;
	Button *delete_row_button = nullptr;
	Button *set_null_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	LineEdit *row_filter_edit = nullptr;
	SQLiteDatabaseDockGrid *rows_grid = nullptr;
	Label *rows_status_label = nullptr;
	Label *rows_pending_label = nullptr;

	// Columns.
	Button *add_column_button = nullptr;
	Button *rename_column_button = nullptr;
	Button *change_type_button = nullptr;
	Button *delete_column_button = nullptr;
	Button *move_up_button = nullptr;
	Button *move_down_button = nullptr;
	SQLiteDatabaseDockGrid *columns_grid = nullptr;
	Label *columns_note_label = nullptr;
	Ref<DataTable> columns_table;

	// Query.
	Button *run_button = nullptr;
	MenuButton *history_button = nullptr;
	Label *query_hint_label = nullptr;
	CodeEdit *query_edit = nullptr;
	SQLiteDatabaseDockGrid *result_grid = nullptr;
	Label *query_status_label = nullptr;
	Button *result_previous_button = nullptr;
	Button *result_next_button = nullptr;
	String result_sql; // The statement of the shown result, read again for another page.
	int64_t result_offset = 0;
	int64_t result_total = 0;

	// Dialogs.
	SQLiteNewTableDialog *new_table_dialog = nullptr;
	SQLiteDatabaseDockChangeTypeDialog *change_type_dialog = nullptr;
	SQLiteDatabaseDockUnsavedDialog *unsaved_dialog = nullptr;
	ConfirmationDialog *name_dialog = nullptr;
	LineEdit *name_edit = nullptr;
	Label *name_message = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;
	SQLiteDatabaseDockRebuildDialog *rebuild_dialog = nullptr;
	ConfirmationDialog *run_dialog = nullptr;
	AcceptDialog *error_dialog = nullptr;
	EditorFileDialog *file_dialog = nullptr;

	Database *_get_database();
	const Database *_get_database() const;
	String _get_table() const;
	Ref<SQLiteDatabaseDockRows> _get_rows(const String &p_table);
	bool _is_read_only() const;
	bool _is_view(const String &p_table) const;
	int _get_pending(const String &p_table = String()) const; // One table, or the whole database.
	void _show_error(const String &p_message);

	void _build_left(VBoxContainer *p_left);
	void _build_rows_page(VBoxContainer *p_page);
	void _build_columns_page(VBoxContainer *p_page);
	void _build_query_page(VBoxContainer *p_page);
	PanelContainer *_make_bar(VBoxContainer *p_parent);
	void _apply_style();

	void _refresh_databases();
	void _refresh_tables(const String &p_select = String());
	void _refresh_content();
	void _clear_query_result();
	void _show_refused(const Ref<SQLiteDatabaseDockRows> &p_rows);
	void _show_result(const SQLiteDatabaseDockSchema::ScriptResult &p_result, int64_t p_offset, double p_msec);
	void _result_page(int p_direction);
	void _refresh_rows_status();
	void _refresh_columns();
	void _update_buttons();
	void _set_page(int p_page);
	void _database_selected();
	void _table_selected();
	void _table_gui_input(const Ref<InputEvent> &p_event);
	void _table_menu_id_pressed(int p_id);
	void _database_filter_changed(const String &p_text);
	void _table_filter_changed(const String &p_text);

	void _database_file_requested(int p_action);
	void _database_file_selected(const String &p_path);
	void _new_table_requested();
	void _table_created(const String &p_path, const String &p_table);
	void _rename_table_requested();
	void _duplicate_table_requested();
	void _delete_table_requested();
	void _delete_table_confirmed();
	void _name_confirmed();
	void _name_text_changed(const String &p_text);
	void _open_name_dialog(int p_action, const String &p_title, const String &p_text, const String &p_target);

	// Pending rows: runs p_then after the pending rows of p_table (empty: of the database) were saved or discarded.
	void _ensure_saved(const String &p_table, const Callable &p_then);
	// Focus in (like scenes and scripts): a database written outside since the focus out reads its rows again; pending
	// rows of the shown database ask first (save or discard).
	void _check_disk_changes();
	void _reload_database(int p_index);
	void _unsaved_save();
	void _unsaved_discard();
	bool _save_database(Database &p_database, String &r_message, String &r_failed_table);

	void _rows_changed();
	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message);
	void _add_row();
	void _duplicate_rows();
	void _delete_rows();
	void _set_null();
	void _undo();
	void _redo();
	void _row_filter_changed(const String &p_text);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _row_add_requested(int p_row);

	int _get_selected_column() const;
	void _column_cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_button);
	void _column_cell_edited(int p_row, int p_column, const Variant &p_value);
	void _add_column();
	void _rename_column_requested();
	void _change_type_requested();
	void _show_change_type(const String &p_column);
	void _type_confirmed();
	void _delete_column_requested();
	void _show_delete_column(const String &p_column);
	void _apply_rename_column(const String &p_column, const String &p_new_name);
	void _move_column(int p_direction);
	void _prepare_rebuild(const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns, const PackedStringArray &p_old_names, const String &p_reason, const String &p_blocked_reason = String());
	void _request_rebuild(const String &p_reason, const String &p_blocked_reason);
	Ref<SQLiteDatabase> _open_unchanged();
	void _run_plan(const SQLiteDatabaseDockSchema::TableChangePlan &p_plan);
	void _rebuild_confirmed();
	void _after_structure_change(const String &p_select);

	void _run_requested();
	void _run_script();
	void _ask_run();
	void _run_confirmed();
	void _history_id_pressed(int p_id);
	void _update_history_menu();
	void _query_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;
	static void _bind_methods();

public:
	static SQLiteDatabaseDock *get_singleton() { return singleton; }

	// The path of the database shown in the dock, empty when none is open.
	String get_current_path() const;
	// Shows a database file in the dock (added to the Databases list) and makes the dock visible.
	void edit_path(const String &p_path);
	// Pending row changes of the open databases, as paths, for the question before the editor quits.
	PackedStringArray get_unsaved_paths() const;
	// Writes the pending rows of every open database, one transaction per database. False when one failed.
	bool save_all();

	SQLiteDatabaseDock();
	~SQLiteDatabaseDock();
};
