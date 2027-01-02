/**************************************************************************/
/*  project_export.cpp                                                    */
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

#include "project_export.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/version.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export.h"
#include "editor/export/export_file_tree.h"
#include "editor/export/export_preset_tree.h"
#include "editor/export/export_problem_panel.h"
#include "editor/export/export_section.h"
#include "editor/export/export_section_page.h"
#include "editor/file_system/editor_paths.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/inspector/editor_properties.h"
#include "editor/settings/editor_settings.h"
#include "editor/settings/project_settings_editor.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/check_button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/link_button.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "servers/display/display_server.h"

#ifndef ANDROID_ENABLED
#include "editor/export/android_sdk_manager.h"
#endif

#include <zstd.h>

void ProjectExportDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible()) {
				EditorSettings::get_singleton()->set_project_metadata("dialog_bounds", "export", Rect2(get_position(), get_size()));
				show_script_key->set_pressed(false);
			}
		} break;

		case NOTIFICATION_WM_SIZE_CHANGED: {
			_update_layout();
		} break;

		case NOTIFICATION_WM_WINDOW_FOCUS_IN: {
			// A template or a tool can be there now.
			_queue_check();
		} break;

		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (EditorSettings::get_singleton()->check_changed_settings_in_group("interface/touchscreen")) {
				main_split->set_touch_dragger_enabled(EDITOR_GET("interface/touchscreen/enable_touch_optimizations"));
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_script_encryption_key_visibility_changed(show_script_key->is_pressed());
			duplicate_preset->set_button_icon(presets->get_editor_theme_icon(SNAME("Duplicate")));
			delete_preset->set_button_icon(presets->get_editor_theme_icon(SNAME("Remove")));
			patch_add_btn->set_button_icon(get_editor_theme_icon(SNAME("Add")));

			script_key_error->add_theme_color_override(SceneStringName(font_color), EditorNode::get_singleton()->get_editor_theme()->get_color(SNAME("error_color"), EditorStringName(Editor)));
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			script_key_error->set_text(String::utf8("•  ") + TTR("Invalid Encryption Key (must be 64 hexadecimal characters long)"));
		} break;

		case NOTIFICATION_READY: {
			duplicate_preset->set_button_icon(presets->get_editor_theme_icon(SNAME("Duplicate")));
			delete_preset->set_button_icon(presets->get_editor_theme_icon(SNAME("Remove")));
			patch_add_btn->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			connect(SceneStringName(confirmed), callable_mp(this, &ProjectExportDialog::_export_pck_zip));
			_update_export_all();
			_update_layout();
		} break;
	}
}

void ProjectExportDialog::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> &key = p_event;

	if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		if (ED_IS_SHORTCUT("editor/open_search", p_event)) {
			page->focus_filter();
			set_input_as_handled();
		}
	}
}

void ProjectExportDialog::popup_export() {
	shown_preset.unref();
	page->clear_options(); // Plugins can have changed the options since the last time.
	page->show_all();
	include_files->edit(Ref<EditorExportPreset>());
	_update_presets(MAX(0, presets->get_current()));
	_update_minimum_size();

	// Restore valid window bounds or pop up at default size.
	Rect2 saved_size = EditorSettings::get_singleton()->get_project_metadata("dialog_bounds", "export", Rect2());
	if (saved_size != Rect2()) {
		popup(saved_size);
	} else {
		popup_centered_clamped(Size2(960, 700) * EDSCALE, 0.7);
	}
	_update_layout();
	if (first_preset_button->is_visible_in_tree()) {
		first_preset_button->grab_focus();
	}
}

void ProjectExportDialog::_update_minimum_size() {
	// Never more than a part of the screen, also with a large editor scale.
	const Size2 screen = DisplayServer::get_singleton()->screen_get_usable_rect(EditorNode::get_singleton()->get_window()->get_current_screen()).size;
	set_min_size((Size2(560, 500) * EDSCALE).min(screen * 0.7));
}

void ProjectExportDialog::_update_layout() {
	if (!is_ready()) {
		return;
	}
	const Size2 area = Size2(get_size()) / EDSCALE;
	const bool narrow = area.width < 720;
	const bool low = area.height < 640;

	if (main_split->is_vertical() != narrow) {
		main_split->set_vertical(narrow);
		main_split->set_split_offset(0);
	}
	// A larger part for the presets in a small window, so that their names stay readable. No minimum: it would keep the window from getting narrow.
	presets->get_parent_control()->set_stretch_ratio(area.width < 900 ? 0.7 : 0.55);

	// With little room everything but the presets and the export buttons scrolls together.
	Control *header_parent = narrow || low ? page_vb : settings_vb;
	if (settings_header->get_parent() != header_parent) {
		settings_header->get_parent()->remove_child(settings_header);
		header_parent->add_child(settings_header);
		header_parent->move_child(settings_header, 0);
	}
	problem_panel->set_compact(low);
	problem_panel->set_height_limit(header_parent == page_vb ? 0 : get_size().height / 3);
}

void ProjectExportDialog::_fill_platform_menu(PopupMenu *p_menu) {
	Vector<int> installed;
	Vector<int> missing;
	for (int i = 0; i < EditorExport::get_singleton()->get_export_platform_count(); i++) {
		const Ref<EditorExportPlatform> platform = EditorExport::get_singleton()->get_export_platform(i);
		const ExportPresetCheck check = ExportPresetCheck::run(platform->create_preset());
		bool is_missing = check.are_templates_missing();
		if (!is_missing && !check.can_export() && platform->is_class("EditorExportPlatformAppleEmbedded")) {
			// With C#, these platforms say no on other systems than macOS before they look for a template.
			const String template_path = EditorPaths::get_singleton()->get_export_templates_dir().path_join(GODOT_VERSION_FULL_CONFIG).path_join(platform->get_os_name().to_lower() + ".zip");
			is_missing = !FileAccess::exists(template_path);
		}
		(is_missing ? missing : installed).push_back(i);
	}

	p_menu->clear();
	for (const bool is_missing : { false, true }) {
		const Vector<int> &platforms = is_missing ? missing : installed;
		if (platforms.is_empty()) {
			continue;
		}
		p_menu->add_separator(is_missing ? TTRC("Export templates missing") : TTRC("Export templates installed"));
		for (const int platform_index : platforms) {
			const Ref<EditorExportPlatform> platform = EditorExport::get_singleton()->get_export_platform(platform_index);
			p_menu->add_icon_item(platform->get_logo(), platform->get_name(), platform_index);
		}
	}
}

void ProjectExportDialog::_first_preset_pressed() {
	_fill_platform_menu(first_preset_menu);
	const Rect2 button_rect = first_preset_button->get_screen_rect();
	first_preset_menu->reset_size();
	first_preset_menu->set_position(button_rect.position + Vector2(0, button_rect.size.height));
	first_preset_menu->popup();
}

void ProjectExportDialog::_add_preset(int p_platform) {
	Ref<EditorExportPreset> preset = EditorExport::get_singleton()->get_export_platform(p_platform)->create_preset();
	ERR_FAIL_COND(preset.is_null());

	String preset_name = EditorExport::get_singleton()->get_export_platform(p_platform)->get_name();
	int attempt = 1;
	while (true) {
		bool valid = true;

		for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
			Ref<EditorExportPreset> p = EditorExport::get_singleton()->get_export_preset(i);
			if (p->get_name() == preset_name) {
				valid = false;
				break;
			}
		}

		if (valid) {
			break;
		}

		attempt++;
		preset_name = EditorExport::get_singleton()->get_export_platform(p_platform)->get_name() + " " + itos(attempt);
	}

	preset->set_name(preset_name);
	if (EditorExport::get_singleton()->get_runnable_preset_for_platform(preset->get_platform()).is_null()) {
		EditorExport::get_singleton()->set_runnable_preset(preset);
	}
	EditorExport::get_singleton()->add_export_preset(preset);
	_update_presets(EditorExport::get_singleton()->get_export_preset_count() - 1);
}

void ProjectExportDialog::_export_presets_updated() {
	// The options themselves changed, or the presets were loaded again.
	shown_preset.unref();
	page->clear_options();
	if (is_visible()) {
		_update_presets(MAX(0, presets->get_current()));
	}
}

