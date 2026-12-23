/**************************************************************************/
/*  pck_package_dock.cpp                                                  */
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

#include "pck_package_dock.h"

#include "core/config/project_settings.h"
#include "core/error/error_list.h"
#include "core/input/input.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_shown_error.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/file_system/pck_extract_dialog.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/inspector/pck_package_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

static const char *const FOLDER_ROOT = "res://";
static const char *const FOLDER_REMOVALS = "removals";

// PCKPackageTableGrid

void PCKPackageTableGrid::set_folder(const String &p_folder, bool p_subfolders) {
	if (folder == p_folder && subfolders == p_subfolders) {
		return;
	}
	folder = p_folder;
	subfolders = p_subfolders;
	refilter();
}

bool PCKPackageTableGrid::_filter_row(int p_row, const String &p_text, int p_column) const {
	const Ref<DataTable> rows = get_table();
	if (!folder.is_empty() && rows.is_valid()) {
		const int column = rows->find_column(column_name);
		const String path = column >= 0 && rows->has_cell(p_row, column) ? String(rows->get_cell(p_row, column)) : String();
		if (!path.begins_with(folder) || (!subfolders && path.find("/", folder.length()) != -1)) {
			return false;
		}
	}
	return p_text.is_empty() || DataTableGrid::_filter_row(p_row, p_text, p_column);
}

static bool _is_file_drop(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary drag_data = p_data;
	const String type = drag_data.get("type", String());
	return (type == "files" || type == "files_and_dirs") && drag_data.has("files");
}

bool PCKPackageTableGrid::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	return _is_file_drop(p_data) ? Control::can_drop_data(p_point, p_data) : DataTableGrid::can_drop_data(p_point, p_data);
}

void PCKPackageTableGrid::drop_data(const Point2 &p_point, const Variant &p_data) {
	if (_is_file_drop(p_data)) {
		Control::drop_data(p_point, p_data);
	} else {
		DataTableGrid::drop_data(p_point, p_data);
	}
}

void PCKPackageTableGrid::set_missing_rows(const HashSet<int> &p_rows) {
	missing_rows = p_rows;
	queue_redraw();
}

Color PCKPackageTableGrid::_get_cell_background_color(int p_row, int p_column) const {
	const Ref<DataTable> rows = get_table();
	if (rows.is_valid() && missing_rows.has(p_row) && p_column == rows->find_column(SNAME("source_path"))) {
		return get_theme_color(SNAME("warning_color"), EditorStringName(Editor)) * Color(1, 1, 1, 0.3); // Stays readable on a selected row.
	}
	return Color(0, 0, 0, 0);
}

String PCKPackageTableGrid::_get_cell_tooltip(int p_row, int p_column) const {
	const Ref<DataTable> rows = get_table();
	if (rows.is_valid() && missing_rows.has(p_row) && p_column == rows->find_column(SNAME("source_path"))) {
		return TTR("The source file is missing.");
	}
	return String();
}

String PCKPackageTableGrid::_get_cell_text(int p_row, int p_column) const {
	const Ref<DataTable> rows = get_table();
	if (rows.is_valid() && p_column == rows->find_column(SNAME("size")) && rows->has_cell(p_row, p_column)) {
		return String::humanize_size(uint64_t(int64_t(rows->get_cell(p_row, p_column))));
	}
	return DataTableGrid::_get_cell_text(p_row, p_column);
}

String PCKPackageTableGrid::_get_column_title(int p_column) const {
	const String name = DataTableGrid::_get_column_title(p_column);
	const EditorPropertyNameProcessor *names = EditorPropertyNameProcessor::get_singleton();
	return names ? names->process_name(name, EditorPropertyNameProcessor::get_default_inspector_style()) : name;
}

// PCKPackageDock

Ref<DataTable> PCKPackageDock::_make_file_table(const Ref<PCKPackage> &p_package) {
	Ref<DataTable> result = p_package->to_data_table();
	// The first column is the order in the pack: the gutter of the grid shows it, also when a folder hides rows.
	result->add_column(SNAME("order"), Variant::INT, 0);
	for (int row = 0; row < result->get_row_count(); row++) {
		result->set_cell(row, 0, row + 1);
	}
	result->set_key_column(SNAME("order"));
	return result;
}

Ref<DataTable> PCKPackageDock::_make_removal_table(const Ref<PCKPackage> &p_package) {
	Ref<DataTable> result;
	result.instantiate();
	result->set_table_name(SNAME("pck_package_removals"));
	result->set_row_name(SNAME("removal"));
	result->add_column(SNAME("destination_path"), Variant::STRING);
	for (const KeyValue<String, PCKPackage::Entry> &kv : p_package->get_entry_map()) {
		if (kv.value.removal) {
			Dictionary row;
			row["destination_path"] = "res://" + kv.key;
			result->add_row(row);
		}
	}
	return result;
}

