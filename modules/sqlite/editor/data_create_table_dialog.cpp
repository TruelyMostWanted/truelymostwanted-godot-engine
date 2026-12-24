/**************************************************************************/
/*  data_create_table_dialog.cpp                                          */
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

#include "data_create_table_dialog.h"

#include "sqlite_new_table_dialog.h"
#include "sqlite_table_editor.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/data/data_transfer_style.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/create_dialog.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "scene/gui/check_box.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"

#include <sqlite3.h>

// Shows new columns under the typed table name.
void DataCreateTableDialog::_take_columns(int p_source, Vector<ColumnSpec> p_columns) {
	source = p_source;
	source_choice->select(source);
	if (!key_column.is_empty()) {
		// The key of a Dictionary names the rows, not an `id` in its values.
		for (ColumnSpec &column : p_columns) {
			const bool key = column.name == key_column;
			column.not_null = key || (column.not_null && !column.is_primary());
			column.key = key ? SQLiteDatabaseDockSchema::Key::PRIMARY : SQLiteDatabaseDockSchema::Key::NONE;
			column.key_order = key ? 1 : 0;
		}
	}
	TableSpec table;
	table.name = table_edit->get_text().strip_edges();
	table.columns = p_columns;
	const String hint = source == SOURCE_ENTRIES ? TTR("%d entries of %s will be inserted as rows.") : TTR("%d entries of %s will be inserted as rows; columns that match are filled.");
	table_editor->set_hint(vformat(hint, rows.size(), request.get_member()));
	table_editor->set_left_out_names(PackedStringArray(), String());
	table_editor->set_table(table);
	_update_fields();
	_update_problem();
}

void DataCreateTableDialog::_take_entries() {
	Vector<ColumnSpec> specs;
	for (const String &name : columns) {
		Variant sample;
		for (int i = 0; i < rows.size() && sample.get_type() == Variant::NIL; i++) {
			sample = Dictionary(rows[i]).get(name, Variant());
		}
		ColumnSpec column;
		column.name = name;
		column.type = get_sql_type(sample);
		if (name == "id") {
			column.key = SQLiteDatabaseDockSchema::Key::PRIMARY; // Preselected; the user can still pick another key.
			column.key_order = 1;
			column.not_null = true;
		}
		specs.push_back(column);
	}
	source_problem = String();
	_take_columns(SOURCE_ENTRIES, specs);
}

void DataCreateTableDialog::_take_class() {
	Vector<ColumnSpec> specs;
	PackedStringArray left_out;
	SQLiteDatabaseDockSchema::get_class_columns(class_type, inherited_check->is_pressed(), specs, left_out, source_problem);
	_take_columns(SOURCE_CLASS, specs);
	table_editor->set_left_out_names(left_out, class_type);
}

// Advanced has the name in its text, and a statement the list cannot rebuild has it only there.
void DataCreateTableDialog::_update_fields() {
	const bool advanced = table_editor->is_advanced_open();
	const bool list_locked = !advanced && table_editor->get_table().list_locked;
	table_edit->set_editable(!advanced && !list_locked);
	table_edit->set_tooltip_text(advanced ? TTR("Edit this in Column List.") : (list_locked ? TTR("This table can only be edited in Advanced.") : String()));
	source_choice->set_disabled(advanced);
	source_choice->set_tooltip_text(advanced ? TTR("Edit this in Column List.") : String());
	inherited_check->set_visible(source == SOURCE_CLASS);
	inherited_check->set_disabled(advanced);
}

// Tries to write beside a new database, so not on every change of the table: checking a statement touches no file (REQ-15).
void DataCreateTableDialog::_check_path() {
	path_problem = check_database_path(database_edit->get_text().strip_edges());
}

void DataCreateTableDialog::_update_problem() {
	const String path = database_edit->get_text().strip_edges();
	const String table = table_edit->get_text().strip_edges();
	String problem = source_problem;
	if (problem.is_empty()) {
		problem = path_problem;
	}
	if (problem.is_empty() && table.is_empty()) {
		problem = TTR("Enter a table name.");
	}
	// Said here, with Create disabled: a warning after the click came behind the closed dialog (#868).
	bool table_exists = false;
	if (problem.is_empty() && FileAccess::exists(path)) {
		Ref<SQLiteDatabase> probe;
		probe.instantiate();
		if (probe->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK && probe->has_table(table)) {
			table_exists = true;
			problem = vformat(TTR("The table \"%s\" exists already in this database. Enter another name, or use Insert Into Table."), table);
		}
		probe->close();
	}
	// The field that has to change shows it: a warning icon and the error color (#879).
	table_edit->set_right_icon(table_exists && is_inside_tree() ? get_editor_theme_icon(SNAME("StatusWarning")) : Ref<Texture2D>());
	if (table_exists && is_inside_tree()) {
		table_edit->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	} else {
		table_edit->remove_theme_color_override(SceneStringName(font_color));
	}
	table_editor->set_form_problem(problem);
	get_ok_button()->set_disabled(!table_editor->get_problem().is_empty());
}

