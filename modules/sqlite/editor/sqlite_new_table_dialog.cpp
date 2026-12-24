/**************************************************************************/
/*  sqlite_new_table_dialog.cpp                                           */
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

#include "sqlite_new_table_dialog.h"

#include "data_save_in_sqlite_database_dialog.h"
#include "sqlite_table_editor.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/script_language.h"
#include "editor/data/data_transfer_style.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/scene_string_names.h"

void SQLiteNewTableDialog::_bind_methods() {
	ADD_SIGNAL(MethodInfo("table_created", PropertyInfo(Variant::STRING, "database_path"), PropertyInfo(Variant::STRING, "table")));
}

String SQLiteNewTableDialog::get_declared_type(Variant::Type p_type) {
	switch (p_type) {
		case Variant::BOOL:
		case Variant::INT:
			return "INTEGER";
		case Variant::FLOAT:
			return "REAL";
		case Variant::PACKED_BYTE_ARRAY:
			return "BLOB";
		default:
			return "TEXT";
	}
}

String SQLiteNewTableDialog::_get_database_path() const {
	return database_edit->get_text().strip_edges();
}

String SQLiteNewTableDialog::get_problem() const {
	return table_editor->get_problem();
}

// Tries to write beside a new database, so not on every change of the table: checking a statement touches no file (REQ-15).
void SQLiteNewTableDialog::_check_path() {
	const String path = _get_database_path();
	if (path.is_empty()) {
		path_problem = TTR("Enter the path of the database.");
	} else if (!SQLiteDatabaseDockSchema::is_database_file(path)) {
		path_problem = TTR("The database file must end in .db, .sqlite, .sqlite3 or .db3.");
	} else {
		path_problem = DataSaveInSQLiteDatabaseDialog::check_write_access(path);
	}
}

// What is wrong with the fields above the table.
String SQLiteNewTableDialog::_get_form_problem() const {
	if (!source_problem.is_empty()) {
		return source_problem;
	}
	if (!path_problem.is_empty()) {
		return path_problem;
	}
	const String path = _get_database_path();
	const String name = table_edit->get_text().strip_edges();
	if (name.is_empty()) {
		return TTR("Enter a table name.");
	}
	bool exists = false;
	if (FileAccess::exists(path)) {
		Ref<SQLiteDatabase> database;
		database.instantiate();
		exists = database->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK && database->has_table(name);
		database->close();
	}
	return exists ? vformat(TTR("The database has a table named %s already."), name) : String();
}

void SQLiteNewTableDialog::_update_problem() {
	table_editor->set_form_problem(_get_form_problem());
	get_ok_button()->set_disabled(!table_editor->get_problem().is_empty());
}

// Advanced has the name in its text, and a statement the list cannot rebuild has it only there.
void SQLiteNewTableDialog::_update_fields() {
	const bool advanced = table_editor->is_advanced_open();
	const bool list_locked = !advanced && table_editor->get_table().list_locked;
	table_edit->set_editable(!advanced && !list_locked);
	table_edit->set_tooltip_text(advanced ? TTR("Edit this in Column List.") : (list_locked ? TTR("This table can only be edited in Advanced.") : String()));
	from_option->set_disabled(advanced);
	from_option->set_tooltip_text(advanced ? TTR("Edit this in Column List.") : String());
	class_edit->set_visible(source == COLUMNS_FROM_CLASS);
	class_edit->set_editable(!advanced);
	class_edit->set_tooltip_text(advanced ? TTR("Edit this in Column List.") : TTR("The script with the class."));
	inherited_check->set_visible(source == COLUMNS_FROM_CLASS);
	inherited_check->set_disabled(advanced);
}

void SQLiteNewTableDialog::_database_edited() {
	table_editor->set_database_path(_get_database_path());
	_check_path();
	_update_problem();
}

void SQLiteNewTableDialog::_table_name_edited(const String &p_name) {
	table_editor->set_table_name(p_name);
	_check_path(); // The file may be writable again.
	_update_problem();
}

void SQLiteNewTableDialog::_table_changed() {
	source_problem = String();
	if (table_editor->is_advanced_open()) {
		table_edit->set_text(table_editor->get_table().name);
	}
	_update_problem();
}

void SQLiteNewTableDialog::_advanced_toggled(bool p_open) {
	table_edit->set_text(table_editor->get_table().name);
	_update_fields();
	_update_problem();
}

Vector<SQLiteDatabaseDockSchema::ColumnSpec> SQLiteNewTableDialog::columns_from_layout(const Ref<DataLayout> &p_layout) {
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> result;
	if (p_layout.is_null()) {
		return result;
	}
	const TypedArray<DataLayoutColumn> layout_columns = p_layout->get_columns();
	for (int i = 0; i < layout_columns.size(); i++) {
		const Ref<DataLayoutColumn> layout_column = layout_columns[i];
		SQLiteDatabaseDockSchema::ColumnSpec spec;
		spec.name = layout_column->get_name();
		spec.type = get_declared_type(layout_column->get_value_type());
		spec.key = spec.name == "id" ? SQLiteDatabaseDockSchema::Key::PRIMARY : SQLiteDatabaseDockSchema::Key::NONE; // Preselected; the user can still pick another key.
		spec.key_order = spec.is_primary() ? 1 : 0;
		spec.not_null = spec.is_primary();
		result.push_back(spec);
	}
	return result;
}

