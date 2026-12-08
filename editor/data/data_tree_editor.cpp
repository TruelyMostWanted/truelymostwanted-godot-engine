/**************************************************************************/
/*  data_tree_editor.cpp                                                  */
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

#include "data_tree_editor.h"

#include "core/input/input_event.h"
#include "core/io/config_file.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_data_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/variant/typed_array.h"
#include "editor/data/data_schema_picker.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/data_table_editor.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/script/data_table_schema_lookup.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

// DataTreeEditor

String DataTreeEditor::_get_error(const Resource *p_resource) {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(p_resource)) {
		return format->get_error_message();
	}
	return String();
}

Ref<DataTreeAdapter> DataTreeEditor::_create_adapter(const Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	if (!resource) {
		return Ref<DataTreeAdapter>();
	}
	const INI *ini = Object::cast_to<INI>(p_object);
	if (ini && !ini->is_recognized_path(ini->get_path())) {
		return Ref<DataTreeAdapter>(); // No path: nothing to save from the dock.
	}
	return DataTreeAdapter::create_for(Ref<Resource>(const_cast<Resource *>(resource)));
}

bool DataTreeEditor::can_edit(const Object *p_object) {
	return _create_adapter(p_object).is_valid();
}

bool DataTreeEditor::can_open_automatically(const Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	if (!resource) {
		return false;
	}
	// The cheap checks first: the adapters are built only for a file the dock would take.
	const String path = resource->get_path();
	if (path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > DataFileTable::AUTO_OPEN_SIZE) {
		return false;
	}
	return can_edit(p_object) && !DataTableEditor::can_open_automatically(p_object);
}

DataTreeEditor::OpenFile *DataTreeEditor::_get_current_file() {
	return current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
}

bool DataTreeEditor::_is_unsaved(const OpenFile &p_file) const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return undo_redo->has_history(p_file.history_id) && undo_redo->is_history_unsaved(p_file.history_id);
}

bool DataTreeEditor::_can_edit() {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null()) {
		return false;
	}
	// Text typed in the Script tab since its last idle parse comes first, so the edit works on the current text.
	const String error = DataTableActions::take_over_text(file->resource);
	if (!error.is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), error));
		return false;
	}
	return true;
}

void DataTreeEditor::_select_container(OpenFile &p_file, const PackedStringArray &p_path) {
	if (p_file.table.is_valid() && p_file.table->get_location().key == Variant(DataTreeAdapter::join_path(p_path)) && p_file.table->get_location().single_as_row != p_file.as_record) {
		return;
	}
	DataFileTable::Location location;
	location.kind = SNAME("document");
	location.key = DataTreeAdapter::join_path(p_path);
	location.name = p_file.adapter->format_path(p_path);
	location.single_as_row = !p_file.as_record;
	p_file.table = DataFileTable::create_for(p_file.resource, location);
	if (p_file.table.is_valid() && p_file.schema.is_valid()) {
		p_file.table->set_hint_schema(p_file.schema);
	}
	// The parents stay open, so the container shows in the tree.
	for (int i = 0; i < p_path.size(); i++) {
		const String parent = DataTreeAdapter::join_path(p_path.slice(0, i));
		if (!p_file.expanded.has(parent)) {
			p_file.expanded.push_back(parent);
		}
	}
}

bool DataTreeEditor::is_shown_as_record(const String &p_file) {
	const PackedStringArray files = EditorSettings::get_singleton()->get_project_metadata("data_tree", "as_record_files", PackedStringArray());
	return !p_file.is_empty() && files.has(p_file);
}

void DataTreeEditor::set_shown_as_record(const String &p_file, bool p_as_record) {
	PackedStringArray files = EditorSettings::get_singleton()->get_project_metadata("data_tree", "as_record_files", PackedStringArray());
	if (p_file.is_empty() || files.has(p_file) == p_as_record) {
		return;
	}
	if (p_as_record) {
		files.push_back(p_file);
	} else {
		files.erase(p_file);
	}
	EditorSettings::get_singleton()->set_project_metadata("data_tree", "as_record_files", files);
}

void DataTreeEditor::_view_selected(int p_index) {
	OpenFile *file = _get_current_file();
	if (!file || file->as_record == (p_index == 1)) {
		return;
	}
	if (file->table.is_null() || !file->table->is_single_record()) {
		view_button->select(file->as_record ? 1 : 0); // The switch is for a single node only.
		return;
	}
	file->table->flush();
	file->as_record = p_index == 1;
	set_shown_as_record(file->resource->get_path(), file->as_record);
	// A new table: the edits in the history keep the table of the other view.
	_select_container(*file, DataTreeAdapter::split_path(String(file->table->get_location().key)));
	tree_dirty = true; // The row counts in the tree.
	_queue_update();
}

void DataTreeEditor::_set_message(const String &p_message) {
	message = p_message;
	_update_status();
}

void DataTreeEditor::_show_error(Error p_error) {
	switch (p_error) {
		case OK:
			return;
		case ERR_ALREADY_EXISTS:
			_set_message(TTR("This name is taken."));
			break;
		case ERR_DOES_NOT_EXIST:
			_set_message(TTR("This node no longer exists."));
			break;
		case ERR_INVALID_DATA:
			_set_message(TTR("This name cannot be written in this format (in INI: \"=\", a leading \"#\" or a line break in a key, a line break in a section name)."));
			break;
		default:
			_set_message(TTR("Not possible in this format here (an empty name, a null value in INI, or a list item that has no name)."));
			break;
	}
}

String DataTreeEditor::get_rows_suffix(int p_count) {
	return vformat(TTRN(" (%d row)", " (%d rows)", p_count), p_count);
}

