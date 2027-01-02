/**************************************************************************/
/*  project_export.h                                                      */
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

#include "editor/export/editor_export_preset.h"
#include "scene/gui/dialogs.h"

class AndroidSDKManager;
class CheckButton;
class EditorFileDialog;
class EditorPropertyPath;
class ExportFileTree;
class ExportPresetTree;
class ExportProblemPanel;
class ExportSection;
class ExportSectionPage;
class MenuButton;
class OptionButton;
class PopupMenu;
class RichTextLabel;
class ScrollContainer;
class SpinBox;
class SplitContainer;
class Tree;
class TreeItem;

class ProjectExportDialog : public ConfirmationDialog {
	GDCLASS(ProjectExportDialog, ConfirmationDialog);

	SplitContainer *main_split = nullptr;
	VBoxContainer *settings_header = nullptr; // Name, path, problems and search. Scrolls with the page when there is little room.
	ScrollContainer *page_scroll = nullptr;
	VBoxContainer *page_vb = nullptr;
	ExportSectionPage *page = nullptr;
	ExportSection *resources_section = nullptr;
	ExportSection *patching_section = nullptr;
	ExportSection *features_section = nullptr;
	ExportSection *encryption_section = nullptr;
	ExportSection *scripts_section = nullptr;

	MenuButton *add_preset = nullptr;
	Button *duplicate_preset = nullptr;
	Button *delete_preset = nullptr;
	ExportPresetTree *presets = nullptr;
	ExportProblemPanel *problem_panel = nullptr;
	bool check_pending = false;
	Ref<EditorExportPreset> shown_preset; // The search was applied to this one.

	VBoxContainer *settings_vb = nullptr;
	LineEdit *name = nullptr;
	EditorPropertyPath *export_path = nullptr;
	CheckButton *runnable = nullptr;

	VBoxContainer *empty_view = nullptr;
	Button *first_preset_button = nullptr;
	PopupMenu *first_preset_menu = nullptr;

	bool updating = false;

	RichTextLabel *result_dialog_log = nullptr;
	AcceptDialog *result_dialog = nullptr;
	// Truely (#3234): what to do with the exported files.
	Button *run_exported_button = nullptr;
	Button *show_exported_button = nullptr;
	void _show_result_dialog(const Ref<EditorExportPlatform> &p_platform);
	void _result_dialog_action(const String &p_action);
	ConfirmationDialog *delete_confirm = nullptr;

	OptionButton *export_filter = nullptr;
	LineEdit *include_filters = nullptr;
	LineEdit *exclude_filters = nullptr;
	ExportFileTree *include_files = nullptr;
	Label *server_strip_message = nullptr;

	Button *export_button = nullptr;
	Button *export_all_button = nullptr;
	AcceptDialog *export_all_dialog = nullptr;

	Ref<EditorExportPreset> default_preset; // Every setting as in a new preset, for "Not Default".

	CheckButton *patch_delta_encoding = nullptr;
	SpinBox *patch_delta_zstd_level = nullptr;
	SpinBox *patch_delta_min_reduction = nullptr;
	LineEdit *patch_delta_include_filter = nullptr;
	LineEdit *patch_delta_exclude_filter = nullptr;
	Tree *patches = nullptr;
	int patch_index = -1;
	EditorFileDialog *patch_dialog = nullptr;
	ConfirmationDialog *patch_erase = nullptr;
	Button *patch_add_btn = nullptr;

	LineEdit *custom_features = nullptr;
	RichTextLabel *custom_feature_display = nullptr;

	HBoxContainer *script_key_hb = nullptr;
	LineEdit *script_key = nullptr;
	Button *show_script_key = nullptr;
	Label *script_key_error = nullptr;

	AndroidSDKManager *android_sdk_manager = nullptr; // Not in the editor for Android.

	String default_filename;

	bool exporting = false;

	void _runnable_pressed();
	void _name_changed(const String &p_string);
	void _name_editing_finished();
	void _export_path_changed(const StringName &p_property, const Variant &p_value, const String &p_field, bool p_changing);
	void _fill_platform_menu(PopupMenu *p_menu);
	void _first_preset_pressed();
	void _add_preset(int p_platform);
	void _move_preset(int p_from, int p_to);
	void _edit_preset(int p_index);
	void _duplicate_preset();
	void _delete_preset();
	void _delete_preset_confirm();
	void _update_export_all();

	void _export_presets_updated();
	void _update_current_preset();
	void _update_presets(int p_select);
	void _queue_check();
	void _check_all_presets();
	void _update_check();
	void _solve_problem(int p_index);

	void _update_sections(const Ref<EditorExportPreset> &p_preset);
	void _update_layout();
	void _update_minimum_size();

	void _export_type_changed(int p_which);
	void _filter_changed(const String &p_filter);
	void _files_changed();

	bool updating_patch_delta_filters = false;
	void _patch_delta_encoding_changed(bool p_pressed);
	void _patch_delta_include_filter_changed(const String &p_filter);
	void _patch_delta_exclude_filter_changed(const String &p_filter);
	void _patch_delta_zstd_level_changed(double p_value);
	void _patch_delta_min_reduction_changed(double p_value);
	void _patch_tree_button_clicked(Object *p_item, int p_column, int p_id, int p_mouse_button_index);
	void _patch_tree_item_edited();
	void _patch_file_selected(const String &p_path);
	void _patch_delete_confirmed();
	void _patch_add_pack_pressed();

	Variant get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);

	EditorFileDialog *export_pck_zip = nullptr;
	EditorFileDialog *export_project = nullptr;

	CheckButton *enc_pck = nullptr;
	CheckButton *enc_directory = nullptr;
	LineEdit *enc_in_filters = nullptr;
	LineEdit *enc_ex_filters = nullptr;
	LineEdit *seed_input = nullptr;

	OptionButton *script_mode = nullptr;

	void _open_export_template_manager();

	void _export_pck_zip();
	void _export_pck_zip_selected(const String &p_path);

	void _export_project();
	void _export_project_to_path(const String &p_path);
	void _export_all_dialog();
	void _export_all_dialog_action(const String &p_str);
	void _export_all(bool p_debug);

	void _update_feature_list();
	void _custom_features_changed(const String &p_text);

	bool updating_script_key = false;
	bool updating_enc_filters = false;
	bool updating_seed = false;
	void _enc_pck_changed(bool p_pressed);
	void _enc_directory_changed(bool p_pressed);
	void _enc_filters_changed(const String &p_text);
	void _seed_input_changed(const String &p_text);
	void _script_encryption_key_changed(const String &p_key);
	void _script_encryption_key_visibility_changed(bool p_visible);
	bool _validate_script_encryption_key(const String &p_key);

	void _script_export_mode_changed(EditorExportPreset::ScriptExportMode p_mode);

	void _open_key_help_link();

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	void popup_export();

	void set_export_path(const String &p_value);
	String get_export_path();

	Ref<EditorExportPreset> get_current_preset() const;

	bool is_exporting() const { return exporting; }

	ProjectExportDialog();
};
