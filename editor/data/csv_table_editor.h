/**************************************************************************/
/*  csv_table_editor.h                                                    */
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
#include "core/io/data_schema.h"
#include "core/string/localization_catalog.h"
#include "core/templates/hash_map.h"
#include "editor/data/editor_data_table.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class Button;
class ConfirmationDialog;
class EditorDataGrid;
class EditorLocaleDialog;
class EditorResourcePicker;
class Label;
class LineEdit;
class PopupMenu;
class TextFile;
class Timer;

// The "Localization Table" bottom dock: edits translation CSVs (CSVDataTable) and localization catalogs
// (LocalizationCatalogDataTable) in an EditorDataGrid (#481). Data CSVs open in the Dataset dock (DatasetEditor,
// #436). Translation CSVs get the issues of CSV.validate_translation(), catalogs of LocalizationCatalog.validate();
// missing translations are gaps in the warning color, not errors. A TextFile CSV without a translation header keeps
// typed cells from a DataSchema. Each file has its own undo history (DataTableActions); edits are shown in an open
// Script tab of the same file right away. Catalogs: one row per key, plural forms as one cell (one form per line).
class CSVTableEditor : public EditorDock {
	GDCLASS(CSVTableEditor, EditorDock);

	enum HeaderMenu {
		HEADER_ADD_LOCALE,
		HEADER_ADD_NOTE,
		HEADER_REMOVE_LOCALE,
		HEADER_ADD_COLUMN,
		HEADER_RENAME_COLUMN,
		HEADER_REMOVE_COLUMN,
	};

	static inline CSVTableEditor *singleton = nullptr;

	Ref<CSV> csv;
	Ref<TextFile> text_file; // Translation CSVs: the TextFile of the script editor, kept in sync with `csv`.
	String synced_text; // Text of `text_file` that `csv` was parsed from or written to.
	Ref<DataSchema> schema;
	bool translation_mode = false;
	Ref<LocalizationCatalog> catalog;
	Ref<EditorDataTable> table;
	HashMap<String, int> histories; // Path -> undo history of the file.
	int history_id = 0;
	uint64_t catalog_modified_time = 0; // Of the catalog file when loaded or saved by the table.
	String edited_path; // Path of the edited file, followed when it is moved.
	String message; // The result of the last action, shown before the counts in the status line.
	String counts; // Missing translations and issues of the last validation.
	bool update_queued = false;
	int menu_column = -1;
	int name_dialog_action = HEADER_ADD_NOTE;

	Label *file_label = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Button *save_button = nullptr;
	Button *add_locale_button = nullptr;
	EditorResourcePicker *schema_picker = nullptr;
	EditorDataGrid *grid = nullptr;
	Label *empty_label = nullptr;
	Label *status_label = nullptr;
	EditorLocaleDialog *locale_dialog = nullptr;
	PopupMenu *header_menu = nullptr;
	ConfirmationDialog *name_dialog = nullptr;
	LineEdit *name_edit = nullptr;
	Timer *validate_timer = nullptr;

	Ref<Resource> _get_edited() const;
	bool _is_unsaved() const;
	void _sync_from_text_file();
	bool _can_edit();
	void _set_message(const String &p_message);

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _row_add_requested(int p_row);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _add_row();
	void _remove_rows();
	void _undo_redo(bool p_redo);

	void _add_catalog_note(const String &p_name);
	void _add_catalog_locale(const String &p_locale);
	void _remove_catalog_locale(const String &p_locale);
	void _column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button);
	void _header_menu_id_pressed(int p_id);
	void _name_dialog_confirmed();
	bool _can_drop_resource(const Point2 &p_point, const Variant &p_data) const;
	void _drop_resource(const Point2 &p_point, const Variant &p_data);
	void _filesystem_changed();

	void _changed();
	void _update();
	void _update_status();
	void _validate();
	void _save();
	void _resource_saved(Object *p_resource);
	void _schema_changed(const Ref<Resource> &p_schema);
	void _grid_gui_input(const Ref<InputEvent> &p_event);
	void _file_moved(const String &p_old_file, const String &p_new_file);
	void _file_removed(const String &p_file);

protected:
	void _notification(int p_what);

public:
	static CSVTableEditor *get_singleton() { return singleton; }
	// A CSV imported as translation, or whose header columns after the first are all locales, notes (`_`) or
	// `?context`/`?plural` with at least one known language. Other CSVs are data for the Dataset dock.
	static bool is_translation_csv(const CSV *p_csv);
	// LocalizationCatalog resources, translation CSVs, and CSVs opened as TextFile.
	static bool can_edit(const Object *p_object);

	void edit(const Ref<Resource> &p_resource);

	CSVTableEditor();
	~CSVTableEditor();
};

class CSVTableEditorPlugin : public EditorPlugin {
	GDCLASS(CSVTableEditorPlugin, EditorPlugin);

	CSVTableEditor *table_editor = nullptr;

public:
	virtual String get_plugin_name() const override { return "CSVTable"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	// The dock stays open while other objects are edited; it closes with its close button.
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	CSVTableEditorPlugin();
};
