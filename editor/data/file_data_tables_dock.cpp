/**************************************************************************/
/*  file_data_tables_dock.cpp                                             */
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

#include "file_data_tables_dock.h"

#include "core/config/project_settings.h"
#include "core/error/error_list.h"
#include "core/input/input_event.h"
#include "core/io/config_file.h"
#include "core/io/csv_text.h"
#include "core/io/data_operation.h"
#include "core/io/data_table.h"
#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/os/keyboard.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_transfer_style.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_mode_switch.h"
#include "editor/data/file_data_name_list.h"
#include "editor/data/file_data_table_changes.h"
#include "editor/data/file_data_tree_dock.h"
#include "editor/data/localization_catalog_editor_plugin.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_shown_error.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "editor/translations/editor_locale_dialog.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/main/viewport.h"
#include "scene/resources/image_texture.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"
#include "servers/subtitle/subtitle.h"

// The absent text of a file in pages: nothing, where the other tables show a dash.
static const char *BLANK = " ";

// How long a Save or the counting of a Parquet file works in one frame.
static constexpr uint64_t JOB_FRAME_USEC = 8000;

// FileDataTablesGrid

String FileDataTablesGrid::_get_column_title_suffix(int p_column) const {
	return p_column >= 0 && p_column < suffixes.size() ? suffixes[p_column] : String();
}

Ref<Texture2D> FileDataTablesGrid::_get_column_type_icon(int p_column) const {
	return Ref<Texture2D>(); // The type is written after the name, as in the mock-up.
}

static bool _is_nested(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY || p_value.get_type() == Variant::ARRAY;
}

// A container that is no value of the format (`{…}`): it is edited in the Tree dock.
static bool _is_nested_cell(const Ref<FileDataTable> &p_table, int p_row, int p_column) {
	return p_table->has_cell(p_row, p_column) && _is_nested(p_table->get_cell(p_row, p_column)) && p_table->get_cell_text(p_row, p_column).is_empty();
}

String FileDataTablesGrid::_get_cell_text(int p_row, int p_column) const {
	const Ref<DataTable> source = get_table();
	if (source.is_valid() && source->has_cell(p_row, p_column) && _get_own_text(p_row, p_column).is_empty()) {
		const Variant value = source->get_cell(p_row, p_column);
		if (value.get_type() == Variant::DICTIONARY) {
			return U"{…}";
		}
		if (value.get_type() == Variant::ARRAY) {
			return vformat("[%d]", Array(value).size());
		}
		if (view.is_valid() && value.get_type() == Variant::PACKED_BYTE_ARRAY) {
			return String::humanize_size(PackedByteArray(value).size());
		}
	}
	return EditorDataTableGrid::_get_cell_text(p_row, p_column);
}

bool FileDataTablesGrid::_is_cell_italic(int p_row, int p_column) const {
	const Ref<DataTable> source = get_table();
	return source.is_valid() && source->has_cell(p_row, p_column) && _is_nested(source->get_cell(p_row, p_column)) && _get_own_text(p_row, p_column).is_empty();
}

Color FileDataTablesGrid::_get_cell_background_color(int p_row, int p_column) const {
	const Color color = EditorDataTableGrid::_get_cell_background_color(p_row, p_column);
	const Ref<DataTable> source = get_table();
	if (color.a > 0 || get_absent_text() != BLANK || source.is_null()) {
		return color;
	}
	const bool filled = source->has_cell(p_row, p_column);
	if (filled && _is_new_row(p_row)) {
		return _get_row_number_background_color(p_row);
	}
	if (view.is_valid() && !_is_new_row(p_row)) {
		const DataTableChanges &changes = view->get_changes();
		const HashMap<int, DataTableChanges::Cell> *cells = changes.cells.getptr(view->get_row_id(p_row));
		if (cells && cells->has(changes.get_column_id(p_column))) {
			return get_theme_color(SNAME("notice_background"), SNAME("FileData"));
		}
	}
	if (filled) {
		return color;
	}
	return get_theme_color(SNAME("table_header"), SNAME("FileData")); // A missing value of a file in pages: dark and empty.
}

Color FileDataTablesGrid::_get_cell_font_color(int p_row, int p_column) const {
	const Color color = EditorDataTableGrid::_get_cell_font_color(p_row, p_column);
	if (color.a > 0) {
		return color;
	}
	const Ref<DataTable> source = get_table();
	if (source.is_null() || !source->has_cell(p_row, p_column)) {
		return color;
	}
	const Variant value = source->get_cell(p_row, p_column);
	if (!_get_own_text(p_row, p_column).is_empty()) {
		return get_theme_color(value.get_type() == Variant::NIL ? SNAME("text_dim") : SNAME("type_name"), SNAME("FileData"));
	}
	if (_is_nested(value)) {
		return get_theme_color(SNAME("text_dim"), SNAME("FileData"));
	}
	if (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) {
		return get_theme_color(SNAME("number"), SNAME("FileData"));
	}
	return color;
}

bool FileDataTablesGrid::_is_new_row(int p_row) const {
	return view.is_valid() && view->get_row_id(p_row) >= view->get_source_row_count();
}

Color FileDataTablesGrid::_get_row_number_background_color(int p_row) const {
	return _is_new_row(p_row) ? get_theme_color(SNAME("panel"), SNAME("FileData")).lerp(get_theme_color(SNAME("number"), SNAME("FileData")), 0.2) : Color(0, 0, 0, 0);
}

Color FileDataTablesGrid::_get_title_background_color(int p_column) const {
	if (view.is_null() || view->get_changes().columns.is_empty() || p_column >= (int)view->get_changes().columns.size() || view->get_changes().get_column_id(p_column) < (int)view->get_source_columns().size()) {
		return Color(0, 0, 0, 0);
	}
	return get_theme_color(SNAME("panel"), SNAME("FileData")).lerp(get_theme_color(SNAME("number"), SNAME("FileData")), 0.2);
}

PackedInt32Array FileDataTablesGrid::_get_column_types(int p_column) const {
	if (view.is_null()) {
		return EditorDataTableGrid::_get_column_types(p_column);
	}
	PackedInt32Array types;
	for (int type = 0; type < Variant::VARIANT_MAX; type++) {
		if (FileDataTable::is_view_column_type(Variant::Type(type))) {
			types.push_back(type);
		}
	}
	return types;
}

void FileDataTablesGrid::set_view(const Ref<DataTableView> &p_view) {
	if (view != p_view) {
		view = p_view;
		queue_redraw();
	}
}

void FileDataTablesGrid::set_title_suffixes(const PackedStringArray &p_suffixes) {
	if (suffixes == p_suffixes) {
		return;
	}
	suffixes = p_suffixes;
	// A column is at least as wide as its title.
	reset_auto_column_widths();
	queue_redraw();
}

// Static helpers

static String _table_id(const FileDataTable::Location &p_location) {
	return p_location.key;
}

bool FileDataTablesDock::can_show(const Object *p_object) {
	if (EditorDataDocument::is_table_resource(p_object)) {
		return true;
	}
	if (!EditorDataDocument::is_text_resource(p_object)) {
		return false;
	}
	const Ref<Resource> file(const_cast<Resource *>(Object::cast_to<Resource>(p_object)));
	if (!EditorDataDocument::is_data_file(file) || !EditorDataDocument::is_supported(file)) {
		return false;
	}
	if (EditorDataDocument::get_format_of(file)->get_format_name() == "CSV") {
		return true; // A table whatever it holds: an empty or broken CSV says why.
	}
	if (EditorDataDocument::is_too_large(file)) {
		return true; // The dock says that the file is too large, without reading it (#873).
	}
	return !FileDataTable::find(file).is_empty();
}

bool FileDataTablesDock::can_open_automatically(const Object *p_object) {
	// Exactly one of the two docks comes to the front (#810 decision of 2026-12-15): a file with a table opens here, a file
	// without one (a nested file, `[]`, `{}`, a scalar, an empty or broken text) in the Tree dock. It can still be shown
	// here on request, and a data file the Tree dock does not take opens here and says why it holds no table.
	if (is_paged_file(p_object)) {
		return true; // In pages, at any size (#2229).
	}
	if (is_binary_file(p_object)) {
		return true; // Its records, or its size until a BinaryLayout is assigned (#810).
	}
	if (EditorDataDocument::is_table_resource(p_object)) {
		// A catalog at any size; the Subtitles dock edits subtitles; the others are converted to a table, so not a large one.
		const String path = Object::cast_to<Resource>(p_object)->get_path();
		const bool large = !Object::cast_to<LocalizationCatalog>(p_object) && path.is_resource_file() && FileAccess::exists(path) && int64_t(FileAccess::get_size(path)) > EditorDataDocument::get_max_file_size(EditorDataDocument::get_limit_format_of_path(path));
		return !large && !Object::cast_to<Subtitle>(p_object);
	}
	if (!EditorDataDocument::is_text_resource(p_object)) {
		return false;
	}
	const Ref<Resource> file(const_cast<Resource *>(Object::cast_to<Resource>(p_object)));
	if (EditorDataDocument::is_above_document_limit(file->get_path())) {
		return true; // Opens as plain text; this dock says why it shows no rows (#873).
	}
	return EditorDataDocument::is_data_file(file) && EditorDataDocument::is_supported(file) && !FileDataTreeDock::can_open_automatically(p_object);
}

String FileDataTablesDock::get_no_table_reason(const Ref<Resource> &p_file, String &r_hint, bool &r_first_column) {
	r_first_column = false;
	if (!EditorDataDocument::is_data_file(p_file)) {
		r_hint = String();
		return TTR("This file holds no table.");
	}
	int line = 0;
	const String error = EditorDataDocument::get_error_of(p_file, line);
	const bool is_csv = EditorDataDocument::get_format_of(p_file)->get_format_name() == "CSV";
	const bool is_empty = EditorDataDocument::get_text_of(p_file.ptr()).strip_edges().is_empty();
	if (!is_csv && is_empty) {
		r_hint = TTR("Write a list of records in the script editor to make a table.");
		return TTR("This file is empty.");
	}
	if (!error.is_empty()) {
		r_hint = error + "\n" + TTR("Fix it in the script editor.");
		return line > 0 ? vformat(TTR("The text has an error in line %d."), line) : TTR("The text has an error.");
	}
	if (is_csv && is_empty) {
		r_hint = TTR("Add its first column to start a table. The first line of a CSV file holds the column names.");
		r_first_column = true;
		return TTR("This CSV file is empty.");
	}
	r_hint = TTR("A table is a list of records: an array of objects in JSON, YAML, TOML, TOON or RON, numbered sections in INI, or elements with attributes in XML.");
	return TTR("This file holds no table.");
}

bool FileDataTablesDock::fits_type(const Variant &p_value, Variant::Type p_type) {
	const Variant::Type type = p_value.get_type();
	if (p_type == Variant::NIL || type == Variant::NIL || type == p_type || p_type == Variant::STRING || p_type == Variant::STRING_NAME) {
		return true;
	}
	if (p_type == Variant::FLOAT && type == Variant::INT) {
		return true;
	}
	if (p_type == Variant::INT && type == Variant::FLOAT) {
		const double number = p_value;
		return number == Math::floor(number);
	}
	if (type == Variant::STRING) {
		const String text = String(p_value).strip_edges();
		if (text.is_empty()) {
			return true; // An empty cell of a text file is a gap.
		}
		switch (p_type) {
			case Variant::INT:
				return text.is_valid_int();
			case Variant::FLOAT:
				return text.is_valid_float();
			case Variant::BOOL: {
				const String lower = text.to_lower();
				return lower == "true" || lower == "false" || lower == "1" || lower == "0";
			}
			default:
				break;
		}
	}
	return Variant::can_convert_strict(type, p_type);
}

String FileDataTablesDock::get_type_suffix(Variant::Type p_type, DataLayoutColumn::ColumnKind p_kind) {
	switch (p_kind) {
		case DataLayoutColumn::KIND_RESOURCE_PATH:
			return "path";
		case DataLayoutColumn::KIND_NODE_PATH:
			return "NodePath";
		case DataLayoutColumn::KIND_ENUM:
			return "enum";
		case DataLayoutColumn::KIND_FLAGS:
			return "flags";
		default:
			break;
	}
	return p_type == Variant::NIL ? String() : Variant::get_type_name(p_type);
}

Ref<DataLayout> FileDataTablesDock::layout_from_table(const Ref<DataTable> &p_table) {
	Ref<DataLayout> layout;
	layout.instantiate();
	TypedArray<DataLayoutColumn> columns;
	for (int i = 0; p_table.is_valid() && i < p_table->get_column_count(); i++) {
		Ref<DataLayoutColumn> column;
		column.instantiate();
		column->set_name(p_table->get_column_name(i));
		const Variant::Type type = p_table->get_column_type(i);
		column->set_value_type(type == Variant::NIL ? Variant::STRING : type);
		columns.push_back(column);
	}
	layout->set_columns(columns);
	return layout;
}

Vector<FileDataTable::CellIssue> FileDataTablesDock::find_misfits(const Ref<DataTable> &p_table, const Ref<DataLayout> &p_layout) {
	if (p_table.is_null() || p_layout.is_null()) {
		return Vector<FileDataTable::CellIssue>();
	}
	static constexpr int MAX_ISSUES = 10000;
	Vector<FileDataTable::CellIssue> issues;
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	int count = 0;
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> layout_column = columns[i];
		const int column = layout_column.is_valid() ? p_table->find_column(layout_column->get_name()) : -1;
		if (column < 0) {
			continue;
		}
		const Variant::Type type = layout_column->get_value_type();
		for (int row = 0; row < p_table->get_row_count() && count < MAX_ISSUES; row++) {
			if (!p_table->has_cell(row, column)) {
				continue;
			}
			const Variant value = p_table->get_cell(row, column);
			if (!fits_type(value, type)) {
				issues.push_back({ row, column, vformat(TTR("\"%s\" is not a valid %s."), String(value), Variant::get_type_name(type)) });
				count++;
			}
		}
	}
	return issues;
}

// FileDataTablesDock

String FileDataTablesDock::_get_path(const OpenFile &p_file) {
	const Ref<Resource> resource = _get_resource(p_file);
	return resource.is_valid() ? resource->get_path() : String();
}

String FileDataTablesDock::_get_listed_path(const OpenFile &p_file) {
	const String path = _get_path(p_file);
	return path.is_empty() ? p_file.listed_path : path;
}

Ref<Resource> FileDataTablesDock::_get_resource(const OpenFile &p_file) {
	return p_file.paged.is_valid() ? p_file.paged : (p_file.binary.is_valid() ? p_file.binary : p_file.file);
}

// ---- The edits of the dock (#481): a cell, a paste, a row or a column edit is one DataOperation (#555) and one action in the
// history of its file. do applies it, undo reverts it, so an action keeps only what it changes. The docks run their grids
// with DataTableGrid.commit_edits off, so every edit goes through here.

struct CellEditKey {
	int history = 0;
	ObjectID table;
	int row = -1;
	int column = -1;
	bool operator==(const CellEditKey &p_other) const { return history == p_other.history && table == p_other.table && row == p_other.row && column == p_other.column; }
};

// The cell of the last one-cell edit: the next edit of the same cell merges into its step (UndoRedo MERGE_ENDS).
static CellEditKey last_cell_edit;
static ObjectID large_edit_dialog;

static UndoRedo *_begin_action(int p_history_id, const String &p_name, UndoRedo::MergeMode p_merge = UndoRedo::MERGE_DISABLE) {
	EditorUndoRedoManager *undo_redo = EditorDataDocument::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id, p_merge);
		undo_redo->force_fixed_history();
		return undo_redo->get_history_undo_redo(p_history_id);
	}
	UndoRedo *history = EditorDataDocument::test_undo_redo;
	ERR_FAIL_NULL_V(history, nullptr);
	history->create_action(p_name, p_merge);
	return history;
}

static void _commit_action(UndoRedo *p_history) {
	if (EditorDataDocument::test_undo_redo) {
		p_history->commit_action(false);
	} else {
		EditorUndoRedoManager::get_singleton()->commit_action(false);
	}
}

// Whether the table has the shape the step was made on. Else the step is dropped: it would meet another row. The file stays
// unsaved then, the history no longer tells its state.
static bool _fits_step(const Ref<FileDataTable> &p_table, uint32_t p_shape) {
	if (p_table->get_shape_hash() == p_shape) {
		return true;
	}
	const Ref<EditorDataDocument> document = EditorDataDocument::find(p_table->get_resource());
	if (document.is_valid()) {
		document->mark_unsaved();
	}
	if (EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(TTR("The rows were changed elsewhere: this step no longer fits and was skipped."), EditorToaster::SEVERITY_WARNING);
	}
	return false;
}

static void _apply_step(const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, const Array &p_text_change, uint32_t p_shape) {
	p_table->flush();
	if (p_operation->is_applied() || !_fits_step(p_table, p_shape)) {
		return; // Applied already: its undo was dropped.
	}
	String text;
	const bool exact = EditorDataDocument::splice_text(p_table->get_kept_text(), p_text_change, true, text);
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		return;
	}
	p_table->flush();
	if (exact && p_table->get_kept_text() != text) {
		p_table->set_kept_text(text);
	}
}

// Reverts the operation and gives the file its exact text back.
static void _revert_step(const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, const Array &p_text_change, uint32_t p_shape) {
	p_table->flush();
	if (!p_operation->is_applied() || !_fits_step(p_table, p_shape)) {
		return; // Not applied: its redo was dropped.
	}
	String text;
	// An edit that dropped the text keeps the whole text before it: undo gives it back and clears the notice (#581).
	const bool dropped = p_text_change.size() == 1;
	if (dropped) {
		text = p_text_change[0];
	}
	const bool exact = dropped ? !text.is_empty() : EditorDataDocument::splice_text(p_table->get_kept_text(), p_text_change, false, text);
	if (p_table->get_table()->revert_operation(p_operation) != OK) {
		return; // Nothing changed: the origins and the file stay as they are.
	}
	p_table->flush();
	if (exact && p_table->get_kept_text() != text) {
		p_table->set_kept_text(text);
	}
	if (dropped && exact) {
		p_table->clear_text_notice();
	}
}

// An edit after which the source read the file again in another shape: undo and redo set the whole text (#729).
static void _set_text_step(const Ref<FileDataTable> &p_table, const String &p_text) {
	p_table->flush();
	if (p_table->get_kept_text() != p_text) {
		p_table->set_kept_text(p_text);
	}
}

// One cell set to an absolute value and text, so that a merged step (MERGE_ENDS keeps the first undo and the last do) needs no
// state of the steps it replaced. An empty text: the source keeps none. `p_dropped`: the edit dropped the text, undo gives it back.
static void _set_cell_step(const Ref<FileDataTable> &p_table, int p_row, int p_column, const Variant &p_value, const String &p_text, bool p_dropped, uint32_t p_shape) {
	p_table->flush();
	if (!_fits_step(p_table, p_shape)) {
		return;
	}
	const Ref<DataOperation> operation = DataOperation::set_cells(PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value });
	if (p_table->get_table()->apply_operation(operation) != OK) {
		return;
	}
	p_table->flush();
	if (!p_text.is_empty() && p_table->get_kept_text() != p_text) {
		p_table->set_kept_text(p_text);
	}
	if (p_dropped) {
		p_table->clear_text_notice();
	}
}

static bool _record_text(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const String &p_before, const String &p_after, const Callable &p_do_also, const Callable &p_undo_also) {
	UndoRedo *history = _begin_action(p_history_id, p_name);
	ERR_FAIL_NULL_V(history, false);
	if (p_do_also.is_valid()) {
		history->add_do_method(p_do_also);
		history->add_undo_method(p_undo_also);
	}
	history->add_do_method(callable_mp_static(&_set_text_step).bind(p_table, p_after));
	history->add_undo_method(callable_mp_static(&_set_text_step).bind(p_table, p_before));
	_commit_action(history);
	last_cell_edit = CellEditKey();
	return true;
}

static void _large_edit_confirmed() {
	ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(ObjectDB::get_instance(large_edit_dialog));
	if (!dialog) {
		return;
	}
	const Callable edit = dialog->get_meta(SNAME("_pending_edit"), Callable());
	dialog->remove_meta(SNAME("_pending_edit"));
	edit.call();
}

static void _apply_confirmed(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also) {
	FileDataTablesDock::edit_apply(p_history_id, p_name, p_table, p_operation, false, p_do_also, p_undo_also);
}

// The undo cap (filesystem/data_tables/undo_confirm_mb): an edit that keeps more asks first in one shared dialog. True when the
// dialog asks (the edit is applied on OK); false when the edit stays below the cap or no editor runs.
static bool _ask_large_edit(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also) {
	const int64_t limit = int64_t(int(GLOBAL_GET("filesystem/data_tables/undo_confirm_mb"))) * 1024 * 1024;
	if (limit <= 0 || !EditorNode::get_singleton()) {
		return false;
	}
	const int64_t bytes = p_operation->estimate_kept_bytes(p_table->get_table().ptr());
	if (bytes < limit) {
		return false;
	}
	ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(ObjectDB::get_instance(large_edit_dialog));
	if (!dialog) {
		dialog = memnew(ConfirmationDialog);
		dialog->set_title(TTR("Large Edit"));
		dialog->set_ok_button_text(TTR("Continue"));
		dialog->connect(SceneStringName(confirmed), callable_mp_static(&_large_edit_confirmed));
		EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
		large_edit_dialog = dialog->get_instance_id();
	}
	// The dialog holds the edit until OK: a static Ref would outlive ObjectDB at exit.
	dialog->set_meta(SNAME("_pending_edit"), callable_mp_static(&_apply_confirmed).bind(p_history_id, p_name, p_table, p_operation, p_do_also, p_undo_also));
	dialog->set_text(vformat(TTR("\"%s\" keeps %s for undo, more than %s (filesystem/data_tables/undo_confirm_mb).\nContinue?"), p_name, String::humanize_size(bytes), String::humanize_size(limit)));
	DataTransferStyle::popup_in_editor(dialog, Size2());
	return true;
}