int DataTreeEditor::get_row_count(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, bool p_single_as_row) {
	const Variant data = p_adapter->get_container(p_path);
	if (p_single_as_row && !Object::cast_to<CSV>(p_adapter->get_resource().ptr()) && DataTableRecords::is_single_record(data)) {
		return 1;
	}
	if (data.get_type() == Variant::ARRAY) {
		return Array(data).size();
	}
	if (data.get_type() == Variant::DICTIONARY) {
		return Dictionary(data).size();
	}
	return p_adapter->get_child_count(p_path);
}

void DataTreeEditor::_fill_item(TreeItem *p_item) {
	OpenFile *file = _get_current_file();
	ERR_FAIL_NULL(file);
	const PackedStringArray path = p_item->get_metadata(0);
	p_item->clear_children();
	if (path.is_empty() && file->table.is_valid() && String(file->table->get_location().key).is_empty()) {
		p_item->select(0); // The root; the other items are selected by their parent.
	}
	const bool named = file->adapter->get_kind(path) == DataTreeAdapter::NODE_KIND_NAMED;
	LocalVector<DataTreeAdapter::Entry> entries;
	file->adapter->get_children(path, 0, -1, entries);
	for (const DataTreeAdapter::Entry &entry : entries) {
		if (entry.kind == DataTreeAdapter::NODE_KIND_VALUE) {
			continue; // Values are in the table.
		}
		PackedStringArray child_path = path;
		child_path.push_back(entry.segment);
		TreeItem *child = tree->create_item(p_item);
		ERR_FAIL_NULL(child);
		child->set_text(0, entry.key);
		child->set_suffix(0, get_rows_suffix(get_row_count(file->adapter.ptr(), child_path, !file->as_record)));
		child->set_icon(0, get_editor_theme_icon(entry.kind == DataTreeAdapter::NODE_KIND_INDEXED ? SNAME("Array") : SNAME("Dictionary")));
		child->set_tooltip_text(0, file->adapter->format_path(child_path));
		if (entry.issue_count > 0) {
			// The problems of the format's checks (Markdown): a warning icon, the count and the first message.
			child->set_icon(0, get_editor_theme_icon(SNAME("NodeWarning")));
			child->set_suffix(0, child->get_suffix(0) + "  " + vformat(TTRN("(%d issue)", "(%d issues)", entry.issue_count), entry.issue_count));
			child->set_tooltip_text(0, child->get_tooltip_text(0) + "\n" + entry.issue);
		}
		child->set_metadata(0, child_path);
		child->set_editable(0, named); // List items have no name to change.
		if (file->table.is_valid() && String(file->table->get_location().key) == DataTreeAdapter::join_path(child_path)) {
			child->select(0); // Also when it is collapsed (a container that was just added).
		}
		if (file->expanded.has(DataTreeAdapter::join_path(child_path))) {
			_fill_item(child);
			child->set_collapsed(false);
		} else {
			child->set_collapsed(true);
			if (entry.child_count > 0) {
				tree->create_item(child); // Shows the arrow; the children are built on expand.
			}
		}
	}
}

void DataTreeEditor::_build_tree() {
	building = true;
	tree->clear();
	OpenFile *file = _get_current_file();
	if (file) {
		TreeItem *root = tree->create_item();
		const String path = file->resource->get_path();
		root->set_text(0, path.is_empty() ? vformat(TTR("[unsaved %s]"), file->resource->get_class()) : path.get_file());
		root->set_suffix(0, get_rows_suffix(get_row_count(file->adapter.ptr(), PackedStringArray(), !file->as_record)));
		root->set_icon(0, EditorNode::get_singleton()->get_object_icon(file->resource.ptr(), "File"));
		root->set_tooltip_text(0, path);
		root->set_metadata(0, PackedStringArray());
		_fill_item(root);
		if (tree->get_selected()) {
			tree->scroll_to_item(tree->get_selected());
		}
	}
	building = false;
}

void DataTreeEditor::_item_collapsed(TreeItem *p_item) {
	OpenFile *file = _get_current_file();
	if (building || !file) {
		return;
	}
	const String id = DataTreeAdapter::join_path(p_item->get_metadata(0));
	if (p_item->is_collapsed()) {
		file->expanded.erase(id);
		return;
	}
	if (!file->expanded.has(id)) {
		file->expanded.push_back(id);
	}
	const TreeItem *first = p_item->get_first_child();
	if (first && first->get_metadata(0).get_type() == Variant::NIL) {
		callable_mp(this, &DataTreeEditor::_fill_expanded).call_deferred(p_item->get_metadata(0));
	}
}

void DataTreeEditor::_fill_expanded(const PackedStringArray &p_path) {
	TreeItem *item = tree->get_root();
	for (int depth = 0; item && depth < p_path.size(); depth++) {
		TreeItem *child = item->get_first_child();
		while (child && PackedStringArray(child->get_metadata(0)) != p_path.slice(0, depth + 1)) {
			child = child->get_next();
		}
		item = child;
	}
	const TreeItem *first = item ? item->get_first_child() : nullptr;
	if (!item || item->is_collapsed() || !first || first->get_metadata(0).get_type() != Variant::NIL) {
		return; // Rebuilt, collapsed again or already filled.
	}
	building = true;
	_fill_item(item);
	building = false;
}

void DataTreeEditor::_tree_item_selected() {
	OpenFile *file = _get_current_file();
	const TreeItem *item = tree->get_selected();
	if (building || !file || !item) {
		return;
	}
	_select_container(*file, item->get_metadata(0));
	message = String();
	_queue_update();
}

