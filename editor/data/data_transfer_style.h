/**************************************************************************/
/*  data_transfer_style.h                                                 */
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

#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/resources/style_box_flat.h"

// The flat look of the Serialize As and Deserialize From dialogs, taken from the mock-ups (#868, wiki Planned-Version-0.3.3):
// colors in one place, sizes scaled with EDSCALE. The mock-up is drawn for the default dark theme.
namespace DataTransferStyle {

inline Color panel() {
	return Color::html("#2a303b");
}
inline Color header() {
	return Color::html("#21262e");
}
inline Color table_header() {
	return Color::html("#232831");
}
inline Color input() {
	return Color::html("#1d2229");
}
inline Color border() {
	return Color::html("#171b21");
}
inline Color row_odd() {
	return Color::html("#272d37");
}
inline Color accent() {
	return Color::html("#3d6fc4");
}
inline Color selection() {
	return Color::html("#3a4a66");
}
inline Color text() {
	return Color::html("#cdd3de");
}
inline Color text_strong() {
	return Color::html("#e6e9ef");
}
inline Color text_label() {
	return Color::html("#aeb6c4");
}
inline Color text_dim() {
	return Color::html("#8d96a5");
}
inline Color warning() {
	return Color::html("#e0a458");
}
inline Color bad_background() {
	return Color::html("#5a2a2e");
}
inline Color bad_text() {
	return Color::html("#ffb4b4");
}
inline Color number() {
	return Color::html("#a5d6a7");
}
inline Color button() {
	return Color::html("#363d4a");
}

inline Ref<StyleBoxFlat> make_box(const Color &p_color, int p_radius = 3, int p_h = 8, int p_v = 5) {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(p_color);
	box->set_corner_radius_all(Math::round(p_radius * EDSCALE));
	box->set_content_margin_individual(p_h * EDSCALE, p_v * EDSCALE, p_h * EDSCALE, p_v * EDSCALE);
	return box;
}

inline void apply_dialog(ConfirmationDialog *p_dialog) {
	p_dialog->add_theme_style_override("panel", make_box(panel(), 5, 12, 12));
	p_dialog->get_ok_button()->add_theme_style_override("normal", make_box(accent()));
	p_dialog->get_ok_button()->add_theme_style_override("hover", make_box(accent().lightened(0.1)));
	p_dialog->get_ok_button()->add_theme_style_override("pressed", make_box(accent().darkened(0.1)));
	p_dialog->get_ok_button()->add_theme_color_override("font_color", Color(1, 1, 1));
	p_dialog->get_ok_button()->add_theme_color_override("font_hover_color", Color(1, 1, 1));
	p_dialog->get_ok_button()->add_theme_color_override("font_disabled_color", text_dim());
	p_dialog->get_ok_button()->add_theme_style_override("disabled", make_box(button()));
	p_dialog->get_cancel_button()->add_theme_style_override("normal", make_box(button()));
	p_dialog->get_cancel_button()->add_theme_style_override("hover", make_box(button().lightened(0.1)));
	p_dialog->get_cancel_button()->add_theme_style_override("pressed", make_box(button().darkened(0.1)));
}

inline void apply_button(Button *p_button) {
	p_button->add_theme_style_override("normal", make_box(button()));
	p_button->add_theme_style_override("hover", make_box(button().lightened(0.1)));
	p_button->add_theme_style_override("pressed", make_box(button().darkened(0.1)));
	p_button->add_theme_style_override("disabled", make_box(button().darkened(0.15)));
}

inline void apply_input(LineEdit *p_edit) {
	p_edit->add_theme_style_override("normal", make_box(input()));
	p_edit->add_theme_style_override("read_only", make_box(input()));
	p_edit->add_theme_style_override("focus", make_box(input()));
	p_edit->add_theme_color_override("font_color", text_strong());
	p_edit->add_theme_color_override("font_uneditable_color", text_strong());
}

inline void apply_table(Tree *p_tree) {
	p_tree->add_theme_style_override("panel", make_box(input(), 0, 0, 0));
	p_tree->add_theme_style_override("title_button_normal", make_box(table_header(), 0, 9, 5));
	p_tree->add_theme_style_override("title_button_hover", make_box(table_header(), 0, 9, 5));
	p_tree->add_theme_style_override("title_button_pressed", make_box(table_header(), 0, 9, 5));
	p_tree->add_theme_color_override("title_button_color", text_label());
	p_tree->add_theme_color_override("font_color", text());
	p_tree->add_theme_color_override("font_selected_color", Color(1, 1, 1));
	p_tree->add_theme_style_override("selected", make_box(accent().darkened(0.2), 0, 0, 0));
	p_tree->add_theme_style_override("selected_focus", make_box(accent().darkened(0.2), 0, 0, 0));
	p_tree->add_theme_style_override("focus", make_box(Color(0, 0, 0, 0), 0, 0, 0));
	p_tree->add_theme_color_override("guide_color", Color(0, 0, 0, 0));
	p_tree->add_theme_color_override("relationship_line_color", border());
	p_tree->add_theme_constant_override("v_separation", Math::round(6 * EDSCALE));
	p_tree->add_theme_constant_override("h_separation", Math::round(9 * EDSCALE));
	p_tree->set_hide_root(true);
	p_tree->set_column_titles_visible(true);
	p_tree->set_scroll_hint_mode(Tree::SCROLL_HINT_MODE_DISABLED);
}

inline Label *make_label(const String &p_text, const Color &p_color, int p_width = 0) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->add_theme_color_override("font_color", p_color);
	if (p_width > 0) {
		label->set_custom_minimum_size(Size2(p_width * EDSCALE, 0));
	}
	return label;
}

// A wrapping label with a minimum width, so the dialog does not grow to the window height before the first layout.
inline Label *make_wrap_label(const String &p_text, const Color &p_color, int p_width = 420) {
	Label *label = make_label(p_text, p_color, p_width);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	return label;
}

// Column titles aligned left, as in the mock-ups.
inline void align_titles_left(Tree *p_tree) {
	for (int i = 0; i < p_tree->get_columns(); i++) {
		p_tree->set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_LEFT);
	}
}

// A table as tall as its rows: no inner scrolling, no cut last row.
inline void fit_table_to_rows(Tree *p_tree, bool p_h_scroll = false) {
	p_tree->set_v_scroll_enabled(false);
	p_tree->set_h_scroll_enabled(p_h_scroll);
	p_tree->set_v_size_flags(Control::SIZE_FILL);
}

// The footer as drawn: extra buttons (Settings..., Load...) left, then [Cancel] [Primary] right.
// Call it after the last add_button().
inline void arrange_footer(ConfirmationDialog *p_dialog) {
	Button *ok = p_dialog->get_ok_button();
	Button *cancel = p_dialog->get_cancel_button();
	Node *box = ok->get_parent();
	Vector<Control *> spacers;
	for (int i = 0; i < box->get_child_count(); i++) {
		Control *child = Object::cast_to<Control>(box->get_child(i));
		if (child && !Object::cast_to<Button>(child)) {
			spacers.push_back(child);
		}
	}
	for (Control *spacer : spacers) {
		box->move_child(spacer, -1);
	}
	box->move_child(cancel, -1);
	box->move_child(ok, -1);
}

} //namespace DataTransferStyle
