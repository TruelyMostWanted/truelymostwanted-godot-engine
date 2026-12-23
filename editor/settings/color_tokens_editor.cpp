/**************************************************************************/
/*  color_tokens_editor.cpp                                               */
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

#include "color_tokens_editor.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/color_tokens/color_token_server.h"

static bool is_common_token(const StringName &p_token) {
	return ColorTokens::create_default()->has_token(p_token);
}

String ColorTokensEditor::get_name_error(const Ref<ColorTokens> &p_tokens, const String &p_name) {
	if (!p_name.is_valid_ascii_identifier()) {
		return TTR("A name has only letters, digits and \"_\", and does not start with a digit.");
	}
	if (p_tokens.is_valid() && p_tokens->has_token(p_name)) {
		return vformat(TTR("The name \"%s\" exists already."), p_name);
	}
	return String();
}

Array ColorTokensEditor::get_token_colors(const Ref<ColorTokens> &p_tokens) {
	ERR_FAIL_COND_V(p_tokens.is_null(), Array());
	Array colors;
	colors.push_back(p_tokens->get_light());
	colors.push_back(p_tokens->get_dark());
	colors.push_back(p_tokens->get_high_contrast_light());
	colors.push_back(p_tokens->get_high_contrast_dark());
	return colors;
}

void ColorTokensEditor::set_token_colors(const Ref<ColorTokens> &p_tokens, const Array &p_colors) {
	ERR_FAIL_COND(p_tokens.is_null());
	ERR_FAIL_COND(p_colors.size() != ColorTokens::APPEARANCE_MAX);
	// Without names first: a name that is known keeps its place, one that comes back would land at the end.
	const TypedDictionary<StringName, Color> no_colors;
	p_tokens->set_light(no_colors);
	p_tokens->set_dark(no_colors);
	p_tokens->set_high_contrast_light(no_colors);
	p_tokens->set_high_contrast_dark(no_colors);

	p_tokens->set_light(p_colors[ColorTokens::APPEARANCE_LIGHT]);
	p_tokens->set_dark(p_colors[ColorTokens::APPEARANCE_DARK]);
	p_tokens->set_high_contrast_light(p_colors[ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT]);
	p_tokens->set_high_contrast_dark(p_colors[ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK]);
}

bool ColorTokensEditor::has_automatic_color(const Ref<ColorTokens> &p_tokens, const StringName &p_token, ColorTokens::Appearance p_appearance) {
	return p_tokens->has_color(p_token, p_appearance) || p_tokens->has_color(p_token, ColorTokens::APPEARANCE_LIGHT) || p_tokens->has_color(p_token, ColorTokens::APPEARANCE_DARK) || is_common_token(p_token);
}

// In the order of ColorTokens::get_color().
String ColorTokensEditor::get_automatic_reason(const Ref<ColorTokens> &p_tokens, const StringName &p_token, ColorTokens::Appearance p_appearance) {
	if (!has_automatic_color(p_tokens, p_token, p_appearance)) {
		return TTR("This name has no color for light or dark.");
	}
	const bool is_light = p_appearance == ColorTokens::APPEARANCE_LIGHT || p_appearance == ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT;
	if (p_appearance == ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT || p_appearance == ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) {
		if (!ColorTokens::get_scheme_role(p_token).is_empty()) {
			return TTR("From the high contrast colors of the engine.");
		}
		if (p_tokens->has_color(p_token, is_light ? ColorTokens::APPEARANCE_LIGHT : ColorTokens::APPEARANCE_DARK)) {
			return is_light ? TTR("From the column Light.") : TTR("From the column Dark.");
		}
	}
	if (is_common_token(p_token)) {
		return TTR("The default color of this name.");
	}
	return is_light ? TTR("From the column Dark.") : TTR("From the column Light.");
}

/////////////////////////////////////////////////////////////////////////////
// The file.