void ProjectExportDialog::_update_current_preset() {
	_edit_preset(presets->get_current());
}

void ProjectExportDialog::_update_presets(int p_select) {
	for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
		EditorExport::get_singleton()->get_export_preset(i)->update_files();
	}
	presets->update_presets();

	const bool has_presets = presets->get_preset_count() > 0;
	settings_vb->set_visible(has_presets);
	empty_view->set_visible(!has_presets);
	if (!has_presets && is_visible()) {
		first_preset_button->grab_focus();
	}
	_edit_preset(MIN(p_select, presets->get_preset_count() - 1));
	_queue_check();
}

void ProjectExportDialog::_queue_check() {
	if (!check_pending) {
		check_pending = true;
		callable_mp(this, &ProjectExportDialog::_check_all_presets).call_deferred();
	}
}

void ProjectExportDialog::_check_all_presets() {
	check_pending = false;
	if (!is_visible() || exporting || presets->get_preset_count() != EditorExport::get_singleton()->get_export_preset_count()) {
		return;
	}
	presets->check_all_presets();
	_update_check();
}

void ProjectExportDialog::_update_check() {
	const int current = presets->get_current();
	if (current >= 0) {
		const ExportPresetCheck &check = presets->get_check(current);
		problem_panel->set_problems(check.get_problems(), check.get_blocking_count());
		export_button->set_disabled(!check.can_export());
	}
	_update_export_all();
}

void ProjectExportDialog::_solve_problem(int p_index) {
	const Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());
	ERR_FAIL_INDEX(p_index, problem_panel->get_problems().size());
	const ExportProblem problem = problem_panel->get_problems()[p_index];

	switch (problem.action) {
		case ExportProblem::ACTION_NONE: {
		} break;
		case ExportProblem::ACTION_INSTALL_TOOL: {
			// By its name: a `callable_mp()` arrives empty in C#, which installs .NET.
			current->get_platform()->install_missing_tool(problem.target, Callable(this, "_queue_check"));
		} break;
		case ExportProblem::ACTION_MANAGE_TEMPLATES: {
			_open_export_template_manager();
		} break;
		case ExportProblem::ACTION_SETUP_ANDROID: {
#ifndef ANDROID_ENABLED
			android_sdk_manager->run_setup();
#endif
		} break;
		case ExportProblem::ACTION_SHOW_PROJECT_SETTING: {
			hide();
			ProjectSettingsEditor *project_settings = EditorNode::get_singleton()->get_project_settings();
			project_settings->set_general_page("rendering/textures");
			project_settings->set_filter(problem.target);
			project_settings->popup_project_settings(false);
		} break;
		case ExportProblem::ACTION_SHOW_OPTION: {
			page->show_option(problem.target);
		} break;
	}
}

void ProjectExportDialog::_update_export_all() {
	const bool can_export = presets->are_all_presets_ready();
	export_all_button->set_disabled(!can_export);
	export_all_button->set_tooltip_text(can_export ? TTRC("Export the project for all the presets defined.") : TTRC("All presets must have an export path defined for Export All to work."));
}

void ProjectExportDialog::_edit_preset(int p_index) {
	if (p_index < 0 || p_index >= presets->get_preset_count()) {
		shown_preset.unref();
		presets->select_preset(-1);
		page->edit(Ref<EditorExportPreset>());
		include_files->edit(Ref<EditorExportPreset>());
		problem_panel->set_problems(Vector<ExportProblem>(), 0);
		duplicate_preset->set_disabled(true);
		delete_preset->set_disabled(true);
		export_button->set_disabled(true);
		get_ok_button()->set_disabled(true);
		patches->clear();
		_update_export_all();
		return;
	}

	Ref<EditorExportPreset> current = EditorExport::get_singleton()->get_export_preset(p_index);
	ERR_FAIL_COND(current.is_null());

	updating = true;

	presets->select_preset(p_index);
	page->edit(current);
	duplicate_preset->set_disabled(false);
	delete_preset->set_disabled(false);
	get_ok_button()->set_disabled(false);
	name->set_text(current->get_name());

	List<String> extension_list = current->get_platform()->get_binary_extensions(current);
	Vector<String> extension_vector;
	for (const String &extension : extension_list) {
		extension_vector.push_back("*." + extension);
	}

	export_path->get_path_edit()->clear();
	export_path->setup(extension_vector, false, true, false);
	export_path->update_property();
	runnable->set_pressed(current->is_runnable());

	export_filter->select(current->get_export_filter());
	include_filters->set_text(current->get_include_filter());
	exclude_filters->set_text(current->get_exclude_filter());
	include_files->edit(current);

	bool patch_delta_encoding_enabled = current->is_patch_delta_encoding_enabled();
	patch_delta_encoding->set_pressed(patch_delta_encoding_enabled);
	patch_delta_zstd_level->set_editable(patch_delta_encoding_enabled);
	patch_delta_zstd_level->set_value(current->get_patch_delta_zstd_level());
	patch_delta_min_reduction->set_editable(patch_delta_encoding_enabled);
	patch_delta_min_reduction->set_value(current->get_patch_delta_min_reduction() * 100);
	patch_delta_include_filter->set_editable(patch_delta_encoding_enabled);
	patch_delta_exclude_filter->set_editable(patch_delta_encoding_enabled);
	if (!updating_patch_delta_filters) {
		patch_delta_include_filter->set_text(current->get_patch_delta_include_filter());
		patch_delta_exclude_filter->set_text(current->get_patch_delta_exclude_filter());
	}

	patches->clear();
	TreeItem *patch_root = patches->create_item();
	Vector<String> patch_list = current->get_patches();
	for (int i = 0; i < patch_list.size(); i++) {
		TreeItem *patch = patches->create_item(patch_root);
		const String &patch_path = patch_list[i];
		patch->set_cell_mode(0, TreeItem::CELL_MODE_STRING);
		patch->set_editable(0, true);
		patch->set_text(0, patch_path.get_file());
		patch->set_tooltip_text(0, patch_path);
		patch->set_metadata(0, i);
		patch->add_button(0, get_editor_theme_icon(SNAME("Remove")), 0);
		patch->add_button(0, get_editor_theme_icon(SNAME("FileBrowse")), 1);
	}

	if (custom_features->get_text() != current->get_custom_features()) {
		custom_features->set_text(current->get_custom_features()); // Keeps the caret while somebody types.
	}
	_update_feature_list();

	String enc_in_filters_str = current->get_enc_in_filters_str();
	String enc_ex_filters_str = current->get_enc_ex_filters_str();
	if (!updating_enc_filters) {
		enc_in_filters->set_text(enc_in_filters_str);
		enc_ex_filters->set_text(enc_ex_filters_str);
	}

	bool enc_pck_mode = current->get_enc_pck();
	enc_pck->set_pressed(enc_pck_mode);

	uint64_t seed = current->get_seed();
	if (!updating_seed) {
		seed_input->set_text(itos(seed));
	}

	enc_directory->set_disabled(!enc_pck_mode);
	enc_in_filters->set_editable(enc_pck_mode);
	enc_ex_filters->set_editable(enc_pck_mode);
	script_key->set_editable(enc_pck_mode);
	show_script_key->set_disabled(!enc_pck_mode);
	seed_input->set_editable(enc_pck_mode);

	bool enc_directory_mode = current->get_enc_directory();
	enc_directory->set_pressed(enc_directory_mode);

	String key = current->get_script_encryption_key();
	if (!updating_script_key) {
		script_key->set_text(key);
	}
	if (enc_pck_mode) {
		script_key->set_editable(true);

		bool key_valid = _validate_script_encryption_key(key);
		if (key_valid) {
			script_key_error->hide();
		} else {
			script_key_error->show();
		}
	} else {
		script_key->set_editable(false);
		script_key_error->hide();
	}

	int script_export_mode = int(current->get_script_export_mode());
	script_mode->select(script_export_mode);

	_update_sections(current);
	presets->check_preset(p_index);
	_update_check();

	updating = false;
}

