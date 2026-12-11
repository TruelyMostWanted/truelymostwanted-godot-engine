/**************************************************************************/
/*  sqlite_database_dock_style.cpp                                        */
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

#include "sqlite_database_dock_style.h"

#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/scene_string_names.h"

SQLiteDatabaseDockStyle SQLiteDatabaseDockStyle::make(const Control *p_for) {
	return _make(p_for->get_theme_color(SNAME("base_color"), SNAME("Editor")), p_for->get_theme_color(SNAME("accent_color"), SNAME("Editor")), p_for->get_theme_color(SNAME("font_color"), SNAME("Editor")));
}

SQLiteDatabaseDockStyle SQLiteDatabaseDockStyle::make(const Window *p_for) {
	return _make(p_for->get_theme_color(SNAME("base_color"), SNAME("Editor")), p_for->get_theme_color(SNAME("accent_color"), SNAME("Editor")), p_for->get_theme_color(SNAME("font_color"), SNAME("Editor")));
}

SQLiteDatabaseDockStyle SQLiteDatabaseDockStyle::_make(const Color &base, const Color &accent, const Color &font) {
	SQLiteDatabaseDockStyle style;
	if (base.get_luminance() < 0.5) {
		// The mock-ups of the planned version: the dark theme.
		style.panel = Color::html("2a303b");
		style.title = Color::html("21262e");
		style.head = Color::html("252a33");
		style.table_header = Color::html("232831");
		style.button = Color::html("363d4a");
		style.primary = Color::html("3d6fc4");
		style.primary_text = Color::html("ffffff");
		style.input = Color::html("1d2229");
		style.selected = Color::html("3a4a66");
		style.border = Color::html("171b21");
		style.text = Color::html("cdd3de");
		style.text_head = Color::html("aeb6c4");
		style.text_dim = Color::html("8d96a5");
		style.text_faint = Color::html("6f7888");
		style.number = Color::html("a5d6a7");
		style.row_alt = Color::html("272d37");
		style.type_name = Color::html("6f93cf");
		style.warning_text = Color::html("e0a040");
	} else {
		// A light theme: the colors come from the editor theme.
		style.panel = base;
		style.title = base.darkened(0.06);
		style.head = base.darkened(0.03);
		style.table_header = base.darkened(0.05);
		style.button = base.darkened(0.12);
		style.primary = accent;
		style.primary_text = Color(1, 1, 1);
		style.input = base.lightened(0.5);
		style.selected = accent.lerp(base, 0.7);
		style.border = base.darkened(0.25);
		style.text = font;
		style.text_head = font.lerp(base, 0.25);
		style.text_dim = font.lerp(base, 0.45);
		style.text_faint = font.lerp(base, 0.6);
		style.number = Color::html("2e7d32");
		style.row_alt = base.darkened(0.02);
		style.type_name = accent;
		style.warning_text = Color::html("a06000");
	}
	style.accent = accent;
	return style;
}

Ref<StyleBoxFlat> SQLiteDatabaseDockStyle::box(const Color &p_color, int p_radius, int p_margin_x, int p_margin_y) const {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(p_color);
	box->set_corner_radius_all(Math::round(p_radius * EDSCALE));
	box->set_content_margin(SIDE_LEFT, p_margin_x * EDSCALE);
	box->set_content_margin(SIDE_RIGHT, p_margin_x * EDSCALE);
	box->set_content_margin(SIDE_TOP, p_margin_y * EDSCALE);
	box->set_content_margin(SIDE_BOTTOM, p_margin_y * EDSCALE);
	return box;
}

void SQLiteDatabaseDockStyle::style_button(Button *p_button, bool p_primary, bool p_flat) const {
	const Color color = p_primary ? primary : (p_flat ? Color(0, 0, 0, 0) : button);
	p_button->add_theme_style_override(SNAME("normal"), box(color, 3, 7, 3));
	p_button->add_theme_style_override(SNAME("hover"), box(color.lightened(0.12), 3, 7, 3));
	p_button->add_theme_style_override(SNAME("pressed"), box(color.darkened(0.12), 3, 7, 3));
	p_button->add_theme_style_override(SNAME("focus"), box(Color(0, 0, 0, 0), 3, 7, 3));
	Color disabled = color;
	disabled.a *= 0.38;
	p_button->add_theme_style_override(SNAME("disabled"), box(disabled, 3, 7, 3));
	const Color font = p_primary ? primary_text : (p_flat ? text_head : text);
	p_button->add_theme_color_override(SNAME("font_color"), font);
	p_button->add_theme_color_override(SNAME("font_hover_color"), font);
	p_button->add_theme_color_override(SNAME("font_pressed_color"), font);
	p_button->add_theme_color_override(SNAME("font_focus_color"), font);
	p_button->add_theme_color_override(SNAME("icon_normal_color"), font);
	p_button->add_theme_color_override(SNAME("icon_hover_color"), font);
	p_button->add_theme_color_override(SNAME("icon_pressed_color"), font);
	Color font_disabled = font;
	font_disabled.a *= 0.38;
	p_button->add_theme_color_override(SNAME("font_disabled_color"), font_disabled);
	p_button->add_theme_color_override(SNAME("icon_disabled_color"), font_disabled);
	p_button->set_custom_minimum_size(Size2(24, 24) * EDSCALE);
}