bool PCKPackageDock::can_edit(Object *p_object) {
	return Object::cast_to<PCKPackage>(p_object) != nullptr;
}

bool PCKPackageDock::_is_editable() const {
	return package.is_valid() && package->is_description();
}

void PCKPackageDock::edit(const Ref<PCKPackage> &p_package) {
	if (p_package.is_null() || p_package == package) {
		return;
	}
	if (package.is_valid()) {
		package->disconnect_changed(callable_mp(this, &PCKPackageDock::_queue_update));
	}
	package = p_package;
	own_actions.clear();
	package->connect_changed(callable_mp(this, &PCKPackageDock::_queue_update));
	table.unref();
	removal_table.unref();
	removals_shown = false;
	selected_folder = FOLDER_ROOT;
	moved_sources.clear();
	_update();
}

void PCKPackageDock::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &PCKPackageDock::_update).call_deferred();
}

void PCKPackageDock::_update() {
	update_queued = false;
	updating = true;
	_update_title();
	_update_folders();
	_update_table();
	_update_history_buttons();
	updating = false;
}

void PCKPackageDock::_update_title() {
	if (package.is_null()) {
		title_label->set_text(TTR("No PCK package. Select a PCKPackage resource to edit its files."));
		return;
	}
	const String path = package->get_path();
	const String name = path.is_empty() || path.contains("::") ? TTR("(unsaved)") : path.get_file();
	if (_is_editable()) {
		title_label->set_text(vformat(TTR("%s - drop files and folders from the FileSystem dock to add them. Ctrl asks for the folder."), name));
	} else {
		title_label->set_text(vformat(TTR("%s - read-only: the pack file is not changed. Use \"Create Description...\" to edit a copy."), package->get_pack_path().get_file()));
	}
}

void PCKPackageDock::_update_folders() {
	folder_tree->clear();
	if (package.is_null()) {
		return;
	}
	HashMap<String, int> counts;
	int removal_count = 0;
	for (const KeyValue<String, PCKPackage::Entry> &kv : package->get_entry_map()) {
		if (kv.value.removal) {
			removal_count++;
			continue;
		}
		String dir = kv.key.get_base_dir();
		while (true) {
			counts[dir.is_empty() ? String(FOLDER_ROOT) : "res://" + dir + "/"]++;
			if (dir.is_empty()) {
				break;
			}
			dir = dir.get_base_dir();
		}
	}
	if (!counts.has(FOLDER_ROOT)) {
		counts[FOLDER_ROOT] = 0;
	}
	Vector<String> folders;
	for (const KeyValue<String, int> &kv : counts) {
		folders.push_back(kv.key);
	}
	folders.sort(); // A folder comes before the folders below it.

	const Ref<Texture2D> folder_icon = get_editor_theme_icon(SNAME("Folder"));
	TreeItem *root = folder_tree->create_item();
	HashMap<String, TreeItem *> items;
	TreeItem *selected = nullptr;
	for (const String &folder : folders) {
		const String relative = folder.trim_prefix("res://").trim_suffix("/");
		TreeItem *parent = root;
		if (!relative.is_empty()) {
			const String parent_relative = relative.get_base_dir();
			TreeItem **found = items.getptr(parent_relative.is_empty() ? String(FOLDER_ROOT) : "res://" + parent_relative + "/");
			parent = found ? *found : items[FOLDER_ROOT];
		}
		TreeItem *item = folder_tree->create_item(parent);
		item->set_text(0, vformat("%s (%d)", relative.is_empty() ? String(FOLDER_ROOT) : relative.get_file(), counts[folder]));
		item->set_icon(0, folder_icon);
		item->set_metadata(0, folder);
		item->set_tooltip_text(0, folder);
		item->set_collapsed(!relative.is_empty() && collapsed_folders.has(folder));
		items[folder] = item;
		if (folder == selected_folder && !removals_shown) {
			selected = item;
		}
	}
	if (removal_count > 0 || removals_shown) {
		TreeItem *item = folder_tree->create_item(root);
		item->set_text(0, vformat(TTR("Removals (%d)"), removal_count));
		item->set_icon(0, get_editor_theme_icon(SNAME("Remove")));
		item->set_metadata(0, FOLDER_REMOVALS);
		item->set_tooltip_text(0, TTR("Files that the pack deletes from earlier packs when it is mounted."));
		if (removals_shown) {
			selected = item;
		}
	}
	if (!selected) {
		selected = items[FOLDER_ROOT];
		selected_folder = FOLDER_ROOT;
		removals_shown = false;
	}
	selected->select(0);
}

