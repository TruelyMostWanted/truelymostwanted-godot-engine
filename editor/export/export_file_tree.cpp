/**************************************************************************/
/*  export_file_tree.cpp                                                  */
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

#include "export_file_tree.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box.h"

void ExportFileTree::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &ExportFileTree::_filesystem_changed));
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (outdated && is_visible_in_tree()) {
				_fill();
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			files_filter->set_right_icon(get_editor_theme_icon(SNAME("Search")));
			_update_height();
		} break;
	}
}

void ExportFileTree::_bind_methods() {
	ADD_SIGNAL(MethodInfo("files_changed"));
}

void ExportFileTree::edit(const Ref<EditorExportPreset> &p_preset, bool p_force) {
	const EditorExportPreset::ExportFilter mode = p_preset.is_valid() ? p_preset->get_export_filter() : EditorExportPreset::EXPORT_ALL_RESOURCES;
	if (!p_force && preset == p_preset && shown_mode == mode) {
		return;
	}
	preset = p_preset;
	shown_mode = mode;
	_fill();
}

void ExportFileTree::_filesystem_changed() {
	outdated = true;
	if (is_visible_in_tree()) {
		_fill();
	}
}

void ExportFileTree::_fill() {
	outdated = false;
	files->clear();
	if (preset.is_null() || shown_mode == EditorExportPreset::EXPORT_ALL_RESOURCES) {
		return;
	}

	const bool customized = shown_mode == EditorExportPreset::EXPORT_CUSTOMIZED;
	files->set_columns(customized ? 2 : 1);
	if (customized) {
		files->set_column_expand(1, false);
		files->set_column_custom_minimum_width(1, 200 * EDSCALE);
		heading->set_text(TTRC("Resources to override export behavior:"));
	} else {
		heading->set_text(shown_mode == EditorExportPreset::EXCLUDE_SELECTED_RESOURCES ? TTRC("Resources to exclude:") : TTRC("Resources to export:"));
	}

	TreeItem *top = files->create_item();
	_fill_folder(EditorFileSystem::get_singleton()->get_filesystem(), top);
	if (customized) {
		_propagate_file_mode(top, EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED);
	}
	_filter_changed();
}

bool ExportFileTree::_fill_folder(EditorFileSystemDirectory *p_dir, TreeItem *p_item) {
	const bool customized = shown_mode == EditorExportPreset::EXPORT_CUSTOMIZED;
	p_item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
	p_item->set_icon(0, get_theme_icon(SNAME("folder"), SNAME("FileDialog")));
	p_item->set_text(0, p_dir->get_parent() ? p_dir->get_name() + "/" : String("res://"));
	p_item->set_editable(0, true);
	p_item->set_metadata(0, p_dir->get_path());
	if (customized) {
		_setup_file_mode(p_item, preset->get_file_export_mode(p_dir->get_path()));
	}

	bool used = false;
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		TreeItem *folder = files->create_item(p_item);
		if (_fill_folder(p_dir->get_subdir(i), folder)) {
			used = true;
		} else {
			memdelete(folder);
		}
	}

	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String type = p_dir->get_file_type(i);
		if (shown_mode == EditorExportPreset::EXPORT_SELECTED_SCENES && type != "PackedScene") {
			continue;
		}
		if (type == "TextFile" || type == "OtherFile") {
			continue;
		}

		const String path = p_dir->get_file_path(i);
		TreeItem *file = files->create_item(p_item);
		file->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		file->set_text(0, p_dir->get_file(i));
		Ref<Texture2D> file_icon;
		if (!type.is_empty()) {
			file_icon = EditorNode::get_singleton()->get_class_icon(type);
		}
		file->set_icon(0, file_icon.is_valid() ? file_icon : get_editor_theme_icon(SNAME("File")));
		file->set_editable(0, true);
		file->set_metadata(0, path);

		if (customized) {
			_setup_file_mode(file, preset->get_file_export_mode(path));
		} else {
			file->set_checked(0, preset->has_export_file(path));
			file->propagate_check(0, false);
		}
		used = true;
	}
	return used;
}

