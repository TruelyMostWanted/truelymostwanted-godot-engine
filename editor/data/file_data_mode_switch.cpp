/**************************************************************************/
/*  file_data_mode_switch.cpp                                             */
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

#include "file_data_mode_switch.h"

#include "core/object/callable_mp.h"
#include "editor/data/file_data_style.h"
#include "editor/gui/editor_toaster.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/scene_string_names.h"

static Button *_make_part(const String &p_text) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_toggle_mode(true);
	button->set_focus_mode(Control::FOCUS_NONE); // The keys stay with the table.
	button->set_theme_type_variation("FlatButton");
	return button;
}

void FileDataModeSwitch::_update() {
	const bool has_document = document.is_valid();
	const bool unavailable = !unavailable_note.is_empty();
	set_visible(has_document || unavailable);
	const bool edit = unavailable || (has_document && document->get_mode() == EditorDataDocument::MODE_EDIT);
	view_button->set_pressed_no_signal(!edit);
	edit_button->set_pressed_no_signal(edit);
	view_button->set_disabled(unavailable);
	edit_button->set_disabled(unavailable);
	const String tip = unavailable ? unavailable_note : String();
	view_button->set_tooltip_text(unavailable ? tip : TTR("View Mode: the text is edited in the script editor. The dock shows it read-only."));
	edit_button->set_tooltip_text(unavailable ? tip : TTR("Edit Mode: the dock edits the file. The script editor is locked and follows every change."));

	updating = true;
	add_theme_style_override(SceneStringName(panel), FileDataStyle::make_box(FileDataStyle::BORDER, EDSCALE, 0, 0, 3, FileDataStyle::BORDER, 1));
	// The parts of the mock-up: gray, the active one blue and bold.
	const float scale = EDSCALE;
	for (Button *button : { view_button, edit_button }) {
		const bool active = button->is_pressed();
		const Color fill = active ? FileDataStyle::ACCENT : FileDataStyle::BUTTON;
		Ref<StyleBoxFlat> box = FileDataStyle::make_box(fill, scale, 10, 4);
		button->add_theme_style_override(SNAME("normal"), box);
		button->add_theme_style_override(SceneStringName(pressed), box);
		button->add_theme_style_override(SNAME("disabled"), box);
		button->add_theme_style_override(SceneStringName(hover), FileDataStyle::make_box(active ? fill : fill.lightened(0.08), scale, 10, 4));
		button->add_theme_style_override(SNAME("hover_pressed"), box);
		const Color text = active ? Color(1, 1, 1) : Color::html("dfe4ec");
		for (const StringName &name : { StringName("font_color"), StringName("font_pressed_color"), StringName("font_hover_color"), StringName("font_hover_pressed_color"), StringName("font_disabled_color") }) {
			button->add_theme_color_override(name, text);
		}
	}
	updating = false;
}

void FileDataModeSwitch::_view_pressed() {
	if (document.is_valid()) {
		document->set_mode(EditorDataDocument::MODE_VIEW);
	}
	_update();
}

void FileDataModeSwitch::_edit_pressed() {
	if (document.is_null()) {
		return;
	}
	document->set_edited_in(dock);
	document->set_mode(EditorDataDocument::MODE_EDIT);
	if (document->get_mode() != EditorDataDocument::MODE_EDIT) {
		document->set_edited_in(StringName());
		const String note = document->can_edit();
		if (!note.is_empty() && EditorToaster::get_singleton()) {
			EditorToaster::get_singleton()->popup_str(note, EditorToaster::SEVERITY_WARNING);
		}
	}
	_update();
}

void FileDataModeSwitch::set_document(const Ref<EditorDataDocument> &p_document, const StringName &p_dock) {
	if (document.is_valid()) {
		document->disconnect(SNAME("mode_changed"), callable_mp(this, &FileDataModeSwitch::_mode_changed));
	}
	document = p_document;
	dock = p_dock;
	if (document.is_valid()) {
		document->connect(SNAME("mode_changed"), callable_mp(this, &FileDataModeSwitch::_mode_changed));
	}
	_update();
}

void FileDataModeSwitch::set_unavailable(const String &p_note) {
	unavailable_note = p_note;
	_update();
}

void FileDataModeSwitch::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			if (!updating) {
				_update();
			}
		} break;
	}
}

FileDataModeSwitch::FileDataModeSwitch() {
	HBoxContainer *parts = memnew(HBoxContainer);
	parts->add_theme_constant_override("separation", 0);
	add_child(parts);
	view_button = _make_part(TTR("View Mode"));
	view_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataModeSwitch::_view_pressed));
	parts->add_child(view_button);
	edit_button = _make_part(TTR("Edit Mode"));
	edit_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataModeSwitch::_edit_pressed));
	parts->add_child(edit_button);
	_update();
}