void PCKPackageDock::_update_table() {
	// Without a package every toolbar button has nothing to act on.
	for (int i = 0; i < container->get_toolbar()->get_child_count(); i++) {
		BaseButton *button = Object::cast_to<BaseButton>(container->get_toolbar()->get_child(i));
		if (button) {
			button->set_disabled(package.is_null());
		}
	}
	if (package.is_null()) {
		container->set_table(Ref<DataTable>());
		table.unref();
		removal_table.unref();
		return;
	}
	const bool editable = _is_editable();
	grid->set_editable(editable);
	container->set_toolbar_buttons(editable ? (DataTableContainer::TOOLBAR_ADD_ROW | DataTableContainer::TOOLBAR_REMOVE_ROWS | DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO) : 0);
	subfolders_check->set_disabled(removals_shown);
	add_folder_button->set_visible(editable && !removals_shown);
	build_button->set_visible(editable);
	create_description_button->set_visible(!editable);
	extract_button->set_visible(!editable);

	Ref<DataTable> &shown = removals_shown ? removal_table : table;
	const Ref<DataTable> fresh = removals_shown ? _make_removal_table(package) : _make_file_table(package);
	const bool first = shown.is_null();
	if (first) {
		shown = fresh;
	} else {
		shown->set_rows(fresh->get_rows());
	}
	if (container->get_table() != shown) {
		container->set_table(shown);
		callable_mp(this, &PCKPackageDock::_set_column_widths).call_deferred(); // The grid builds its columns first.
	}
	HashSet<int> missing_rows;
	if (!removals_shown) {
		// The rows of the table are the files of the package in the order of to_data_table().
		int row = 0;
		for (const KeyValue<String, PCKPackage::Entry> &kv : package->get_entry_map()) {
			if (kv.value.removal) {
				continue;
			}
			if (kv.value.source_type == PCKPackage::SOURCE_FILE && !FileAccess::exists(kv.value.source_path)) {
				missing_rows.insert(row);
			}
			row++;
		}
	}
	grid->set_missing_rows(missing_rows);
	grid->set_folder(removals_shown ? String() : selected_folder, subfolders_check->is_pressed());
	container->set_empty_text(removals_shown ? TTR("No removals") : TTR("No files. Drop files from the FileSystem dock here."));
	container->update_status();
}

void PCKPackageDock::_set_column_widths() {
	const Ref<DataTable> shown = container->get_table();
	if (shown.is_null()) {
		return;
	}
	static const struct {
		const char *name;
		int width;
		bool expand;
		bool editable;
	} columns[] = { { "source_path", 300, true, true }, { "size", 80, false, false }, { "destination_path", 300, true, true }, { "encrypted", 80, false, true } };
	for (const auto &entry : columns) {
		const int column = shown->find_column(StringName(entry.name));
		if (column >= 0) {
			grid->set_column_width(column, int(entry.width * EDSCALE));
			grid->set_column_expand(column, entry.expand);
			grid->set_column_editable(column, entry.editable);
		}
	}
	const int destination = shown->find_column(SNAME("destination_path"));
	if (shown->get_column_count() == 1 && destination == 0) {
		grid->set_column_width(0, int(600 * EDSCALE));
		grid->set_column_expand(0, true);
	}
}

// True when the newest undo (or redo) step of the package's history was committed by this dock for this package.
// A saved package lives in the global history, which holds unrelated actions too, so these are never touched.
bool PCKPackageDock::_top_is_own(bool p_redo) const {
	if (package.is_null()) {
		return false;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const int history = undo_redo->get_history_id_for_object(package.ptr());
	if (history == int(EditorUndoRedoManager::INVALID_HISTORY) || !undo_redo->has_history(history)) {
		return false;
	}
	const List<EditorUndoRedoManager::Action> &stack = p_redo ? undo_redo->get_or_create_history(history).redo_stack : undo_redo->get_or_create_history(history).undo_stack;
	return !stack.is_empty() && own_actions.has(stack.back()->get().timestamp);
}

void PCKPackageDock::_update_history_buttons() {
	container->set_undo_enabled(_top_is_own(false));
	container->set_redo_enabled(_top_is_own(true));
}

void PCKPackageDock::_undo_requested() {
	if (_top_is_own(false)) {
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		undo_redo->undo_history(undo_redo->get_history_id_for_object(package.ptr()));
	}
}

void PCKPackageDock::_redo_requested() {
	if (_top_is_own(true)) {
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		undo_redo->redo_history(undo_redo->get_history_id_for_object(package.ptr()));
	}
}

void PCKPackageDock::_select_folder(const String &p_folder) {
	removals_shown = p_folder == FOLDER_REMOVALS;
	if (!removals_shown) {
		selected_folder = p_folder;
	}
	_update_table();
}

void PCKPackageDock::_folder_selected() {
	TreeItem *item = folder_tree->get_selected();
	if (!item || updating) {
		return;
	}
	_select_folder(item->get_metadata(0));
}

void PCKPackageDock::_folder_collapsed(Object *p_item) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || updating) {
		return;
	}
	const String folder = item->get_metadata(0);
	if (item->is_collapsed()) {
		collapsed_folders.insert(folder);
	} else {
		collapsed_folders.erase(folder);
	}
}

