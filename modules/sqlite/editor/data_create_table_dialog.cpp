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

#include "core/io/data_layout_column.h"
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
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"

static const char *TYPES = "TEXT,INTEGER,REAL,BLOB";

bool DataCreateTableDialog::_is_placeholder(const TreeItem *p_item) const {
	return p_item && bool(p_item->get_metadata(COLUMN_NAME));
}

void DataCreateTableDialog::_add_placeholder() {
	// The last row (`array-create-table.png`): type a name in it and it becomes a column.
	TreeItem *item = column_tree->create_item(column_tree->get_root());
	item->set_metadata(COLUMN_NAME, true);
	item->set_text(COLUMN_NAME, TTR("new column..."));
	item->set_editable(COLUMN_NAME, true);
	item->set_custom_color(COLUMN_NAME, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
}

Vector<TreeItem *> DataCreateTableDialog::_get_column_items() const {
	Vector<TreeItem *> items;
	for (TreeItem *item = column_tree->get_root()->get_first_child(); item; item = item->get_next()) {
		if (!_is_placeholder(item)) {
			items.push_back(item);
		}
	}
	return items;
}

TreeItem *DataCreateTableDialog::_add_column_item(const String &p_name, const String &p_type, bool p_key, bool p_not_empty, const String &p_default) {
	TreeItem *last = column_tree->get_root()->get_child_count() > 0 ? column_tree->get_root()->get_child(-1) : nullptr;
	TreeItem *item = column_tree->create_item(column_tree->get_root(), _is_placeholder(last) ? last->get_index() : -1);
	item->set_text(COLUMN_NAME, p_name);
	item->set_editable(COLUMN_NAME, true);
	item->set_cell_mode(COLUMN_TYPE, TreeItem::CELL_MODE_RANGE);
	item->set_text(COLUMN_TYPE, TYPES);
	item->set_range(COLUMN_TYPE, String(TYPES).split(",").find(p_type));
	item->set_editable(COLUMN_TYPE, true);
	_set_on(item, COLUMN_KEY, p_key);
	_set_on(item, COLUMN_NOT_EMPTY, p_not_empty || p_key);
	item->set_text(COLUMN_DEFAULT, p_default);
	item->set_editable(COLUMN_DEFAULT, true);
	return item;
}

bool DataCreateTableDialog::_is_on(const TreeItem *p_item, int p_column) {
	return bool(p_item->get_metadata(p_column));
}

void DataCreateTableDialog::_set_on(TreeItem *p_item, int p_column, bool p_on) {
	p_item->set_metadata(p_column, p_on);
	if (p_column == COLUMN_KEY) {
		p_item->set_text(p_column, p_on ? U"●" : U"○");
	} else {
		p_item->set_text(p_column, p_on ? String(U"✓") : String());
	}
}

void DataCreateTableDialog::_item_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	TreeItem *clicked = column_tree->get_item_at_position(p_position);
	const int column = column_tree->get_column_at_position(p_position);
	if (p_button != MouseButton::LEFT || !clicked || _is_placeholder(clicked)) {
		return;
	}
	if (column == COLUMN_KEY) {
		const bool on = !_is_on(clicked, COLUMN_KEY);
		// One key; a key is never empty.
		for (TreeItem *item : _get_column_items()) {
			_set_on(item, COLUMN_KEY, item == clicked && on);
		}
		_set_on(clicked, COLUMN_NOT_EMPTY, on || _is_on(clicked, COLUMN_NOT_EMPTY));
	} else if (column == COLUMN_NOT_EMPTY && !_is_on(clicked, COLUMN_KEY)) {
		_set_on(clicked, COLUMN_NOT_EMPTY, !_is_on(clicked, COLUMN_NOT_EMPTY));
	}
	_update();
}