bool FileDataTablesDock::edit_apply(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const Ref<DataOperation> &p_operation, bool p_ask, const Callable &p_do_also, const Callable &p_undo_also) {
	ERR_FAIL_COND_V(p_table.is_null() || p_operation.is_null(), false);
	p_table->flush();
	// A refused edit of the user is told in a toast, not printed (scripts calling DataTable.apply_operation() get the error).
	String message;
	if (p_operation->check(p_table->get_table().ptr(), &message) != OK) {
		if (EditorToaster::get_singleton()) {
			EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
		}
		return false;
	}
	if (p_ask && _ask_large_edit(p_history_id, p_name, p_table, p_operation, p_do_also, p_undo_also)) {
		return false; // Applied when the user confirms.
	}
	const String text_before = p_table->get_kept_text();
	const Error error_before = p_table->get_last_error();
	const uint32_t shape_before = p_table->get_shape_hash();
	if (p_do_also.is_valid()) {
		p_do_also.call();
	}
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		if (p_undo_also.is_valid()) {
			p_undo_also.call();
		}
		return false;
	}
	const int rows_applied = p_table->get_row_count();
	const int columns_applied = p_table->get_column_count();
	p_table->flush();
	if (error_before == OK && p_table->get_last_error() != OK) {
		if (p_undo_also.is_valid()) {
			p_undo_also.call();
		}
		return false; // The source refused the edit (a taken Key) and read the file again: nothing to record.
	}
	if (!text_before.is_empty() && (p_table->get_row_count() != rows_applied || p_table->get_column_count() != columns_applied)) {
		// The source read the file again in another shape (an INI section without keys is no row): the operation
		// cannot be reverted on this table any more, so the action keeps the text before and after it (#729).
		return _record_text(p_history_id, p_name, p_table, text_before, p_table->get_kept_text(), p_do_also, p_undo_also);
	}
	// Only while the source keeps its text (a format without it encodes its data on save). An edit that drops the text
	// keeps the whole text before it, [text], so undo restores it exactly.
	const String text_after = text_before.is_empty() ? String() : p_table->get_kept_text();
	const Array text_change = text_before.is_empty() ? Array() : (text_after.is_empty() ? Array{ text_before } : EditorDataDocument::text_change(text_before, text_after));
	UndoRedo *history = _begin_action(p_history_id, p_name);
	ERR_FAIL_NULL_V(history, false);
	// The bound Refs keep the table and the operation alive while the history refers to them.
	if (p_do_also.is_valid()) {
		history->add_do_method(p_do_also);
		history->add_undo_method(p_undo_also);
	}
	history->add_do_method(callable_mp_static(&_apply_step).bind(p_table, p_operation, text_change, shape_before));
	history->add_undo_method(callable_mp_static(&_revert_step).bind(p_table, p_operation, text_change, p_table->get_shape_hash()));
	_commit_action(history);
	last_cell_edit = CellEditKey();
	return true;
}

// One cell: the step sets absolute values, and an edit of the cell of the newest step merges into it (typing in one cell is one
// undo step, as far as UndoRedo merges: the same name within a short time).
static bool _edit_one_cell(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, int p_row, int p_column, const Variant &p_value) {
	p_table->flush();
	const Ref<DataOperation> operation = DataOperation::set_cells(PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value });
	String message;
	if (operation->check(p_table->get_table().ptr(), &message) != OK) {
		if (EditorToaster::get_singleton()) {
			EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
		}
		return false;
	}
	const Variant old_value = p_table->has_cell(p_row, p_column) ? p_table->get_cell(p_row, p_column) : Variant();
	const bool own_value = !p_table->get_cell_text(p_row, p_column).is_empty();
	const Variant::Type type_before = p_table->get_column_type(p_column);
	const String text_before = p_table->get_kept_text();
	const Error error_before = p_table->get_last_error();
	const uint32_t shape_before = p_table->get_shape_hash();
	if (p_table->get_table()->apply_operation(operation) != OK) {
		return false;
	}
	const int rows_applied = p_table->get_row_count();
	const int columns_applied = p_table->get_column_count();
	p_table->flush();
	if (error_before == OK && p_table->get_last_error() != OK) {
		return false; // The source refused the value (a taken Key) and read the file again: nothing to record.
	}
	// The last value of the format in the column: read again, the column has a type now, which the old value does not fit.
	const bool retyped = own_value && p_table->get_column_count() == columns_applied && p_table->get_column_type(p_column) != type_before;
	if (!text_before.is_empty() && (retyped || p_table->get_row_count() != rows_applied || p_table->get_column_count() != columns_applied)) {
		return _record_text(p_history_id, p_name, p_table, text_before, p_table->get_kept_text(), Callable(), Callable());
	}
	const String text_after = text_before.is_empty() ? String() : p_table->get_kept_text();
	const bool dropped = !text_before.is_empty() && text_after.is_empty();

	const CellEditKey key{ p_history_id, p_table->get_instance_id(), p_row, p_column };
	// A saved step stays as it was saved: the edit after a save is a step of its own.
	EditorUndoRedoManager *undo_redo = EditorDataDocument::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	const bool saved = undo_redo && undo_redo->has_history(p_history_id) && !undo_redo->is_history_unsaved(p_history_id);
	// A new key is a step of its own too: the merged step would not know the shape between the two.
	const uint32_t shape_after = p_table->get_shape_hash();
	const bool merges = key == last_cell_edit && !saved && shape_before == shape_after;
	UndoRedo *history = _begin_action(p_history_id, p_name, merges ? UndoRedo::MERGE_ENDS : UndoRedo::MERGE_DISABLE);
	ERR_FAIL_NULL_V(history, false);
	history->add_do_method(callable_mp_static(&_set_cell_step).bind(p_table, p_row, p_column, p_value, text_after, false, shape_before));
	history->add_undo_method(callable_mp_static(&_set_cell_step).bind(p_table, p_row, p_column, old_value, text_before, dropped, shape_after));
	_commit_action(history);
	last_cell_edit = key;
	return true;
}

// Cells with null beside others. A DataOperation takes a null cell away, so this step keeps the text before and after it.
static bool _edit_null_cells(int p_history_id, const String &p_name, const Ref<FileDataTable> &p_table, const LocalVector<Vector2i> &p_null_cells, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	p_table->flush();
	const String text_before = p_table->get_kept_text();
	const Error error_before = p_table->get_last_error();
	if (!p_rows.is_empty()) {
		const Ref<DataOperation> operation = DataOperation::set_cells(p_rows, p_columns, p_values);
		String message;
		if (operation->check(p_table->get_table().ptr(), &message) != OK) {
			if (EditorToaster::get_singleton()) {
				EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
			}
			return false;
		}
		p_table->get_table()->apply_operation(operation);
	}
	for (const Vector2i &cell : p_null_cells) {
		p_table->get_table()->set_cell(cell.y, cell.x, Variant());
	}
	p_table->flush();
	if (error_before == OK && p_table->get_last_error() != OK) {
		return false; // The source refused the edit and read the file again: nothing to record.
	}
	return _record_text(p_history_id, p_name, p_table, text_before, p_table->get_kept_text(), Callable(), Callable());
}

bool FileDataTablesDock::edit_set_cells(int p_history_id, const Ref<FileDataTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	ERR_FAIL_COND_V(p_table.is_null() || p_rows.size() != p_columns.size() || p_rows.size() != p_values.size(), false);
	// Only the cells whose value (or type) changes.
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	LocalVector<Vector2i> null_cells; // See keeps_null(): the others are taken away.
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_values[i].get_type() == Variant::NIL && p_table->keeps_null(p_rows[i], p_columns[i])) {
			if (!p_table->has_cell(p_rows[i], p_columns[i]) || p_table->get_cell(p_rows[i], p_columns[i]).get_type() != Variant::NIL) {
				null_cells.push_back(Vector2i(p_columns[i], p_rows[i]));
			}
			continue;
		}
		const Variant old_value = p_table->has_cell(p_rows[i], p_columns[i]) ? p_table->get_cell(p_rows[i], p_columns[i]) : Variant();
		if (old_value.get_type() != p_values[i].get_type() || old_value != p_values[i]) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (!null_cells.is_empty()) {
		return _edit_null_cells(p_history_id, p_name.is_empty() ? TTR("Set Cell") : p_name, p_table, null_cells, rows, columns, values);
	}
	if (rows.is_empty()) {
		return false;
	}
	if (rows.size() == 1) {
		return _edit_one_cell(p_history_id, p_name.is_empty() ? TTR("Set Cell") : p_name, p_table, rows[0], columns[0], values[0]);
	}
	return edit_apply(p_history_id, p_name.is_empty() ? TTR("Paste Cells") : p_name, p_table, DataOperation::set_cells(rows, columns, values), true);
}

int FileDataTablesDock::edit_insert_row(int p_history_id, const Ref<FileDataTable> &p_table, int p_row, const Dictionary &p_values) {
	ERR_FAIL_COND_V(p_table.is_null(), -1);
	const int row = CLAMP(p_row, 0, p_table->get_row_count());
	TypedArray<Dictionary> rows;
	rows.push_back(p_values);
	edit_apply(p_history_id, TTR("Insert Row"), p_table, DataOperation::insert_rows(row, rows));
	return row;
}

void FileDataTablesDock::edit_remove_rows(int p_history_id, const Ref<FileDataTable> &p_table, const PackedInt32Array &p_rows) {
	ERR_FAIL_COND(p_table.is_null());
	PackedInt32Array rows;
	for (int row : p_rows) {
		if (row >= 0 && row < p_table->get_row_count()) {
			rows.push_back(row);
		}
	}
	if (rows.is_empty()) {
		return;
	}
	const Ref<DataOperation> operation = DataOperation::remove_rows(rows);
	edit_apply(p_history_id, operation->get_rows().size() == 1 ? TTR("Remove Row") : TTR("Remove Rows"), p_table, operation, true);
}

void FileDataTablesDock::edit_add_column(int p_history_id, const Ref<FileDataTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND(p_table.is_null() || p_name.is_empty());
	const int at = p_at < 0 ? p_table->get_column_count() : MIN(p_at, p_table->get_column_count());
	edit_apply(p_history_id, TTR("Add Column"), p_table, DataOperation::insert_column(p_name, p_type, at));
}

void FileDataTablesDock::edit_remove_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	edit_apply(p_history_id, TTR("Remove Column"), p_table, DataOperation::remove_column(p_column), true);
}

void FileDataTablesDock::edit_rename_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column, const StringName &p_name) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_name.is_empty() || p_name == p_table->get_column_name(p_column)) {
		return;
	}
	edit_apply(p_history_id, TTR("Rename Column"), p_table, DataOperation::rename_column(p_column, p_name));
}

void FileDataTablesDock::edit_retype_column(int p_history_id, const Ref<FileDataTable> &p_table, int p_column, Variant::Type p_type, const Callable &p_do_also, const Callable &p_undo_also) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_type == p_table->get_column_type(p_column)) {
		return;
	}
	edit_apply(p_history_id, TTR("Change Column Type"), p_table, DataOperation::set_column_type(p_column, p_type), true, p_do_also, p_undo_also);
}

bool FileDataTablesDock::_has_step(const OpenFile *p_file, bool p_redo) const {
	if (!p_file) {
		return false;
	}
	if (p_file->binary.is_valid() || p_file->paged.is_valid()) {
		const UndoRedo *history = EditorDataDocument::get_history(p_file->history_id);
		return history && (p_redo ? history->has_redo() : history->has_undo()); // A binary file has no document: the dock owns its history.
	}
	return p_file->document.is_valid() && (p_redo ? p_file->document->has_redo() : p_file->document->has_undo());
}

FileDataTablesDock::OpenFile *FileDataTablesDock::_get_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

const FileDataTablesDock::OpenFile *FileDataTablesDock::_get_file() const {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

Ref<FileDataTable> FileDataTablesDock::_get_table() const {
	const OpenFile *file = _get_file();
	if (!file || file->too_large || !file->tables.has(file->table_id)) {
		return Ref<FileDataTable>();
	}
	const Ref<FileDataTable> table = file->tables[file->table_id];
	if (table.is_valid() && table->get_column_count() == 0 && table->is_csv()) {
		return Ref<FileDataTable>(); // An empty CSV: its first column comes first (#810 A8), no row without a column.
	}
	return table;
}

Ref<LocalizationCatalog> FileDataTablesDock::_get_catalog() const {
	const OpenFile *file = _get_file();
	return file ? Ref<LocalizationCatalog>(file->file) : Ref<LocalizationCatalog>();
}

String FileDataTablesDock::_get_title(const OpenFile &p_file) {
	const String name = _get_path(p_file).get_file();
	if (!name.is_empty() || _get_resource(p_file).is_null()) {
		return name;
	}
	return vformat(TTR("[unsaved %s]"), _get_resource(p_file)->get_class());
}

bool FileDataTablesDock::_is_edit_mode() const {
	const OpenFile *file = _get_file();
	if (file && file->paged.is_valid()) {
		return file->paged_edit;
	}
	if (file && file->binary.is_valid()) {
		return true; // No text side: the dock is the editor (#810).
	}
	return file && file->document.is_valid() && file->document->get_mode() == EditorDataDocument::MODE_EDIT && file->document->get_edited_in() == EditorDataDocument::tables_dock();
}

void FileDataTablesDock::_set_message(const String &p_message) {
	message = p_message;
	_update_status();
}

bool FileDataTablesDock::_can_edit(const Callable &p_replay, bool p_values_only) {
	OpenFile *file = _get_file();
	if (!file || !_is_edit_mode() || _get_table().is_null()) {
		return false;
	}
	if (file->paged.is_valid()) {
		if (file->view->get_state() != DataTableView::STATE_READY || _is_job_running(*file)) {
			_set_message(TTR("The table is still busy with the file."));
			return false;
		}
		message = String();
		file->paged_alert = String();
		_queue_update();
		return true;
	}
	if (file->binary.is_valid()) {
		message = String();
		return true;
	}
	// Text typed in the Script tab since its last parse comes first, so the edit works on the current text.
	const String error = EditorDataDocument::take_over_text(file->file);
	if (!error.is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), error));
		return false;
	}
	// TOON puts a new value into its place, so no comment goes; if one ever did, the notice of the table says it (#3191).
	const bool keeps_comments = p_values_only && file->document->get_file()->get_path().get_extension().to_lower() == "toon";
	const int comments = keeps_comments ? 0 : file->document->get_comments_lost_by_dock_edit();
	if (comments > 0) {
		// The writer of this format rewrites the file: ask once per file before its comments go (never a silent loss).
		comment_dialog->set_text(vformat(TTR("This edit rewrites %s. %d comments will be removed."), file->document->get_file()->get_path().get_file(), comments));
		comment_replay = p_replay; // "Edit Anyway" makes the edit (#871).
		DataTransferStyle::popup_in_editor(comment_dialog, Size2());
		return false;
	}
	message = String();
	return true;
}

void FileDataTablesDock::_comment_loss_accepted() {
	OpenFile *file = _get_file();
	if (file && file->document.is_valid()) {
		file->document->accept_comment_loss();
		_set_message(TTR("Comments will be removed."));
	}
	const Callable replay = comment_replay;
	comment_replay = Callable();
	if (file && replay.is_valid()) {
		replay.call();
	}
}

void FileDataTablesDock::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &FileDataTablesDock::_update).call_deferred();
}

void FileDataTablesDock::_resource_changed() {
	_queue_update();
}

void FileDataTablesDock::_document_changed(int p_mode) {
	_queue_update();
}

void FileDataTablesDock::_document_reloaded(const Ref<EditorDataDocument> &p_document) {
	for (OpenFile &file : open_files) {
		if (file.document != p_document) {
			continue;
		}
		file.too_large = EditorDataDocument::is_too_large(file.file);
		if (file.too_large) {
			continue; // A notice only: _get_table() gives no table.
		}
		const Ref<FileDataTable> shown = file.tables.has(file.table_id) ? file.tables[file.table_id] : Ref<FileDataTable>();
		if (shown.is_valid()) {
			if (shown->get_table()->is_connected(SNAME("changed"), callable_mp(this, &FileDataTablesDock::_queue_update))) {
				shown->get_table()->disconnect_changed(callable_mp(this, &FileDataTablesDock::_queue_update));
			}
			if (grid->get_table() == shown->get_table()) {
				grid->set_source(Ref<FileDataTable>());
			}
		}
		const String old_id = file.table_id;
		file.tables.clear();
		file.table_id = String();
		file.locations = FileDataTable::find(file.file);
		int index = file.locations.is_empty() ? -1 : 0;
		for (int i = 0; i < file.locations.size(); i++) {
			if (_table_id(file.locations[i]) == old_id) {
				index = i; // The same table if the new text still has it.
			}
		}
		if (index >= 0) {
			_open_table(file, file.locations[index]);
		}
	}
	_queue_update();
}

void FileDataTablesDock::resource_removed(const Ref<Resource> &p_resource) {
	for (OpenFile &file : open_files) {
		if (_get_resource(file) == p_resource) {
			file.listed_path = p_resource->get_path(); // Another one after Save As.
		}
	}
}

void FileDataTablesDock::file_removed(const String &p_file) {
	for (int i = (int)open_files.size() - 1; i >= 0; i--) {
		if (_get_listed_path(open_files[i]) == p_file) {
			_close_file(i);
		}
	}
}

void FileDataTablesDock::folder_removed(const String &p_folder) {
	for (int i = (int)open_files.size() - 1; i >= 0; i--) {
		if (_get_listed_path(open_files[i]).begins_with(p_folder.trim_suffix("/") + "/")) {
			_close_file(i);
		}
	}
}

void FileDataTablesDock::file_moved(const String &p_old_file, const String &p_new_file) {
	// Not by the path of the resource: the inspector may have changed it already (InspectorDock::_files_moved()).
	int moved = -1;
	int replaced = -1;
	for (int i = 0; i < (int)open_files.size(); i++) {
		const String path = _get_listed_path(open_files[i]);
		if (path == p_old_file || (path == p_new_file && open_files[i].listed_path == p_old_file)) {
			moved = i;
		} else if (path == p_new_file) {
			replaced = i;
		}
	}
	if (p_old_file.is_empty()) {
		return;
	}
	if (moved < 0) {
		if (replaced >= 0 && open_files[replaced].listed_path == p_new_file) {
			_close_file(replaced); // Overwritten by a file that is not listed here.
		}
		return;
	}
	if (replaced >= 0) {
		_close_file(replaced); // Overwritten by the moved file.
		moved -= replaced < moved ? 1 : 0;
	}
	OpenFile &file = open_files[moved];
	file.listed_path = p_new_file;
	if (_is_paged_text(file)) {
		file.paged->set_path_cache(p_new_file); // It only holds the path.
		if (file.view.is_null() || (file.view->get_state() != DataTableView::STATE_READY && file.view->get_state() != DataTableView::STATE_SCANNING)) {
			_open_paged(file); // Nothing to keep: its rows were still being counted.
			return;
		}
	} else {
		_get_resource(file)->set_path(p_new_file, true); // Also from the resource of an overwritten file.
	}
	const Ref<FileDataTable> table = _get_paged_table(file);
	if (table.is_valid()) {
		if (table->is_job_running() && file.job_saves) {
			file.paged_alert = vformat(TTR("%s was not saved: %s The old file is still there, and so are your changes."), p_new_file.get_file(), TTR("it was renamed or moved meanwhile."));
		}
		table->move_view_file(p_new_file);
	}
	_queue_update();
}

void FileDataTablesDock::_open_table(OpenFile &p_file, const FileDataTable::Location &p_location, const Ref<FileDataTable> &p_prepared) {
	const Ref<FileDataTable> shown = p_file.tables.has(p_file.table_id) ? p_file.tables[p_file.table_id] : Ref<FileDataTable>();
	if (shown.is_valid() && shown->get_table()->is_connected(SNAME("changed"), callable_mp(this, &FileDataTablesDock::_queue_update))) {
		shown->get_table()->disconnect_changed(callable_mp(this, &FileDataTablesDock::_queue_update));
	}
	const String id = _table_id(p_location);
	Ref<FileDataTable> opened = p_file.tables.has(id) ? p_file.tables[id] : p_prepared;
	if (opened.is_null()) {
		opened = FileDataTable::create(_get_resource(p_file), p_location, p_file.layout);
	}
	if (opened.is_null()) {
		return;
	}
	if (shown.is_valid() && shown != opened) {
		shown->set_hidden(true);
	}
	opened->set_hidden(false);
	p_file.tables[id] = opened;
	p_file.table_id = id;
	opened->get_table()->connect_changed(callable_mp(this, &FileDataTablesDock::_queue_update));
}

void FileDataTablesDock::edit(const Ref<Resource> &p_file) {
	if (p_file.is_null()) {
		return;
	}
	elsewhere_path = String();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].file == p_file) {
			current = idx;
			_queue_update();
			return;
		}
	}
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (_is_paged_text(open_files[idx]) && _get_path(open_files[idx]) == p_file->get_path() && !_is_paged_modified(open_files[idx]) && !EditorDataDocument::is_above_document_limit(p_file->get_path())) {
			_close_file(idx); // It is small now: opened as a whole.
			break;
		}
	}
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(p_file);
	const bool is_resource = EditorDataDocument::is_table_resource(p_file.ptr());
	if (document.is_null() || (!is_resource && !EditorDataDocument::is_data_file(p_file))) {
		if (EditorDataDocument::is_above_document_limit(p_file->get_path())) {
			_show_elsewhere(p_file->get_path());
		}
		return;
	}
	open_files.push_back(OpenFile());
	OpenFile &file = open_files[open_files.size() - 1];
	file.file = p_file;
	file.listed_path = p_file->get_path();
	file.document = document;
	file.history_id = EditorDataDocument::acquire_history(p_file);
	file.too_large = EditorDataDocument::is_too_large(p_file);
	if (!file.too_large) {
		file.locations = FileDataTable::find(p_file);
	}
	const String import_path = EditorDataDocument::get_path_of(p_file.ptr()) + ".import";
	if (!is_resource && FileAccess::exists(import_path)) {
		Ref<ConfigFile> import_config;
		import_config.instantiate();
		file.imported_translation = import_config->load(import_path) == OK && String(import_config->get_value("remap", "importer", String())) == "csv_translation";
	}

	const Dictionary layouts = EditorSettings::get_singleton() ? Dictionary(EditorSettings::get_singleton()->get_project_metadata("file_data_tables_dock", "layouts", Dictionary())) : Dictionary();
	const String layout_path = layouts.get(p_file->get_path(), String());
	if (!layout_path.is_empty() && ResourceLoader::exists(layout_path)) {
		file.layout = ResourceLoader::load(layout_path);
		file.layout_path = file.layout.is_valid() ? layout_path : String();
	}
	if (!file.locations.is_empty()) {
		_open_table(file, file.locations[0]);
	}
	p_file->connect_changed(callable_mp(this, &FileDataTablesDock::_resource_changed));
	document->connect(SNAME("mode_changed"), callable_mp(this, &FileDataTablesDock::_document_changed));
	document->connect(SNAME("text_changed"), callable_mp(this, &FileDataTablesDock::_queue_update));
	document->connect(SNAME("reloaded"), callable_mp(this, &FileDataTablesDock::_document_reloaded).bind(document));
	document->connect(SNAME("flush_requested"), callable_mp(static_cast<DataTableGrid *>(grid), &DataTableGrid::finish_cell_edit)); // U7: Save takes the open cell.
	document->connect(SNAME("saved"), callable_mp(this, &FileDataTablesDock::_document_saved).bind(document));
	document->connect(SNAME("unsaved_changed"), callable_mp(this, &FileDataTablesDock::_queue_update));
	current = open_files.size() - 1;
	_queue_update();
}

