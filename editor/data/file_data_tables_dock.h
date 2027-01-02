/**************************************************************************/
/*  file_data_tables_dock.h                                               */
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

#include "core/io/data_layout.h"
#include "core/io/data_operation.h"
#include "core/io/data_result.h"
#include "core/io/text_file.h"
#include "core/templates/hash_map.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/file_data_table.h"
#include "editor/docks/editor_dock.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class ConfirmationDialog;
class EditorFileDialog;
class EditorLocaleDialog;
class FileDataModeSwitch;
class FileDataNameList;
class HBoxContainer;
class Label;
class LineEdit;
class LocalizationCatalog;
class MenuButton;
class PanelContainer;
class PopupMenu;
class ProgressBar;
class TextureRect;
class Timer;
class Tree;
class VBoxContainer;
class VSeparator;

// The grid of the Tables dock (mock-ups `tables-dock-*.png`): the declared type small after the column name, a nested cell
// as `{…}` or `[3]` in italics, numbers in the number color.
class FileDataTablesGrid : public EditorDataTableGrid {
	GDCLASS(FileDataTablesGrid, EditorDataTableGrid);

	PackedStringArray suffixes;
	Ref<DataTableView> view; // A file in pages: its changed cells, new rows and new columns have a color.

	bool _is_new_row(int p_row) const;

protected:
	virtual String _get_column_title_suffix(int p_column) const override;
	virtual Ref<Texture2D> _get_column_type_icon(int p_column) const override;
	virtual String _get_cell_text(int p_row, int p_column) const override;
	virtual bool _is_cell_italic(int p_row, int p_column) const override;
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual Color _get_cell_font_color(int p_row, int p_column) const override;
	virtual Color _get_title_background_color(int p_column) const override;
	virtual Color _get_row_number_background_color(int p_row) const override;
	virtual PackedInt32Array _get_column_types(int p_column) const override;
	virtual bool _is_retype_checked_by_owner() const override { return view.is_valid(); }

public:
	void set_view(const Ref<DataTableView> &p_view);
	// The text after each column name (`int`, `String`, `path`).
	void set_title_suffixes(const PackedStringArray &p_suffixes);
	// The text a cell shows (`{…}` and `[3]` for nested values).
	String get_shown_text(int p_row, int p_column) const { return _get_cell_text(p_row, p_column); }
};

// The Tables dock (#873, mock-ups `tables-dock-view.png` and `tables-dock-edit.png`): the data files I opened and their
// tables on the left; the toolbar and the table on the right. It is built on the EditorDataDocument of the file: View Mode
// shows the text read-only (sort, filter, search and copy still work), Edit Mode edits through the DataOperation steps of the dock on the
// history of the document, so the Script tab follows every change and Ctrl+Z reaches both. Opens by selecting a file.
//
// A table is a list of records (FileDataTable::find()); columns are the variables of all records in order of first
// appearance. A DataLayout types the columns: a cell that does not fit is red with the reason as tooltip. Every format,
// YAML too (#810), is a JSON or a TextFile with a format (EditorDataDocument::is_data_file()): the dock reads and writes the file itself. A binary layout file (`.bin`) has no
// text: it is always edited here, through its BinaryLayout, and Save writes its records.
//
// A resource that is a table (EditorDataDocument::is_table_resource()) opens too, with both modes. A localization catalog has
// one row per key (and per further plural form) and one column per locale and translator note: missing translations are gaps in
// the warning color, counted per locale; `+ Locale...` and the right-click menu of the titles edit its columns, the right-click
// menu of the Tables list saves a POT. A translation CSV stays a CSV with its missing translations marked.
class FileDataTablesDock : public EditorDock {
	GDCLASS(FileDataTablesDock, EditorDock);

public:
	// The buttons of the toolbar, for get_tool_button().
	enum Tool {
		TOOL_ADD_ROW,
		TOOL_DUPLICATE_ROWS,
		TOOL_DELETE_ROWS,
		TOOL_MOVE_ROWS_UP,
		TOOL_MOVE_ROWS_DOWN,
		TOOL_ADD_COLUMN,
		TOOL_MOVE_COLUMN_LEFT,
		TOOL_MOVE_COLUMN_RIGHT,
		TOOL_APPLY_SORT_ORDER,
		TOOL_UNDO,
		TOOL_REDO,
	};

private:
	enum RowMenu {
		ROW_MENU_ADD,
		ROW_MENU_DUPLICATE,
		ROW_MENU_DELETE,
		ROW_MENU_MOVE_UP,
		ROW_MENU_MOVE_DOWN,
		ROW_MENU_REMOVE_VALUE,
	};

