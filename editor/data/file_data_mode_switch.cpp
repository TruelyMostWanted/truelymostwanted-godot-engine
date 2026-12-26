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
	return button;
}

void FileDataModeSwitch::_update() {
	const bool has_document = document.is_valid();
	const bool unavailable = !unavailable_note.is_empty();
	const bool owner = owner_changed.is_valid();
	set_visible(has_document || unavailable || owner);
	const bool edit = unavailable || (owner ? owner_edit : has_document && document->get_mode() == EditorDataDocument::MODE_EDIT);
	view_button->set_pressed_no_signal(!edit);
	edit_button->set_pressed_no_signal(edit);
	view_button->set_disabled(unavailable);
	edit_button->set_disabled(unavailable || (owner && !owner_note.is_empty()));
	const String tip = unavailable ? unavailable_note : String();
	view_button->set_tooltip_text(unavailable ? tip : TTR("View Mode: the text is edited in the script editor. The dock shows it read-only."));
	edit_button->set_tooltip_text(unavailable ? tip : TTR("Edit Mode: the dock edits the file. The script editor is locked and follows every change."));

	if (owner && !unavailable) {
		view_button->set_tooltip_text(TTR("View Mode: the dock shows the file read-only."));
		edit_button->set_tooltip_text(owner_note.is_empty() ? TTR("Edit Mode: the dock edits the file. Only Save writes it.") : owner_note);
	}

	// The parts of the mock-up: gray, the active one blue and bold.
	for (Button *button : { view_button, edit_button }) {
		button->set_theme_type_variation(button->is_pressed() ? SNAME("FileDataActiveModeButton") : SNAME("FileDataModeButton"));
	}
}

void FileDataModeSwitch::_view_pressed() {
	if (owner_changed.is_valid()) {
		owner_edit = false;
		_update();
		owner_changed.call(false);
		return;
	}
	if (document.is_valid()) {
		document->set_mode(EditorDataDocument::MODE_VIEW);
	}
	_update();
}

void FileDataModeSwitch::_edit_pressed() {
	if (owner_changed.is_valid()) {
		owner_edit = true;
		_update();
		owner_changed.call(true);
		return;
	}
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

void FileDataModeSwitch::set_owner_mode(const Callable &p_changed, bool p_edit, const String &p_edit_note) {
	owner_changed = p_changed;
	owner_edit = p_edit;
	owner_note = p_edit_note;
	_update();
}

FileDataModeSwitch::FileDataModeSwitch() {
	set_theme_type_variation(SNAME("FileDataModeFrame"));
	HBoxContainer *parts = memnew(HBoxContainer);
	parts->set_theme_type_variation(SNAME("FileDataJoinedRow"));
	add_child(parts);
	view_button = _make_part(TTR("View Mode"));
	view_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataModeSwitch::_view_pressed));
	parts->add_child(view_button);
	edit_button = _make_part(TTR("Edit Mode"));
	edit_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataModeSwitch::_edit_pressed));
	parts->add_child(edit_button);
	_update();
}
