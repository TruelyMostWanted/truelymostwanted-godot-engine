/**************************************************************************/
/*  sqlite_database_dock_prompts.cpp                                      */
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

#include "sqlite_database_dock_prompts.h"

#include "sqlite_database_dock_rows.h"

#include "core/object/callable_mp.h"
#include "editor/data/data_transfer_style.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/scene_string_names.h"

// SQLiteDatabaseDockChangeTypeDialog

void SQLiteDatabaseDockChangeTypeDialog::_bind_methods() {
	ADD_SIGNAL(MethodInfo("type_confirmed", PropertyInfo(Variant::STRING, "column"), PropertyInfo(Variant::STRING, "type")));
}

void SQLiteDatabaseDockChangeTypeDialog::_update() {
	const String type = to_option->get_item_text(to_option->get_selected());
	rebuild_label->set_text(vformat(TTR("This rebuilds the table %s."), table));
	const Ref<SQLiteDatabase> database = SQLiteDatabaseDockRows::open_connection(database_path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	if (database.is_null()) {
		lost_label->set_text(TTR("The database can't be read."));
		get_ok_button()->set_disabled(true);
		return;
	}
	const SQLiteDatabaseDockSchema::ConversionReport report = SQLiteDatabaseDockSchema::check_conversion(database, table, column, type);
	database->close();
	if (report.lost == 0) {
		lost_label->set_text(vformat(TTRN("All %d value converts.", "All %d values convert.", (int)report.total), (int)report.total));
	} else {
		lost_label->set_text(vformat(TTR("%d of %d values cannot be converted and become NULL: %s."), (int)report.lost, (int)report.total, String(", ").join(report.examples)));
	}
	get_ok_button()->set_disabled(false);
}

void SQLiteDatabaseDockChangeTypeDialog::_confirmed() {
	emit_signal(SNAME("type_confirmed"), column, to_option->get_item_text(to_option->get_selected()));
}

void SQLiteDatabaseDockChangeTypeDialog::popup_for(const String &p_database_path, const String &p_table, const String &p_column, const String &p_type) {
	database_path = p_database_path;
	table = p_table;
	column = p_column;
	set_title(vformat(TTR(U"Change Type · %s"), p_column));
	from_edit->set_text(p_type);
	// The new type defaults to the first one that differs.
	int select = 0;
	for (int i = 0; i < to_option->get_item_count(); i++) {
		if (to_option->get_item_text(i) != p_type.to_upper()) {
			select = i;
			break;
		}
	}
	to_option->select(select);
	_update();
	popup_centered_clamped(Size2(480, 0) * EDSCALE, 0.9);
}

void SQLiteDatabaseDockChangeTypeDialog::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	SQLiteDatabaseDockStyle::style_line_edit(from_edit);
	SQLiteDatabaseDockStyle::style_option_button(to_option);
	SQLiteDatabaseDockStyle::style_label(from_label, SNAME("FileDataTypeLabel"));
	SQLiteDatabaseDockStyle::style_label(to_label, SNAME("FileDataTypeLabel"));
	SQLiteDatabaseDockStyle::style_label(rebuild_label, SNAME("FileDataWarningLabel"));
	SQLiteDatabaseDockStyle::style_label(lost_label, SNAME("FileDataLabel"));
	SQLiteDatabaseDockStyle::style_label(clauses_label, SNAME("FileDataLabel"));
	SQLiteDatabaseDockStyle::style_label(undo_label, SNAME("FileDataSmallDimLabel"));
	get_ok_button()->set_text(TTR("Rebuild Table"));
}

void SQLiteDatabaseDockChangeTypeDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_apply_style();
	}
}