void ColorTokensEditor::update_tokens() {
	const String path = ResourceUID::ensure_path(ProjectSettings::get_singleton()->get_setting(ColorTokenServer::SETTING_TOKENS));
	Ref<ColorTokens> found;
	// Not ResourceLoader::exists(): that is also true for a deleted file that is still in the cache.
	if (!path.is_empty() && FileAccess::exists(path)) {
		found = ResourceLoader::load(path);
	}

	if (found == tokens && path == tokens_path) {
		return; // Keeps what is being typed into the fields.
	}
	if (found != tokens) {
		picker_popup->hide(); // Its color belongs to the old file.
		const Callable update = callable_mp(this, &ColorTokensEditor::_queue_update_table);
		if (tokens.is_valid()) {
			tokens->disconnect_changed(update);
		}
		tokens = found;
		if (tokens.is_valid()) {
			tokens->connect_changed(update);
		}
		if (ColorTokenServer::get_singleton()) {
			ColorTokenServer::get_singleton()->set_tokens(tokens); // It reads the setting only at the start.
		}
		_queue_update_table();
	}
	tokens_path = path;
	_update_look();
}

void ColorTokensEditor::save_tokens() {
	for (const Ref<ColorTokens> &changed : unsaved_tokens) {
		const String path = changed->get_path();
		if (!FileAccess::exists(path)) {
			continue; // Deleted in the meantime, saving would bring it back.
		}
		const Error err = ResourceSaver::save(changed, path);
		if (err != OK) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("Cannot save \"%s\": %s."), path, error_names[err]));
		}
	}
	unsaved_tokens.clear();
}

void ColorTokensEditor::_popup_file_dialog(bool p_create) {
	file_dialog->set_file_mode(p_create ? FileDialog::FILE_MODE_SAVE_FILE : FileDialog::FILE_MODE_OPEN_FILE);
	if (p_create) {
		file_dialog->set_current_path("res://color_tokens.tres");
	}
	file_dialog->popup_file_dialog();
}

void ColorTokensEditor::_file_selected(const String &p_path) {
	if (file_dialog->get_file_mode() == FileDialog::FILE_MODE_OPEN_FILE) {
		_choose_path(p_path);
		return;
	}

	const Ref<ColorTokens> created = ColorTokens::create_default();
	const Error err = ResourceSaver::save(created, p_path);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Cannot save \"%s\": %s."), p_path, error_names[err]));
		return;
	}
	created->set_path(p_path, true); // The chosen file can replace one that is loaded.
	EditorFileSystem::get_singleton()->update_file(p_path);
	_commit_path(p_path, TTR("Create Color Tokens"));
}

void ColorTokensEditor::_choose_path(const String &p_path) {
	const String path = p_path.strip_edges();
	if (path == tokens_path) {
		_update_look();
		return;
	}
	if (FileAccess::exists(path) && !ClassDB::is_parent_class(ResourceLoader::get_resource_type(path), ColorTokens::get_class_static())) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("The file \"%s\" is not a ColorTokens resource."), path));
		_update_look(); // The field shows the old path again.
		return;
	}
	_commit_path(path, TTR("Set Color Tokens"));
}

void ColorTokensEditor::_commit_path(const String &p_path, const String &p_action) {
	ProjectSettings *project_settings = ProjectSettings::get_singleton();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, project_settings);
	undo_redo->add_do_property(project_settings, ColorTokenServer::SETTING_TOKENS, p_path);
	undo_redo->add_undo_property(project_settings, ColorTokenServer::SETTING_TOKENS, project_settings->get_setting(ColorTokenServer::SETTING_TOKENS));
	undo_redo->add_do_method(this, "update_tokens");
	undo_redo->add_undo_method(this, "update_tokens");
	undo_redo->add_do_method(this, "emit_signal", "colors_changed");
	undo_redo->add_undo_method(this, "emit_signal", "colors_changed");
	undo_redo->commit_action();
}

/////////////////////////////////////////////////////////////////////////////
// The names.

void ColorTokensEditor::_commit_tokens(const Ref<ColorTokens> &p_changed, const String &p_action) {
	_commit_colors(get_token_colors(tokens), get_token_colors(p_changed), p_action);
}

