/**************************************************************************/
/*  export_problem_panel.cpp                                              */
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

#include "export_problem_panel.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/style_box_flat.h"

void ExportProblemPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			if (!updating_style) {
				_fill();
			}
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_heading();
		} break;
	}
}

void ExportProblemPanel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("solve_requested", PropertyInfo(Variant::INT, "index")));
}

void ExportProblemPanel::_fill() {
	if (!is_inside_tree()) {
		return;
	}
	while (rows->get_child_count() > 0) {
		Node *row = rows->get_child(0);
		rows->remove_child(row);
		row->queue_free(); // Its button can be the one that was pressed.
	}

	for (int i = 0; i < problems.size(); i++) {
		const ExportProblem &problem = problems[i];
		HBoxContainer *row = memnew(HBoxContainer);
		rows->add_child(row);

		TextureRect *sign = memnew(TextureRect);
		sign->set_texture(get_editor_theme_icon(problem.blocking ? SNAME("StatusError") : SNAME("StatusWarning")));
		sign->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
		row->add_child(sign);

		Label *message = memnew(Label(problem.text));
		message->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Translated already.
		message->set_focus_mode(FOCUS_ACCESSIBILITY);
		message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		message->set_h_size_flags(SIZE_EXPAND_FILL);
		message->set_v_size_flags(SIZE_SHRINK_CENTER);
		message->add_theme_color_override(SceneStringName(font_color), get_theme_color(problem.blocking ? SNAME("error_color") : SNAME("warning_color"), EditorStringName(Editor)));
		row->add_child(message);

		if (problem.action != ExportProblem::ACTION_NONE) {
			Button *button = memnew(Button(problem.action_text));
			button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
			button->set_v_size_flags(SIZE_SHRINK_CENTER);
			button->set_accessibility_description(problem.text);
			button->connect(SceneStringName(pressed), callable_mp(this, &ExportProblemPanel::_row_pressed).bind(i));
			row->add_child(button);
		}
	}
	_update_style();
	_update_heading();
}

void ExportProblemPanel::_update_style() {
	updating_style = true; // An own override changes the theme again.
	Ref<StyleBoxFlat> style = get_theme_stylebox(SceneStringName(panel), SNAME("PanelForeground"))->duplicate();
	if (style.is_valid()) {
		Color border = get_theme_color(blocking_count > 0 ? SNAME("error_color") : SNAME("warning_color"), EditorStringName(Editor));
		border.a = 0.5;
		style->set_border_width_all(MAX(1, Math::round(EDSCALE)));
		style->set_border_color(border);
		style->set_content_margin_all(8 * EDSCALE);
		add_theme_style_override(SceneStringName(panel), style);
	}
	updating_style = false;
}

void ExportProblemPanel::_update_heading() {
	if (!is_inside_tree()) {
		return;
	}
	const int hint_count = problems.size() - blocking_count;
	const bool blocked = blocking_count > 0;
	const String hint_text = vformat(TTRN("%d hint", "%d hints", hint_count), hint_count);
	heading->set_text(blocked ? vformat(TTRN("%d problem to solve", "%d problems to solve", blocking_count), blocking_count) : hint_text);
	heading->set_visible(!compact);

	fold_button->set_text(blocked ? vformat(TTRN("%d problem", "%d problems", blocking_count), blocking_count) : hint_text);
	fold_button->set_button_icon(get_editor_theme_icon(blocked ? SNAME("StatusError") : SNAME("StatusWarning")));
	fold_arrow->set_button_icon(get_editor_theme_icon(fold_button->is_pressed() ? SNAME("GuiTreeArrowDown") : SNAME("GuiTreeArrowRight")));
	const Color color = get_theme_color(blocked ? SNAME("error_color") : SNAME("warning_color"), EditorStringName(Editor));
	for (const StringName &item : { SceneStringName(font_color), StringName("font_hover_color"), StringName("font_pressed_color"), StringName("font_hover_pressed_color"), StringName("font_focus_color") }) {
		fold_button->add_theme_color_override(item, color);
	}
	fold_row->set_visible(compact);
	scroll_area->set_visible(!compact || fold_button->is_pressed());
	_update_height();
}

void ExportProblemPanel::_update_height() {
	const int needed = rows->get_combined_minimum_size().height;
	scroll_area->set_custom_minimum_size(Size2(0, height_limit > 0 ? MIN(needed, height_limit) : needed));
}

void ExportProblemPanel::_fold_arrow_pressed() {
	fold_button->set_pressed_no_signal(!fold_button->is_pressed());
	_update_heading();
}

void ExportProblemPanel::_row_pressed(int p_index) {
	emit_signal(SNAME("solve_requested"), p_index);
}

void ExportProblemPanel::set_problems(const Vector<ExportProblem> &p_problems, int p_blocking_count) {
	set_visible(!p_problems.is_empty());
	if (problems == p_problems) {
		return; // The button that was pressed keeps the focus.
	}
	problems = p_problems;
	blocking_count = p_blocking_count;
	_fill();
}

void ExportProblemPanel::set_compact(bool p_compact) {
	if (compact != p_compact) {
		compact = p_compact;
		fold_button->set_pressed_no_signal(false);
		_update_heading();
	}
}

void ExportProblemPanel::set_height_limit(int p_height) {
	if (height_limit != p_height) {
		height_limit = p_height;
		_update_height();
	}
}

ExportProblemPanel::ExportProblemPanel() {
	VBoxContainer *main_vb = memnew(VBoxContainer);
	add_child(main_vb);

	heading = memnew(Label);
	heading->set_theme_type_variation("HeaderSmall");
	heading->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	heading->set_focus_mode(FOCUS_ACCESSIBILITY);
	main_vb->add_child(heading);

	fold_row = memnew(HBoxContainer);
	fold_row->add_theme_constant_override("separation", 0);
	fold_row->hide();
	main_vb->add_child(fold_row);

	// A button has room for one icon, and that is the sign.
	fold_arrow = memnew(Button);
	fold_arrow->set_flat(true);
	fold_arrow->set_focus_mode(FOCUS_NONE); // The text beside it does the same.
	fold_arrow->connect(SceneStringName(pressed), callable_mp(this, &ExportProblemPanel::_fold_arrow_pressed));
	fold_row->add_child(fold_arrow);

	fold_button = memnew(Button);
	fold_button->set_flat(true);
	fold_button->set_toggle_mode(true);
	fold_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	fold_button->set_h_size_flags(SIZE_EXPAND_FILL);
	for (const StringName item : { "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color" }) {
		fold_button->add_theme_color_override(item, Color(1, 1, 1)); // The sign keeps its own color.
	}
	fold_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	fold_button->connect(SceneStringName(pressed), callable_mp(this, &ExportProblemPanel::_update_heading));
	fold_row->add_child(fold_button);

	scroll_area = memnew(ScrollContainer);
	scroll_area->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll_area->set_follow_focus(true);
	main_vb->add_child(scroll_area);

	rows = memnew(VBoxContainer);
	rows->set_h_size_flags(SIZE_EXPAND_FILL);
	rows->connect(SceneStringName(minimum_size_changed), callable_mp(this, &ExportProblemPanel::_update_height), CONNECT_DEFERRED);
	scroll_area->add_child(rows);

	hide();
}