// A file that is loaded again can be another object.
static bool _is_same_file(const Ref<Resource> &p_a, const Ref<Resource> &p_b) {
	return p_a == p_b || (p_a.is_valid() && p_b.is_valid() && !p_a->get_path().is_empty() && p_a->get_path() == p_b->get_path());
}

// A Parquet file, or a large CSV or JSON file

bool FileDataTablesDock::is_paged_file(const Object *p_object) {
	return p_object && p_object->is_class("ParquetTableFile");
}

Ref<DataTableView> FileDataTablesDock::_get_view() const {
	const OpenFile *file = _get_file();
	return file ? file->view : Ref<DataTableView>();
}

static void _clear_history(int p_history_id) {
	if (EditorDataDocument::test_undo_redo) {
		EditorDataDocument::test_undo_redo->clear_history();
	} else if (EditorUndoRedoManager::get_singleton() && EditorUndoRedoManager::get_singleton()->has_history(p_history_id)) {
		EditorUndoRedoManager::get_singleton()->clear_history(p_history_id);
	}
}

void FileDataTablesDock::_release_paged(OpenFile &p_file) {
	if (p_file.view.is_null()) {
		return;
	}
	if (_is_job_running(p_file)) {
		_get_paged_table(p_file)->cancel_job();
	}
	const Callable changed = callable_mp(this, &FileDataTablesDock::_queue_update);
	if (p_file.view->get_table().is_valid() && p_file.view->get_table()->is_connected(SNAME("changed"), changed)) {
		p_file.view->get_table()->disconnect_changed(changed);
	}
	p_file.view->disconnect(SNAME("state_changed"), callable_mp(this, &FileDataTablesDock::_view_state_changed));
	p_file.view->disconnect(SNAME("progressed"), callable_mp(this, &FileDataTablesDock::_view_progressed));
	if (grid->get_table() == p_file.view->get_table()) {
		grid->set_source(Ref<FileDataTable>());
		grid->set_view(Ref<DataTableView>());
	}
	p_file.view->close();
	p_file.view.unref();
}

// Opens the file, or opens it again after it changed on disk.
void FileDataTablesDock::_open_paged(OpenFile &p_file) {
	_release_paged(p_file);
	_clear_history(p_file.history_id); // Its steps name rows of the old file.
	p_file.paged_alert = String();
	p_file.tables.clear();
	p_file.table_id = String();
	p_file.locations.clear();
	p_file.paged_error = String();
	p_file.view_only = String();
	p_file.sort_waits = false;
	p_file.filter_waits = false;
	_stamp_binary(p_file);
	p_file.binary_read = true;
	message = String();

	const String path = _get_path(p_file);
	Ref<DataTableView> view;
	view.instantiate();
	// The end of the file first: a broken one is no table, and the bar says why.
	const bool text = _is_paged_text(p_file);
	String reason = text ? String() : FileDataTable::get_view_file_error(path, 0, 0);
	if (reason.is_empty() && view->open(path) != OK) {
		reason = text ? view->get_error_message() : FileDataTable::get_view_file_error(path, 0, view->get_page_size());
		if (reason.is_empty()) {
			reason = TTR("its records cannot be read.");
		}
	}
	if (!reason.is_empty()) {
		p_file.paged_error = vformat(TTR("%s is broken: %s"), path.get_file(), reason.ends_with(".") ? reason : reason + ".");
		p_file.paged_edit = false;
		view->close();
		_queue_update();
		return;
	}
	p_file.view = view;
	view->connect(SNAME("state_changed"), callable_mp(this, &FileDataTablesDock::_view_state_changed));
	view->connect(SNAME("progressed"), callable_mp(this, &FileDataTablesDock::_view_progressed));
	Ref<FileDataTable> table;
	table.instantiate();
	if (table->use_view(view) != OK) {
		p_file.view_only = table->get_last_error_message();
		p_file.paged_edit = false;
		table->take_last_error(); // The bar shows it, not the status line.
	}
	p_file.locations.push_back(table->get_location());
	_open_table(p_file, table->get_location(), table);
	_queue_update();
}

void FileDataTablesDock::edit_paged(const Ref<Resource> &p_file) {
	if (!is_paged_file(p_file.ptr())) {
		return;
	}
	elsewhere_path = String();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (_is_same_file(open_files[idx].paged, p_file)) {
			current = idx;
			_queue_update();
			return;
		}
	}
	open_files.push_back(OpenFile());
	OpenFile &file = open_files[open_files.size() - 1];
	file.paged = p_file;
	file.listed_path = p_file->get_path();
	file.history_id = EditorDataDocument::create_history_id(); // No document: the dock owns the history.
	_open_paged(file);
	p_file->connect_changed(callable_mp(this, &FileDataTablesDock::_resource_changed));
	current = open_files.size() - 1;
	_queue_update();
}

bool FileDataTablesDock::_is_paged_text(const OpenFile &p_file) {
	return p_file.paged.is_valid() && !is_paged_file(p_file.paged.ptr());
}

bool FileDataTablesDock::_is_paged_text_path(const String &p_path) {
	return EditorDataDocument::is_above_document_limit(p_path) && FileDataTableTextSave::can_page(p_path);
}

void FileDataTablesDock::_open_paged_text(const String &p_path) {
	elsewhere_path = String();
	oversize_paths.erase(p_path);
	_queue_update();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (_is_paged_text(open_files[idx]) && _get_path(open_files[idx]) == p_path) {
			current = idx;
			return;
		}
	}
	open_files.push_back(OpenFile());
	OpenFile &file = open_files[open_files.size() - 1];
	file.paged.instantiate();
	file.paged->set_path_cache(p_path); // Not set_path(): the resource cache must not give this one for the file.
	file.listed_path = p_path;
	file.history_id = EditorDataDocument::create_history_id(); // No document: the dock owns the history.
	_open_paged(file);
	current = open_files.size() - 1;
}

void FileDataTablesDock::_view_state_changed(int p_state) {
	const Ref<DataTableView> view = _get_view();
	if (p_state == DataTableView::STATE_INDEXING && !update_queued && !update_hidden && view.is_valid() && view->get_state() == DataTableView::STATE_INDEXING && progress_panel->is_visible()) {
		_update_page_bar(); // Only more rows, every frame.
		return;
	}
	_queue_update();
}

void FileDataTablesDock::_view_progressed(float p_progress) {
	if (!update_hidden) {
		_update_progress();
	}
}

void FileDataTablesDock::_apply_waiting(OpenFile &p_file) {
	if (p_file.view.is_null() || p_file.view->get_state() != DataTableView::STATE_READY || _is_job_running(p_file)) {
		return;
	}
	if (p_file.sort_waits && p_file.waiting_sort_column < p_file.view->get_table()->get_column_count()) {
		p_file.view->sort(p_file.waiting_sort_column, p_file.waiting_sort_order);
	}
	if (p_file.filter_waits) {
		p_file.view->filter(p_file.waiting_filter); // Takes the sort along.
	}
	p_file.sort_waits = false;
	p_file.filter_waits = false;
}

void FileDataTablesDock::_paged_mode_changed(bool p_edit) {
	OpenFile *file = _get_file();
	if (file && file->paged.is_valid()) {
		grid->finish_cell_edit();
		file->paged_edit = p_edit && file->view.is_valid() && file->view_only.is_empty();
		_queue_update();
	}
}

bool FileDataTablesDock::_is_page_outdated() {
	const OpenFile *file = _get_file();
	if (!file || file->paged.is_null() || !_is_binary_changed_on_disk(*file)) {
		return false;
	}
	_queue_update();
	return true;
}

void FileDataTablesDock::_go_to_page(int p_page) {
	OpenFile *file = _get_file();
	if (!file || file->view.is_null() || file->view->get_state() == DataTableView::STATE_SCANNING) {
		return;
	}
	const Ref<DataTableView> view = file->view;
	grid->finish_cell_edit();
	if (_is_page_outdated()) {
		page_edit->set_text(itos(view->get_page() + 1));
		return;
	}
	view->set_page(CLAMP(p_page, 0, view->get_page_count() - 1)); // A typed number may be after the last page.
	page_edit->set_text(itos(view->get_page() + 1)); // Also while the field has the focus.
	const int first = view->get_page() * view->get_page_size();
	const int expected = MIN(view->get_page_size(), view->get_row_count() - first);
	file->paged_error = String();
	if (view->get_table()->get_row_count() < expected) {
		// The place in the file is known only while the rows are in its order.
		const bool in_order = view->get_sort_column() < 0 && view->get_filter_text().is_empty();
		const String reason = _is_paged_text(*file) ? view->get_error_message() : (in_order ? FileDataTable::get_view_file_error(view->get_path(), first, expected) : String());
		file->paged_error = vformat(TTR("%s is broken: %s"), view->get_path().get_file(), reason.is_empty() ? TTR("the records of this page cannot be read.") : reason);
	}
	_queue_update();
}

void FileDataTablesDock::_page_step(int p_direction) {
	const Ref<DataTableView> view = _get_view();
	if (view.is_valid()) {
		_go_to_page(p_direction == 0 ? 0 : view->get_page() + p_direction);
	}
}

void FileDataTablesDock::_page_last() {
	const Ref<DataTableView> view = _get_view();
	if (view.is_valid() && view->get_state() != DataTableView::STATE_INDEXING) { // Else the last page is not known.
		_go_to_page(view->get_page_count() - 1);
	}
}

void FileDataTablesDock::_page_submitted(const String &p_text) {
	const String number = p_text.strip_edges();
	if (number.is_valid_int()) {
		_go_to_page(int(CLAMP(number.to_int(), int64_t(1), int64_t(INT32_MAX))) - 1);
	} else if (_get_view().is_valid()) {
		page_edit->set_text(itos(_get_view()->get_page() + 1)); // No number: the shown page.
	}
}

void FileDataTablesDock::_page_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode_with_modifiers() == Key::ESCAPE && progress_panel->is_visible()) {
		_cancel_paged_job();
		get_viewport()->set_input_as_handled();
		return;
	}
	if (_get_view().is_null() || key.is_null() || !key->is_pressed() || !key->is_alt_pressed() || key->is_shift_pressed() || key->is_command_or_control_pressed()) {
		return;
	}
	if (key->get_keycode() == Key::PAGEUP || key->get_keycode() == Key::PAGEDOWN) {
		_page_step(key->get_keycode() == Key::PAGEUP ? -1 : 1);
		get_viewport()->set_input_as_handled();
	}
}

void FileDataTablesDock::_filter_whole_file() {
	filter_timer->stop();
	const Ref<DataTableView> view = _get_view();
	if (view.is_valid() && view->get_state() == DataTableView::STATE_INDEXING) {
		_get_file()->filter_waits = true;
		_get_file()->waiting_filter = rows_filter_edit->get_text();
		return;
	}
	if (view.is_valid() && view->get_state() != DataTableView::STATE_ERROR && view->get_filter_text() != rows_filter_edit->get_text() && !_is_page_outdated()) {
		view->filter(rows_filter_edit->get_text());
		_queue_update();
	}
}

void FileDataTablesDock::_filter_submitted(const String &p_text) {
	_filter_whole_file();
}

void FileDataTablesDock::_sort_changed() {
	const Ref<DataTableView> view = _get_view();
	// While the dock updates, the grid takes over the sort of the view, not the other way round.
	if (updating || view.is_null() || grid->get_table() != view->get_table()) {
		return;
	}
	if (view->get_state() == DataTableView::STATE_INDEXING || view->get_state() == DataTableView::STATE_ERROR) {
		OpenFile *file = _get_file();
		file->sort_waits = view->get_state() == DataTableView::STATE_INDEXING;
		file->waiting_sort_column = grid->get_sort_column();
		file->waiting_sort_order = grid->get_sort_order();
		_queue_update(); // The order of the file stays.
		return;
	}
	if ((grid->get_sort_column() != view->get_sort_column() || grid->get_sort_order() != view->get_sort_order()) && !_is_page_outdated()) {
		view->sort(grid->get_sort_column(), grid->get_sort_order());
		_queue_update();
	}
}

// The error of a text file that ends the count of its rows, `Line 48213: ...`, with what is shown.
static String _get_count_error(const Ref<DataTableView> &p_view) {
	String text = p_view->get_error_message();
	const int end = text.begins_with("Line ") ? text.find_char(':') : -1;
	const String line = end > 5 ? text.substr(5, end - 5) : String();
	if (line.is_valid_int()) {
		text = vformat(TTR("Line %s: %s"), DataTableGrid::format_count(line.to_int()), text.substr(end + 1).strip_edges());
	} else if (text.is_empty()) {
		text = TTR("The rest of the file cannot be read.");
	}
	const int rows = p_view->get_source_row_count();
	return text + "\n" + vformat(TTRN("The %s row before it is shown, read-only.", "The %s rows before it are shown, read-only.", rows), DataTableGrid::format_count(rows));
}

void FileDataTablesDock::_update_alert() {
	const OpenFile *file = _get_file();
	String error;
	if (file && _is_paged_modified(*file) && _is_binary_changed_on_disk(*file)) {
		error = vformat(TTR("%s changed on disk since it was read. Saving would overwrite that change. Undo the edits to read it again."), _get_path(*file).get_file());
	} else if (file && file->view.is_valid() && file->view->get_state() == DataTableView::STATE_ERROR) {
		error = _get_count_error(file->view);
	} else if (file) {
		error = file->paged_alert.is_empty() ? file->paged_error : file->paged_alert;
	}
	const bool broken = !error.is_empty();
	const String text = file && !broken ? file->view_only : error;
	alert_bar->set_visible(!text.is_empty());
	if (text.is_empty()) {
		return;
	}
	alert_bar->set_theme_type_variation(broken ? SNAME("FileDataErrorBar") : SNAME("FileDataNoticeBar"));
	alert_label->set_theme_type_variation(broken ? SNAME("FileDataBadLabel") : SNAME("FileDataNoticeLabel"));
	alert_label->set_text(text);
	alert_icon->set_texture(get_editor_theme_icon(broken ? SNAME("StatusError") : SNAME("StatusWarning")));
}

void FileDataTablesDock::_update_page_bar() {
	const Ref<DataTableView> view = _get_view();
	page_panel->set_visible(view.is_valid());
	const bool counting = view.is_valid() && view->get_state() == DataTableView::STATE_INDEXING;
	no_rows_label->set_visible(view.is_valid() && !counting && _get_paged_row_count(view) == 0);
	if (view.is_null()) {
		return;
	}
	const int page = view->get_page();
	const int pages = view->get_page_count();
	const bool busy = view->get_state() == DataTableView::STATE_SCANNING; // Sorting or filtering: the rows of the pages change at its end.
	page_first_button->set_disabled(busy || page == 0);
	page_previous_button->set_disabled(busy || page == 0);
	page_next_button->set_disabled(busy || page >= pages - 1);
	page_last_button->set_disabled(busy || counting || page >= pages - 1);
	page_edit->set_editable(!busy);
	if (!page_edit->has_focus()) { // Not while a number is typed.
		page_edit->set_text(itos(page + 1));
	}
	page_count_label->set_text(counting ? TTR("of ?") : vformat(TTR("of %s"), DataTableGrid::format_count(pages)));
	const int rows = view->get_row_count();
	const int all = _get_paged_row_count(view);
	if (counting) {
		page_rows_label->set_text(vformat(TTRN("%s row so far", "%s rows so far", rows), DataTableGrid::format_count(rows)));
	} else if ((busy ? view->get_shown_filter_text() : view->get_filter_text()).is_empty()) {
		page_rows_label->set_text(vformat(TTRN("%s row", "%s rows", rows), DataTableGrid::format_count(rows)));
	} else {
		page_rows_label->set_text(vformat(TTRN("%s of %s row", "%s of %s rows", all), DataTableGrid::format_count(rows), DataTableGrid::format_count(all)));
	}
	page_size_label->set_text(vformat(TTR("%d rows per page"), view->get_page_size()));
	page_size_label->set_visible(_is_edit_mode());
}

// A binary layout file

bool FileDataTablesDock::is_binary_file(const Object *p_object) {
	return p_object && p_object->is_class("BinaryRecordFile");
}

void FileDataTablesDock::_reload_binary(OpenFile &p_file) {
	// The old tables and their history belong to the old layout: both go, the records are read with the new one.
	const Ref<FileDataTable> shown = p_file.tables.has(p_file.table_id) ? p_file.tables[p_file.table_id] : Ref<FileDataTable>();
	if (shown.is_valid()) {
		if (shown->get_table()->is_connected(SNAME("changed"), callable_mp(this, &FileDataTablesDock::_queue_update))) {
			shown->get_table()->disconnect_changed(callable_mp(this, &FileDataTablesDock::_queue_update));
		}
		if (grid->get_table() == shown->get_table()) {
			grid->set_source(Ref<FileDataTable>());
		}
	}
	p_file.tables.clear();
	p_file.table_id = String();
	EditorDataDocument::release_history(p_file.history_id);
	p_file.history_id = EditorDataDocument::create_history_id(); // No document: the dock owns the history of a binary file.
	p_file.too_large = FileAccess::exists(_get_path(p_file)) && int64_t(FileAccess::get_size(_get_path(p_file))) > EditorDataDocument::get_max_file_size("Binary");
	p_file.binary_read = false;
	p_file.binary_error = String();
	p_file.binary_saved.clear();
	p_file.locations.clear();
	const Ref<Resource> binary_layout = p_file.binary->call(SNAME("get_layout"));
	const Ref<EditorDataFormat> binary_format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format("Binary") : Ref<EditorDataFormat>();
	if (!p_file.too_large && binary_layout.is_valid() && binary_format.is_valid()) {
		_stamp_binary(p_file);
		const Ref<DataResult> result = binary_format->read_file(_get_path(p_file), Ref<Resource>(), binary_layout);
		if (result.is_valid() && result->is_ok() && result->get_value().get_type() == Variant::ARRAY) {
			p_file.binary_saved = Array(result->get_value()).duplicate(true);
			p_file.binary_read = true;
			const Ref<FileDataTable> binary_table = FileDataTable::create_binary(p_file.binary, p_file.binary_saved);
			if (binary_table.is_valid()) {
				p_file.locations.push_back(binary_table->get_location());
				_open_table(p_file, binary_table->get_location(), binary_table);
			}
		} else {
			p_file.binary_error = result.is_valid() ? result->get_error_message() : String("The file cannot be read with this layout.");
		}
	}
	message = String();
	_queue_update();
}

void FileDataTablesDock::_stamp_binary(OpenFile &p_file) {
	const String path = _get_path(p_file);
	const bool exists = !path.is_empty() && FileAccess::exists(path);
	p_file.binary_time = exists ? FileAccess::get_modified_time(path) : 0;
	p_file.binary_size = exists ? int64_t(FileAccess::get_size(path)) : -1;
}

bool FileDataTablesDock::_is_binary_changed_on_disk(const OpenFile &p_file) {
	const String path = _get_path(p_file);
	if (!p_file.binary_read || path.is_empty()) {
		return false;
	}
	const bool exists = FileAccess::exists(path);
	return (exists ? int64_t(FileAccess::get_size(path)) : -1) != p_file.binary_size || (exists ? FileAccess::get_modified_time(path) : 0) != p_file.binary_time;
}

bool FileDataTablesDock::_is_binary_modified(const OpenFile &p_file) const {
	if (p_file.binary.is_null() || !p_file.binary_read || !p_file.tables.has(p_file.table_id)) {
		return false;
	}
	const Ref<FileDataTable> shown = p_file.tables[p_file.table_id];
	return shown.is_valid() && shown->get_binary_records() != p_file.binary_saved; // Undo back to the saved records is unmodified.
}

String FileDataTablesDock::_save_binary(OpenFile &p_file) {
	const Ref<FileDataTable> shown = p_file.tables.has(p_file.table_id) ? p_file.tables[p_file.table_id] : Ref<FileDataTable>();
	const Ref<Resource> binary_layout = p_file.binary->call(SNAME("get_layout"));
	const Ref<EditorDataFormat> binary_format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format("Binary") : Ref<EditorDataFormat>();
	if (shown.is_null() || !p_file.binary_read) {
		return binary_layout.is_null() ? TTR("The file has no BinaryLayout.") : p_file.binary_error;
	}
	if (binary_format.is_null()) {
		return TTR("The file has no BinaryLayout.");
	}
	if (_is_binary_changed_on_disk(p_file)) {
		return TTR("The file changed on disk since it was read; saving would overwrite that change. Undo the edits to read it again.");
	}
	const Ref<DataResult> result = binary_format->write_file(_get_path(p_file), shown->get_binary_records(), Ref<Resource>(), binary_layout);
	if (result.is_null() || !result->is_ok()) {
		return result.is_valid() && !result->get_error_message().is_empty() ? result->get_error_message() : String("The records cannot be written.");
	}
	p_file.binary_saved = shown->get_binary_records().duplicate(true);
	_stamp_binary(p_file);
	return String();
}

void FileDataTablesDock::edit_binary(const Ref<Resource> &p_file) {
	if (!is_binary_file(p_file.ptr())) {
		return;
	}
	elsewhere_path = String();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (_is_same_file(open_files[idx].binary, p_file)) {
			current = idx;
			_queue_update();
			return;
		}
	}
	open_files.push_back(OpenFile());
	OpenFile &file = open_files[open_files.size() - 1];
	file.binary = p_file;
	file.listed_path = p_file->get_path();
	file.history_id = EditorDataDocument::acquire_history(p_file);
	_reload_binary(file);
	p_file->connect_changed(callable_mp(this, &FileDataTablesDock::_resource_changed));
	current = open_files.size() - 1;
	_queue_update();
}

