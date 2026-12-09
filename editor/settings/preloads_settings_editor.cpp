/**************************************************************************/
/*  preloads_settings_editor.cpp                                          */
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

#include "preloads_settings_editor.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/files_manifest.h"
#include "core/io/preloads.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/foldable_container.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"

/////////////////////////////////////////////////////////////////////////////
// Data model.

PackedStringArray PreloadsSettingsEditor::move_path(const PackedStringArray &p_paths, int p_index, int p_offset) {
	const int target = p_index + p_offset;
	if (p_index < 0 || p_index >= p_paths.size() || target < 0 || target >= p_paths.size() || p_offset == 0) {
		return p_paths;
	}
	PackedStringArray paths = p_paths;
	const String path = paths[p_index];
	paths.remove_at(p_index);
	paths.insert(target, path);
	return paths;
}

Dictionary PreloadsSettingsEditor::move_manifest(const Dictionary &p_manifests, const String &p_name, int p_offset) {
	PackedStringArray names;
	for (const KeyValue<Variant, Variant> &kv : p_manifests) {
		names.push_back(kv.key);
	}
	names = move_path(names, names.find(p_name), p_offset);
	Dictionary manifests;
	for (const String &name : names) {
		manifests[name] = p_manifests[name];
	}
	return manifests;
}

Dictionary PreloadsSettingsEditor::rename_manifest(const Dictionary &p_manifests, const String &p_old_name, const String &p_new_name) {
	if (!p_manifests.has(p_old_name) || !get_manifest_name_error(p_manifests, p_new_name).is_empty()) {
		return p_manifests;
	}
	Dictionary manifests;
	for (const KeyValue<Variant, Variant> &kv : p_manifests) {
		manifests[String(kv.key) == p_old_name ? Variant(p_new_name) : kv.key] = kv.value;
	}
	return manifests;
}

String PreloadsSettingsEditor::get_manifest_name_error(const Dictionary &p_manifests, const String &p_name) {
	if (p_name.strip_edges().is_empty()) {
		return TTR("The name is empty.");
	}
	if (p_name != p_name.strip_edges()) {
		return TTR("The name starts or ends with a space.");
	}
	if (p_manifests.has(p_name)) {
		return vformat(TTR("A manifest named \"%s\" exists already."), p_name);
	}
	return String();
}

String PreloadsSettingsEditor::get_unique_manifest_name(const Dictionary &p_manifests, const String &p_path) {
	String base = p_path.get_file().get_basename().strip_edges();
	if (base.is_empty()) {
		base = "manifest";
	}
	String name = base;
	for (int number = 2; p_manifests.has(name); number++) {
		name = base + "_" + itos(number);
	}
	return name;
}

Dictionary PreloadsSettingsEditor::replace_manifest_path(const Dictionary &p_manifests, const String &p_old_path, const String &p_new_path) {
	Dictionary manifests;
	for (const KeyValue<Variant, Variant> &kv : p_manifests) {
		manifests[kv.key] = String(kv.value) == p_old_path ? Variant(p_new_path) : kv.value;
	}
	return manifests;
}

Dictionary PreloadsSettingsEditor::remove_manifest_path(const Dictionary &p_manifests, const String &p_path) {
	Dictionary manifests;
	for (const KeyValue<Variant, Variant> &kv : p_manifests) {
		if (String(kv.value) != p_path) {
			manifests[kv.key] = kv.value;
		}
	}
	return manifests;
}

void PreloadsSettingsEditor::hide_settings_from_general() {
	static bool hidden = false;
	if (hidden) {
		return;
	}
	hidden = true;
	// Only the base keys: feature overrides (`filesystem/resources/preloads.web`) stay in the General tab.
	ProjectSettings::get_singleton()->set_as_internal(SETTING_PRELOADS, true);
	ProjectSettings::get_singleton()->set_as_internal(SETTING_MANIFESTS, true);
}

PackedStringArray PreloadsSettingsEditor::_get_preloads() {
	return GLOBAL_GET(SETTING_PRELOADS);
}

Dictionary PreloadsSettingsEditor::_get_manifests() {
	return GLOBAL_GET(SETTING_MANIFESTS);
}

/////////////////////////////////////////////////////////////////////////////
// Editing (undo/redo, like the Autoload tab).