	enum FileMenu {
		FILE_MENU_SHOW_IN_FILESYSTEM,
		FILE_MENU_COPY_PATH,
		FILE_MENU_CLOSE,
	};

	enum TableMenu {
		TABLE_MENU_CREATE_LAYOUT,
		TABLE_MENU_COPY_NAME,
		TABLE_MENU_SAVE_POT,
	};

	enum CatalogColumnMenu {
		CATALOG_COLUMN_ADD_LOCALE,
		CATALOG_COLUMN_ADD_NOTE,
		CATALOG_COLUMN_REMOVE,
	};

	// Behind the items of the column menu of the grid (a Parquet file).
	enum PagedColumnMenu {
		PAGED_COLUMN_MOVE_LEFT = 1000,
		PAGED_COLUMN_MOVE_RIGHT,
	};

	enum LayoutMenu {
		LAYOUT_MENU_NONE,
		LAYOUT_MENU_LOAD,
		LAYOUT_MENU_CREATE,
	};

	// What Save would write into a Parquet file (#2230).
	struct PagedChanges {
		int cells = 0; // Cells of rows that are in the file.
		int rows_added = 0;
		int rows_deleted = 0;
		int columns_added = 0;
		int columns_deleted = 0;
		int columns_changed = 0; // Another name, type or place.
		bool is_empty() const { return cells + rows_added + rows_deleted + columns_added + columns_deleted + columns_changed == 0; }
	};

	struct OpenFile {
		Ref<Resource> file; // What the Script tab edits (a JSON or a TextFile), or a table resource.
		Ref<EditorDataDocument> document;
		// A binary layout file (BinaryRecordFile of the binary_layout module, #873 T7) instead of `file`: no text, no document,
		// no modes; its records are edited here and written by Save.
		Ref<Resource> binary;
		Array binary_saved; // The records as the file holds them (read or saved last): the table differs from them while it is modified.
		String binary_error; // Why the layout does not read the file; empty: read, or no layout.
		String listed_path; // The FileSystem dock takes the path of a deleted resource before it says so.
		bool binary_read = false;
		uint64_t binary_time = 0; // Modified time and size of the file when it was read or saved.
		int64_t binary_size = -1;
		int history_id = 0;
		Vector<FileDataTable::Location> locations;
		HashMap<String, Ref<FileDataTable>> tables;
		String table_id; // The shown table.
		Ref<DataLayout> layout;
		String layout_path;
		bool layout_dirty = false; // Change Type changed a column of the layout: it is saved with this file (#810).
		bool imported_translation = false; // A CSV whose import settings make it a translation.
		// A Parquet file (ParquetTableFile of the parquet module, #2229) or a CSV or JSON file above its limit (a plain Resource with
		// its path, #919) instead of `file`: no text, no document. A DataTableView reads it page by page, sorts and filters the
		// whole file; the dock keeps the mode.
		Ref<Resource> paged;
		Ref<DataTableView> view; // Null: the file is broken, `paged_error` says why.
		String paged_error;
		String view_only; // Why the file can only be looked at; empty: Edit Mode is possible.
		bool paged_edit = false;
		String paged_alert; // Why the last edit or Save of a Parquet file did nothing (red bar), until the next one.
		// A sort or filter asked for while the rows are counted: applied as soon as they are.
		bool sort_waits = false;
		int waiting_sort_column = -1;
		DataTable::SortOrder waiting_sort_order = DataTable::SORT_ORDER_ASCENDING;
		bool filter_waits = false;
		String waiting_filter;
		bool job_saves = false; // What the running job of its table does: Save, or counting for a new column type.
		int retype_column = -1;
		Variant::Type retype_type = Variant::NIL;
		bool too_large = false; // FileDataTable::is_too_large(): listed with a notice, never read into a table.
	};