void FileDataTablesDock::save_binary_files() {
	grid->finish_cell_edit(); // Save takes the open cell.
	for (OpenFile &file : open_files) {
		_save_paged(file);
		if (!_is_binary_modified(file)) {
			continue;
		}
		const String error = _save_binary(file);
		if (!error.is_empty()) {
			_set_message(vformat(TTR("Could not save %s: %s"), _get_path(file).get_file(), error));
			_print_save_error(file, vformat(TTR("\"%s\" was not saved: %s"), _get_path(file), error));
			continue; // The edits stay; the next save tries again.
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(_get_path(file));
		}
	}
	_queue_update();
}

void FileDataTablesDock::save_all() {
	if (EditorDataDocument::is_quitting()) {
		return; // Quitting without saving drops the pending changes.
	}
	EditorDataDocument::save_all();
	if (singleton) {
		singleton->save_binary_files();
	}
}

PackedStringArray FileDataTablesDock::get_unsaved_binary_paths() const {
	PackedStringArray paths;
	for (const OpenFile &file : open_files) {
		if (_is_binary_modified(file) || _is_paged_modified(file)) {
			paths.push_back(_get_path(file));
		}
	}
	return paths;
}

void FileDataTablesDock::show_opened_elsewhere(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return;
	}
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].file.ptr() == p_resource.ptr()) {
			edit(open_files[idx].file); // Listed here too: shown with its own state.
			return;
		}
	}
	_show_elsewhere(p_resource->get_path());
}

void FileDataTablesDock::_show_elsewhere(const String &p_path) {
	if (_is_paged_text_path(p_path)) {
		_open_paged_text(p_path);
		return;
	}
	current = -1;
	elsewhere_path = p_path;
	message = String();
	if (EditorDataDocument::is_above_document_limit(p_path) && !oversize_paths.has(p_path)) {
		oversize_paths.push_back(p_path);
	}
	_queue_update();
}

void FileDataTablesDock::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	const Ref<FileDataTable> shown = file.tables.has(file.table_id) ? file.tables[file.table_id] : Ref<FileDataTable>();
	if (shown.is_valid() && shown->get_table()->is_connected(SNAME("changed"), callable_mp(this, &FileDataTablesDock::_queue_update))) {
		shown->get_table()->disconnect_changed(callable_mp(this, &FileDataTablesDock::_queue_update));
	}
	const Ref<Resource> resource = _get_resource(file);
	if (resource->is_connected(SNAME("changed"), callable_mp(this, &FileDataTablesDock::_resource_changed))) {
		resource->disconnect_changed(callable_mp(this, &FileDataTablesDock::_resource_changed));
	}
	if (file.document.is_valid() && file.document->is_connected(SNAME("mode_changed"), callable_mp(this, &FileDataTablesDock::_document_changed))) {
		file.document->disconnect(SNAME("mode_changed"), callable_mp(this, &FileDataTablesDock::_document_changed));
		file.document->disconnect(SNAME("text_changed"), callable_mp(this, &FileDataTablesDock::_queue_update));
		file.document->disconnect(SNAME("reloaded"), callable_mp(this, &FileDataTablesDock::_document_reloaded));
		file.document->disconnect(SNAME("flush_requested"), callable_mp(static_cast<DataTableGrid *>(grid), &DataTableGrid::finish_cell_edit));
		file.document->disconnect(SNAME("saved"), callable_mp(this, &FileDataTablesDock::_document_saved));
		file.document->disconnect(SNAME("unsaved_changed"), callable_mp(this, &FileDataTablesDock::_queue_update));
	}
	EditorDataDocument::release_history(file.history_id);
	if (grid->get_table() == (shown.is_valid() ? shown->get_table() : Ref<DataTable>())) {
		grid->set_source(Ref<FileDataTable>());
	}
	_release_paged(file);
	open_files.remove_at(p_index);
	if (current > p_index || current >= (int)open_files.size()) {
		current--; // The shown file stays shown.
	}
	_queue_update();
}

// Lists

void FileDataTablesDock::_update_files() {
	files_tree->clear();
	files_tree->create_item();
	const Color small_color = files_tree->get_theme_color(SNAME("text_dim"), SNAME("FileData"));
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		const OpenFile &file = open_files[idx];
		const String path = _get_path(file);
		const String name = _get_title(file);
		if (!file_filter.is_empty() && !name.containsn(file_filter)) {
			continue;
		}
		const bool unsaved = (file.document.is_valid() && file.document->is_unsaved()) || _is_binary_modified(file) || _is_paged_modified(file);
		const String text = FileDataNameList::get_file_text(name, unsaved);
		TreeItem *item = files_tree->add_row(file.too_large ? vformat(TTR("%s (too large)"), text) : text, file.paged.is_valid() ? String::humanize_size(_is_paged_text(file) ? (FileAccess::exists(path) ? int64_t(FileAccess::get_size(path)) : 0) : int64_t(file.paged->call(SNAME("get_file_size")))) : path.get_base_dir());
		const bool has_class_icon = EditorDataDocument::is_table_resource(file.file.ptr()) && EditorNode::get_singleton();
		item->set_icon(0, has_class_icon ? EditorNode::get_singleton()->get_object_icon(file.file.ptr()) : _get_kind_icon(path.get_extension().to_lower()));
		item->set_custom_color(1, small_color);
		item->set_tooltip_text(0, path);
		item->set_tooltip_text(1, path);
		item->set_metadata(0, (int)idx);
		if ((int)idx == current) {
			item->select(0);
		}
	}
	// Files above the document limit are listed too, behind the others (#879). One that got smaller is selected anew.
	for (int i = oversize_paths.size() - 1; i >= 0; i--) {
		if (!EditorDataDocument::is_above_document_limit(oversize_paths[i])) {
			oversize_paths.remove_at(i);
		}
	}
	for (const String &path : oversize_paths) {
		if (!file_filter.is_empty() && !path.get_file().containsn(file_filter)) {
			continue;
		}
		TreeItem *item = files_tree->add_row(vformat(TTR("%s (too large)"), path.get_file()), path.get_base_dir());
		item->set_icon(0, _get_kind_icon(path.get_extension().to_lower()));
		item->set_custom_color(0, small_color);
		item->set_custom_color(1, small_color);
		item->set_tooltip_text(0, path);
		item->set_tooltip_text(1, path);
		item->set_metadata(0, path);
		if (current < 0 && path == elsewhere_path) {
			item->select(0);
		}
	}
	const bool empty = open_files.is_empty() && oversize_paths.is_empty();
	files_tree->set_visible(!empty);
	files_empty_label->set_visible(empty);
}

void FileDataTablesDock::_update_tables() {
	tables_tree->clear();
	tables_tree->create_item();
	const OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	const Color small_color = tables_tree->get_theme_color(SNAME("text_dim"), SNAME("FileData"));
	const String base_name = _get_title(*file).get_basename();
	for (const FileDataTable::Location &location : file->locations) {
		const String name = location.name.is_empty() ? base_name : location.name;
		if (!table_filter.is_empty() && !name.containsn(table_filter)) {
			continue;
		}
		const String id = _table_id(location);
		const bool paged = file->view.is_valid(); // The table is one page: the rows of the whole file count.
		const int rows = !paged && file->tables.has(id) && file->tables[id].is_valid() && !file->tables[id]->is_stale() ? file->tables[id]->get_row_count() : location.row_count;
		TreeItem *item = tables_tree->add_row(name, paged && file->view->get_state() == DataTableView::STATE_INDEXING ? String(U"\u2026") : paged ? DataTableGrid::format_count(rows)
																																				  : vformat(TTRN("%s row", "%s rows", rows), DataTableGrid::format_count(rows)));
		item->set_icon(0, _get_kind_icon("table"));
		item->set_custom_color(1, small_color);
		item->set_tooltip_text(0, name);
		item->set_metadata(0, id);
		if (id == file->table_id) {
			item->select(0);
		}
	}
}

Ref<Texture2D> FileDataTablesDock::_get_kind_icon(const String &p_kind) {
	if (kind_icons.has(p_kind)) {
		return kind_icons[p_kind];
	}
	// The mock-up marks a file kind with a small rounded square in the color of its format; the colors are theme items.
	const String key = p_kind == "yml" ? String("yaml") : (p_kind == "tsv" ? String("csv") : (p_kind == "bin" ? String() : p_kind));
	const StringName color_name = StringName("file_" + (key.is_empty() ? String("binary") : key));
	Color color = get_theme_color(color_name, SNAME("FileData"));
	const int size = MAX(get_theme_constant(SNAME("kind_mark_size"), SNAME("FileData")), 4);
	const int radius = CLAMP(get_theme_constant(SNAME("kind_mark_radius"), SNAME("FileData")), 0, size / 2);
	Ref<Image> image = Image::create_empty(size, size, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			// The corners: distance to the nearest corner circle.
			const int cx = x < radius ? radius : (x >= size - radius ? size - radius - 1 : x);
			const int cy = y < radius ? radius : (y >= size - radius ? size - radius - 1 : y);
			const float distance = Vector2(x - cx, y - cy).length();
			Color pixel = color;
			pixel.a = CLAMP(radius + 0.5f - distance, 0.0f, 1.0f);
			image->set_pixel(x, y, pixel);
		}
	}
	const Ref<Texture2D> icon = ImageTexture::create_from_image(image);
	kind_icons[p_kind] = icon;
	return icon;
}

void FileDataTablesDock::_files_selected() {
	if (updating) {
		return;
	}
	const TreeItem *item = files_tree->get_selected();
	if (item) {
		const Variant file = item->get_metadata(0);
		if (file.get_type() == Variant::STRING) {
			_show_elsewhere(file);
			return;
		}
		current = file;
		elsewhere_path = String();
		message = String();
		_queue_update();
	}
}

void FileDataTablesDock::_tables_selected() {
	if (updating) {
		return;
	}
	const TreeItem *item = tables_tree->get_selected();
	OpenFile *file = _get_file();
	if (!item || !file) {
		return;
	}
	const String id = item->get_metadata(0);
	for (const FileDataTable::Location &location : file->locations) {
		if (_table_id(location) == id) {
			_open_table(*file, location);
			break;
		}
	}
	message = String();
	grid->set_filter_text(String());
	_queue_update();
}

void FileDataTablesDock::_files_menu_requested(const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button != (int)MouseButton::RIGHT || !files_tree->get_selected()) {
		return;
	}
	file_menu->set_position(files_tree->get_screen_position() + p_position);
	file_menu->reset_size();
	file_menu->popup();
}

void FileDataTablesDock::_tables_menu_requested(const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button != (int)MouseButton::RIGHT || !tables_tree->get_selected()) {
		return;
	}
	table_menu->set_item_disabled(table_menu->get_item_index(TABLE_MENU_CREATE_LAYOUT), !layout_button->is_visible());
	table_menu->set_item_disabled(table_menu->get_item_index(TABLE_MENU_SAVE_POT), !Object::cast_to<TextLocalizationCatalog>(_get_catalog().ptr()));
	table_menu->set_position(tables_tree->get_screen_position() + p_position);
	table_menu->reset_size();
	table_menu->popup();
}

void FileDataTablesDock::_file_menu_id_pressed(int p_id) {
	const OpenFile *file = _get_file();
	const String path = file ? _get_path(*file) : elsewhere_path;
	if (path.is_empty() && !file) {
		return;
	}
	switch (p_id) {
		case FILE_MENU_SHOW_IN_FILESYSTEM:
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->navigate_to_path(path);
			}
			break;
		case FILE_MENU_COPY_PATH:
			DisplayServer::get_singleton()->clipboard_set(path);
			break;
		case FILE_MENU_CLOSE:
			if (!file) {
				oversize_paths.erase(path);
				elsewhere_path = String();
				_queue_update();
				break;
			}
			if (file->document.is_valid() || file->paged.is_valid()) {
				grid->finish_cell_edit(); // An open cell edit may be the only change.
			}
			if (_is_binary_modified(*file) || _is_paged_modified(*file) || (file->document.is_valid() && file->document->loses_edits_on_close())) {
				_set_message(TTR("Save or undo the edits of this file before it is closed."));
				break;
			}
			_close_file(current);
			break;
	}
}

void FileDataTablesDock::_table_menu_id_pressed(int p_id) {
	const TreeItem *item = tables_tree->get_selected();
	switch (p_id) {
		case TABLE_MENU_CREATE_LAYOUT:
			_create_layout_requested();
			break;
		case TABLE_MENU_COPY_NAME:
			if (item) {
				DisplayServer::get_singleton()->clipboard_set(item->get_text(0));
			}
			break;
		case TABLE_MENU_SAVE_POT:
			if (_get_catalog().is_valid()) {
				pot_dialog->set_current_path(_get_path(*_get_file()).get_slice("::", 0).get_basename() + ".pot");
				pot_dialog->popup_file_dialog();
			}
			break;
	}
}

void FileDataTablesDock::_files_filter_changed(const String &p_text) {
	file_filter = p_text;
	_update_files();
}

void FileDataTablesDock::_tables_filter_changed(const String &p_text) {
	table_filter = p_text;
	_update_tables();
}

void FileDataTablesDock::_rows_filter_changed(const String &p_text) {
	if (_get_view().is_valid()) {
		filter_timer->start(); // The whole file, not only the page.
		return;
	}
	grid->set_filter_text(p_text);
	_update_toolbar();
}

// The table

void FileDataTablesDock::_show_empty(const String &p_text, const String &p_hint, bool p_first_column) {
	empty_label->set_text(p_text);
	empty_label->set_theme_type_variation(SNAME("FileDataLabel"));
	empty_hint_label->set_text(p_hint);
	empty_hint_label->set_visible(!p_hint.is_empty());
	first_column_button->set_visible(p_first_column);
}

void FileDataTablesDock::_validate() {
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	issue_count = 0;
	translation_text = String();
	if (!file || table.is_null() || file->paged.is_valid()) {
		return;
	}
	if (_get_catalog().is_valid() || file->imported_translation || is_translation_csv(table)) {
		_validate_translation();
		return;
	}
	const Vector<FileDataTable::CellIssue> issues = find_misfits(table->get_table(), file->layout);
	table->set_issues(issues);
	issue_count = issues.size();
}

static Vector<String> _get_header(const Ref<FileDataTable> &p_table) {
	Vector<String> header;
	for (int column = 0; column < p_table->get_column_count(); column++) {
		header.push_back(p_table->get_column_name(column));
	}
	return header;
}

bool FileDataTablesDock::is_translation_csv(const Ref<FileDataTable> &p_table) {
	if (p_table.is_null() || !p_table->is_csv()) {
		return false;
	}
	CSVText::TranslationHeader roles;
	CSVText::check_translation_header(_get_header(p_table), roles);
	return roles.is_translation_table();
}

// Missing translations are gaps, counted per locale, not issues (#346).
void FileDataTablesDock::_validate_translation() {
	const Ref<FileDataTable> table = _get_table();
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const auto text = [&](int p_row, int p_column) {
		return p_column >= 0 && table->has_cell(p_row, p_column) ? String(table->get_cell(p_row, p_column)) : String();
	};
	Vector<FileDataTable::CellIssue> issues;
	PackedStringArray problems; // Without a cell.
	LocalVector<int> locale_columns;
	LocalVector<int> key_rows; // The rows whose translations can be missing.
	if (catalog.is_valid()) {
		for (const String &locale : catalog->get_locales()) {
			locale_columns.push_back(table->find_column(locale));
		}
		const int key_column = table->find_column(SNAME("key"));
		LocalVector<int> row_forms;
		String error;
		catalog->check_data_table(table->get_table(), row_forms, error);
		for (uint32_t row = 0; row < row_forms.size(); row++) {
			if (row_forms[row] == 0) {
				key_rows.push_back(row);
			}
			for (int column = 0; row_forms[row] < 0 && column < table->get_column_count(); column++) {
				if (!text(row, column).is_empty()) {
					issues.push_back({ int(row), key_column, TTR("A row without a key is not saved.") });
					break;
				}
			}
		}
		problems = catalog->validate(false)->get_warnings();
	} else {
		CSVText::TranslationHeader roles;
		CSVText::check_translation_header(_get_header(table), roles, &problems);
		for (const KeyValue<int, String> &kv : roles.locale_columns) {
			locale_columns.push_back(kv.key);
		}
		HashSet<String> ids;
		for (int row = 0; roles.has_known_language && row < table->get_row_count(); row++) {
			// Rows without a key are empty or further plural forms (a locale may have fewer forms).
			const String key = text(row, 0);
			if (key.is_empty() || key.to_lower() == "?pluralrule") {
				continue;
			}
			key_rows.push_back(row);
			const String id = text(row, roles.context_column) + String::chr(4) + key;
			if (ids.has(id)) {
				issues.push_back({ row, 0, vformat(TTR("The key \"%s\" is used twice."), key) });
			}
			ids.insert(id);
		}
	}
	issue_count = problems.size() + issues.size();
	PackedStringArray missing_texts;
	for (const int column : locale_columns) {
		if (column < 0) {
			continue;
		}
		int missing = 0;
		for (const int row : key_rows) {
			if (text(row, column).is_empty()) {
				issues.push_back({ row, column, String(), true });
				missing++;
			}
		}
		missing_texts.push_back(LocalizationCatalogSummary::get_missing_text(table->get_column_name(column), missing));
	}
	table->set_issues(issues);
	PackedStringArray parts;
	parts.push_back(vformat(TTR("%d keys, %d locales"), key_rows.size(), locale_columns.size()));
	if (!missing_texts.is_empty()) {
		parts.push_back(vformat(TTR("Missing translations: %s"), String(", ").join(missing_texts)));
	}
	parts.push_back(LocalizationCatalogSummary::get_issue_text(issue_count, problems.is_empty() ? TTR("hover a marked cell") : problems[0]));
	translation_text = String(U" · ").join(parts);
}

void FileDataTablesDock::_update_grid() {
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	const Ref<DataTable> shown = table.is_valid() ? table->get_table() : Ref<DataTable>();
	if (grid->get_table() != shown) {
		grid->set_source(table);
	}
	const Ref<DataTableView> view = _get_view();
	grid->set_view(view);
	grid->set_row_number_offset(view.is_valid() ? view->get_page() * view->get_page_size() : 0);
	const String absent = view.is_valid() ? String(BLANK) : String();
	if (grid->get_absent_text() != absent) {
		grid->set_absent_text(absent);
	}
	if (view.is_valid() && table.is_valid()) {
		// The arrow and the rows of the grid are those of the view: while it sorts, or after a sort that was cancelled or failed,
		// the old ones.
		grid->set_sort_order(view->is_loading() ? view->get_shown_sort_order() : view->get_sort_order());
		grid->set_sort_column(view->is_loading() ? view->get_shown_sort_column() : view->get_sort_column());
	}
	const bool edit = _is_edit_mode() && !(file && _is_job_running(*file)) && !(view.is_valid() && view->is_loading()); // The view takes no edit while its file is read or written.
	const bool text_pages = table.is_valid() && table->is_text_view();
	grid->set_editable(edit && table.is_valid());
	const bool catalog = _get_catalog().is_valid(); // Its locales and notes are edited in the menu of the dock.
	grid->set_column_edit(edit && !catalog && !text_pages && !(file && file->binary.is_valid()) ? (DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE | DataTableGrid::COLUMN_PERMISSION_RESIZE) : DataTableGrid::COLUMN_PERMISSION_RESIZE);
	PackedStringArray suffixes;
	for (int column = 0; table.is_valid() && column < table->get_column_count(); column++) {
		grid->set_column_editable(column, !table->is_column_read_only(column));
		if (catalog) {
			suffixes.push_back(String()); // Every column is text.
			continue;
		}
		if (view.is_valid() && table->get_column_type(column) == Variant::NIL) {
			suffixes.push_back(text_pages ? String() : TTR("not readable")); // A column of a JSON list without a value or with several types.
			continue;
		}
		const String kind = view.is_valid() ? String() : table->get_column_kind(column);
		if (!kind.is_empty()) {
			suffixes.push_back(kind); // The word of the format for its own values.
			continue;
		}
		const Ref<DataLayoutColumn> layout_column = file && file->layout.is_valid() ? file->layout->get_column(String(table->get_column_name(column))) : Ref<DataLayoutColumn>();
		suffixes.push_back(layout_column.is_valid() ? get_type_suffix(layout_column->get_value_type(), layout_column->get_effective_kind()) : get_type_suffix(table->get_column_type(column), DataLayoutColumn::KIND_NONE));
	}
	grid->set_title_suffixes(suffixes);
	// The columns share the full width (`tables-dock-view.png`), as in the SQLite dock.
	for (int column = 0; table.is_valid() && column < table->get_column_count(); column++) {
		grid->set_column_expand(column, true);
	}

	if (view.is_valid() && view->get_row_count() == 0 && _get_paged_row_count(view) > 0) {
		// The page bar stays and counts `0 of 1,000,000 rows`.
		grid->set_visible(false);
		empty_box->set_visible(true);
		_show_empty(TTR("No row matches the filter."), String(), false);
		empty_label->set_theme_type_variation(SNAME("FileDataDimLabel"));
		return;
	}
	if (table.is_valid()) {
		grid->set_visible(true);
		empty_box->set_visible(false);
		return;
	}
	grid->set_visible(false);
	empty_box->set_visible(true);
	if (!file && !elsewhere_path.is_empty() && EditorDataDocument::is_above_document_limit(elsewhere_path)) {
		const int64_t size = FileAccess::get_size(elsewhere_path);
		_show_empty(vformat(TTR("%s is too large to show here (%s)."), elsewhere_path.get_file(), String::humanize_size(size)), EditorDataDocument::get_too_large_hint(EditorDataDocument::get_limit_format_of_path(elsewhere_path), size), false);
		return;
	}
	if (!file && !elsewhere_path.is_empty()) {
		_show_empty(vformat(TTR("%s opened in the Tree dock."), elsewhere_path.get_file()), TTR("It holds no table to show here. Select a file in the Files list to show its tables."), false);
		return;
	}
	if (!file) {
		_show_empty(TTR("No data file open"), TTR("Select a JSON, CSV, INI, XML, YAML, TOML, TOON or RON file that holds a table, or a localization catalog, in the FileSystem dock. It shows here."), false);
		return;
	}
	if (file->paged.is_valid()) {
		_show_empty(String(), String(), false); // The red bar says why.
		return;
	}
	if (file->too_large) {
		const String path = _get_path(*file);
		const int64_t size = file->binary.is_valid() || (path.is_resource_file() && FileAccess::exists(path)) ? FileAccess::get_size(path) : int64_t(EditorDataDocument::get_text_of(file->file.ptr()).utf8().length());
		const String format = file->binary.is_valid() ? String("Binary") : EditorDataDocument::get_limit_format_of(file->file);
		_show_empty(vformat(TTR("This file is too large to show here (%s)."), String::humanize_size(size)), EditorDataDocument::get_too_large_hint(format, size), false);
		return;
	}
	if (file->binary.is_valid()) {
		const String size = String::humanize_size(int64_t(file->binary->call(SNAME("get_file_size"))));
		if (Ref<Resource>(file->binary->call(SNAME("get_layout"))).is_null()) {
			_show_empty(vformat(TTR("A binary file of %s."), size), vformat(TTR("Its records need a BinaryLayout: save one next to it as %s, or load one with the Layout menu."), _get_path(*file).get_file().get_basename() + "_binary_layout.tres"), false);
		} else {
			_show_empty(vformat(TTR("The BinaryLayout does not read this file (%s)."), size), file->binary_error + "\n" + TTR("Load the layout the file was written with."), false);
		}
		return;
	}
	String hint;
	bool first_column = false;
	const String reason = get_no_table_reason(file->file, hint, first_column);
	_show_empty(reason, hint, first_column);
}