void ProjectExportDialog::_update_sections(const Ref<EditorExportPreset> &p_preset) {
	const EditorExportPreset::ExportFilter export_mode = p_preset->get_export_filter();
	resources_section->set_option_available(include_files, export_mode != EditorExportPreset::EXPORT_ALL_RESOURCES);
	resources_section->set_option_available(server_strip_message, export_mode == EditorExportPreset::EXPORT_CUSTOMIZED);
	resources_section->set_option_default(export_filter, export_mode == default_preset->get_export_filter());
	resources_section->set_option_default(include_files, export_mode == EditorExportPreset::EXPORT_CUSTOMIZED ? p_preset->get_customized_files_count() == 0 : p_preset->get_selected_files().is_empty());
	resources_section->set_option_default(include_filters, p_preset->get_include_filter() == default_preset->get_include_filter());
	resources_section->set_option_default(exclude_filters, p_preset->get_exclude_filter() == default_preset->get_exclude_filter());
	switch (export_mode) {
		case EditorExportPreset::EXPORT_ALL_RESOURCES: {
			resources_section->set_summary(TTR("All resources"));
		} break;
		case EditorExportPreset::EXPORT_SELECTED_SCENES: {
			resources_section->set_summary(TTR("Selected scenes"));
		} break;
		case EditorExportPreset::EXPORT_SELECTED_RESOURCES: {
			resources_section->set_summary(TTR("Selected resources"));
		} break;
		case EditorExportPreset::EXCLUDE_SELECTED_RESOURCES: {
			resources_section->set_summary(TTR("All but selected resources"));
		} break;
		case EditorExportPreset::EXPORT_CUSTOMIZED: {
			resources_section->set_summary(TTR("Dedicated server"));
		} break;
	}

	const int pack_count = p_preset->get_patches().size();
	const bool delta = p_preset->is_patch_delta_encoding_enabled();
	patching_section->set_option_default(patch_delta_encoding, delta == default_preset->is_patch_delta_encoding_enabled());
	patching_section->set_option_default(patch_delta_zstd_level, p_preset->get_patch_delta_zstd_level() == default_preset->get_patch_delta_zstd_level());
	patching_section->set_option_default(patch_delta_min_reduction, Math::is_equal_approx(p_preset->get_patch_delta_min_reduction(), default_preset->get_patch_delta_min_reduction()));
	patching_section->set_option_default(patch_delta_include_filter, p_preset->get_patch_delta_include_filter() == default_preset->get_patch_delta_include_filter());
	patching_section->set_option_default(patch_delta_exclude_filter, p_preset->get_patch_delta_exclude_filter() == default_preset->get_patch_delta_exclude_filter());
	patching_section->set_option_default(patches, pack_count == 0);
	const String pack_text = pack_count == 0 ? TTR("No base packs") : vformat(TTRN("%d base pack", "%d base packs", pack_count), pack_count);
	patching_section->set_summary(delta ? vformat(TTR("%s, delta encoding"), pack_text) : pack_text);

	int tag_count = 0;
	for (const String &tag : p_preset->get_custom_features().split(",")) {
		tag_count += tag.strip_edges().is_empty() ? 0 : 1;
	}
	features_section->set_option_default(custom_features, tag_count == 0);
	features_section->set_summary(tag_count == 0 ? TTR("No custom features") : vformat(TTRN("%d custom feature", "%d custom features", tag_count), tag_count));

	const bool encrypted = p_preset->get_enc_pck();
	encryption_section->set_option_default(enc_pck, encrypted == default_preset->get_enc_pck());
	encryption_section->set_option_default(enc_directory, p_preset->get_enc_directory() == default_preset->get_enc_directory());
	encryption_section->set_option_default(enc_in_filters, p_preset->get_enc_in_filters_str() == default_preset->get_enc_in_filters_str());
	encryption_section->set_option_default(enc_ex_filters, p_preset->get_enc_ex_filters_str() == default_preset->get_enc_ex_filters_str());
	encryption_section->set_option_default(script_key_hb, p_preset->get_script_encryption_key() == default_preset->get_script_encryption_key());
	encryption_section->set_option_default(seed_input, p_preset->get_seed() == default_preset->get_seed());
	if (!encrypted) {
		encryption_section->set_summary(TTR("Off"));
	} else if (!_validate_script_encryption_key(p_preset->get_script_encryption_key())) {
		encryption_section->set_summary(TTR("Invalid key"), true); // The red line below the key can be folded away.
	} else {
		encryption_section->set_summary(p_preset->get_enc_directory() ? TTR("PCK and index") : TTR("PCK"));
	}

	scripts_section->set_option_default(script_mode, p_preset->get_script_export_mode() == default_preset->get_script_export_mode());
	switch (p_preset->get_script_export_mode()) {
		case EditorExportPreset::MODE_SCRIPT_TEXT: {
			scripts_section->set_summary(TTR("Text"));
		} break;
		case EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS: {
			scripts_section->set_summary(TTR("Binary tokens"));
		} break;
		case EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS_COMPRESSED: {
			scripts_section->set_summary(TTR("Compressed tokens"));
		} break;
	}

	if (shown_preset != p_preset) {
		shown_preset = p_preset;
		page->apply_filter();
		_queue_check(); // The preset before can have got a last change.
	} else {
		page->update_summary();
	}
}

void ProjectExportDialog::_update_feature_list() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	custom_feature_display->clear();
	String text;
	for (const String &tag : ExportPresetCheck::get_features(current)) {
		text += (text.is_empty() ? "" : ", ") + tag;
	}
	custom_feature_display->add_text(text);
}

void ProjectExportDialog::_custom_features_changed(const String &p_text) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_custom_features(p_text);
	_update_current_preset();
}

void ProjectExportDialog::_runnable_pressed() {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	if (runnable->is_pressed()) {
		EditorExport::get_singleton()->set_runnable_preset(current);
	} else {
		EditorExport::get_singleton()->unset_runnable_preset(current);
	}

	_update_presets(presets->get_current());
}

void ProjectExportDialog::_name_changed(const String &p_string) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	int current_index = presets->get_current();

	String trimmed_name = p_string.strip_edges();
	if (trimmed_name.is_empty()) {
		ERR_PRINT_ED("Invalid preset name: preset name cannot be empty!");
		name->set_text(current->get_name());
		return;
	}

	if (EditorExport::get_singleton()->has_preset_with_name(trimmed_name, current_index)) {
		ERR_PRINT_ED(vformat("Invalid preset name: a preset with the name '%s' already exists!", trimmed_name));
		name->set_text(current->get_name());
		return;
	}

	if (trimmed_name != current->get_name()) {
		current->set_name(trimmed_name);
		_update_current_preset();
	}
}

void ProjectExportDialog::_name_editing_finished() {
	if (updating) {
		return;
	}

	_name_changed(name->get_text());
}

void ProjectExportDialog::set_export_path(const String &p_value) {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_export_path(p_value);
}

String ProjectExportDialog::get_export_path() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND_V(current.is_null(), String(""));

	return current->get_export_path();
}

Ref<EditorExportPreset> ProjectExportDialog::get_current_preset() const {
	return EditorExport::get_singleton()->get_export_preset(presets->get_current());
}

void ProjectExportDialog::_export_path_changed(const StringName &p_property, const Variant &p_value, const String &p_field, bool p_changing) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_export_path(p_value);
	_update_current_preset();
}

void ProjectExportDialog::_enc_filters_changed(const String &p_filters) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_enc_in_filters_str(enc_in_filters->get_text());
	current->set_enc_ex_filters_str(enc_ex_filters->get_text());

	updating_enc_filters = true;
	_update_current_preset();
	updating_enc_filters = false;
}

void ProjectExportDialog::_open_key_help_link() {
	OS::get_singleton()->shell_open(vformat("%s/engine_details/development/compiling/compiling_with_script_encryption_key.html", GODOT_VERSION_DOCS_URL));
}

void ProjectExportDialog::_enc_pck_changed(bool p_pressed) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_enc_pck(p_pressed);
	enc_directory->set_disabled(!p_pressed);
	enc_in_filters->set_editable(p_pressed);
	enc_ex_filters->set_editable(p_pressed);
	script_key->set_editable(p_pressed);
	show_script_key->set_disabled(!p_pressed);
	if (!p_pressed) {
		show_script_key->set_pressed(false);
	}

	_update_current_preset();
}

