/**************************************************************************/
/*  preloads_settings_editor.h                                            */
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

#include "scene/gui/box_container.h"

class Button;
class EditorFileDialog;
class FileSystemDock;
class FoldableContainer;
class Label;
class Tree;
class TreeItem;

// Truely (#757): the "Preloads" tab of the Project Settings, next to "Globals". It edits the two lists that load
// resources at game start, like the Autoload tab edits `autoload/*`: the `Preloads` files of
// `filesystem/resources/preloads` (loaded by ResourceDatabase before the autoloads) and the named manifests of
// `filesystem/manifests/autoload` (registered in FilesManifestServer). A read-only preview shows what they load.
class PreloadsSettingsEditor : public VBoxContainer {
	GDCLASS(PreloadsSettingsEditor, VBoxContainer);

public:
	static constexpr const char *SETTING_PRELOADS = "filesystem/resources/preloads";
	static constexpr const char *SETTING_MANIFESTS = "filesystem/manifests/autoload";
	// Entries of a manifest shown in the preview before "and N more".
	static constexpr int PREVIEW_FILE_LIMIT = 100;

	// The data model of the tab; the lists are values of the two project settings.
	// `p_paths` with the entry at `p_index` moved by `p_offset`; unchanged if the move leaves the list.
	static PackedStringArray move_path(const PackedStringArray &p_paths, int p_index, int p_offset);
	// `p_manifests` (name -> manifest path, in order) with the entry `p_name` moved by `p_offset`.
	static Dictionary move_manifest(const Dictionary &p_manifests, const String &p_name, int p_offset);
	// `p_manifests` with the entry `p_old_name` renamed to `p_new_name` at the same position.
	static Dictionary rename_manifest(const Dictionary &p_manifests, const String &p_old_name, const String &p_new_name);
	// Why `p_name` cannot name a manifest in `p_manifests` (empty or taken), or an empty string if it can.
	static String get_manifest_name_error(const Dictionary &p_manifests, const String &p_name);
	// The file name of `p_path` without extension, with a number added until no entry of `p_manifests` has it.
	static String get_unique_manifest_name(const Dictionary &p_manifests, const String &p_path);
	// `p_manifests` with every manifest path `p_old_path` replaced by `p_new_path` (a file moved in the FileSystem dock).
	static Dictionary replace_manifest_path(const Dictionary &p_manifests, const String &p_old_path, const String &p_new_path);
	// `p_manifests` without the entries whose manifest path is `p_path` (a file removed in the FileSystem dock).
	static Dictionary remove_manifest_path(const Dictionary &p_manifests, const String &p_path);
	// Hides both base settings from the General tab, like Godot hides `autoload/`: this tab is their place. Feature
	// overrides (`.web`) stay there. Once per run.
	static void hide_settings_from_general();

private:
	enum TreeButton {
		BUTTON_MOVE_UP,
		BUTTON_MOVE_DOWN,
		BUTTON_REMOVE,
	};
	enum FileDialogTarget {
		DIALOG_PRELOADS,
		DIALOG_MANIFEST,
	};

	Tree *preloads_tree = nullptr;
	Tree *manifests_tree = nullptr;
	Tree *preview_tree = nullptr;
	FoldableContainer *preview_section = nullptr;
	bool preview_built = false;
	uint32_t preview_signature = 0; // Lists and modified times of the listed files when the preview was built.
	EditorFileDialog *file_dialog = nullptr;
	FileDialogTarget dialog_target = DIALOG_PRELOADS;
	bool updating = false;

	static PackedStringArray _get_preloads();
	static Dictionary _get_manifests();

	void _commit_preloads(const PackedStringArray &p_paths, const String &p_action);
	void _commit_manifests(const Dictionary &p_manifests, const String &p_action);
	void _popup_file_dialog(int p_target);
	void _file_selected(const String &p_path);
	void _preloads_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _manifests_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _manifest_edited();
	void _item_activated(Tree *p_tree, int p_column);
	void _preview_folding_changed(bool p_folded);
	void _filesystem_files_moved(const String &p_old_file, const String &p_new_file);
	void _filesystem_file_removed(const String &p_file);

	static Tree *_create_tree(const String &p_accessibility_name);
	FoldableContainer *_add_section(const String &p_title, const String &p_hint, Control *p_content);
	void _add_row_buttons(TreeItem *p_item, int p_column, int p_index, int p_count);
	void _add_manifest_files(TreeItem *p_parent, const Variant &p_manifest);
	void _update_preview();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads both project settings again; called when the dialog opens and after undo/redo.
	void update_preloads();
	// File moves and removals in the FileSystem dock update both lists (like the Localization tab).
	void connect_filesystem_dock_signals(FileSystemDock *p_fs_dock);

	PreloadsSettingsEditor();
};