void FileDataTablesDock::_update_toolbar() {
	OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	const bool edit = _is_edit_mode();
	const bool has_table = table.is_valid();
	const ObjectID document_id = file && file->document.is_valid() ? file->document->get_instance_id() : ObjectID();
	if (document_id != shown_document || (file && !mode_switch->get_document().is_valid())) {
		shown_document = document_id;
		mode_switch->set_document(file ? file->document : Ref<EditorDataDocument>(), EditorDataDocument::tables_dock());
	}
	const bool binary = file && file->binary.is_valid();
	const bool paged = file && file->paged.is_valid();
	const bool job_runs = paged && _is_job_running(*file);
	const bool busy = job_runs || (paged && file->view.is_valid() && file->view->is_loading());
	mode_switch->set_unavailable(job_runs ? TTR("Wait for the end, or press Cancel.") : String());
	if (paged) {
		const String &note = file->view.is_null() ? file->paged_error : file->view_only;
		mode_switch->set_owner_mode(callable_mp(this, &FileDataTablesDock::_paged_mode_changed), edit, note);
	} else {
		mode_switch->set_owner_mode(Callable());
	}
	mode_switch->set_visible(!binary);
	const ObjectID view_id = paged && file->view.is_valid() ? file->view->get_instance_id() : ObjectID();
	if (view_id != shown_view) {
		shown_view = view_id;
		filter_timer->stop();
		rows_filter_edit->set_text(view_id.is_valid() ? (file->filter_waits ? file->waiting_filter : file->view->get_filter_text()) : grid->get_filter_text());
	}
	rows_filter_edit->set_placeholder(paged ? TTR("Filter the whole file") : TTR("Filter rows"));
	rows_filter_edit->set_right_icon(paged ? get_editor_theme_icon(SNAME("Search")) : Ref<Texture2D>());
	rows_filter_edit->set_custom_minimum_size(Size2(paged ? 190 : 150, 0) * EDSCALE); // Room for the text and the magnifier.
	rows_filter_edit->set_editable(!paged || (file->view.is_valid() && !job_runs && file->view->get_state() != DataTableView::STATE_ERROR));
	const int selected_rows = grid->get_selected_row_count();
	const bool sorted = grid->get_sort_column() != DataTableGrid::SORT_COLUMN_NONE;
	const bool filtered = !grid->get_filter_text().is_empty();
	add_row_button->set_disabled(!edit || !has_table);
	duplicate_button->set_disabled(!edit || selected_rows == 0);
	delete_button->set_disabled(!edit || selected_rows == 0);
	row_up_button->set_disabled(!edit || selected_rows == 0 || sorted);
	row_down_button->set_disabled(!edit || selected_rows == 0 || sorted);
	add_column_button->set_disabled(!edit || !has_table || binary); // The layout gives the columns of a binary file.
	const bool catalog = _get_catalog().is_valid();
	add_column_button->set_text(String(U"+ ") + (catalog ? TTR("Locale...") : TTR("Column")));
	add_column_button->set_tooltip_text(catalog ? TTR("Pick a language and optionally a script and country; the locale becomes a column. Right-click a column title for the other column actions.") : TTR("Add a column after the selected one."));
	const bool text_pages = has_table && table->is_text_view();
	if (text_pages) {
		const String format = EditorDataDocument::get_limit_format_of_path(_get_path(*file));
		add_column_button->set_tooltip_text(vformat(TTR("Columns of a file above %d MiB cannot be changed."), EditorDataDocument::get_max_file_size(format) / (1024 * 1024)));
	}
	column_left_button->set_disabled(!edit || binary || catalog || grid->get_selected_cell().x <= 0);
	column_right_button->set_disabled(!edit || !has_table || binary || catalog || grid->get_selected_cell().x < 0 || grid->get_selected_cell().x >= table->get_column_count() - 1);
	apply_sort_button->set_disabled(!edit || !sorted || filtered);
	undo_button->set_disabled(!edit || !_has_step(file, false));
	redo_button->set_disabled(!edit || !_has_step(file, true));
	layout_button->set_disabled(!file);
	// The columns of a translation are text, a resource types its own.
	layout_button->set_visible(!file || !(EditorDataDocument::is_table_resource(file->file.ptr()) || file->imported_translation || is_translation_csv(table)));
	String layout_name = TTR("none");
	if (binary) {
		const String binary_layout = file->binary->call(SNAME("get_layout_path"));
		layout_name = binary_layout.is_empty() ? layout_name : binary_layout.get_file().get_basename().trim_suffix("_binary_layout");
	} else if (file && file->layout.is_valid()) {
		layout_name = file->layout_path.is_empty() ? TTR("unsaved") : file->layout_path.get_file().get_basename().trim_suffix("_data_layout");
	}
	layout_button->set_text(vformat(TTR("Layout: %s"), layout_name));

	// The edit mode adds the buttons that change the file; the view mode adds the row filter.
	for (Button *button : { row_up_button, row_down_button, column_left_button, column_right_button, apply_sort_button }) {
		button->set_visible(edit);
	}
	column_left_button->set_visible(edit && !catalog);
	column_right_button->set_visible(edit && !catalog);
	for (int i = 1; i <= 3; i++) {
		separators[i]->set_visible(edit);
	}
	separators[4]->set_visible(!edit);
	rows_filter_edit->set_visible(!edit || paged); // Set once: a field that is hidden loses the focus.
	if (edit && !grid->get_filter_text().is_empty()) {
		rows_filter_edit->clear();
		grid->set_filter_text(String());
	}
	if (paged) {
		// View Mode has the modes and the filter, Edit Mode adds the rows and the columns; no layout, the file knows its types.
		for (Button *button : { add_row_button, duplicate_button, delete_button, add_column_button }) {
			button->set_visible(edit);
			button->set_disabled(!edit || !has_table || busy || (selected_rows == 0 && (button == duplicate_button || button == delete_button)) || (text_pages && button == add_column_button));
		}
		for (Button *button : { row_up_button, row_down_button, column_left_button, column_right_button, apply_sort_button, undo_button, redo_button }) {
			button->set_visible(false);
		}
		for (int i = 0; i < separators.size(); i++) {
			separators[i]->set_visible(edit && i < 2);
		}
		layout_button->set_visible(false);
	} else {
		for (Button *button : { add_row_button, duplicate_button, delete_button, add_column_button, undo_button, redo_button }) {
			button->set_visible(true);
		}
		separators[0]->set_visible(true);
	}
	status_bar->set_visible((!paged || edit) && !busy);
	notice_bar->set_visible(file && has_table && !edit && !paged);
	if (file && EditorDataDocument::is_table_resource(file->file.ptr())) {
		notice_label->set_text(vformat(TTR("View Mode: this table shows %s read-only. Switch to Edit Mode to change it."), _get_title(*file)));
	} else if (file) {
		notice_label->set_text(vformat(TTR("View Mode: this table mirrors %s. Edit the file in the script editor, or switch to Edit Mode."), _get_path(*file).get_file()));
	}
}

void FileDataTablesDock::_update_status() {
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (file) {
		parts.push_back(_get_title(*file));
		if (table.is_valid() && file->paged.is_null()) {
			const FileDataTable::Location &location = table->get_location();
			parts.push_back(location.name.is_empty() ? _get_title(*file).get_basename() : location.name);
			parts.push_back(vformat(TTRN("%s row", "%s rows", table->get_row_count()), DataTableGrid::format_count(table->get_row_count())));
			if (!_is_edit_mode()) {
				parts.push_back(TTR("read-only"));
			}
		}
	}
	status_label->set_text(String(U" · ").join(parts));
	PackedStringArray right;
	if (!translation_text.is_empty()) {
		right.push_back(translation_text);
	} else if (issue_count > 0) {
		right.push_back(vformat(TTRN("%d cell does not fit its type", "%d cells do not fit their type", issue_count), issue_count));
	}
	if (file && file->view.is_valid()) {
		const String changes = _describe_changes(_count_changes(file->view));
		if (!changes.is_empty()) {
			right.push_back(changes);
		}
	}
	if (table.is_valid() && _is_edit_mode() && EditorDataDocument::is_text_resource(file->file.ptr())) {
		right.push_back(TTR("Locked while this file is open in the script editor."));
	}
	status_issues_label->set_text(String(U" · ").join(right));
}

void FileDataTablesDock::_update() {
	update_queued = false;
	OpenFile *file = _get_file();
	update_hidden = is_inside_tree() && !is_visible_in_tree();
	if (update_hidden) {
		if (file && !file->too_large && file->file.is_valid()) {
			EditorDataDocument::push_text(file->file); // An undo step of a table can run from the Script tab.
		}
		return;
	}
	updating = true;
	if (file && file->too_large && file->document.is_valid() && !file->document->is_unsaved() && _is_paged_text_path(_get_path(*file))) {
		const String path = _get_path(*file);
		_close_file(current);
		_open_paged_text(path); // It grew above the limit: from now on in pages.
		file = _get_file();
	}
	if (file && file->too_large) {
		file = nullptr; // Listed with its notice only (_update_grid()).
	}
	if (file && file->binary.is_valid() && !_is_binary_modified(*file) && _is_binary_changed_on_disk(*file)) {
		_reload_binary(*file); // Written again on disk (Serialize As): its new records, nothing of the old view to keep.
	}
	if (file && file->paged.is_valid() && _is_binary_changed_on_disk(*file) && !_is_paged_modified(*file) && !_is_job_running(*file)) {
		_open_paged(*file); // Written again on disk (Serialize As, another program): its new records.
	}
	if (file && file->paged.is_valid()) {
		if (file->view.is_valid() && file->view->get_state() == DataTableView::STATE_ERROR && file->view_only.is_empty()) {
			file->view_only = TTR("Fix the line in the text first. The file can only be looked at until then.");
			file->paged_edit = false;
		}
		_apply_waiting(*file);
		for (FileDataTable::Location &location : file->locations) {
			location.row_count = file->view.is_valid() ? _get_paged_row_count(file->view) : 0;
		}
	} else if (file) {
		if (file->binary.is_null()) {
			file->locations = FileDataTable::find(_get_resource(*file));
		} else {
			file->locations.clear();
			const Ref<FileDataTable> binary_table = _get_table();
			if (binary_table.is_valid()) {
				FileDataTable::Location location = binary_table->get_location();
				location.row_count = binary_table->get_row_count();
				file->locations.push_back(location);
			}
		}
		// A table whose last row was removed stays listed: rows can be added again and undo stays reachable.
		const Ref<FileDataTable> table = _get_table();
		if (table.is_valid()) {
			bool listed = false;
			for (const FileDataTable::Location &location : file->locations) {
				listed = listed || _table_id(location) == file->table_id;
			}
			if (!listed) {
				file->locations.push_back(table->get_location());
			}
		} else if (!file->locations.is_empty()) {
			_open_table(*file, file->locations[0]);
		}
		// The table, undo or redo changed the data: show it in the Script tab.
		if (file->file.is_valid()) {
			EditorDataDocument::push_text(file->file);
		}
		const Ref<FileDataTable> shown = _get_table();
		if (shown.is_valid()) {
			const String error = shown->get_last_error_message();
			const Error last = shown->take_last_error();
			if (last != OK) {
				message = error.is_empty() ? TTR("The edit was refused: a key is taken or the file does not accept it.") : error;
			}
		}
	}
	_validate();
	_update_files();
	_update_tables();
	_update_grid();
	_update_toolbar();
	_update_status();
	_update_alert();
	_update_page_bar();
	_update_progress();
	updating = false;
}

// Edits

void FileDataTablesDock::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_cell_edited).bind(p_row, p_column, p_value), true)) {
		return;
	}
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return;
	}
	if (_is_nested_cell(table, p_row, p_column)) {
		_set_message(TTR("A nested value is edited in the Tree dock."));
		return;
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		_set_message(TTR("This cell is read-only."));
		return;
	}
	if (file->paged.is_valid()) {
		_edit_paged_cells({ p_row }, { p_column }, Array{ p_value }, TTR("Edit Cell"));
		return;
	}
	if (!edit_set_cells(file->history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value })) {
		_set_message(TTR("Nothing changed: the cell has this value already."));
	}
}

void FileDataTablesDock::_cell_activated(int p_row, int p_column) {
	const Ref<FileDataTable> table = _get_table();
	if (table.is_valid() && p_row < table->get_row_count() && p_column < table->get_column_count() && !table->get_cell_path(p_row, p_column).is_empty()) {
		_set_message(TTR("A nested value is edited in the Tree dock."));
	}
}

void FileDataTablesDock::_cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message) {
	OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (file && file->paged.is_valid() && table.is_valid()) {
		file->paged_alert = p_message;
		if (p_rows.size() == 1 && p_rows[0] < table->get_row_count() && p_columns[0] < table->get_column_count()) {
			const String refused = vformat(TTR("\"%s\" is no %s."), p_texts[0], Variant::get_type_name(table->get_column_type(p_columns[0])));
			file->paged_alert = refused + " " + (table->has_cell(p_rows[0], p_columns[0]) ? vformat(TTR("The cell keeps %s."), grid->get_shown_text(p_rows[0], p_columns[0])) : TTR("The cell stays empty."));
		}
		_queue_update();
		return;
	}
	_set_message(p_message); // R7: a text that is no value of the column type; the cells keep their values.
}

void FileDataTablesDock::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_cells_pasted).bind(p_rows, p_columns, p_values), true)) {
		return;
	}
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_rows[i] < table->get_row_count() && p_columns[i] < table->get_column_count() && !table->is_cell_read_only(p_rows[i], p_columns[i]) && !_is_nested_cell(table, p_rows[i], p_columns[i])) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (file->paged.is_valid() && !rows.is_empty() && _edit_paged_cells(rows, columns, values, TTR("Paste Cells"))) {
		return;
	}
	if (rows.is_empty() || file->paged.is_valid() || !edit_set_cells(file->history_id, table, rows, columns, values, TTR("Paste Cells"))) {
		_set_message(TTR("Nothing changed: the cells have these values already, or are read-only."));
	}
}

void FileDataTablesDock::_cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button != (int)MouseButton::RIGHT || !_is_edit_mode()) {
		return;
	}
	if (!grid->is_row_selected(p_row)) {
		grid->select_row(p_row);
	}
	const int selected = grid->get_selected_row_count();
	row_menu->set_item_disabled(row_menu->get_item_index(ROW_MENU_DUPLICATE), selected == 0);
	row_menu->set_item_disabled(row_menu->get_item_index(ROW_MENU_DELETE), selected == 0);
	const bool paged = _get_view().is_valid(); // A row of a Parquet file keeps its place.
	row_menu->set_item_disabled(row_menu->get_item_index(ROW_MENU_MOVE_UP), paged || selected == 0 || grid->get_sort_column() != DataTableGrid::SORT_COLUMN_NONE);
	row_menu->set_item_disabled(row_menu->get_item_index(ROW_MENU_MOVE_DOWN), paged || selected == 0 || grid->get_sort_column() != DataTableGrid::SORT_COLUMN_NONE);
	row_menu->set_position(grid->get_screen_position() + p_position);
	row_menu->reset_size();
	row_menu->popup();
}

void FileDataTablesDock::_row_menu_id_pressed(int p_id) {
	switch (p_id) {
		case ROW_MENU_ADD:
			_add_row();
			break;
		case ROW_MENU_DUPLICATE:
			_duplicate_rows();
			break;
		case ROW_MENU_DELETE:
			_delete_rows();
			break;
		case ROW_MENU_MOVE_UP:
			_move_rows(-1);
			break;
		case ROW_MENU_MOVE_DOWN:
			_move_rows(1);
			break;
	}
}

int FileDataTablesDock::_get_row_after_forms(int p_row) const {
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const Ref<FileDataTable> table = _get_table();
	int row = p_row;
	if (catalog.is_valid() && table.is_valid()) {
		LocalVector<int> row_forms;
		String error;
		catalog->check_data_table(table->get_table(), row_forms, error);
		while (row > 0 && row < (int)row_forms.size() && row_forms[row] > 0) {
			row++; // The forms stay with their key.
		}
	}
	return row;
}

void FileDataTablesDock::_row_add_requested(int p_row) {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_row_add_requested).bind(p_row))) {
		return;
	}
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (file->paged.is_valid()) {
		const int row = file->view->get_page() * file->view->get_page_size() + p_row;
		_insert_paged_rows({ row }, Array{ Dictionary() }, TTR("Add Row"));
		return;
	}
	const int row = edit_insert_row(file->history_id, table, _get_row_after_forms(p_row));
	if (row >= 0 && row < table->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void FileDataTablesDock::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit(callable_mp(this, &FileDataTablesDock::_rows_removal_requested).bind(p_rows))) {
		if (_get_file()->paged.is_valid()) {
			_remove_paged_rows(p_rows);
			return;
		}
		edit_remove_rows(_get_file()->history_id, _get_table(), p_rows);
	}
}

void FileDataTablesDock::_column_edit_requested(int p_column, int p_action, const Variant &p_value) {
	if (_get_catalog().is_valid() || (_get_file() && _get_file()->binary.is_valid())) {
		return; // The BinaryLayout gives the columns; a catalog has its own menu.
	}
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_column_edit_requested).bind(p_column, p_action, p_value))) {
		return;
	}
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (file->paged.is_valid()) {
		_paged_column_edit(p_column, p_action, p_value);
		return;
	}
	switch (DataTableGrid::ColumnAction(p_action)) {
		case DataTableGrid::COLUMN_ACTION_RENAME:
			edit_rename_column(file->history_id, table, p_column, StringName(p_value));
			break;
		case DataTableGrid::COLUMN_ACTION_RETYPE: {
			// With a DataLayout the layout declares the type: its column follows, else the next reload would take the old
			// type back from it (#810 decision of 2026-12-15). One undo step restores the cleared cells, the text and the
			// layout type; the layout is saved with the file.
			const Variant::Type type = Variant::Type(int(p_value));
			const String name = table->get_column_name(p_column);
			const Ref<DataLayoutColumn> layout_column = file->layout.is_valid() ? file->layout->get_column(name) : Ref<DataLayoutColumn>();
			Callable layout_do;
			Callable layout_undo;
			if (layout_column.is_valid() && layout_column->get_value_type() != type) {
				const String path = _get_path(*file);
				layout_do = callable_mp(this, &FileDataTablesDock::_set_layout_column_type).bind(file->layout, name, int(type), path);
				layout_undo = callable_mp(this, &FileDataTablesDock::_set_layout_column_type).bind(file->layout, name, int(layout_column->get_value_type()), path);
			}
			edit_retype_column(file->history_id, table, p_column, type, layout_do, layout_undo);
		} break;
		case DataTableGrid::COLUMN_ACTION_INSERT: {
			// CSV cells and XML attributes are text; the other formats take any value.
			const Dictionary column = p_value;
			const Ref<EditorDataFormat> file_format = EditorDataDocument::get_format_of(file->file); // None for a resource.
			const bool text_only = table->is_csv() || (file_format.is_valid() && file_format->get_format_name() == "XML");
			_insert_column(column["name"], text_only ? Variant::STRING : Variant::Type(int(column["type"])), p_column);
		} break;
		case DataTableGrid::COLUMN_ACTION_REMOVE:
			edit_remove_column(file->history_id, table, p_column);
			break;
		default:
			break;
	}
}

void FileDataTablesDock::_add_row() {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_add_row))) {
		return;
	}
	const PackedInt32Array selected = grid->get_selected_rows();
	int at = _get_table()->get_row_count();
	if (!selected.is_empty()) {
		at = 0;
		for (int row : selected) {
			at = MAX(at, row + 1);
		}
	}
	_row_add_requested(at);
}

void FileDataTablesDock::_duplicate_rows() {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_duplicate_rows))) {
		return;
	}
	OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	// A table resource refuses a key twice.
	const StringName key_name = _get_catalog().is_valid() ? StringName("key") : (table->is_resource_table() ? table->get_table()->get_key_column() : StringName());
	Vector<int> rows;
	for (int row : grid->get_selected_rows()) {
		rows.push_back(row);
	}
	rows.sort();
	if (file->paged.is_valid()) {
		PackedInt32Array view_rows;
		Array records;
		for (int i = 0; i < rows.size(); i++) {
			view_rows.push_back(file->view->get_page() * file->view->get_page_size() + rows[i] + i + 1); // Each copy moves the next one down.
			Dictionary record;
			if (file->view->read_row_values(file->view->get_row_id(rows[i]), record) != OK) {
				if (_is_binary_changed_on_disk(*file) && !_is_paged_modified(*file)) {
					_open_paged(*file); // As the next update would, which takes the message away.
				}
				if (file->paged_error.is_empty()) {
					file->paged_alert = TTR("The selected rows cannot be read from the file. No row was added.");
				}
				_queue_update();
				return;
			}
			records.push_back(record);
		}
		if (!rows.is_empty()) {
			_insert_paged_rows(view_rows, records, TTR("Duplicate Rows"));
		}
		return;
	}
	// From the last row up, so the rows before it keep their place.
	for (int i = rows.size() - 1; i >= 0; i--) {
		Dictionary values;
		for (int column = 0; column < table->get_column_count(); column++) {
			// The key of a copy is typed in: a taken key is refused.
			const StringName name = table->get_column_name(column);
			if (table->has_cell(rows[i], column) && name != StringName("Key") && name != key_name) {
				values[name] = table->get_cell(rows[i], column);
			}
		}
		edit_insert_row(file->history_id, table, _get_row_after_forms(rows[i] + 1), values);
	}
}