void DataCreateTableDialog::_fill_columns(int p_source) {
	column_tree->clear();
	column_tree->create_item();
	if (p_source == SOURCE_EMPTY) {
		_add_placeholder();
		return;
	}
	if (p_source == SOURCE_LAYOUT || p_source == SOURCE_CLASS) {
		_add_placeholder();
		if (layout.is_valid()) {
			const TypedArray<DataLayoutColumn> layout_columns = layout->get_columns();
			for (int i = 0; i < layout_columns.size(); i++) {
				const Ref<DataLayoutColumn> column = layout_columns[i];
				const String name = column->get_name();
				const bool key = name == key_column || (key_column.is_empty() && name == "id");
				Variant sample;
				switch (column->get_value_type()) {
					case Variant::BOOL:
					case Variant::INT:
						sample = 0;
						break;
					case Variant::FLOAT:
						sample = 0.0;
						break;
					default:
						break;
				}
				_add_column_item(name, get_sql_type(sample), key, key, String());
			}
		}
		info_label->set_text(vformat(TTR("%d entries of %s will be inserted as rows; columns that match are filled."), rows.size(), request.get_member()));
		return;
	}
	_add_placeholder();
	for (const String &name : columns) {
		Variant sample;
		for (int i = 0; i < rows.size() && sample.get_type() == Variant::NIL; i++) {
			sample = Dictionary(rows[i]).get(name, Variant());
		}
		const bool key = (!key_column.is_empty() && name == key_column) || (key_column.is_empty() && name == "id");
		_add_column_item(name, get_sql_type(sample), key, key, String());
	}
	info_label->set_text(vformat(TTR("%d entries of %s will be inserted as rows."), rows.size(), request.get_member()));
}

