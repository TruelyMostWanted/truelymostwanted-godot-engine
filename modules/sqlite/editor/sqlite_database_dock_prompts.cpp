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
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/scene_string_names.h"

// SQLiteDatabaseDockPlanView

static constexpr int DOCK_PLAN_VISIBLE_LINES = 6;

void SQLiteDatabaseDockPlanView::make(VBoxContainer *p_body) {
	head_label = DataTransferStyle::make_wrap_label(String(), SNAME("FileDataLabel"), 400);
	p_body->add_child(head_label);
	list_panel = memnew(PanelContainer);
	p_body->add_child(list_panel);
	list_scroll = memnew(ScrollContainer);
	list_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	list_panel->add_child(list_scroll);
	list = memnew(VBoxContainer);
	list->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	list_scroll->add_child(list);
	note_label = DataTransferStyle::make_wrap_label(String(), SNAME("FileDataSmallDimLabel"), 400);
	p_body->add_child(note_label);
	undo_label = DataTransferStyle::make_label(TTR("This cannot be undone."), SNAME("FileDataSmallDimLabel"));
	p_body->add_child(undo_label);
}

void SQLiteDatabaseDockPlanView::_add_line(const SQLiteDatabaseDockSchema::TablePart &p_part, bool p_of_others) {
	using Kind = SQLiteDatabaseDockSchema::TablePart::Kind;
	String kind;
	String text = p_part.sql;
	switch (p_part.kind) {
		case Kind::RULE: {
			kind = TTR("Rule");
		} break;
		case Kind::INDEX: {
			kind = TTR("Index");
			text = p_part.name;
		} break;
		case Kind::TRIGGER: {
			kind = TTR("Trigger");
			text = p_of_others ? vformat(TTR("%s (table %s)"), p_part.name, SQLiteDatabaseDockSchema::get_trigger_table(p_part.sql)) : p_part.name;
		} break;
		case Kind::VIEW: {
			kind = TTR("View");
			text = p_part.name;
		} break;
		case Kind::FOREIGN_KEY: {
			kind = TTR("Foreign key");
			text = vformat(TTR("%s (table %s)"), p_part.sql, p_part.name);
		} break;
		case Kind::COLUMN: {
			kind = TTR("Column");
		} break;
		case Kind::COMMENT: {
			kind = TTR("Comment");
		} break;
		case Kind::TABLE: {
			kind = TTR("Table");
		} break;
	}
	HBoxContainer *line = memnew(HBoxContainer);
	line->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED); // SQL and names are shown as they are.
	line->add_child(DataTransferStyle::make_label(kind, SNAME("FileDataTypeLabel"), 84));
	Label *value = DataTransferStyle::make_label(text.replace("\r", "").replace("\n", " "), SNAME("FileDataPathLabel"));
	value->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	value->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	value->set_tooltip_text(p_part.sql);
	value->set_mouse_filter(Control::MOUSE_FILTER_PASS); // For the tooltip; the wheel still scrolls the list.
	line->add_child(value);
	list->add_child(line);
}

void SQLiteDatabaseDockPlanView::show_plan(const SQLiteDatabaseDockSchema::TableChangePlan &p_plan) {
	using TablePart = SQLiteDatabaseDockSchema::TablePart;
	Vector<TablePart> parts = p_plan.removed;
	all_stay = false;
	if (!p_plan.refusal.is_empty() && !p_plan.refusal_is_part) {
		parts.clear();
		head_label->set_text(p_plan.refusal);
		note_label->set_text(TTR("Nothing was changed."));
	} else if (!p_plan.refusal.is_empty()) {
		TablePart part;
		part.kind = TablePart::Kind::TABLE;
		part.sql = p_plan.refusal;
		parts.clear();
		parts.push_back(part);
		head_label->set_text(TTR("It does not understand this part:"));
		note_label->set_text(TTR("Nothing was changed. Use the Query tab for this table."));
	} else if (!p_plan.blocked_by.is_empty()) {
		parts = p_plan.blocked_by;
		head_label->set_text(TTR("Other parts of the database use it:"));
		note_label->set_text(TTR("Change or delete them in the Query tab first."));
	} else if (parts.is_empty()) {
		all_stay = true;
		head_label->set_text(TTR("All rules stay."));
	} else {
		head_label->set_text(TTR("This cannot stay:"));
		note_label->set_text(p_plan.key_lost ? vformat(TTR("The table %s has no key afterwards. All other rules stay."), p_plan.table) : TTR("All other rules stay."));
	}
	while (list->get_child_count() > 0) {
		Node *line = list->get_child(0);
		list->remove_child(line);
		memdelete(line);
	}
	for (const TablePart &part : parts) {
		_add_line(part, !p_plan.blocked_by.is_empty());
	}
	set_visible(true);
	list_panel->set_visible(!parts.is_empty());
	note_label->set_visible(!all_stay);
	undo_label->set_visible(p_plan.is_possible());
	_style_lines();
	list_scroll->set_v_scroll(0);
}