void FileDataTablesDock::_delete_rows() {
	if (_can_edit(callable_mp(this, &FileDataTablesDock::_delete_rows)) && grid->get_selected_row_count() > 0) {
		if (_get_file()->paged.is_valid()) {
			_remove_paged_rows(grid->get_selected_rows());
			return;
		}
		edit_remove_rows(_get_file()->history_id, _get_table(), grid->get_selected_rows());
	}
}

void FileDataTablesDock::_move_rows(int p_direction) {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_move_rows).bind(p_direction)) || grid->get_selected_row_count() == 0 || grid->get_sort_column() != DataTableGrid::SORT_COLUMN_NONE || _get_view().is_valid()) {
		return;
	}
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	const int count = table->get_row_count();
	LocalVector<bool> selected;
	selected.resize(count);
	for (int i = 0; i < count; i++) {
		selected[i] = grid->is_row_selected(i);
	}
	PackedInt32Array order;
	order.resize(count);
	for (int i = 0; i < count; i++) {
		order.write[i] = i;
	}
	// Each selected row swaps with the unselected row next to it.
	if (p_direction < 0) {
		for (int i = 1; i < count; i++) {
			if (selected[i] && !selected[i - 1]) {
				SWAP(order.write[i], order.write[i - 1]);
				selected[i - 1] = true;
				selected[i] = false;
			}
		}
	} else {
		for (int i = count - 2; i >= 0; i--) {
			if (selected[i] && !selected[i + 1]) {
				SWAP(order.write[i], order.write[i + 1]);
				selected[i + 1] = true;
				selected[i] = false;
			}
		}
	}
	if (!edit_apply(file->history_id, TTR("Move Rows"), table, DataOperation::order_rows(order))) {
		return;
	}
	grid->deselect_all();
	for (int i = 0; i < count; i++) {
		if (selected[i]) {
			grid->select_row(i, false);
		}
	}
}

void FileDataTablesDock::_add_column_requested() {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_add_column_requested))) {
		return;
	}
	if (_get_catalog().is_valid()) {
		_popup_locale_dialog();
		return;
	}
	adding_note = false;
	column_dialog->set_title(TTR("Add Column"));
	column_name_edit->set_placeholder(String());
	column_name_edit->set_text(String());
	DataTransferStyle::popup_in_editor(column_dialog, Size2(360, 0) * EDSCALE);
	column_name_edit->grab_focus();
}

void FileDataTablesDock::_add_column_confirmed() {
	const String name = column_name_edit->get_text().strip_edges();
	if (name.is_empty() || !_can_edit(callable_mp(this, &FileDataTablesDock::_add_column_confirmed))) {
		return;
	}
	if (adding_note) {
		add_note_column(name);
		return;
	}
	const Ref<FileDataTable> table = _get_table();
	if (table->find_column(name) >= 0) {
		_set_message(vformat(TTR("The column \"%s\" exists already."), name));
		return;
	}
	const int selected = grid->get_selected_cell().x;
	_insert_column(name, Variant::STRING, selected >= 0 ? selected + 1 : table->get_column_count());
}

// Localization catalogs

void FileDataTablesDock::_popup_locale_dialog() {
	if (!locale_dialog) {
		locale_dialog = memnew(EditorLocaleDialog);
		locale_dialog->connect("locale_selected", callable_mp(this, &FileDataTablesDock::add_locale));
		add_child(locale_dialog);
	}
	locale_dialog->popup_locale_dialog();
}

void FileDataTablesDock::_popup_note_dialog() {
	adding_note = true;
	column_dialog->set_title(TTR("Add Note Column"));
	column_name_edit->set_placeholder(TTR("A translator note, such as \"max_length\""));
	column_name_edit->set_text(String());
	DataTransferStyle::popup_in_editor(column_dialog, Size2(360, 0) * EDSCALE);
	column_name_edit->grab_focus();
}

void FileDataTablesDock::_column_title_clicked(int p_column, const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::RIGHT && grid->is_editable()) {
		// The column menu of the grid is open: a Parquet file gets two more items.
		PopupMenu *menu = grid->get_column_menu();
		const Callable pressed = callable_mp(this, &FileDataTablesDock::_paged_column_menu_id_pressed);
		if (!menu->is_connected(SceneStringName(id_pressed), pressed)) {
			menu->connect(SceneStringName(id_pressed), pressed);
		}
		for (const int id : { PAGED_COLUMN_MOVE_LEFT, PAGED_COLUMN_MOVE_RIGHT }) {
			if (menu->get_item_index(id) >= 0) {
				menu->remove_item(menu->get_item_index(id));
			}
		}
		if (_get_view().is_valid() && _get_table().is_valid() && !_get_table()->is_text_view()) {
			menu_column = p_column;
			menu->add_item(TTR("Move Left"), PAGED_COLUMN_MOVE_LEFT);
			menu->set_item_disabled(-1, p_column <= 0);
			menu->add_item(TTR("Move Right"), PAGED_COLUMN_MOVE_RIGHT);
			menu->set_item_disabled(-1, p_column >= _get_table()->get_column_count() - 1);
			menu->reset_size();
			return;
		}
		menu->reset_size();
	}
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	const Ref<FileDataTable> table = _get_table();
	if (p_mouse_button != (int)MouseButton::RIGHT || catalog.is_null() || table.is_null() || !_is_edit_mode()) {
		return;
	}
	menu_column = p_column;
	const String name = p_column >= 0 && p_column < table->get_column_count() ? String(table->get_column_name(p_column)) : String();
	catalog_column_menu->clear();
	catalog_column_menu->add_item(TTR("Add Locale..."), CATALOG_COLUMN_ADD_LOCALE);
	catalog_column_menu->add_item(TTR("Add Note Column..."), CATALOG_COLUMN_ADD_NOTE);
	if (catalog->has_locale(name)) {
		catalog_column_menu->add_separator();
		catalog_column_menu->add_item(vformat(TTR("Remove Locale \"%s\" from Catalog"), name), CATALOG_COLUMN_REMOVE);
	} else if (name.begins_with("_")) {
		catalog_column_menu->add_separator();
		catalog_column_menu->add_item(vformat(TTR("Remove Note Column \"%s\""), name.substr(1)), CATALOG_COLUMN_REMOVE);
	}
	catalog_column_menu->set_position(grid->get_screen_position() + p_position);
	catalog_column_menu->reset_size();
	catalog_column_menu->popup();
}

void FileDataTablesDock::_catalog_column_menu_id_pressed(int p_id) {
	switch (p_id) {
		case CATALOG_COLUMN_ADD_LOCALE:
			_popup_locale_dialog();
			break;
		case CATALOG_COLUMN_ADD_NOTE:
			_popup_note_dialog();
			break;
		case CATALOG_COLUMN_REMOVE:
			remove_catalog_column(menu_column);
			break;
	}
}

bool FileDataTablesDock::add_locale(const String &p_locale) {
	if (p_locale.is_empty() || _get_catalog().is_null() || !_can_edit()) {
		return false;
	}
	const Ref<FileDataTable> table = _get_table();
	if (table->find_column(p_locale) >= 0) {
		_set_message(vformat(TTR("The catalog has the locale \"%s\" already."), p_locale));
		return false;
	}
	// Behind the other locales: a catalog lists its note columns last.
	return edit_apply(_get_file()->history_id, TTR("Add Locale"), table, DataOperation::insert_column(p_locale, Variant::STRING, table->find_column(SNAME("notes"))));
}

bool FileDataTablesDock::add_note_column(const String &p_name) {
	const String note = p_name.strip_edges().trim_prefix("_");
	if (note.is_empty() || _get_catalog().is_null() || !_can_edit()) {
		return false;
	}
	const Ref<FileDataTable> table = _get_table();
	if (table->find_column("_" + note) >= 0 || note == "notes" || note == "key" || note == "context" || note == "plural" || note == "type") {
		_set_message(vformat(TTR("\"%s\" is a note column or a reserved name already."), note));
		return false;
	}
	return edit_apply(_get_file()->history_id, TTR("Add Note Column"), table, DataOperation::insert_column("_" + note, Variant::STRING, table->get_column_count()));
}

bool FileDataTablesDock::remove_catalog_column(int p_column) {
	const Ref<LocalizationCatalog> catalog = _get_catalog();
	if (catalog.is_null() || !_can_edit()) {
		return false;
	}
	const Ref<FileDataTable> table = _get_table();
	ERR_FAIL_INDEX_V(p_column, table->get_column_count(), false);
	const String name = table->get_column_name(p_column);
	const bool is_locale = catalog->has_locale(name);
	if (!is_locale && !name.begins_with("_")) {
		return false; // The key, context, plural (type) and notes columns are always there.
	}
	return edit_apply(_get_file()->history_id, vformat(is_locale ? TTR("Remove Locale %s") : TTR("Remove Note Column %s"), name.trim_prefix("_")), table, DataOperation::remove_column(p_column), true);
}

Error FileDataTablesDock::save_pot(const String &p_path) {
	const Ref<TextLocalizationCatalog> catalog = _get_catalog();
	ERR_FAIL_COND_V(catalog.is_null(), ERR_UNAVAILABLE);
	Error err = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		_set_message(vformat(TTR("Can't save \"%s\"."), p_path));
		return err;
	}
	file->store_string(catalog->to_po());
	err = file->get_write_error(ERR_FILE_CANT_WRITE);
	file->close();
	if (err != OK) {
		_set_message(vformat(TTR("Can't save \"%s\"."), p_path));
		return err;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path); // Listed in the FileSystem dock right away.
	}
	_set_message(vformat(TTR("Saved \"%s\"."), p_path));
	return OK;
}

void FileDataTablesDock::_scene_saved(const String &p_path) {
	for (const OpenFile &file : open_files) {
		if (file.document.is_valid() && _get_path(file).begins_with(p_path + "::")) {
			file.document->mark_saved(); // A resource built into the scene.
		}
	}
}

void FileDataTablesDock::_insert_column(const StringName &p_name, Variant::Type p_type, int p_at) {
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (p_name.is_empty()) {
		return;
	}
	const int at = p_at < 0 ? table->get_column_count() : MIN(p_at, table->get_column_count());
	if (table->is_text_view()) {
		return;
	}
	if (file->paged.is_valid()) {
		const Array before = table->get_column_state();
		_record_paged_columns(TTR("Add Column"), before, table->insert_column(at, p_name, FileDataTable::is_view_column_type(p_type) ? p_type : Variant::STRING));
		return;
	}
	TypedArray<DataOperation> operations;
	operations.push_back(DataOperation::insert_column(p_name, p_type, at));
	// Every record gets the key with the empty value of its type at once, so the column is in the file (#810 A3). A CSV
	// writes its header line anyway.
	if (!table->is_csv() && table->get_row_count() > 0) {
		Variant value = String();
		if (p_type != Variant::NIL) {
			Callable::CallError error;
			Variant::construct(p_type, value, nullptr, 0, error);
		}
		PackedInt32Array rows;
		PackedInt32Array columns;
		Array values;
		for (int row = 0; row < table->get_row_count(); row++) {
			rows.push_back(row);
			columns.push_back(at);
			values.push_back(value);
		}
		operations.push_back(DataOperation::set_cells(rows, columns, values));
	}
	edit_apply(file->history_id, TTR("Add Column"), table, DataOperation::group(operations));
}

void FileDataTablesDock::_add_first_column() {
	OpenFile *file = _get_file();
	if (!file || !file->document.is_valid()) {
		return;
	}
	// An empty CSV has no table to edit: the header line is its first column.
	if (file->document->commit_text(TTR("column") + "\n", TTR("Add First Column"))) {
		_queue_update();
	}
}

void FileDataTablesDock::_move_column(int p_direction) {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_move_column).bind(p_direction))) {
		return;
	}
	const Ref<FileDataTable> table = _get_table();
	const int from = grid->get_selected_cell().x;
	const int to = from + p_direction;
	if (from < 0 || to < 0 || to >= table->get_column_count()) {
		return;
	}
	if (edit_apply(_get_file()->history_id, TTR("Move Column"), table, DataOperation::move_column(from, to))) {
		grid->select_cell(MAX(grid->get_selected_cell().y, 0), to);
	}
}

void FileDataTablesDock::_apply_sort_order() {
	if (!_can_edit(callable_mp(this, &FileDataTablesDock::_apply_sort_order)) || grid->get_sort_column() == DataTableGrid::SORT_COLUMN_NONE || !grid->get_filter_text().is_empty()) {
		return;
	}
	const Ref<FileDataTable> table = _get_table();
	PackedInt32Array order;
	for (int view_row = 0; view_row < grid->get_shown_row_count(); view_row++) {
		order.push_back(grid->get_table_row(view_row));
	}
	if (order.size() != table->get_row_count()) {
		return;
	}
	grid->set_sort_column(DataTableGrid::SORT_COLUMN_NONE);
	if (!edit_apply(_get_file()->history_id, TTR("Apply Sort Order"), table, DataOperation::order_rows(order))) {
		_set_message(TTR("The rows are in this order already."));
	}
}

void FileDataTablesDock::_undo() {
	OpenFile *file = _get_file();
	if (file && file->paged.is_valid() && !_can_edit()) {
		return;
	}
	if (file && (file->paged.is_valid() || file->binary.is_valid())) {
		if (!EditorDataDocument::step_history(file->history_id, false).is_empty()) {
			_queue_update();
		}
		return;
	}
	if (file && _is_edit_mode() && file->document->has_undo()) {
		if (!file->document->undo().is_empty()) {
			_queue_update();
		}
	}
}

void FileDataTablesDock::_redo() {
	OpenFile *file = _get_file();
	if (file && file->paged.is_valid() && !_can_edit()) {
		return;
	}
	if (file && (file->paged.is_valid() || file->binary.is_valid())) {
		if (!EditorDataDocument::step_history(file->history_id, true).is_empty()) {
			_queue_update();
		}
		return;
	}
	if (file && _is_edit_mode() && file->document->has_redo()) {
		if (!file->document->redo().is_empty()) {
			_queue_update();
		}
	}
}

// The edits of a Parquet file (#2230)

static String _get_view_spec(const Ref<DataTableView> &p_view) {
	return vformat("%d %d %s", p_view->get_sort_column(), int(p_view->get_sort_order()), p_view->get_filter_text());
}

// A step may change a row of another page: that page is shown.
static void _show_paged_row(const Ref<DataTableView> &p_view, int p_row_id) {
	const int row = p_view->find_view_row(p_row_id);
	if (row >= 0 && row / p_view->get_page_size() != p_view->get_page()) {
		p_view->set_page(row / p_view->get_page_size());
	}
}

static void _set_paged_cells(const Ref<DataTableView> &p_view, const PackedInt32Array &p_ids, const PackedInt32Array &p_column_ids, const Array &p_changes) {
	if (p_view->set_cell_changes(p_ids, p_column_ids, p_changes) == OK) {
		_show_paged_row(p_view, p_ids[0]);
	}
}

static void _take_paged_rows(const Ref<DataTableView> &p_view, const PackedInt32Array &p_ids) {
	_show_paged_row(p_view, p_ids[0]);
	p_view->remove_row_ids(p_ids);
}

static void _give_paged_rows(const Ref<DataTableView> &p_view, const PackedInt32Array &p_ids, const PackedInt32Array &p_view_rows, const String &p_spec) {
	if (p_view->restore_rows(p_ids, p_view_rows) != OK) {
		return;
	}
	if (_get_view_spec(p_view) != p_spec) {
		p_view->sort(p_view->get_sort_column(), p_view->get_sort_order()); // The places are those of another sort or filter.
	} else {
		_show_paged_row(p_view, p_ids[0]);
	}
}

static void _set_paged_columns(const Ref<FileDataTable> &p_table, const Array &p_state) {
	p_table->set_column_state(p_state);
}

// `3 cells changed, 1 row and 1 column added, not saved`; empty: nothing to save.
String FileDataTablesDock::_describe_changes(const PagedChanges &p_changes) {
	if (p_changes.is_empty()) {
		return String();
	}
	const auto join = [](const String &p_first, int p_first_count, const String &p_second, int p_second_count) {
		return p_first_count > 0 && p_second_count > 0 ? vformat(TTR("%s and %s"), p_first, p_second) : (p_first_count > 0 ? p_first : p_second);
	};
	const auto rows = [](int p_count) { return vformat(TTRN("%s row", "%s rows", p_count), DataTableGrid::format_count(p_count)); };
	const auto columns = [](int p_count) { return vformat(TTRN("%s column", "%s columns", p_count), DataTableGrid::format_count(p_count)); };
	PackedStringArray parts;
	if (p_changes.cells + p_changes.columns_changed > 0) {
		const String cells = vformat(TTRN("%s cell", "%s cells", p_changes.cells), DataTableGrid::format_count(p_changes.cells));
		parts.push_back(vformat(TTR("%s changed"), join(cells, p_changes.cells, columns(p_changes.columns_changed), p_changes.columns_changed)));
	}
	if (p_changes.rows_added + p_changes.columns_added > 0) {
		parts.push_back(vformat(TTR("%s added"), join(rows(p_changes.rows_added), p_changes.rows_added, columns(p_changes.columns_added), p_changes.columns_added)));
	}
	if (p_changes.rows_deleted + p_changes.columns_deleted > 0) {
		parts.push_back(vformat(TTR("%s deleted"), join(rows(p_changes.rows_deleted), p_changes.rows_deleted, columns(p_changes.columns_deleted), p_changes.columns_deleted)));
	}
	parts.push_back(TTR("not saved"));
	return String(", ").join(parts);
}

FileDataTablesDock::PagedChanges FileDataTablesDock::_count_changes(const Ref<DataTableView> &p_view) {
	PagedChanges count;
	const DataTableChanges &changes = p_view->get_changes();
	const int32_t source_rows = p_view->get_source_row_count();
	HashSet<int> shown_columns;
	if (!changes.columns.is_empty()) {
		const LocalVector<ChangedColumn> &source = p_view->get_source_columns();
		int kept = 0;
		int highest = -1;
		bool moved = false;
		for (const ChangedColumn &column : changes.columns) {
			shown_columns.insert(column.id);
			if (column.id >= (int32_t)source.size()) {
				count.columns_added++;
				continue;
			}
			kept++;
			moved = moved || column.id < highest;
			highest = MAX(highest, column.id);
			count.columns_changed += column.name != source[column.id].name || column.value_type != source[column.id].value_type ? 1 : 0;
		}
		count.columns_deleted = int(source.size()) - kept;
		count.columns_changed = MAX(count.columns_changed, moved ? 1 : 0);
	}
	for (const KeyValue<int32_t, HashMap<int, DataTableChanges::Cell>> &row : changes.cells) {
		if (row.key >= source_rows || changes.removed.has(row.key)) {
			continue;
		}
		for (const KeyValue<int, DataTableChanges::Cell> &cell : row.value) {
			count.cells += shown_columns.is_empty() || shown_columns.has(cell.key) ? 1 : 0;
		}
	}
	for (const DataTableChanges::Inserted &row : changes.inserted) {
		count.rows_added += changes.removed.has(row.id) ? 0 : 1;
	}
	for (const int32_t id : changes.removed) {
		count.rows_deleted += id < source_rows ? 1 : 0;
	}
	return count;
}

int FileDataTablesDock::_get_paged_row_count(const Ref<DataTableView> &p_view) {
	const PagedChanges count = _count_changes(p_view);
	return p_view->get_source_row_count() + count.rows_added - count.rows_deleted;
}

Ref<FileDataTable> FileDataTablesDock::_get_paged_table(const OpenFile &p_file) {
	return p_file.view.is_valid() && p_file.tables.has(p_file.table_id) ? p_file.tables[p_file.table_id] : Ref<FileDataTable>();
}

bool FileDataTablesDock::_is_job_running(const OpenFile &p_file) {
	const Ref<FileDataTable> table = _get_paged_table(p_file);
	return table.is_valid() && table->is_job_running();
}

bool FileDataTablesDock::_edit_paged_cells(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	OpenFile *file = _get_file();
	const Ref<DataTableView> view = file->view;
	const Ref<DataTable> table = view->get_table();
	const LocalVector<ChangedColumn> columns = view->get_changed_columns();
	PackedInt32Array ids;
	PackedInt32Array column_ids;
	Array changes;
	for (int i = 0; i < p_rows.size(); i++) {
		const bool erases = p_values[i].get_type() == Variant::NIL;
		const bool filled = table->has_cell(p_rows[i], p_columns[i]);
		if (erases ? !filled : (filled && table->get_cell(p_rows[i], p_columns[i]) == p_values[i])) {
			continue;
		}
		ids.push_back(view->get_row_id(p_rows[i]));
		column_ids.push_back(columns[p_columns[i]].id);
		Array change;
		if (!erases) {
			change.push_back(p_values[i]);
		}
		changes.push_back(change);
	}
	if (ids.is_empty()) {
		return false;
	}
	const Array before = view->get_cell_changes(ids, column_ids);
	if (view->set_cell_changes(ids, column_ids, changes) != OK) {
		file->paged_alert = TTR("A value does not fit the type of its column. Nothing was changed.");
		_queue_update();
		return true;
	}
	UndoRedo *history = _begin_action(file->history_id, p_name);
	ERR_FAIL_NULL_V(history, true);
	history->add_do_method(callable_mp_static(&_set_paged_cells).bind(view, ids, column_ids, changes));
	history->add_undo_method(callable_mp_static(&_set_paged_cells).bind(view, ids, column_ids, before));
	_commit_action(history);
	_queue_update();
	return true;
}

