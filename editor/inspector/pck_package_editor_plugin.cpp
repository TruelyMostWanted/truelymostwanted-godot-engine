/**************************************************************************/
/*  pck_package_editor_plugin.cpp                                         */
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

#include "pck_package_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/error/error_list.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/pck_package_server.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_set.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/export/editor_export.h"
#include "editor/export/pck_package_dock.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/scene_string_names.h"

// PCKPackageEditorHelper

String PCKPackageEditorHelper::to_destination_path(const String &p_source, const String &p_root) {
	// A folder is not a destination.
	if (p_source.ends_with("/") || p_source.ends_with("\\")) {
		return String();
	}
	String path = p_source.replace_char('\\', '/').simplify_path();
	String root = p_root.replace_char('\\', '/').simplify_path();
	if (!root.is_empty() && !root.ends_with("/")) {
		root += "/";
	}
	if (!root.is_empty() && path.begins_with(root)) {
		path = path.substr(root.length());
	}
	path = path.trim_prefix("res://");
	// Any other absolute path (`user://`, `C:/`) can't be turned into a destination path.
	if (path.contains("://") || path.get_slice("/", 0).contains(":")) {
		return String();
	}
	while (path.begins_with("/")) {
		path = path.substr(1);
	}
	if (path.is_empty() || path.ends_with("/")) {
		return String();
	}
	for (const String &segment : path.split("/")) {
		if (segment.is_empty() || segment == "." || segment == "..") {
			return String();
		}
	}
	return path;
}

bool PCKPackageEditorHelper::is_packable(const String &p_target) {
	if (p_target.is_empty() || p_target.ends_with(".import") || p_target.ends_with(".uid")) {
		return false;
	}
	// Hidden files and folders, `.godot/` included.
	for (const String &segment : p_target.split("/")) {
		if (segment.begins_with(".")) {
			return false;
		}
	}
	return true;
}

static void _collect_files(const String &p_dir, PackedStringArray &r_files) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	PackedStringArray files = da->get_files();
	PackedStringArray dirs = da->get_directories();
	files.sort();
	dirs.sort();
	for (const String &file : files) {
		if (!file.begins_with(".")) {
			r_files.push_back(p_dir.path_join(file));
		}
	}
	for (const String &dir : dirs) {
		if (!dir.begins_with(".")) {
			_collect_files(p_dir.path_join(dir), r_files);
		}
	}
}

PackedStringArray PCKPackageEditorHelper::collect_files(const String &p_dir) {
	PackedStringArray result;
	_collect_files(p_dir, result);
	return result;
}