void ExportFileTree::_setup_file_mode(TreeItem *p_item, EditorExportPreset::FileExportMode p_mode) {
	const bool customized = p_mode != EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED;
	p_item->set_checked(0, customized);
	p_item->set_cell_mode(1, customized ? TreeItem::CELL_MODE_CUSTOM : TreeItem::CELL_MODE_STRING);
	p_item->set_editable(1, customized);
	p_item->set_selectable(1, customized);
	if (customized) {
		p_item->clear_custom_color(1);
	} else {
		p_item->set_custom_color(1, get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
	}
	p_item->set_metadata(1, p_mode);
}

void ExportFileTree::_propagate_file_mode(TreeItem *p_item, EditorExportPreset::FileExportMode p_inherited_mode) {
	EditorExportPreset::FileExportMode mode = (EditorExportPreset::FileExportMode)(int)p_item->get_metadata(1);
	const bool inherited = mode == EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED;
	if (inherited) {
		mode = p_inherited_mode;
	}

	String mode_text;
	if (mode != EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED) {
		mode_text = file_mode_popup->get_item_text(file_mode_popup->get_item_index(mode));
		if (inherited) {
			mode_text += " " + TTR("(Inherited)");
		}
	}
	p_item->set_text(1, mode_text);

	for (TreeItem *child = p_item->get_first_child(); child; child = child->get_next()) {
		_propagate_file_mode(child, mode);
	}
}

void ExportFileTree::_check_shown_files(TreeItem *p_folder, bool p_checked) {
	for (TreeItem *child = p_folder->get_first_child(); child; child = child->get_next()) {
		if (!child->is_visible()) {
			continue;
		}
		if (String(child->get_metadata(0)).ends_with("/")) {
			_check_shown_files(child, p_checked);
		} else if (child->is_checked(0) != p_checked) {
			child->set_checked(0, p_checked);
			child->propagate_check(0);
		}
	}
}

TreeItem *ExportFileTree::_get_first_file(TreeItem *p_folder) {
	TreeItem *item = p_folder;
	while (item && String(item->get_metadata(0)).ends_with("/")) {
		item = item->get_first_child(); // An empty folder is not in the tree.
	}
	return item;
}

void ExportFileTree::_item_edited() {
	TreeItem *item = files->get_edited();
	if (preset.is_null() || !item) {
		return;
	}
	const String path = item->get_metadata(0);

	if (shown_mode == EditorExportPreset::EXPORT_CUSTOMIZED) {
		EditorExportPreset::FileExportMode mode = EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED;
		if (item->is_checked(0)) {
			mode = preset->get_file_export_mode(path, EditorExportPreset::MODE_FILE_STRIP);
		}
		preset->set_file_export_mode(path, mode);
		_setup_file_mode(item, mode);
		_propagate_file_mode(files->get_root(), EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED);
	} else if (path.ends_with("/") && !files_filter->get_text().is_empty()) {
		// A folder stands for the files that are shown. What the filter hides stays as it is.
		_check_shown_files(item, item->is_checked(0));
		TreeItem *file = _get_first_file(item);
		if (file) {
			file->propagate_check(0, false); // The folder itself shows again whether all of its files are checked.
		}
	} else {
		item->propagate_check(0);
	}
	emit_signal(SNAME("files_changed"));
}

void ExportFileTree::_item_checked(Object *p_item, int p_column) {
	const TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (preset.is_null() || !item) {
		return;
	}
	const String path = item->get_metadata(0);
	if (path.ends_with("/")) {
		return;
	}
	if (item->is_checked(0)) {
		preset->add_export_file(path);
	} else {
		preset->remove_export_file(path);
	}
}

void ExportFileTree::_mode_popup_requested(bool p_arrow_clicked) {
	const Window *parent_window = get_window();
	Rect2 bounds = files->get_custom_popup_rect();
	bounds.position += parent_window->get_global_canvas_transform().get_origin();
	bounds.size *= parent_window->get_global_canvas_transform().get_scale();
	if (!parent_window->is_embedding_subwindows()) {
		bounds.position += parent_window->get_position();
	}
	file_mode_popup->popup(bounds);
}

void ExportFileTree::_mode_selected(int p_id) {
	TreeItem *item = files->get_edited();
	if (preset.is_null() || !item) {
		return;
	}
	const EditorExportPreset::FileExportMode mode = (EditorExportPreset::FileExportMode)p_id;
	preset->set_file_export_mode(item->get_metadata(0), mode);
	item->set_metadata(1, mode);
	_propagate_file_mode(files->get_root(), EditorExportPreset::MODE_FILE_NOT_CUSTOMIZED);
	emit_signal(SNAME("files_changed"));
}

void ExportFileTree::_filter_changed() {
	if (files->get_root()) {
		_filter_item(files->get_root(), files_filter->get_text().strip_edges());
		files->get_root()->set_visible(true);
	}
}

bool ExportFileTree::_filter_item(TreeItem *p_item, const String &p_words) {
	bool found = p_words.is_empty() || (!String(p_item->get_metadata(0)).ends_with("/") && p_item->get_text(0).containsn(p_words));
	for (TreeItem *child = p_item->get_first_child(); child; child = child->get_next()) {
		found = _filter_item(child, p_words) || found;
	}
	p_item->set_visible(found);
	if (found && !p_words.is_empty()) {
		p_item->set_collapsed(false);
	}
	return found;
}

int ExportFileTree::_get_row_height() const {
	const Ref<Font> font = files->get_theme_font(SceneStringName(font));
	const int font_height = font.is_valid() ? font->get_height(files->get_theme_font_size(SceneStringName(font_size))) : 0;
	return MAX(font_height, 16 * EDSCALE) + files->get_theme_constant(SNAME("v_separation")) + files->get_theme_constant(SNAME("inner_item_margin_top")) + files->get_theme_constant(SNAME("inner_item_margin_bottom"));
}

void ExportFileTree::_update_height() {
	int height = files_height * EDSCALE;
	if (files_height == 0 && is_inside_tree()) {
		height = 12 * _get_row_height() + files->get_theme_stylebox(SceneStringName(panel))->get_minimum_size().height;
	}
	files->set_custom_minimum_size(Size2(1, height));
}

void ExportFileTree::_set_height(int p_height) {
	files_height = MAX(3 * _get_row_height(), p_height) / EDSCALE;
	_update_height();
}

void ExportFileTree::_handle_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	int steps = 0;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		dragging = button->is_pressed();
		drag_offset = files->get_size().height - button->get_global_position().y;
		height_handle->accept_event();
	} else if (motion.is_valid() && dragging) {
		_set_height(motion->get_global_position().y + drag_offset);
		height_handle->accept_event();
	} else if (p_event->is_action_pressed(SNAME("ui_down"), true, true)) {
		steps = 1;
	} else if (p_event->is_action_pressed(SNAME("ui_up"), true, true)) {
		steps = -1;
	}

	if (steps != 0) {
		_set_height(files->get_size().height + steps * _get_row_height());
		height_handle->accept_event();
	}
	if (steps != 0 || (button.is_valid() && !dragging)) {
		EditorSettings::get_singleton()->set_project_metadata("export_window", "files_height", files_height);
	}
}

