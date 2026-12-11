/**************************************************************************/
/*  data_table_editor.h                                                   */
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

#include "core/io/csv_format.h"
#include "core/io/data_table_schema.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_file_table.h"
#include "editor/data/editor_data_file.h"
#include "editor/docks/editor_dock.h"
#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class FileDataModeSwitch;
class Button;
class ConfirmationDialog;
class DataTableContainer;
class DataTableEditor;
class DataTableView;
class EditorDataTableGrid;
class EditorFileDialog;
class EditorLocaleDialog;
class HFlowContainer;
class HSplitContainer;
class EditorDataSchemaPicker;
class LineEdit;
class MenuButton;
class OptionButton;
class PopupMenu;
class SpinBox;
class TabContainer;
class TextFile;
class Timer;
class Tree;
class TreeItem;

// What a module adds to the Data Tables dock for the files it handles (SQLite: the tabs SQL and Keys, the Database
// menu, one transaction for Save). The extension is the content of its first tab (its name is the tab title); in its
// constructor it adds itself and its other parts to the dock (get_tab_container(), get_toolbar()). Tabs and menus
// show only while file_changed() says so. Registered with DataTableEditor::register_extension(); the editor itself
// never includes a module.
class DataTableEditorExtension : public VBoxContainer {
	GDCLASS(DataTableEditorExtension, VBoxContainer);

public:
	typedef DataTableEditorExtension *(*CreateFunc)(DataTableEditor *p_dock);

	// True for the files this extension takes care of.
	virtual bool handles(const Ref<Resource> &p_resource) const { return false; }
	// The file or table shown changed (null: nothing is shown): show or hide the tabs and menus, update their content.
	virtual void file_changed(const Ref<Resource> &p_resource, const Ref<DataFileTable> &p_table) {}
	// Writes the pending edits of `p_tables` of the file in one transaction. On success the tables show the new file.
	virtual Error save(const Ref<Resource> &p_resource, const Vector<Ref<DataFileTable>> &p_tables, String &r_message) { return ERR_UNAVAILABLE; }
};

// The "Data Table" bottom dock (#420, #481): the tables of every data file, each shown through its DataFileTable
// in a DataTableContainer around an EditorDataTableGrid (search, status, add, remove, undo and redo as in every
// table). The side bar is a tree: each open file with its tables (the arrays of records of a JSON, YAML, TOML, INI
// or XML file, a CSV, a catalog, the tables and views of an SQLite database). Translation CSVs and localization
// catalogs have their extras (locale and note columns, plural forms as one cell, missing translations as gaps in
// the warning color, Add Locale). Each file has its own undo history (DataTableActions). Every edit lands in the
// format resource and in an open Script tab of the same file right away; Save writes the file. Modules add tabs,
// menus and their own Save through DataTableEditorExtension (SQLite).
class DataTableEditor : public EditorDock {
	GDCLASS(DataTableEditor, EditorDock);

public:
	// Larger files open as text only on double-click; "Open as Table" opens them anyway (#420).
	static constexpr int64_t AUTO_OPEN_SIZE = DataFileTable::AUTO_OPEN_SIZE;

private:
	// The built-in database the "save it first" toast was shown for; shown once per resource (#252).
	ObjectID sqlite_save_hint_shown;

	enum TableMenu {
		TABLE_NEW,
		TABLE_SAVE_AS,
		TABLE_SAVE_POT,
		TABLE_NEW_MATRIX,
		TABLE_USE_ROW_HEADER,
		TABLE_NO_ROW_HEADER,
	};

	// Also the context menu of the side bar.
	enum FileMenu {
		FILE_SAVE,
		FILE_OPEN_TEXT,
		FILE_SHOW_IN_FILESYSTEM,
		FILE_CLOSE,
		FILE_CLOSE_OTHERS,
		FILE_CLOSE_ALL,
	};

	// The context menu of a column title.
	enum ColumnMenu {
		COLUMN_ADD_LOCALE,
		COLUMN_ADD_NOTE,
		COLUMN_REMOVE_LOCALE,
	};

	struct OpenFile {
		Ref<Resource> resource; // As opened: a format resource, a catalog, a database, or a TextFile of a CSV.
		Ref<CSV> text_csv; // A TextFile: the CSV parsed from its text, the resource of the table.
		String synced_text; // The text of the TextFile that `text_csv` was parsed from or written to.
		bool translation = false; // A translation CSV or a catalog: missing translations are gaps.
		uint64_t modified_time = 0; // Of a catalog file, when loaded or saved by the table.
		int history_id = 0;
		Ref<DataFileTable> table; // The shown table of the file.
		HashMap<String, Ref<DataFileTable>> tables; // The tables opened so far (pending edits of a database stay).
		Vector<DataFileTable::Location> locations; // The tables of the file, as the side bar shows them.
		Ref<DataTableSchema> schema; // Type hints and checks of the cells (DataTableSchema lookup or picked).
		Ref<EditorDataFile> data_file; // A file above the document limit (#554): its DataFileTable without a resource (#555).
	};