void PCKPackageDock::_subfolders_toggled(bool p_pressed) {
	if (!removals_shown) {
		grid->set_folder(selected_folder, p_pressed);
		container->update_status();
	}
}

// Edits

void PCKPackageDock::_commit(const String &p_action, const Array &p_files, const PackedStringArray &p_removals) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, package.ptr());
	undo_redo->add_do_property(package.ptr(), "files", p_files);
	undo_redo->add_do_property(package.ptr(), "removals", p_removals);
	undo_redo->add_undo_property(package.ptr(), "files", package->get("files"));
	undo_redo->add_undo_property(package.ptr(), "removals", package->get("removals"));
	undo_redo->commit_action();
	const int history = undo_redo->get_history_id_for_object(package.ptr());
	if (undo_redo->has_history(history)) {
		const List<EditorUndoRedoManager::Action> &stack = undo_redo->get_or_create_history(history).undo_stack;
		if (!stack.is_empty()) {
			own_actions.insert(stack.back()->get().timestamp);
		}
	}
	_update_history_buttons(); // history_changed came before the step was known as own.
}

void PCKPackageDock::_add_sources(const PackedStringArray &p_sources, const String &p_folder) {
	if (!_is_editable()) {
		return;
	}
	const String prefix = p_folder.trim_prefix("res://");
	Array files = package->get("files");
	int added = 0;
	if (prefix.is_empty()) {
		files = PCKPackageEditorHelper::add_sources(files, p_sources, "res://", false, &added);
	} else {
		// Below a folder: a dropped file keeps its name, a dropped folder its name and the paths below it.
		for (const String &source : p_sources) {
			String root = source.trim_suffix("/").get_base_dir();
			if (!root.ends_with("/")) {
				root += "/";
			}
			int count = 0;
			files = PCKPackageEditorHelper::add_sources(files, PackedStringArray({ source }), root, false, &count, prefix);
			added += count;
		}
	}
	if (added == 0) {
		EditorToaster::get_singleton()->popup_str(TTR("No packable files: \".import\" and \".uid\" files, hidden files and \".godot/\" are skipped."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	// A path is either a file or a removal of the pack.
	const PackedStringArray removals = package->get("removals");
	PackedStringArray replaced;
	for (const String &removal : removals) {
		if (PCKPackageEditorHelper::find_file(files, removal) >= 0) {
			replaced.push_back(removal);
		}
	}
	_commit(TTR("Add Files to Pack"), files, PCKPackageEditorHelper::remove_removals(removals, replaced));
}

void PCKPackageDock::_move_folder(const String &p_from, const String &p_to) {
	const String from = p_from.trim_prefix("res://");
	const String name = from.trim_suffix("/").get_file();
	const String to = p_to.trim_prefix("res://") + name + "/";
	Error err = OK;
	const Array files = PCKPackageEditorHelper::move_folder(package->get("files"), from, to, &err);
	if (err == ERR_ALREADY_EXISTS) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Can't move \"%s\": the pack already has files in \"res://%s\"."), p_from, to), EditorToaster::SEVERITY_WARNING);
	} else if (err != OK) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Can't move \"%s\" to \"res://%s\"."), p_from, to), EditorToaster::SEVERITY_WARNING);
	} else if (from != to) {
		selected_folder = "res://" + to;
		_commit(TTR("Move Folder in Pack"), files, package->get("removals"));
	}
}

void PCKPackageDock::_file_moved(const String &p_old_path, const String &p_new_path) {
	if (!_is_editable()) {
		return;
	}
	// A folder move reports every file: follow them all in one undo step.
	if (moved_sources.is_empty()) {
		callable_mp(this, &PCKPackageDock::_follow_moved_sources).call_deferred();
	}
	moved_sources[p_old_path] = p_new_path;
}

void PCKPackageDock::_follow_moved_sources() {
	int moved = 0;
	const Dictionary moves = moved_sources;
	moved_sources.clear();
	if (!_is_editable()) {
		return;
	}
	const Array files = PCKPackageEditorHelper::move_sources(package->get("files"), moves, &moved);
	if (moved > 0) {
		_commit(TTR("Follow Moved Pack Sources"), files, package->get("removals"));
	}
}

void PCKPackageDock::_filesystem_changed() {
	if (package.is_valid()) {
		_queue_update(); // The sizes of the source files.
	}
}

void PCKPackageDock::_popup_file_dialog(int p_action) {
	file_action = FileAction(p_action);
	file_dialog->clear_filters();
	file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	switch (file_action) {
		case FILE_ACTION_ADD_FILES: {
			file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
			file_dialog->set_title(TTR("Add Files to Pack"));
		} break;
		case FILE_ACTION_ADD_FOLDER: {
			file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_DIR);
			file_dialog->set_title(TTR("Add Folder to Pack"));
		} break;
		case FILE_ACTION_ADD_REMOVALS: {
			file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
			file_dialog->set_title(TTR("Remove Files of Earlier Packs"));
		} break;
		case FILE_ACTION_CREATE_DESCRIPTION: {
			file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
			file_dialog->set_title(TTR("Create Pack Description"));
			file_dialog->add_filter("*.tres", TTR("Text Resource"));
			file_dialog->add_filter("*.res", TTR("Binary Resource"));
			const String pack_path = package.is_valid() ? ProjectSettings::get_singleton()->localize_path(package->get_pack_path()) : String();
			file_dialog->set_current_path(pack_path.begins_with("res://") ? pack_path.get_basename() + ".tres" : String("res://pack_description.tres"));
		} break;
	}
	file_dialog->popup_file_dialog();
}