int PCKPackageEditorHelper::find_file(const Array &p_files, const String &p_target) {
	for (int i = 0; i < p_files.size(); i++) {
		if (p_files[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary entry = p_files[i];
		if (String(entry.get("destination_path", String())) == p_target) {
			return i;
		}
	}
	return -1;
}

Array PCKPackageEditorHelper::add_sources(const Array &p_files, const PackedStringArray &p_sources, const String &p_root, bool p_encrypt, int *r_added, const String &p_prefix) {
	Array result = p_files.duplicate(true);
	int added = 0;
	for (const String &source : p_sources) {
		const String source_path = source.replace_char('\\', '/');
		PackedStringArray source_files;
		if (source_path.ends_with("/") || DirAccess::dir_exists_absolute(source_path)) {
			source_files = collect_files(source_path);
		} else {
			source_files.push_back(source_path);
		}
		for (const String &file : source_files) {
			const String relative = to_destination_path(file, p_root);
			const String target = relative.is_empty() ? String() : p_prefix + relative;
			if (target.is_empty() || !is_packable(target)) {
				continue;
			}
			Dictionary entry;
			entry["destination_path"] = target;
			entry["source"] = file;
			if (p_encrypt) {
				entry["encrypt"] = true;
			}
			const int index = find_file(result, target);
			if (index >= 0) {
				result[index] = entry;
			} else {
				result.push_back(entry);
			}
			added++;
		}
	}
	if (r_added) {
		*r_added = added;
	}
	return result;
}

Array PCKPackageEditorHelper::remove_files(const Array &p_files, const PackedStringArray &p_targets) {
	PackedStringArray targets;
	for (const String &target : p_targets) {
		targets.push_back(to_destination_path(target));
	}
	Array result;
	for (int i = 0; i < p_files.size(); i++) {
		if (p_files[i].get_type() == Variant::DICTIONARY) {
			const Dictionary entry = p_files[i];
			if (targets.has(String(entry.get("destination_path", String())))) {
				continue;
			}
		}
		result.push_back(p_files[i].duplicate(true));
	}
	return result;
}

Array PCKPackageEditorHelper::rename_file(const Array &p_files, const String &p_from, const String &p_to, Error *r_error) {
	const String from = to_destination_path(p_from);
	const String to = to_destination_path(p_to);
	Error err = OK;
	const int index = find_file(p_files, from);
	if (to.is_empty()) {
		err = ERR_INVALID_PARAMETER;
	} else if (index < 0) {
		err = ERR_DOES_NOT_EXIST;
	} else if (from != to && find_file(p_files, to) >= 0) {
		err = ERR_ALREADY_EXISTS;
	}
	if (r_error) {
		*r_error = err;
	}
	Array result = p_files.duplicate(true);
	if (err == OK && from != to) {
		Dictionary entry = result[index];
		entry["destination_path"] = to;
	}
	return result;
}

Array PCKPackageEditorHelper::set_source(const Array &p_files, const String &p_destination, const String &p_source) {
	Array result = p_files.duplicate(true);
	const int index = find_file(result, to_destination_path(p_destination));
	if (index >= 0) {
		Dictionary entry = result[index];
		entry.erase("data");
		entry.erase("from_pack");
		entry["source"] = p_source;
	}
	return result;
}

Array PCKPackageEditorHelper::move_folder(const Array &p_files, const String &p_from, const String &p_to, Error *r_error) {
	const String from = p_from.trim_prefix("res://");
	const String to = p_to.trim_prefix("res://");
	Error err = OK;
	if (from.is_empty() || !from.ends_with("/") || !to.ends_with("/") || to.begins_with(from)) {
		err = ERR_INVALID_PARAMETER;
	}
	Array result = p_files.duplicate(true);
	if (err == OK && from != to) {
		HashSet<String> kept;
		for (int i = 0; i < result.size(); i++) {
			const Dictionary entry = result[i];
			const String path = entry.get("destination_path", String());
			if (!path.begins_with(from)) {
				kept.insert(path);
			}
		}
		for (int i = 0; i < result.size() && err == OK; i++) {
			Dictionary entry = result[i];
			const String path = entry.get("destination_path", String());
			if (path.begins_with(from)) {
				const String moved = to + path.substr(from.length());
				if (kept.has(moved)) {
					err = ERR_ALREADY_EXISTS;
				}
				entry["destination_path"] = moved;
			}
		}
	}
	if (r_error) {
		*r_error = err;
	}
	return err == OK ? result : p_files.duplicate(true);
}

Array PCKPackageEditorHelper::move_sources(const Array &p_files, const Dictionary &p_moves, int *r_moved) {
	Array result = p_files.duplicate(true);
	int moved = 0;
	for (int i = 0; i < result.size(); i++) {
		Dictionary entry = result[i];
		const Variant *new_source = entry.has("source") ? p_moves.getptr(entry["source"]) : nullptr;
		if (new_source) {
			entry["source"] = *new_source;
			moved++;
		}
	}
	if (r_moved) {
		*r_moved = moved;
	}
	return result;
}

Array PCKPackageEditorHelper::set_encrypt(const Array &p_files, const String &p_target, bool p_encrypt) {
	Array result = p_files.duplicate(true);
	const int index = find_file(result, to_destination_path(p_target));
	if (index >= 0) {
		Dictionary entry = result[index];
		if (p_encrypt) {
			entry["encrypt"] = true;
		} else {
			entry.erase("encrypt");
		}
	}
	return result;
}

PackedStringArray PCKPackageEditorHelper::add_removals(const PackedStringArray &p_removals, const PackedStringArray &p_paths) {
	PackedStringArray result = p_removals;
	for (const String &path : p_paths) {
		const String target = to_destination_path(path);
		if (!target.is_empty() && !result.has(target)) {
			result.push_back(target);
		}
	}
	return result;
}

PackedStringArray PCKPackageEditorHelper::remove_removals(const PackedStringArray &p_removals, const PackedStringArray &p_targets) {
	PackedStringArray targets;
	for (const String &target : p_targets) {
		targets.push_back(to_destination_path(target));
	}
	PackedStringArray result;
	for (const String &removal : p_removals) {
		if (!targets.has(removal)) {
			result.push_back(removal);
		}
	}
	return result;
}

// PCKPackageBuildDialog

void PCKPackageBuildDialog::popup_for(const Ref<PCKPackage> &p_package) {
	ERR_FAIL_COND(p_package.is_null());
	// Another package gets its own default path, never the target of the last one.
	if (package != p_package) {
		path_edit->clear();
	}
	package = p_package;
	if (path_edit->get_text().strip_edges().is_empty()) {
		const String resource_path = package->get_path();
		const bool is_file = resource_path.begins_with("res://") && !resource_path.contains("::");
		path_edit->set_text(is_file ? resource_path.get_basename() + ".pck" : String("res://package.pck"));
	}
	status_label->set_text(String());
	popup_centered(Size2(560, 0) * EDSCALE);
}

void PCKPackageBuildDialog::_popup_browse() {
	file_dialog->clear_filters();
	file_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	file_dialog->set_title(TTR("Build Pack"));
	file_dialog->add_filter("*.pck", TTR("Godot Pack"));
	file_dialog->set_current_path(ProjectSettings::get_singleton()->globalize_path(path_edit->get_text().strip_edges()));
	file_dialog->popup_file_dialog();
}

void PCKPackageBuildDialog::_path_selected(const String &p_path) {
	path_edit->set_text(ProjectSettings::get_singleton()->localize_path(p_path));
}

void PCKPackageBuildDialog::_use_preset_key() {
	EditorExport *exporter = EditorExport::get_singleton();
	if (exporter) {
		for (int i = 0; i < exporter->get_export_preset_count(); i++) {
			Ref<EditorExportPreset> preset = exporter->get_export_preset(i);
			if (preset.is_null()) {
				continue;
			}
			const Vector<uint8_t> preset_key = preset->resolve_script_encryption_key();
			if (preset_key.size() == 32) {
				key_edit->set_text(String::hex_encode_buffer(preset_key.ptr(), preset_key.size()));
				status_label->set_text(vformat(TTR("Key of the export preset \"%s\"."), preset->get_name()));
				return;
			}
		}
	}
	status_label->set_text(TTR("No export preset has an encryption key."));
}

void PCKPackageBuildDialog::_build_progress(const String &p_path, int p_done, int p_total) {
	if (progress) {
		progress->step(p_path, p_done);
	}
}

void PCKPackageBuildDialog::_build() {
	const String target = path_edit->get_text().strip_edges();
	// The key is used once and never kept.
	const String key_text = key_edit->get_text().strip_edges();
	key_edit->clear();
	if (target.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Choose the path of the pack to build."));
		return;
	}
	PCKPackageServer *server = PCKPackageServer::get_singleton();
	const Callable progress_callable = callable_mp(this, &PCKPackageBuildDialog::_build_progress);
	progress = memnew(EditorProgress("build_pck", TTR("Building Pack"), package->get_entry_map().size()));
	server->connect(SNAME("build_progress"), progress_callable);
	const Error err = server->build(package, target, key_text);
	server->disconnect(SNAME("build_progress"), progress_callable);
	memdelete(progress);
	progress = nullptr;
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Building the pack \"%s\" failed: %s.\nSee the Output panel for details."), target, error_names[err]));
		return;
	}
	const String local_path = ProjectSettings::get_singleton()->localize_path(target);
	if (local_path.begins_with("res://") && EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(local_path);
	}
	EditorToaster::get_singleton()->popup_str(vformat(TTR("Built pack \"%s\"."), local_path));
}

