/**************************************************************************/
/*  data_tables_editor.h                                                  */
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
#include "editor/data/editor_data_table.h"
#include "editor/docks/editor_dock.h"
#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class ConfirmationDialog;
class EditorDataTableGrid;
class EditorFileDialog;
class EditorLocaleDialog;
class EditorResourcePicker;
class ItemList;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class PopupMenu;
class TextFile;
class Timer;

// The "Data Tables" bottom dock (#420, #481): every table of a file, each shown through its EditorDataTable source
// in an EditorDataTableGrid. Data CSVs and the tables of JSON, YAML, TOML, INI and XML files; translation CSVs and
// localization catalogs with their extras (locale and note columns, plural forms as one cell, missing translations
// as gaps in the warning color, Add Locale). SQLite opens in the Database dock, structures in the Data Tree. A side
// bar lists the open files; each file has its own undo history (DataTableActions). Every edit lands in the format
// resource and in an open Script tab of the same file right away; Save writes the file.
class DataTablesEditor : public EditorDock {
	GDCLASS(DataTablesEditor, EditorDock);

public:
	// Larger files open as text only on double-click; "Open in Data Tables Dock" opens them anyway (#420).
	static constexpr int64_t AUTO_OPEN_SIZE = EditorDataTable::AUTO_OPEN_SIZE;

private:
	enum TableMenu {
		TABLE_EXPORT_CSV,
		TABLE_EXPORT_JSON,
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
		COLUMN_INSERT_LEFT,
		COLUMN_INSERT_RIGHT,
		COLUMN_RENAME,
		COLUMN_REMOVE,
		COLUMN_ADD_LOCALE,
		COLUMN_ADD_NOTE,
		COLUMN_REMOVE_LOCALE,
		COLUMN_TYPE_FIRST = 100, // + Variant::Type.
	};

	struct OpenFile {
		Ref<Resource> resource; // As opened: a format resource, a catalog, or a TextFile of a CSV.
		Ref<CSV> text_csv; // A TextFile: the CSV parsed from its text, the resource of the table.
		String synced_text; // The text of the TextFile that `text_csv` was parsed from or written to.
		bool translation = false; // A translation CSV or a catalog: missing translations are gaps.
		uint64_t modified_time = 0; // Of a catalog file, when loaded or saved by the table.
		int history_id = 0;
		Ref<EditorDataTable> table; // The shown table of the file.
		Ref<DataTableSchema> schema; // Type hints and checks of the cells (DataTableSchema lookup or picked).
	};

	static inline DataTablesEditor *singleton = nullptr;

	LocalVector<OpenFile> open_files;
	int current = -1;
	Vector<EditorDataTable::Location> picker_locations; // The tables of the current file in the table picker.
	Vector<Ref<Resource>> pending_close; // Files to close after the unsaved-changes dialog.
	bool update_queued = false;
	String counts; // Issues and missing translations of the last validation.
	String message; // The result of the last action, shown before the counts in the status line.
	int menu_column = -1; // The column of the open column menu.
	int column_dialog_action = COLUMN_INSERT_LEFT; // Insert, rename, or add a note column.
	int export_format = TABLE_EXPORT_CSV;

	ItemList *side_bar = nullptr;
	PopupMenu *side_bar_menu = nullptr;
	MenuButton *file_menu = nullptr;
	MenuButton *table_menu = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Button *save_button = nullptr;
	Button *add_locale_button = nullptr;
	OptionButton *table_picker = nullptr;
	EditorResourcePicker *schema_picker = nullptr;
	EditorDataTableGrid *grid = nullptr;
	Label *empty_label = nullptr;
	Label *status_label = nullptr;
	PopupMenu *column_menu = nullptr;
	PopupMenu *type_menu = nullptr;
	PopupMenu *catalog_column_menu = nullptr;
	EditorLocaleDialog *locale_dialog = nullptr;
	Timer *validate_timer = nullptr;
	ConfirmationDialog *column_dialog = nullptr;
	LineEdit *column_name_edit = nullptr;
	ConfirmationDialog *close_dialog = nullptr;
	EditorFileDialog *export_dialog = nullptr;

