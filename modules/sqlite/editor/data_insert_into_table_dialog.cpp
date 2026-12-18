/**************************************************************************/
/*  data_insert_into_table_dialog.cpp                                     */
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

#include "data_insert_into_table_dialog.h"

#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_style.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_toaster.h"
#include "scene/gui/check_box.h"

void DataInsertIntoTableDialog::_load_tables() {
	tables.clear();
	table_tree->clear();
	table_tree->create_item();
	const String path = database_edit->get_text().strip_edges();
	const String hint = check_database_path(path);
	if (!hint.is_empty() || !FileAccess::exists(path)) {
		message_label->set_text(hint.is_empty() ? vformat(TTR("\"%s\" does not exist. Use + in Create New Table to make a database."), path.get_file()) : hint);
		message_label->set_visible(!message_label->get_text().is_empty());
		return;
	}
	Ref<SQLiteDatabase> db;
	db.instantiate();
	if (db->open(get_open_path(path), SQLiteDatabase::OPEN_MODE_READ_ONLY) != OK) {
		message_label->set_text(vformat(TTR("Cannot open \"%s\": %s"), path.get_file(), db->get_last_error_message()));
		message_label->set_visible(!message_label->get_text().is_empty());
		return;
	}
	message_label->set_text(String());
	message_label->set_visible(!message_label->get_text().is_empty());
	for (const String &name : db->get_table_names()) {
		TableInfo info;
		info.name = name;
		int key_index = INT_MAX;
		for (int i = 0; i < db->get_columns(name).size(); i++) {
			const Ref<SQLiteColumn> column = db->get_columns(name)[i];
			info.table_columns.push_back(column->get_name());
			if (column->get_primary_key_index() > 0 && column->get_primary_key_index() < key_index && columns.has(column->get_name())) {
				info.key = column->get_name();
				key_index = column->get_primary_key_index();
			}
		}
		const PackedStringArray missing = get_missing_columns(info.table_columns, columns);
		info.fits = missing.is_empty();
		TreeItem *item = table_tree->create_item(table_tree->get_root());
		item->set_text(0, name);
		item->set_text(1, itos(db->get_row_count(name)));
		item->set_text(2, info.fits ? TTR("yes") : TTR("no"));
		if (info.fits) {
			PackedStringArray extra;
			for (const String &column : info.table_columns) {
				if (!columns.has(column)) {
					extra.push_back(column);
				}
			}
			item->set_text(3, extra.is_empty() ? vformat(TTR("has %s"), String(", ").join(columns)) : vformat(TTR("has all %d, plus %s (stays empty)"), columns.size(), String(", ").join(extra)));
		} else {
			item->set_text(3, vformat(TTR("no column: %s"), String(", ").join(missing)));
			for (int c = 0; c < 4; c++) {
				item->set_custom_color(c, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
				item->set_selectable(c, false);
			}
		}
		tables.push_back(info);
	}
	db->close();
	_update();
}

PackedStringArray DataInsertIntoTableDialog::get_missing_columns(const PackedStringArray &p_table_columns, const PackedStringArray &p_entry_columns) {
	PackedStringArray missing;
	for (const String &variable : p_entry_columns) {
		if (!p_table_columns.has(variable)) {
			missing.push_back(variable);
		}
	}
	return missing;
}

PackedStringArray DataInsertIntoTableDialog::get_existing_keys(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_key) {
	PackedStringArray existing;
	if (p_key.is_empty()) {
		return existing;
	}
	const TypedArray<Dictionary> result = p_db->query("SELECT " + quote_name(p_key) + " AS k FROM " + quote_name(p_table));
	for (int i = 0; i < result.size(); i++) {
		existing.push_back(String(Dictionary(result[i]).get("k", Variant())));
	}
	return existing;
}

Error DataInsertIntoTableDialog::insert_rows(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_key, const PackedStringArray &p_columns, const Array &p_rows, bool p_replace, int &r_inserted, int &r_skipped, PackedStringArray &r_skipped_keys, String &r_message) {
	r_inserted = 0;
	r_skipped = 0;
	r_skipped_keys.clear();
	PackedStringArray quoted;
	PackedStringArray marks;
	for (const String &name : p_columns) {
		quoted.push_back(quote_name(name));
		marks.push_back("?");
	}
	const String sql = String(p_replace ? "INSERT OR REPLACE INTO " : "INSERT INTO ") + quote_name(p_table) + " (" + String(", ").join(quoted) + ") VALUES (" + String(", ").join(marks) + ")";
	const PackedStringArray existing = get_existing_keys(p_db, p_table, p_key);
	// A database held by a data request, or in a transaction of its own, writes nothing (#869 Q7).
	Error err = p_db->begin_transaction();
	if (err != OK) {
		r_message = p_db->get_last_error_message();
		return err;
	}
	for (int i = 0; i < p_rows.size() && err == OK; i++) {
		const Dictionary row = p_rows[i];
		if (!p_replace && !p_key.is_empty() && existing.has(String(row.get(p_key, Variant())))) {
			r_skipped++;
			r_skipped_keys.push_back(String(row.get(p_key, Variant())));
			continue;
		}
		Array params;
		for (const String &name : p_columns) {
			params.push_back(to_sql_value(row.get(name, Variant())));
		}
		err = p_db->execute(sql, params);
		if (err == OK) {
			r_inserted++;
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

PackedStringArray DataInsertIntoTableDialog::_existing_keys(const Ref<SQLiteDatabase> &p_db, const TableInfo &p_table) const {
	return get_existing_keys(p_db, p_table.name, p_table.key);
}

void DataInsertIntoTableDialog::_update() {
	TreeItem *selected = table_tree->get_selected();
	if (!selected) {
		summary_label->set_text(vformat(TTR("%d rows to insert."), rows.size()));
		summary_label->set_visible(!summary_label->get_text().is_empty());
		get_ok_button()->set_text(TTR("Insert"));
		get_ok_button()->set_disabled(true);
		return;
	}
	const TableInfo *table = nullptr;
	for (const TableInfo &info : tables) {
		if (info.name == selected->get_text(0)) {
			table = &info;
		}
	}
	if (!table || !table->fits) {
		get_ok_button()->set_disabled(true);
		return;
	}
	int skipped = 0;
	PackedStringArray skipped_keys;
	if (!table->key.is_empty()) {
		Ref<SQLiteDatabase> db;
		db.instantiate();
		if (db->open(database_edit->get_text().strip_edges(), SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK) {
			const PackedStringArray existing = _existing_keys(db, *table);
			for (int i = 0; i < rows.size(); i++) {
				const String key = String(Dictionary(rows[i]).get(table->key, Variant()));
				if (existing.has(key)) {
					skipped++;
					if (skipped_keys.size() < 5) {
						skipped_keys.push_back(key);
					}
				}
			}
			db->close();
		}
	}
	const int writes = skip_radio->is_pressed() ? rows.size() - skipped : rows.size();
	String text = vformat(TTR("%d rows to insert."), rows.size());
	if (skipped > 0) {
		text += " " + vformat(TTR("%d keys exist already in %s: %s."), skipped, table->name, String(", ").join(skipped_keys) + (skipped > skipped_keys.size() ? String(", ...") : String()));
	}
	summary_label->set_text(text);
	summary_label->set_visible(!summary_label->get_text().is_empty());
	get_ok_button()->set_text(vformat(writes == 1 ? TTR("Insert %d Row") : TTR("Insert %d Rows"), writes));
	get_ok_button()->set_disabled(writes == 0);
}

void DataInsertIntoTableDialog::_database_changed() {
	_load_tables();
}

void DataInsertIntoTableDialog::_table_selected() {
	_update();
}

void DataInsertIntoTableDialog::_mode_toggled(bool p_on, int p_which) {
	if (updating) {
		return;
	}
	if (!p_on) {
		// The two radios share a ButtonGroup: update once, on the one turned on.
		return;
	}
	_update();
}

void DataInsertIntoTableDialog::_confirmed() {
	TreeItem *selected = table_tree->get_selected();
	ERR_FAIL_NULL(selected);
	const TableInfo *table = nullptr;
	for (const TableInfo &info : tables) {
		if (info.name == selected->get_text(0)) {
			table = &info;
		}
	}
	ERR_FAIL_NULL(table);
	String message;
	Ref<SQLiteDatabase> db = _open_database(message);
	if (db.is_null()) {
		EditorNode::get_singleton()->show_warning(message);
		return;
	}
	const bool replace = replace_radio->is_pressed();
	int inserted = 0;
	int skipped = 0;
	PackedStringArray skipped_keys;
	const Error err = insert_rows(db, table->name, table->key, columns, rows, replace, inserted, skipped, skipped_keys, message);
	if (err != OK) {
		db->close();
		EditorNode::get_singleton()->show_warning(vformat(TTR("Nothing was inserted: %s"), message));
		return;
	}
	remember_database(database_edit->get_text().strip_edges());
	db->close();
	String report = vformat(TTR("Inserted %d rows into \"%s\"."), inserted, table->name);
	if (!skipped_keys.is_empty()) {
		report += " " + vformat(TTR("Skipped %d keys that exist already: %s."), skipped_keys.size(), String(", ").join(skipped_keys));
	}
	EditorToaster::get_singleton()->popup_str(report);
}

void DataInsertIntoTableDialog::popup_for(const DataTransferRequest &p_request) {
	DataSaveInSQLiteDatabaseDialog::popup_for(p_request);
	if (rows.is_empty() && columns.is_empty()) {
		return;
	}
	set_title(TTR(U"Save In SQLite Database · Insert Into Table"));
	source_edit->set_text(DataSerializeBackend::describe_source(request.get_origin(), request.target_kind == DataTransferRequest::TARGET_COLLECTION ? request.get_member() : String(), value));
	skip_radio->set_pressed_no_signal(true);
	replace_radio->set_pressed_no_signal(false);
	if (database_edit->get_text().is_empty()) {
		database_edit->set_text(get_default_database());
	}
	_load_tables();
	DataTransferStyle::popup_in_editor(this, Size2(640, 0) * EDSCALE);
}

DataInsertIntoTableDialog::DataInsertIntoTableDialog() {
	set_title(TTR(U"Save In SQLite Database · Insert Into Table"));
	set_ok_button_text(TTR("Insert"));
	connect(SceneStringName(confirmed), callable_mp(this, &DataInsertIntoTableDialog::_confirmed));

	VBoxContainer *root = DataTransferStyle::make_scrolled_body(this); // Long previews and tables scroll inside.

	_add_source_row(root);
	_add_database_row(root, false);

	root->add_child(DataTransferStyle::make_label(TTR("Tables of this database"), DataTransferStyle::label_head()));
	table_tree = memnew(Tree);
	table_tree->set_columns(4);
	table_tree->set_column_titles_visible(true);
	table_tree->set_column_title(0, TTR("Table"));
	table_tree->set_column_title(1, TTR("Rows"));
	table_tree->set_column_title(2, TTR("Fits"));
	table_tree->set_column_title(3, TTR("Why"));
	// `insert-into-table.png`: Table, Rows and Fits narrow, Why takes the rest.
	table_tree->set_column_expand(0, false);
	table_tree->set_column_custom_minimum_width(0, 165 * EDSCALE);
	table_tree->set_column_expand(1, false);
	table_tree->set_column_custom_minimum_width(1, 70 * EDSCALE);
	table_tree->set_column_expand(2, false);
	table_tree->set_column_custom_minimum_width(2, 55 * EDSCALE);
	table_tree->set_column_expand(3, true);
	table_tree->set_select_mode(Tree::SELECT_ROW);
	DataTransferStyle::apply_table(table_tree);
	DataTransferStyle::align_titles_left(table_tree);
	DataTransferStyle::fit_table_to_rows(table_tree);
	table_tree->connect("item_selected", callable_mp(this, &DataInsertIntoTableDialog::_table_selected));
	root->add_child(table_tree);

	HBoxContainer *mode_row = memnew(HBoxContainer);
	mode_row->add_child(DataTransferStyle::make_label(TTR("Key exists"), DataTransferStyle::label_head(), 110));
	Ref<ButtonGroup> mode_group;
	mode_group.instantiate();
	skip_radio = memnew(CheckBox);
	skip_radio->set_button_group(mode_group);
	skip_radio->set_text(TTR("Skip the row and report it"));
	skip_radio->set_pressed_no_signal(true);
	skip_radio->connect(SceneStringName(toggled), callable_mp(this, &DataInsertIntoTableDialog::_mode_toggled).bind(0));
	replace_radio = memnew(CheckBox);
	replace_radio->set_button_group(mode_group);
	replace_radio->set_text(TTR("Replace the row"));
	replace_radio->connect(SceneStringName(toggled), callable_mp(this, &DataInsertIntoTableDialog::_mode_toggled).bind(1));
	mode_row->add_child(skip_radio);
	mode_row->add_child(replace_radio);
	root->add_child(mode_row);

	summary_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_dim());
	root->add_child(summary_label);
	message_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning());
	root->add_child(message_label);
	DataTransferStyle::arrange_footer(this);
}