void ColorTokensEditor::_commit_colors(const Array &p_before, const Array &p_after, const String &p_action) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, ProjectSettings::get_singleton());
	undo_redo->add_do_method(this, "_apply_token_colors", tokens, p_after);
	undo_redo->add_undo_method(this, "_apply_token_colors", tokens, p_before);
	undo_redo->commit_action();
}

void ColorTokensEditor::_apply_token_colors(const Ref<ColorTokens> &p_tokens, const Array &p_colors) {
	set_token_colors(p_tokens, p_colors);
	if (!unsaved_tokens.has(p_tokens)) {
		unsaved_tokens.push_back(p_tokens);
	}
	emit_signal(SNAME("colors_changed"));
}

void ColorTokensEditor::_add_token() {
	ERR_FAIL_COND(tokens.is_null());
	const String token = new_name_edit->get_text().strip_edges();
	const String error = get_name_error(tokens, token);
	_set_error(new_name_error, error);
	_set_error_border(new_name_edit, !error.is_empty());
	if (!error.is_empty()) {
		new_name_edit->grab_focus();
		return;
	}

	const Ref<ColorTokens> changed = tokens->duplicate();
	const Color forgotten_color = Color(1, 0, 1); // Magenta, so nobody forgets to choose one.
	changed->set_color(token, ColorTokens::APPEARANCE_LIGHT, forgotten_color);
	changed->set_color(token, ColorTokens::APPEARANCE_DARK, forgotten_color);
	selected_token = token;
	new_name_edit->clear();
	_commit_tokens(changed, TTR("Add Color Token"));
}

void ColorTokensEditor::_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	const TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || p_button != MouseButton::LEFT || p_id != BUTTON_REMOVE) {
		return;
	}
	const Ref<ColorTokens> changed = tokens->duplicate();
	changed->remove_token(item->get_metadata(0));
	_commit_tokens(changed, TTR("Remove Color Token"));
}

void ColorTokensEditor::_cell_selected() {
	const TreeItem *item = table->get_selected();
	if (item) {
		selected_token = item->get_metadata(0);
	}
}

void ColorTokensEditor::_item_activated() {
	if (table->get_selected_column() == 0) {
		_start_rename(table->get_selected());
	} else {
		_open_picker();
	}
}

void ColorTokensEditor::_table_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !table->get_selected()) {
		return;
	}
	if (key->get_keycode_with_modifiers() == Key::F2) {
		_start_rename(table->get_selected());
		table->accept_event();
	} else if (key->get_keycode_with_modifiers() == Key::KEY_DELETE) {
		_clear_selected_color();
		table->accept_event();
	}
}

/////////////////////////////////////////////////////////////////////////////
// The colors.

void ColorTokensEditor::_preview_pressed(int p_appearance) {
	ColorTokenServer::get_singleton()->set_preview(p_appearance);
}

void ColorTokensEditor::_cell_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	const TreeItem *item = table->get_selected();
	const int column = table->get_selected_column();
	if (!item || column < 1) {
		return;
	}
	if (p_button == MouseButton::LEFT) {
		callable_mp(this, &ColorTokensEditor::_open_picker).call_deferred(); // After the table has handled the click.
	} else if (p_button == MouseButton::RIGHT) {
		cell_menu->set_item_disabled(0, !tokens->has_color(item->get_metadata(0), ColorTokens::Appearance(column - 1)));
		cell_menu->set_position(table->get_screen_position() + p_position);
		cell_menu->reset_size();
		cell_menu->popup();
	}
}