	static inline FileDataTablesDock *singleton = nullptr;

	LocalVector<OpenFile> open_files;
	int current = -1;
	PackedStringArray oversize_paths; // Files above the document limit: listed and marked, never read.
	String elsewhere_path; // The file the Tree dock took last (bug 23), while no file of the list is shown.
	String message;
	bool update_queued = false;
	bool update_hidden = false; // Something changed while another dock was shown: _update() runs when this one is.
	bool updating = false;
	String file_filter;
	String table_filter;
	bool layout_saving = false; // The layout dialog saves a new layout (else it loads one).
	int issue_count = 0; // Cells that do not fit the layout; problems of a translation table.
	String translation_text; // The counts of a translation table for the status line; empty for other tables.
	int menu_column = -1; // Of `catalog_column_menu`.
	bool adding_note = false; // `column_dialog` asks for a translator note column.
	ObjectID shown_document;
	ObjectID shown_view; // The view the filter field belongs to.
	HashMap<String, Ref<Texture2D>> kind_icons; // Per file kind, until the theme changes.

	// Left.
	PanelContainer *left_panel = nullptr;
	PanelContainer *files_head = nullptr;
	PanelContainer *tables_head = nullptr;
	Label *files_head_label = nullptr;
	Label *tables_head_label = nullptr;
	LineEdit *files_filter_edit = nullptr;
	LineEdit *tables_filter_edit = nullptr;
	FileDataNameList *files_tree = nullptr;
	FileDataNameList *tables_tree = nullptr;
	Label *files_empty_label = nullptr;
	PopupMenu *file_menu = nullptr;
	PopupMenu *table_menu = nullptr;

	// Right.
	PanelContainer *right_panel = nullptr;
	PanelContainer *toolbar_bar = nullptr;
	PanelContainer *notice_bar = nullptr;
	PanelContainer *status_bar = nullptr;
	Label *notice_label = nullptr;
	PanelContainer *alert_bar = nullptr; // Why a Parquet file is view only (amber) or broken (red).
	TextureRect *alert_icon = nullptr;
	Label *alert_label = nullptr;
	// The page bar of a file that is read in pages: first, back, page number, next, last, the rows of the file.
	PanelContainer *page_panel = nullptr;
	Button *page_first_button = nullptr;
	Button *page_previous_button = nullptr;
	LineEdit *page_edit = nullptr;
	Label *page_count_label = nullptr;
	Button *page_next_button = nullptr;
	Button *page_last_button = nullptr;
	Label *page_rows_label = nullptr;
	Label *page_size_label = nullptr;
	Label *no_rows_label = nullptr; // Below the titles of a table without records.
	PanelContainer *progress_panel = nullptr; // In place of the status line while a Parquet file is written or counted.
	Label *progress_label = nullptr;
	ProgressBar *progress_bar = nullptr;
	ConfirmationDialog *retype_dialog = nullptr;
	uint64_t first_job_usec = 100000; // How long the first step of a Save runs: a small file is written at once.
	Timer *filter_timer = nullptr; // Filtering a whole file waits until the typing pauses.
	Label *status_label = nullptr;
	Label *status_issues_label = nullptr;
	FileDataModeSwitch *mode_switch = nullptr;
	Button *add_row_button = nullptr;
	Button *duplicate_button = nullptr;
	Button *delete_button = nullptr;
	Button *row_up_button = nullptr;
	Button *row_down_button = nullptr;
	Button *add_column_button = nullptr;
	Button *column_left_button = nullptr;
	Button *column_right_button = nullptr;
	Button *apply_sort_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	MenuButton *layout_button = nullptr;
	LineEdit *rows_filter_edit = nullptr;
	Vector<VSeparator *> separators; // After the mode switch, the rows, the columns, the sort order, undo and redo.
	FileDataTablesGrid *grid = nullptr;
	VBoxContainer *empty_box = nullptr;
	Label *empty_label = nullptr;
	Label *empty_hint_label = nullptr;
	Button *first_column_button = nullptr;
	PopupMenu *row_menu = nullptr;
	int row_menu_column = -1; // The column of the cell it was opened on.
	ConfirmationDialog *column_dialog = nullptr;
	ConfirmationDialog *comment_dialog = nullptr;
	LineEdit *column_name_edit = nullptr;
	EditorFileDialog *layout_dialog = nullptr;
	PopupMenu *catalog_column_menu = nullptr;
	EditorLocaleDialog *locale_dialog = nullptr; // Made when it is first used.
	EditorFileDialog *pot_dialog = nullptr;

