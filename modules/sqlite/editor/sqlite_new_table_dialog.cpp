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
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/tree.h"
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

String SQLiteNewTableDialog::get_table_name() const {
	return table_edit->get_text().strip_edges();
}

String SQLiteNewTableDialog::get_problem() const {
	const String path = _get_database_path();
	if (path.is_empty()) {
		return TTR("Enter the path of the database.");
	}
	if (!SQLiteDatabaseDockSchema::is_database_file(path)) {
		return TTR("The database file must end in .db, .sqlite, .sqlite3 or .db3.");
	}
	const String write_problem = DataSaveInSQLiteDatabaseDialog::check_write_access(path);
	if (!write_problem.is_empty()) {
		return write_problem;
	}
	Ref<SQLiteDatabase> database;
	if (FileAccess::exists(path)) {
		database.instantiate();
		if (database->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
			database.unref();
		}
	}
	const String problem = SQLiteDatabaseDockSchema::validate_table(database, get_table_name(), columns);
	if (database.is_valid()) {
		database->close();
	}
	return problem;
}

void SQLiteNewTableDialog::_validate() {
	const String problem = get_problem();
	message_label->set_text(problem);
	message_label->set_visible(!problem.is_empty());
	get_ok_button()->set_disabled(!problem.is_empty());
}

void SQLiteNewTableDialog::_rebuild_tree() {
	column_tree->clear();
	TreeItem *root = column_tree->create_item();
	const PackedStringArray types = SQLiteDatabaseDockSchema::get_type_names();
	const String type_list = String(",").join(types);
	for (int i = 0; i < columns.size(); i++) {
		const SQLiteDatabaseDockSchema::ColumnSpec &column = columns[i];
		TreeItem *item = column_tree->create_item(root);
		item->set_metadata(0, i);
		item->set_text(TREE_COLUMN_NAME, column.name);
		item->set_editable(TREE_COLUMN_NAME, true);
		item->set_cell_mode(TREE_COLUMN_TYPE, TreeItem::CELL_MODE_RANGE);
		item->set_text(TREE_COLUMN_TYPE, type_list);
		item->set_range(TREE_COLUMN_TYPE, MAX(0, types.find(column.type.to_upper())));
		item->set_editable(TREE_COLUMN_TYPE, true);
		item->set_text(TREE_COLUMN_KEY, column.is_primary() ? U"●" : U"○");
		item->set_text(TREE_COLUMN_NOT_NULL, column.not_null ? U"✓" : String());
		item->set_text(TREE_COLUMN_DEFAULT, SQLiteDatabaseDockSchema::default_sql_to_text(column.default_sql));
		item->set_editable(TREE_COLUMN_DEFAULT, true);
		item->set_custom_color(TREE_COLUMN_KEY, style.text);
	}
	// The row to type a new column in.
	TreeItem *placeholder = column_tree->create_item(root);
	placeholder->set_metadata(0, columns.size());
	placeholder->set_text(TREE_COLUMN_NAME, TTR("new column..."));
	placeholder->set_editable(TREE_COLUMN_NAME, true);
	placeholder->set_custom_color(TREE_COLUMN_NAME, style.text_faint);
	placeholder->set_tooltip_text(TREE_COLUMN_NAME, TTR("Type a name to add a column."));
	delete_button->set_disabled(columns.is_empty());
	_validate();
}

void SQLiteNewTableDialog::_item_edited() {
	TreeItem *item = column_tree->get_edited();
	const int column = column_tree->get_edited_column();
	ERR_FAIL_NULL(item);
	const int index = item->get_metadata(0);
	if (index >= columns.size()) {
		// The placeholder: a name makes a column.
		const String name = item->get_text(TREE_COLUMN_NAME).strip_edges();
		if (!name.is_empty() && name != TTR("new column...")) {
			SQLiteDatabaseDockSchema::ColumnSpec spec;
			spec.name = name;
			spec.type = "TEXT";
			columns.push_back(spec);
		}
	} else if (column == TREE_COLUMN_NAME) {
		columns.write[index].name = item->get_text(TREE_COLUMN_NAME).strip_edges();
	} else if (column == TREE_COLUMN_TYPE) {
		columns.write[index].type = SQLiteDatabaseDockSchema::get_type_names()[item->get_range(TREE_COLUMN_TYPE)];
	} else if (column == TREE_COLUMN_DEFAULT) {
		columns.write[index].default_sql = SQLiteDatabaseDockSchema::default_text_to_sql(item->get_text(TREE_COLUMN_DEFAULT));
	}
	// The tree changes inside its own signal: rebuilt after it.
	callable_mp(this, &SQLiteNewTableDialog::_rebuild_tree).call_deferred();
}