	static Vector<EditorDataTable::Location> _find_tables(const Ref<Resource> &p_resource);
	static String _get_error(const Resource *p_resource);
	static Ref<Resource> _get_data(const OpenFile &p_file) { return p_file.text_csv.is_valid() ? Ref<Resource>(p_file.text_csv) : p_file.resource; }

	OpenFile *_get_current_file();
	Ref<EditorDataTable> _get_table() const;
	Ref<LocalizationCatalog> _get_catalog() const;
	void _set_message(const String &p_message);
	void _sync_from_text_file();
	bool _is_unsaved(const OpenFile &p_file) const;
	bool _can_edit();
	void _open_table(OpenFile &p_file, const EditorDataTable::Location &p_location);

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _row_add_requested(int p_row);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button);
	void _column_menu_id_pressed(int p_id);
	void _column_dialog_confirmed();
	void _add_catalog_locale(const String &p_locale);
	void _add_catalog_note(const String &p_name);
	bool _can_drop_resource(const Point2 &p_point, const Variant &p_data) const;
	void _drop_resource(const Point2 &p_point, const Variant &p_data);
	void _filesystem_changed();
	void _add_row();
	void _remove_rows();
	void _undo_redo(bool p_redo);
	void _save();
	void _export(const String &p_path);
	void _open_text();
	void _close_file(int p_index);
	void _request_close(const Vector<int> &p_indices);
	void _close_pending(bool p_save);
	void _close_dialog_action(const StringName &p_action);

	void _update_side_bar();
	void _update_status();
	void _resource_changed();
	void _queue_update();
	void _restore_focus(ObjectID p_focus_owner);
	void _update();
	void _validate();
	void _table_menu_id_pressed(int p_id);
	void _file_menu_id_pressed(int p_id);
	void _table_selected(int p_index);
	void _file_selected(int p_index);
	void _file_clicked(int p_index, const Vector2 &p_position, int p_mouse_button);
	void _resource_saved(Object *p_resource);
	void _schema_changed(const Ref<Resource> &p_schema);
	void _grid_gui_input(const Ref<InputEvent> &p_event);
	void _file_moved(const String &p_old_file, const String &p_new_file);
	void _file_removed(const String &p_file);
	void _folder_removed(const String &p_folder);

protected:
	void _notification(int p_what);

public:
	static DataTablesEditor *get_singleton() { return singleton; }
	// A CSV imported as translation, or whose header columns after the first are all locales, notes (`_`) or
	// `?context`/`?plural` with at least one known language: validated as translations, missing ones are gaps.
	static bool is_translation_csv(const CSV *p_csv);
	// "Open in Data Tables Dock": any file with a table of EditorDataTable::find_tables() (not databases, which
	// have their own dock), catalogs, INI files and CSVs opened as TextFile included.
	static bool can_edit(const Object *p_object);
	// Opened with the file on double-click: EditorDataTable::can_open_automatically() and CSVs opened as TextFile.
	static bool can_open_automatically(const Object *p_object);

	// Opens the resource in the side bar (or selects it there) and shows it.
	void edit(const Ref<Resource> &p_resource);

	DataTablesEditor();
	~DataTablesEditor();
};

// "Open as Text", "Open in Data Tables Dock" and "Open in Data Tree Dock" in the context menu of a data file in the
// FileSystem dock (#420, #456).
class EditorContextMenuPluginDataTables : public EditorContextMenuPlugin {
	GDCLASS(EditorContextMenuPluginDataTables, EditorContextMenuPlugin);

	void _open_text(const Dictionary &p_data);
	void _open_data_tables(const Dictionary &p_data);
	void _open_data_tree(const Dictionary &p_data);

public:
	using EditorContextMenuPlugin::get_options;
	virtual void get_options(const OptionsData &p_data) override;
};

class DataTablesEditorPlugin : public EditorPlugin {
	GDCLASS(DataTablesEditorPlugin, EditorPlugin);

	DataTablesEditor *data_tables_editor = nullptr;
	Ref<EditorContextMenuPluginDataTables> context_menu_plugin;

public:
	virtual String get_plugin_name() const override { return "DataTables"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	DataTablesEditorPlugin();
};
