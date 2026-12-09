/**************************************************************************/
/*  pck_package_editor_plugin.h                                           */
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

#include "core/io/pck_package.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/dialogs.h"

class Button;
class EditorFileDialog;
struct EditorProgress;
class Label;
class LineEdit;
class PCKPackageDock;

// Asks for the pack file and the key and builds a pack description with `PCKPackageServer`.
// Shared by the Inspector and the PCK Package dock.
class PCKPackageBuildDialog : public ConfirmationDialog {
	GDCLASS(PCKPackageBuildDialog, ConfirmationDialog);

	Ref<PCKPackage> package;
	EditorFileDialog *file_dialog = nullptr;
	LineEdit *path_edit = nullptr;
	LineEdit *key_edit = nullptr;
	Label *status_label = nullptr;
	EditorProgress *progress = nullptr;

	void _popup_browse();
	void _path_selected(const String &p_path);
	void _use_preset_key();
	void _build_progress(const String &p_path, int p_done, int p_total);
	void _build();

public:
	void popup_for(const Ref<PCKPackage> &p_package);

	PCKPackageBuildDialog();
};

// Edits of a pack description, as pure functions on its storage properties: `files` (an array of dictionaries
// with `destination_path` and one of `source`, `data` or `from_pack`, plus `encrypt`) and `removals` (destination paths).
// The PCK Package dock applies the results with undo/redo; without editor state, they are unit-tested.
class PCKPackageEditorHelper {
public:
	// Turns a source path into a destination path inside the pack: `\` becomes `/`, the path is simplified,
	// `p_root` (or `res://`) and leading slashes are removed. Returns an empty string for an invalid destination
	// (empty, a folder, or with `..`).
	static String to_destination_path(const String &p_source, const String &p_root = "res://");
	// False for files that must not be packed as sources: `.import` and `.uid` sidecars, hidden files and
	// folders, and everything below `.godot/`.
	static bool is_packable(const String &p_target);
	// All files below `p_dir`, recursively and sorted; hidden files and folders are skipped.
	static PackedStringArray collect_files(const String &p_dir);

	static int find_file(const Array &p_files, const String &p_target);
	// Adds files and folders (recursively) as `source` entries; the target is the path relative to `p_root`.
	// An existing target is replaced in place. Non-packable files are skipped. `r_added` counts the added files.
	// `p_prefix` (a folder of the pack with a trailing slash, or empty) is put in front of the destination paths.
	static Array add_sources(const Array &p_files, const PackedStringArray &p_sources, const String &p_root, bool p_encrypt, int *r_added = nullptr, const String &p_prefix = String());
	static Array remove_files(const Array &p_files, const PackedStringArray &p_targets);
	// Fails with ERR_INVALID_PARAMETER (invalid target), ERR_DOES_NOT_EXIST or ERR_ALREADY_EXISTS; the array is then unchanged.
	static Array rename_file(const Array &p_files, const String &p_from, const String &p_to, Error *r_error = nullptr);
	static Array set_encrypt(const Array &p_files, const String &p_target, bool p_encrypt);
	// Makes the file at `p_destination` a `source` entry of `p_source`.
	static Array set_source(const Array &p_files, const String &p_destination, const String &p_source);
	// Moves the files below the folder `p_from` below `p_to` (both with a trailing slash, relative to the pack root).
	// Fails with ERR_INVALID_PARAMETER (a folder into itself) or ERR_ALREADY_EXISTS (a moved file would replace another); the array is then unchanged.
	static Array move_folder(const Array &p_files, const String &p_from, const String &p_to, Error *r_error = nullptr);
	// Replaces moved `source` paths: `p_moves` maps old to new paths. `r_moved` counts the changed entries.
	static Array move_sources(const Array &p_files, const Dictionary &p_moves, int *r_moved = nullptr);
	static PackedStringArray add_removals(const PackedStringArray &p_removals, const PackedStringArray &p_paths);
	static PackedStringArray remove_removals(const PackedStringArray &p_removals, const PackedStringArray &p_targets);
};

// The summary of a `PCKPackage` in the Inspector: read-only. The files are edited in the PCK Package dock
// (`PCKPackageDock`). The actions of a description are "Build Pack...", of a package opened from a `.pck`
// "Create Description...".
class PCKPackageEditor : public VBoxContainer {
	GDCLASS(PCKPackageEditor, VBoxContainer);

	enum FileAction {
		FILE_ACTION_CREATE_DESCRIPTION,
	};

	Ref<PCKPackage> package;
	bool read_only = false;
	bool update_queued = false;

	Label *summary_label = nullptr;
	Button *build_button = nullptr;
	Button *create_description_button = nullptr;

	EditorFileDialog *file_dialog = nullptr;
	FileAction file_action = FILE_ACTION_CREATE_DESCRIPTION;

	PCKPackageBuildDialog *build_dialog = nullptr;

	void _queue_update();
	void _update_summary();

	void _popup_file_dialog(int p_action);
	void _file_selected(const String &p_path);

	void _create_description(const String &p_path);

protected:
	void _notification(int p_what);

public:
	PCKPackageEditor(const Ref<PCKPackage> &p_package);
};

// Puts the `PCKPackageEditor` at the top of the Inspector of a `PCKPackage`. For a package opened from a `.pck`,
// the editable properties are hidden, so that saving can't rebuild the pack by accident.
class EditorInspectorPluginPCKPackage : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginPCKPackage, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

// Shows the PCK Package dock for a PCKPackage and adds the Inspector summary.
class PCKPackageEditorPlugin : public EditorPlugin {
	GDCLASS(PCKPackageEditorPlugin, EditorPlugin);

	PCKPackageDock *dock = nullptr;

public:
	virtual String get_plugin_name() const override { return "PCKPackage"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	// The dock stays open while other objects are inspected; it closes with its close button.
	virtual bool can_auto_hide() const override { return false; }
	virtual void make_visible(bool p_visible) override;

	PCKPackageEditorPlugin();
};