	static String _get_path(const OpenFile &p_file);
	static String _get_listed_path(const OpenFile &p_file); // Also after the resource lost its path.
	static Ref<Resource> _get_resource(const OpenFile &p_file);
	bool _has_step(const OpenFile *p_file, bool p_redo) const;
	void _reload_binary(OpenFile &p_file);
	static void _stamp_binary(OpenFile &p_file);
	bool _is_binary_modified(const OpenFile &p_file) const;
	// True when the file changed on disk since its records were read or saved (Serialize As wrote it again).
	static bool _is_binary_changed_on_disk(const OpenFile &p_file);
	// Writes the records of the shown table with the layout of the file; the reason when it does not, else empty.
	String _save_binary(OpenFile &p_file);
	void _open_paged(OpenFile &p_file);
	void _open_paged_text(const String &p_path);
	static bool _is_paged_text(const OpenFile &p_file);
	// Whether a CSV or JSON file is shown in pages: above its limit, JSON with a list at the top.
	static bool _is_paged_text_path(const String &p_path);
	void _apply_waiting(OpenFile &p_file);
	void _release_paged(OpenFile &p_file);
	Ref<DataTableView> _get_view() const;
	void _view_state_changed(int p_state);
	void _paged_mode_changed(bool p_edit);
	// True if the shown file is another one on disk now: no page of it can be read. The update opens it again or says so.
	bool _is_page_outdated();
	void _go_to_page(int p_page);
	void _page_step(int p_direction);
	void _page_last();
	void _page_submitted(const String &p_text);
	void _page_input(const Ref<InputEvent> &p_event);
	void _filter_whole_file();
	void _filter_submitted(const String &p_text);
	void _sort_changed();
	void _build_page_bar(VBoxContainer *p_right);
	void _build_progress_row(VBoxContainer *p_right);
	void _update_progress();
	static String _describe_changes(const PagedChanges &p_changes);
	static PagedChanges _count_changes(const Ref<DataTableView> &p_view);
	static int _get_paged_row_count(const Ref<DataTableView> &p_view); // With the added and without the deleted rows.
	static bool _is_paged_modified(const OpenFile &p_file) { return p_file.view.is_valid() && !_count_changes(p_file.view).is_empty(); }
	static Ref<FileDataTable> _get_paged_table(const OpenFile &p_file); // Null for another file.
	static bool _is_job_running(const OpenFile &p_file);
	// The edits of a Parquet file: one step each in the history of its file, undone through the changes of its view.
	bool _edit_paged_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name);
	void _insert_paged_rows(const PackedInt32Array &p_view_rows, const Array &p_records, const String &p_name);
	void _remove_paged_rows(const PackedInt32Array &p_rows);
	// Records a change of the columns that the shown table has taken already; shows the reason when it refused it.
	void _record_paged_columns(const String &p_name, const Array &p_before, Error p_error);
	void _paged_column_edit(int p_column, int p_action, const Variant &p_value);
	void _move_paged_column(int p_column, int p_direction);
	void _paged_column_menu_id_pressed(int p_id);
	void _retype_paged_column();
	void _save_paged(OpenFile &p_file);
	void _print_save_error(const OpenFile &p_file, const String &p_message, bool p_always = false) const;
	void _paged_job_done(OpenFile &p_file, bool p_always_report = false);
	void _cancel_paged_job();
	void _view_progressed(float p_progress);
	void _update_page_bar();
	void _update_alert();
	OpenFile *_get_file();
	const OpenFile *_get_file() const;
	Ref<FileDataTable> _get_table() const;
	// The shown catalog, null for another file.
	Ref<LocalizationCatalog> _get_catalog() const;
	static String _get_title(const OpenFile &p_file);
	// Shows a path that is no open file: the notice, and an entry in the list for a file above the document limit.
	void _show_elsewhere(const String &p_path);
	// The row behind the plural forms of the key above `p_row` of a catalog; other tables: `p_row`.
	int _get_row_after_forms(int p_row) const;
	void _validate_translation();
	void _popup_locale_dialog();
	void _popup_note_dialog();
	void _column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button);
	void _catalog_column_menu_id_pressed(int p_id);
	void _scene_saved(const String &p_path);
	bool _is_edit_mode() const;
	bool _can_edit(const Callable &p_replay = Callable()); // p_replay: the edit, run again after "Edit Anyway".
	Callable comment_replay;
	void _comment_loss_accepted();
	void _set_message(const String &p_message);

	void _build_left(VBoxContainer *p_left);
	void _build_right(VBoxContainer *p_right);
	void _apply_style();
	void _queue_update();
	void _update();
	void _update_files();
	void _update_tables();
	void _update_grid();
	void _update_toolbar();
	void _update_status();
	void _show_empty(const String &p_text, const String &p_hint, bool p_first_column);
	void _validate();
	Ref<Texture2D> _get_kind_icon(const String &p_kind);

	void _open_table(OpenFile &p_file, const FileDataTable::Location &p_location, const Ref<FileDataTable> &p_prepared = Ref<FileDataTable>());
	void _close_file(int p_index);
	void _resource_changed();
	void _document_changed(int p_mode);
	// The file was read from disk again: its tables are found and built again (the old ones may be gone).
	void _document_reloaded(const Ref<EditorDataDocument> &p_document);
	// The file was saved: a layout that Change Type changed for it is saved too.
	void _document_saved(const Ref<EditorDataDocument> &p_document);
	void _files_selected();
	void _tables_selected();
	void _files_menu_requested(const Vector2 &p_position, int p_mouse_button);
	void _tables_menu_requested(const Vector2 &p_position, int p_mouse_button);
	void _file_menu_id_pressed(int p_id);
	void _table_menu_id_pressed(int p_id);
	void _files_filter_changed(const String &p_text);
	void _tables_filter_changed(const String &p_text);
	void _rows_filter_changed(const String &p_text);

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cell_activated(int p_row, int p_column);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message);
	void _cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_mouse_button);
	void _row_add_requested(int p_row);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _column_edit_requested(int p_column, int p_action, const Variant &p_value);
	void _add_row();
	void _duplicate_rows();
	void _delete_rows();
	void _move_rows(int p_direction);
	void _add_column_requested();
	void _add_column_confirmed();
	void _add_first_column();
	void _insert_column(const StringName &p_name, Variant::Type p_type, int p_at);
	void _move_column(int p_direction);
	void _apply_sort_order();
	void _row_menu_id_pressed(int p_id);
	// The cells of a column in the selected rows that have a value to take away.
	PackedInt32Array _get_rows_with_value(int p_column) const;
	void _remove_values(int p_column);
	void _undo();
	void _redo();
	void _selection_changed();

	void _layout_menu_id_pressed(int p_id);
	void _layout_file_selected(const String &p_path);
	void _set_layout(OpenFile &p_file, const Ref<DataLayout> &p_layout, const String &p_path);
	// The do and undo part of Change Type for the layout column (one action with the cells, #810 decision of 2026-12-15):
	// every open file with the layout reads the new type, the file `p_path` saves the layout with its next save.
	void _set_layout_column_type(const Ref<DataLayout> &p_layout, const String &p_column, int p_type, const String &p_path);
	void _create_layout_requested();

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;
	static void _bind_methods();