// Shows new columns under the typed table name.
void SQLiteNewTableDialog::_take_columns(int p_source, const Vector<SQLiteDatabaseDockSchema::ColumnSpec> &p_columns) {
	source = p_source;
	from_option->select(source);
	SQLiteDatabaseDockSchema::TableSpec table;
	table.name = table_edit->get_text().strip_edges();
	table.columns = p_columns;
	table_editor->set_left_out_names(PackedStringArray(), String());
	table_editor->set_table(table);
	_update_fields();
	_update_problem();
}

void SQLiteNewTableDialog::_from_selected(int p_index) {
	switch (p_index) {
		case COLUMNS_FROM_EMPTY: {
			SQLiteDatabaseDockSchema::ColumnSpec column;
			column.name = "id";
			column.type = "TEXT";
			column.key = SQLiteDatabaseDockSchema::Key::PRIMARY;
			column.key_order = 1;
			column.not_null = true;
			source_problem = String();
			_take_columns(p_index, { column });
		} break;
		case COLUMNS_FROM_LAYOUT_FILE:
		case COLUMNS_FROM_CLASS: {
			pending_from = p_index;
			file_dialog->clear_filters();
			if (p_index == COLUMNS_FROM_LAYOUT_FILE) {
				file_dialog->add_filter("*.tres,*.res", TTR("DataLayout"));
				file_dialog->set_title(TTR("Pick a DataLayout File"));
			} else {
				file_dialog->add_filter("*.gd,*.cs", TTR("Script"));
				file_dialog->set_title(TTR("Pick a Script With the Class"));
			}
			file_dialog->popup_file_dialog();
		} break;
		case COLUMNS_FROM_ENTRIES: {
			source_problem = String();
			_take_columns(p_index, columns_from_layout(entries_layout));
		} break;
	}
}

void SQLiteNewTableDialog::_file_selected(const String &p_path) {
	if (pending_from == COLUMNS_FROM_CLASS) {
		class_path = p_path;
		_take_class();
		return;
	}
	const Ref<DataLayout> layout = ResourceLoader::load(p_path);
	source_problem = layout.is_null() ? vformat(TTR("%s has no columns to take."), p_path.get_file()) : String();
	_take_columns(COLUMNS_FROM_LAYOUT_FILE, columns_from_layout(layout));
}

// No file: the shown columns stay, and so does their source.
void SQLiteNewTableDialog::_file_canceled() {
	from_option->select(source);
}

void SQLiteNewTableDialog::_class_path_entered() {
	const String path = class_edit->get_text().strip_edges();
	if (source == COLUMNS_FROM_CLASS && path != class_path) {
		class_path = path;
		_take_class();
	}
}

void SQLiteNewTableDialog::_take_class() {
	class_edit->set_text(class_path);
	Vector<SQLiteDatabaseDockSchema::ColumnSpec> columns;
	PackedStringArray left_out;
	String class_title;
	source_problem = vformat(TTR("%s has no columns to take."), class_path.get_file());
	// A path typed by hand may name no file: not an error of the engine.
	const Ref<Resource> resource = ResourceLoader::exists(class_path) ? ResourceLoader::load(class_path) : Ref<Resource>();
	if (resource.is_valid()) {
		// A script gives its class; a saved resource (`.tres`) the class of its script or its native class (bug 30).
		Ref<Script> script = resource;
		if (script.is_null()) {
			script = resource->get_script();
		}
		class_title = script.is_null() ? resource->get_class() : String(script->get_global_name());
		if (class_title.is_empty()) {
			class_title = script->get_path().get_file().get_basename();
		}
		SQLiteDatabaseDockSchema::get_class_columns(script.is_valid() ? Variant(script) : Variant(class_title), inherited_check->is_pressed(), columns, left_out, source_problem);
	}
	_take_columns(COLUMNS_FROM_CLASS, columns);
	table_editor->set_left_out_names(left_out, class_title);
}

void SQLiteNewTableDialog::set_entries_layout(const Ref<DataLayout> &p_layout, bool p_select) {
	entries_layout = p_layout;
	from_option->set_item_disabled(COLUMNS_FROM_ENTRIES, entries_layout.is_null());
	if (p_select && entries_layout.is_valid()) {
		_from_selected(COLUMNS_FROM_ENTRIES);
	}
}

void SQLiteNewTableDialog::popup_for(const String &p_database_path, const String &p_table_name) {
	database_edit->set_text(p_database_path);
	table_edit->set_text(p_table_name);
	class_path = String();
	inherited_check->set_pressed_no_signal(true);
	table_editor->set_database_path(_get_database_path());
	_check_path();
	_from_selected(COLUMNS_FROM_EMPTY);
	DataTransferStyle::popup_in_editor(this, Size2(740, 464) * EDSCALE);
	table_edit->grab_focus();
}