PCKPackageBuildDialog::PCKPackageBuildDialog() {
	set_title(TTR("Build Pack"));
	set_ok_button_text(TTR("Build"));
	connect(SceneStringName(confirmed), callable_mp(this, &PCKPackageBuildDialog::_build));

	file_dialog = memnew(EditorFileDialog);
	file_dialog->connect("file_selected", callable_mp(this, &PCKPackageBuildDialog::_path_selected));
	add_child(file_dialog);

	VBoxContainer *build_vb = memnew(VBoxContainer);
	add_child(build_vb);

	Label *path_label = memnew(Label(TTR("Pack file:")));
	build_vb->add_child(path_label);
	HBoxContainer *path_hb = memnew(HBoxContainer);
	build_vb->add_child(path_hb);
	path_edit = memnew(LineEdit);
	path_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	path_edit->set_accessibility_name(TTRC("Pack file"));
	path_hb->add_child(path_edit);
	register_text_enter(path_edit);
	Button *browse_button = memnew(Button(TTR("Browse...")));
	browse_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageBuildDialog::_popup_browse));
	path_hb->add_child(browse_button);

	Label *key_label = memnew(Label(TTR("Key (64 hexadecimal characters; empty for the key compiled into the engine). It is never stored:")));
	key_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	key_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	build_vb->add_child(key_label);
	HBoxContainer *key_hb = memnew(HBoxContainer);
	build_vb->add_child(key_hb);
	key_edit = memnew(LineEdit);
	key_edit->set_secret(true);
	key_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	key_edit->set_accessibility_name(TTRC("Pack key"));
	key_hb->add_child(key_edit);
	Button *preset_key_button = memnew(Button(TTR("Use Key from Export Preset")));
	preset_key_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageBuildDialog::_use_preset_key));
	key_hb->add_child(preset_key_button);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	build_vb->add_child(status_label);
}