void SQLiteDatabaseDockStyle::style_line_edit(LineEdit *p_edit) const {
	p_edit->add_theme_style_override(SNAME("normal"), box(input, 3, 8, 4));
	p_edit->add_theme_style_override(SNAME("focus"), box(input, 3, 8, 4));
	p_edit->add_theme_style_override(SNAME("read_only"), box(input, 3, 8, 4));
	p_edit->add_theme_color_override(SNAME("font_color"), text);
	p_edit->add_theme_color_override(SNAME("font_placeholder_color"), text_faint);
}

void SQLiteDatabaseDockStyle::style_option_button(OptionButton *p_button) const {
	p_button->add_theme_style_override(SNAME("normal"), box(input, 3, 8, 4));
	p_button->add_theme_style_override(SNAME("hover"), box(input.lightened(0.08), 3, 8, 4));
	p_button->add_theme_style_override(SNAME("pressed"), box(input, 3, 8, 4));
	p_button->add_theme_style_override(SNAME("focus"), box(input, 3, 8, 4));
	p_button->add_theme_style_override(SNAME("disabled"), box(input, 3, 8, 4));
	p_button->add_theme_color_override(SNAME("font_color"), text);
	p_button->add_theme_color_override(SNAME("font_hover_color"), text);
	p_button->add_theme_color_override(SNAME("font_pressed_color"), text);
	p_button->add_theme_color_override(SNAME("font_focus_color"), text);
}

void SQLiteDatabaseDockStyle::style_tree(Tree *p_tree, bool p_list) const {
	const Ref<StyleBoxFlat> transparent = box(Color(0, 0, 0, 0));
	p_tree->add_theme_style_override(SNAME("panel"), p_list ? transparent : box(input));
	p_tree->add_theme_style_override(SNAME("focus"), transparent);
	p_tree->add_theme_style_override(SNAME("selected"), box(selected));
	p_tree->add_theme_style_override(SNAME("selected_focus"), box(selected));
	p_tree->add_theme_style_override(SNAME("cursor"), transparent);
	p_tree->add_theme_style_override(SNAME("cursor_unfocused"), transparent);
	p_tree->add_theme_style_override(SNAME("hovered"), box(selected.lerp(panel, 0.6)));
	p_tree->add_theme_style_override(SNAME("hovered_selected"), box(selected));
	p_tree->add_theme_style_override(SNAME("hovered_selected_focus"), box(selected));
	p_tree->add_theme_color_override(SNAME("font_color"), text);
	p_tree->add_theme_color_override(SNAME("font_selected_color"), primary_text);
	p_tree->add_theme_color_override(SNAME("guide_color"), Color(0, 0, 0, 0));
	p_tree->add_theme_color_override(SNAME("relationship_line_color"), Color(0, 0, 0, 0));
	p_tree->add_theme_constant_override(SNAME("v_separation"), Math::round(4 * EDSCALE));
	p_tree->add_theme_constant_override(SNAME("item_margin"), 0);
	p_tree->add_theme_constant_override(SNAME("inner_item_margin_left"), Math::round(10 * EDSCALE));
	p_tree->add_theme_constant_override(SNAME("inner_item_margin_right"), Math::round(10 * EDSCALE));
	p_tree->add_theme_constant_override(SNAME("h_separation"), Math::round(7 * EDSCALE));
}

void SQLiteDatabaseDockStyle::style_grid(DataTableGrid *p_grid) const {
	p_grid->add_theme_style_override(SNAME("panel"), box(panel));
	p_grid->add_theme_style_override(SNAME("title_button_normal"), box(table_header));
	p_grid->add_theme_color_override(SNAME("font_color"), text);
	p_grid->add_theme_color_override(SNAME("title_button_color"), text_head);
	p_grid->add_theme_color_override(SNAME("title_type_color"), type_name);
	// NULL is drawn in italics: the font of the cells, slanted.
	Ref<FontVariation> italic;
	italic.instantiate();
	italic->set_base_font(p_grid->get_theme_font(SNAME("font")));
	italic->set_variation_transform(Transform2D(Vector2(1, 0), Vector2(0.2, 1), Vector2()));
	p_grid->add_theme_font_override(SNAME("absent_font"), italic);
	p_grid->add_theme_color_override(SNAME("font_disabled_color"), text_faint);
	p_grid->add_theme_color_override(SNAME("guide_color"), border.lerp(panel, 0.5));
}

void SQLiteDatabaseDockStyle::style_bar(PanelContainer *p_panel, const Color &p_color, int p_margin_x, int p_margin_y) const {
	p_panel->add_theme_style_override(SceneStringName(panel), box(p_color, 0, p_margin_x, p_margin_y));
}

void SQLiteDatabaseDockStyle::style_label(Label *p_label, const Color &p_color, int p_size_delta) const {
	p_label->add_theme_color_override(SceneStringName(font_color), p_color);
	if (p_size_delta != 0) {
		const int size = p_label->get_theme_font_size(SceneStringName(font_size));
		p_label->add_theme_font_size_override(SceneStringName(font_size), size + Math::round(p_size_delta * EDSCALE));
	}
}

void SQLiteDatabaseDockStyle::style_dialog(ConfirmationDialog *p_dialog) const {
	// An override on the dialog itself sends THEME_CHANGED to it again, so the panel is set once.
	if (!p_dialog->has_theme_stylebox_override(SceneStringName(panel))) {
		p_dialog->add_theme_style_override(SceneStringName(panel), box(panel, 5, 12, 12));
	}
	style_button(p_dialog->get_ok_button(), true);
	style_button(p_dialog->get_cancel_button());
}