void DataTreeEditor::_tree_item_activated() {
	TreeItem *item = tree->get_selected();
	if (item && item->is_editable(0)) {
		tree->edit_selected(true);
	}
}

void DataTreeEditor::_tree_item_edited() {
	TreeItem *item = tree->get_edited() ? tree->get_edited() : tree->get_selected(); // Selected: emitted by a script.
	if (building || !item) {
		return;
	}
	const PackedStringArray path = item->get_metadata(0);
	const String key = item->get_text(0).strip_edges();
	if (path.is_empty() || key == path[path.size() - 1] || !_run_tree_edit(TTR("Rename"), TREE_RENAME, path, key)) {
		tree_dirty = true; // Shows the name again (not while the tree emits the signal: the update is deferred).
		_queue_update();
	}
}

void DataTreeEditor::_tree_item_mouse_selected(const Vector2 &p_position, int p_mouse_button) {
	TreeItem *item = tree->get_selected();
	if (p_mouse_button != (int)MouseButton::RIGHT || !item) {
		return;
	}
	const bool root = item == tree->get_root();
	tree_menu->set_item_disabled(tree_menu->get_item_index(TREE_RENAME), !item->is_editable(0));
	tree_menu->set_item_disabled(tree_menu->get_item_index(TREE_OPEN_AS_TABLE), _get_current_file() == nullptr || _get_current_file()->table.is_null());
	tree_menu->set_item_disabled(tree_menu->get_item_index(TREE_REMOVE), root);
	tree_menu->set_position(tree->get_screen_position() + p_position);
	tree_menu->reset_size();
	tree_menu->popup();
}

void DataTreeEditor::_tree_menu_id_pressed(int p_id) {
	OpenFile *file = _get_current_file();
	const TreeItem *item = tree->get_selected();
	if (!file || !item) {
		return;
	}
	const PackedStringArray path = item->get_metadata(0);
	switch (p_id) {
		case TREE_ADD_CONTAINER:
		case TREE_ADD_LIST: {
			const bool list = file->adapter->get_kind(path) == DataTreeAdapter::NODE_KIND_INDEXED;
			String key = p_id == TREE_ADD_LIST ? "new_list" : "new_container";
			DataTreeAdapter::Entry existing;
			for (int i = 2; !list; i++) {
				PackedStringArray candidate = path;
				candidate.push_back(key);
				if (!file->adapter->get_entry(candidate, existing)) {
					break;
				}
				key = (p_id == TREE_ADD_LIST ? "new_list_" : "new_container_") + itos(i);
			}
			if (_run_tree_edit(p_id == TREE_ADD_LIST ? TTR("Add List") : TTR("Add Container"), p_id, path, key)) {
				PackedStringArray added = path;
				added.push_back(list ? itos(file->adapter->get_child_count(path) - 1) : key);
				_select_container(*file, added);
			}
		} break;
		case TREE_RENAME:
			tree->edit_selected(true);
			break;
		case TREE_OPEN_AS_TABLE:
			_open_as_table();
			break;
		case TREE_REMOVE:
			if (!path.is_empty() && _run_tree_edit(TTR("Remove"), TREE_REMOVE, path, String())) {
				_select_container(*file, path.slice(0, path.size() - 1));
			}
			break;
	}
}

void DataTreeEditor::_apply_tree_edit(int p_edit, const PackedStringArray &p_path, const String &p_key) {
	OpenFile *file = _get_current_file();
	ERR_FAIL_NULL(file);
	switch (p_edit) {
		case TREE_ADD_CONTAINER:
			tree_error = file->adapter->add_container(p_path, p_key, DataTreeAdapter::NODE_KIND_NAMED);
			break;
		case TREE_ADD_LIST:
			tree_error = file->adapter->add_container(p_path, p_key, DataTreeAdapter::NODE_KIND_INDEXED);
			break;
		case TREE_RENAME:
			tree_error = file->adapter->rename(p_path, p_key);
			break;
		case TREE_REMOVE:
			tree_error = file->adapter->remove(p_path);
			break;
	}
}

bool DataTreeEditor::_run_tree_edit(const String &p_action, int p_edit, const PackedStringArray &p_path, const String &p_key) {
	if (!_can_edit()) {
		return false;
	}
	OpenFile *file = _get_current_file();
	tree_error = OK;
	// One action of the file's history, undone with the text of the file like the edits of the table.
	DataTableActions::run(file->history_id, p_action, file->table, callable_mp(this, &DataTreeEditor::_apply_tree_edit).bind(p_edit, p_path, p_key), Callable());
	_show_error(tree_error);
	if (tree_error == OK && p_edit == TREE_RENAME) {
		PackedStringArray renamed = p_path;
		renamed.set(renamed.size() - 1, p_key);
		_select_container(*file, renamed);
	}
	tree_dirty = true;
	_queue_update();
	return tree_error == OK;
}

void DataTreeEditor::_open_as_table() {
	const OpenFile *file = _get_current_file();
	DataTableEditor *data_table_editor = DataTableEditor::get_singleton();
	if (!file || file->table.is_null() || !data_table_editor) {
		return;
	}
	data_table_editor->edit(file->resource, file->table->get_location().key);
	data_table_editor->make_visible();
}

void DataTreeEditor::_schema_changed(const Ref<Resource> &p_schema) {
	OpenFile *file = _get_current_file();
	if (file) {
		file->schema = p_schema;
		if (file->table.is_valid()) {
			file->table->set_hint_schema(file->schema);
		}
		_queue_update();
	}
}

