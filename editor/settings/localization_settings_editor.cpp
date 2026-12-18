/**************************************************************************/
/*  localization_settings_editor.cpp                                      */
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

#include "localization_settings_editor.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/files_manifest.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "core/string/localization_server.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_quick_open_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/settings/project_settings_editor.h"
#include "editor/themes/editor_scale.h"
#include "editor/translations/editor_locale_dialog.h"
#include "editor/translations/editor_translation_parser.h"
#include "editor/translations/template_generator.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/foldable_container.h"
#include "scene/gui/label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

// The settings of one group (`internationalization/text_insertion/*`) as an object for an EditorInspector, like the
// sections of the General tab: names without the group, values, hints and defaults from ProjectSettings.
class LocalizationSettingsSection : public Object {
	GDCLASS(LocalizationSettingsSection, Object);

	String section;

	String _get_full_name(const StringName &p_name) const {
		return section + "/" + String(p_name);
	}

protected:
	bool _set(const StringName &p_name, const Variant &p_value) {
		const String name = _get_full_name(p_name);
		if (!ProjectSettings::get_singleton()->has_setting(name)) {
			return false;
		}
		ProjectSettings::get_singleton()->set_setting(name, p_value);
		return true;
	}

	bool _get(const StringName &p_name, Variant &r_ret) const {
		const String name = _get_full_name(p_name);
		if (!ProjectSettings::get_singleton()->has_setting(name)) {
			return false;
		}
		r_ret = ProjectSettings::get_singleton()->get_setting(name);
		return true;
	}

	void _get_property_list(List<PropertyInfo> *p_list) const {
		List<PropertyInfo> infos;
		ProjectSettings::get_singleton()->get_property_list(&infos);
		const String prefix = section + "/";
		for (PropertyInfo &info : infos) {
			if (info.name.begins_with(prefix) && !info.name.trim_prefix(prefix).contains_char('/')) {
				info.name = info.name.trim_prefix(prefix);
				p_list->push_back(info);
			}
		}
	}

	bool _property_can_revert(const StringName &p_name) const {
		return ProjectSettings::get_singleton()->property_can_revert(_get_full_name(p_name));
	}

	bool _property_get_revert(const StringName &p_name, Variant &r_property) const {
		r_property = ProjectSettings::get_singleton()->property_get_revert(_get_full_name(p_name));
		return true;
	}

public:
	void set_section(const String &p_section) {
		section = p_section;
		notify_property_list_changed();
	}
};

/////////////////////////////////////////////////////////////////////////////
// Data model.

PackedStringArray LocalizationSettingsEditor::get_catalog_paths() {
	PackedStringArray paths;
	HashSet<String> listed;
	const Array manifests = GLOBAL_GET(LocalizationServer::SETTING_CATALOG_MANIFESTS);
	for (const Variant &value : manifests) {
		const Ref<FilesManifest> manifest = value;
		if (manifest.is_null()) {
			continue;
		}
		// Preview mode (entry counts asked): nothing is created or reported as missing.
		LocalVector<int> counts;
		for (const String &path : LocalizationServer::get_catalog_files(manifest)->get_paths(nullptr, &counts)) {
			if (!listed.has(path)) {
				listed.insert(path);
				paths.push_back(path);
			}
		}
	}
	return paths;
}

LocalizationSettingsEditor::CatalogEntry LocalizationSettingsEditor::load_catalog_entry(const String &p_path) {
	CatalogEntry entry;
	entry.path = p_path;
	entry.modified_time = FileAccess::exists(p_path) ? FileAccess::get_modified_time(p_path) : 0;
	const Ref<LocalizationCatalog> catalog = ResourceLoader::exists(p_path) ? ResourceLoader::load(p_path) : Ref<Resource>();
	if (catalog.is_valid()) {
		entry.type = catalog->get_class();
		entry.channel = catalog->get_channel();
		entry.locales = catalog->get_locales();
		entry.key_count = catalog->get_key_count();
	}
	return entry;
}

Vector<LocalizationSettingsEditor::CatalogEntry> LocalizationSettingsEditor::get_catalog_entries() {
	Vector<CatalogEntry> entries;
	for (const String &path : get_catalog_paths()) {
		entries.push_back(load_catalog_entry(path));
	}
	return entries;
}

PackedStringArray LocalizationSettingsEditor::get_legacy_translations() {
	return GLOBAL_GET(SETTING_TRANSLATIONS);
}

Dictionary LocalizationSettingsEditor::get_legacy_remaps() {
	return GLOBAL_GET(SETTING_TRANSLATION_REMAPS);
}

PackedStringArray LocalizationSettingsEditor::replace_path(const PackedStringArray &p_paths, const String &p_old_path, const String &p_new_path) {
	PackedStringArray paths = p_paths;
	const int index = paths.find(p_old_path);
	if (index >= 0) {
		paths.set(index, p_new_path);
	}
	return paths;
}