void ProjectExportDialog::_seed_input_changed(const String &p_text) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_seed(seed_input->get_text().to_int());

	updating_seed = true;
	_update_current_preset();
	updating_seed = false;
}

void ProjectExportDialog::_enc_directory_changed(bool p_pressed) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_enc_directory(p_pressed);

	_update_current_preset();
}

void ProjectExportDialog::_script_encryption_key_changed(const String &p_key) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_script_encryption_key(p_key);

	updating_script_key = true;
	_update_current_preset();
	updating_script_key = false;
}

void ProjectExportDialog::_script_encryption_key_visibility_changed(bool p_visible) {
	show_script_key->set_button_icon(get_editor_theme_icon(p_visible ? SNAME("GuiVisibilityVisible") : SNAME("GuiVisibilityHidden")));
	show_script_key->set_tooltip_text(p_visible ? TTRC("Hide encryption key") : TTRC("Show encryption key"));
	script_key->set_secret(!p_visible);
}

bool ProjectExportDialog::_validate_script_encryption_key(const String &p_key) {
	bool is_valid = false;

	if (!p_key.is_empty() && p_key.is_valid_hex_number(false) && p_key.length() == 64) {
		is_valid = true;
	}
	return is_valid;
}

void ProjectExportDialog::_script_export_mode_changed(EditorExportPreset::ScriptExportMode p_mode) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_script_export_mode(p_mode);

	_update_current_preset();
}

void ProjectExportDialog::_duplicate_preset() {
	Ref<EditorExportPreset> current = get_current_preset();
	if (current.is_null()) {
		return;
	}

	Ref<EditorExportPreset> preset = current->get_platform()->create_preset();
	ERR_FAIL_COND(preset.is_null());

	String preset_name = current->get_name() + " (copy)";
	while (true) {
		bool valid = true;

		for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
			Ref<EditorExportPreset> p = EditorExport::get_singleton()->get_export_preset(i);
			if (p->get_name() == preset_name) {
				valid = false;
				break;
			}
		}

		if (valid) {
			break;
		}

		preset_name += " (copy)";
	}

	preset->set_name(preset_name);
	if (EditorExport::get_singleton()->get_runnable_preset_for_platform(preset->get_platform()).is_null()) {
		EditorExport::get_singleton()->set_runnable_preset(preset);
	}
	preset->set_dedicated_server(current->is_dedicated_server());
	preset->set_export_filter(current->get_export_filter());
	preset->set_include_filter(current->get_include_filter());
	preset->set_exclude_filter(current->get_exclude_filter());
	preset->set_customized_files(current->get_customized_files());
	preset->set_selected_files(current->get_selected_files());
	preset->set_patches(current->get_patches());
	preset->set_patch_delta_encoding_enabled(current->is_patch_delta_encoding_enabled());
	preset->set_patch_delta_zstd_level(current->get_patch_delta_zstd_level());
	preset->set_patch_delta_min_reduction(current->get_patch_delta_min_reduction());
	preset->set_patch_delta_include_filter(current->get_patch_delta_include_filter());
	preset->set_patch_delta_exclude_filter(current->get_patch_delta_exclude_filter());
	preset->set_custom_features(current->get_custom_features());
	preset->set_enc_in_filters_str(current->get_enc_in_filters_str());
	preset->set_enc_ex_filters_str(current->get_enc_ex_filters_str());
	preset->set_enc_pck(current->get_enc_pck());
	preset->set_enc_directory(current->get_enc_directory());
	preset->set_script_encryption_key(current->get_script_encryption_key());
	preset->set_script_export_mode(current->get_script_export_mode());

	for (const KeyValue<StringName, Variant> &E : current->get_values()) {
		preset->set(E.key, E.value);
	}

	EditorExport::get_singleton()->add_export_preset(preset);
	_update_presets(EditorExport::get_singleton()->get_export_preset_count() - 1);
}

void ProjectExportDialog::_delete_preset() {
	Ref<EditorExportPreset> current = get_current_preset();
	if (current.is_null()) {
		return;
	}

	delete_confirm->set_text(vformat(TTR("Delete preset '%s'?"), current->get_name()));
	delete_confirm->popup_centered();
}

void ProjectExportDialog::_delete_preset_confirm() {
	int idx = presets->get_current();
	EditorExport::get_singleton()->remove_export_preset(idx);
	_update_presets(MAX(0, idx - 1));
}

void ProjectExportDialog::_move_preset(int p_from, int p_to) {
	const Ref<EditorExportPreset> preset = EditorExport::get_singleton()->get_export_preset(p_from);
	EditorExport::get_singleton()->remove_export_preset(p_from);
	EditorExport::get_singleton()->add_export_preset(preset, p_to);
	_update_presets(p_to);
}

Variant ProjectExportDialog::get_drag_data_fw(const Point2 &p_point, Control *p_from) {
	if (p_from == patches) {
		TreeItem *item = (p_point == Vector2(Math::INF, Math::INF)) ? patches->get_selected() : patches->get_item_at_position(p_point);

		if (item) {
			int item_metadata = item->get_metadata(0);
			Dictionary d;
			d["type"] = "export_patch";
			d["patch"] = item_metadata;

			Label *label = memnew(Label);
			label->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
			label->set_text(item->get_text(0));
			patches->set_drag_preview(label);

			return d;
		}
	}
	return Variant();
}

bool ProjectExportDialog::can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	if (p_from == patches) {
		Dictionary d = p_data;
		if (d.get("type", "") != "export_patch") {
			return false;
		}

		TreeItem *item = (p_point == Vector2(Math::INF, Math::INF)) ? patches->get_selected() : patches->get_item_at_position(p_point);
		if (!item) {
			return false;
		}

		patches->set_drop_mode_flags(Tree::DROP_MODE_INBETWEEN);
	}

	return true;
}

void ProjectExportDialog::drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	if (p_from == patches) {
		Dictionary d = p_data;
		int from_pos = d["patch"];

		TreeItem *item = (p_point == Vector2(Math::INF, Math::INF)) ? patches->get_selected() : patches->get_item_at_position(p_point);
		if (!item) {
			return;
		}

		int to_pos = item->get_metadata(0);

		int pos = -1;
		if (p_point == Vector2(Math::INF, Math::INF)) {
			pos = patches->get_drop_section_at_position(patches->get_item_rect(item).position);
		} else {
			pos = patches->get_drop_section_at_position(p_point);
		}
		if (pos > 0) {
			to_pos++;
		}

		if (to_pos > from_pos) {
			to_pos--;
		}

		Ref<EditorExportPreset> preset = get_current_preset();
		String patch = preset->get_patch(from_pos);
		preset->remove_patch(from_pos);
		preset->add_patch(patch, to_pos);

		_update_current_preset();
	}
}

void ProjectExportDialog::_export_type_changed(int p_which) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	if (current.is_null()) {
		return;
	}

	EditorExportPreset::ExportFilter filter_type = (EditorExportPreset::ExportFilter)p_which;
	current->set_export_filter(filter_type);
	current->set_dedicated_server(filter_type == EditorExportPreset::EXPORT_CUSTOMIZED);

	// Default to stripping everything when first switching to server build.
	if (filter_type == EditorExportPreset::EXPORT_CUSTOMIZED && current->get_customized_files_count() == 0) {
		current->set_file_export_mode("res://", EditorExportPreset::MODE_FILE_STRIP);
	}

	_update_current_preset();
}

void ProjectExportDialog::_files_changed() {
	_update_sections(get_current_preset());
}

void ProjectExportDialog::_filter_changed(const String &p_filter) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	if (current.is_null()) {
		return;
	}

	current->set_include_filter(include_filters->get_text());
	current->set_exclude_filter(exclude_filters->get_text());
	_update_sections(current);
}

void ProjectExportDialog::_patch_delta_encoding_changed(bool p_pressed) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_patch_delta_encoding_enabled(p_pressed);

	_update_current_preset();
}

void ProjectExportDialog::_patch_delta_include_filter_changed(const String &p_filter) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_patch_delta_include_filter(patch_delta_include_filter->get_text());

	updating_patch_delta_filters = true;
	_update_current_preset();
	updating_patch_delta_filters = false;
}