void PCKPackageDock::_popup_build_dialog() {
	if (package.is_valid()) {
		build_dialog->popup_for(package);
	}
}

void PCKPackageDock::_popup_extract_dialog() {
	if (package.is_valid() && PCKExtractDialog::get_singleton()) {
		PCKExtractDialog::get_singleton()->popup_for_package(package);
	}
}

void PCKPackageDock::_file_selected(const String &p_path) {
	if (file_action == FILE_ACTION_CREATE_DESCRIPTION && package.is_valid() && !_is_editable()) {
		_create_description(p_path);
	}
}

void PCKPackageDock::_create_description(const String &p_path) {
	Ref<PCKPackage> description;
	description.instantiate();
	description->set_base_pack(ProjectSettings::get_singleton()->localize_path(package->get_pack_path()));
	description->set_alignment(package->get_alignment());
	description->set_encrypted_directory(package->is_encrypted_directory());
	// Every file of the opened pack becomes a `from_pack` entry of the base pack.
	description->set("files", package->get("files"));
	description->set("removals", package->get("removals"));
	const Error err = ResourceSaver::save(description, p_path);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Saving the pack description \"%s\" failed: %s."), p_path, error_names[get_shown_resource_error(err, p_path)]));
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	const Ref<Resource> saved = ResourceLoader::load(p_path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
	if (saved.is_valid()) {
		// Deferred: editing another resource frees the package this dock shows.
		callable_mp(EditorInterface::get_singleton(), &EditorInterface::edit_resource).call_deferred(saved);
	}
}

void PCKPackageDock::_files_selected(const PackedStringArray &p_paths) {
	if (!_is_editable()) {
		return;
	}
	if (file_action == FILE_ACTION_ADD_FILES) {
		_add_sources(p_paths);
	} else if (file_action == FILE_ACTION_ADD_REMOVALS) {
		// A path is either a file or a removal of the pack.
		_commit(TTR("Add Removals to Pack"), PCKPackageEditorHelper::remove_files(package->get("files"), p_paths), PCKPackageEditorHelper::add_removals(package->get("removals"), p_paths));
	}
}

void PCKPackageDock::_dir_selected(const String &p_dir) {
	if (file_action == FILE_ACTION_ADD_FOLDER) {
		_add_sources(PackedStringArray({ p_dir }));
	}
}

void PCKPackageDock::_destination_confirmed() {
	String folder = destination_edit->get_text().strip_edges().replace_char('\\', '/');
	if (!folder.begins_with("res://")) {
		folder = "res://" + folder.trim_prefix("/");
	}
	const bool has_parent = folder.contains("..");
	folder = folder.simplify_path();
	if (has_parent || folder.contains("..")) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Invalid destination folder \"%s\"."), destination_edit->get_text()), EditorToaster::SEVERITY_WARNING);
		pending_drop.clear();
		return;
	}
	if (!folder.ends_with("/")) {
		folder += "/";
	}
	_add_sources(pending_drop, folder);
	pending_drop.clear();
}