void ColorTokensEditor::_draw_cell(Object *p_item, const Rect2 &p_rect, int p_column) {
	const TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || tokens.is_null()) {
		return;
	}
	const StringName token = item->get_metadata(0);
	if (!tokens->has_token(token)) {
		return; // The table is built again at the end of the frame.
	}
	const ColorTokens::Appearance appearance = ColorTokens::Appearance(p_column - 1);
	const bool is_own = tokens->has_color(token, appearance);
	const Color color = has_automatic_color(tokens, token, appearance) ? tokens->get_color(token, appearance) : Color(1, 0, 1);
	const RID ci = table->get_custom_drawing_canvas_item();
	const Rect2 cell = p_rect.grow(-Math::round(EDSCALE));

	Rect2 swatch = cell;
	if (!is_own) {
		cell_style->set_bg_color(get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));
		cell_style->set_border_color(Color(0, 0, 0, 0));
		cell_style->draw(ci, cell);

		const real_t swatch_size = MIN(Math::round(14 * EDSCALE), cell.size.height);
		const real_t margin = Math::round(6 * EDSCALE);
		const bool rtl = table->is_layout_rtl();
		swatch.size = Size2(swatch_size, swatch_size);
		swatch.position.x = rtl ? cell.get_end().x - margin - swatch_size : cell.position.x + margin;
		swatch.position.y = Math::floor(cell.get_center().y - swatch_size / 2);

		const Ref<Font> font = table->get_theme_font(SceneStringName(font));
		const int font_size = table->get_theme_font_size(SceneStringName(font_size));
		const real_t text_width = cell.size.width - swatch_size - margin * 3;
		const real_t text_x = rtl ? cell.position.x + margin : swatch.get_end().x + margin;
		const real_t text_y = cell.get_center().y + (font->get_ascent(font_size) - font->get_descent(font_size)) / 2;
		if (text_width > 0) {
			font->draw_string(ci, Point2(text_x, Math::floor(text_y)), TTR("Automatic"), rtl ? HORIZONTAL_ALIGNMENT_RIGHT : HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
		}
	}
	if (color.a < 1) {
		get_editor_theme_icon(SNAME("GuiMiniCheckerboard"))->draw_rect(ci, swatch, true);
	}
	cell_style->set_bg_color(color);
	cell_style->set_border_color(Color(get_theme_color(SceneStringName(font_color), EditorStringName(Editor)), 0.25)); // Black on black is seen too.
	cell_style->draw(ci, swatch);
}

void ColorTokensEditor::_open_picker() {
	TreeItem *item = table->get_selected();
	const int column = table->get_selected_column();
	if (!item || column < 1 || tokens.is_null() || picker_popup->is_visible()) {
		return;
	}
	const StringName token = item->get_metadata(0);
	const ColorTokens::Appearance appearance = ColorTokens::Appearance(column - 1);
	picker->set_pick_color(has_automatic_color(tokens, token, appearance) ? tokens->get_color(token, appearance) : Color(1, 0, 1));
	picker->set_old_color(picker->get_pick_color());
	picked_token = token;
	picked_appearance = appearance;
	colors_before_pick = get_token_colors(tokens);

	const Rect2 cell = table->get_item_rect(item, column);
	picker_popup->reset_size();
	picker_popup->popup(Rect2i(table->get_screen_position() + cell.position + Vector2(0, cell.size.height), picker_popup->get_size()));
	picker->set_focus_on_picker_shape();
}

// The open scenes follow while the color is dragged. The undo step comes when the picker closes.
void ColorTokensEditor::_color_picked(const Color &p_color) {
	if (!picked_token.is_empty() && tokens.is_valid()) {
		tokens->set_color(picked_token, picked_appearance, p_color);
	}
}

void ColorTokensEditor::_picker_hidden() {
	if (picked_token.is_empty()) {
		return;
	}
	picked_token = StringName();
	if (tokens.is_null()) {
		return;
	}
	if (picker_popup->get_hide_reason() == Popup::HIDE_REASON_CANCELED && Input::get_singleton()->is_action_just_pressed(SNAME("ui_cancel"))) {
		set_token_colors(tokens, colors_before_pick);
		return;
	}
	const Array colors = get_token_colors(tokens);
	if (colors != colors_before_pick) {
		_commit_colors(colors_before_pick, colors, TTR("Change Color of Token"));
	}
}

void ColorTokensEditor::_clear_selected_color() {
	const TreeItem *item = table->get_selected();
	const int column = table->get_selected_column();
	if (!item || column < 1 || tokens.is_null()) {
		return;
	}
	const StringName token = item->get_metadata(0);
	const ColorTokens::Appearance appearance = ColorTokens::Appearance(column - 1);
	if (!tokens->has_color(token, appearance)) {
		return;
	}
	const Ref<ColorTokens> changed = tokens->duplicate();
	changed->clear_color(token, appearance);
	_commit_tokens(changed, TTR("Clear Color of Token"));
}