// `p_view_rows` rise; each is the row in the view after all of them are in.
void FileDataTablesDock::_insert_paged_rows(const PackedInt32Array &p_view_rows, const Array &p_records, const String &p_name) {
	const OpenFile *file = _get_file();
	const Ref<DataTableView> view = file->view;
	const String spec = _get_view_spec(view);
	PackedInt32Array ids;
	for (int i = 0; i < p_view_rows.size(); i++) {
		const int id = view->insert_row_at(p_view_rows[i], p_records[i]);
		if (id < 0) {
			break;
		}
		ids.push_back(id);
	}
	if (ids.is_empty()) {
		return;
	}
	const PackedInt32Array rows = view->find_view_rows(ids);
	UndoRedo *history = _begin_action(file->history_id, p_name);
	ERR_FAIL_NULL(history);
	history->add_do_method(callable_mp_static(&_give_paged_rows).bind(view, ids, rows, spec));
	history->add_undo_method(callable_mp_static(&_take_paged_rows).bind(view, ids));
	_commit_action(history);
	_show_paged_row(view, ids[0]);
	const int row = rows[0] - view->get_page() * view->get_page_size();
	if (row >= 0 && row < view->get_table()->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
	_queue_update();
}

void FileDataTablesDock::_remove_paged_rows(const PackedInt32Array &p_rows) {
	const OpenFile *file = _get_file();
	const Ref<DataTableView> view = file->view;
	const String spec = _get_view_spec(view);
	PackedInt32Array sorted = p_rows;
	sorted.sort();
	PackedInt32Array ids;
	PackedInt32Array rows;
	for (const int row : sorted) {
		const int id = view->get_row_id(row);
		if (id >= 0 && !ids.has(id)) {
			ids.push_back(id);
			rows.push_back(view->get_page() * view->get_page_size() + row);
		}
	}
	if (ids.is_empty() || view->remove_row_ids(ids).is_empty()) {
		return;
	}
	UndoRedo *history = _begin_action(file->history_id, TTR("Delete Rows"));
	ERR_FAIL_NULL(history);
	history->add_do_method(callable_mp_static(&_take_paged_rows).bind(view, ids));
	history->add_undo_method(callable_mp_static(&_give_paged_rows).bind(view, ids, rows, spec));
	_commit_action(history);
	_queue_update();
}

void FileDataTablesDock::_record_paged_columns(const String &p_name, const Array &p_before, Error p_error) {
	OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	_queue_update();
	if (p_error != OK) {
		file->paged_alert = table->get_last_error_message();
		table->take_last_error();
		return;
	}
	UndoRedo *history = _begin_action(file->history_id, p_name);
	ERR_FAIL_NULL(history);
	history->add_do_method(callable_mp_static(&_set_paged_columns).bind(table, table->get_column_state()));
	history->add_undo_method(callable_mp_static(&_set_paged_columns).bind(table, p_before));
	_commit_action(history);
}

void FileDataTablesDock::_paged_column_edit(int p_column, int p_action, const Variant &p_value) {
	OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	const Array before = table->get_column_state();
	switch (DataTableGrid::ColumnAction(p_action)) {
		case DataTableGrid::COLUMN_ACTION_RENAME:
			_record_paged_columns(TTR("Rename Column"), before, table->rename_column(p_column, StringName(p_value)));
			break;
		case DataTableGrid::COLUMN_ACTION_INSERT: {
			const Dictionary column = p_value;
			_insert_column(column["name"], Variant::Type(int(column["type"])), p_column);
		} break;
		case DataTableGrid::COLUMN_ACTION_REMOVE:
			_record_paged_columns(TTR("Delete Column"), before, table->remove_column(p_column));
			break;
		case DataTableGrid::COLUMN_ACTION_RETYPE:
			// The values of all pages are counted first; _paged_job_done() goes on.
			file->retype_column = p_column;
			file->retype_type = Variant::Type(int(p_value));
			file->job_saves = false;
			if (table->start_count(p_column, file->retype_type) != OK) {
				file->paged_alert = table->get_last_error_message();
				table->take_last_error();
			} else if (table->work_job(first_job_usec)) {
				_paged_job_done(*file);
			} else {
				set_process_internal(true);
			}
			_queue_update();
			break;
		default:
			break;
	}
}

void FileDataTablesDock::_retype_paged_column() {
	const OpenFile *file = _get_file();
	const Ref<FileDataTable> table = _get_table();
	if (!file || file->view.is_null() || !_can_edit() || file->retype_column < 0 || file->retype_column >= table->get_column_count()) {
		return;
	}
	const Array before = table->get_column_state();
	_record_paged_columns(TTR("Change Column Type"), before, table->change_column_type(file->retype_column, file->retype_type));
}

void FileDataTablesDock::_move_paged_column(int p_column, int p_direction) {
	const Ref<FileDataTable> table = _get_table();
	const int to = p_column + p_direction;
	if (_get_view().is_null() || !_can_edit() || p_column < 0 || p_column >= table->get_column_count() || to < 0 || to >= table->get_column_count()) {
		return;
	}
	const Array before = table->get_column_state();
	_record_paged_columns(TTR("Move Column"), before, table->move_column(p_column, to));
}

void FileDataTablesDock::_paged_column_menu_id_pressed(int p_id) {
	if (p_id == PAGED_COLUMN_MOVE_LEFT || p_id == PAGED_COLUMN_MOVE_RIGHT) {
		_move_paged_column(menu_column, p_id == PAGED_COLUMN_MOVE_LEFT ? -1 : 1);
	}
}

// Starts the Save of a changed file in pages. A small one is written at once, a large one frame by frame.
void FileDataTablesDock::_save_paged(OpenFile &p_file) {
	const Ref<FileDataTable> table = _get_paged_table(p_file);
	if (table.is_null() || !_is_paged_modified(p_file) || (table->is_job_running() && p_file.job_saves)) {
		return;
	}
	table->cancel_job(); // Counting for a new type.
	p_file.paged_alert = String();
	if (_is_binary_changed_on_disk(p_file)) {
		// The red bar says so too.
		_print_save_error(p_file, vformat(TTR("\"%s\" was not saved: %s"), _get_path(p_file), TTR("it changed on disk since it was read.")));
		return;
	}
	if (p_file.view->is_loading()) {
		p_file.view->cancel(); // A sort or filter: the rows go back to the one before.
	}
	p_file.job_saves = true;
	if (table->start_save() != OK || table->work_job(first_job_usec)) {
		_paged_job_done(p_file);
	} else {
		set_process_internal(true);
	}
}

// The red bar names a failed Save. Nobody sees it while another file or no dock is shown, or once the editor closes: then it
// is an error in the output, as `EditorDataDocument::show_save_error()` prints it.
void FileDataTablesDock::_print_save_error(const OpenFile &p_file, const String &p_message, bool p_always) const {
	if (p_always || EditorDataDocument::is_quitting() || !is_visible_in_tree() || _get_file() != &p_file) {
		ERR_PRINT(p_message);
	}
}

void FileDataTablesDock::_paged_job_done(OpenFile &p_file, bool p_always_report) {
	const Ref<FileDataTable> table = _get_paged_table(p_file);
	const String path = _get_path(p_file);
	const String reason = table->get_last_error_message().trim_prefix(vformat("Writing \"%s\": ", path)).trim_prefix(vformat("Reading \"%s\": ", path));
	const Error err = table->take_last_error();
	_queue_update();
	if (!p_file.job_saves) {
		if (err != OK) {
			p_file.paged_alert = reason;
			return;
		}
		if (_get_file() != &p_file) {
			return; // Another file is shown now: the column keeps its type.
		}
		const int misfits = int(table->get_misfit_count());
		if (misfits == 0) {
			_retype_paged_column();
			return;
		}
		const String type = Variant::get_type_name(p_file.retype_type);
		const String question = vformat(TTR("\"%s\" from %s to %s:"), table->get_column_name(p_file.retype_column), Variant::get_type_name(table->get_column_type(p_file.retype_column)), type);
		retype_dialog->set_text(question + "\n" + vformat(TTRN("%s value is no %s. It becomes empty.", "%s values are no %s. They become empty.", misfits), DataTableGrid::format_count(misfits), type));
		DataTransferStyle::popup_in_editor(retype_dialog, Size2());
		return;
	}
	if (err != OK) {
		if (p_file.view->get_state() == DataTableView::STATE_CLOSED) {
			_open_paged(p_file); // Written, but not readable: the bar says why.
			_print_save_error(p_file, vformat(TTR("\"%s\" was saved, but cannot be read again: %s"), path, reason), p_always_report);
			return;
		}
		_print_save_error(p_file, vformat(TTR("\"%s\" was not saved: %s"), path, reason.ends_with(".") ? reason : reason + "."), p_always_report);
		if (!_is_binary_changed_on_disk(p_file)) {
			p_file.paged_alert = vformat(TTR("%s was not saved: %s The old file is still there, and so are your changes."), path.get_file(), reason.ends_with(".") ? reason : reason + ".");
		}
		return;
	}
	_stamp_binary(p_file);
	_clear_history(p_file.history_id); // Undo starts new: the dock keeps changes, not the old file.
	if (EditorFileSystem::get_singleton() && !EditorDataDocument::is_quitting()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
}

void FileDataTablesDock::_cancel_paged_job() {
	const OpenFile *file = _get_file();
	if (file && _is_job_running(*file)) {
		_get_paged_table(*file)->cancel_job(); // The old file and the changes stay.
		_queue_update();
	} else if (file && file->view.is_valid() && file->view->get_state() == DataTableView::STATE_INDEXING) {
		_close_file(current); // Without its rows counted there is no table.
	} else if (file && file->view.is_valid() && file->view->get_state() == DataTableView::STATE_SCANNING) {
		filter_timer->stop();
		file->view->cancel(); // The rows stay as they were.
		rows_filter_edit->set_text(file->view->get_filter_text());
		_queue_update();
	}
}

bool FileDataTablesDock::work_jobs(uint64_t p_usec) {
	bool ended = true;
	for (OpenFile &file : open_files) {
		if (!_is_job_running(file)) {
			continue;
		}
		if (_get_paged_table(file)->work_job(p_usec)) {
			_paged_job_done(file);
		} else {
			ended = false;
		}
	}
	_update_progress();
	return ended;
}

void FileDataTablesDock::finish_saves() {
	for (OpenFile &file : open_files) {
		if (_is_job_running(file) && file.job_saves) {
			while (!_get_paged_table(file)->work_job(UINT64_MAX)) {
			}
			_paged_job_done(file, true); // The game or the end follows at once.
		}
	}
}

void FileDataTablesDock::_update_progress() {
	const OpenFile *file = _get_file();
	const bool job = file && _is_job_running(*file);
	const bool loading = !job && file && file->view.is_valid() && file->view->is_loading();
	progress_panel->set_visible(job || loading);
	if (loading) {
		const Ref<DataTableView> view = file->view;
		const int rows = _get_paged_row_count(view);
		if (view->get_state() == DataTableView::STATE_INDEXING) {
			progress_label->set_text(TTR("Counting rows"));
		} else if (view->get_filter_text() != view->get_shown_filter_text()) {
			progress_label->set_text(vformat(TTRN("Filtering %s row", "Filtering %s rows", rows), DataTableGrid::format_count(rows)));
		} else {
			progress_label->set_text(vformat(TTRN("Sorting %s row", "Sorting %s rows", rows), DataTableGrid::format_count(rows)));
		}
		progress_bar->set_value(view->get_progress() * 100.0);
	}
	if (!job) {
		return;
	}
	const Ref<FileDataTable> table = _get_paged_table(*file);
	progress_label->set_text(file->job_saves ? vformat(TTR("Saving %s"), _get_title(*file)) : vformat(TTR("Counting the values of \"%s\""), table->get_column_name(file->retype_column)));
	progress_bar->set_value(table->get_job_progress() * 100.0);
}

void FileDataTablesDock::_selection_changed() {
	_update_toolbar();
}

// Layouts

void FileDataTablesDock::_set_layout(OpenFile &p_file, const Ref<DataLayout> &p_layout, const String &p_path) {
	if (p_file.binary.is_valid()) {
		return; // Its BinaryLayout types it (load_layout()).
	}
	p_file.layout = p_layout;
	p_file.layout_path = p_layout.is_valid() ? p_path : String();
	for (KeyValue<String, Ref<FileDataTable>> &kv : p_file.tables) {
		if (kv.value.is_valid()) {
			kv.value->set_layout(p_layout);
		}
	}
	if (EditorSettings::get_singleton()) {
		Dictionary layouts = EditorSettings::get_singleton()->get_project_metadata("file_data_tables_dock", "layouts", Dictionary());
		if (p_layout.is_valid() && !p_path.is_empty()) {
			layouts[_get_path(p_file)] = p_path;
		} else {
			layouts.erase(_get_path(p_file));
		}
		EditorSettings::get_singleton()->set_project_metadata("file_data_tables_dock", "layouts", layouts);
	}
	_queue_update();
}

void FileDataTablesDock::_set_layout_column_type(const Ref<DataLayout> &p_layout, const String &p_column, int p_type, const String &p_path) {
	const Ref<DataLayoutColumn> column = p_layout.is_valid() ? p_layout->get_column(p_column) : Ref<DataLayoutColumn>();
	ERR_FAIL_COND(column.is_null());
	column->set_value_type(Variant::Type(p_type));
	for (OpenFile &file : open_files) {
		if (file.layout != p_layout) {
			continue;
		}
		file.layout_dirty = file.layout_dirty || _get_path(file) == p_path;
		for (KeyValue<String, Ref<FileDataTable>> &kv : file.tables) {
			if (kv.value.is_valid()) {
				kv.value->set_layout(p_layout);
			}
		}
	}
	_queue_update();
}

void FileDataTablesDock::_document_saved(const Ref<EditorDataDocument> &p_document) {
	for (OpenFile &file : open_files) {
		const LocalizationCatalog *catalog = Object::cast_to<LocalizationCatalog>(file.file.ptr());
		if (file.document == p_document && catalog && _get_path(file).get_extension().to_lower() == LocalizationCatalog::BINARY_EXTENSION && !catalog->get_note_columns().is_empty()) {
			_set_message(TTR("Translator notes are not stored in .lcat: save the catalog as CSV, JSON or another text format to keep them."));
		}
		if (file.document != p_document || !file.layout_dirty) {
			continue;
		}
		if (file.layout.is_null() || file.layout_path.is_empty()) {
			file.layout_dirty = false; // A layout without a file of its own stays in memory.
			continue;
		}
		const Error err = ResourceSaver::save(file.layout, file.layout_path);
		if (err != OK) {
			_set_message(vformat(TTR("Could not save the DataLayout %s: %s"), file.layout_path.get_file(), error_names[get_shown_resource_error(err, file.layout_path)]));
			continue; // Tried again with the next save.
		}
		file.layout_dirty = false;
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(file.layout_path);
		}
	}
	_queue_update();
}

void FileDataTablesDock::resource_saved(Object *p_resource) {
	for (const OpenFile &file : open_files) {
		if (file.file.ptr() == p_resource) {
			if (EditorDataDocument::is_written(file.file, file.file->get_path())) {
				file.document->mark_saved(); // Emits `saved`.
			}
			return;
		}
	}
}

void FileDataTablesDock::_create_layout_requested() {
	if (_get_table().is_null()) {
		return;
	}
	if (_get_file()->binary.is_valid()) {
		_set_message(TTR("A binary file has its BinaryLayout; a DataLayout is made from text files."));
		return;
	}
	layout_saving = true;
	layout_dialog->set_title(TTR("Create DataLayout from This Table"));
	layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	layout_dialog->set_current_path(_get_file()->file->get_path().get_basename() + "_data_layout.tres");
	layout_dialog->popup_file_dialog();
}

void FileDataTablesDock::_layout_menu_id_pressed(int p_id) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	if (file->binary.is_valid() && p_id != LAYOUT_MENU_LOAD) {
		_set_message(TTR("A binary file needs its BinaryLayout: load one."));
		return;
	}
	switch (p_id) {
		case LAYOUT_MENU_NONE:
			_set_layout(*file, Ref<DataLayout>(), String());
			break;
		case LAYOUT_MENU_LOAD:
			layout_saving = false;
			layout_dialog->set_title(TTR("Load DataLayout"));
			layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
			layout_dialog->popup_file_dialog();
			break;
		case LAYOUT_MENU_CREATE:
			_create_layout_requested();
			break;
	}
}

void FileDataTablesDock::_layout_file_selected(const String &p_path) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	if (layout_saving) {
		const Ref<DataLayout> layout = layout_from_table(_get_table()->get_table());
		const Error err = ResourceSaver::save(layout, p_path);
		if (err != OK) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("Could not save the DataLayout: %s"), error_names[get_shown_resource_error(err, p_path)]), EditorToaster::SEVERITY_ERROR);
			return;
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(p_path);
		}
		_set_layout(*file, layout, p_path);
		return;
	}
	load_layout(p_path);
}

void FileDataTablesDock::load_layout(const String &p_path) {
	OpenFile *file = _get_file();
	if (!file) {
		return;
	}
	if (file->binary.is_valid()) {
		const Ref<Resource> binary_layout = ResourceLoader::exists(p_path) ? ResourceLoader::load(p_path) : Ref<Resource>();
		if (binary_layout.is_null() || !binary_layout->is_class("BinaryLayout")) {
			_set_message(vformat(TTR("%s is no BinaryLayout."), p_path.get_file()));
			return;
		}
		if (_is_binary_modified(*file)) {
			_set_message(TTR("Save or undo the edits of this file before another layout reads it."));
			return;
		}
		file->binary->call(SNAME("set_layout"), binary_layout, p_path);
		_reload_binary(*file);
		return;
	}
	const Ref<DataLayout> layout = ResourceLoader::exists(p_path) ? Ref<DataLayout>(ResourceLoader::load(p_path)) : Ref<DataLayout>();
	if (layout.is_null()) {
		_set_message(vformat(TTR("%s is no DataLayout."), p_path.get_file()));
		return;
	}
	const Ref<FileDataTable> table = _get_table();
	bool fits = false;
	for (int column = 0; table.is_valid() && column < table->get_column_count() && !fits; column++) {
		fits = layout->get_column(String(table->get_column_name(column))).is_valid();
	}
	if (!fits) {
		_set_message(vformat(TTR("%s has no columns to take."), p_path.get_file()));
		return;
	}
	_set_layout(*file, layout, p_path);
}

Ref<DataLayout> FileDataTablesDock::get_layout() const {
	const OpenFile *file = _get_file();
	return file ? file->layout : Ref<DataLayout>();
}

Button *FileDataTablesDock::get_tool_button(Tool p_tool) const {
	Button *buttons[] = { add_row_button, duplicate_button, delete_button, row_up_button, row_down_button, add_column_button, column_left_button, column_right_button, apply_sort_button, undo_button, redo_button };
	ERR_FAIL_INDEX_V(int(p_tool), int(sizeof(buttons) / sizeof(buttons[0])), nullptr);
	return buttons[p_tool];
}

String FileDataTablesDock::get_status_text() const {
	const String issues = status_issues_label->get_text();
	return issues.is_empty() ? status_label->get_text() : status_label->get_text() + String(U" · ") + issues;
}

String FileDataTablesDock::get_empty_text() const {
	return empty_box->is_visible() ? empty_label->get_text() : String();
}

String FileDataTablesDock::get_alert_text() const {
	return alert_bar->is_visible() ? alert_label->get_text() : String();
}

String FileDataTablesDock::get_page_text() const {
	return page_panel->is_visible() ? vformat("Page %s %s | %s", page_edit->get_text(), page_count_label->get_text(), page_rows_label->get_text()) : String();
}

String FileDataTablesDock::get_no_rows_text() const {
	return no_rows_label->is_visible() ? no_rows_label->get_text() : String();
}

String FileDataTablesDock::get_progress_text() const {
	return progress_panel->is_visible() ? progress_label->get_text() : String();
}

String FileDataTablesDock::get_files_empty_text() const {
	return files_empty_label->is_visible() ? files_empty_label->get_text() : String();
}

// Build

static Button *_make_button(const String &p_text, const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY); // The keys stay with the table.
	button->set_theme_type_variation(SNAME("FileDataButton"));
	button->set_custom_minimum_size(Size2(24, 24) * EDSCALE);
	return button;
}

static PanelContainer *_make_bar(Container *p_parent, const StringName &p_variation) {
	PanelContainer *bar = memnew(PanelContainer);
	bar->set_theme_type_variation(p_variation);
	p_parent->add_child(bar);
	return bar;
}

static LineEdit *_make_filter(Container *p_parent, const String &p_placeholder) {
	MarginContainer *margin = memnew(MarginContainer);
	margin->set_theme_type_variation(SNAME("FileDataFilterMargin"));
	p_parent->add_child(margin);
	LineEdit *edit = memnew(LineEdit);
	edit->set_placeholder(p_placeholder);
	edit->set_clear_button_enabled(false);
	edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
	margin->add_child(edit);
	return edit;
}