void PreloadsSettingsEditor::_commit_preloads(const PackedStringArray &p_paths, const String &p_action) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action);
	undo_redo->add_do_property(ProjectSettings::get_singleton(), SETTING_PRELOADS, p_paths);
	undo_redo->add_undo_property(ProjectSettings::get_singleton(), SETTING_PRELOADS, _get_preloads());
	undo_redo->add_do_method(this, "update_preloads");
	undo_redo->add_undo_method(this, "update_preloads");
	undo_redo->add_do_method(this, "emit_signal", "preloads_changed");
	undo_redo->add_undo_method(this, "emit_signal", "preloads_changed");
	undo_redo->commit_action();
}

void PreloadsSettingsEditor::_commit_manifests(const Dictionary &p_manifests, const String &p_action) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action);
	undo_redo->add_do_property(ProjectSettings::get_singleton(), SETTING_MANIFESTS, p_manifests);
	undo_redo->add_undo_property(ProjectSettings::get_singleton(), SETTING_MANIFESTS, _get_manifests());
	undo_redo->add_do_method(this, "update_preloads");
	undo_redo->add_undo_method(this, "update_preloads");
	undo_redo->add_do_method(this, "emit_signal", "preloads_changed");
	undo_redo->add_undo_method(this, "emit_signal", "preloads_changed");
	undo_redo->commit_action();
}

void PreloadsSettingsEditor::_popup_file_dialog(int p_target) {
	dialog_target = FileDialogTarget(p_target);
	file_dialog->clear_filters();
	file_dialog->add_filter("*.tres,*.res", p_target == DIALOG_PRELOADS ? TTR("Preloads") : TTR("Files Manifest"));
	file_dialog->set_title(p_target == DIALOG_PRELOADS ? TTR("Add Preloads File") : TTR("Add Files Manifest"));
	file_dialog->popup_file_dialog();
}

void PreloadsSettingsEditor::_file_selected(const String &p_path) {
	if (dialog_target == DIALOG_PRELOADS) {
		PackedStringArray paths = _get_preloads();
		if (paths.has(p_path)) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("\"%s\" is listed already."), p_path));
			return;
		}
		paths.push_back(p_path);
		_commit_preloads(paths, TTR("Add Preloads File"));
		return;
	}
	Dictionary manifests = _get_manifests();
	manifests[get_unique_manifest_name(manifests, p_path)] = p_path;
	_commit_manifests(manifests, TTR("Add Named Manifest"));
}

void PreloadsSettingsEditor::_preloads_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	const int index = item->get_metadata(0);
	const PackedStringArray paths = _get_preloads();
	ERR_FAIL_INDEX(index, paths.size());
	if (p_id == BUTTON_REMOVE) {
		PackedStringArray removed = paths;
		removed.remove_at(index);
		_commit_preloads(removed, TTR("Remove Preloads File"));
	} else {
		_commit_preloads(move_path(paths, index, p_id == BUTTON_MOVE_UP ? -1 : 1), TTR("Move Preloads File"));
	}
}

void PreloadsSettingsEditor::_manifests_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	const String name = item->get_metadata(0);
	const Dictionary manifests = _get_manifests();
	ERR_FAIL_COND(!manifests.has(name));
	if (p_id == BUTTON_REMOVE) {
		Dictionary removed = manifests.duplicate();
		removed.erase(name);
		_commit_manifests(removed, TTR("Remove Named Manifest"));
	} else {
		_commit_manifests(move_manifest(manifests, name, p_id == BUTTON_MOVE_UP ? -1 : 1), TTR("Move Named Manifest"));
	}
}

void PreloadsSettingsEditor::_manifest_edited() {
	if (updating) {
		return;
	}
	TreeItem *item = manifests_tree->get_edited();
	ERR_FAIL_NULL(item);
	const String old_name = item->get_metadata(0);
	const String new_name = item->get_text(0);
	if (new_name == old_name) {
		return;
	}
	const Dictionary manifests = _get_manifests();
	const String error = get_manifest_name_error(manifests, new_name);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
		// Rebuilt after the edit ends: the cell shows the old name again.
		callable_mp(this, &PreloadsSettingsEditor::update_preloads).call_deferred();
		return;
	}
	_commit_manifests(rename_manifest(manifests, old_name, new_name), TTR("Rename Named Manifest"));
}