// Applies one edited cell to the storage arrays. Returns false (and shows why) for an edit that is not valid.
bool PCKPackageDock::_apply_cell(Array &r_files, PackedStringArray &r_removals, int p_row, int p_column, const Variant &p_value) {
	const Ref<DataTable> shown = container->get_table();
	if (shown.is_null() || p_row < 0 || p_row >= shown->get_row_count()) {
		return false;
	}
	const int destination_column = shown->find_column(SNAME("destination_path"));
	const String old_destination = shown->has_cell(p_row, destination_column) ? PCKPackageEditorHelper::to_destination_path(shown->get_cell(p_row, destination_column)) : String();
	if (old_destination.is_empty()) {
		return false;
	}
	if (removals_shown) {
		const String new_destination = PCKPackageEditorHelper::to_destination_path(String(p_value).strip_edges());
		const int index = r_removals.find(old_destination);
		if (new_destination.is_empty() || index < 0 || (new_destination != old_destination && r_removals.has(new_destination))) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("Invalid destination path \"%s\"."), String(p_value)), EditorToaster::SEVERITY_WARNING);
			return false;
		}
		r_removals.set(index, new_destination);
		return new_destination != old_destination;
	}
	if (p_column == destination_column) {
		const String new_text = String(p_value).strip_edges();
		Error err = OK;
		r_files = PCKPackageEditorHelper::rename_file(r_files, old_destination, new_text, &err);
		if (err == ERR_ALREADY_EXISTS) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("The pack already has a file \"%s\"."), new_text), EditorToaster::SEVERITY_WARNING);
		} else if (err != OK) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("Invalid destination path \"%s\"."), new_text), EditorToaster::SEVERITY_WARNING);
		}
		return err == OK && PCKPackageEditorHelper::to_destination_path(new_text) != old_destination;
	}
	if (p_column == shown->find_column(SNAME("encrypted"))) {
		r_files = PCKPackageEditorHelper::set_encrypt(r_files, old_destination, bool(p_value));
		return true;
	}
	if (p_column == shown->find_column(SNAME("source_path"))) {
		const String source = String(p_value).strip_edges();
		if (source.is_empty()) {
			EditorToaster::get_singleton()->popup_str(TTR("The source path is empty."), EditorToaster::SEVERITY_WARNING);
			return false;
		}
		r_files = PCKPackageEditorHelper::set_source(r_files, old_destination, source);
		return true;
	}
	return false;
}

void PCKPackageDock::_table_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (!_is_editable() || updating) {
		return;
	}
	Array files = package->get("files");
	PackedStringArray removals = package->get("removals");
	if (_apply_cell(files, removals, p_row, p_column, p_value)) {
		_commit(removals_shown ? TTR("Rename Removal in Pack") : TTR("Edit File in Pack"), files, removals);
	} else {
		_queue_update(); // Shows the old value again.
	}
}

void PCKPackageDock::_table_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (!_is_editable()) {
		return;
	}
	Array files = package->get("files");
	PackedStringArray removals = package->get("removals");
	bool changed = false;
	// Renames last: the other cells of a renamed row are still found by their shown destination.
	const Ref<DataTable> shown = container->get_table();
	const int destination_column = shown.is_valid() ? shown->find_column(SNAME("destination_path")) : -1;
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < p_rows.size() && i < p_columns.size() && i < p_values.size(); i++) {
			if ((p_columns[i] == destination_column) == (pass == 1)) {
				changed = _apply_cell(files, removals, p_rows[i], p_columns[i], p_values[i]) || changed;
			}
		}
	}
	if (changed) {
		_commit(TTR("Paste Cells in Pack"), files, removals);
	} else {
		_queue_update();
	}
}

void PCKPackageDock::_table_row_add_requested(int p_row) {
	if (_is_editable()) {
		_popup_file_dialog(removals_shown ? FILE_ACTION_ADD_REMOVALS : FILE_ACTION_ADD_FILES);
	}
}

void PCKPackageDock::_table_rows_removal_requested(const PackedInt32Array &p_rows) {
	const Ref<DataTable> shown = container->get_table();
	if (!_is_editable() || shown.is_null()) {
		return;
	}
	const int destination_column = shown->find_column(SNAME("destination_path"));
	PackedStringArray destinations;
	for (const int row : p_rows) {
		if (row >= 0 && row < shown->get_row_count() && shown->has_cell(row, destination_column)) {
			destinations.push_back(shown->get_cell(row, destination_column));
		}
	}
	if (destinations.is_empty()) {
		return;
	}
	if (removals_shown) {
		_commit(TTR("Remove Removals from Pack"), package->get("files"), PCKPackageEditorHelper::remove_removals(package->get("removals"), destinations));
	} else {
		_commit(TTR("Remove Files from Pack"), PCKPackageEditorHelper::remove_files(package->get("files"), destinations), package->get("removals"));
	}
}

// Drag and drop

PackedStringArray PCKPackageDock::_get_dropped_paths(const Variant &p_data) {
	if (p_data.get_type() != Variant::DICTIONARY) {
		return PackedStringArray();
	}
	const Dictionary drag_data = p_data;
	const String type = drag_data.get("type", String());
	if ((type == "files" || type == "files_and_dirs") && drag_data.has("files")) {
		return drag_data["files"];
	}
	return PackedStringArray();
}

TreeItem *PCKPackageDock::_get_drop_folder_item(const Point2 &p_point) const {
	return folder_tree->get_item_at_position(p_point);
}