// A nested container is no value of the row: it is selected in the tree, where it is a table of its own.
void DataTreeEditor::_cell_activated(int p_row, int p_column) {
	OpenFile *file = _get_current_file();
	if (!file || file->table.is_null() || p_row >= file->table->get_row_count() || p_column >= file->table->get_column_count()) {
		return;
	}
	const PackedStringArray path = file->table->get_cell_path(p_row, p_column);
	if (!path.is_empty()) {
		_select_container(*file, path);
		message = String();
		tree_dirty = true;
		_queue_update();
	}
}

void DataTreeEditor::_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_can_edit()) {
		return;
	}
	const Ref<DataFileTable> table = _get_current_file()->table;
	if (p_row >= table->get_row_count() || p_column >= table->get_column_count()) {
		return; // The text taken over has fewer values.
	}
	if (table->is_cell_read_only(p_row, p_column)) {
		_set_message(TTR("This cell is read-only."));
		return;
	}
	if (!DataTableActions::set_cells(_get_current_file()->history_id, table, PackedInt32Array({ p_row }), PackedInt32Array({ p_column }), Array{ p_value })) {
		_set_message(TTR("Nothing changed: the cell has this value already."));
	}
	_show_error(table->take_last_error());
}

void DataTreeEditor::_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_can_edit()) {
		return;
	}
	const Ref<DataFileTable> table = _get_current_file()->table;
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array cell_values;
	for (int i = 0; i < p_rows.size(); i++) {
		if (p_rows[i] < table->get_row_count() && p_columns[i] < table->get_column_count() && !table->is_cell_read_only(p_rows[i], p_columns[i])) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			cell_values.push_back(p_values[i]);
		}
	}
	if (rows.is_empty() || !DataTableActions::set_cells(_get_current_file()->history_id, table, rows, columns, cell_values, TTR("Paste Cells"))) {
		_set_message(TTR("Nothing changed: the cells have these values already, or are read-only."));
	}
	_show_error(table->take_last_error());
}

void DataTreeEditor::_add_row() {
	if (!_can_edit()) {
		return;
	}
	OpenFile *file = _get_current_file();
	const int row = DataTableActions::insert_row(file->history_id, file->table, file->table->get_row_count());
	_show_error(file->table->take_last_error());
	if (row >= 0 && row < file->table->get_row_count()) {
		grid->select_cell(row, 0);
		grid->ensure_cell_visible(row, 0);
	}
}

void DataTreeEditor::_rows_removal_requested(const PackedInt32Array &p_rows) {
	if (_can_edit()) {
		OpenFile *file = _get_current_file();
		DataTableActions::remove_rows(file->history_id, file->table, p_rows);
		_show_error(file->table->take_last_error());
	}
}

void DataTreeEditor::_undo_redo(bool p_redo) {
	OpenFile *file = _get_current_file();
	const String action = file ? DataTableActions::step_history(file->history_id, p_redo) : String();
	if (!action.is_empty()) {
		message = vformat(p_redo ? TTR("Redo: %s") : TTR("Undo: %s"), action);
		// An undo gives the file its exact text back: while the file keeps its text, nothing is lost any more.
		const TextDataFile *format = Object::cast_to<TextDataFile>(file->resource.ptr());
		if (format && !format->get_parsed_text().is_empty()) {
			if (file->adapter.is_valid()) {
				file->adapter->clear_text_notice();
			}
			if (file->table.is_valid()) {
				file->table->clear_text_notice();
			}
		}
	}
	tree_dirty = true;
	_queue_update();
}

void DataTreeEditor::_save() {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	if (!DataTableActions::take_over_text(file->resource).is_empty()) {
		_set_message(vformat(TTR("Fix the text first: %s"), _get_error(file->resource.ptr())));
		return;
	}
	EditorNode::get_singleton()->save_resource(file->resource);
	if (file->adapter.is_valid()) {
		file->adapter->clear_text_notice();
	}
	if (file->table.is_valid()) {
		file->table->clear_text_notice();
	}
	TextEditorBase *text_editor = DataTableActions::get_text_editor(file->resource);
	if (text_editor && !_is_unsaved(*file)) {
		text_editor->tag_saved_version();
	}
	_update_status();
}

void DataTreeEditor::_close_file(int p_index) {
	ERR_FAIL_INDEX(p_index, (int)open_files.size());
	OpenFile &file = open_files[p_index];
	file.resource->disconnect_changed(callable_mp(this, &DataTreeEditor::_resource_changed));
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (DataTableActions::release_history(file.history_id) && undo_redo->has_history(file.history_id)) {
		undo_redo->discard_history(file.history_id); // No other dock has the file open.
	}
	open_files.remove_at(p_index);
	if (p_index < current || current >= (int)open_files.size()) {
		current--;
	}
	message = String();
	tree_dirty = true;
	_queue_update();
}

void DataTreeEditor::_request_close(const Vector<int> &p_indices) {
	pending_close.clear();
	PackedStringArray unsaved;
	for (int index : p_indices) {
		ERR_CONTINUE(index < 0 || index >= (int)open_files.size());
		pending_close.push_back(open_files[index].resource);
		// Only the last dock with the file asks: in another dock the file stays open with its edits.
		if (_is_unsaved(open_files[index]) && DataTableActions::get_history_users(open_files[index].history_id) <= 1) {
			unsaved.push_back(open_files[index].resource->get_path().get_file());
		}
	}
	if (unsaved.is_empty()) {
		_close_pending(false);
		return;
	}
	close_dialog->set_text(vformat(TTR("Save changes to the following file(s) before closing?\n%s"), String("\n").join(unsaved)));
	close_dialog->popup_centered();
}

