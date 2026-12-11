/**************************************************************************/
/*  file_data_lock_bar.cpp                                                */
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

#include "file_data_lock_bar.h"

#include "core/object/callable_mp.h"
#include "editor/data/file_data_style.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/scene_string_names.h"

void FileDataLockBar::_update() {
	const bool locked = document.is_valid() && document->get_mode() == EditorDataDocument::MODE_EDIT;
	set_visible(locked);
	if (!locked) {
		return;
	}
	const String dock = String(document->get_edited_in());
	updating = true;
	note->set_text(dock.is_empty() ? TTR("Edited in a dock. Read-only here.") : vformat(TTR("Edited in the %s dock. Read-only here."), dock));
	add_theme_style_override(SceneStringName(panel), FileDataStyle::make_box(FileDataStyle::NOTICE_BACKGROUND, EDSCALE, 10, 5));
	note->add_theme_color_override(SceneStringName(font_color), FileDataStyle::NOTICE_TEXT);
	const Ref<StyleBoxFlat> normal = FileDataStyle::make_box(FileDataStyle::BUTTON, EDSCALE, 7, 3, 3);
	switch_button->add_theme_style_override(SNAME("normal"), normal);
	switch_button->add_theme_style_override(SceneStringName(pressed), normal);
	switch_button->add_theme_style_override(SceneStringName(hover), FileDataStyle::make_box(FileDataStyle::BUTTON.lightened(0.08), EDSCALE, 7, 3, 3));
	switch_button->add_theme_color_override(SceneStringName(font_color), Color::html("dfe4ec"));
	updating = false;
}

void FileDataLockBar::_switch_pressed() {
	if (document.is_valid()) {
		document->set_mode(EditorDataDocument::MODE_VIEW);
	}
}

void FileDataLockBar::set_document(const Ref<EditorDataDocument> &p_document) {
	if (document.is_valid()) {
		document->disconnect(SNAME("mode_changed"), callable_mp(this, &FileDataLockBar::_mode_changed));
	}
	document = p_document;
	if (document.is_valid()) {
		document->connect(SNAME("mode_changed"), callable_mp(this, &FileDataLockBar::_mode_changed));
	}
	_update();
}

void FileDataLockBar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			if (!updating) {
				_update();
			}
		} break;
	}
}

FileDataLockBar::FileDataLockBar() {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(row);
	note = memnew(Label);
	row->add_child(note);
	switch_button = memnew(Button);
	switch_button->set_text(TTR("Switch to View Mode"));
	switch_button->set_tooltip_text(TTR("Make the text editable again. The dock shows the file read-only."));
	switch_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataLockBar::_switch_pressed));
	row->add_child(switch_button);
	set_visible(false);
}