void SQLiteNewTableDialog::_item_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	if (p_button != MouseButton::LEFT) {
		return;
	}
	TreeItem *item = column_tree->get_item_at_position(p_position);
	const int column = column_tree->get_column_at_position(p_position);
	if (!item) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index >= columns.size()) {
		return;
	}
	if (column == TREE_COLUMN_KEY) {
		columns.write[index].key = columns[index].is_primary() ? SQLiteDatabaseDockSchema::Key::NONE : SQLiteDatabaseDockSchema::Key::PRIMARY;
		columns.write[index].not_null = columns[index].is_primary() || columns[index].not_null;
		callable_mp(this, &SQLiteNewTableDialog::_rebuild_tree).call_deferred();
	} else if (column == TREE_COLUMN_NOT_NULL && !columns[index].is_primary()) {
		columns.write[index].not_null = !columns[index].not_null;
		callable_mp(this, &SQLiteNewTableDialog::_rebuild_tree).call_deferred();
	}
}

void SQLiteNewTableDialog::_add_column() {
	SQLiteDatabaseDockSchema::ColumnSpec spec;
	spec.type = "TEXT";
	int number = columns.size() + 1;
	bool taken = true;
	while (taken) {
		spec.name = vformat("column_%d", number++);
		taken = false;
		for (const SQLiteDatabaseDockSchema::ColumnSpec &column : columns) {
			taken = taken || column.name == spec.name;
		}
	}
	columns.push_back(spec);
	_rebuild_tree();
}

void SQLiteNewTableDialog::_delete_column() {
	TreeItem *item = column_tree->get_selected();
	if (!item) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index < columns.size()) {
		columns.remove_at(index);
		_rebuild_tree();
	}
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
		spec.not_null = spec.is_primary();
		result.push_back(spec);
	}
	return result;
}

void SQLiteNewTableDialog::_set_columns_from_layout(const Ref<DataLayout> &p_layout) {
	columns = columns_from_layout(p_layout);
	_rebuild_tree();
}

void SQLiteNewTableDialog::_from_selected(int p_index) {
	switch (p_index) {
		case COLUMNS_FROM_EMPTY: {
			columns.clear();
			SQLiteDatabaseDockSchema::ColumnSpec spec;
			spec.name = "id";
			spec.type = "TEXT";
			spec.key = SQLiteDatabaseDockSchema::Key::PRIMARY;
			spec.not_null = true;
			columns.push_back(spec);
			_rebuild_tree();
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
			_set_columns_from_layout(entries_layout);
		} break;
	}
}

void SQLiteNewTableDialog::_file_selected(const String &p_path) {
	Ref<DataLayout> layout;
	if (pending_from == COLUMNS_FROM_LAYOUT_FILE) {
		layout = ResourceLoader::load(p_path);
	} else {
		// A script gives its class; a saved resource (`.tres`) the class of its script or its native class (bug 30).
		const Ref<Resource> resource = ResourceLoader::load(p_path);
		const Ref<Script> script = resource;
		if (script.is_valid()) {
			layout = DataLayout::create_from_class(script);
		} else if (resource.is_valid()) {
			const Ref<Script> resource_script = resource->get_script();
			layout = DataLayout::create_from_class(resource_script.is_valid() ? Variant(resource_script) : Variant(String(resource->get_class())));
		}
	}
	if (layout.is_null()) {
		message_label->set_text(vformat(TTR("%s has no columns to take."), p_path.get_file()));
		message_label->show();
		return;
	}
	_set_columns_from_layout(layout);
}

void SQLiteNewTableDialog::set_entries_layout(const Ref<DataLayout> &p_layout, bool p_select) {
	entries_layout = p_layout;
	from_option->set_item_disabled(COLUMNS_FROM_ENTRIES, entries_layout.is_null());
	if (p_select && entries_layout.is_valid()) {
		from_option->select(COLUMNS_FROM_ENTRIES);
		_from_selected(COLUMNS_FROM_ENTRIES);
	}
}

void SQLiteNewTableDialog::popup_for(const String &p_database_path, const String &p_table_name) {
	database_edit->set_text(p_database_path);
	table_edit->set_text(p_table_name);
	from_option->select(COLUMNS_FROM_EMPTY);
	_from_selected(COLUMNS_FROM_EMPTY);
	DataTransferStyle::popup_in_editor(this, Size2(570, 0) * EDSCALE);
	table_edit->grab_focus();
}

void SQLiteNewTableDialog::_confirmed() {
	if (!get_problem().is_empty()) {
		_validate();
		return;
	}
	const String path = _get_database_path();
	Ref<SQLiteDatabase> database;
	database.instantiate();
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Error err = database->open(path, FileAccess::exists(path) ? SQLiteDatabase::OPEN_MODE_READ_WRITE : SQLiteDatabase::OPEN_MODE_CREATE);
	String message = database->get_last_error_message();
	if (err == OK) {
		err = SQLiteDatabaseDockSchema::create_table(database, get_table_name(), columns, message);
		database->close();
	}
	if (err != OK) {
		message_label->set_text(message);
		message_label->show();
		return;
	}
	hide();
	emit_signal(SNAME("table_created"), path, get_table_name());
}