void DataTreeEditor::_close_pending(bool p_save) {
	for (const Ref<Resource> &resource : pending_close) {
		for (uint32_t idx = 0; idx < open_files.size(); idx++) {
			if (open_files[idx].resource != resource) {
				continue;
			}
			if (p_save && _is_unsaved(open_files[idx])) {
				EditorNode::get_singleton()->save_resource(resource);
			}
			_close_file(idx);
			break;
		}
	}
	pending_close.clear();
}

void DataTreeEditor::_close_dialog_action(const StringName &p_action) {
	if (p_action == StringName("discard")) {
		close_dialog->hide();
		_close_pending(false);
	}
}

void DataTreeEditor::_update_side_bar() {
	building = true; // Selecting the item again is no click.
	side_bar->clear();
	TreeItem *root = side_bar->create_item();
	const Ref<Texture2D> close_icon = is_inside_tree() ? get_editor_theme_icon(SNAME("Close")) : Ref<Texture2D>();
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		const OpenFile &file = open_files[idx];
		const String path = file.resource->get_path();
		String file_title = path.is_empty() ? vformat(TTR("[unsaved %s]"), file.resource->get_class()) : path.get_file();
		if (_is_unsaved(file)) {
			file_title += "(*)";
		}
		TreeItem *item = side_bar->create_item(root);
		item->set_text(0, file_title);
		item->set_icon(0, EditorNode::get_singleton()->get_object_icon(file.resource.ptr(), "File"));
		item->set_tooltip_text(0, path);
		item->set_metadata(0, (int)idx);
		item->add_button(0, close_icon, 0, false, TTR("Close the file."));
		if ((int)idx == current) {
			item->select(0);
		}
	}
	building = false;
}

void DataTreeEditor::_update_status() {
	const OpenFile *file = current >= 0 && current < (int)open_files.size() ? &open_files[current] : nullptr;
	PackedStringArray parts;
	if (!message.is_empty()) {
		parts.push_back(message);
	}
	if (file) {
		parts.push_back(file->resource->get_path().get_file() + (_is_unsaved(*file) ? "(*)" : ""));
	}
	if (file && file->table.is_valid()) {
		const String key = file->table->get_location().key;
		parts.push_back(key.is_empty() ? TTR("Top level") : file->adapter->format_path(DataTreeAdapter::split_path(key)));
	}
	if (file && file->adapter.is_valid() && file->adapter->get_issue_count() > 0) {
		parts.push_back(vformat(TTRN("%d issue", "%d issues", file->adapter->get_issue_count()), file->adapter->get_issue_count()));
	}
	// The edits of the table are made through an adapter of the table, those of the tree through the one of the file.
	const String notice = file && file->adapter.is_valid() && !file->adapter->get_text_notice().is_empty() ? file->adapter->get_text_notice() : (file && file->table.is_valid() ? file->table->get_text_notice() : String());
	if (!notice.is_empty()) {
		parts.push_back(notice);
	}
	container->set_status_message(String("  |  ").join(parts));
	container->update_status();
}

void DataTreeEditor::_resource_changed() {
	message = String(); // A message of an earlier action is stale now.
	tree_dirty = true;
	_queue_update();
}

void DataTreeEditor::_queue_update() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &DataTreeEditor::_update).call_deferred();
	}
}

void DataTreeEditor::_update() {
	update_queued = false;
	_update_side_bar();
	OpenFile *file = _get_current_file();
	if (file) {
		// The table, undo/redo or a script changed the data: show it in the Script tab, so neither side overwrites
		// the other.
		DataTableActions::push_text(file->resource);
	}
	if (tree_dirty) {
		tree_dirty = false;
		_build_tree();
	}
	const Ref<DataFileTable> table = file ? file->table : Ref<DataFileTable>();
	const String error = file ? _get_error(file->resource.ptr()) : String();
	const bool editable = table.is_valid() && error.is_empty();
	const Ref<DataFileTable> shown = editable ? table : Ref<DataFileTable>();
	if (grid->get_table() != (shown.is_valid() ? shown->get_table() : Ref<DataTable>())) {
		container->reset_page_size(); // A page size chosen for the last source does not carry over.
		grid->set_source(shown);
		container->set_table(shown.is_valid() ? shown->get_table() : Ref<DataTable>());
	}
	container->set_editable(editable);
	for (int column = 0; shown.is_valid() && column < shown->get_column_count(); column++) {
		grid->set_column_editable(column, !shown->is_column_read_only(column));
		grid->set_column_expand(column, column == shown->get_column_count() - 1); // The last column uses the free width.
	}
	tree->set_visible(file != nullptr);
	if (!file) {
		container->set_empty_text(TTR("Select a JSON, YAML, TOML, INI, CFG or XML file, or a CSV with the header Path,Key,Value, in the FileSystem dock. Files with table-shaped data open in the Data Table dock; \"Open in Data Tree Dock\" in the context menu opens them here."));
	} else if (!error.is_empty()) {
		container->set_empty_text(vformat(TTR("The text can't be parsed: %s"), error));
	} else {
		container->set_empty_text(String());
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const UndoRedo *history = file && undo_redo->has_history(file->history_id) ? undo_redo->get_history_undo_redo(file->history_id) : nullptr;
	container->set_undo_enabled(history && history->has_undo());
	container->set_redo_enabled(history && history->has_redo());
	open_table_button->set_disabled(!editable);
	const bool single = editable && shown->is_single_record();
	view_button->set_visible(single);
	view_button->select(file && file->as_record ? 1 : 0);
	// A single node as one row has no rows to add or remove; its values are columns.
	int64_t buttons = DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO;
	if (!single || file->as_record) {
		buttons |= DataTableContainer::TOOLBAR_ADD_ROW | DataTableContainer::TOOLBAR_REMOVE_ROWS;
	}
	if (int64_t(container->get_toolbar_buttons()) != buttons) {
		container->set_toolbar_buttons(buttons);
	}
	save_button->set_disabled(!file);
	file_menu->set_disabled(!file);
	schema_picker->set_visible(editable);
	schema_picker->set_edited_resource(file ? file->schema : Ref<DataTableSchema>());
	schema_picker->set_source(shown, file ? file->resource->get_path() : String());
	_update_status();
}

void DataTreeEditor::_file_menu_id_pressed(int p_id) {
	OpenFile *file = _get_current_file();
	if (!file) {
		return;
	}
	switch (p_id) {
		case FILE_SAVE:
			_save();
			break;
		case FILE_OPEN_TEXT:
			if (ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->edit(file->resource, true)) {
				EditorInterface::get_singleton()->set_main_screen_editor("Script");
			}
			break;
		case FILE_SHOW_IN_FILESYSTEM:
			if (file->resource->get_path().is_resource_file() && FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->navigate_to_path(file->resource->get_path());
			}
			break;
		case FILE_CLOSE:
			_request_close({ current });
			break;
		case FILE_CLOSE_OTHERS:
		case FILE_CLOSE_ALL: {
			Vector<int> indices;
			for (int idx = 0; idx < (int)open_files.size(); idx++) {
				if (p_id == FILE_CLOSE_ALL || idx != current) {
					indices.push_back(idx);
				}
			}
			_request_close(indices);
		} break;
	}
}

void DataTreeEditor::_file_selected() {
	const TreeItem *item = side_bar->get_selected();
	if (building || !item) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index != current) {
		current = index;
		message = String();
		tree_dirty = true;
		_queue_update();
	}
}