void ExportFileTree::_handle_draw() {
	const Size2 area = height_handle->get_size();
	const float width = 64 * EDSCALE;
	const float thickness = 2 * EDSCALE;
	const Color color = get_theme_color(height_handle->has_focus(true) ? SNAME("accent_color") : SNAME("font_disabled_color"), EditorStringName(Editor));
	height_handle->draw_rect(Rect2((area.width - width) * 0.5, (area.height - thickness) * 0.5, width, thickness), color);
}

ExportFileTree::ExportFileTree() {
	files_height = EditorSettings::get_singleton()->get_project_metadata("export_window", "files_height", 0);

	heading = memnew(Label);
	heading->set_theme_type_variation("HeaderSmall");
	heading->set_text(TTRC("Resources to export:"));
	add_child(heading);

	files_filter = memnew(LineEdit);
	files_filter->set_placeholder(TTRC("Filter Files"));
	files_filter->set_accessibility_name(TTRC("Filter Files"));
	files_filter->set_clear_button_enabled(true);
	files_filter->connect(SceneStringName(text_changed), callable_mp(this, &ExportFileTree::_filter_changed).unbind(1));
	add_child(files_filter);

	files = memnew(Tree);
	files->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	files->set_theme_type_variation("TreeSecondary");
	files->connect("item_edited", callable_mp(this, &ExportFileTree::_item_edited));
	files->connect("check_propagated_to_item", callable_mp(this, &ExportFileTree::_item_checked));
	files->connect("custom_popup_edited", callable_mp(this, &ExportFileTree::_mode_popup_requested));
	add_child(files);

	height_handle = memnew(Control);
	height_handle->set_custom_minimum_size(Size2(0, 12 * EDSCALE));
	height_handle->set_default_cursor_shape(CURSOR_VSIZE);
	height_handle->set_focus_mode(FOCUS_ALL);
	height_handle->set_accessibility_name(TTRC("Height of the Files"));
	height_handle->set_tooltip_text(TTRC("Drag to change the height of the list."));
	height_handle->connect(SceneStringName(gui_input), callable_mp(this, &ExportFileTree::_handle_gui_input));
	height_handle->connect(SceneStringName(draw), callable_mp(this, &ExportFileTree::_handle_draw));
	height_handle->connect(SceneStringName(focus_entered), callable_mp((CanvasItem *)height_handle, &CanvasItem::queue_redraw));
	height_handle->connect(SceneStringName(focus_exited), callable_mp((CanvasItem *)height_handle, &CanvasItem::queue_redraw));
	add_child(height_handle);

	file_mode_popup = memnew(PopupMenu);
	file_mode_popup->add_item(TTRC("Strip Visuals"), EditorExportPreset::MODE_FILE_STRIP);
	file_mode_popup->add_item(TTRC("Keep"), EditorExportPreset::MODE_FILE_KEEP);
	file_mode_popup->add_item(TTRC("Remove"), EditorExportPreset::MODE_FILE_REMOVE);
	file_mode_popup->connect(SceneStringName(id_pressed), callable_mp(this, &ExportFileTree::_mode_selected));
	add_child(file_mode_popup);
}