	static inline DataTableEditor *singleton = nullptr;
	static inline Vector<DataTableEditorExtension::CreateFunc> extension_factories;

	LocalVector<OpenFile> open_files;
	Vector<DataTableEditorExtension *> extensions;
	int current = -1;
	Vector<Ref<Resource>> pending_close; // Files to close after the unsaved-changes dialog.
	bool update_queued = false;
	bool updating_side_bar = false;
	String counts; // Issues and missing translations of the last validation.
	String message; // The result of the last action, shown before the counts in the status line.
	int menu_column = -1; // The column of the open column menu.
	int export_format = TABLE_SAVE_AS;

	HSplitContainer *split = nullptr; // Files and tables | the rest.
	Tree *side_bar = nullptr;
	PopupMenu *side_bar_menu = nullptr;
	MenuButton *file_menu = nullptr;
	MenuButton *table_menu = nullptr;
	Button *save_button = nullptr;
	Button *add_locale_button = nullptr;
	TabContainer *tabs = nullptr;
	DataTableContainer *container = nullptr;
	EditorDataTableGrid *grid = nullptr;
	EditorDataSchemaPicker *schema_picker = nullptr;
	PopupMenu *catalog_column_menu = nullptr;
	EditorLocaleDialog *locale_dialog = nullptr;
	Timer *validate_timer = nullptr;
	ConfirmationDialog *column_dialog = nullptr;
	LineEdit *column_name_edit = nullptr;
	ConfirmationDialog *matrix_dialog = nullptr;
	LineEdit *matrix_key_edit = nullptr;
	OptionButton *matrix_key_type = nullptr;
	OptionButton *matrix_value_type = nullptr;
	LineEdit *matrix_row_keys = nullptr;
	LineEdit *matrix_column_keys = nullptr;
	SpinBox *matrix_rows = nullptr;
	SpinBox *matrix_columns = nullptr;
	ConfirmationDialog *close_dialog = nullptr;
	EditorFileDialog *export_dialog = nullptr;
	EditorFileDialog *pot_dialog = nullptr; // "Save POT..." of a TextLocalizationCatalog.

	static String _get_error(const Resource *p_resource);
	static Ref<Resource> _get_data(const OpenFile &p_file) { return p_file.text_csv.is_valid() ? Ref<Resource>(p_file.text_csv) : p_file.resource; }
	static String _get_table_id(const DataFileTable::Location &p_location) { return String(p_location.kind) + ":" + String(p_location.key); }

	OpenFile *_get_current_file();
	Ref<DataFileTable> _get_table() const;
	// The view of the current file when it is above the memory budget (#557): its edits are DataTableActions.view_*().
	Ref<DataTableView> _get_view() const;
	Ref<LocalizationCatalog> _get_catalog() const;
	DataTableEditorExtension *_get_extension(const Ref<Resource> &p_resource) const;
	void _set_message(const String &p_message);
	void _show_error(Error p_error, const String &p_reason = String());
	void _sync_from_text_file();
	bool _is_unsaved(const OpenFile &p_file) const;
	bool _has_pending(const OpenFile &p_file) const;
	bool _can_edit();
	// The column of the cursor becomes the key column (row header), or none: one undo action.
	void _set_row_header(bool p_use, int p_column = -1);
	void _open_table(OpenFile &p_file, const DataFileTable::Location &p_location);

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cell_activated(int p_row, int p_column);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _row_add_requested(int p_row);
	void _row_drop_requested(int p_row, int p_column, const Variant &p_value);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button);
	void _column_menu_id_pressed(int p_id);
	void _column_edit_requested(int p_column, int p_action, const Variant &p_value);
	void _column_dialog_confirmed();
	void _matrix_dialog_confirmed();
	void _popup_export_dialog(int p_id);
	void _save_pot(const String &p_path);
	void _add_catalog_locale(const String &p_locale);
	void _add_catalog_note(const String &p_name);
	void _filesystem_changed();
	void _undo_requested() { _undo_redo(false); }
	void _redo_requested() { _undo_redo(true); }
	void _undo_redo(bool p_redo);
	void _save();
	Error _save_file(OpenFile &p_file);
	void _export(const String &p_path);
	void _open_text();
	void _close_file(int p_index);
	void _request_close(const Vector<int> &p_indices);
	void _close_pending(bool p_save);
	void _close_dialog_action(const StringName &p_action);

	void _update_side_bar();
	void _update_status();
	FileDataModeSwitch *mode_switch = nullptr; // At the left of the toolbar (#871).
	void _resource_changed();
	bool _open_large_file(const String &p_path);
	void _load_finished(Error p_error, const String &p_path);
	void _large_file_saved(Error p_error, int p_history_id, const String &p_path);
	void _queue_update();
	void _restore_focus(ObjectID p_focus_owner);
	void _update();
	void _validate();
	void _table_menu_id_pressed(int p_id);
	void _file_menu_id_pressed(int p_id);
	void _side_bar_selected();
	void _side_bar_menu_requested(const Vector2 &p_position, int p_mouse_button);
	void _side_bar_button_clicked(TreeItem *p_item, int p_column, int p_id, int p_mouse_button);
	void _resource_saved(Object *p_resource);
	void _schema_changed(const Ref<Resource> &p_schema);
	void _grid_gui_input(const Ref<InputEvent> &p_event);
	void _file_moved(const String &p_old_file, const String &p_new_file);
	void _file_removed(const String &p_file);
	void _folder_removed(const String &p_folder);

