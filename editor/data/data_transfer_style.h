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

#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

// The helpers of the Serialize As, Deserialize From and SQLite dialogs (#868, wiki Planned-Version-0.3.3). The look comes from the
// editor theme (DataFileStyles, #893): these set the type variations of the theme type "FileData" and lay out the controls.
namespace DataTransferStyle {

// Label variations, by their role.
inline StringName label_head() {
	return SNAME("FileDataHeadLabel");
}
inline StringName label_dim() {
	return SNAME("FileDataDimLabel");
}
inline StringName label_warning() {
	return SNAME("FileDataWarningLabel");
}
inline StringName label_strong() {
	return SNAME("FileDataStrongLabel");
}

// A color of the palette, for the cells and items of a tree that are colored one by one.
inline Color color(const Control *p_for, const StringName &p_name) {
	return p_for->get_theme_color(p_name, SNAME("FileData"));
}

// Call it once, in the constructor: a dialog is a Window, and a variation set on it sends THEME_CHANGED to it again.
inline void apply_dialog(ConfirmationDialog *p_dialog) {
	p_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	p_dialog->get_ok_button()->set_theme_type_variation(SNAME("FileDataPrimaryButton"));
	p_dialog->get_cancel_button()->set_theme_type_variation(SNAME("FileDataButton"));
}

inline void apply_button(Button *p_button) {
	p_button->set_theme_type_variation(SNAME("FileDataButton"));
}

inline void apply_input(LineEdit *p_edit) {
	p_edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
}

inline void apply_table(Tree *p_tree) {
	p_tree->set_theme_type_variation(SNAME("FileDataDialogTable"));
	p_tree->set_hide_root(true);
	p_tree->set_column_titles_visible(true);
	p_tree->set_scroll_hint_mode(Tree::SCROLL_HINT_MODE_DISABLED);
}

inline Label *make_label(const String &p_text, const StringName &p_variation, int p_width = 0) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_theme_type_variation(p_variation);
	if (p_width > 0) {
		label->set_custom_minimum_size(Size2(p_width * EDSCALE, 0));
	}
	return label;
}

// A wrapping label with a minimum width, so the dialog does not grow to the window height before the first layout.
inline Label *make_wrap_label(const String &p_text, const StringName &p_variation, int p_width = 420) {
	Label *label = make_label(p_text, p_variation, p_width);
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

// The part of the screen a dialog may use: the editor window (popup_centered_clamped() centers a native window on the
// screen instead), at most 90 % of it.
inline Rect2i editor_area(const Window *p_dialog) {
	const Window *main = p_dialog->get_tree()->get_root();
	return p_dialog->is_embedded() ? Rect2i(Point2i(), main->get_size()) : Rect2i(main->get_position(), main->get_size());
}

inline Size2i editor_max_size(const Window *p_dialog) {
	return Size2i(Vector2(editor_area(p_dialog).size) * 0.9);
}

// The scroll container shows the whole content, or as much as fits a dialog of `p_max_size`.
inline void fit_scroll(Window *p_dialog, ScrollContainer *p_scroll, Control *p_content, const Size2i &p_max_size) {
	const real_t frame = p_dialog->get_contents_minimum_size().y - p_scroll->get_combined_minimum_size().y;
	p_scroll->set_custom_minimum_size(Size2(0, MIN(p_content->get_combined_minimum_size().y, MAX(p_max_size.y - frame, 100 * EDSCALE))));
}

// The content of an open dialog changed (another file, source or database): its height follows, centered where it was.
inline void refit_scrolled_body(Window *p_dialog, ScrollContainer *p_scroll, Control *p_content) {
	if (!p_dialog->is_visible() || !p_dialog->is_inside_tree()) {
		return;
	}
	const Size2i max_size = editor_max_size(p_dialog);
	fit_scroll(p_dialog, p_scroll, p_content, max_size);
	const Size2i old_size = p_dialog->get_size();
	const Size2i size = Size2i(old_size.x, p_dialog->get_contents_minimum_size().y).max(Size2i(p_dialog->get_contents_minimum_size())).min(max_size);
	if (size != old_size) {
		p_dialog->set_size(size);
		p_dialog->set_position(p_dialog->get_position() + (old_size - size) / 2);
	}
}

// The body of a dialog whose tables grow with the data (records, columns, notes): a box inside a scroll container, so
// popup_in_editor() keeps the dialog inside the editor window and the body scrolls.
inline VBoxContainer *make_scrolled_body(Window *p_dialog) {
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	p_dialog->add_child(scroll);
	VBoxContainer *body = memnew(VBoxContainer);
	body->set_theme_type_variation(SNAME("FileDataDialogBody"));
	body->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->add_child(body);
	body->connect(SceneStringName(minimum_size_changed), callable_mp_static(&refit_scrolled_body).bind(p_dialog, scroll, body), Object::CONNECT_DEFERRED);
	return body;
}

// Pops the dialog up centered on the editor window, at least `p_min_size` and at most 90 % of the editor window. With
// `p_scroll` (holding `p_content`), or a body made by make_scrolled_body(), the content scrolls inside a dialog that fits.
inline void popup_in_editor(Window *p_dialog, const Size2 &p_min_size, ScrollContainer *p_scroll = nullptr, Control *p_content = nullptr) {
	if (!p_scroll) {
		for (int i = 0; i < p_dialog->get_child_count(false); i++) {
			ScrollContainer *scroll = Object::cast_to<ScrollContainer>(p_dialog->get_child(i, false));
			if (scroll && scroll->get_child_count(false) > 0) {
				p_scroll = scroll;
				p_content = Object::cast_to<Control>(scroll->get_child(0, false)); // Not the internal scroll bars.
				break;
			}
		}
	}
	if (!p_dialog->is_inside_tree()) {
		p_dialog->popup_centered_clamped(p_min_size, 0.9);
		return;
	}
	const Rect2i area = editor_area(p_dialog);
	const Size2i max_size = editor_max_size(p_dialog);
	if (p_scroll && p_content) {
		fit_scroll(p_dialog, p_scroll, p_content, max_size);
	}
	p_dialog->reset_size();
	const Size2i size = Size2i(p_min_size).max(Size2i(p_dialog->get_contents_minimum_size())).min(max_size);
	p_dialog->popup(Rect2i(area.position + (area.size - size) / 2, size));
	// Window::popup() may still change the size (content minimum, screen fit): center what is shown.
	p_dialog->set_position(area.position + (area.size - p_dialog->get_size()) / 2);
}

} //namespace DataTransferStyle