Variant PCKPackageDock::_get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	if (p_from != folder_tree || !_is_editable()) {
		return Variant();
	}
	TreeItem *item = _get_drop_folder_item(p_point);
	if (!item) {
		return Variant();
	}
	const String folder = item->get_metadata(0);
	if (folder == FOLDER_ROOT || folder == FOLDER_REMOVALS) {
		return Variant();
	}
	Dictionary drag_data;
	drag_data["type"] = "pck_folder";
	drag_data["folder"] = folder;
	Label *preview = memnew(Label(folder));
	set_drag_preview(preview);
	return drag_data;
}

bool PCKPackageDock::_can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	if (!_is_editable() || p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary drag_data = p_data;
	if (String(drag_data.get("type", String())) == "pck_folder") {
		// Only onto another folder of the tree, not into itself.
		if (p_from != folder_tree) {
			return false;
		}
		TreeItem *item = _get_drop_folder_item(p_point);
		if (!item) {
			return false;
		}
		const String target = item->get_metadata(0);
		const String folder = drag_data.get("folder", String());
		return target != FOLDER_REMOVALS && !target.begins_with(folder);
	}
	if (_get_dropped_paths(p_data).is_empty()) {
		return false;
	}
	if (p_from == folder_tree) {
		return _get_drop_folder_item(p_point) != nullptr;
	}
	return !removals_shown;
}

void PCKPackageDock::_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	if (!_can_drop_data_fw(p_point, p_data, p_from)) {
		return;
	}
	const Dictionary drag_data = p_data;
	if (String(drag_data.get("type", String())) == "pck_folder") {
		const String target = _get_drop_folder_item(p_point)->get_metadata(0);
		_move_folder(drag_data.get("folder", String()), target);
		return;
	}
	const PackedStringArray paths = _get_dropped_paths(p_data);
	String folder;
	if (p_from == folder_tree) {
		folder = _get_drop_folder_item(p_point)->get_metadata(0);
		if (folder == FOLDER_REMOVALS) {
			// A file dropped on the removals: the pack deletes it from earlier packs.
			PackedStringArray expanded;
			for (const String &path : paths) {
				if (path.ends_with("/")) {
					expanded.append_array(PCKPackageEditorHelper::collect_files(path));
				} else {
					expanded.push_back(path);
				}
			}
			_commit(TTR("Add Removals to Pack"), PCKPackageEditorHelper::remove_files(package->get("files"), expanded), PCKPackageEditorHelper::add_removals(package->get("removals"), expanded));
			return;
		}
		if (folder == FOLDER_ROOT) {
			folder = String();
		}
	}
	if (Input::get_singleton()->is_key_pressed(Key::CTRL) || Input::get_singleton()->is_key_pressed(Key::META)) {
		pending_drop = paths;
		destination_edit->set_text(folder.is_empty() ? String(FOLDER_ROOT) : folder);
		destination_dialog->popup_centered(Size2(420, 0) * EDSCALE);
		destination_edit->grab_focus();
		destination_edit->select_all();
		return;
	}
	_add_sources(paths, folder);
}

void PCKPackageDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			EditorUndoRedoManager::get_singleton()->connect(SNAME("history_changed"), callable_mp(this, &PCKPackageDock::_update_history_buttons));
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->connect(SNAME("filesystem_changed"), callable_mp(this, &PCKPackageDock::_filesystem_changed));
			}
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &PCKPackageDock::_file_moved));
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			EditorDataTableGrid::style_toolbar(container, this);
			container->get_add_button()->set_tooltip_text(TTR("Add files to the pack."));
			container->get_remove_button()->set_tooltip_text(TTR("Remove the selected files from the pack."));
			add_folder_button->set_button_icon(get_editor_theme_icon(SNAME("Folder")));
			build_button->set_button_icon(get_editor_theme_icon(SNAME("PCKPackage")));
			create_description_button->set_button_icon(get_editor_theme_icon(SNAME("Edit")));
			extract_button->set_button_icon(get_editor_theme_icon(SNAME("Load")));
			_queue_update();
		} break;
	}
}