void ProjectExportDialog::_patch_delta_exclude_filter_changed(const String &p_filter) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_patch_delta_exclude_filter(patch_delta_exclude_filter->get_text());

	updating_patch_delta_filters = true;
	_update_current_preset();
	updating_patch_delta_filters = false;
}

void ProjectExportDialog::_patch_delta_zstd_level_changed(double p_value) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_patch_delta_zstd_level((int)p_value);

	_update_current_preset();
}

void ProjectExportDialog::_patch_delta_min_reduction_changed(double p_value) {
	if (updating) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	current->set_patch_delta_min_reduction(p_value / 100.0);

	_update_current_preset();
}

void ProjectExportDialog::_patch_tree_button_clicked(Object *p_item, int p_column, int p_id, int p_mouse_button_index) {
	TreeItem *ti = Object::cast_to<TreeItem>(p_item);

	patch_index = ti->get_metadata(0);

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	if (p_id == 0) {
		Vector<String> preset_patches = current->get_patches();
		ERR_FAIL_INDEX(patch_index, preset_patches.size());
		patch_erase->set_text(vformat(TTR("Delete patch '%s' from list?"), preset_patches[patch_index].get_file()));
		patch_erase->popup_centered();
	} else {
		patch_dialog->popup_file_dialog();
	}
}

void ProjectExportDialog::_patch_tree_item_edited() {
	TreeItem *item = patches->get_edited();
	if (!item) {
		return;
	}

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	int index = item->get_metadata(0);
	String patch_path = item->get_text(0);

	current->set_patch(index, patch_path);
	item->set_tooltip_text(0, patch_path);
}

void ProjectExportDialog::_patch_file_selected(const String &p_path) {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	String relative_path = ProjectSettings::get_singleton()->get_resource_path().path_to_file(p_path);

	Vector<String> preset_patches = current->get_patches();
	if (patch_index >= preset_patches.size()) {
		current->add_patch(relative_path);
	} else {
		current->set_patch(patch_index, relative_path);
	}

	_update_current_preset();
}

void ProjectExportDialog::_patch_delete_confirmed() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	Vector<String> preset_patches = current->get_patches();
	if (patch_index < preset_patches.size()) {
		current->remove_patch(patch_index);
		_update_current_preset();
	}
}

void ProjectExportDialog::_patch_add_pack_pressed() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	patch_index = current->get_patches().size();
	patch_dialog->popup_file_dialog();
}

void ProjectExportDialog::_export_pck_zip() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());

	String dir = current->get_export_path().get_base_dir();
	export_pck_zip->set_current_dir(dir);

	export_pck_zip->popup_file_dialog();
}

void ProjectExportDialog::_export_pck_zip_selected(const String &p_path) {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());
	Ref<EditorExportPlatform> platform = current->get_platform();
	ERR_FAIL_COND(platform.is_null());

	const Dictionary &fd_option = export_pck_zip->get_selected_options();
	bool export_debug = fd_option.get(TTRC("Export With Debug"), true);
	bool export_as_patch = fd_option.get(TTRC("Export As Patch"), true);

	EditorSettings::get_singleton()->set_project_metadata("export_options", "export_debug", export_debug);
	EditorSettings::get_singleton()->set_project_metadata("export_options", "export_as_patch", export_as_patch);

	ERR_FAIL_COND_MSG(!p_path.ends_with(".zip") && !p_path.ends_with(".pck"), "Path must end with .pck or .zip");

	exporting = true; // A check of the other presets would give the export plugins their options.
	if (p_path.ends_with(".zip")) {
		if (export_as_patch) {
			platform->export_zip_patch(current, export_debug, p_path);
		} else {
			platform->export_zip(current, export_debug, p_path);
		}
	} else {
		if (export_as_patch) {
			platform->export_pack_patch(current, export_debug, p_path);
		} else {
			platform->export_pack(current, export_debug, p_path);
		}
	}
	exporting = false;
	_queue_check(); // The one that was left out meanwhile.
}

void ProjectExportDialog::_open_export_template_manager() {
	hide();
	EditorNode::get_singleton()->open_export_template_manager();
}

void ProjectExportDialog::_export_project() {
	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());
	Ref<EditorExportPlatform> platform = current->get_platform();
	ERR_FAIL_COND(platform.is_null());

	export_project->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	export_project->clear_filters();

	List<String> extension_list = platform->get_binary_extensions(current);
	for (const String &extension : extension_list) {
		// TRANSLATORS: This is the name of a project export file format. %s will be replaced by the platform name.
		export_project->add_filter("*." + extension, vformat(TTR("%s Export"), platform->get_name()));
	}

	String path = current->get_export_path();
	if (!path.is_empty()) {
		if (extension_list.find(path.get_extension()) == nullptr && extension_list.size() >= 1) {
			path = path.get_basename() + "." + extension_list.front()->get();
		}
		export_project->set_current_path(path);
	} else {
		if (extension_list.size() >= 1) {
			export_project->set_current_file(default_filename + "." + extension_list.front()->get());
		} else {
			export_project->set_current_file(default_filename);
		}
	}
	export_project->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	export_project->popup_file_dialog();
}

void ProjectExportDialog::_show_result_dialog(const Ref<EditorExportPlatform> &p_platform) {
	const bool has_files = p_platform.is_valid() && !p_platform->get_exported_files().is_empty();
	show_exported_button->set_visible(has_files);
	run_exported_button->set_visible(has_files && p_platform->can_run_exported_files());
	result_dialog->popup_centered_ratio(0.5);
	if (run_exported_button->is_visible()) {
		run_exported_button->grab_focus();
	}
}

void ProjectExportDialog::_result_dialog_action(const String &p_action) {
	const Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND(current.is_null());
	const Ref<EditorExportPlatform> platform = current->get_platform();
	if (p_action == "run") {
		platform->run_exported_files();
		return;
	}
	const Vector<EditorExportPlatform::ExportedFile> files = platform->get_exported_files();
	ERR_FAIL_COND(files.is_empty());
	OS::get_singleton()->shell_show_in_file_manager(files[0].path, true);
}

void ProjectExportDialog::_export_project_to_path(const String &p_path) {
	// Save this name for use in future exports (but drop the file extension)
	default_filename = p_path.get_file().get_basename();
	EditorSettings::get_singleton()->set_project_metadata("export_options", "default_filename", default_filename);

	Ref<EditorExportPreset> current = get_current_preset();
	ERR_FAIL_COND_MSG(current.is_null(), "Failed to start the export: current preset is invalid.");
	Ref<EditorExportPlatform> platform = current->get_platform();
	ERR_FAIL_COND_MSG(platform.is_null(), "Failed to start the export: current preset has no valid platform.");
	current->set_export_path(p_path);

	exporting = true;

	platform->clear_messages();
	current->update_value_overrides();
	Dictionary fd_option = export_project->get_selected_options();
	bool export_debug = fd_option.get(TTRC("Export With Debug"), true);

	EditorSettings::get_singleton()->set_project_metadata("export_options", "export_debug", export_debug);

	Error err = platform->export_project(current, export_debug, current->get_export_path(), 0);
	result_dialog_log->clear();
	if (err != ERR_SKIP) {
		if (platform->fill_log_messages(result_dialog_log, err)) {
			_show_result_dialog(platform);
		}
	}

	exporting = false;
	_update_current_preset(); // It has a path now.
}

void ProjectExportDialog::_export_all_dialog() {
	export_all_dialog->show();
	export_all_dialog->popup_centered(Size2(300, 80));
}

void ProjectExportDialog::_export_all_dialog_action(const String &p_str) {
	export_all_dialog->hide();

	_export_all(p_str != "release");
}

