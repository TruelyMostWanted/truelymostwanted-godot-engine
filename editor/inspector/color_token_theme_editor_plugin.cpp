/**************************************************************************/
/*  color_token_theme_editor_plugin.cpp                                   */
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

#include "color_token_theme_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/dpi_texture.h"
#include "scene/scene_string_names.h"
#include "servers/color_tokens/color_token_server.h"
#include "servers/display/display_server.h"

static Ref<Texture2D> create_swatch(const Color &p_color, const Color &p_line_color) {
	const String source = vformat("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\"><rect x=\"1.5\" y=\"1.5\" width=\"13\" height=\"13\" rx=\"2.5\" fill=\"#%s\" fill-opacity=\"%s\" stroke=\"#%s\" stroke-opacity=\"0.25\"/></svg>", p_color.to_html(false), String::num(p_color.a, 3), p_line_color.to_html(false));
	return DPITexture::create_from_string(source, EDSCALE);
}

PackedStringArray EditorPropertyColorLinks::get_link_messages(const Ref<ColorTokenTheme> &p_theme, const String &p_path, const StringName &p_token) {
	PackedStringArray messages;
	ERR_FAIL_COND_V(p_theme.is_null(), messages);
	if (!p_theme->has_linked_item(p_path)) {
		messages.push_back(vformat(TTR("No theme item \"%s\"."), p_path));
	}
	const ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (server && !server->get_token_names().has(p_token)) {
		messages.push_back(vformat(TTR("No token \"%s\"."), p_token));
	}
	return messages;
}

/////////////////////////////////////////////////////////////////////////////
// The rows.

void EditorPropertyColorLinks::_update_rows() {
	const ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (!is_inside_tree() || !server) {
		return;
	}
	const TypedDictionary<String, StringName> links = theme->get_color_links();
	PackedStringArray paths;
	for (const KeyValue<Variant, Variant> &kv : links) {
		paths.push_back(kv.key);
	}
	bool is_same = rows.size() == uint32_t(paths.size());
	for (uint32_t i = 0; is_same && i < rows.size(); i++) {
		is_same = rows[i].path == paths[i];
	}
	if (!is_same) {
		_build_rows(paths);
	}

	const Color line_color = get_theme_color(SceneStringName(font_color), EditorStringName(Editor));
	const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	const Ref<StyleBox> path_style = get_theme_stylebox(CoreStringName(normal), SNAME("EditorInspectorButton"));
	PackedStringArray tokens = server->get_token_names();
	tokens.sort();
	LocalVector<Ref<Texture2D>> swatches;
	for (const String &token : tokens) {
		swatches.push_back(create_swatch(server->get_color(token), line_color));
	}

	for (const Row &row : rows) {
		const String linked_token = links[row.path];
		row.path_label->add_theme_style_override(CoreStringName(normal), path_style);
		if (theme->has_linked_item(row.path)) {
			row.path_label->remove_theme_color_override(SceneStringName(font_color));
		} else {
			row.path_label->add_theme_color_override(SceneStringName(font_color), error_color);
		}

		row.token_button->clear();
		if (!tokens.has(linked_token)) {
			row.token_button->add_icon_item(create_swatch(Color(1, 0, 1), line_color), linked_token);
			row.token_button->set_item_disabled(0, true); // Only to show what is wrong.
		}
		int linked_index = 0;
		for (int i = 0; i < tokens.size(); i++) {
			row.token_button->add_icon_item(swatches[i], tokens[i]);
			if (tokens[i] == linked_token) {
				linked_index = row.token_button->get_item_count() - 1;
			}
		}
		row.token_button->select(linked_index); // After all items: the button selects the first one that is not disabled itself.
		row.token_button->set_tooltip_text(linked_token);
		row.token_button->set_disabled(is_read_only());
		row.remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
		row.remove_button->set_disabled(is_read_only());

		for (int i = row.messages->get_child_count() - 1; i >= 0; i--) {
			memdelete(row.messages->get_child(i));
		}
		for (const String &message : get_link_messages(theme, row.path, linked_token)) {
			_add_message(row.messages, message);
		}
		row.messages->set_visible(row.messages->get_child_count() > 0);
	}
	add_button->set_disabled(is_read_only());

	if (!added_path.is_empty()) {
		_focus_row(added_path);
	} else if (removed_row >= 0 && !is_same) {
		// Not lost: the next row takes the focus, so several can be removed one after another.
		Button *next = removed_row < int(rows.size()) ? rows[removed_row].remove_button : add_button;
		next->grab_focus();
	}
	added_path = String();
	removed_row = -1;
	if (get_edited_object()) {
		update_editor_property_status(); // The arrow that resets the links.
	}
}