public:
	static FileDataTablesDock *get_singleton() { return singleton; }

	// The file is a data text file with a document and a table: CSV always (an empty or broken one shows why), the other formats
	// when they hold a list of records.
	static bool can_show(const Object *p_object);
	// The file opens here when it is selected (the plugin's handles()): a data file with a table. A file without one opens
	// in the Tree dock (exactly one of the two takes a file); one the Tree dock does not take opens here and says why.
	static bool can_open_automatically(const Object *p_object);
	// Why the dock shows no table for a file: empty, an error with its line (r_hint names the error), an empty CSV
	// (r_first_column: the dock offers its first column) or no list of records.
	static String get_no_table_reason(const Ref<Resource> &p_file, String &r_hint, bool &r_first_column);
	// True when the value converts to the type without losing it (a cell "3" fits int, "five" does not).
	static bool fits_type(const Variant &p_value, Variant::Type p_type);
	// The text after a column name: the type, `path` for a file path.
	static String get_type_suffix(Variant::Type p_type, DataLayoutColumn::ColumnKind p_kind);
	// A layout with one column per column of the table (name and type).
	static Ref<DataLayout> layout_from_table(const Ref<DataTable> &p_table);
	// The cells that do not fit the layout, one issue each with the reason; null without a layout.
	static Vector<FileDataTable::CellIssue> find_misfits(const Ref<DataTable> &p_table, const Ref<DataLayout> &p_layout);

	// The edits of the dock (#481), static so the tests can call them without a dock. Each one applies a DataOperation (#555) to
	// the table and records one action in the history of its file: do applies it, undo reverts it. False (nothing recorded)
	// when the operation does not apply (the reason shows in a toast), when the source refuses it or, with `p_ask`, when it
	// keeps more than filesystem/data_tables/undo_confirm_mb for undo: then a dialog asks and OK applies it. Without an editor
	// (unit tests) nothing asks. `p_do_also` runs before the operation and `p_undo_also` after a refused one; both join the same
	// action (a DataLayout column that follows Change Type, #810).
	static bool edit_apply(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, bool p_ask = false, const Callable &p_do_also = Callable(), const Callable &p_undo_also = Callable());
	// A value of Variant() is written as null where the file can hold it (FileDataTable::keeps_null()), else it erases the cell. Only cells whose value or type changes are set; false (nothing recorded)
	// when there are none. An edit of the cell of the newest step merges into that step (UndoRedo MERGE_ENDS).
	static bool edit_set_cells(int p_history_id, const Ref<FileDataTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name = String());
	// Erases the cells, one undo step: their names leave the rows of the file. False when all of them are absent already.
	static bool edit_remove_values(int p_history_id, const Ref<FileDataTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns);
	// Inserts a row before `p_row` (empty, or with `p_values` by column name); returns the row added.
	static int edit_insert_row(int p_history_id, const Ref<FileDataTable> &p_table, int p_row, const Dictionary &p_values = Dictionary());
	static void edit_remove_rows(int p_history_id, const Ref<FileDataTable> &p_table, const PackedInt32Array &p_rows);
	static void edit_add_column(int p_history_id, const Ref<FileDataTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at);
	static void edit_remove_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column);
	static void edit_rename_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column, const StringName &p_name);
	static void edit_retype_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column, Variant::Type p_type, const Callable &p_do_also = Callable(), const Callable &p_undo_also = Callable());

	// A CSV whose header holds translations: every column after the first is a locale, a note (`_`) or `?context` / `?plural`.
	// One other column ("hp") makes it a data CSV, also when another column looks like a locale ("id").
	static bool is_translation_csv(const Ref<FileDataTable> &p_table);
	// The edits of the columns of the shown catalog, one undo step each. False, with the reason in the status line, when the
	// locale or note is there already or the name is reserved.
	bool add_locale(const String &p_locale);
	bool add_note_column(const String &p_name); // The `_` is optional.
	bool remove_catalog_column(int p_column); // A locale or a note column.
	// Writes the gettext template of the shown text catalog.
	Error save_pot(const String &p_path);

	// Shows a data file in the dock (added to the Files list) and selects its first table.
	void edit(const Ref<Resource> &p_file);
	// A binary layout file (`.bin`, #810): its records once a BinaryLayout is assigned, else its size.
	static bool is_binary_file(const Object *p_object);
	void edit_binary(const Ref<Resource> &p_file);
	// A Parquet file (#2229): its table in pages of 1000 rows, at any size.
	static bool is_paged_file(const Object *p_object);
	void edit_paged(const Ref<Resource> &p_file);
	// Writes the binary files with edits (Ctrl+S, Save All); a file that cannot be written keeps its edits and says why.
	void save_binary_files();
	// Save All (#871 U10): every data file open in a dock, also those above. Nothing while the editor quits without saving.
	static void save_all();
	PackedStringArray get_unsaved_binary_paths() const;
	// Signals of the FileSystem dock. A moved file comes here before or after its resource gets the new path.
	void resource_removed(const Ref<Resource> &p_resource); // Comes first, while the resource still has its path.
	void file_removed(const String &p_file);
	void folder_removed(const String &p_folder);
	void file_moved(const String &p_old_file, const String &p_new_file);
	int get_open_file_count() const { return open_files.size(); }
	// The Tree dock took `p_resource` (bug 23 of the playtest): the dock no longer shows the previous file. A file of the
	// Files list is selected; any other shows the empty state that names it, until a file of the list is selected.
	void show_opened_elsewhere(const Ref<Resource> &p_resource);
	// Takes a DataLayout file for the shown file (Load DataLayout...). Refused with a message, the table unchanged, when
	// the file is no DataLayout or none of its columns is a column of the table. A binary file takes a BinaryLayout instead,
	// refused while it has unsaved edits.
	void load_layout(const String &p_path);
	Ref<DataLayout> get_layout() const;
	// EditorNode `resource_saved`: a save from the Script tab. A layout that Change Type changed for this file is saved too.
	void resource_saved(Object *p_resource);

	// What the dock shows, for tests and tools: the toolbar, the grid, the shown table, the status line and the text
	// shown instead of a table (empty while a table is shown).
	Button *get_tool_button(Tool p_tool) const;
	FileDataTablesGrid *get_grid() const { return grid; }
	Ref<FileDataTable> get_shown_table() const { return _get_table(); }
	String get_status_text() const;
	String get_empty_text() const;
	String get_alert_text() const; // The bar of a view only or broken Parquet file; empty while hidden.
	String get_page_text() const; // The page bar as `Page 1 of 100 | 100,000 rows`; empty while hidden.
	String get_no_rows_text() const;
	String get_progress_text() const; // What the shown file is busy with; empty while hidden.
	// Goes on with the writing and counting of Parquet files; true when none is left. Runs every frame.
	bool work_jobs(uint64_t p_usec);
	// Ends every Save that runs: before the game starts and before the editor closes.
	void finish_saves();
	// For tests: 0 leaves a Save running.
	void set_first_job_usec(uint64_t p_usec) { first_job_usec = p_usec; }
	String get_files_empty_text() const; // The text of the Files list while it lists no file.

	FileDataTablesDock();
	~FileDataTablesDock();
};

// Opens the dock when a data file with a table or a resource that is a table (a localization catalog) is selected.
class FileDataTablesDockPlugin : public EditorPlugin {
	GDCLASS(FileDataTablesDockPlugin, EditorPlugin);

	FileDataTablesDock *dock = nullptr;

public:
	virtual String get_plugin_name() const override { return "FileDataTables"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;
	virtual String get_unsaved_status(const String &p_for_scene) const override;
	virtual void save_external_data() override;
	virtual bool build() override;

	FileDataTablesDockPlugin();
};
