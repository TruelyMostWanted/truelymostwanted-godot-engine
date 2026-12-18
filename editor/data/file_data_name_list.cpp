/**************************************************************************/
/*  file_data_name_list.cpp                                               */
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

#include "file_data_name_list.h"

#include "core/object/callable_mp.h"
#include "editor/data/file_data_tree_model.h"
#include "scene/gui/scroll_bar.h"
#include "scene/scene_string_names.h"

void FileDataNameList::_queue_fit() {
	if (fit_queued) {
		return;
	}
	fit_queued = true;
	callable_mp(this, &FileDataNameList::_fit).call_deferred();
}

void FileDataNameList::_fit() {
	fit_queued = false;
	if (!get_root() || !get_root()->get_first_child()) {
		return;
	}
	_fit_names();
	// The height of a drawn row: the font, the icon, the margins and the separation of the theme (#879).
	const float row_height = get_item_rect(get_root()->get_first_child()).size.height;
	const Ref<StyleBox> panel = get_theme_stylebox(SceneStringName(panel));
	set_custom_minimum_size(Size2(0, Math::ceil(row_height * 3 + (panel.is_valid() ? panel->get_minimum_size().height : 0))));
	if (get_selected()) {
		scroll_to_item(get_selected());
	}
}

void FileDataNameList::_fit_names() {
	const Ref<StyleBox> panel = get_theme_stylebox(SceneStringName(panel));
	float room = get_size().width - (panel.is_valid() ? panel->get_minimum_size().width : 0) - get_theme_constant(SNAME("item_margin"));
	if (get_vscroll_bar()->is_visible()) {
		room -= get_vscroll_bar()->get_combined_minimum_size().width;
	}
	room -= get_column_minimum_width(1);
	for (TreeItem *item = get_root()->get_first_child(); item; item = item->get_next()) {
		const String name = item->get_metadata(1);
		item->set_text(0, name);
		if (room <= 0 || item->get_minimum_size(0).width <= room) {
			continue;
		}
		// The longest shortened name that fits.
		int low = 5;
		int high = name.length() - 1;
		while (low < high) {
			const int middle = (low + high + 1) / 2;
			item->set_text(0, FileDataTreeModel::elide_middle(name, middle));
			if (item->get_minimum_size(0).width <= room) {
				low = middle;
			} else {
				high = middle - 1;
			}
		}
		item->set_text(0, FileDataTreeModel::elide_middle(name, low));
	}
}

void FileDataNameList::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED:
		case NOTIFICATION_THEME_CHANGED: {
			_queue_fit();
		} break;
	}
}

TreeItem *FileDataNameList::add_row(const String &p_name, const String &p_note) {
	TreeItem *item = create_item(get_root());
	item->set_metadata(1, p_name);
	item->set_text(0, p_name);
	item->set_text_overrun_behavior(0, TextServer::OVERRUN_NO_TRIMMING); // The column grows to the name.
	item->set_text(1, p_note);
	item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
	item->set_text_overrun_behavior(1, trims_notes ? TextServer::OVERRUN_TRIM_ELLIPSIS : TextServer::OVERRUN_NO_TRIMMING);
	_queue_fit();
	return item;
}

String FileDataNameList::get_file_text(const String &p_path, bool p_unsaved) {
	return p_path.get_file() + (p_unsaved ? " (*)" : "");
}

FileDataNameList::FileDataNameList(bool p_trims_notes) {
	trims_notes = p_trims_notes;
	set_theme_type_variation(SNAME("FileDataList"));
	set_columns(2);
	set_hide_root(true);
	set_column_expand(0, false); // As wide as the longest name.
	set_column_expand(1, true);
	set_column_clip_content(1, trims_notes);
	set_select_mode(Tree::SELECT_ROW); // The selection covers the name and its note.
	set_v_size_flags(Control::SIZE_EXPAND_FILL);
	get_vscroll_bar()->connect(SceneStringName(visibility_changed), callable_mp(this, &FileDataNameList::_queue_fit));
}
