/**************************************************************************/
/*  export_section.cpp                                                    */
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

#include "export_section.h"

#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/resources/style_box_flat.h"

void ExportSection::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			if (!updating_style) {
				_update_style();
			}
			_update_summary(summary->get_text(), summary_is_error);
		} break;
	}
}

void ExportSection::_update_summary(const String &p_text, bool p_is_error) {
	summary->set_text(p_text);
	if (is_inside_tree()) {
		summary->add_theme_color_override(SceneStringName(font_color), get_theme_color(p_is_error ? SNAME("error_color") : SNAME("font_disabled_color"), EditorStringName(Editor)));
	}
}

void ExportSection::_update_style() {
	// The panel of the old tabs. On the one of a FoldableContainer the fields have the color of the background.
	updating_style = true; // An own override changes the theme again.
	Ref<StyleBoxFlat> style = get_theme_stylebox(SceneStringName(panel), SNAME("TabContainer"))->duplicate();
	if (style.is_valid()) {
		style->set_corner_radius(CORNER_TOP_LEFT, 0);
		style->set_corner_radius(CORNER_TOP_RIGHT, 0);
		add_theme_style_override(SceneStringName(panel), style);
	}
	updating_style = false;
}

void ExportSection::_add(Control *p_control, Control *p_row, const Vector<String> &p_words, bool p_note) {
	Option option;
	option.control = p_control;
	option.row = p_row;
	option.words = p_words;
	option.note = p_note;
	options.push_back(option);
	content->add_child(p_row);
}

ExportSection::Option *ExportSection::_find_option(const Control *p_control) {
	for (Option &option : options) {
		if (option.control == p_control) {
			return &option;
		}
	}
	ERR_FAIL_V_MSG(nullptr, "The control is no option of this section.");
}

// No text decides how narrow the window can get.
void ExportSection::_wrap(Label *p_label) {
	if (p_label) {
		p_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		p_label->set_custom_minimum_size(Size2(240 * EDSCALE, 0)); // Without it the text is as high as it has letters.
	}
}

VBoxContainer *ExportSection::add_option(const String &p_label, Control *p_control) {
	VBoxContainer *row = memnew(VBoxContainer);
	row->add_margin_child(p_label, p_control);
	_wrap(Object::cast_to<Label>(row->get_child(0)));
	OptionButton *list = Object::cast_to<OptionButton>(p_control);
	if (list) {
		list->set_fit_to_longest_item(false);
		list->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	}
	_add(p_control, row, { p_label }, false);
	return row;
}

void ExportSection::add_control(Control *p_control, const Vector<String> &p_words) {
	_add(p_control, p_control, p_words, false);
}

void ExportSection::add_note(Control *p_control) {
	_wrap(Object::cast_to<Label>(p_control));
	_add(p_control, p_control, Vector<String>(), true);
}

void ExportSection::set_option_default(const Control *p_control, bool p_is_default) {
	Option *option = _find_option(p_control);
	ERR_FAIL_NULL(option);
	option->is_default = p_is_default; // The row stays until the next search, so that nothing goes away while somebody types.
}

void ExportSection::set_option_available(const Control *p_control, bool p_available) {
	Option *option = _find_option(p_control);
	ERR_FAIL_NULL(option);
	if (option->available != p_available) {
		option->available = p_available;
		option->row->set_visible(_is_found(*option));
	}
}

void ExportSection::set_summary(const String &p_text, bool p_is_error) {
	summary_text = p_text;
	summary_is_error = p_is_error;
	if (filter_text.is_empty() && !only_not_default) {
		_update_summary(p_text, p_is_error);
	}
}

bool ExportSection::_is_found(const Option &p_option) const {
	const bool filtering = !filter_text.is_empty() || only_not_default;
	if (!p_option.available || (filtering && p_option.note) || (only_not_default && p_option.is_default)) {
		return false;
	}
	if (filter_text.is_empty() || atr(get_title()).containsn(filter_text) || get_title().containsn(filter_text)) {
		return true;
	}
	for (const String &word : p_option.words) {
		if (atr(word).containsn(filter_text) || word.containsn(filter_text)) {
			return true;
		}
	}
	return false;
}

int ExportSection::filter_options(const String &p_text, bool p_only_not_default) {
	filter_text = p_text;
	only_not_default = p_only_not_default;
	int count = 0;
	for (const Option &option : options) {
		const bool found = _is_found(option);
		option.row->set_visible(found);
		count += found && !option.note ? 1 : 0;
	}
	if (p_text.is_empty() && !p_only_not_default) {
		_update_summary(summary_text, summary_is_error);
	}
	return count;
}

void ExportSection::show_found(int p_count) {
	const String found = filter_text.is_empty() ? TTRN("%d not default", "%d not default", p_count) : TTRN("%d found", "%d found", p_count);
	_update_summary(vformat(found, p_count), false);
}

ExportSection::ExportSection(const StringName &p_id, const String &p_title) :
		FoldableContainer(p_title) {
	id = p_id;
	set_folded(true);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_title_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);

	content = memnew(VBoxContainer);
	add_child(content);

	summary = memnew(Label);
	summary->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Translated already.
	summary->set_focus_mode(FOCUS_ACCESSIBILITY);
	summary->set_mouse_filter(MOUSE_FILTER_IGNORE); // A click on it folds the section.
	add_title_bar_control(summary);
}