/////////////////////////////////////////////////////////////////////////////
// Rename. Not the text field of Tree: that one closes before the name can be checked.

void ColorTokensEditor::_start_rename(TreeItem *p_item) {
	ERR_FAIL_NULL(p_item);
	table->scroll_to_item(p_item);
	renamed_token = p_item->get_metadata(0);
	rename_edit->set_text(renamed_token);
	_set_error_border(rename_edit, false);
	_place_rename_popup();
	rename_popup->popup();
	rename_edit->grab_focus();
	rename_edit->select_all();
}

// Also after every draw of the table, because the message can scroll it.
void ColorTokensEditor::_place_rename_popup() {
	if (renamed_token.is_empty() || !table->get_root()) {
		return;
	}
	for (TreeItem *item = table->get_root()->get_first_child(); item; item = item->get_next()) {
		if (item != rename_error_item && StringName(item->get_metadata(0)) == renamed_token) {
			Rect2 rect = table->get_item_rect(item, 0);
			const real_t height = MAX(rect.size.height, rename_edit->get_combined_minimum_size().height);
			rect.position.y -= Math::floor((height - rect.size.height) / 2);
			rect.size.height = height;
			rename_popup->set_position(table->get_screen_position() + rect.position);
			rename_popup->set_size(rect.size);
			return;
		}
	}
}