Dictionary LocalizationSettingsEditor::replace_remap_path(const Dictionary &p_remaps, const String &p_old_path, const String &p_new_path) {
	Dictionary remaps;
	for (const KeyValue<Variant, Variant> &kv : p_remaps) {
		// Each remap is `path:locale`; the locale follows the last colon.
		PackedStringArray remapped = kv.value;
		for (int i = 0; i < remapped.size(); i++) {
			const int colon = remapped[i].rfind_char(':');
			if (colon > 0 && remapped[i].substr(0, colon) == p_old_path) {
				remapped.set(i, p_new_path + remapped[i].substr(colon));
			}
		}
		remaps[String(kv.key) == p_old_path ? Variant(p_new_path) : kv.key] = remapped;
	}
	return remaps;
}

PackedStringArray LocalizationSettingsEditor::drop_path(const PackedStringArray &p_paths, int p_from, int p_target, int p_section) {
	if (p_from < 0 || p_from >= p_paths.size() || p_target < 0 || p_target >= p_paths.size()) {
		return p_paths;
	}
	int target = p_target + MAX(p_section, 0);
	if (target > p_from) {
		target -= 1; // The dragged entry is removed first.
	}
	if (target == p_from) {
		return p_paths;
	}
	PackedStringArray paths = p_paths;
	const String path = paths[p_from];
	paths.remove_at(p_from);
	paths.insert(target, path);
	return paths;
}

Dictionary LocalizationSettingsEditor::add_remap_resources(const Dictionary &p_remaps, const PackedStringArray &p_paths) {
	Dictionary remaps = p_remaps.duplicate();
	for (const String &path : p_paths) {
		if (!remaps.has(path)) {
			remaps[path] = PackedStringArray();
		}
	}
	return remaps;
}

Dictionary LocalizationSettingsEditor::add_remap_options(const Dictionary &p_remaps, const String &p_key, const PackedStringArray &p_paths) {
	ERR_FAIL_COND_V(!p_remaps.has(p_key), p_remaps);
	Dictionary remaps = p_remaps.duplicate();
	PackedStringArray remapped = remaps[p_key];
	for (const String &path : p_paths) {
		remapped.push_back(path + ":en");
	}
	remaps[p_key] = remapped;
	return remaps;
}

Dictionary LocalizationSettingsEditor::set_remap_locale(const Dictionary &p_remaps, const String &p_key, int p_index, const String &p_locale) {
	ERR_FAIL_COND_V(!p_remaps.has(p_key), p_remaps);
	PackedStringArray remapped = p_remaps[p_key];
	ERR_FAIL_INDEX_V(p_index, remapped.size(), p_remaps);
	const int colon = remapped[p_index].rfind_char(':');
	const String path = colon > 0 ? remapped[p_index].substr(0, colon) : remapped[p_index];
	remapped.set(p_index, path + ":" + p_locale);
	Dictionary remaps = p_remaps.duplicate();
	remaps[p_key] = remapped;
	return remaps;
}

Dictionary LocalizationSettingsEditor::remove_remap_option(const Dictionary &p_remaps, const String &p_key, int p_index) {
	ERR_FAIL_COND_V(!p_remaps.has(p_key), p_remaps);
	PackedStringArray remapped = p_remaps[p_key];
	ERR_FAIL_INDEX_V(p_index, remapped.size(), p_remaps);
	remapped.remove_at(p_index);
	Dictionary remaps = p_remaps.duplicate();
	remaps[p_key] = remapped;
	return remaps;
}

/////////////////////////////////////////////////////////////////////////////
// Editing (undo/redo, like Godot's tab).

void LocalizationSettingsEditor::_commit_setting(const String &p_setting, const Variant &p_value, const String &p_action) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action);
	undo_redo->add_do_property(ProjectSettings::get_singleton(), p_setting, p_value);
	undo_redo->add_undo_property(ProjectSettings::get_singleton(), p_setting, GLOBAL_GET(p_setting));
	undo_redo->add_do_method(this, "update_localization");
	undo_redo->add_undo_method(this, "update_localization");
	undo_redo->add_do_method(this, "emit_signal", "localization_changed");
	undo_redo->add_undo_method(this, "emit_signal", "localization_changed");
	undo_redo->commit_action();
}

// The file types of the dialogs; rebuilt when the tab enters the tree and before the POT dialog opens, because
// the parsers of scenes, resources, C# and plugins register after the Project Settings dialog is created.
void LocalizationSettingsEditor::_update_file_filters() {
	translations_dialog->clear_filters();
	List<String> translation_extensions;
	ResourceLoader::get_recognized_extensions_for_type("Translation", &translation_extensions);
	translation_extensions.erase("csv"); // Imported into translations, not a translation file itself.
	for (const String &extension : translation_extensions) {
		translations_dialog->add_filter("*." + extension);
	}

	remap_resource_dialog->clear_filters();
	remap_option_dialog->clear_filters();
	List<String> resource_extensions;
	ResourceLoader::get_recognized_extensions_for_type("Resource", &resource_extensions);
	for (const String &extension : resource_extensions) {
		remap_resource_dialog->add_filter("*." + extension);
		remap_option_dialog->add_filter("*." + extension);
	}

	pot_files_dialog->clear_filters();
	List<String> parser_extensions;
	EditorTranslationParser::get_singleton()->get_recognized_extensions(&parser_extensions);
	for (const String &extension : parser_extensions) {
		pot_files_dialog->add_filter("*." + extension);
	}
}

