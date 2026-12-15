/**************************************************************************/
/*  data_serialize_layout_dialog.cpp                                      */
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

#include "data_serialize_layout_dialog.h"

#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/data/data_transfer_style.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/tree.h"

// The order of BinaryLayout.FieldKind (fixed from 0.3.3, only appended).
static const char *KIND_NAMES = "int8,int16,int32,int64,uint8,uint16,uint32,uint64,float32,float64,bool,text,vector2,vector3,color,object";
static constexpr int KIND_TEXT = 11;
static constexpr int KIND_OBJECT = 15;

void DataSerializeLayoutDialog::_fill() {
	filling = true;
	fields_tree->clear();
	TreeItem *root = fields_tree->create_item();
	const int count = layout->call("get_field_count");
	for (int i = 0; i < count; i++) {
		const int kind = layout->call("get_field_kind", i);
		const int field_size = layout->call("get_field_size", i);
		TreeItem *item = fields_tree->create_item(root);
		item->set_metadata(0, i);
		item->set_text(0, layout->call("get_field_name", i));
		item->set_cell_mode(1, TreeItem::CELL_MODE_RANGE);
		item->set_text(1, KIND_NAMES);
		item->set_range(1, kind);
		item->set_editable(1, kind != KIND_OBJECT);
		if (kind == KIND_TEXT) {
			item->set_cell_mode(2, TreeItem::CELL_MODE_RANGE);
			item->set_range_config(2, 1, 65535, 1);
			item->set_range(2, field_size);
			item->set_editable(2, true);
			item->set_suffix(2, TTR("bytes"));
		} else {
			item->set_text(2, vformat(TTR("%d bytes"), field_size));
			item->set_custom_color(2, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
		}
		item->set_text_alignment(2, HORIZONTAL_ALIGNMENT_RIGHT);
	}
	set_title(vformat(TTR(U"Binary Layout · %d bytes per record"), int64_t(layout->call("get_record_size"))));
	filling = false;
}

void DataSerializeLayoutDialog::_item_edited() {
	if (filling || layout.is_null()) {
		return;
	}
	TreeItem *item = fields_tree->get_edited();
	ERR_FAIL_NULL(item);
	const int index = item->get_metadata(0);
	const int column = fields_tree->get_edited_column();
	if (column == 1) {
		layout->call("set_field_kind", index, int(item->get_range(1)));
	} else if (column == 2) {
		layout->call("set_field_size", index, int(item->get_range(2)));
	}
	// A refused change (a kind that cannot hold the field) is shown as it is: the table is read again from the layout.
	callable_mp(this, &DataSerializeLayoutDialog::_fill).call_deferred();
	emit_signal(SNAME("layout_changed"));
}

void DataSerializeLayoutDialog::popup_for(const Ref<Resource> &p_layout) {
	layout = p_layout;
	ERR_FAIL_COND(layout.is_null());
	_fill();
	DataTransferStyle::popup_in_editor(this, Size2(520, 380) * EDSCALE);
}

void DataSerializeLayoutDialog::_bind_methods() {
	ADD_SIGNAL(MethodInfo("layout_changed"));
}

DataSerializeLayoutDialog::DataSerializeLayoutDialog() {
	set_ok_button_text(TTR("Close"));
	set_title(TTR("Binary Layout"));
	set_theme_type_variation(SNAME("FileDataDialog"));
	get_ok_button()->set_theme_type_variation(SNAME("FileDataButton"));
	fields_tree = memnew(Tree);
	DataTransferStyle::apply_table(fields_tree);
	fields_tree->set_columns(3);
	fields_tree->set_column_titles_visible(true);
	fields_tree->set_column_title(0, TTR("Field"));
	fields_tree->set_column_title(1, TTR("Type"));
	fields_tree->set_column_title(2, TTR("Size"));
	DataTransferStyle::align_titles_left(fields_tree); // As the table titles of the mock-ups.
	fields_tree->set_column_expand_ratio(0, 3);
	fields_tree->set_column_expand_ratio(1, 2);
	fields_tree->set_column_expand_ratio(2, 2);
	fields_tree->set_hide_root(true);
	fields_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	fields_tree->connect("item_edited", callable_mp(this, &DataSerializeLayoutDialog::_item_edited));
	add_child(fields_tree);
}