void SQLiteDatabaseDockPlanView::set_visible(bool p_visible) {
	for (Control *control : { (Control *)head_label, (Control *)list_panel, (Control *)note_label, (Control *)undo_label }) {
		control->set_visible(p_visible);
	}
}

void SQLiteDatabaseDockPlanView::apply_style(const SQLiteDatabaseDockStyle &p_style) {
	style = p_style;
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(style.input);
	box->set_corner_radius_all(EDSCALE_RND(3));
	box->set_content_margin_individual(10 * EDSCALE, 5 * EDSCALE, 10 * EDSCALE, 5 * EDSCALE);
	list_panel->add_theme_style_override(SceneStringName(panel), box);
	_style_lines();
}

void SQLiteDatabaseDockPlanView::_style_lines() {
	if (!all_stay) {
		head_label->remove_theme_color_override(SceneStringName(font_color));
	} else {
		head_label->add_theme_color_override(SceneStringName(font_color), style.number); // The green of the theme, readable on its panels.
	}
	int height = 0;
	for (int i = 0; i < list->get_child_count(); i++) {
		Control *line = Object::cast_to<Control>(list->get_child(i));
		Object::cast_to<Control>(line->get_child(1))->add_theme_color_override(SceneStringName(font_color), style.text);
		if (i < DOCK_PLAN_VISIBLE_LINES) {
			height += int(line->get_combined_minimum_size().y) + (i > 0 ? list->get_theme_constant(SNAME("separation")) : 0);
		}
	}
	list_scroll->set_custom_minimum_size(Size2(0, height));
}

void SQLiteDatabaseDockPlanView::set_buttons(ConfirmationDialog *p_dialog, bool p_possible, const String &p_ok_text) {
	p_dialog->set_ok_button_text(p_possible ? p_ok_text : TTR("Close"));
	p_dialog->get_cancel_button()->set_visible(p_possible);
}

// SQLiteDatabaseDockRebuildDialog

void SQLiteDatabaseDockRebuildDialog::popup_for(const String &p_title, const String &p_reason, const String &p_ok_text, const SQLiteDatabaseDockSchema::TableChangePlan &p_plan) {
	set_title(p_title);
	plan_view.show_plan(p_plan);
	SQLiteDatabaseDockPlanView::set_buttons(this, p_plan.is_possible(), p_ok_text);
	const bool names_uses = p_ok_text == TTR("Delete Column") && p_plan.is_possible() && !p_plan.removed.is_empty();
	reason_label->set_text(p_plan.refusal.is_empty() ? p_reason : vformat(TTR("The dock cannot rebuild the table %s."), p_plan.table));
	SQLiteDatabaseDockStyle::style_label(reason_label, p_plan.is_possible() ? SNAME("FileDataLabel") : SNAME("FileDataBadLabel"));
	warning_label->set_text(names_uses ? vformat(TTR("These parts of %s use it and go too:"), p_plan.table) : vformat(TTR("This rebuilds the table %s."), p_plan.table));
	warning_label->set_visible(p_plan.is_possible());
	if (names_uses) {
		plan_view.head_label->hide(); // The warning is the head of the list.
	}
	DataTransferStyle::popup_in_editor(this, Size2(500, 0) * EDSCALE);
}

void SQLiteDatabaseDockRebuildDialog::_apply_style() {
	plan_view.apply_style(SQLiteDatabaseDockStyle::make(this));
}

void SQLiteDatabaseDockRebuildDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_apply_style();
	}
}

SQLiteDatabaseDockRebuildDialog::SQLiteDatabaseDockRebuildDialog() {
	SQLiteDatabaseDockStyle::style_dialog(this);
	VBoxContainer *body = DataTransferStyle::make_scrolled_body(this);
	reason_label = DataTransferStyle::make_wrap_label(String(), SNAME("FileDataLabel"), 400);
	body->add_child(reason_label);
	warning_label = DataTransferStyle::make_wrap_label(String(), SNAME("FileDataWarningLabel"), 400);
	body->add_child(warning_label);
	plan_view.make(body);
	DataTransferStyle::arrange_footer(this);
}