void ProjectExportDialog::_export_all(bool p_debug) {
	exporting = true;
	bool show_dialog = false;

	{ // Scope for the editor progress, we must free it before showing the dialog at the end.
		String export_target = p_debug ? TTR("Debug") : TTR("Release");
		EditorProgress ep("exportall", TTR("Exporting All") + " " + export_target, EditorExport::get_singleton()->get_export_preset_count(), true);

		result_dialog_log->clear();
		for (int i = 0; i < EditorExport::get_singleton()->get_export_preset_count(); i++) {
			Ref<EditorExportPreset> preset = EditorExport::get_singleton()->get_export_preset(i);
			if (preset.is_null()) {
				exporting = false;
				ERR_FAIL_MSG("Failed to start the export: one of the presets is invalid.");
			}

			Ref<EditorExportPlatform> platform = preset->get_platform();
			if (platform.is_null()) {
				exporting = false;
				ERR_FAIL_MSG("Failed to start the export: one of the presets has no valid platform.");
			}

			ep.step(preset->get_name(), i);

			platform->clear_messages();
			preset->update_value_overrides();
			Error err = platform->export_project(preset, p_debug, preset->get_export_path(), 0);
			if (err == ERR_SKIP) {
				exporting = false;
				return;
			}
			bool has_messages = platform->fill_log_messages(result_dialog_log, err);
			show_dialog = show_dialog || has_messages;
		}
	}

	if (show_dialog) {
		_show_result_dialog(Ref<EditorExportPlatform>());
	}

	exporting = false;
}

void ProjectExportDialog::_bind_methods() {
	ClassDB::bind_method("set_export_path", &ProjectExportDialog::set_export_path);
	ClassDB::bind_method("get_export_path", &ProjectExportDialog::get_export_path);
	ClassDB::bind_method("get_current_preset", &ProjectExportDialog::get_current_preset);
	ClassDB::bind_method("_queue_check", &ProjectExportDialog::_queue_check);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "export_path"), "set_export_path", "get_export_path");
}