void DataCreateTableDialog::_update() {
	String hint;
	if (!database_edit->get_text().strip_edges().is_empty()) {
		hint = check_database_path(database_edit->get_text());
	}
	if (hint.is_empty() && table_edit->get_text().strip_edges().is_empty()) {
		hint = TTR("Enter a table name.");
	}
	if (hint.is_empty() && _get_column_items().is_empty()) {
		hint = TTR("A table needs at least one column.");
	}
	// Said here, with Create disabled: a warning after the click came behind the closed dialog (#868).
	const String database_path = get_open_path(database_edit->get_text().strip_edges());
	bool table_exists = false;
	if (hint.is_empty() && FileAccess::exists(database_path)) {
		Ref<SQLiteDatabase> probe;
		probe.instantiate();
		const String table = table_edit->get_text().strip_edges();
		if (probe->open(database_path, SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK && probe->has_table(table)) {
			table_exists = true;
			hint = vformat(TTR("The table \"%s\" exists already in this database. Enter another name, or use Insert Into Table."), table);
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
	message_label->set_text(hint);
	message_label->set_visible(!message_label->get_text().is_empty());
	get_ok_button()->set_disabled(!hint.is_empty() || database_edit->get_text().strip_edges().is_empty());
}

void DataCreateTableDialog::_database_changed() {
	_update();
}

void DataCreateTableDialog::_table_changed(const String &) {
	_update();
}

void DataCreateTableDialog::_source_selected(int p_index) {
	if (p_index == SOURCE_LAYOUT) {
		layout_dialog->popup_file_dialog();
		return;
	}
	if (p_index == SOURCE_CLASS) {
		class_dialog->popup_create(true, false, String(), String());
		return;
	}
	layout.unref();
	_fill_columns(p_index);
	_update();
}

void DataCreateTableDialog::_layout_selected(const String &p_path) {
	layout = ResourceLoader::load(p_path);
	if (layout.is_null()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("\"%s\" is not a DataLayout."), p_path.get_file()));
		return;
	}
	source_choice->set_item_text(SOURCE_LAYOUT, vformat(TTR("DataLayout file %s"), p_path.get_file()));
	source_choice->select(SOURCE_LAYOUT);
	_fill_columns(SOURCE_LAYOUT);
	_update();
}

void DataCreateTableDialog::_class_selected() {
	const String type = class_dialog->get_selected_type();
	layout = DataLayout::create_from_class(type);
	if (layout.is_null() || layout->get_columns().is_empty()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has no stored variables to make columns from."), type));
		return;
	}
	source_choice->set_item_text(SOURCE_CLASS, vformat(TTR("Class %s"), type));
	source_choice->select(SOURCE_CLASS);
	_fill_columns(SOURCE_CLASS);
	_update();
}

void DataCreateTableDialog::_add_column() {
	TreeItem *item = _add_column_item(TTR("column"), "TEXT", false, false, String());
	column_tree->set_selected(item, COLUMN_NAME);
	_update();
}

void DataCreateTableDialog::_delete_column() {
	TreeItem *item = column_tree->get_selected();
	if (item && !_is_placeholder(item)) {
		item->get_parent()->remove_child(item);
		memdelete(item);
	}
	_update();
}

void DataCreateTableDialog::_item_edited() {
	TreeItem *edited = column_tree->get_edited();
	if (edited && _is_placeholder(edited)) {
		const String name = edited->get_text(COLUMN_NAME).strip_edges();
		if (name.is_empty() || name == TTR("new column...")) {
			edited->set_text(COLUMN_NAME, TTR("new column..."));
			return;
		}
		// The row becomes a column; a new placeholder follows.
		column_tree->get_root()->remove_child(edited);
		memdelete(edited);
		TreeItem *item = _add_column_item(name, "TEXT", false, false, String());
		_add_placeholder();
		column_tree->set_selected(item, COLUMN_NAME);
		_update();
		return;
	}
	_update();
}

Error DataCreateTableDialog::create_and_insert(const Ref<SQLiteDatabase> &p_db, const String &p_table, const PackedStringArray &p_definitions, const PackedStringArray &p_names, const PackedStringArray &p_entry_columns, const Array &p_rows, int &r_inserted, String &r_message) {
	r_inserted = 0;
	if (p_db->has_table(p_table)) {
		r_message = vformat(TTR("The table \"%s\" exists already in this database. Enter another name, or use Insert Into Table."), p_table);
		return ERR_ALREADY_EXISTS;
	}
	PackedStringArray used;
	for (const String &name : p_names) {
		if (p_entry_columns.has(name)) {
			used.push_back(name);
		}
	}
	// A database held by a data request, or in a transaction of its own, writes nothing (#869 Q7).
	Error err = p_db->begin_transaction();
	if (err != OK) {
		r_message = p_db->get_last_error_message();
		return err;
	}
	err = p_db->execute("CREATE TABLE " + quote_name(p_table) + " (" + String(", ").join(p_definitions) + ")");
	if (err == OK) {
		PackedStringArray quoted;
		PackedStringArray marks;
		for (const String &name : used) {
			quoted.push_back(quote_name(name));
			marks.push_back("?");
		}
		const String sql = "INSERT INTO " + quote_name(p_table) + " (" + String(", ").join(quoted) + ") VALUES (" + String(", ").join(marks) + ")";
		for (int i = 0; i < p_rows.size() && err == OK && !used.is_empty(); i++) {
			Array params;
			for (const String &name : used) {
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
	String message;
	Ref<SQLiteDatabase> db = _open_database(message);
	if (db.is_null()) {
		EditorNode::get_singleton()->show_warning(message);
		return;
	}
	const String table = table_edit->get_text().strip_edges();
	PackedStringArray definitions;
	PackedStringArray names;
	for (TreeItem *item : _get_column_items()) {
		const String name = item->get_text(COLUMN_NAME).strip_edges();
		if (name.is_empty() || names.has(name)) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("The column name \"%s\" is empty or used twice."), name));
			return;
		}
		names.push_back(name);
		String definition = quote_name(name) + " " + String(TYPES).split(",")[(int)item->get_range(COLUMN_TYPE)];
		if (_is_on(item, COLUMN_KEY)) {
			definition += " PRIMARY KEY";
		}
		if (_is_on(item, COLUMN_NOT_EMPTY)) {
			definition += " NOT NULL";
		}
		const String default_value = item->get_text(COLUMN_DEFAULT).strip_edges();
		if (!default_value.is_empty()) {
			definition += " DEFAULT " + (default_value.is_valid_float() ? default_value : "'" + default_value.replace("'", "''") + "'");
		}
		definitions.push_back(definition);
	}
	int inserted = 0;
	const Error err = create_and_insert(db, table, definitions, names, columns, rows, inserted, message);
	if (err == ERR_ALREADY_EXISTS) {
		db->close();
		EditorNode::get_singleton()->show_warning(message);
		return;
	}
	if (err != OK) {
		db->close();
		EditorNode::get_singleton()->show_warning(vformat(TTR("The table was not created: %s"), message));
		return;
	}
	remember_database(database_edit->get_text().strip_edges());
	db->close();
	EditorToaster::get_singleton()->popup_str(vformat(TTR("Created the table \"%s\" with %d rows."), table, inserted));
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
	source_choice->select(0);
	layout.unref();
	_fill_columns(0);
	_update();
	DataTransferStyle::popup_in_editor(this, Size2(640, 0) * EDSCALE);
}

DataCreateTableDialog::DataCreateTableDialog() {
	set_title(TTR(U"Save In SQLite Database · Create New Table"));
	set_ok_button_text(TTR("Create and Insert"));
	connect(SceneStringName(confirmed), callable_mp(this, &DataCreateTableDialog::_confirmed));

	VBoxContainer *root = DataTransferStyle::make_scrolled_body(this); // Long previews and tables scroll inside.

	_add_database_row(root, true);

	HBoxContainer *table_row = memnew(HBoxContainer);
	table_row->add_child(DataTransferStyle::make_label(TTR("Table name"), DataTransferStyle::label_head(), 110));
	table_edit = memnew(LineEdit);
	table_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	DataTransferStyle::apply_input(table_edit);
	table_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataCreateTableDialog::_table_changed));
	table_row->add_child(table_edit);
	root->add_child(table_row);

	HBoxContainer *from_row = memnew(HBoxContainer);
	from_row->add_child(DataTransferStyle::make_label(TTR("Columns from"), DataTransferStyle::label_head(), 110));
	source_choice = memnew(OptionButton);
	source_choice->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	source_choice->connect(SceneStringName(item_selected), callable_mp(this, &DataCreateTableDialog::_source_selected));
	from_row->add_child(source_choice);
	from_row->add_child(DataTransferStyle::make_label(TTR(U"(Empty · DataLayout file · Class · Entries)"), DataTransferStyle::label_dim()));
	root->add_child(from_row);

	column_tree = memnew(Tree);
	column_tree->set_columns(COLUMN_MAX);
	column_tree->set_column_titles_visible(true);
	column_tree->set_column_title(COLUMN_NAME, TTR("Name"));
	column_tree->set_column_title(COLUMN_TYPE, TTR("Type"));
	column_tree->set_column_title(COLUMN_KEY, TTR("Key"));
	column_tree->set_column_title(COLUMN_NOT_EMPTY, TTR("Not empty"));
	column_tree->set_column_title(COLUMN_DEFAULT, TTR("Default"));
	// The columns of the New Table dialog of the dock (`sqlite-new-table.png`, `array-create-table.png`).
	column_tree->set_column_custom_minimum_width(COLUMN_NAME, 140 * EDSCALE);
	column_tree->set_column_custom_minimum_width(COLUMN_TYPE, 120 * EDSCALE);
	column_tree->set_column_expand(COLUMN_KEY, false);
	column_tree->set_column_custom_minimum_width(COLUMN_KEY, 60 * EDSCALE);
	column_tree->set_column_expand(COLUMN_NOT_EMPTY, false);
	column_tree->set_column_custom_minimum_width(COLUMN_NOT_EMPTY, 110 * EDSCALE);
	column_tree->set_column_custom_minimum_width(COLUMN_DEFAULT, 90 * EDSCALE);
	DataTransferStyle::apply_table(column_tree);
	DataTransferStyle::align_titles_left(column_tree);
	DataTransferStyle::fit_table_to_rows(column_tree);
	column_tree->connect("item_edited", callable_mp(this, &DataCreateTableDialog::_item_edited));
	column_tree->connect("item_mouse_selected", callable_mp(this, &DataCreateTableDialog::_item_mouse_selected));
	root->add_child(column_tree);

	HBoxContainer *buttons = memnew(HBoxContainer);
	add_button_column = memnew(Button);
	add_button_column->set_text(TTR("+ Column"));
	DataTransferStyle::apply_button(add_button_column);
	add_button_column->connect(SceneStringName(pressed), callable_mp(this, &DataCreateTableDialog::_add_column));
	delete_button_column = memnew(Button);
	delete_button_column->set_text(TTR("Delete"));
	DataTransferStyle::apply_button(delete_button_column);
	delete_button_column->connect(SceneStringName(pressed), callable_mp(this, &DataCreateTableDialog::_delete_column));
	buttons->add_child(add_button_column);
	buttons->add_child(delete_button_column);
	root->add_child(buttons);

	layout_dialog = memnew(EditorFileDialog);
	layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	layout_dialog->add_filter("*.tres,*.res", TTR("DataLayout"));
	layout_dialog->connect("file_selected", callable_mp(this, &DataCreateTableDialog::_layout_selected));
	add_child(layout_dialog);
	class_dialog = memnew(CreateDialog);
	class_dialog->set_base_type("Resource");
	class_dialog->connect("create", callable_mp(this, &DataCreateTableDialog::_class_selected));
	add_child(class_dialog);

	info_label = DataTransferStyle::make_label(String(), DataTransferStyle::label_dim());
	root->add_child(info_label);
	message_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning());
	root->add_child(message_label);
	DataTransferStyle::arrange_footer(this);
}