void SQLiteNewTableDialog::_confirmed() {
	_check_path(); // The database may have changed since the last edit.
	_update_problem();
	if (!get_problem().is_empty()) {
		return;
	}
	const SQLiteDatabaseDockSchema::TableSpec table = table_editor->get_table();
	const String path = _get_database_path();
	Ref<SQLiteDatabase> database;
	database.instantiate();
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Error err = database->open(path, FileAccess::exists(path) ? SQLiteDatabase::OPEN_MODE_READ_WRITE : SQLiteDatabase::OPEN_MODE_CREATE);
	if (err == OK) {
		err = database->execute(SQLiteDatabaseDockSchema::build_create_sql(table));
	}
	const String message = database->get_last_error_message();
	database->close();
	if (err != OK) {
		table_editor->set_form_problem(message);
		return;
	}
	hide();
	emit_signal(SNAME("table_created"), path, table.name);
}

void SQLiteNewTableDialog::_apply_style() {
	SQLiteDatabaseDockStyle::style_line_edit(database_edit);
	table_edit->set_theme_type_variation(SNAME("FileDataLockableLineEdit")); // Advanced locks both.
	class_edit->set_theme_type_variation(SNAME("FileDataLockableLineEdit"));
	SQLiteDatabaseDockStyle::style_option_button(from_option);
}

void SQLiteNewTableDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_apply_style();
		} break;
	}
}

SQLiteNewTableDialog::SQLiteNewTableDialog() {
	SQLiteDatabaseDockStyle::style_dialog(this);
	set_title(TTR("New Table"));
	set_ok_button_text(TTR("Create Table"));
	set_hide_on_ok(false);
	connect(SceneStringName(confirmed), callable_mp(this, &SQLiteNewTableDialog::_confirmed));

	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->set_theme_type_variation(SNAME("FileDataFormGrid"));
	vbox->add_child(grid);

	Label *label = memnew(Label(TTR("Database")));
	label->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	grid->add_child(label);
	database_edit = memnew(LineEdit);
	database_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	database_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteNewTableDialog::_database_edited).unbind(1));
	grid->add_child(database_edit);

	grid->add_child(memnew(Label(TTR("Table name"))));
	table_edit = memnew(LineEdit);
	table_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	table_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteNewTableDialog::_table_name_edited));
	grid->add_child(table_edit);

	grid->add_child(memnew(Label(TTR("Columns from"))));
	HBoxContainer *from_box = memnew(HBoxContainer);
	from_box->set_theme_type_variation(SNAME("FileDataFieldRow"));
	grid->add_child(from_box);
	from_option = memnew(OptionButton);
	from_option->set_custom_minimum_size(Size2(132, 0) * EDSCALE);
	from_option->set_allow_reselect(true); // Class again picks another class.
	from_option->add_item(TTR("Empty"), COLUMNS_FROM_EMPTY);
	from_option->add_item(TTR("DataLayout file"), COLUMNS_FROM_LAYOUT_FILE);
	from_option->add_item(TTR("Class"), COLUMNS_FROM_CLASS);
	from_option->add_item(TTR("Entries"), COLUMNS_FROM_ENTRIES);
	from_option->set_item_disabled(COLUMNS_FROM_ENTRIES, true);
	from_option->connect(SceneStringName(item_selected), callable_mp(this, &SQLiteNewTableDialog::_from_selected));
	from_box->add_child(from_option);
	class_edit = memnew(LineEdit);
	class_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	class_edit->connect(SceneStringName(text_submitted), callable_mp(this, &SQLiteNewTableDialog::_class_path_entered).unbind(1));
	class_edit->connect(SceneStringName(focus_exited), callable_mp(this, &SQLiteNewTableDialog::_class_path_entered));
	from_box->add_child(class_edit);
	inherited_check = memnew(CheckBox(TTR("Include Inherited Properties")));
	inherited_check->set_pressed(true);
	inherited_check->set_tooltip_text(TTR("On: also the properties of the base classes. Off: only those of the chosen class."));
	inherited_check->connect(SceneStringName(toggled), callable_mp(this, &SQLiteNewTableDialog::_take_class).unbind(1));
	from_box->add_child(inherited_check);

	table_editor = memnew(SQLiteTableEditor);
	table_editor->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	table_editor->connect("table_changed", callable_mp(this, &SQLiteNewTableDialog::_table_changed));
	table_editor->connect("advanced_toggled", callable_mp(this, &SQLiteNewTableDialog::_advanced_toggled));
	vbox->add_child(table_editor);

	// Footer as drawn: [Cancel] [Create Table] right.
	DataTransferStyle::arrange_footer(this);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->connect("file_selected", callable_mp(this, &SQLiteNewTableDialog::_file_selected));
	file_dialog->connect("canceled", callable_mp(this, &SQLiteNewTableDialog::_file_canceled));
	add_child(file_dialog);
}