ProjectExportDialog::ProjectExportDialog() {
	set_title(TTRC("Export"));
	set_flag(FLAG_MAXIMIZE_DISABLED, false);
	set_clamp_to_embedder(true);
	set_process_shortcut_input(true);

	VBoxContainer *main_vb = memnew(VBoxContainer);
	add_child(main_vb);

	main_split = memnew(SplitContainer);
	main_vb->add_child(main_split);
	main_split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_split->set_touch_dragger_enabled(EDITOR_GET("interface/touchscreen/enable_touch_optimizations"));

	// Presets list.

	VBoxContainer *preset_vb = memnew(VBoxContainer);
	preset_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	preset_vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_split->add_child(preset_vb);

	Label *l = memnew(Label(TTRC("Presets")));
	l->set_theme_type_variation("HeaderSmall");

	HBoxContainer *preset_hb = memnew(HBoxContainer);
	preset_hb->add_child(l);
	preset_hb->add_spacer();
	preset_vb->add_child(preset_hb);

	add_preset = memnew(MenuButton);
	add_preset->set_text(TTRC("Add..."));
	add_preset->set_focus_mode(Control::FOCUS_ALL); // A MenuButton is left out by the Tab key.
	add_preset->connect("about_to_popup", callable_mp(this, &ProjectExportDialog::_fill_platform_menu).bind(add_preset->get_popup()));
	add_preset->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &ProjectExportDialog::_add_preset));
	preset_hb->add_child(add_preset);
	presets = memnew(ExportPresetTree);
	presets->set_accessibility_name(TTRC("Presets"));
	presets->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	presets->connect("preset_selected", callable_mp(this, &ProjectExportDialog::_edit_preset));
	presets->connect("preset_moved", callable_mp(this, &ProjectExportDialog::_move_preset));
	preset_vb->add_child(presets);
	duplicate_preset = memnew(Button);
	duplicate_preset->set_tooltip_text(TTRC("Duplicate"));
	duplicate_preset->set_flat(true);
	preset_hb->add_child(duplicate_preset);
	duplicate_preset->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_duplicate_preset));
	delete_preset = memnew(Button);
	delete_preset->set_tooltip_text(TTRC("Delete"));
	delete_preset->set_flat(true);
	preset_hb->add_child(delete_preset);
	delete_preset->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_delete_preset));

	// Preset settings.

	settings_vb = memnew(VBoxContainer);
	settings_vb->hide();
	settings_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	settings_vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_split->add_child(settings_vb);

	settings_header = memnew(VBoxContainer);
	settings_vb->add_child(settings_header);

	HBoxContainer *name_hbox = memnew(HBoxContainer);
	Label *name_label = memnew(Label);
	name_label->set_theme_type_variation("HeaderSmall");
	name_label->set_text(TTRC("Name:"));
	name_hbox->add_child(name_label);
	name = memnew(LineEdit);
	name->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	name->connect(SceneStringName(text_submitted), callable_mp(this, &ProjectExportDialog::_name_changed));
	name->connect(SceneStringName(focus_exited), callable_mp(this, &ProjectExportDialog::_name_editing_finished));
	name_hbox->add_child(name);

	settings_header->add_child(name_hbox);

	runnable = memnew(CheckButton);
	runnable->set_text(TTRC("Runnable"));
	runnable->set_tooltip_text(TTRC("If checked, the preset will be available for use in remote deploy.\nOnly one preset per platform may be marked as runnable."));
	runnable->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_runnable_pressed));

	name_hbox->add_child(runnable);

	export_path = memnew(EditorPropertyPath);
	settings_header->add_child(export_path);
	export_path->set_label(TTRC("Export Path"));
	export_path->set_name_split_ratio(0.25);
	export_path->set_object_and_property(this, "export_path");
	export_path->set_save_mode();
	export_path->connect("property_changed", callable_mp(this, &ProjectExportDialog::_export_path_changed));

	problem_panel = memnew(ExportProblemPanel);
	problem_panel->connect("solve_requested", callable_mp(this, &ProjectExportDialog::_solve_problem));
	settings_header->add_child(problem_panel);

	// The sections, all on one page.

	page_scroll = memnew(ScrollContainer);
	page_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	page_scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	page_scroll->set_follow_focus(true);
	page_scroll->set_custom_minimum_size(Size2(0, 100 * EDSCALE));
	settings_vb->add_child(page_scroll);

	page_vb = memnew(VBoxContainer);
	page_vb->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	page_scroll->add_child(page_vb);

	page = memnew(ExportSectionPage);
	page->set_scroll_area(page_scroll);
	page->connect("option_edited", callable_mp(this, &ProjectExportDialog::_update_current_preset).unbind(1));
	page_vb->add_child(page);
	settings_header->add_child(page->get_filter_bar());

	EditorExport::get_singleton()->connect("export_presets_updated", callable_mp(this, &ProjectExportDialog::_export_presets_updated));
	default_preset.instantiate();

	// Resources export parameters.

	resources_section = page->add_section("resources", TTRC("Resources"));

	export_filter = memnew(OptionButton);
	export_filter->set_accessibility_name(TTRC("Export Mode"));
	export_filter->add_item(TTRC("Export all resources in the project"));
	export_filter->add_item(TTRC("Export selected scenes (and dependencies)"));
	export_filter->add_item(TTRC("Export selected resources (and dependencies)"));
	export_filter->add_item(TTRC("Export all resources in the project except resources checked below"));
	export_filter->add_item(TTRC("Export as dedicated server"));
	resources_section->add_option(TTRC("Export Mode:"), export_filter);
	export_filter->connect(SceneStringName(item_selected), callable_mp(this, &ProjectExportDialog::_export_type_changed));

	include_files = memnew(ExportFileTree);
	include_files->connect("files_changed", callable_mp(this, &ProjectExportDialog::_files_changed));
	resources_section->add_control(include_files, { TTRC("Resources to export:"), TTRC("Filter Files") });

	server_strip_message = memnew(Label);
	server_strip_message->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	server_strip_message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	server_strip_message->set_custom_minimum_size(Size2(300 * EDSCALE, 1));
	resources_section->add_note(server_strip_message);

	{
		LocalVector<StringName> resource_names;
		ClassDB::get_inheriters_from_class("Resource", resource_names);

		PackedStringArray strippable;
		for (const StringName &resource_name : resource_names) {
			if (ClassDB::has_method(resource_name, "create_placeholder", true)) {
				strippable.push_back(resource_name);
			}
		}
		strippable.sort();

		String message = TTRC("\"Strip Visuals\" will replace the following resources with placeholders:") + String(" ");
		message += String(", ").join(strippable);
		server_strip_message->set_text(message);
	}

	include_filters = memnew(LineEdit);
	include_filters->set_accessibility_name(TTRC("Include Filters"));
	resources_section->add_option(
			TTRC("Filters to export non-resource files/folders\n(comma-separated, e.g: *.cfg, *.txt, docs/*)"),
			include_filters);
	include_filters->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_filter_changed));

	exclude_filters = memnew(LineEdit);
	exclude_filters->set_accessibility_name(TTRC("Exclude Filters"));
	resources_section->add_option(
			TTRC("Filters to exclude files/folders from project\n(comma-separated, e.g: *.cfg, *.txt, docs/*)"),
			exclude_filters);
	exclude_filters->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_filter_changed));

	// Patching.

	patching_section = page->add_section("patching", TTRC("Patching"));

	patch_delta_encoding = memnew(CheckButton);
	patch_delta_encoding->connect(SceneStringName(toggled), callable_mp(this, &ProjectExportDialog::_patch_delta_encoding_changed));
	patch_delta_encoding->set_text(TTRC("Enable Delta Encoding"));
	patch_delta_encoding->set_tooltip_text(TTRC("If checked, any change to a file already present in the base packs will be exported as the difference between the old file and the new file.\n"
												"Enabling this comes at the cost of longer export times as well as longer load times for patched resources."));
	patching_section->add_control(patch_delta_encoding, { TTRC("Enable Delta Encoding") });

	patch_delta_zstd_level = memnew(SpinBox);
	patch_delta_zstd_level->set_min(ZSTD_minCLevel());
	patch_delta_zstd_level->set_max(ZSTD_maxCLevel());
	patch_delta_zstd_level->set_step(1);
	patch_delta_zstd_level->set_tooltip_text(
			vformat(TTR("The Zstandard compression level to use when generating delta-encoded patches.\n"
						"Higher positive levels will reduce patch sizes, at the cost of longer export time, but do not affect the time it takes to apply patches.\n"
						"Negative levels will reduce the time it takes to apply patches, at the cost of worse compression.\n"
						"Levels above 19 require more memory both during export and when applying patches, usually for very little benefit.\n"
						"Level 0 will cause Zstandard to use its default compression level, which is currently level %d."),
					ZSTD_CLEVEL_DEFAULT));
	patch_delta_zstd_level->connect(SceneStringName(value_changed), callable_mp(this, &ProjectExportDialog::_patch_delta_zstd_level_changed));
	patching_section->add_option(TTRC("Delta Encoding Compression Level"), patch_delta_zstd_level);

	patch_delta_min_reduction = memnew(SpinBox);
	patch_delta_min_reduction->set_min(0.0);
	patch_delta_min_reduction->set_max(100.0);
	patch_delta_min_reduction->set_step(1.0);
	patch_delta_min_reduction->set_format("%s%%");
	patch_delta_min_reduction->set_tooltip_text(TTRC("How much smaller, when compared to the new file, a delta-encoded patch needs to be for it to be exported.\n"
													 "If the patch is not at least this much smaller, the new file will be exported as-is."));
	patch_delta_min_reduction->connect(SceneStringName(value_changed), callable_mp(this, &ProjectExportDialog::_patch_delta_min_reduction_changed));
	patching_section->add_option(TTRC("Delta Encoding Minimum Size Reduction"), patch_delta_min_reduction);

	patch_delta_include_filter = memnew(LineEdit);
	patch_delta_include_filter->set_accessibility_name(TTRC("Delta Encoding Include Filters"));
	patch_delta_include_filter->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_patch_delta_include_filter_changed));
	patching_section->add_option(TTRC("Filters to include files/folders from being delta-encoded\n(comma-separated, e.g: *.gdc, scripts/*)"), patch_delta_include_filter);

	patch_delta_exclude_filter = memnew(LineEdit);
	patch_delta_exclude_filter->set_accessibility_name(TTRC("Delta Encoding Exclude Filters"));
	patch_delta_exclude_filter->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_patch_delta_exclude_filter_changed));
	patching_section->add_option(TTRC("Filters to exclude files/folders from being delta-encoded\n(comma-separated, e.g: *.ctex, textures/*)"), patch_delta_exclude_filter);

	patches = memnew(Tree);
	patches->set_custom_minimum_size(Size2(1, 100 * EDSCALE));
	patches->set_hide_root(true);
	patches->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	patches->set_theme_type_variation("TreeSecondary");
	patches->connect("button_clicked", callable_mp(this, &ProjectExportDialog::_patch_tree_button_clicked));
	patches->connect("item_edited", callable_mp(this, &ProjectExportDialog::_patch_tree_item_edited));
	SET_DRAG_FORWARDING_GCD(patches, ProjectExportDialog);
	patches->set_edit_checkbox_cell_only_when_checkbox_is_pressed(true);
	VBoxContainer *patches_row = patching_section->add_option(TTRC("Base Packs:"), patches);

	patch_dialog = memnew(EditorFileDialog);
	patch_dialog->add_filter("*.pck", TTRC("Godot Project Pack"));
	patch_dialog->add_filter("*.aab", TTRC("Android App Bundle"));
	patch_dialog->add_filter("*.apk", TTRC("Android Package"));
	patch_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	patch_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	patch_dialog->connect("file_selected", callable_mp(this, &ProjectExportDialog::_patch_file_selected));
	add_child(patch_dialog);

	patch_erase = memnew(ConfirmationDialog);
	patch_erase->set_ok_button_text(TTRC("Delete"));
	patch_erase->connect(SceneStringName(confirmed), callable_mp(this, &ProjectExportDialog::_patch_delete_confirmed));
	add_child(patch_erase);

	patch_add_btn = memnew(Button);
	patch_add_btn->set_text(TTRC("Add Pack"));
	patch_add_btn->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
	patch_add_btn->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_patch_add_pack_pressed));
	patches_row->add_child(patch_add_btn);

	// Feature tags.

	features_section = page->add_section("features", TTRC("Features"));

	custom_features = memnew(LineEdit);
	custom_features->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_custom_features_changed));
	features_section->add_option(TTRC("Custom (comma-separated):"), custom_features);
	custom_feature_display = memnew(RichTextLabel);
	custom_feature_display->set_custom_minimum_size(Size2(1, 0));
	custom_feature_display->set_fit_content(true);
	features_section->add_option(TTRC("Feature List:"), custom_feature_display);

	// Encryption export parameters.

	encryption_section = page->add_section("encryption", TTRC("Encryption"));

	enc_pck = memnew(CheckButton);
	enc_pck->connect(SceneStringName(toggled), callable_mp(this, &ProjectExportDialog::_enc_pck_changed));
	enc_pck->set_text(TTRC("Encrypt Exported PCK"));
	encryption_section->add_control(enc_pck, { TTRC("Encrypt Exported PCK") });

	enc_directory = memnew(CheckButton);
	enc_directory->connect(SceneStringName(toggled), callable_mp(this, &ProjectExportDialog::_enc_directory_changed));
	enc_directory->set_text(TTRC("Encrypt Index (File Names and Info)"));
	encryption_section->add_control(enc_directory, { TTRC("Encrypt Index (File Names and Info)") });

	enc_in_filters = memnew(LineEdit);
	enc_in_filters->set_accessibility_name(TTRC("Include Filters"));
	enc_in_filters->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_enc_filters_changed));
	encryption_section->add_option(
			TTRC("Filters to include files/folders\n(comma-separated, e.g: *.tscn, *.tres, scenes/*)"),
			enc_in_filters);

	enc_ex_filters = memnew(LineEdit);
	enc_ex_filters->set_accessibility_name(TTRC("Exclude Filters"));
	enc_ex_filters->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_enc_filters_changed));
	encryption_section->add_option(
			TTRC("Filters to exclude files/folders\n(comma-separated, e.g: *.ctex, *.import, music/*)"),
			enc_ex_filters);

	script_key = memnew(LineEdit);
	script_key->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	script_key->set_accessibility_name(TTRC("Encryption Key (256-bits as hexadecimal):"));
	script_key->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_script_encryption_key_changed));
	script_key->set_secret(true);

	show_script_key = memnew(Button);
	show_script_key->set_toggle_mode(true);
	show_script_key->connect(SceneStringName(toggled), callable_mp(this, &ProjectExportDialog::_script_encryption_key_visibility_changed));

	script_key_hb = memnew(HBoxContainer);
	script_key_hb->add_child(script_key);
	script_key_hb->add_child(show_script_key);

	script_key_error = memnew(Label);
	script_key_error->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	encryption_section->add_option(TTRC("Encryption Key (256-bits as hexadecimal):"), script_key_hb)->add_child(script_key_error);

	seed_input = memnew(LineEdit);
	seed_input->set_accessibility_name(TTRC("Initialization vector seed"));
	seed_input->connect(SceneStringName(text_changed), callable_mp(this, &ProjectExportDialog::_seed_input_changed));
	encryption_section->add_option(TTRC("Initialization vector seed"), seed_input);

	Label *sec_info = memnew(Label);
	sec_info->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	sec_info->set_text(TTRC("Note: Encryption key needs to be stored in the binary,\nyou need to build the export templates from source."));
	encryption_section->add_note(sec_info);

	LinkButton *sec_more_info = memnew(LinkButton);
	sec_more_info->set_text(TTRC("More Info..."));
	sec_more_info->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_open_key_help_link));
	encryption_section->add_note(sec_more_info);

	// Script export parameters.

	scripts_section = page->add_section("scripts", TTRC("Scripts"));

	script_mode = memnew(OptionButton);
	script_mode->set_accessibility_name(TTRC("GDScript Export Mode:"));
	scripts_section->add_option(TTRC("GDScript Export Mode:"), script_mode);
	script_mode->add_item(TTRC("Text (easier debugging)"), (int)EditorExportPreset::MODE_SCRIPT_TEXT);
	script_mode->add_item(TTRC("Binary tokens (faster loading)"), (int)EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS);
	script_mode->add_item(TTRC("Compressed binary tokens (smaller files)"), (int)EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS_COMPRESSED);
	script_mode->connect(SceneStringName(item_selected), callable_mp(this, &ProjectExportDialog::_script_export_mode_changed));

	// Disable by default.
	duplicate_preset->set_disabled(true);
	delete_preset->set_disabled(true);
	script_key_error->hide();

	// Shown when no presets are present.

	empty_view = memnew(VBoxContainer);
	empty_view->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	empty_view->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	empty_view->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	empty_view->add_theme_constant_override("separation", 12 * EDSCALE);
	empty_view->hide();
	main_split->add_child(empty_view);

	Label *empty_title = memnew(Label(TTRC("No export preset yet")));
	empty_title->set_theme_type_variation("HeaderMedium");
	empty_title->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	empty_title->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_view->add_child(empty_title);

	Label *empty_text = memnew(Label(TTRC("A preset says for which platform, and with which options, your game is exported.")));
	empty_text->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	empty_text->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_text->set_custom_minimum_size(Size2(240 * EDSCALE, 0)); // Without it the text is as high as it has letters.
	empty_view->add_child(empty_text);

	first_preset_button = memnew(Button(TTRC("Add Preset...")));
	first_preset_button->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
	first_preset_button->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_first_preset_pressed));
	empty_view->add_child(first_preset_button);

	first_preset_menu = memnew(PopupMenu);
	first_preset_menu->connect(SceneStringName(id_pressed), callable_mp(this, &ProjectExportDialog::_add_preset));
	first_preset_button->add_child(first_preset_menu);

	Label *empty_steps = memnew(Label(TTRC("1. Add a preset for your platform.\n2. Solve what stands in red on top, if something is missing.\n3. Press Export Project.")));
	empty_steps->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	empty_steps->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
	empty_view->add_child(empty_steps);

	// Deletion dialog.

	delete_confirm = memnew(ConfirmationDialog);
	add_child(delete_confirm);
	delete_confirm->set_ok_button_text(TTRC("Delete"));
	delete_confirm->connect(SceneStringName(confirmed), callable_mp(this, &ProjectExportDialog::_delete_preset_confirm));

	// Export buttons, dialogs and errors.

	set_cancel_button_text(TTRC("Close"));
	set_ok_button_text(TTRC("Export PCK/ZIP..."));
	get_ok_button()->set_tooltip_text(TTRC("Export the project resources as a PCK or ZIP package. This is not a playable build, only the project data without a Godot executable."));
	get_ok_button()->set_disabled(true);

	export_button = add_button(TTRC("Export Project..."), !DisplayServer::get_singleton()->get_swap_cancel_ok(), "export");
	export_button->set_tooltip_text(TTRC("Export the project as a playable build (Godot executable and project data) for the selected preset."));
	export_button->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_export_project));
	// Disable initially before we select a valid preset.
	export_button->set_disabled(true);

	export_all_dialog = memnew(ConfirmationDialog);
	export_all_dialog->set_flag(Window::FLAG_RESIZE_DISABLED, true);
	add_child(export_all_dialog);
	export_all_dialog->set_title(TTRC("Export All"));
	export_all_dialog->set_text(TTRC("Choose an export mode:"));
	export_all_dialog->get_ok_button()->hide();
	export_all_dialog->add_button(TTRC("Debug"), true, "debug");
	export_all_dialog->add_button(TTRC("Release"), true, "release");
	export_all_dialog->connect("custom_action", callable_mp(this, &ProjectExportDialog::_export_all_dialog_action));

	export_all_button = add_button(TTRC("Export All..."), !DisplayServer::get_singleton()->get_swap_cancel_ok(), "export");
	export_all_button->connect(SceneStringName(pressed), callable_mp(this, &ProjectExportDialog::_export_all_dialog));
	export_all_button->set_disabled(true);

	export_pck_zip = memnew(EditorFileDialog);
	export_pck_zip->add_filter("*.zip", TTRC("ZIP File"));
	export_pck_zip->add_filter("*.pck", TTRC("Godot Project Pack"));
	export_pck_zip->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	export_pck_zip->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	add_child(export_pck_zip);
	export_pck_zip->connect("file_selected", callable_mp(this, &ProjectExportDialog::_export_pck_zip_selected));

	// Result of an export.

	result_dialog = memnew(AcceptDialog);
	result_dialog->set_title(TTRC("Project Export"));
	result_dialog_log = memnew(RichTextLabel);
	result_dialog_log->set_custom_minimum_size(Size2(300, 80) * EDSCALE);
	result_dialog->add_child(result_dialog_log);

	run_exported_button = result_dialog->add_button(TTRC("Run in Browser"), true, "run");