void PreloadsSettingsEditor::_item_activated(Tree *p_tree, int p_column) {
	TreeItem *item = p_tree->get_selected();
	if (item == nullptr) {
		return;
	}
	// The path column of the preview and the lists: show the file in the FileSystem dock.
	const String path = p_tree == manifests_tree ? item->get_text(1) : item->get_tooltip_text(0);
	if (path.begins_with("res://") && FileSystemDock::get_singleton()) {
		FileSystemDock::get_singleton()->navigate_to_path(path);
	}
}

void PreloadsSettingsEditor::_preview_folding_changed(bool p_folded) {
	if (!p_folded) {
		_update_preview();
	}
}

void PreloadsSettingsEditor::connect_filesystem_dock_signals(FileSystemDock *p_fs_dock) {
	p_fs_dock->connect("files_moved", callable_mp(this, &PreloadsSettingsEditor::_filesystem_files_moved));
	p_fs_dock->connect("file_removed", callable_mp(this, &PreloadsSettingsEditor::_filesystem_file_removed));
}

// Like Godot's Localization tab, file moves change the settings directly (no undo step of their own).
void PreloadsSettingsEditor::_filesystem_files_moved(const String &p_old_file, const String &p_new_file) {
	bool changed = false;
	PackedStringArray preloads = _get_preloads();
	const int index = preloads.find(p_old_file);
	if (index >= 0) {
		preloads.set(index, p_new_file);
		ProjectSettings::get_singleton()->set_setting(SETTING_PRELOADS, preloads);
		changed = true;
	}
	const Dictionary manifests = _get_manifests();
	const Dictionary moved = replace_manifest_path(manifests, p_old_file, p_new_file);
	if (moved != manifests) {
		ProjectSettings::get_singleton()->set_setting(SETTING_MANIFESTS, moved);
		changed = true;
	}
	if (changed) {
		update_preloads();
		emit_signal(SNAME("preloads_changed"));
	}
}

void PreloadsSettingsEditor::_filesystem_file_removed(const String &p_file) {
	bool changed = false;
	PackedStringArray preloads = _get_preloads();
	if (preloads.has(p_file)) {
		preloads.erase(p_file);
		ProjectSettings::get_singleton()->set_setting(SETTING_PRELOADS, preloads);
		changed = true;
	}
	const Dictionary manifests = _get_manifests();
	const Dictionary kept = remove_manifest_path(manifests, p_file);
	if (kept.size() != manifests.size()) {
		ProjectSettings::get_singleton()->set_setting(SETTING_MANIFESTS, kept);
		changed = true;
	}
	if (changed) {
		update_preloads();
		emit_signal(SNAME("preloads_changed"));
	}
}

/////////////////////////////////////////////////////////////////////////////
// Display.

Tree *PreloadsSettingsEditor::_create_tree(const String &p_accessibility_name) {
	Tree *tree = memnew(Tree);
	tree->set_accessibility_name(p_accessibility_name);
	tree->set_hide_root(true);
	tree->set_column_titles_visible(true);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(0, 110 * EDSCALE));
	return tree;
}

FoldableContainer *PreloadsSettingsEditor::_add_section(const String &p_title, const String &p_hint, Control *p_content) {
	FoldableContainer *section = memnew(FoldableContainer);
	section->set_title(p_title);
	section->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(section);

	VBoxContainer *vbox = memnew(VBoxContainer);
	section->add_child(vbox);
	Label *hint = memnew(Label(p_hint));
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	// A wrapping Label without a minimum width would make the dialog thousands of pixels tall.
	hint->set_custom_minimum_size(Size2(300 * EDSCALE, 0));
	hint->set_theme_type_variation("HeaderSmall");
	vbox->add_child(hint);
	vbox->add_child(p_content);
	return section;
}

void PreloadsSettingsEditor::_add_row_buttons(TreeItem *p_item, int p_column, int p_index, int p_count) {
	p_item->add_button(p_column, get_editor_theme_icon(SNAME("MoveUp")), BUTTON_MOVE_UP, p_index == 0, TTR("Move Up"));
	p_item->add_button(p_column, get_editor_theme_icon(SNAME("MoveDown")), BUTTON_MOVE_DOWN, p_index == p_count - 1, TTR("Move Down"));
	p_item->add_button(p_column, get_editor_theme_icon(SNAME("Remove")), BUTTON_REMOVE, false, TTR("Remove"));
}