void FileDataTablesDock::_build_left(VBoxContainer *p_left) {
	// Files.
	VBoxContainer *files_pane = memnew(VBoxContainer);
	files_pane->set_theme_type_variation(SNAME("FileDataStack"));
	files_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_left->add_child(files_pane);
	files_head = _make_bar(files_pane, SNAME("FileDataHeadBar"));
	files_head_label = memnew(Label(TTR("Files").to_upper()));
	files_head_label->set_theme_type_variation(SNAME("FileDataSmallHeadLabel"));
	files_head->add_child(files_head_label);
	files_filter_edit = _make_filter(files_pane, TTR("Filter"));
	files_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTablesDock::_files_filter_changed));
	files_tree = memnew(FileDataNameList(true));
	files_tree->set_allow_rmb_select(true);
	files_tree->set_tooltip_text(TTR("The data files I opened. Right-click shows more."));
	// Files and Tables share the height equally (`tables-dock-view.png`): no minimum height that takes the room of the
	// Tables list, which showed only about 1.5 rows at the default panel height (#873).
	files_tree->connect(SceneStringName(item_selected), callable_mp(this, &FileDataTablesDock::_files_selected));
	files_tree->connect("item_mouse_selected", callable_mp(this, &FileDataTablesDock::_files_menu_requested));
	files_pane->add_child(files_tree);
	files_empty_label = memnew(Label(TTR("No data file open.\nSelect a JSON, CSV, INI, XML, YAML, TOML, TOON or RON file with a table, or a localization catalog, in the FileSystem dock.")));
	files_empty_label->set_theme_type_variation(SNAME("FileDataDimLabel"));
	files_empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	files_empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	files_empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	files_empty_label->set_custom_minimum_size(Size2(120, 0) * EDSCALE);
	files_empty_label->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	files_pane->add_child(files_empty_label);

	// Tables.
	VBoxContainer *tables_pane = memnew(VBoxContainer);
	tables_pane->set_theme_type_variation(SNAME("FileDataStack"));
	tables_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	p_left->add_child(tables_pane);
	tables_head = _make_bar(tables_pane, SNAME("FileDataHeadBar"));
	tables_head_label = memnew(Label(TTR("Tables").to_upper()));
	tables_head_label->set_theme_type_variation(SNAME("FileDataSmallHeadLabel"));
	tables_head->add_child(tables_head_label);
	tables_filter_edit = _make_filter(tables_pane, TTR("Filter"));
	tables_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTablesDock::_tables_filter_changed));
	tables_tree = memnew(FileDataNameList);
	tables_tree->set_allow_rmb_select(true);
	tables_tree->set_tooltip_text(TTR("The lists of records in the selected file. Right-click shows more."));
	tables_tree->connect(SceneStringName(item_selected), callable_mp(this, &FileDataTablesDock::_tables_selected));
	tables_tree->connect("item_mouse_selected", callable_mp(this, &FileDataTablesDock::_tables_menu_requested));
	tables_pane->add_child(tables_tree);

	file_menu = memnew(PopupMenu);
	file_menu->add_item(TTR("Show in FileSystem"), FILE_MENU_SHOW_IN_FILESYSTEM);
	file_menu->add_item(TTR("Copy Path"), FILE_MENU_COPY_PATH);
	file_menu->add_separator();
	file_menu->add_item(TTR("Close"), FILE_MENU_CLOSE);
	file_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTablesDock::_file_menu_id_pressed));
	add_child(file_menu);
	table_menu = memnew(PopupMenu);
	table_menu->add_item(TTR("Create DataLayout from This Table..."), TABLE_MENU_CREATE_LAYOUT);
	table_menu->add_item(TTR("Copy Name"), TABLE_MENU_COPY_NAME);
	table_menu->add_item(TTR("Save POT..."), TABLE_MENU_SAVE_POT);
	table_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTablesDock::_table_menu_id_pressed));
	add_child(table_menu);
}

// The page bar of the mock-ups `tables-dock-parquet.png` (#916) and `tables-dock-pages.png` (#919).
void FileDataTablesDock::_build_page_bar(VBoxContainer *p_right) {
	page_panel = _make_bar(p_right, SNAME("FileDataHeadBar"));
	page_panel->hide();
	HBoxContainer *bar = memnew(HBoxContainer);
	bar->set_name("PageBar");
	page_panel->add_child(bar);
	page_first_button = _make_button(String(), TTR("First page"));
	page_first_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_page_step).bind(0));
	bar->add_child(page_first_button);
	page_previous_button = _make_button(String(), TTR("Previous page (Alt+Page Up)"));
	page_previous_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_page_step).bind(-1));
	bar->add_child(page_previous_button);
	const auto add_label = [&](const String &p_text) {
		Label *label = memnew(Label(p_text));
		label->set_theme_type_variation(SNAME("FileDataLabel"));
		bar->add_child(label);
		return label;
	};
	add_label(TTR("Page"));
	page_edit = memnew(LineEdit);
	page_edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
	page_edit->set_custom_minimum_size(Size2(44, 0) * EDSCALE);
	page_edit->set_tooltip_text(TTR("Type a page number and press Enter."));
	page_edit->connect(SceneStringName(text_submitted), callable_mp(this, &FileDataTablesDock::_page_submitted));
	bar->add_child(page_edit);
	page_count_label = add_label(String());
	page_next_button = _make_button(String(), TTR("Next page (Alt+Page Down)"));
	page_next_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_page_step).bind(1));
	bar->add_child(page_next_button);
	page_last_button = _make_button(String(), TTR("Last page"));
	page_last_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_page_last));
	bar->add_child(page_last_button);
	bar->add_child(memnew(VSeparator));
	page_rows_label = add_label(String());
	page_rows_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	page_size_label = add_label(String());
	page_size_label->set_theme_type_variation(SNAME("FileDataDimLabel"));
}

void FileDataTablesDock::_build_progress_row(VBoxContainer *p_right) {
	progress_panel = _make_bar(p_right, SNAME("FileDataTitleBar"));
	progress_panel->hide();
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_name("ProgressRow");
	progress_panel->add_child(row);
	progress_label = memnew(Label);
	progress_label->set_theme_type_variation(SNAME("FileDataLabel"));
	row->add_child(progress_label);
	progress_bar = memnew(ProgressBar);
	progress_bar->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	progress_bar->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	row->add_child(progress_bar);
	Button *cancel = _make_button(TTR("Cancel"), TTR("Stop. The file and the changes stay as they are."));
	cancel->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_cancel_paged_job));
	row->add_child(cancel);
}

void FileDataTablesDock::_build_right(VBoxContainer *p_right) {
	// The toolbar of the mock-up: the mode switch, the rows, the columns, the sort order, undo and redo, the layout; the view
	// mode shows the filter field instead of the buttons that move things.
	toolbar_bar = _make_bar(p_right, SNAME("FileDataHeadBar"));
	HFlowContainer *toolbar = memnew(HFlowContainer);
	toolbar->set_theme_type_variation(SNAME("FileDataToolFlow"));
	toolbar_bar->add_child(toolbar);
	const auto add_separator = [&]() {
		VSeparator *separator = memnew(VSeparator);
		toolbar->add_child(separator);
		separators.push_back(separator);
	};
	mode_switch = memnew(FileDataModeSwitch);
	toolbar->add_child(mode_switch);
	add_separator(); // 0
	add_row_button = _make_button(String(U"+ ") + TTR("Row"), TTR("Insert a row below the selected one."));
	add_row_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_add_row));
	toolbar->add_child(add_row_button);
	duplicate_button = _make_button(TTR("Duplicate"), TTR("Copy the selected rows. The key of a copy is typed in."));
	duplicate_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_duplicate_rows));
	toolbar->add_child(duplicate_button);
	delete_button = _make_button(TTR("Delete"), TTR("Delete the selected rows."));
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_delete_rows));
	toolbar->add_child(delete_button);
	row_up_button = _make_button(U"↑", TTR("Move the selected rows up."));
	row_up_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_move_rows).bind(-1));
	toolbar->add_child(row_up_button);
	row_down_button = _make_button(U"↓", TTR("Move the selected rows down."));
	row_down_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_move_rows).bind(1));
	toolbar->add_child(row_down_button);
	add_separator(); // 1
	add_column_button = _make_button(String(U"+ ") + TTR("Column"), TTR("Add a column after the selected one."));
	add_column_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_add_column_requested));
	toolbar->add_child(add_column_button);
	column_left_button = _make_button(U"←", TTR("Move the selected column to the left."));
	column_left_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_move_column).bind(-1));
	toolbar->add_child(column_left_button);
	column_right_button = _make_button(U"→", TTR("Move the selected column to the right."));
	column_right_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_move_column).bind(1));
	toolbar->add_child(column_right_button);
	add_separator(); // 2
	apply_sort_button = _make_button(TTR("Apply Sort Order"), TTR("Write the sorted order of the rows into the file. Sorting by a column title only changes the view."));
	apply_sort_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_apply_sort_order));
	toolbar->add_child(apply_sort_button);
	add_separator(); // 3
	add_separator(); // 4
	undo_button = _make_button(U"↶", TTR("Undo"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_undo));
	toolbar->add_child(undo_button);
	redo_button = _make_button(U"↷", TTR("Redo"));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_redo));
	toolbar->add_child(redo_button);
	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);
	layout_button = memnew(MenuButton);
	layout_button->set_theme_type_variation(SNAME("FileDataFlatButton"));
	layout_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	layout_button->set_tooltip_text(TTR("DataLayout: gives every column a type, so cells get the right editor and a value that does not fit is red."));
	layout_button->get_popup()->add_item(TTR("No Layout"), LAYOUT_MENU_NONE);
	layout_button->get_popup()->add_item(TTR("Load Layout..."), LAYOUT_MENU_LOAD);
	layout_button->get_popup()->add_item(TTR("Create Layout from This Table..."), LAYOUT_MENU_CREATE);
	layout_button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTablesDock::_layout_menu_id_pressed));
	toolbar->add_child(layout_button);
	rows_filter_edit = memnew(LineEdit);
	rows_filter_edit->set_placeholder(TTR("Filter rows"));
	rows_filter_edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
	rows_filter_edit->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
	rows_filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &FileDataTablesDock::_rows_filter_changed));
	rows_filter_edit->connect(SceneStringName(text_submitted), callable_mp(this, &FileDataTablesDock::_filter_submitted));
	toolbar->add_child(rows_filter_edit);
	filter_timer = memnew(Timer);
	filter_timer->set_one_shot(true);
	filter_timer->set_wait_time(0.3);
	filter_timer->connect("timeout", callable_mp(this, &FileDataTablesDock::_filter_whole_file));
	add_child(filter_timer);

	// The amber note of the View Mode.
	notice_bar = _make_bar(p_right, SNAME("FileDataNoticeBar"));
	notice_label = memnew(Label);
	notice_label->set_theme_type_variation(SNAME("FileDataNoticeLabel"));
	// Wraps in a narrow dock instead of cutting the hint how to edit (#879).
	notice_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	notice_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	notice_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	notice_bar->add_child(notice_label);

	// Why a Parquet file is view only or broken (`tables-dock-parquet.png`).
	alert_bar = _make_bar(p_right, SNAME("FileDataNoticeBar"));
	alert_bar->hide();
	HBoxContainer *alert_row = memnew(HBoxContainer);
	alert_bar->add_child(alert_row);
	alert_icon = memnew(TextureRect);
	alert_icon->set_stretch_mode(TextureRect::STRETCH_KEEP);
	alert_icon->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	alert_row->add_child(alert_icon);
	alert_label = memnew(Label);
	alert_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	alert_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	alert_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	alert_row->add_child(alert_label);

	grid = memnew(FileDataTablesGrid);
	grid->set_theme_type_variation(SNAME("FileDataGrid"));
	grid->set_commit_edits(false);
	grid->set_row_header(DataTableGrid::ROW_HEADER_NUMBERS);
	grid->set_column_types_visible(false);
	grid->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	grid->connect("cell_edited", callable_mp(this, &FileDataTablesDock::_cell_edited));
	grid->connect("cell_activated", callable_mp(this, &FileDataTablesDock::_cell_activated));
	grid->connect("cells_pasted", callable_mp(this, &FileDataTablesDock::_cells_pasted));
	grid->connect("cells_refused", callable_mp(this, &FileDataTablesDock::_cells_refused));
	grid->connect("cell_clicked", callable_mp(this, &FileDataTablesDock::_cell_clicked));
	grid->connect("row_add_requested", callable_mp(this, &FileDataTablesDock::_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &FileDataTablesDock::_rows_removal_requested));
	grid->connect("column_title_clicked", callable_mp(this, &FileDataTablesDock::_column_title_clicked));
	grid->connect("column_edit_requested", callable_mp(this, &FileDataTablesDock::_column_edit_requested));
	grid->connect("selection_changed", callable_mp(this, &FileDataTablesDock::_selection_changed));
	grid->connect("sort_changed", callable_mp(this, &FileDataTablesDock::_selection_changed)); // Apply Sort Order, row moves.
	grid->connect("sort_changed", callable_mp(this, &FileDataTablesDock::_sort_changed));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &FileDataTablesDock::_page_input)); // Before the grid takes Page Up itself.
	p_right->add_child(grid);
	no_rows_label = memnew(Label(TTR("This table has no rows.")));
	no_rows_label->set_theme_type_variation(SNAME("FileDataDimLabel"));
	no_rows_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	no_rows_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	no_rows_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	no_rows_label->hide();
	grid->add_child(no_rows_label);
	no_rows_label->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	// Nothing to show: no file, a parse error, an empty CSV, a file without a table.
	empty_box = memnew(VBoxContainer);
	empty_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	empty_box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	empty_box->set_theme_type_variation(SNAME("FileDataEmptyBox"));
	p_right->add_child(empty_box);
	empty_label = memnew(Label);
	empty_label->set_theme_type_variation(SNAME("FileDataLabel"));
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	empty_box->add_child(empty_label);
	empty_hint_label = memnew(Label);
	empty_hint_label->set_theme_type_variation(SNAME("FileDataDimLabel"));
	empty_hint_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_hint_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_hint_label->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	empty_box->add_child(empty_hint_label);
	first_column_button = _make_button(TTR("Add First Column"), TTR("Write a header line with one column into the empty file."));
	first_column_button->set_theme_type_variation(SNAME("FileDataPrimaryButton"));
	first_column_button->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
	first_column_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataTablesDock::_add_first_column));
	empty_box->add_child(first_column_button);

	_build_page_bar(p_right);
	_build_progress_row(p_right);

	status_bar = _make_bar(p_right, SNAME("FileDataTitleBar"));
	HBoxContainer *status = memnew(HBoxContainer);
	status->set_theme_type_variation(SNAME("FileDataStatusRow"));
	status_bar->add_child(status);
	status_label = memnew(Label);
	status_label->set_theme_type_variation(SNAME("FileDataSmallDimLabel"));
	status_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	status_label->set_clip_text(true);
	status->add_child(status_label);
	status_issues_label = memnew(Label);
	status_issues_label->set_theme_type_variation(SNAME("FileDataSmallDimLabel"));
	status->add_child(status_issues_label);

	row_menu = memnew(PopupMenu);
	row_menu->add_item(String(U"+ ") + TTR("Row"), ROW_MENU_ADD);
	row_menu->add_item(TTR("Duplicate"), ROW_MENU_DUPLICATE);
	row_menu->add_item(TTR("Delete"), ROW_MENU_DELETE);
	row_menu->add_separator();
	row_menu->add_item(TTR("Move Up"), ROW_MENU_MOVE_UP);
	row_menu->add_item(TTR("Move Down"), ROW_MENU_MOVE_DOWN);
	row_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTablesDock::_row_menu_id_pressed));
	add_child(row_menu);

	catalog_column_menu = memnew(PopupMenu);
	catalog_column_menu->connect(SceneStringName(id_pressed), callable_mp(this, &FileDataTablesDock::_catalog_column_menu_id_pressed));
	add_child(catalog_column_menu);

	comment_dialog = memnew(ConfirmationDialog);
	comment_dialog->set_title(TTR("Comments Will Be Removed"));
	comment_dialog->set_ok_button_text(TTR("Edit Anyway"));
	comment_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTablesDock::_comment_loss_accepted));
	add_child(comment_dialog);

	retype_dialog = memnew(ConfirmationDialog);
	retype_dialog->set_title(TTR("Change Column Type"));
	retype_dialog->set_ok_button_text(TTR("Change"));
	retype_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	retype_dialog->get_ok_button()->set_theme_type_variation(SNAME("FileDataPrimaryButton"));
	retype_dialog->get_cancel_button()->set_theme_type_variation(SNAME("FileDataButton"));
	retype_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTablesDock::_retype_paged_column));
	add_child(retype_dialog);

	column_dialog = memnew(ConfirmationDialog);
	column_dialog->set_title(TTR("Add Column"));
	column_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	column_dialog->get_ok_button()->set_theme_type_variation(SNAME("FileDataPrimaryButton"));
	column_dialog->get_cancel_button()->set_theme_type_variation(SNAME("FileDataButton"));
	VBoxContainer *column_box = memnew(VBoxContainer);
	column_dialog->add_child(column_box);
	Label *column_label = memnew(Label(TTR("Name")));
	column_label->set_theme_type_variation(SNAME("FileDataHeadLabel"));
	column_box->add_child(column_label);
	column_name_edit = memnew(LineEdit);
	column_name_edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
	column_name_edit->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	column_box->add_child(column_name_edit);
	column_dialog->register_text_enter(column_name_edit);
	column_dialog->connect(SceneStringName(confirmed), callable_mp(this, &FileDataTablesDock::_add_column_confirmed));
	add_child(column_dialog);

	layout_dialog = memnew(EditorFileDialog);
	layout_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	layout_dialog->clear_filters();
	layout_dialog->add_filter("*.tres,*.res", TTR("DataLayout"));
	layout_dialog->connect("file_selected", callable_mp(this, &FileDataTablesDock::_layout_file_selected));
	add_child(layout_dialog);

	pot_dialog = memnew(EditorFileDialog);
	pot_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	pot_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	pot_dialog->add_filter("*.pot", TTR("gettext Template"));
	pot_dialog->connect("file_selected", callable_mp(this, &FileDataTablesDock::save_pot));
	add_child(pot_dialog);
}

void FileDataTablesDock::_apply_style() {
	// The controls hold their look as type variations of the editor theme; the icons come from the editor theme as well.
	// Move and undo/redo are the glyphs of the mock-up (`tables-dock-edit.png`).
	layout_button->set_button_icon(get_editor_theme_icon(SNAME("GuiDropdown")));
	layout_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	layout_button->set_expand_icon(false);
	page_first_button->set_button_icon(get_editor_theme_icon(SNAME("PageFirst")));
	page_previous_button->set_button_icon(get_editor_theme_icon(SNAME("PagePrevious")));
	page_next_button->set_button_icon(get_editor_theme_icon(SNAME("PageNext")));
	page_last_button->set_button_icon(get_editor_theme_icon(SNAME("PageLast")));
	kind_icons.clear();
	_queue_update(); // The kind icons.
}

void FileDataTablesDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->connect(SNAME("resource_removed"), callable_mp(this, &FileDataTablesDock::resource_removed));
				FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &FileDataTablesDock::file_removed));
				FileSystemDock::get_singleton()->connect(SNAME("folder_removed"), callable_mp(this, &FileDataTablesDock::folder_removed));
				FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &FileDataTablesDock::file_moved));
			}
			if (EditorNode::get_singleton()) {
				// The Script tab saves a data file through the editor, not through its document.
				EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &FileDataTablesDock::resource_saved));
				EditorNode::get_singleton()->connect(SNAME("scene_saved"), callable_mp(this, &FileDataTablesDock::_scene_saved));
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (work_jobs(JOB_FRAME_USEC)) {
				set_process_internal(false);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			finish_saves(); // The editor closes: a Save that began is not lost.
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (grid) {
				_apply_style();
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (update_hidden && is_visible_in_tree()) {
				_queue_update();
			}
		} break;
	}
}

void FileDataTablesDock::shortcut_input(const Ref<InputEvent> &p_event) {
	if (!is_visible_in_tree() || !p_event->is_pressed()) {
		return;
	}
	const Control *focus = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
	if (!focus || !is_ancestor_of(focus)) {
		return;
	}
	_page_input(p_event);
	if (get_viewport()->is_input_handled() || Object::cast_to<LineEdit>(focus)) {
		return;
	}
	if (ED_IS_SHORTCUT("ui_undo", p_event)) {
		_undo();
		accept_event();
	} else if (ED_IS_SHORTCUT("ui_redo", p_event)) {
		_redo();
		accept_event();
	}
}

void FileDataTablesDock::_bind_methods() {
}

FileDataTablesDock::FileDataTablesDock() {
	singleton = this;
	set_name(TTRC("Tables"));
	set_icon_name("Grid");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_file_data_tables_bottom_panel", TTRC("Toggle Tables Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 320) * EDSCALE);
	set_process_shortcut_input(true);

	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	// Left: Files above Tables.
	left_panel = memnew(PanelContainer);
	left_panel->set_theme_type_variation(SNAME("FileDataPanel"));
	left_panel->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	split->add_child(left_panel);
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_theme_type_variation(SNAME("FileDataStack"));
	left_panel->add_child(left);
	_build_left(left);

	// Right: about 60 %.
	right_panel = memnew(PanelContainer);
	right_panel->set_theme_type_variation(SNAME("FileDataPanel"));
	right_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(right_panel);
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_theme_type_variation(SNAME("FileDataStack"));
	right_panel->add_child(right);
	_build_right(right);
	// The style and the first update run on NOTIFICATION_THEME_CHANGED: the theme is not reachable before the dock is in the tree.
}

FileDataTablesDock::~FileDataTablesDock() {
	for (int i = (int)open_files.size() - 1; i >= 0; i--) {
		if (open_files[i].view.is_valid()) {
			open_files[i].view->close(); // Stops a running sort.
		}
		EditorDataDocument::release_history(open_files[i].history_id);
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

// FileDataTablesDockPlugin

void FileDataTablesDockPlugin::edit(Object *p_object) {
	if (EditorDataDocument::is_text_resource(p_object) || EditorDataDocument::is_table_resource(p_object)) {
		dock->edit(Ref<Resource>(Object::cast_to<Resource>(p_object)));
	} else if (FileDataTablesDock::is_paged_file(p_object)) {
		dock->edit_paged(Ref<Resource>(Object::cast_to<Resource>(p_object)));
	} else if (FileDataTablesDock::is_binary_file(p_object)) {
		dock->edit_binary(Ref<Resource>(Object::cast_to<Resource>(p_object)));
	}
}

bool FileDataTablesDockPlugin::handles(Object *p_object) const {
	return FileDataTablesDock::can_open_automatically(p_object);
}

void FileDataTablesDockPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the list while other objects are edited.
	if (p_visible) {
		dock->make_visible();
	}
}

String FileDataTablesDockPlugin::get_unsaved_status(const String &p_for_scene) const {
	// A data file open only in a dock is saved by Ctrl+S and Save All and asked for before quitting (U9). Files of a
	// Script tab are listed by the script editor.
	if (!p_for_scene.is_empty()) {
		return String();
	}
	const PackedStringArray in_script_tabs = ScriptEditor::get_singleton() ? ScriptEditor::get_singleton()->get_script_container()->get_unsaved_files() : PackedStringArray();
	PackedStringArray message;
	for (const String &path : EditorDataDocument::get_unsaved_paths()) {
		if (!in_script_tabs.has(path)) {
			message.push_back(path);
		}
	}
	message.append_array(dock->get_unsaved_binary_paths());
	if (message.is_empty()) {
		return String();
	}
	message.insert(0, TTR("Save changes to the following data file(s) before quitting?"));
	return String("\n").join(message);
}

void FileDataTablesDockPlugin::save_external_data() {
	FileDataTablesDock::save_all();
}

bool FileDataTablesDockPlugin::build() {
	dock->finish_saves(); // The game reads the saved file.
	return true;
}

FileDataTablesDockPlugin::FileDataTablesDockPlugin() {
	dock = memnew(FileDataTablesDock);
	EditorDockManager::get_singleton()->add_dock(dock);
	dock->close();
}