#if defined(WINDOWS_ENABLED)
	show_exported_button = result_dialog->add_button(TTRC("Show in File Explorer"), true, "show");
#elif defined(MACOS_ENABLED)
	show_exported_button = result_dialog->add_button(TTRC("Show in Finder"), true, "show");
#else
	show_exported_button = result_dialog->add_button(TTRC("Show in File Manager"), true, "show");
#endif
	result_dialog->connect("custom_action", callable_mp(this, &ProjectExportDialog::_result_dialog_action));
	main_vb->add_child(result_dialog);
	result_dialog->hide();

#ifndef ANDROID_ENABLED
	android_sdk_manager = memnew(AndroidSDKManager);
	add_child(android_sdk_manager);
	android_sdk_manager->connect("java_sdk_installed", callable_mp(this, &ProjectExportDialog::_queue_check));
	android_sdk_manager->connect("android_sdk_installed", callable_mp(this, &ProjectExportDialog::_queue_check));
#endif

	// Export project file dialog.

	export_project = memnew(EditorFileDialog);
	export_project->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	add_child(export_project);
	export_project->connect("file_selected", callable_mp(this, &ProjectExportDialog::_export_project_to_path));

	export_project->add_option(TTRC("Export With Debug"), Vector<String>(), EditorSettings::get_singleton()->get_project_metadata("export_options", "export_debug", true));
	export_pck_zip->add_option(TTRC("Export With Debug"), Vector<String>(), EditorSettings::get_singleton()->get_project_metadata("export_options", "export_debug", true));
	export_pck_zip->add_option(TTRC("Export As Patch"), Vector<String>(), EditorSettings::get_singleton()->get_project_metadata("export_options", "export_as_patch", true));

	set_hide_on_ok(false);

	default_filename = EditorSettings::get_singleton()->get_project_metadata("export_options", "default_filename", "");
	// If no default set, use project name
	if (default_filename.is_empty()) {
		// If no project name defined, use a sane default
		default_filename = GLOBAL_GET("application/config/name");
		if (default_filename.is_empty()) {
			default_filename = "UnnamedProject";
		}
	}
}