void LocalizationSettingsEditor::_remap_resources_add(const PackedStringArray &p_paths) {
	const Dictionary remaps = get_legacy_remaps();
	const Dictionary added = add_remap_resources(remaps, p_paths);
	const int count = added.size() - remaps.size();
	if (count > 0) {
		_commit_setting(SETTING_TRANSLATION_REMAPS, added, vformat(TTRN("Translation Resource Remap: Add %d Path", "Translation Resource Remap: Add %d Paths", count), count));
	}
}

void LocalizationSettingsEditor::_remap_selected() {
	if (updating) {
		return;
	}
	TreeItem *item = remaps_tree->get_selected();
	selected_remap = item ? String(item->get_metadata(0)) : String();
	callable_mp(this, &LocalizationSettingsEditor::_update_remaps).call_deferred();
}

void LocalizationSettingsEditor::_remap_removed(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (updating || item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	Dictionary remaps = get_legacy_remaps().duplicate();
	const String key = item->get_metadata(0);
	ERR_FAIL_COND(!remaps.has(key));
	remaps.erase(key);
	_commit_setting(SETTING_TRANSLATION_REMAPS, remaps, TTR("Remove Resource Remap"));
}

void LocalizationSettingsEditor::_remap_options_add(const PackedStringArray &p_paths) {
	ERR_FAIL_COND(!get_legacy_remaps().has(selected_remap));
	_commit_setting(SETTING_TRANSLATION_REMAPS, add_remap_options(get_legacy_remaps(), selected_remap, p_paths), vformat(TTRN("Translation Resource Remap: Add %d Remap", "Translation Resource Remap: Add %d Remaps", p_paths.size()), p_paths.size()));
}

void LocalizationSettingsEditor::_remap_option_removed(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (updating || item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	_commit_setting(SETTING_TRANSLATION_REMAPS, remove_remap_option(get_legacy_remaps(), selected_remap, item->get_metadata(0)), TTR("Remove Resource Remap Option"));
}

void LocalizationSettingsEditor::_remap_locale_popup(bool p_arrow_clicked) {
	TreeItem *item = remap_options_tree->get_edited();
	ERR_FAIL_NULL(item);
	edited_remap_option = item->get_metadata(0);
	locale_dialog->set_locale(item->get_tooltip_text(1));
	locale_dialog->popup_locale_dialog();
}

void LocalizationSettingsEditor::_remap_locale_selected(const String &p_locale) {
	if (edited_remap_option < 0) {
		return;
	}
	const int index = edited_remap_option;
	edited_remap_option = -1;
	_commit_setting(SETTING_TRANSLATION_REMAPS, set_remap_locale(get_legacy_remaps(), selected_remap, index, p_locale), TTR("Change Resource Remap Language"));
}

void LocalizationSettingsEditor::_translations_add(const PackedStringArray &p_paths) {
	const PackedStringArray old_paths = get_legacy_translations();
	PackedStringArray paths = old_paths;
	for (const String &path : p_paths) {
		if (!paths.has(path)) {
			paths.push_back(path);
		}
	}
	const int count = paths.size() - old_paths.size();
	if (count > 0) {
		_commit_setting(SETTING_TRANSLATIONS, paths, vformat(TTRN("Add %d Translation", "Add %d Translations", count), count));
	}
}

void LocalizationSettingsEditor::_translation_removed(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	PackedStringArray paths = get_legacy_translations();
	const int index = item->get_metadata(0);
	ERR_FAIL_INDEX(index, paths.size());
	paths.remove_at(index);
	_commit_setting(SETTING_TRANSLATIONS, paths, TTR("Remove Translation"));
}

void LocalizationSettingsEditor::_pot_files_open() {
	_update_file_filters();
	pot_files_dialog->popup_file_dialog();
}

void LocalizationSettingsEditor::_pot_files_add(const PackedStringArray &p_paths) {
	const PackedStringArray old_sources = GLOBAL_GET(SETTING_POT_FILES);
	PackedStringArray sources = old_sources;
	for (const String &path : p_paths) {
		if (!sources.has(path)) {
			sources.push_back(path);
		}
	}
	const int count = sources.size() - old_sources.size();
	if (count > 0) {
		_commit_setting(SETTING_POT_FILES, sources, vformat(TTRN("Add %d file for template generation", "Add %d files for template generation", count), count));
	}
}

void LocalizationSettingsEditor::_pot_file_add_one(const String &p_path) {
	if (!p_path.is_empty()) {
		_pot_files_add({ p_path });
	}
}

void LocalizationSettingsEditor::_pot_quick_open() {
	pot_quick_open_dialog->popup_dialog({ "PackedScene", "Script" }, callable_mp(this, &LocalizationSettingsEditor::_pot_file_add_one));
}

void LocalizationSettingsEditor::_pot_file_removed(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (item == nullptr || p_button != MouseButton::LEFT) {
		return;
	}
	PackedStringArray sources = GLOBAL_GET(SETTING_POT_FILES);
	const int index = item->get_metadata(0);
	ERR_FAIL_INDEX(index, sources.size());
	sources.remove_at(index);
	_commit_setting(SETTING_POT_FILES, sources, TTR("Remove file from template generation"));
}

void LocalizationSettingsEditor::_pot_option_toggled(bool p_pressed, const String &p_setting) {
	ProjectSettings::get_singleton()->set_setting(p_setting, p_pressed);
	emit_signal(SNAME("localization_changed"));
}

void LocalizationSettingsEditor::_pot_generate(const String &p_path) {
	EditorSettings::get_singleton()->set_project_metadata("pot_generator", "last_pot_path", p_path);
	TranslationTemplateGenerator::get_singleton()->generate(p_path);
}

// The command palette entry of Godot's tab: generate again at the last path, or ask for one.
void LocalizationSettingsEditor::_pot_generate_command() {
	const String current_path = pot_generate_dialog->get_current_path();
	if (!current_path.is_empty() && current_path.get_file().is_valid_filename()) {
		_pot_generate(current_path);
		EditorToaster::get_singleton()->popup_str(TTR("Template generated."));
	} else {
		ProjectSettingsEditor::get_singleton()->popup_project_settings();
		pot_generate_dialog->popup_file_dialog();
	}
}

void LocalizationSettingsEditor::connect_filesystem_dock_signals(FileSystemDock *p_fs_dock) {
	p_fs_dock->connect("files_moved", callable_mp(this, &LocalizationSettingsEditor::_filesystem_files_moved));
	p_fs_dock->connect("file_removed", callable_mp(this, &LocalizationSettingsEditor::_filesystem_file_removed));
}

void LocalizationSettingsEditor::_filesystem_files_moved(const String &p_old_file, const String &p_new_file) {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	bool changed = false;
	for (const char *setting : { SETTING_POT_FILES, SETTING_TRANSLATIONS }) {
		const PackedStringArray paths = GLOBAL_GET(setting);
		if (paths.has(p_old_file)) {
			settings->set_setting(setting, replace_path(paths, p_old_file, p_new_file));
			changed = true;
		}
	}
	const Dictionary remaps = get_legacy_remaps();
	const Dictionary moved = replace_remap_path(remaps, p_old_file, p_new_file);
	if (moved != remaps) {
		settings->set_setting(SETTING_TRANSLATION_REMAPS, moved);
		if (selected_remap == p_old_file) {
			selected_remap = p_new_file;
		}
		changed = true;
	}
	if (changed) {
		update_localization();
		emit_signal(SNAME("localization_changed"));
	}
}

void LocalizationSettingsEditor::_filesystem_file_removed(const String &p_file) {
	// Like Godot's tab: removed files leave the template and translation lists; remaps keep them (marked removed).
	ProjectSettings *settings = ProjectSettings::get_singleton();
	bool changed = false;
	for (const char *setting : { SETTING_POT_FILES, SETTING_TRANSLATIONS }) {
		PackedStringArray paths = GLOBAL_GET(setting);
		if (paths.has(p_file)) {
			paths.erase(p_file);
			settings->set_setting(setting, paths);
			changed = true;
		}
	}
	if (changed || get_legacy_remaps().has(p_file)) {
		update_localization();
		emit_signal(SNAME("localization_changed"));
	}
}

void LocalizationSettingsEditor::_insertion_edited(const String &p_property) {
	emit_signal(SNAME("localization_changed"));
}

/////////////////////////////////////////////////////////////////////////////
// Drag reordering of the translations and POT files.

String LocalizationSettingsEditor::_get_list_setting(const Tree *p_tree, const LocalizationSettingsEditor *p_editor) {
	if (p_tree == p_editor->translations_tree) {
		return SETTING_TRANSLATIONS;
	}
	if (p_tree == p_editor->pot_files_tree) {
		return SETTING_POT_FILES;
	}
	return String();
}

Variant LocalizationSettingsEditor::get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	Tree *tree = Object::cast_to<Tree>(p_from);
	ERR_FAIL_NULL_V(tree, Variant());
	TreeItem *selected = tree->get_next_selected(nullptr);
	if (_get_list_setting(tree, this).is_empty() || tree->get_button_id_at_position(p_point) != -1 || selected == nullptr) {
		return Variant();
	}
	tree->set_drop_mode_flags(Tree::DROP_MODE_INBETWEEN);

	Label *preview = memnew(Label(selected->get_text(0)));
	set_drag_preview(preview);

	Dictionary drag_data;
	drag_data["type"] = "localization_settings_" + _get_list_setting(tree, this);
	drag_data["index"] = selected->get_metadata(0);
	return drag_data;
}

bool LocalizationSettingsEditor::can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	const Tree *tree = Object::cast_to<Tree>(p_from);
	ERR_FAIL_NULL_V(tree, false);
	const Dictionary drop_data = p_data;
	return String(drop_data.get("type", "")) == "localization_settings_" + _get_list_setting(tree, this);
}