void DataCreateTableDialog::_database_changed() {
	table_editor->set_database_path(database_edit->get_text().strip_edges());
	_check_path();
	_update_problem();
}

void DataCreateTableDialog::_table_name_edited(const String &p_name) {
	table_editor->set_table_name(p_name);
	_check_path(); // The file may be writable again.
	_update_problem();
}

void DataCreateTableDialog::_table_changed() {
	source_problem = String();
	if (table_editor->is_advanced_open()) {
		table_edit->set_text(table_editor->get_table().name);
	}
	_update_problem();
}

void DataCreateTableDialog::_advanced_toggled(bool p_open) {
	table_edit->set_text(table_editor->get_table().name);
	_update_fields();
	_update_problem();
}

void DataCreateTableDialog::_source_selected(int p_index) {
	switch (p_index) {
		case SOURCE_ENTRIES: {
			_take_entries();
		} break;
		case SOURCE_LAYOUT: {
			layout_dialog->popup_file_dialog();
		} break;
		case SOURCE_CLASS: {
			class_dialog->popup_create(true, false, String(), String());
		} break;
		case SOURCE_EMPTY: {
			source_problem = String();
			_take_columns(SOURCE_EMPTY, Vector<ColumnSpec>());
		} break;
	}
}

// Nothing picked: the shown columns stay, and so does their source.
void DataCreateTableDialog::_source_canceled() {
	source_choice->select(source);
}

void DataCreateTableDialog::_layout_selected(const String &p_path) {
	const Ref<DataLayout> layout = ResourceLoader::load(p_path);
	if (layout.is_null()) {
		_source_canceled();
		EditorNode::get_singleton()->show_warning(vformat(TTR("\"%s\" is not a DataLayout."), p_path.get_file()));
		return;
	}
	source_choice->set_item_text(SOURCE_LAYOUT, vformat(TTR("DataLayout file %s"), p_path.get_file()));
	source_problem = String();
	_take_columns(SOURCE_LAYOUT, SQLiteNewTableDialog::columns_from_layout(layout));
}

void DataCreateTableDialog::_class_selected() {
	class_type = class_dialog->get_selected_type();
	source_choice->set_item_text(SOURCE_CLASS, vformat(TTR("Class %s"), class_type));
	_take_class();
}

Error DataCreateTableDialog::create_and_insert(const Ref<SQLiteDatabase> &p_db, const SQLiteDatabaseDockSchema::TableSpec &p_table, const PackedStringArray &p_entry_columns, const Array &p_rows, int &r_inserted, String &r_message) {
	r_inserted = 0;
	if (p_db->has_table(p_table.name)) {
		r_message = vformat(TTR("The table \"%s\" exists already in this database. Enter another name, or use Insert Into Table."), p_table.name);
		return ERR_ALREADY_EXISTS;
	}
	PackedStringArray used;
	PackedStringArray used_entries; // The entries `id` fill a column `Id`, as in every statement of SQLite.
	for (const SQLiteDatabaseDockSchema::ColumnSpec &column : p_table.columns) {
		int entry = p_entry_columns.find(column.name);
		for (int i = 0; entry < 0 && i < p_entry_columns.size(); i++) {
			entry = sqlite3_stricmp(p_entry_columns[i].utf8().get_data(), column.name.utf8().get_data()) == 0 ? i : -1;
		}
		if (entry >= 0) {
			used.push_back(column.name);
			used_entries.push_back(p_entry_columns[entry]);
		}
	}
	// A database held by a data request, or in a transaction of its own, writes nothing (#869 Q7).
	Error err = p_db->begin_transaction();
	if (err != OK) {
		r_message = p_db->get_last_error_message();
		return err;
	}
	err = p_db->execute(SQLiteDatabaseDockSchema::build_create_sql(p_table));
	if (err == OK) {
		PackedStringArray quoted;
		PackedStringArray marks;
		for (const String &name : used) {
			quoted.push_back(quote_name(name));
			marks.push_back("?");
		}
		const String sql = "INSERT INTO " + quote_name(p_table.name) + " (" + String(", ").join(quoted) + ") VALUES (" + String(", ").join(marks) + ")";
		for (int i = 0; i < p_rows.size() && err == OK && !used.is_empty(); i++) {
			Array params;
			for (const String &name : used_entries) {
				params.push_back(to_sql_value(Dictionary(p_rows[i]).get(name, Variant())));
			}
			err = p_db->execute(sql, params);
			if (err == OK) {
				r_inserted++;
			}
		}
	}
	if (err != OK) {
		r_message = p_db->get_last_error_message();
		r_inserted = 0; // The rolled-back rows are not inserted.
		p_db->rollback();
		return err;
	}
	err = p_db->commit();
	if (err != OK) {
		r_message = p_db->get_last_error_message();
		r_inserted = 0;
		p_db->rollback();
	}
	return err;
}