void DataTreeEditor::_file_menu_requested(const Vector2 &p_position, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::RIGHT) {
		side_bar_menu->set_position(side_bar->get_screen_position() + p_position);
		side_bar_menu->reset_size();
		side_bar_menu->popup();
	}
}

void DataTreeEditor::_file_button_clicked(TreeItem *p_item, int p_column, int p_id, int p_mouse_button) {
	if (p_mouse_button == (int)MouseButton::LEFT) {
		_request_close({ (int)p_item->get_metadata(0) });
	}
}

void DataTreeEditor::_resource_saved(Object *p_resource) {
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource.ptr() != p_resource) {
			continue;
		}
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		if (undo_redo->has_history(open_files[idx].history_id)) {
			undo_redo->set_history_as_saved(open_files[idx].history_id);
		}
		if ((int)idx == current) {
			message = vformat(TTR("Saved \"%s\"."), open_files[idx].resource->get_path());
		}
		_queue_update();
	}
}

void DataTreeEditor::_dock_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key_event = p_event;
	if (key_event.is_null() || !key_event->is_pressed() || key_event->is_echo()) {
		return; // Shortcuts match released keys too: Ctrl+S would save twice.
	}
	if (ED_IS_SHORTCUT("editor/save_scene", p_event)) {
		_save();
	} else if (p_event->is_action_pressed(SNAME("ui_redo"), false, true)) {
		// Before ui_undo: Ctrl+Shift+Z also matches Ctrl+Z without exact matching.
		_undo_redo(true);
	} else if (p_event->is_action_pressed(SNAME("ui_undo"), false, true)) {
		_undo_redo(false);
	} else {
		return;
	}
	get_viewport()->set_input_as_handled();
}

void DataTreeEditor::_filesystem_changed() {
	PackedStringArray closed;
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		const String path = open_files[idx].resource->get_path();
		if (path.is_resource_file() && !FileAccess::exists(path)) {
			// Deleted or moved outside of the editor: Save would write the old file again (#403).
			closed.push_back(path.get_file());
			_close_file(idx);
		}
	}
	if (!closed.is_empty()) {
		message = vformat(TTR("Deleted or moved outside of the editor, closed: %s"), String(", ").join(closed));
	}
	tree_dirty = true; // Moved in the FileSystem dock: the resources have their new paths.
	_queue_update();
}

void DataTreeEditor::_restore_focus(ObjectID p_focus_owner) {
	// Opening a file raises the dock without taking the keyboard focus (#464).
	Control *previous = ObjectDB::get_instance<Control>(p_focus_owner);
	const Viewport *viewport = get_viewport();
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (previous && previous->is_visible_in_tree() && focus_owner && is_ancestor_of(focus_owner)) {
		previous->grab_focus(true);
	}
}

void DataTreeEditor::save_layout_to_config(Ref<ConfigFile> &p_layout, const String &p_section) const {
	p_layout->set_value(p_section, "files_split_offset", split->get_split_offset());
	p_layout->set_value(p_section, "tree_split_offset", content->get_split_offset());
}

void DataTreeEditor::load_layout_from_config(const Ref<ConfigFile> &p_layout, const String &p_section) {
	split->set_split_offset(p_layout->get_value(p_section, "files_split_offset", split->get_split_offset()));
	content->set_split_offset(p_layout->get_value(p_section, "tree_split_offset", content->get_split_offset()));
}

void DataTreeEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &DataTreeEditor::_resource_saved));
	} else if (p_what == NOTIFICATION_THEME_CHANGED) {
		open_table_button->set_button_icon(get_editor_theme_icon(SNAME("Grid")));
		save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
		DataTableActions::style_toolbar(container, this);
		tree_dirty = true; // The item icons.
		_queue_update();
	}
}