SQLiteDatabaseDockChangeTypeDialog::SQLiteDatabaseDockChangeTypeDialog() {
	SQLiteDatabaseDockStyle::style_dialog(this);
	set_ok_button_text(TTR("Rebuild Table"));
	connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDockChangeTypeDialog::_confirmed));

	VBoxContainer *vbox = memnew(VBoxContainer);
	vbox->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(vbox);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->add_theme_constant_override("h_separation", 8 * EDSCALE);
	grid->add_theme_constant_override("v_separation", 8 * EDSCALE);
	vbox->add_child(grid);

	from_label = memnew(Label(TTR("From")));
	from_label->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	grid->add_child(from_label);
	from_edit = memnew(LineEdit);
	from_edit->set_editable(false);
	from_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	grid->add_child(from_edit);

	to_label = memnew(Label(TTR("To")));
	grid->add_child(to_label);
	to_option = memnew(OptionButton);
	to_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	for (const String &type : SQLiteDatabaseDockSchema::get_type_names()) {
		to_option->add_item(type);
	}
	to_option->connect(SceneStringName(item_selected), callable_mp(this, &SQLiteDatabaseDockChangeTypeDialog::_update).unbind(1));
	grid->add_child(to_option);

	rebuild_label = memnew(Label);
	vbox->add_child(rebuild_label);
	lost_label = memnew(Label);
	lost_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	lost_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	vbox->add_child(lost_label);
	clauses_label = memnew(Label(TTR("UNIQUE, CHECK and FOREIGN KEY clauses of the table are lost.")));
	clauses_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	clauses_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	vbox->add_child(clauses_label);
	undo_label = memnew(Label(TTR("This cannot be undone.")));
	vbox->add_child(undo_label);
	DataTransferStyle::arrange_footer(this);
}

// SQLiteDatabaseDockUnsavedDialog

void SQLiteDatabaseDockUnsavedDialog::_bind_methods() {
	ADD_SIGNAL(MethodInfo("save_requested"));
	ADD_SIGNAL(MethodInfo("discard_requested"));
}

void SQLiteDatabaseDockUnsavedDialog::_save_confirmed() {
	emit_signal(SNAME("save_requested"));
}

void SQLiteDatabaseDockUnsavedDialog::_discard_pressed() {
	hide();
	emit_signal(SNAME("discard_requested"));
}

void SQLiteDatabaseDockUnsavedDialog::popup_for(const String &p_table, int p_pending) {
	message_label->set_text(vformat(TTRN("The table %s has %d pending row change.", "The table %s has %d pending row changes.", p_pending), p_table, p_pending));
	popup_centered_clamped(Size2(440, 0) * EDSCALE, 0.9);
}

void SQLiteDatabaseDockUnsavedDialog::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	SQLiteDatabaseDockStyle::style_button(discard_button);
	SQLiteDatabaseDockStyle::style_label(message_label, SNAME("FileDataLabel"));
	SQLiteDatabaseDockStyle::style_label(note_label, SNAME("FileDataSmallDimLabel"));
}

void SQLiteDatabaseDockUnsavedDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_apply_style();
	}
}

SQLiteDatabaseDockUnsavedDialog::SQLiteDatabaseDockUnsavedDialog() {
	SQLiteDatabaseDockStyle::style_dialog(this);
	set_title(TTR("Unsaved rows"));
	set_ok_button_text(TTR("Save and Continue"));
	connect(SceneStringName(confirmed), callable_mp(this, &SQLiteDatabaseDockUnsavedDialog::_save_confirmed));
	discard_button = add_button(TTR("Discard"), false);
	discard_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteDatabaseDockUnsavedDialog::_discard_pressed));
	// The order of the mock-up, all right: Cancel, Discard, Save and Continue.
	DataTransferStyle::arrange_footer(this);
	Node *row = get_ok_button()->get_parent();
	row->move_child(discard_button, -1);
	row->move_child(get_ok_button(), -1);

	VBoxContainer *vbox = memnew(VBoxContainer);
	vbox->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(vbox);
	message_label = memnew(Label);
	message_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	vbox->add_child(message_label);
	note_label = memnew(Label(TTR("A change to the columns or a statement that changes data needs saved rows.")));
	note_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	note_label->set_custom_minimum_size(Size2(400, 0) * EDSCALE);
	vbox->add_child(note_label);
}