protected:
	void _notification(int p_what);

public:
	virtual void save_layout_to_config(Ref<ConfigFile> &p_layout, const String &p_section) const override;
	virtual void load_layout_from_config(const Ref<ConfigFile> &p_layout, const String &p_section) override;

	static DataTableEditor *get_singleton() { return singleton; }
	// A module adds its extension to every dock created afterwards (before the editor plugins are created).
	static void register_extension(DataTableEditorExtension::CreateFunc p_create) { extension_factories.push_back(p_create); }
	static void unregister_extension(DataTableEditorExtension::CreateFunc p_create) { extension_factories.erase(p_create); }
	static int get_extension_count() { return extension_factories.size(); }
	// A CSV imported as translation, or whose header columns after the first are all locales, notes (`_`) or
	// `?context`/`?plural` with at least one known language: validated as translations, missing ones are gaps.
	static bool is_translation_csv(const CSV *p_csv);
	// "Open as Table": any file with a table of DataFileTable::find_tables(), catalogs, INI files, databases
	// and CSVs opened as TextFile included.
	static bool can_edit(const Object *p_object);
	// Opened with the file on double-click: DataFileTable::can_open_automatically() and CSVs opened as TextFile.
	static bool can_open_automatically(const Object *p_object);

	// Opens the resource in the side bar (or selects it there) and shows it. With `p_document_key` (a path of the
	// data tree, see DataTreeAdapter::join_path(); empty for the top level) it shows that container as a table, also
	// when the file has no table-shaped data (the Data Tree's "Open as Table").
	void edit(const Ref<Resource> &p_resource, const Variant &p_document_key = Variant());
	// The one entry of the editor for data files above filesystem/data_tables/document_limit_mb (#554): opens a large
	// table file in the dock, loading in the background, and returns true; false for any other file or on an error (the
	// caller opens it as before).
	static bool open_large(const String &p_path, bool p_toast = false);

	// For the extensions of modules.
	HFlowContainer *get_toolbar() const;
	TabContainer *get_tab_container() const { return tabs; }
	DataTableContainer *get_container() const { return container; }
	Ref<Resource> get_current_resource() const;
	Ref<DataFileTable> get_current_table() const { return _get_table(); }
	int get_current_history_id() const;
	// Every table of the current file that was opened so far (with its pending edits).
	Vector<Ref<DataFileTable>> get_opened_tables() const;
	void set_status_message(const String &p_message) { _set_message(p_message); }
	// After a change of the file's structure outside the tables (a database schema): drops the history and the
	// tables without pending edits, and shows the table with this key (null: the shown one, if it is still there).
	void reload_current_file(const Variant &p_key = Variant());
	// Open files with pending edits that Save writes (a database), by path.
	PackedStringArray get_unsaved_paths() const;
	// Saves every open file with pending edits; false when one failed.
	bool save_all();

	DataTableEditor();
	~DataTableEditor();
};

// "Open as Text", "Open as Table" and "Open as Tree" in the context menu of a data file in the
// FileSystem dock (#420, #456).
class EditorContextMenuPluginDataTable : public EditorContextMenuPlugin {
	GDCLASS(EditorContextMenuPluginDataTable, EditorContextMenuPlugin);

	void _open_text(const Dictionary &p_data);
	void _open_data_table(const Dictionary &p_data);
	void _open_data_tree(const Dictionary &p_data);

public:
	// True if the first line of the CSV at p_path is the header Path,Key,Value (a data tree, #729).
	static bool has_path_header(const String &p_path);

	using EditorContextMenuPlugin::get_options;
	virtual void get_options(const OptionsData &p_data) override;
};

class DataTableEditorPlugin : public EditorPlugin {
	GDCLASS(DataTableEditorPlugin, EditorPlugin);

	DataTableEditor *data_table_editor = nullptr;
	Ref<EditorContextMenuPluginDataTable> context_menu_plugin;

public:
	virtual String get_plugin_name() const override { return "DataTable"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	DataTableEditorPlugin();
};