void DataTreeEditor::edit(const Ref<Resource> &p_resource, const Variant &p_document_key) {
	if (p_resource.is_null()) {
		return;
	}
	const Viewport *viewport = is_inside_tree() ? get_viewport() : nullptr;
	const Control *focus_owner = viewport ? viewport->gui_get_focus_owner() : nullptr;
	if (focus_owner && !is_ancestor_of(focus_owner)) {
		// After this frame's deferred updates and after the dock is shown.
		const Callable restore_focus = callable_mp(this, &DataTreeEditor::_restore_focus).bind(focus_owner->get_instance_id());
		if (!get_tree()->is_connected(SNAME("process_frame"), restore_focus)) {
			get_tree()->connect(SNAME("process_frame"), restore_focus, CONNECT_ONE_SHOT);
		}
	}
	int index = -1;
	for (uint32_t idx = 0; idx < open_files.size(); idx++) {
		if (open_files[idx].resource == p_resource) {
			index = idx;
			break;
		}
	}
	if (index < 0) {
		const Ref<DataTreeAdapter> adapter = _create_adapter(p_resource.ptr());
		if (adapter.is_null()) {
			return;
		}
		open_files.push_back(OpenFile());
		OpenFile &file = open_files[open_files.size() - 1];
		file.resource = p_resource;
		file.adapter = adapter;
		file.history_id = DataTableActions::acquire_history(p_resource);
		file.schema = EditorDataTableSchemaLookup::find_schema(p_resource->get_path());
		file.as_record = is_shown_as_record(p_resource->get_path());
		_select_container(file, PackedStringArray());
		p_resource->connect_changed(callable_mp(this, &DataTreeEditor::_resource_changed));
		index = open_files.size() - 1;
	}
	current = index;
	OpenFile &opened_file = open_files[index];
	if (opened_file.schema.is_null()) {
		// Listed since the file was opened (a schema made in the other dock).
		opened_file.schema = EditorDataTableSchemaLookup::find_schema(p_resource->get_path());
		if (opened_file.schema.is_valid() && opened_file.table.is_valid()) {
			opened_file.table->set_hint_schema(opened_file.schema);
		}
	}
	if (p_document_key.get_type() != Variant::NIL) {
		OpenFile &file = open_files[index];
		const PackedStringArray path = DataTreeAdapter::split_path(String(p_document_key));
		DataTreeAdapter::Entry entry;
		if (file.adapter->get_entry(path, entry) && entry.kind != DataTreeAdapter::NODE_KIND_VALUE) {
			_select_container(file, path);
		}
	}
	message = String();
	tree_dirty = true;
	_queue_update();
}