// PCKPackageEditor

void PCKPackageEditor::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &PCKPackageEditor::_update_summary).call_deferred();
}

void PCKPackageEditor::_update_summary() {
	update_queued = false;
	int file_count = 0;
	int removal_count = 0;
	int missing_count = 0;
	int encrypted_count = 0;
	uint64_t total_size = 0;
	for (const KeyValue<String, PCKPackage::Entry> &kv : package->get_entry_map()) {
		const PCKPackage::Entry &entry = kv.value;
		if (entry.removal) {
			removal_count++;
			continue;
		}
		file_count++;
		encrypted_count += entry.encrypted ? 1 : 0;
		if (entry.source_type == PCKPackage::SOURCE_FILE) {
			Ref<FileAccess> f = FileAccess::open(entry.source_path, FileAccess::READ);
			if (f.is_valid()) {
				total_size += f->get_length();
			} else {
				missing_count++;
			}
		} else if (!entry.pending || entry.source_type == PCKPackage::SOURCE_DATA) {
			total_size += entry.size;
		}
	}

	String summary;
	if (read_only) {
		summary = vformat(TTR("Pack \"%s\" (format %d, engine %s): %d files, %s. Read-only: use \"Create Description...\" to edit a copy."), package->get_pack_path(), package->get_format_version(), package->get_engine_version(), file_count, String::humanize_size(total_size));
	} else {
		summary = vformat(TTR("Pack description: %d files (%s), %d removals, %d encrypted."), file_count, String::humanize_size(total_size), removal_count, encrypted_count);
		if (missing_count > 0) {
			summary += " " + vformat(TTR("%d source files are missing."), missing_count);
		}
		summary += " " + TTR("Edit the files in the PCK Package dock.");
	}
	summary_label->set_text(summary);
}

void PCKPackageEditor::_popup_file_dialog(int p_action) {
	file_action = FileAction(p_action);
	file_dialog->clear_filters();
	switch (file_action) {
		case FILE_ACTION_CREATE_DESCRIPTION: {
			file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
			file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
			file_dialog->set_title(TTR("Create Pack Description"));
			file_dialog->add_filter("*.tres", TTR("Text Resource"));
			file_dialog->add_filter("*.res", TTR("Binary Resource"));
			const String pack_path = ProjectSettings::get_singleton()->localize_path(package->get_pack_path());
			file_dialog->set_current_path(pack_path.begins_with("res://") ? pack_path.get_basename() + ".tres" : String("res://pack_description.tres"));
		} break;
	}
	file_dialog->popup_file_dialog();
}

void PCKPackageEditor::_file_selected(const String &p_path) {
	if (file_action == FILE_ACTION_CREATE_DESCRIPTION) {
		_create_description(p_path);
	}
}