void LocalizationSettingsEditor::drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	Tree *tree = Object::cast_to<Tree>(p_from);
	if (tree == nullptr || !can_drop_data_fw(p_point, p_data, p_from)) {
		return;
	}
	TreeItem *item = tree->get_item_at_position(p_point);
	if (item == nullptr) {
		return;
	}
	const String setting = _get_list_setting(tree, this);
	const PackedStringArray paths = GLOBAL_GET(setting);
	const Dictionary drop_data = p_data;
	const PackedStringArray dropped = drop_path(paths, drop_data["index"], item->get_metadata(0), tree->get_drop_section_at_position(p_point));
	if (dropped != paths) {
		_commit_setting(setting, dropped, TTR("Rearrange Localization Items"));
	}
}

/////////////////////////////////////////////////////////////////////////////
// Display.

Tree *LocalizationSettingsEditor::_create_tree(const String &p_accessibility_name, int p_columns) {
	Tree *tree = memnew(Tree);
	tree->set_accessibility_name(p_accessibility_name);
	tree->set_hide_root(true);
	tree->set_columns(p_columns);
	tree->set_column_titles_visible(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_custom_minimum_size(Size2(0, 120 * EDSCALE));
	for (int i = 0; i < p_columns; i++) {
		tree->set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_LEFT);
		tree->set_column_expand(i, true);
		tree->set_column_clip_content(i, true);
	}
	return tree;
}