void PreloadsSettingsEditor::_add_manifest_files(TreeItem *p_parent, const Variant &p_manifest) {
	Ref<FilesManifest> manifest = p_manifest;
	if (manifest.is_null() && p_manifest.get_type() == Variant::STRING) {
		const String path = p_manifest;
		if (ResourceLoader::exists(path)) {
			manifest = ResourceLoader::load(path);
		}
	}
	if (manifest.is_null()) {
		p_parent->set_text(1, TTR("Not a Files Manifest"));
		p_parent->set_custom_color(1, get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		return;
	}
	// Preview mode (entry counts asked): nothing is created or reported as missing.
	LocalVector<int> counts;
	const PackedStringArray paths = manifest->get_paths(nullptr, &counts);
	p_parent->set_text(1, vformat(TTRN("%d file", "%d files", paths.size()), paths.size()));
	const int shown = MIN(paths.size(), PREVIEW_FILE_LIMIT);
	for (int i = 0; i < shown; i++) {
		TreeItem *file = preview_tree->create_item(p_parent);
		file->set_text(0, paths[i]);
		file->set_tooltip_text(0, paths[i]);
		file->set_icon(0, get_editor_theme_icon(SNAME("File")));
	}
	if (paths.size() > shown) {
		TreeItem *more = preview_tree->create_item(p_parent);
		more->set_text(0, vformat(TTR("... and %d more"), paths.size() - shown));
		more->set_custom_color(0, get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
	}
	p_parent->set_collapsed(paths.size() > 10);
}

void PreloadsSettingsEditor::_update_preview() {
	if (preview_section->is_folded()) {
		return; // Built when unfolded: it loads the Preloads files and lists the manifest folders.
	}
	// Built again only when a list or one of the listed files changed, not on every undo or theme change.
	uint32_t signature = hash_murmur3_one_32(Variant(_get_preloads()).hash());
	signature = hash_murmur3_one_32(Variant(_get_manifests()).hash(), signature);
	for (const String &path : _get_preloads()) {
		signature = hash_murmur3_one_64(FileAccess::exists(path) ? FileAccess::get_modified_time(path) : 0, signature);
	}
	for (const KeyValue<Variant, Variant> &kv : _get_manifests()) {
		const String path = kv.value;
		signature = hash_murmur3_one_64(FileAccess::exists(path) ? FileAccess::get_modified_time(path) : 0, signature);
	}
	if (preview_built && signature == preview_signature) {
		return;
	}
	preview_built = true;
	preview_signature = signature;
	preview_tree->clear();
	const Color warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	TreeItem *root = preview_tree->create_item();

	for (const String &path : _get_preloads()) {
		TreeItem *file = preview_tree->create_item(root);
		file->set_text(0, path);
		file->set_tooltip_text(0, path);
		file->set_icon(0, EditorNode::get_singleton()->get_class_icon("Preloads", "Resource"));
		Ref<Preloads> preloads;
		if (ResourceLoader::exists(path)) {
			preloads = ResourceLoader::load(path);
		}
		if (preloads.is_null()) {
			file->set_text(1, TTR("Not a Preloads resource"));
			file->set_custom_color(1, warning_color);
			continue;
		}
		const TypedArray<Resource> resources = preloads->get_resources();
		const PackedStringArray paths = preloads->get_paths();
		const TypedArray<FilesManifest> manifests = preloads->get_manifests();
		file->set_text(1, vformat(TTR("%d resources, %d paths, %d manifests, %d keys"), resources.size(), paths.size(), manifests.size(), preloads->get_keys().size()));
		for (const Variant &value : resources) {
			const Ref<Resource> resource = value;
			if (resource.is_null()) {
				continue;
			}
			TreeItem *item = preview_tree->create_item(file);
			const String shown = resource->get_path().is_empty() ? resource->get_name() : resource->get_path();
			item->set_text(0, shown.is_empty() ? TTR("(no path or name: skipped)") : shown);
			item->set_tooltip_text(0, resource->get_path());
			item->set_icon(0, EditorNode::get_singleton()->get_object_icon(resource.ptr(), "Resource"));
			item->set_text(1, resource->get_class());
		}
		for (const String &resource_path : paths) {
			TreeItem *item = preview_tree->create_item(file);
			item->set_text(0, resource_path);
			item->set_tooltip_text(0, resource_path);
			item->set_icon(0, get_editor_theme_icon(SNAME("File")));
			item->set_text(1, TTR("Path"));
		}
		for (const Variant &manifest : manifests) {
			const Ref<FilesManifest> files = manifest;
			TreeItem *item = preview_tree->create_item(file);
			const String manifest_path = files.is_valid() ? files->get_path() : String();
			item->set_text(0, manifest_path.is_empty() || manifest_path.contains("::") ? TTR("Built-in Files Manifest") : manifest_path);
			item->set_tooltip_text(0, manifest_path);
			item->set_icon(0, EditorNode::get_singleton()->get_class_icon("FilesManifest", "Resource"));
			_add_manifest_files(item, manifest);
		}
		for (const KeyValue<Variant, Variant> &kv : preloads->get_keys()) {
			TreeItem *item = preview_tree->create_item(file);
			item->set_text(0, vformat("%s -> %s", kv.key, kv.value));
			item->set_icon(0, get_editor_theme_icon(SNAME("Key")));
			item->set_text(1, TTR("Key"));
		}
	}

	for (const KeyValue<Variant, Variant> &kv : _get_manifests()) {
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, vformat("%s (%s)", kv.key, kv.value));
		item->set_tooltip_text(0, kv.value);
		item->set_icon(0, EditorNode::get_singleton()->get_class_icon("FilesManifest", "Resource"));
		_add_manifest_files(item, kv.value);
	}

	if (root->get_first_child() == nullptr) {
		TreeItem *empty = preview_tree->create_item(root);
		empty->set_text(0, TTR("Nothing is loaded at start."));
		empty->set_custom_color(0, get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
	}
}

void PreloadsSettingsEditor::update_preloads() {
	if (!is_inside_tree()) {
		return;
	}
	updating = true;

	preloads_tree->clear();
	TreeItem *root = preloads_tree->create_item();
	const PackedStringArray preloads = _get_preloads();
	for (int i = 0; i < preloads.size(); i++) {
		TreeItem *item = preloads_tree->create_item(root);
		item->set_metadata(0, i);
		item->set_text(0, itos(i + 1));
		item->set_text(1, preloads[i]);
		item->set_tooltip_text(0, preloads[i]);
		item->set_tooltip_text(1, preloads[i]);
		item->set_icon(1, EditorNode::get_singleton()->get_class_icon("Preloads", "Resource"));
		if (!ResourceLoader::exists(preloads[i])) {
			item->set_custom_color(1, get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
			item->set_tooltip_text(1, vformat(TTR("\"%s\" does not exist."), preloads[i]));
		}
		_add_row_buttons(item, 2, i, preloads.size());
	}

	manifests_tree->clear();
	root = manifests_tree->create_item();
	const Dictionary manifests = _get_manifests();
	int index = 0;
	for (const KeyValue<Variant, Variant> &kv : manifests) {
		TreeItem *item = manifests_tree->create_item(root);
		item->set_metadata(0, kv.key);
		item->set_text(0, kv.key);
		item->set_editable(0, true);
		item->set_tooltip_text(0, TTR("Double-click to rename. Scripts use this name with FilesManifestServer."));
		item->set_text(1, kv.value);
		item->set_tooltip_text(1, kv.value);
		item->set_icon(1, EditorNode::get_singleton()->get_class_icon("FilesManifest", "Resource"));
		if (!ResourceLoader::exists(kv.value)) {
			item->set_custom_color(1, get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
		}
		_add_row_buttons(item, 2, index++, manifests.size());
	}

	_update_preview();
	updating = false;
}

void PreloadsSettingsEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			update_preloads();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			update_preloads();
		} break;
	}
}

void PreloadsSettingsEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update_preloads"), &PreloadsSettingsEditor::update_preloads);

	ADD_SIGNAL(MethodInfo("preloads_changed"));
}