PCKPackageDock::PCKPackageDock() {
	set_name(TTRC("PCK Package"));
	set_icon_name("PCKPackage");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_pck_package_bottom_panel", TTRC("Toggle PCK Package Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 300) * EDSCALE);

	VBoxContainer *main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	title_label = memnew(Label);
	title_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	title_label->set_mouse_filter(MOUSE_FILTER_PASS);
	main_vbox->add_child(title_label);

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	main_vbox->add_child(split);

	folder_tree = memnew(Tree);
	folder_tree->set_hide_root(true);
	folder_tree->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	folder_tree->set_select_mode(Tree::SELECT_SINGLE);
	folder_tree->set_drop_mode_flags(Tree::DROP_MODE_ON_ITEM);
	folder_tree->connect("item_selected", callable_mp(this, &PCKPackageDock::_folder_selected));
	folder_tree->connect("item_collapsed", callable_mp(this, &PCKPackageDock::_folder_collapsed));
	folder_tree->set_accessibility_name(TTRC("Folders of the pack"));
	SET_DRAG_FORWARDING_GCDU(folder_tree, PCKPackageDock);
	split->add_child(folder_tree);

	grid = memnew(PCKPackageTableGrid);
	container = memnew(DataTableContainer(grid));
	container->set_h_size_flags(SIZE_EXPAND_FILL);
	container->set_toolbar_buttons(DataTableContainer::TOOLBAR_ADD_ROW | DataTableContainer::TOOLBAR_REMOVE_ROWS | DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO);
	container->set_empty_text(TTR("No files. Drop files from the FileSystem dock here."));
	container->connect("undo_requested", callable_mp(this, &PCKPackageDock::_undo_requested));
	container->connect("redo_requested", callable_mp(this, &PCKPackageDock::_redo_requested));
	grid->set_commit_edits(false); // Every edit is an undo step of the package; the table is filled again from it.
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_ROWS);
	grid->set_row_header(DataTableGrid::ROW_HEADER_KEY);
	grid->set_column_types_visible(false);
	grid->connect("cell_edited", callable_mp(this, &PCKPackageDock::_table_cell_edited));
	grid->connect("cells_pasted", callable_mp(this, &PCKPackageDock::_table_cells_pasted));
	grid->connect("row_add_requested", callable_mp(this, &PCKPackageDock::_table_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &PCKPackageDock::_table_rows_removal_requested));
	SET_DRAG_FORWARDING_GCDU(grid, PCKPackageDock);
	split->add_child(container);

	HFlowContainer *toolbar = container->get_toolbar();
	add_folder_button = memnew(Button);
	add_folder_button->set_theme_type_variation(SceneStringName(FlatButton));
	add_folder_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY); // The keys stay with the table.
	add_folder_button->set_tooltip_text(TTR("Add all files of a folder, with their paths."));
	add_folder_button->set_text(TTR("Add Folder..."));
	add_folder_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageDock::_popup_file_dialog).bind(FILE_ACTION_ADD_FOLDER));
	toolbar->add_child(add_folder_button);
	build_button = memnew(Button);
	build_button->set_theme_type_variation(SceneStringName(FlatButton));
	build_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY); // The keys stay with the table.
	build_button->set_tooltip_text(TTR("Build a pack file from this description."));
	build_button->set_text(TTR("Build Pack..."));
	build_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageDock::_popup_build_dialog));
	toolbar->add_child(build_button);
	create_description_button = memnew(Button);
	create_description_button->set_theme_type_variation(SceneStringName(FlatButton));
	create_description_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY); // The keys stay with the table.
	create_description_button->set_tooltip_text(TTR("Save an editable description of this pack: every file is taken from this pack."));
	create_description_button->set_text(TTR("Create Description..."));
	create_description_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageDock::_popup_file_dialog).bind(FILE_ACTION_CREATE_DESCRIPTION));
	toolbar->add_child(create_description_button);
	extract_button = memnew(Button);
	extract_button->set_theme_type_variation(SceneStringName(FlatButton));
	extract_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY); // The keys stay with the table.
	extract_button->set_tooltip_text(TTR("Write the files of this pack into a folder of the project."));
	extract_button->set_text(TTR("Extract Pack..."));
	extract_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageDock::_popup_extract_dialog));
	toolbar->add_child(extract_button);
	subfolders_check = memnew(CheckBox(TTR("Subfolders")));
	subfolders_check->set_pressed_no_signal(true);
	subfolders_check->set_tooltip_text(TTR("Show the files of the folders below the selected folder too."));
	subfolders_check->connect(SceneStringName(toggled), callable_mp(this, &PCKPackageDock::_subfolders_toggled));
	toolbar->add_child(subfolders_check);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->connect("file_selected", callable_mp(this, &PCKPackageDock::_file_selected));
	file_dialog->connect("files_selected", callable_mp(this, &PCKPackageDock::_files_selected));
	file_dialog->connect("dir_selected", callable_mp(this, &PCKPackageDock::_dir_selected));
	add_child(file_dialog);

	build_dialog = memnew(PCKPackageBuildDialog);
	add_child(build_dialog);

	destination_dialog = memnew(ConfirmationDialog);
	destination_dialog->set_title(TTR("Destination Folder"));
	destination_dialog->set_ok_button_text(TTR("Add"));
	destination_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PCKPackageDock::_destination_confirmed));
	add_child(destination_dialog);
	VBoxContainer *destination_vb = memnew(VBoxContainer);
	destination_dialog->add_child(destination_vb);
	Label *destination_label = memnew(Label(TTR("Folder in the pack for the dropped files:")));
	destination_vb->add_child(destination_label);
	destination_edit = memnew(LineEdit);
	destination_edit->set_accessibility_name(TTRC("Destination folder"));
	destination_vb->add_child(destination_edit);
	destination_dialog->register_text_enter(destination_edit);

	_update_title();
}