// SQLiteDatabaseDockChangeTypeDialog

void SQLiteDatabaseDockChangeTypeDialog::_update() {
	const String type = to_option->get_item_text(to_option->get_selected());
	const Ref<SQLiteDatabase> database = SQLiteDatabaseDockRows::open_connection(database_path, SQLiteDatabase::OPEN_MODE_READ_ONLY);
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> changed = columns;
	PackedStringArray old_names;
	for (SQLiteDatabaseDockSchema::ColumnSpec &spec : changed) {
		old_names.push_back(spec.name);
		if (spec.name == column) {
			spec.type = type;
		}
	}
	plan = SQLiteDatabaseDockSchema::plan_rebuild(database, table, changed, old_names);
	const bool possible = plan.is_possible();
	SQLiteDatabaseDockPlanView::set_buttons(this, possible, TTR("Rebuild Table"));
	rebuild_label->set_text(possible ? vformat(TTR("This rebuilds the table %s."), table) : vformat(TTR("The dock cannot rebuild the table %s."), table));
	SQLiteDatabaseDockStyle::style_label(rebuild_label, possible ? SNAME("FileDataWarningLabel") : SNAME("FileDataBadLabel"));
	plan_view.show_plan(plan);
	if (database.is_null()) {
		lost_label->set_text(plan.refusal);
		lost_label->show();
		plan_view.set_visible(false);
		return;
	}
	schema_version = schema_version < 0 ? plan.schema_version : schema_version;
	plan.schema_version = schema_version;
	lost_label->set_visible(possible);
	if (possible) {
		const SQLiteDatabaseDockSchema::ConversionReport report = SQLiteDatabaseDockSchema::check_conversion(database, table, column, type);
		if (report.lost == 0) {
			lost_label->set_text(vformat(TTRN("All %d value converts.", "All %d values convert.", (int)report.total), (int)report.total));
		} else {
			lost_label->set_text(vformat(TTR("%d of %d values cannot be converted and become NULL: %s."), (int)report.lost, (int)report.total, String(", ").join(report.examples)));
		}
	}
	database->close();
}

void SQLiteDatabaseDockChangeTypeDialog::popup_for(const String &p_database_path, const String &p_table, const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns, const String &p_column) {
	database_path = p_database_path;
	table = p_table;
	columns = p_columns;
	column = p_column;
	schema_version = -1;
	set_title(vformat(TTR(U"Change Type · %s"), p_column));
	String old_type;
	for (const SQLiteDatabaseDockSchema::ColumnSpec &spec : columns) {
		old_type = spec.name == p_column ? spec.type : old_type;
	}
	old_type = old_type.is_empty() ? String("TEXT") : old_type;
	from_edit->set_text(old_type);
	// The new type defaults to the first one that differs.
	int select = 0;
	for (int i = 0; i < to_option->get_item_count(); i++) {
		if (to_option->get_item_text(i) != old_type.to_upper()) {
			select = i;
			break;
		}
	}
	to_option->select(select);
	_update();
	DataTransferStyle::popup_in_editor(this, Size2(500, 0) * EDSCALE);
}

void SQLiteDatabaseDockChangeTypeDialog::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	SQLiteDatabaseDockStyle::style_line_edit(from_edit);
	SQLiteDatabaseDockStyle::style_option_button(to_option);
	SQLiteDatabaseDockStyle::style_label(from_label, SNAME("FileDataTypeLabel"));
	SQLiteDatabaseDockStyle::style_label(to_label, SNAME("FileDataTypeLabel"));
	SQLiteDatabaseDockStyle::style_label(lost_label, SNAME("FileDataLabel"));
	plan_view.apply_style(style);
}

void SQLiteDatabaseDockChangeTypeDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_apply_style();
	}
}

SQLiteDatabaseDockChangeTypeDialog::SQLiteDatabaseDockChangeTypeDialog() {
	SQLiteDatabaseDockStyle::style_dialog(this);
	set_ok_button_text(TTR("Rebuild Table"));

	VBoxContainer *vbox = DataTransferStyle::make_scrolled_body(this);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_theme_type_variation(SNAME("FileDataFormGrid"));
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
	plan_view.make(vbox);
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
	DataTransferStyle::popup_in_editor(this, Size2(440, 0) * EDSCALE);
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
	vbox->set_theme_type_variation(SNAME("FileDataDialogBody"));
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