void ColorTokensEditor::_rename_submitted(const String &p_text) {
	const String error = p_text == String(renamed_token) ? String() : get_name_error(tokens, p_text);
	if (error.is_empty()) {
		_finish_rename();
		return;
	}

	_set_error_border(rename_edit, true);
	if (!rename_error_item) {
		TreeItem *item = table->get_root()->get_first_child();
		while (item && StringName(item->get_metadata(0)) != renamed_token) {
			item = item->get_next();
		}
		ERR_FAIL_NULL(item);
		rename_error_item = table->create_item(table->get_root(), item->get_index() + 1);
		for (int i = 0; i < table->get_columns(); i++) {
			rename_error_item->set_selectable(i, false);
		}
		rename_error_item->set_expand_right(0, true);
		rename_error_item->set_icon(0, get_editor_theme_icon(SNAME("StatusError")));
		rename_error_item->set_custom_color(0, get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	}
	rename_error_item->set_text(0, error);
	table->scroll_to_item(rename_error_item);
}

void ColorTokensEditor::_rename_popup_hidden() {
	if (renamed_token.is_empty()) {
		return; // Closed by _finish_rename().
	}
	if (rename_popup->get_hide_reason() == Popup::HIDE_REASON_CANCELED) {
		rename_edit->set_text(renamed_token);
	}
	_finish_rename(); // A click next to the field takes an allowed name, like in other tables.
}

void ColorTokensEditor::_finish_rename() {
	const StringName old_name = renamed_token;
	const String new_name = rename_edit->get_text();
	renamed_token = StringName();
	rename_popup->hide();
	if (rename_error_item) {
		memdelete(rename_error_item);
		rename_error_item = nullptr;
	}
	if (old_name.is_empty() || tokens.is_null() || !tokens->has_token(old_name) || !get_name_error(tokens, new_name).is_empty()) {
		return;
	}

	const Ref<ColorTokens> changed = tokens->duplicate();
	changed->rename_token(old_name, new_name);
	selected_token = new_name;
	_commit_tokens(changed, TTR("Rename Color Token"));
}

/////////////////////////////////////////////////////////////////////////////
// Display.

HBoxContainer *ColorTokensEditor::_create_error_row() {
	HBoxContainer *row = memnew(HBoxContainer);
	TextureRect *icon = memnew(TextureRect);
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	row->add_child(icon);
	Label *label = memnew(Label);
	label->set_focus_mode(FOCUS_ACCESSIBILITY);
	label->set_h_size_flags(SIZE_EXPAND_FILL);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_custom_minimum_size(Size2(300 * EDSCALE, 0)); // Without it a wrapping label makes the dialog very tall.
	label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	row->add_child(label);
	row->hide();
	return row;
}

void ColorTokensEditor::_set_error(HBoxContainer *p_row, const String &p_text) {
	TextureRect *icon = Object::cast_to<TextureRect>(p_row->get_child(0));
	Label *label = Object::cast_to<Label>(p_row->get_child(1));
	icon->set_texture(p_row->get_editor_theme_icon(SNAME("StatusError")));
	label->add_theme_color_override(SceneStringName(font_color), p_row->get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	label->set_text(p_text);
	p_row->set_visible(!p_text.is_empty());
}

void ColorTokensEditor::_set_error_border(LineEdit *p_edit, bool p_enabled) {
	p_edit->remove_theme_style_override(CoreStringName(normal));
	p_edit->remove_theme_style_override("focus");
	if (!p_enabled) {
		return;
	}
	const Ref<StyleBoxFlat> normal = p_edit->get_theme_stylebox(CoreStringName(normal));
	if (normal.is_null()) {
		return;
	}
	Ref<StyleBoxFlat> with_border = normal->duplicate();
	with_border->set_border_width_all(MAX(1, Math::round(EDSCALE)));
	with_border->set_border_color(p_edit->get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	p_edit->add_theme_style_override(CoreStringName(normal), with_border);
	p_edit->add_theme_style_override("focus", with_border);
}

void ColorTokensEditor::_clear_new_name_error() {
	_set_error(new_name_error, String());
	_set_error_border(new_name_edit, false);
}

void ColorTokensEditor::_update_look() {
	const bool is_missing = tokens.is_null() && !tokens_path.is_empty();
	if (path_edit->get_text() != tokens_path) {
		path_edit->set_text(tokens_path);
	}
	if (is_missing) {
		path_edit->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	} else {
		path_edit->remove_theme_color_override(SceneStringName(font_color));
	}
	_set_error(missing_row, is_missing ? vformat(TTR("The file \"%s\" was not found. The game uses the default colors."), tokens_path) : String());
	empty_box->set_visible(tokens_path.is_empty());
	table->set_visible(tokens.is_valid());
	new_name_row->set_visible(tokens.is_valid());
	preview_row->set_visible(tokens.is_valid());
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (server) {
		if (tokens.is_null()) {
			server->set_preview(-1); // Without the buttons nobody could end it.
		}
		preview_buttons[uint32_t(server->get_preview() + 1)]->set_pressed_no_signal(true);
	}
	if (tokens.is_null()) {
		_clear_new_name_error();
	}
}

void ColorTokensEditor::_queue_update_table() {
	if (!picked_token.is_empty()) {
		table->queue_redraw(); // While a color is dragged only the cells change.
		return;
	}
	if (!table_queued) {
		table_queued = true;
		callable_mp(this, &ColorTokensEditor::_update_table).call_deferred();
	}
}

void ColorTokensEditor::_update_table() {
	table_queued = false;
	renamed_token = StringName(); // The row of an open field is gone.
	rename_popup->hide();
	rename_error_item = nullptr;
	const int selected_column = MAX(0, table->get_selected_column());
	const StringName wanted_token = selected_token;
	table->clear();
	if (tokens.is_null()) {
		return;
	}

	TreeItem *root = table->create_item();
	for (const String &token : tokens->get_token_names()) {
		TreeItem *item = table->create_item(root);
		item->set_text(0, token);
		item->set_auto_translate_mode(0, AUTO_TRANSLATE_MODE_DISABLED);
		item->set_metadata(0, StringName(token));
		item->set_custom_minimum_height(Math::round(26 * EDSCALE));
		for (int i = 1; i < table->get_columns(); i++) {
			const ColorTokens::Appearance appearance = ColorTokens::Appearance(i - 1);
			item->set_cell_mode(i, TreeItem::CELL_MODE_CUSTOM);
			item->set_custom_draw_callback(i, callable_mp(this, &ColorTokensEditor::_draw_cell).bind(i));
			const bool is_own = tokens->has_color(token, appearance);
			item->set_tooltip_text(i, is_own ? "#" + tokens->get_color(token, appearance).to_html() : get_automatic_reason(tokens, token, appearance));
		}
		item->add_button(ColorTokens::APPEARANCE_MAX, get_editor_theme_icon(SNAME("Remove")), BUTTON_REMOVE, false, TTR("Remove"));
		if (wanted_token == token) {
			item->select(selected_column);
			table->scroll_to_item(item);
		}
	}
}

void ColorTokensEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			// Undo, the General tab and moved files change the path, and a deleted file can come back.
			ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &ColorTokensEditor::update_tokens));
			if (EditorFileSystem::get_singleton()) { // Not in the unit tests.
				EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &ColorTokensEditor::update_tokens));
			}
			update_tokens();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			browse_button->set_button_icon(get_editor_theme_icon(SNAME("Folder")));
			create_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			_clear_new_name_error();
			_update_look();
			_queue_update_table();
		} break;
	}
}

void ColorTokensEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update_tokens"), &ColorTokensEditor::update_tokens);
	ClassDB::bind_method(D_METHOD("_apply_token_colors", "tokens", "colors"), &ColorTokensEditor::_apply_token_colors);

	ADD_SIGNAL(MethodInfo("colors_changed"));
}

ColorTokensEditor::ColorTokensEditor() {
	file_dialog = memnew(EditorFileDialog);
	file_dialog->add_filter("*.tres,*.res", TTRC("Resources"));
	file_dialog->connect("file_selected", callable_mp(this, &ColorTokensEditor::_file_selected));
	add_child(file_dialog);

	HBoxContainer *resource_row = memnew(HBoxContainer);
	add_child(resource_row);
	Label *resource_label = memnew(Label(TTRC("Resource")));
	resource_label->set_custom_minimum_size(Size2(90 * EDSCALE, 0));
	resource_row->add_child(resource_label);
	path_edit = memnew(LineEdit);
	path_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	path_edit->set_placeholder(TTRC("No resource"));
	path_edit->set_accessibility_name(TTRC("Resource"));
	path_edit->connect(SceneStringName(text_submitted), callable_mp(this, &ColorTokensEditor::_choose_path));
	resource_row->add_child(path_edit);
	browse_button = memnew(Button);
	browse_button->set_tooltip_text(TTRC("Select File"));
	browse_button->set_accessibility_name(TTRC("Select File"));
	browse_button->connect(SceneStringName(pressed), callable_mp(this, &ColorTokensEditor::_popup_file_dialog).bind(false));
	resource_row->add_child(browse_button);

	missing_row = _create_error_row();
	add_child(missing_row);

	empty_box = memnew(VBoxContainer);
	empty_box->set_v_size_flags(SIZE_EXPAND_FILL);
	empty_box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	add_child(empty_box);
	Label *empty_label = memnew(Label(TTRC("Colors by name, for light, dark and high contrast.")));
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_box->add_child(empty_label);
	create_button = memnew(Button(TTRC("Create Resource with Defaults")));
	create_button->set_h_size_flags(SIZE_SHRINK_CENTER);
	create_button->connect(SceneStringName(pressed), callable_mp(this, &ColorTokensEditor::_popup_file_dialog).bind(true));
	empty_box->add_child(create_button);

	preview_row = memnew(HBoxContainer);
	add_child(preview_row);
	Label *preview_label = memnew(Label(TTRC("Preview")));
	preview_label->set_custom_minimum_size(resource_label->get_custom_minimum_size());
	preview_row->add_child(preview_label);
	Ref<ButtonGroup> preview_group;
	preview_group.instantiate();
	for (const char *text : { TTRC("As the Game"), TTRC("Light"), TTRC("Dark"), TTRC("High Contrast Light"), TTRC("High Contrast Dark") }) {
		Button *button = memnew(Button(text));
		button->set_toggle_mode(true);
		button->set_button_group(preview_group);
		button->connect(SceneStringName(pressed), callable_mp(this, &ColorTokensEditor::_preview_pressed).bind(int(preview_buttons.size()) - 1));
		preview_row->add_child(button);
		preview_buttons.push_back(button);
	}

	table = memnew(Tree);
	table->set_accessibility_name(TTRC("Colors"));
	table->set_v_size_flags(SIZE_EXPAND_FILL);
	table->set_custom_minimum_size(Size2(0, 110 * EDSCALE));
	table->set_hide_root(true);
	table->set_columns(1 + ColorTokens::APPEARANCE_MAX); // The name and one color for each look.
	table->set_column_titles_visible(true);
	const char *titles[] = { TTRC("Name"), TTRC("Light"), TTRC("Dark"), TTRC("High Contrast Light"), TTRC("High Contrast Dark") };
	for (int i = 0; i < table->get_columns(); i++) {
		table->set_column_title(i, titles[i]);
		table->set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_LEFT);
		table->set_column_clip_content(i, i > 0); // Not the names: the message below a name needs the whole row.
	}
	table->connect("cell_selected", callable_mp(this, &ColorTokensEditor::_cell_selected));
	table->set_allow_rmb_select(true);
	table->connect("item_mouse_selected", callable_mp(this, &ColorTokensEditor::_cell_mouse_selected));
	table->connect("item_activated", callable_mp(this, &ColorTokensEditor::_item_activated));
	table->connect("button_clicked", callable_mp(this, &ColorTokensEditor::_button_clicked));
	table->connect(SceneStringName(gui_input), callable_mp(this, &ColorTokensEditor::_table_gui_input));
	table->connect(SceneStringName(draw), callable_mp(this, &ColorTokensEditor::_place_rename_popup));
	add_child(table);

	cell_style.instantiate();
	cell_style->set_corner_radius_all(Math::round(3 * EDSCALE));
	cell_style->set_border_width_all(MAX(1, Math::round(EDSCALE)));

	picker_popup = memnew(PopupPanel);
	picker_popup->connect("popup_hide", callable_mp(this, &ColorTokensEditor::_picker_hidden));
	add_child(picker_popup);
	picker = memnew(ColorPicker);
	picker->connect("color_changed", callable_mp(this, &ColorTokensEditor::_color_picked));
	picker->connect(SceneStringName(minimum_size_changed), callable_mp((Window *)picker_popup, &Window::reset_size));
	picker_popup->add_child(picker);
	if (EditorNode::get_singleton()) { // Not in the unit tests.
		picker_popup->connect("about_to_popup", callable_mp(EditorNode::get_singleton(), &EditorNode::setup_color_picker).bind(picker));
	}

	cell_menu = memnew(PopupMenu);
	cell_menu->add_item(TTRC("Clear"));
	cell_menu->connect("index_pressed", callable_mp(this, &ColorTokensEditor::_clear_selected_color).unbind(1));
	add_child(cell_menu);

	rename_popup = memnew(Popup);
	rename_popup->connect("popup_hide", callable_mp(this, &ColorTokensEditor::_rename_popup_hidden));
	add_child(rename_popup);
	rename_edit = memnew(LineEdit);
	rename_edit->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	rename_edit->set_accessibility_name(TTRC("Name"));
	rename_edit->set_keep_editing_on_text_submit(true); // A wrong name can be corrected at once.
	rename_edit->connect(SceneStringName(text_submitted), callable_mp(this, &ColorTokensEditor::_rename_submitted));
	rename_popup->add_child(rename_edit);

	new_name_row = memnew(HBoxContainer);
	add_child(new_name_row);
	new_name_edit = memnew(LineEdit);
	new_name_edit->set_custom_minimum_size(Size2(150 * EDSCALE, 0));
	new_name_edit->set_placeholder(TTRC("New name"));
	new_name_edit->set_accessibility_name(TTRC("New name"));
	new_name_edit->set_keep_editing_on_text_submit(true);
	new_name_edit->connect(SceneStringName(text_submitted), callable_mp(this, &ColorTokensEditor::_add_token).unbind(1));
	new_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &ColorTokensEditor::_clear_new_name_error).unbind(1));
	new_name_row->add_child(new_name_edit);
	add_button = memnew(Button(TTRC("Add")));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &ColorTokensEditor::_add_token));
	new_name_row->add_child(add_button);
	new_name_error = _create_error_row();
	add_child(new_name_error);
}