PreloadsSettingsEditor::PreloadsSettingsEditor() {
	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->connect("file_selected", callable_mp(this, &PreloadsSettingsEditor::_file_selected));
	add_child(file_dialog);

	// Preloads files: loaded and kept in memory at game start.
	VBoxContainer *preloads_box = memnew(VBoxContainer);
	preloads_box->set_v_size_flags(SIZE_EXPAND_FILL);
	HBoxContainer *preloads_bar = memnew(HBoxContainer);
	preloads_box->add_child(preloads_bar);
	Button *add_preloads = memnew(Button(TTRC("Add Preloads File")));
	add_preloads->connect(SceneStringName(pressed), callable_mp(this, &PreloadsSettingsEditor::_popup_file_dialog).bind(DIALOG_PRELOADS));
	preloads_bar->add_child(add_preloads);

	preloads_tree = _create_tree(TTRC("Preloads Files"));
	preloads_tree->set_columns(3);
	preloads_tree->set_column_title(0, "#");
	preloads_tree->set_column_expand(0, false);
	preloads_tree->set_column_custom_minimum_width(0, 40 * EDSCALE);
	preloads_tree->set_column_title(1, TTRC("Path"));
	preloads_tree->set_column_title_alignment(1, HORIZONTAL_ALIGNMENT_LEFT);
	preloads_tree->set_column_expand(1, true);
	preloads_tree->set_column_clip_content(1, true);
	preloads_tree->set_column_expand(2, false);
	preloads_tree->connect("button_clicked", callable_mp(this, &PreloadsSettingsEditor::_preloads_button_clicked));
	preloads_tree->connect("item_activated", callable_mp(this, &PreloadsSettingsEditor::_item_activated).bind(preloads_tree, 1));
	preloads_box->add_child(preloads_tree);
	_add_section(TTRC("Preloads Files"), TTRC("Preloads resources that ResourceDatabase loads at game start, in this order, before the autoloads. They stay in memory and are found by path or key."), preloads_box);

	// Named manifests: registered in FilesManifestServer by name.
	VBoxContainer *manifests_box = memnew(VBoxContainer);
	manifests_box->set_v_size_flags(SIZE_EXPAND_FILL);
	HBoxContainer *manifests_bar = memnew(HBoxContainer);
	manifests_box->add_child(manifests_bar);
	Button *add_manifest = memnew(Button(TTRC("Add Files Manifest")));
	add_manifest->connect(SceneStringName(pressed), callable_mp(this, &PreloadsSettingsEditor::_popup_file_dialog).bind(DIALOG_MANIFEST));
	manifests_bar->add_child(add_manifest);

	manifests_tree = _create_tree(TTRC("Named Manifests"));
	manifests_tree->set_columns(3);
	manifests_tree->set_column_title(0, TTRC("Name"));
	manifests_tree->set_column_title_alignment(0, HORIZONTAL_ALIGNMENT_LEFT);
	manifests_tree->set_column_expand(0, true);
	manifests_tree->set_column_expand_ratio(0, 1);
	manifests_tree->set_column_title(1, TTRC("Path"));
	manifests_tree->set_column_title_alignment(1, HORIZONTAL_ALIGNMENT_LEFT);
	manifests_tree->set_column_expand(1, true);
	manifests_tree->set_column_expand_ratio(1, 2);
	manifests_tree->set_column_clip_content(1, true);
	manifests_tree->set_column_expand(2, false);
	manifests_tree->connect("button_clicked", callable_mp(this, &PreloadsSettingsEditor::_manifests_button_clicked));
	manifests_tree->connect("item_edited", callable_mp(this, &PreloadsSettingsEditor::_manifest_edited));
	manifests_tree->connect("item_activated", callable_mp(this, &PreloadsSettingsEditor::_item_activated).bind(manifests_tree, 1));
	manifests_box->add_child(manifests_tree);
	_add_section(TTRC("Named Manifests"), TTRC("Files manifests that FilesManifestServer registers by name on first use. Their files load when a script asks for them."), manifests_box);

	// Read-only preview of what the two lists load.
	preview_tree = _create_tree(TTRC("Preview"));
	preview_tree->set_columns(2);
	preview_tree->set_column_title(0, TTRC("Loads"));
	preview_tree->set_column_title_alignment(0, HORIZONTAL_ALIGNMENT_LEFT);
	preview_tree->set_column_expand(0, true);
	preview_tree->set_column_expand_ratio(0, 3);
	preview_tree->set_column_clip_content(0, true);
	preview_tree->set_column_title(1, TTRC("Details"));
	preview_tree->set_column_title_alignment(1, HORIZONTAL_ALIGNMENT_LEFT);
	preview_tree->set_column_expand(1, true);
	preview_tree->set_column_expand_ratio(1, 1);
	preview_tree->connect("item_activated", callable_mp(this, &PreloadsSettingsEditor::_item_activated).bind(preview_tree, 0));
	preview_section = _add_section(TTRC("Preview"), TTRC("What the lists above load (read-only). Unfolding loads the Preloads files with their resources into the editor; it is built again only when a list or a listed file changes. Manifest folders are listed, not loaded."), preview_tree);
	preview_section->set_folded(true);
	preview_section->connect("folding_changed", callable_mp(this, &PreloadsSettingsEditor::_preview_folding_changed));
}
