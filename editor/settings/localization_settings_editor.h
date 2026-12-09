/**************************************************************************/
/*  localization_settings_editor.h                                        */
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

#include "core/templates/hash_map.h"
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class EditorFileDialog;
class EditorInspector;
class EditorLocaleDialog;
class EditorQuickOpenDialog;
class FileSystemDock;
class FoldableContainer;
class Label;
class LocalizationSettingsSection;
class Tree;

// Truely (#756): the "Localization" tab of the Project Settings. It takes the place of Godot's tab
// (LocalizationEditor stays unchanged, it is only no longer added) and keeps every feature of it. Sections:
// - Catalogs: the text and resource catalogs of `internationalization/localization/catalog_manifests` (read-only,
//   built while unfolded, each file loaded again only when it changed).
// - Resource Remaps: Godot's `translation_remaps`, editable as before, marked deprecated (ResourceLocalizationCatalog).
// - POT Generation: Godot's `translations_pot_files` (add, remove, drag), options and "Generate"; plus a pointer to
//   "Save POT" of the Data Tables dock for catalogs.
// - Insertions: the `internationalization/text_insertion/*` values, edited like in the General tab.
// - Legacy Translations: Godot's `.po`/`.translation` files (add, remove, drag), still loaded, collapsed.
class LocalizationSettingsEditor : public VBoxContainer {
	GDCLASS(LocalizationSettingsEditor, VBoxContainer);

public:
	static constexpr const char *SETTING_TRANSLATIONS = "internationalization/locale/translations";
	static constexpr const char *SETTING_TRANSLATION_REMAPS = "internationalization/locale/translation_remaps";
	static constexpr const char *SETTING_INSERTIONS = "internationalization/text_insertion";
	static constexpr const char *SETTING_POT_FILES = "internationalization/locale/translations_pot_files";
	static constexpr const char *SETTING_POT_ADD_BUILTIN = "internationalization/locale/translation_add_builtin_strings_to_pot";
	static constexpr const char *SETTING_POT_ADD_TITLE = "internationalization/locale/translation_add_project_title_to_translation_template";

	// One row of the Catalogs section.
	struct CatalogEntry {
		String path;
		String type; // Class of the catalog; empty if the file is no LocalizationCatalog.
		StringName channel;
		PackedStringArray locales;
		int key_count = 0;
		uint64_t modified_time = 0; // Of the file when it was read; a changed time reads it again.
	};

	// The data model of the tab, read from the project settings.
	// The catalog files of the catalog manifests, in load order (a folder scan, nothing is loaded).
	static PackedStringArray get_catalog_paths();
	// Loads one catalog file for its type, locales and channel.
	static CatalogEntry load_catalog_entry(const String &p_path);
	// All catalog files, each loaded.
	static Vector<CatalogEntry> get_catalog_entries();
	// Godot's translation files and remaps that are still read (shown as legacy and deprecated).
	static PackedStringArray get_legacy_translations();
	static Dictionary get_legacy_remaps();
	// File moves in the FileSystem dock, like Godot's LocalizationEditor: `p_paths` with `p_old_path` replaced at its
	// position, and `p_remaps` with keys and `path:locale` values of `p_old_path` moved to `p_new_path`.
	static PackedStringArray replace_path(const PackedStringArray &p_paths, const String &p_old_path, const String &p_new_path);
	static Dictionary replace_remap_path(const Dictionary &p_remaps, const String &p_old_path, const String &p_new_path);
	// Drag and drop in a list, like Godot's tab: the entry at `p_from` dropped on the row `p_target`, above it
	// (`p_section` <= 0) or below it (1). Unchanged if nothing moves.
	static PackedStringArray drop_path(const PackedStringArray &p_paths, int p_from, int p_target, int p_section);
	// Remap edits, like Godot's tab: new resources without remaps (existing keys are kept), new remaps of `p_key` with
	// the locale `en`, the locale of one remap, one remap removed.
	static Dictionary add_remap_resources(const Dictionary &p_remaps, const PackedStringArray &p_paths);
	static Dictionary add_remap_options(const Dictionary &p_remaps, const String &p_key, const PackedStringArray &p_paths);
	static Dictionary set_remap_locale(const Dictionary &p_remaps, const String &p_key, int p_index, const String &p_locale);
	static Dictionary remove_remap_option(const Dictionary &p_remaps, const String &p_key, int p_index);

private:
	Tree *catalogs_tree = nullptr;
	FoldableContainer *catalogs_section = nullptr;
	HashMap<String, CatalogEntry> catalog_cache;