void EditorPropertyColorLinks::_build_rows(const PackedStringArray &p_paths) {
	rows.clear();
	for (int i = row_box->get_child_count() - 1; i >= 0; i--) {
		memdelete(row_box->get_child(i));
	}

	for (const String &path : p_paths) {
		Row row;
		row.path = path;
		HBoxContainer *line = memnew(HBoxContainer);
		row_box->add_child(line);

		row.path_label = memnew(Label(path));
		row.path_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		row.path_label->set_focus_mode(FOCUS_ACCESSIBILITY);
		row.path_label->set_mouse_filter(MOUSE_FILTER_PASS);
		row.path_label->set_tooltip_text(path);
		row.path_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		row.path_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		row.path_label->set_h_size_flags(SIZE_EXPAND_FILL);
		row.path_label->set_v_size_flags(SIZE_FILL);
		row.path_label->set_stretch_ratio(2.5);
		line->add_child(row.path_label);

		row.token_button = memnew(OptionButton);
		row.token_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		row.token_button->set_theme_type_variation(SNAME("EditorInspectorButton"));
		row.token_button->set_clip_text(true);
		row.token_button->set_fit_to_longest_item(false);
		row.token_button->set_custom_minimum_size(Size2(80 * EDSCALE, 0));
		row.token_button->set_h_size_flags(SIZE_EXPAND_FILL);
		row.token_button->set_accessibility_name(vformat(TTR("Token of %s"), path));
		for (const char *color : { "icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color", "icon_disabled_color" }) {
			row.token_button->add_theme_color_override(color, Color(1, 1, 1)); // The icon is the color of the token.
		}
		row.token_button->connect(SceneStringName(item_selected), callable_mp(this, &EditorPropertyColorLinks::_token_selected).bind(int(rows.size())));
		line->add_child(row.token_button);

		row.remove_button = memnew(Button);
		row.remove_button->set_theme_type_variation(SceneStringName(FlatButton));
		row.remove_button->set_tooltip_text(TTR("Remove"));
		row.remove_button->set_accessibility_name(vformat(TTR("Remove %s"), path));
		row.remove_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyColorLinks::_remove_pressed).bind(int(rows.size())));
		line->add_child(row.remove_button);

		row.messages = memnew(VBoxContainer);
		row_box->add_child(row.messages);
		rows.push_back(row);
	}
}

void EditorPropertyColorLinks::_add_message(VBoxContainer *p_box, const String &p_text) {
	HBoxContainer *line = memnew(HBoxContainer);
	p_box->add_child(line);
	TextureRect *icon = memnew(TextureRect);
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	icon->set_texture(get_editor_theme_icon(SNAME("StatusWarning")));
	line->add_child(icon);
	Label *text = memnew(Label(p_text));
	text->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	text->set_focus_mode(FOCUS_ACCESSIBILITY);
	text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	text->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	text->set_h_size_flags(SIZE_EXPAND_FILL);
	text->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
	line->add_child(text);
}

void EditorPropertyColorLinks::_focus_row(const String &p_path) {
	for (const Row &row : rows) {
		if (row.path == p_path) {
			row.token_button->grab_focus(); // Enter opens the list of the tokens.
			return;
		}
	}
}

/////////////////////////////////////////////////////////////////////////////
// Changes. The rows follow the signal `changed` of the theme, also after undo.

void EditorPropertyColorLinks::_commit(const TypedDictionary<String, StringName> &p_links, const String &p_action) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, theme.ptr());
	undo_redo->add_do_property(theme.ptr(), "color_links", p_links);
	undo_redo->add_undo_property(theme.ptr(), "color_links", theme->get_color_links());
	undo_redo->commit_action();
}

void EditorPropertyColorLinks::_token_selected(int p_index, int p_row) {
	ERR_FAIL_INDEX(p_row, int(rows.size()));
	const Row &row = rows[p_row];
	TypedDictionary<String, StringName> links = theme->get_color_links().duplicate();
	links.set(row.path, StringName(row.token_button->get_item_text(p_index)));
	_commit(links, TTR("Change Token of Color Link"));
}

void EditorPropertyColorLinks::_remove_pressed(int p_row) {
	ERR_FAIL_INDEX(p_row, int(rows.size()));
	TypedDictionary<String, StringName> links = theme->get_color_links().duplicate();
	links.erase(rows[p_row].path);
	removed_row = p_row;
	_commit(links, TTR("Remove Color Link"));
}

/////////////////////////////////////////////////////////////////////////////
// Add Link: type, item, color of a style box.

void EditorPropertyColorLinks::_popup_types() {
	type_menu->clear();
	const PackedStringArray types = theme->get_linkable_types();
	for (int i = 0; i < types.size(); i++) {
		PopupMenu *item_menu = memnew(PopupMenu);
		item_menu->connect("about_to_popup", callable_mp(this, &EditorPropertyColorLinks::_fill_item_menu).bind(item_menu, types[i]));
		type_menu->add_submenu_node_item(types[i], item_menu, i);
	}

	Rect2i rect = add_button->get_screen_rect();
	rect.position.y += rect.size.height;
	const Rect2i screen = DisplayServer::get_singleton()->screen_get_usable_rect(get_window()->get_current_screen());
	const int height = screen.get_end().y - rect.position.y;
	// Below the button if there is room for some rows, else the popup finds its own place.
	type_menu->set_max_size(height >= rect.size.height * 8 ? Size2i(screen.size.width, height) : Size2i());
	type_menu->reset_size();
	if (is_layout_rtl()) {
		rect.position.x += rect.size.width - type_menu->get_size().width;
	}
	type_menu->set_position(rect.position);
	type_menu->popup();
}