void PCKPackageEditor::_create_description(const String &p_path) {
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
		EditorNode::get_singleton()->show_warning(vformat(TTR("Saving the pack description \"%s\" failed: %s."), p_path, error_names[err]));
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	const Ref<Resource> saved = ResourceLoader::load(p_path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
	if (saved.is_valid()) {
		// Deferred: editing another resource frees this editor.
		callable_mp(EditorInterface::get_singleton(), &EditorInterface::edit_resource).call_deferred(saved);
	}
}

void PCKPackageEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Sources moved, renamed, added or deleted outside of the Inspector.
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &PCKPackageEditor::_queue_update));
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->disconnect("filesystem_changed", callable_mp(this, &PCKPackageEditor::_queue_update));
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			build_button->set_button_icon(get_editor_theme_icon(SNAME("PCKPackage")));
			_queue_update();
		} break;
	}
}

PCKPackageEditor::PCKPackageEditor(const Ref<PCKPackage> &p_package) {
	package = p_package;
	read_only = !package->is_description();

	summary_label = memnew(Label);
	summary_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(summary_label);

	HFlowContainer *toolbar = memnew(HFlowContainer);
	add_child(toolbar);

	build_dialog = memnew(PCKPackageBuildDialog);
	add_child(build_dialog);

	build_button = memnew(Button(TTR("Build Pack...")));
	build_button->connect(SceneStringName(pressed), callable_mp(build_dialog, &PCKPackageBuildDialog::popup_for).bind(package));
	toolbar->add_child(build_button);

	create_description_button = memnew(Button(TTR("Create Description...")));
	create_description_button->set_tooltip_text(TTR("Save an editable description of this pack: every file is taken from this pack."));
	create_description_button->connect(SceneStringName(pressed), callable_mp(this, &PCKPackageEditor::_popup_file_dialog).bind(FILE_ACTION_CREATE_DESCRIPTION));
	toolbar->add_child(create_description_button);

	build_button->set_visible(!read_only);
	create_description_button->set_visible(read_only);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->connect("file_selected", callable_mp(this, &PCKPackageEditor::_file_selected));
	add_child(file_dialog);

	package->connect_changed(callable_mp(this, &PCKPackageEditor::_queue_update));
}

// EditorInspectorPluginPCKPackage

bool EditorInspectorPluginPCKPackage::can_handle(Object *p_object) {
	return Object::cast_to<PCKPackage>(p_object) != nullptr;
}

void EditorInspectorPluginPCKPackage::parse_category(Object *p_object, const String &p_category) {
	// Below the class header of PCKPackage, like the class's own properties.
	if (p_category != "PCKPackage") {
		return;
	}
	Ref<PCKPackage> package(Object::cast_to<PCKPackage>(p_object));
	ERR_FAIL_COND(package.is_null());
	add_custom_control(memnew(PCKPackageEditor(package)));
}

bool EditorInspectorPluginPCKPackage::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	const PCKPackage *package = Object::cast_to<PCKPackage>(p_object);
	if (!package) {
		return false;
	}
	if (package->is_description()) {
		// Only an opened pack has these.
		return p_path == "pack_path" || p_path == "format_version" || p_path == "engine_version";
	}
	// An opened pack is read-only: an edit followed by a save would rebuild it.
	return p_path == "base_pack" || p_path == "alignment" || p_path == "encrypted_directory";
}

// PCKPackageEditorPlugin

void PCKPackageEditorPlugin::edit(Object *p_object) {
	dock->edit(Ref<PCKPackage>(Object::cast_to<PCKPackage>(p_object)));
}

bool PCKPackageEditorPlugin::handles(Object *p_object) const {
	return PCKPackageDock::can_edit(p_object);
}

void PCKPackageEditorPlugin::make_visible(bool p_visible) {
	// Never closed here (like the Subtitles dock): it closes with its own close button.
	if (p_visible) {
		dock->make_visible();
	}
}

PCKPackageEditorPlugin::PCKPackageEditorPlugin() {
	dock = memnew(PCKPackageDock);
	EditorDockManager::get_singleton()->add_dock(dock);
	dock->close();

	Ref<EditorInspectorPluginPCKPackage> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