	Tree *remaps_tree = nullptr;
	Tree *remap_options_tree = nullptr;
	Button *remap_option_add_button = nullptr;
	Label *remaps_label = nullptr;
	FoldableContainer *remaps_section = nullptr;
	EditorFileDialog *remap_resource_dialog = nullptr;
	EditorFileDialog *remap_option_dialog = nullptr;
	EditorLocaleDialog *locale_dialog = nullptr;
	String selected_remap;
	int edited_remap_option = -1;

	Tree *translations_tree = nullptr;
	FoldableContainer *translations_section = nullptr;
	EditorFileDialog *translations_dialog = nullptr;

	Tree *pot_files_tree = nullptr;
	CheckBox *pot_add_builtin = nullptr;
	CheckBox *pot_add_title = nullptr;
	EditorFileDialog *pot_files_dialog = nullptr;
	EditorQuickOpenDialog *pot_quick_open_dialog = nullptr;
	EditorFileDialog *pot_generate_dialog = nullptr;

	EditorInspector *insertions_inspector = nullptr;
	LocalizationSettingsSection *insertions = nullptr;
	VBoxContainer *content = nullptr;
	bool updating = false;

	static Tree *_create_tree(const String &p_accessibility_name, int p_columns);
	FoldableContainer *_add_section(const String &p_title, const String &p_hint, Control *p_content, Label **r_hint = nullptr);
	HBoxContainer *_add_list_bar(VBoxContainer *p_parent, const String &p_label);
	void _commit_setting(const String &p_setting, const Variant &p_value, const String &p_action);
	void _update_file_filters();

	void _update_catalogs();
	void _catalogs_folding_changed(bool p_folded);

	void _update_remaps();
	void _remap_resources_add(const PackedStringArray &p_paths);
	void _remap_selected();
	void _remap_removed(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _remap_options_add(const PackedStringArray &p_paths);
	void _remap_option_removed(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _remap_locale_popup(bool p_arrow_clicked);
	void _remap_locale_selected(const String &p_locale);

	void _update_translations();
	void _translations_add(const PackedStringArray &p_paths);
	void _translation_removed(Object *p_item, int p_column, int p_id, MouseButton p_button);

	void _update_pot();
	void _pot_files_open();
	void _pot_files_add(const PackedStringArray &p_paths);
	void _pot_file_add_one(const String &p_path);
	void _pot_quick_open();
	void _pot_file_removed(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _pot_option_toggled(bool p_pressed, const String &p_setting);
	void _pot_generate(const String &p_path);
	void _pot_generate_command();

	void _filesystem_files_moved(const String &p_old_file, const String &p_new_file);
	void _filesystem_file_removed(const String &p_file);
	void _insertion_edited(const String &p_property);

	// Drag reordering of the translations and POT files (Godot's tab).
	static String _get_list_setting(const Tree *p_tree, const LocalizationSettingsEditor *p_editor);
	Variant get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads the project settings again; called when the dialog opens and when the tab is shown.
	void update_localization();
	// File moves and removals keep the legacy translations, remaps and POT files valid (like Godot's tab).
	void connect_filesystem_dock_signals(FileSystemDock *p_fs_dock);

	LocalizationSettingsEditor();
	~LocalizationSettingsEditor();
};