// All menus at once would be hundreds of windows. This one is filled when the mouse or a key is on its type, before it
// opens: its place on the screen depends on its size.
void EditorPropertyColorLinks::_fill_focused_menu() {
	const int index = type_menu->get_focused_item();
	if (index >= 0) {
		_fill_item_menu(type_menu->get_item_submenu_node(index), type_menu->get_item_text(index));
	}
}

void EditorPropertyColorLinks::_fill_item_menu(PopupMenu *p_menu, const String &p_type) {
	ERR_FAIL_NULL(p_menu);
	if (p_menu->get_item_count() > 0) {
		return;
	}
	for (const ColorTokenTheme::LinkableItem &item : theme->get_linkable_items(p_type)) {
		if (item.properties.is_empty()) {
			p_menu->add_item(item.name);
			p_menu->set_item_metadata(-1, vformat("%s/colors/%s", p_type, item.name));
			continue;
		}
		PopupMenu *color_menu = memnew(PopupMenu);
		for (const StringName &color_name : item.properties) {
			color_menu->add_item(color_name);
			color_menu->set_item_metadata(-1, vformat("%s/styles/%s:%s", p_type, item.name, color_name));
		}
		color_menu->connect("index_pressed", callable_mp(this, &EditorPropertyColorLinks::_item_chosen).bind(color_menu));
		p_menu->add_submenu_node_item(item.name, color_menu);
	}
	p_menu->connect("index_pressed", callable_mp(this, &EditorPropertyColorLinks::_item_chosen).bind(p_menu));
}

void EditorPropertyColorLinks::_item_chosen(int p_index, PopupMenu *p_menu) {
	const String path = p_menu->get_item_metadata(p_index);
	TypedDictionary<String, StringName> links = theme->get_color_links().duplicate();
	if (links.has(path)) {
		_focus_row(path);
		return;
	}
	links.set(path, theme->get_suggested_token(path));
	added_path = path;
	_commit(links, TTR("Add Color Link"));
}

/////////////////////////////////////////////////////////////////////////////

void EditorPropertyColorLinks::_notification(int p_what) {
	const Callable update = callable_mp(this, &EditorPropertyColorLinks::_update_rows);
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			theme->connect_changed(update);
			if (ColorTokenServer::get_singleton()) {
				ColorTokenServer::get_singleton()->connect("tokens_changed", update); // Also a new name, which changes no theme.
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			theme->disconnect_changed(update);
			if (ColorTokenServer::get_singleton()) {
				ColorTokenServer::get_singleton()->disconnect("tokens_changed", update);
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			_update_rows();
		} break;
	}
}

void EditorPropertyColorLinks::_set_read_only(bool p_read_only) {
	_update_rows();
}

void EditorPropertyColorLinks::update_property() {
	_update_rows();
}

EditorPropertyColorLinks::EditorPropertyColorLinks(const Ref<ColorTokenTheme> &p_theme) {
	theme = p_theme;

	container = memnew(PanelContainer);
	add_child(container);
	set_bottom_editor(container);
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_theme_type_variation(SNAME("EditorPropertyContainer"));
	container->add_child(box);
	row_box = memnew(VBoxContainer);
	row_box->set_theme_type_variation(SNAME("EditorPropertyContainer"));
	box->add_child(row_box);

	add_button = memnew(EditorInspectorActionButton(TTRC("Add Link"), SNAME("Add")));
	add_button->set_h_size_flags(SIZE_SHRINK_BEGIN);
	add_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyColorLinks::_popup_types));
	box->add_child(add_button);
	add_focusable(add_button);

	type_menu = memnew(PopupMenu);
	type_menu->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // The submenus inherit it.
	type_menu->connect("id_focused", callable_mp(this, &EditorPropertyColorLinks::_fill_focused_menu).unbind(1));
	// Deferred: after the menu has handled the mouse. For the mouse it has no signal of its own.
	type_menu->connect(SceneStringName(window_input), callable_mp(this, &EditorPropertyColorLinks::_fill_focused_menu).unbind(1), CONNECT_DEFERRED);
	add_child(type_menu);
}

bool EditorInspectorPluginColorTokenTheme::can_handle(Object *p_object) {
	return Object::cast_to<ColorTokenTheme>(p_object) != nullptr;
}

bool EditorInspectorPluginColorTokenTheme::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path != "color_links") {
		return false;
	}
	const Ref<ColorTokenTheme> theme = Object::cast_to<ColorTokenTheme>(p_object);
	ERR_FAIL_COND_V(theme.is_null(), false);
	add_property_editor(p_path, memnew(EditorPropertyColorLinks(theme)));
	return true;
}

ColorTokenThemeEditorPlugin::ColorTokenThemeEditorPlugin() {
	Ref<EditorInspectorPluginColorTokenTheme> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
