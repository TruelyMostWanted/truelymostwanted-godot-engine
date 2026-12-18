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
	// Paired with the note of the docks, "Locked while this file is open in the script editor." (#879).
	note->set_text(dock.is_empty() ? TTR("Locked while this file is edited in a dock. Switch to View Mode to edit it here.") : vformat(TTR("Locked while this file is edited in the %s dock. Switch to View Mode to edit it here."), dock));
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

FileDataLockBar::FileDataLockBar() {
	set_theme_type_variation(SNAME("FileDataNoticeBar"));
	// The note, then the button on a line of its own, left-aligned (`modes.png`).
	VBoxContainer *row = memnew(VBoxContainer);
	row->set_theme_type_variation(SNAME("FileDataGapStack"));
	add_child(row);
	note = memnew(Label);
	note->set_theme_type_variation(SNAME("FileDataNoticeLabel"));
	note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	row->add_child(note);
	switch_button = memnew(Button);
	switch_button->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
	switch_button->set_theme_type_variation(SNAME("FileDataButton"));
	switch_button->set_text(TTR("Switch to View Mode"));
	switch_button->set_tooltip_text(TTR("Make the text editable again. The dock shows the file read-only."));
	switch_button->connect(SceneStringName(pressed), callable_mp(this, &FileDataLockBar::_switch_pressed));
	row->add_child(switch_button);
	set_visible(false);
}