void DataCreateTableDialog::_confirmed() {
	_check_path(); // The database may have changed since the last edit.
	_update_problem();
	if (!table_editor->get_problem().is_empty()) {
		return;
	}
	// An error stays in the open window: the typed SQL is still there.
	String message;
	Ref<SQLiteDatabase> db = _open_database(message);
	if (db.is_null()) {
		table_editor->set_form_problem(message);
		return;
	}
	const TableSpec table = table_editor->get_table();
	int inserted = 0;
	const Error err = create_and_insert(db, table, columns, rows, inserted, message);
	if (err != OK) {
		db->close();
		table_editor->set_form_problem(err == ERR_ALREADY_EXISTS ? message : vformat(TTR("The table was not created: %s"), message));
		return;
	}
	hide();
	remember_database(database_edit->get_text().strip_edges());
	db->close();
	EditorToaster::get_singleton()->popup_str(vformat(TTR("Created the table \"%s\" with %d rows."), table.name, inserted));
}

void DataCreateTableDialog::popup_for(const DataTransferRequest &p_request) {
	DataSaveInSQLiteDatabaseDialog::popup_for(p_request);
	if (rows.is_empty() && columns.is_empty()) {
		return;
	}
	set_title(TTR(U"Save In SQLite Database · Create New Table"));
	table_edit->set_text(target_name.to_snake_case());
	database_edit->set_text(get_default_database());
	source_choice->clear();
	source_choice->add_item(vformat(TTR("Entries of %s"), request.get_origin().is_empty() ? request.get_member() : request.get_origin()), 0);
	source_choice->add_item(TTR("DataLayout file..."), SOURCE_LAYOUT);
	source_choice->add_item(TTR("Class..."), SOURCE_CLASS);
	source_choice->add_item(TTR("Empty"), SOURCE_EMPTY);
	inherited_check->set_pressed_no_signal(true);
	table_editor->set_database_path(database_edit->get_text().strip_edges());
	_check_path();
	_take_entries();
	DataTransferStyle::popup_in_editor(this, Size2(800, 464) * EDSCALE);
}

DataCreateTableDialog::DataCreateTableDialog() {
	set_title(TTR(U"Save In SQLite Database · Create New Table"));
	set_ok_button_text(TTR("Create and Insert"));
	set_hide_on_ok(false);
	connect(SceneStringName(confirmed), callable_mp(this, &DataCreateTableDialog::_confirmed));

	VBoxContainer *root = memnew(VBoxContainer); // Long tables scroll inside the list.
	root->set_theme_type_variation(SNAME("FileDataDialogBody"));
	add_child(root);

	_add_database_row(root, true);

	HBoxContainer *table_row = memnew(HBoxContainer);
	table_row->add_child(DataTransferStyle::make_label(TTR("Table name"), DataTransferStyle::label_head(), 110));
	table_edit = memnew(LineEdit);
	table_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	table_edit->set_theme_type_variation(SNAME("FileDataLockableLineEdit")); // Advanced locks it.
	table_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataCreateTableDialog::_table_name_edited));
	table_row->add_child(table_edit);
	root->add_child(table_row);

	HBoxContainer *from_row = memnew(HBoxContainer);
	from_row->add_child(DataTransferStyle::make_label(TTR("Columns from"), DataTransferStyle::label_head(), 110));
	source_choice = memnew(OptionButton);
	source_choice->set_custom_minimum_size(Size2(132, 0) * EDSCALE);
	source_choice->set_allow_reselect(true); // Class again picks another class.
	source_choice->connect(SceneStringName(item_selected), callable_mp(this, &DataCreateTableDialog::_source_selected));
	from_row->add_child(source_choice);
	inherited_check = memnew(CheckBox(TTR("Include Inherited Properties")));
	inherited_check->set_pressed(true);
	inherited_check->set_tooltip_text(TTR("On: also the properties of the base classes. Off: only those of the chosen class."));
	inherited_check->connect(SceneStringName(toggled), callable_mp(this, &DataCreateTableDialog::_take_class).unbind(1));
	from_row->add_child(inherited_check);
	root->add_child(from_row);

	table_editor = memnew(SQLiteTableEditor);
	table_editor->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	table_editor->connect("table_changed", callable_mp(this, &DataCreateTableDialog::_table_changed));
	table_editor->connect("advanced_toggled", callable_mp(this, &DataCreateTableDialog::_advanced_toggled));
	root->add_child(table_editor);

	layout_dialog = memnew(EditorFileDialog);
	layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	layout_dialog->add_filter("*.tres,*.res", TTR("DataLayout"));
	layout_dialog->connect("file_selected", callable_mp(this, &DataCreateTableDialog::_layout_selected));
	layout_dialog->connect("canceled", callable_mp(this, &DataCreateTableDialog::_source_canceled));
	add_child(layout_dialog);
	class_dialog = memnew(CreateDialog);
	class_dialog->set_base_type("Resource");
	class_dialog->connect("create", callable_mp(this, &DataCreateTableDialog::_class_selected));
	class_dialog->connect("canceled", callable_mp(this, &DataCreateTableDialog::_source_canceled));
	add_child(class_dialog);

	DataTransferStyle::arrange_footer(this);
}