FoldableContainer *LocalizationSettingsEditor::_add_section(const String &p_title, const String &p_hint, Control *p_content, Label **r_hint) {
	FoldableContainer *section = memnew(FoldableContainer);
	section->set_title(p_title);
	content->add_child(section);

	VBoxContainer *vbox = memnew(VBoxContainer);
	section->add_child(vbox);
	Label *hint = memnew(Label(p_hint));
	hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint->set_theme_type_variation("HeaderSmall");
	vbox->add_child(hint);
	if (r_hint) {
		*r_hint = hint;
	}
	if (p_content) {
		vbox->add_child(p_content);
	}
	return section;
}

HBoxContainer *LocalizationSettingsEditor::_add_list_bar(VBoxContainer *p_parent, const String &p_label) {
	HBoxContainer *bar = memnew(HBoxContainer);
	p_parent->add_child(bar);
	Label *label = memnew(Label(p_label));
	label->set_theme_type_variation("HeaderSmall");
	bar->add_child(label);
	bar->add_spacer();
	return bar;
}

void LocalizationSettingsEditor::_update_catalogs() {
	if (catalogs_section->is_folded()) {
		return; // Built when unfolded: it reads the catalog files.
	}
	catalogs_tree->clear();
	TreeItem *root = catalogs_tree->create_item();
	const Color warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	const PackedStringArray paths = get_catalog_paths();
	HashMap<String, CatalogEntry> cache;
	for (const String &path : paths) {
		// A file is read again only when it changed since the last time.
		const uint64_t modified_time = FileAccess::exists(path) ? FileAccess::get_modified_time(path) : 0;
		const CatalogEntry *cached = catalog_cache.getptr(path);
		const CatalogEntry entry = (cached && cached->modified_time == modified_time) ? *cached : load_catalog_entry(path);
		cache[path] = entry;

		TreeItem *item = catalogs_tree->create_item(root);
		item->set_text(0, entry.path);
		item->set_tooltip_text(0, entry.path);
		if (entry.type.is_empty()) {
			item->set_icon(0, get_editor_theme_icon(SNAME("File")));
			item->set_text(1, TTR("Not a localization catalog"));
			item->set_custom_color(1, warning_color);
			continue;
		}
		item->set_icon(0, EditorNode::get_singleton()->get_class_icon(entry.type, "Translation"));
		item->set_text(1, entry.type);
		item->set_text(2, entry.channel == StringName() ? TTR("(main)") : String(entry.channel));
		item->set_text(3, String(", ").join(entry.locales));
		item->set_tooltip_text(3, String(", ").join(entry.locales));
		item->set_text(4, itos(entry.key_count));
	}
	catalog_cache = cache;
	if (paths.is_empty()) {
		TreeItem *empty = catalogs_tree->create_item(root);
		empty->set_text(0, TTR("No catalogs yet."));
		empty->set_tooltip_text(0, TTR("Add a Files Manifest to \"Catalog Manifests\" in General > Internationalization > Localization."));
		empty->set_custom_color(0, get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
	}
}

void LocalizationSettingsEditor::_catalogs_folding_changed(bool p_folded) {
	if (!p_folded) {
		_update_catalogs();
	}
}

void LocalizationSettingsEditor::_update_remaps() {
	updating = true;
	remaps_tree->clear();
	remap_options_tree->clear();
	TreeItem *root = remaps_tree->create_item();
	TreeItem *options_root = remap_options_tree->create_item();
	const Dictionary remaps = get_legacy_remaps();
	if (!remaps.has(selected_remap)) {
		selected_remap = String();
	}
	remap_option_add_button->set_disabled(selected_remap.is_empty());

	Vector<String> keys;
	for (const KeyValue<Variant, Variant> &kv : remaps) {
		keys.push_back(kv.key);
	}
	keys.sort();
	for (const String &key : keys) {
		TreeItem *item = remaps_tree->create_item(root);
		item->set_text(0, key.replace_first("res://", ""));
		item->set_tooltip_text(0, key);
		item->set_metadata(0, key);
		item->add_button(0, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove"));
		if (!FileAccess::exists(key)) {
			item->set_text(0, item->get_text(0) + vformat(" (%s)", TTR("Removed")));
			item->set_tooltip_text(0, vformat(TTR("%s cannot be found."), key));
		}
		if (key != selected_remap) {
			continue;
		}
		item->select(0);
		const PackedStringArray remapped = remaps[key];
		for (int i = 0; i < remapped.size(); i++) {
			const int colon = remapped[i].rfind_char(':');
			const String path = colon > 0 ? remapped[i].substr(0, colon) : remapped[i];
			const String locale = colon > 0 ? remapped[i].substr(colon + 1) : String();
			TreeItem *option = remap_options_tree->create_item(options_root);
			option->set_text(0, path.replace_first("res://", ""));
			option->set_tooltip_text(0, path);
			option->set_metadata(0, i);
			option->add_button(0, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove"));
			option->set_cell_mode(1, TreeItem::CELL_MODE_CUSTOM);
			option->set_text(1, TranslationServer::get_singleton()->get_locale_name(locale));
			option->set_editable(1, true);
			option->set_tooltip_text(1, locale);
			if (!FileAccess::exists(path)) {
				option->set_text(0, option->get_text(0) + vformat(" (%s)", TTR("Removed")));
				option->set_tooltip_text(0, vformat(TTR("%s cannot be found."), path));
			}
		}
	}

	remaps_label->set_text(remaps.is_empty() ? TTR("No remaps. Resource variants per locale belong in a ResourceLocalizationCatalog in the catalogs above.") : TTR("Deprecated: these remaps still work, but new resource variants per locale belong in a ResourceLocalizationCatalog."));
	if (remaps.is_empty()) {
		remaps_label->remove_theme_color_override(SceneStringName(font_color));
	} else {
		remaps_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
	}
	updating = false;
}

void LocalizationSettingsEditor::_update_translations() {
	translations_tree->clear();
	TreeItem *root = translations_tree->create_item();
	const PackedStringArray translations = get_legacy_translations();
	for (int i = 0; i < translations.size(); i++) {
		TreeItem *item = translations_tree->create_item(root);
		item->set_text(0, translations[i].replace_first("res://", ""));
		item->set_tooltip_text(0, translations[i]);
		item->set_metadata(0, i);
		item->set_icon(0, get_editor_theme_icon(SNAME("Translation")));
		item->set_text(1, translations[i].get_extension().to_lower() == "po" ? TTR("Gettext (.po)") : TTR("Translation"));
		item->add_button(1, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove"));
	}
	translations_section->set_title(vformat(TTR("Legacy Translations (%d)"), translations.size()));
}

void LocalizationSettingsEditor::_update_pot() {
	pot_files_tree->clear();
	TreeItem *root = pot_files_tree->create_item();
	const PackedStringArray sources = GLOBAL_GET(SETTING_POT_FILES);
	for (int i = 0; i < sources.size(); i++) {
		TreeItem *item = pot_files_tree->create_item(root);
		item->set_metadata(0, i);
		item->set_text(0, sources[i].replace_first("res://", ""));
		item->set_tooltip_text(0, sources[i]);
		item->set_icon(0, get_editor_theme_icon(SNAME("File")));
		item->add_button(0, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove"));
	}
	pot_add_builtin->set_pressed_no_signal(GLOBAL_GET(SETTING_POT_ADD_BUILTIN));
	pot_add_title->set_pressed_no_signal(GLOBAL_GET(SETTING_POT_ADD_TITLE));
}

void LocalizationSettingsEditor::update_localization() {
	if (!is_visible_in_tree()) {
		return;
	}
	_update_catalogs();
	_update_remaps();
	_update_translations();
	_update_pot();
	insertions_inspector->edit(nullptr);
	insertions_inspector->edit(insertions);
}

void LocalizationSettingsEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_update_file_filters();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED:
		case NOTIFICATION_THEME_CHANGED: {
			if (is_visible_in_tree()) {
				update_localization();
			}
		} break;
		case NOTIFICATION_DRAG_END: {
			translations_tree->set_drop_mode_flags(Tree::DROP_MODE_DISABLED);
			pot_files_tree->set_drop_mode_flags(Tree::DROP_MODE_DISABLED);
		} break;
	}
}

void LocalizationSettingsEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update_localization"), &LocalizationSettingsEditor::update_localization);

	ADD_SIGNAL(MethodInfo("localization_changed"));
}

LocalizationSettingsEditor::LocalizationSettingsEditor() {
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	add_child(scroll);
	content = memnew(VBoxContainer);
	content->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(content);

	// Catalogs (read-only).
	catalogs_tree = _create_tree(TTRC("Catalogs"), 5);
	catalogs_tree->set_custom_minimum_size(Size2(0, 180 * EDSCALE));
	catalogs_tree->set_column_title(0, TTRC("Catalog"));
	catalogs_tree->set_column_expand_ratio(0, 3);
	catalogs_tree->set_column_title(1, TTRC("Type"));
	catalogs_tree->set_column_title(2, TTRC("Channel"));
	catalogs_tree->set_column_title(3, TTRC("Locales"));
	catalogs_tree->set_column_expand_ratio(3, 2);
	catalogs_tree->set_column_title(4, TTRC("Keys"));
	catalogs_tree->set_column_expand(4, false);
	catalogs_tree->set_column_custom_minimum_width(4, 60 * EDSCALE);
	catalogs_section = _add_section(TTRC("Catalogs"), TTRC("Text and resource catalogs of the project with their locales and channels, from \"Catalog Manifests\" in the General tab (read-only). Edit a catalog in the Tables dock."), catalogs_tree);
	catalogs_section->connect("folding_changed", callable_mp(this, &LocalizationSettingsEditor::_catalogs_folding_changed));

	// Resource remaps (Godot's, deprecated, editable as before).
	VBoxContainer *remaps_box = memnew(VBoxContainer);
	HBoxContainer *remaps_bar = _add_list_bar(remaps_box, TTRC("Resources:"));
	Button *remap_add = memnew(Button(TTRC("Add...")));
	remaps_bar->add_child(remap_add);
	remaps_tree = _create_tree(TTRC("Resources"), 1);
	remaps_tree->set_column_titles_visible(false);
	remaps_tree->connect("cell_selected", callable_mp(this, &LocalizationSettingsEditor::_remap_selected));
	remaps_tree->connect("button_clicked", callable_mp(this, &LocalizationSettingsEditor::_remap_removed));
	remaps_box->add_child(remaps_tree);
	HBoxContainer *options_bar = _add_list_bar(remaps_box, TTRC("Remaps by Locale:"));
	remap_option_add_button = memnew(Button(TTRC("Add...")));
	options_bar->add_child(remap_option_add_button);
	remap_options_tree = _create_tree(TTRC("Remaps by Locale"), 2);
	remap_options_tree->set_column_title(0, TTRC("Path"));
	remap_options_tree->set_column_title(1, TTRC("Locale"));
	remap_options_tree->set_column_expand(1, false);
	remap_options_tree->set_column_clip_content(1, false);
	remap_options_tree->set_column_custom_minimum_width(1, 250 * EDSCALE);
	remap_options_tree->connect("button_clicked", callable_mp(this, &LocalizationSettingsEditor::_remap_option_removed));
	remap_options_tree->connect("custom_popup_edited", callable_mp(this, &LocalizationSettingsEditor::_remap_locale_popup));
	remaps_box->add_child(remap_options_tree);
	remaps_section = _add_section(TTRC("Resource Remaps (Deprecated)"), String(), remaps_box, &remaps_label);

	remap_resource_dialog = memnew(EditorFileDialog);
	remap_resource_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	remap_resource_dialog->connect("files_selected", callable_mp(this, &LocalizationSettingsEditor::_remap_resources_add));
	add_child(remap_resource_dialog);
	remap_add->connect(SceneStringName(pressed), callable_mp(static_cast<FileDialog *>(remap_resource_dialog), &FileDialog::popup_file_dialog));
	remap_option_dialog = memnew(EditorFileDialog);
	remap_option_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	remap_option_dialog->connect("files_selected", callable_mp(this, &LocalizationSettingsEditor::_remap_options_add));
	add_child(remap_option_dialog);
	remap_option_add_button->connect(SceneStringName(pressed), callable_mp(static_cast<FileDialog *>(remap_option_dialog), &FileDialog::popup_file_dialog));
	locale_dialog = memnew(EditorLocaleDialog);
	locale_dialog->connect("locale_selected", callable_mp(this, &LocalizationSettingsEditor::_remap_locale_selected));
	add_child(locale_dialog);

	// POT generation (Godot's, unchanged in behavior); catalogs have their own "Save POT".
	VBoxContainer *pot_box = memnew(VBoxContainer);
	HBoxContainer *pot_bar = _add_list_bar(pot_box, TTRC("Files with translation strings:"));
	Button *pot_add = memnew(Button(TTRC("Add...")));
	pot_add->connect(SceneStringName(pressed), callable_mp(this, &LocalizationSettingsEditor::_pot_files_open));
	pot_bar->add_child(pot_add);
	Button *pot_quick_add = memnew(Button(TTRC("Quick Add...")));
	pot_quick_add->connect(SceneStringName(pressed), callable_mp(this, &LocalizationSettingsEditor::_pot_quick_open));
	pot_bar->add_child(pot_quick_add);
	Button *pot_generate = memnew(Button(TTRC("Generate")));
	pot_bar->add_child(pot_generate);

	pot_files_tree = _create_tree(TTRC("Files with translation strings"), 1);
	pot_files_tree->set_column_titles_visible(false);
	pot_files_tree->connect("button_clicked", callable_mp(this, &LocalizationSettingsEditor::_pot_file_removed));
	SET_DRAG_FORWARDING_GCD(pot_files_tree, LocalizationSettingsEditor);
	pot_box->add_child(pot_files_tree);

	HBoxContainer *pot_options = memnew(HBoxContainer);
	pot_box->add_child(pot_options);
	pot_add_builtin = memnew(CheckBox(TTRC("Add Built-in Strings")));
	pot_add_builtin->set_tooltip_text(TTRC("Add strings from built-in components such as certain Control nodes."));
	pot_add_builtin->connect(SceneStringName(toggled), callable_mp(this, &LocalizationSettingsEditor::_pot_option_toggled).bind(SETTING_POT_ADD_BUILTIN));
	pot_options->add_child(pot_add_builtin);
	pot_add_title = memnew(CheckBox(TTRC("Add Project Title")));
	pot_add_title->connect(SceneStringName(toggled), callable_mp(this, &LocalizationSettingsEditor::_pot_option_toggled).bind(SETTING_POT_ADD_TITLE));
	pot_options->add_child(pot_add_title);

	_add_section(TTRC("POT Generation"), TTRC("A POT template of the strings in scenes, scripts and resources, as in Godot; drag to reorder. The POT of a text catalog is saved with \"Save POT...\" in the context menu of its entry in the Tables dock."), pot_box);

	pot_files_dialog = memnew(EditorFileDialog);
	pot_files_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	pot_files_dialog->set_title(TTRC("Add Files with Translation Strings"));
	pot_files_dialog->connect("files_selected", callable_mp(this, &LocalizationSettingsEditor::_pot_files_add));
	add_child(pot_files_dialog);

	pot_quick_open_dialog = memnew(EditorQuickOpenDialog);
	add_child(pot_quick_open_dialog);

	pot_generate_dialog = memnew(EditorFileDialog);
	pot_generate_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	pot_generate_dialog->set_title(TTRC("Generate POT"));
	pot_generate_dialog->add_filter("*.pot");
	pot_generate_dialog->add_filter("*.csv");
	pot_generate_dialog->set_current_path(EditorSettings::get_singleton()->get_project_metadata("pot_generator", "last_pot_path", String()));
	pot_generate_dialog->connect("file_selected", callable_mp(this, &LocalizationSettingsEditor::_pot_generate));
	add_child(pot_generate_dialog);
	pot_generate->connect(SceneStringName(pressed), callable_mp(static_cast<FileDialog *>(pot_generate_dialog), &FileDialog::popup_file_dialog));
	EditorCommandPalette::get_singleton()->add_command(TTRC("Generate Translation Template"), "editor/template_generator/generate", callable_mp(this, &LocalizationSettingsEditor::_pot_generate_command));

	// Insertions.
	insertions = memnew(LocalizationSettingsSection);
	insertions->set_section(SETTING_INSERTIONS);
	insertions_inspector = memnew(EditorInspector);
	insertions_inspector->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	insertions_inspector->set_use_doc_hints(true);
	insertions_inspector->set_object_class("ProjectSettings");
	insertions_inspector->set_property_prefix(String(SETTING_INSERTIONS) + "/");
	insertions_inspector->connect("property_edited", callable_mp(this, &LocalizationSettingsEditor::_insertion_edited));
	_add_section(TTRC("Insertions"), TTRC("Default values and checks of the {name} insertions in texts (TextInsertionServer)."), insertions_inspector);

	// Legacy translations (Godot's, still loaded, editable as before).
	VBoxContainer *translations_box = memnew(VBoxContainer);
	HBoxContainer *translations_bar = _add_list_bar(translations_box, TTRC("Translations:"));
	Button *translation_add = memnew(Button(TTRC("Add...")));
	translations_bar->add_child(translation_add);
	translations_tree = _create_tree(TTRC("Legacy Translations"), 2);
	translations_tree->set_column_title(0, TTRC("Path"));
	translations_tree->set_column_expand_ratio(0, 3);
	translations_tree->set_column_title(1, TTRC("Format"));
	translations_tree->connect("button_clicked", callable_mp(this, &LocalizationSettingsEditor::_translation_removed));
	SET_DRAG_FORWARDING_GCD(translations_tree, LocalizationSettingsEditor);
	translations_box->add_child(translations_tree);
	translations_section = _add_section(TTRC("Legacy Translations"), TTRC("Godot's .po and .translation files of \"internationalization/locale/translations\". They are still loaded; drag to reorder. Move their texts into a text catalog."), translations_box);
	translations_section->set_folded(true);

	translations_dialog = memnew(EditorFileDialog);
	translations_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	translations_dialog->connect("files_selected", callable_mp(this, &LocalizationSettingsEditor::_translations_add));
	add_child(translations_dialog);
	translation_add->connect(SceneStringName(pressed), callable_mp(static_cast<FileDialog *>(translations_dialog), &FileDialog::popup_file_dialog));
}

LocalizationSettingsEditor::~LocalizationSettingsEditor() {
	memdelete(insertions);
}