void SQLiteNewTableDialog::_apply_style() {
	style = SQLiteDatabaseDockStyle::make(this);
	SQLiteDatabaseDockStyle::style_line_edit(database_edit);
	SQLiteDatabaseDockStyle::style_line_edit(table_edit);
	SQLiteDatabaseDockStyle::style_option_button(from_option);
	SQLiteDatabaseDockStyle::style_tree(column_tree, false);
	SQLiteDatabaseDockStyle::style_button(add_button);
	SQLiteDatabaseDockStyle::style_button(delete_button);
	SQLiteDatabaseDockStyle::style_label(from_hint, SNAME("FileDataFaintLabel"));
	SQLiteDatabaseDockStyle::style_label(message_label, SNAME("FileDataWarningLabel"));
}

void SQLiteNewTableDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_apply_style();
			_rebuild_tree();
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
	database_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteNewTableDialog::_validate).unbind(1));
	grid->add_child(database_edit);

	grid->add_child(memnew(Label(TTR("Table name"))));
	table_edit = memnew(LineEdit);
	table_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	table_edit->connect(SceneStringName(text_changed), callable_mp(this, &SQLiteNewTableDialog::_validate).unbind(1));
	grid->add_child(table_edit);

	grid->add_child(memnew(Label(TTR("Columns from"))));
	HBoxContainer *from_box = memnew(HBoxContainer);
	from_box->set_theme_type_variation(SNAME("FileDataFieldRow"));
	grid->add_child(from_box);
	from_option = memnew(OptionButton);
	from_option->add_item(TTR("Empty"), COLUMNS_FROM_EMPTY);
	from_option->add_item(TTR("DataLayout file"), COLUMNS_FROM_LAYOUT_FILE);
	from_option->add_item(TTR("Class"), COLUMNS_FROM_CLASS);
	from_option->add_item(TTR("Entries"), COLUMNS_FROM_ENTRIES);
	from_option->set_item_disabled(COLUMNS_FROM_ENTRIES, true);
	from_option->connect(SceneStringName(item_selected), callable_mp(this, &SQLiteNewTableDialog::_from_selected));
	from_box->add_child(from_option);
	from_hint = memnew(Label(TTR(U"(Empty · DataLayout file · Class · Entries)")));
	from_box->add_child(from_hint);

	column_tree = memnew(Tree);
	column_tree->set_columns(TREE_COLUMN_MAX);
	column_tree->set_hide_root(true);
	column_tree->set_column_titles_visible(true);
	column_tree->set_column_title(TREE_COLUMN_NAME, TTR("Name"));
	column_tree->set_column_title(TREE_COLUMN_TYPE, TTR("Type"));
	column_tree->set_column_title(TREE_COLUMN_KEY, TTR("Key"));
	column_tree->set_column_title(TREE_COLUMN_NOT_NULL, TTR("Not empty"));
	column_tree->set_column_title(TREE_COLUMN_DEFAULT, TTR("Default"));
	column_tree->set_column_expand(TREE_COLUMN_NAME, true);
	column_tree->set_column_custom_minimum_width(TREE_COLUMN_NAME, 140 * EDSCALE);
	column_tree->set_column_expand(TREE_COLUMN_TYPE, true);
	column_tree->set_column_custom_minimum_width(TREE_COLUMN_TYPE, 120 * EDSCALE);
	column_tree->set_column_expand(TREE_COLUMN_KEY, false);
	column_tree->set_column_custom_minimum_width(TREE_COLUMN_KEY, 60 * EDSCALE);
	column_tree->set_column_expand(TREE_COLUMN_NOT_NULL, false);
	column_tree->set_column_custom_minimum_width(TREE_COLUMN_NOT_NULL, 110 * EDSCALE);
	column_tree->set_column_expand(TREE_COLUMN_DEFAULT, true);
	column_tree->set_column_custom_minimum_width(TREE_COLUMN_DEFAULT, 90 * EDSCALE);
	// As tall as its rows (`sqlite-new-table.png`): the dialog keeps its content size.
	column_tree->set_v_scroll_enabled(false);
	for (int i = 0; i < TREE_COLUMN_MAX; i++) {
		column_tree->set_column_title_alignment(i, HORIZONTAL_ALIGNMENT_LEFT);
	}
	column_tree->connect("item_edited", callable_mp(this, &SQLiteNewTableDialog::_item_edited));
	column_tree->connect("item_mouse_selected", callable_mp(this, &SQLiteNewTableDialog::_item_mouse_selected));
	vbox->add_child(column_tree);

	HBoxContainer *buttons = memnew(HBoxContainer);
	buttons->set_theme_type_variation(SNAME("FileDataTightRow"));
	vbox->add_child(buttons);
	add_button = memnew(Button(String(U"+ ") + TTR("Column")));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteNewTableDialog::_add_column));
	buttons->add_child(add_button);
	delete_button = memnew(Button(TTR("Delete")));
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &SQLiteNewTableDialog::_delete_column));
	buttons->add_child(delete_button);

	message_label = memnew(Label);
	message_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message_label->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	message_label->hide();
	vbox->add_child(message_label);

	// Footer as drawn: [Cancel] [Create Table] right.
	DataTransferStyle::arrange_footer(this);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->connect("file_selected", callable_mp(this, &SQLiteNewTableDialog::_file_selected));
	add_child(file_dialog);
}