DataTreeEditor::DataTreeEditor() {
	singleton = this;
	set_name(TTRC("Data Tree"));
	set_icon_name("Tree");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_data_tree_bottom_panel", TTRC("Toggle Data Tree Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);

	split = memnew(HSplitContainer);
	add_child(split);

	side_bar = memnew(Tree);
	side_bar->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	side_bar->set_hide_root(true);
	side_bar->set_allow_rmb_select(true);
	side_bar->set_tooltip_text(TTR("Open data files. Each file has its own undo history. Right-click shows more."));
	side_bar->connect(SceneStringName(item_selected), callable_mp(this, &DataTreeEditor::_file_selected));
	side_bar->connect("item_mouse_selected", callable_mp(this, &DataTreeEditor::_file_menu_requested));
	side_bar->connect("button_clicked", callable_mp(this, &DataTreeEditor::_file_button_clicked));
	split->add_child(side_bar);

	content = memnew(HSplitContainer);
	content->set_h_size_flags(SIZE_EXPAND_FILL);
	split->add_child(content);

	tree = memnew(Tree);
	tree->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	tree->set_allow_rmb_select(true);
	tree->set_tooltip_text(TTR("The containers of the file, each with its number of rows. Select one to edit it as a table. Double-click renames, right-click adds or removes containers."));
	tree->connect("item_collapsed", callable_mp(this, &DataTreeEditor::_item_collapsed));
	tree->connect(SceneStringName(item_selected), callable_mp(this, &DataTreeEditor::_tree_item_selected));
	tree->connect("item_activated", callable_mp(this, &DataTreeEditor::_tree_item_activated));
	tree->connect("item_edited", callable_mp(this, &DataTreeEditor::_tree_item_edited));
	tree->connect("item_mouse_selected", callable_mp(this, &DataTreeEditor::_tree_item_mouse_selected));
	tree->connect(SceneStringName(gui_input), callable_mp(this, &DataTreeEditor::_dock_gui_input));
	content->add_child(tree);

	tree_menu = memnew(PopupMenu);
	tree_menu->add_item(TTR("Open as Table"), TREE_OPEN_AS_TABLE);
	tree_menu->add_separator();
	tree_menu->add_item(TTR("Add Container"), TREE_ADD_CONTAINER);
	tree_menu->add_item(TTR("Add List"), TREE_ADD_LIST);
	tree_menu->add_separator();
	tree_menu->add_item(TTR("Rename"), TREE_RENAME);
	tree_menu->add_item(TTR("Remove"), TREE_REMOVE);
	tree_menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataTreeEditor::_tree_menu_id_pressed));
	add_child(tree_menu);

	// The selected container: the same grid, toolbar, search and status as the Data Table dock.
	grid = memnew(EditorDataTableGrid);
	container = memnew(DataTableContainer(grid));
	container->set_h_size_flags(SIZE_EXPAND_FILL);
	container->set_toolbar_buttons(DataTableContainer::TOOLBAR_ADD_ROW | DataTableContainer::TOOLBAR_REMOVE_ROWS | DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO);
	container->connect("undo_requested", callable_mp(this, &DataTreeEditor::_undo_requested));
	container->connect("redo_requested", callable_mp(this, &DataTreeEditor::_redo_requested));
	content->add_child(container);

	// The toolbar of the container (add, remove, undo, redo) gets the File menu in front and the file actions after.
	HBoxContainer *toolbar = container->get_toolbar();
	file_menu = memnew(MenuButton);
	file_menu->set_text(TTR("File"));
	file_menu->set_flat(false);
	file_menu->set_theme_type_variation("FlatMenuButton");
	side_bar_menu = memnew(PopupMenu);
	add_child(side_bar_menu);
	for (PopupMenu *popup : { file_menu->get_popup(), side_bar_menu }) {
		popup->add_item(TTR("Save"), FILE_SAVE);
		popup->add_item(TTR("Open as Text"), FILE_OPEN_TEXT);
		popup->add_item(TTR("Show in FileSystem"), FILE_SHOW_IN_FILESYSTEM);
		popup->add_separator();
		popup->add_item(TTR("Close"), FILE_CLOSE);
		popup->add_item(TTR("Close Others"), FILE_CLOSE_OTHERS);
		popup->add_item(TTR("Close All"), FILE_CLOSE_ALL);
		popup->connect(SceneStringName(id_pressed), callable_mp(this, &DataTreeEditor::_file_menu_id_pressed));
	}
	toolbar->add_child(file_menu);
	toolbar->move_child(file_menu, 0);

	toolbar->add_child(memnew(VSeparator));
	open_table_button = DataTableActions::make_tool_button(TTR("Show this container in the Data Table dock."));
	open_table_button->set_text(TTR("Open as Table"));
	open_table_button->connect(SceneStringName(pressed), callable_mp(this, &DataTreeEditor::_open_as_table));
	toolbar->add_child(open_table_button);
	view_button = memnew(OptionButton);
	view_button->set_flat(true);
	view_button->set_tooltip_text(TTR("How a single node with plain values shows: as one row with a column per value, or as one row per value. Saved per file."));
	view_button->add_item(TTR("As Row"));
	view_button->add_item(TTR("As Record"));
	view_button->connect(SceneStringName(item_selected), callable_mp(this, &DataTreeEditor::_view_selected));
	toolbar->add_child(view_button);
	save_button = DataTableActions::make_tool_button(TTR("Save the file (Ctrl+S in the dock)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DataTreeEditor::_save));
	toolbar->add_child(save_button);
	toolbar->add_child(memnew(VSeparator));

	schema_picker = memnew(EditorDataSchemaPicker);
	schema_picker->connect("resource_changed", callable_mp(this, &DataTreeEditor::_schema_changed));
	toolbar->add_child(schema_picker);

	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (DataTableActions).
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
	grid->set_row_header(DataTableGrid::ROW_HEADER_AUTO);
	grid->set_column_types_visible(true);
	grid->set_tooltip_text(TTR("Double-click or Enter edits a cell; a nested container is read-only, double-click selects it in the tree. Insert adds a row, Delete removes the selected rows."));
	grid->connect("cell_edited", callable_mp(this, &DataTreeEditor::_cell_edited));
	grid->connect("cell_activated", callable_mp(this, &DataTreeEditor::_cell_activated));
	grid->connect("cells_pasted", callable_mp(this, &DataTreeEditor::_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &DataTreeEditor::_add_row).unbind(1));
	grid->connect("rows_removal_requested", callable_mp(this, &DataTreeEditor::_rows_removal_requested));
	grid->connect(SceneStringName(gui_input), callable_mp(this, &DataTreeEditor::_dock_gui_input));

	// Like the script editor: unsaved changes are saved, discarded or the close is canceled.
	close_dialog = memnew(ConfirmationDialog);
	close_dialog->set_title(TTR("Unsaved Changes"));
	close_dialog->set_ok_button_text(TTR("Save"));
	close_dialog->add_button(TTR("Discard"), DisplayServer::get_singleton()->get_swap_cancel_ok(), "discard");
	close_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataTreeEditor::_close_pending).bind(true));
	close_dialog->connect("custom_action", callable_mp(this, &DataTreeEditor::_close_dialog_action));
	add_child(close_dialog);

	// Open files follow external changes: deleted ones close (#403).
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &DataTreeEditor::_filesystem_changed));

	_update();
}

DataTreeEditor::~DataTreeEditor() {
	for (const OpenFile &file : open_files) {
		file.resource->disconnect_changed(callable_mp(this, &DataTreeEditor::_resource_changed));
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void DataTreeEditorPlugin::edit(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		data_tree_editor->edit(Ref<Resource>(resource));
	}
}

bool DataTreeEditorPlugin::handles(Object *p_object) const {
	return DataTreeEditor::can_open_automatically(p_object);
}

void DataTreeEditorPlugin::make_visible(bool p_visible) {
	// Opens only: the open files stay in the side bar while other objects are edited (ARCHITECTURE.md 7.3).
	if (p_visible) {
		data_tree_editor->make_visible();
	}
}

DataTreeEditorPlugin::DataTreeEditorPlugin() {
	data_tree_editor = memnew(DataTreeEditor);
	data_tree_editor->set_custom_minimum_size(Size2(0, 250) * EDSCALE);
	EditorDockManager::get_singleton()->add_dock(data_tree_editor);
	data_tree_editor->close();
}
