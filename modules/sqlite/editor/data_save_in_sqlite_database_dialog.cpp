/**************************************************************************/
/*  data_save_in_sqlite_database_dialog.cpp                               */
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

#include "data_save_in_sqlite_database_dialog.h"

#include "../sqlite_options.h"
#include "data_create_table_dialog.h"
#include "data_insert_into_table_dialog.h"
#include "sqlite_database_dock.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/data/data_serialize_menu_plugin.h"
#include "editor/data/data_transfer_style.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/main/node.h"

static DataCreateTableDialog *create_dialog = nullptr;
static DataInsertIntoTableDialog *insert_dialog = nullptr;

String DataSaveInSQLiteDatabaseDialog::get_default_database() {
	const String last = EditorSettings::get_singleton() ? String(EditorSettings::get_singleton()->get_project_metadata("sqlite_save", "last_database", String())) : String();
	if (!last.is_empty() && FileAccess::exists(last)) {
		return last;
	}
	const SQLiteDatabaseDock *dock = SQLiteDatabaseDock::get_singleton();
	const String open = dock ? dock->get_current_path() : String();
	return open.is_empty() ? String("res://data/game.db") : open;
}

void DataSaveInSQLiteDatabaseDialog::remember_database(const String &p_path) {
	if (EditorSettings::get_singleton() && !p_path.is_empty()) {
		EditorSettings::get_singleton()->set_project_metadata("sqlite_save", "last_database", p_path);
	}
}

String DataSaveInSQLiteDatabaseDialog::check_database_path(const String &p_path) {
	if (p_path.strip_edges().is_empty()) {
		return TTR("Pick a database file.");
	}
	// In the editor res:// is writable; only a running game has it read-only.
	if (p_path.begins_with("res://") && !Engine::get_singleton()->is_editor_hint()) {
		return TTR("A database in res:// cannot be written here: the project files of an exported game are read-only. Use user://.");
	}
	const String extension = p_path.get_extension().to_lower();
	if (extension != "db3" && extension != "db" && extension != "sqlite" && extension != "sqlite3") {
		return TTR("A database file ends in .db3, .db, .sqlite or .sqlite3.");
	}
	return check_write_access(p_path);
}

String DataSaveInSQLiteDatabaseDialog::check_write_access(const String &p_path) {
	// Said before the write, with OK disabled: a refused write never fails silently (#868).
	const String path = p_path.strip_edges();
	const String disk = path.begins_with("res://") ? ProjectSettings::get_singleton()->globalize_path(path) : path;
	if (FileAccess::exists(disk)) {
		if (FileAccess::get_read_only_attribute(disk) || FileAccess::open(disk, FileAccess::READ_WRITE).is_null()) {
			return vformat(TTR("\"%s\" is read-only: no table can be written into it. Pick another file or make it writable."), path.get_file());
		}
		return String();
	}
	// A new file: the nearest folder that exists must take a new file.
	String folder = disk.get_base_dir();
	while (!DirAccess::dir_exists_absolute(folder)) {
		const String up = folder.get_base_dir();
		if (up == folder || up.is_empty()) {
			break;
		}
		folder = up;
	}
	const String probe = folder.path_join(".sqlite_write_probe.tmp");
	if (FileAccess::open(probe, FileAccess::WRITE).is_null()) {
		return vformat(TTR("The folder of \"%s\" is read-only: the database cannot be made there. Pick another folder, for example in user://."), path.get_file());
	}
	DirAccess::remove_absolute(probe);
	return String();
}

String DataSaveInSQLiteDatabaseDialog::get_open_path(const String &p_path) {
	if (!p_path.begins_with("res://")) {
		return p_path;
	}
	// The SQLite library opens a file of the disk: a res:// path is turned into the project folder, which exists in the editor.
	const String absolute = ProjectSettings::get_singleton()->globalize_path(p_path);
	DirAccess::make_dir_recursive_absolute(absolute.get_base_dir());
	return absolute;
}

String DataSaveInSQLiteDatabaseDialog::quote_name(const String &p_name) {
	return "\"" + p_name.replace("\"", "\"\"") + "\"";
}

String DataSaveInSQLiteDatabaseDialog::get_sql_type(const Variant &p_sample) {
	switch (p_sample.get_type()) {
		case Variant::BOOL:
		case Variant::INT:
			return "INTEGER";
		case Variant::FLOAT:
			return "REAL";
		default:
			return "TEXT";
	}
}

Variant DataSaveInSQLiteDatabaseDialog::to_sql_value(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return Variant();
		case Variant::BOOL:
			return (int64_t)(bool(p_value) ? 1 : 0);
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::STRING:
		case Variant::PACKED_BYTE_ARRAY:
			return p_value;
		default:
			return String(p_value);
	}
}

bool DataSaveInSQLiteDatabaseDialog::collect_rows(const Variant &p_value, String &r_key_column, Array &r_rows, PackedStringArray &r_columns, String &r_message) {
	r_key_column = String();
	r_rows.clear();
	r_columns.clear();
	const Ref<SQLiteOptions> options = SQLiteOptions::create_from_project_settings();
	DataMapper::Settings settings = options->get_mapper_settings();
	Array source;
	if (p_value.get_type() == Variant::ARRAY) {
		source = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		bool keyed = !dictionary.is_empty();
		for (const Variant &key : dictionary.get_key_list()) {
			const Variant::Type type = dictionary[key].get_type();
			keyed = keyed && (type == Variant::DICTIONARY || type == Variant::OBJECT);
		}
		if (keyed) {
			r_key_column = "key";
			for (const Variant &key : dictionary.get_key_list()) {
				Array pair;
				pair.push_back(key);
				pair.push_back(dictionary[key]);
				source.push_back(pair);
			}
		} else {
			source.push_back(p_value);
		}
	} else {
		source.push_back(p_value);
	}
	DataMapper *mapper = DataMapper::get_singleton();
	Array plain_rows;
	for (int i = 0; i < source.size(); i++) {
		Variant element = source[i];
		Variant key;
		if (!r_key_column.is_empty()) {
			key = Array(element)[0];
			element = Array(element)[1];
		}
		Ref<DataResult> result;
		result.instantiate();
		Variant plain = mapper->value_to_plain(element, PropertyInfo(), settings, vformat("[%d]", i), result.ptr());
		if (!result->is_ok()) {
			r_message = result->get_error_message();
			return false;
		}
		if (!r_key_column.is_empty()) {
			Dictionary record;
			record[r_key_column] = key;
			if (plain.get_type() == Variant::DICTIONARY) {
				record.merge(plain);
			} else {
				record["value"] = plain;
			}
			plain = record;
		}
		plain_rows.push_back(plain);
	}
	const Dictionary tables = mapper->values_to_tables(plain_rows, "data", r_key_column);
	if (tables.is_empty() || !tables.has("data")) {
		r_message = TTR("The values do not fit a table.");
		return false;
	}
	r_rows = tables["data"];
	for (int i = 0; i < r_rows.size(); i++) {
		for (const Variant &name : Dictionary(r_rows[i]).get_key_list()) {
			if (!r_columns.has(String(name))) {
				r_columns.push_back(name);
			}
		}
	}
	return true;
}

bool DataSaveInSQLiteDatabaseDialog::_collect(String &r_message) {
	rows.clear();
	columns.clear();
	key_column = String();
	Object *holder = request.get_holder();
	if (!holder) {
		r_message = TTR("The source does not exist any more.");
		return false;
	}
	if (request.target_kind == DataTransferRequest::TARGET_NODE_TREE) {
		const Ref<SQLiteOptions> options = SQLiteOptions::create_from_project_settings();
		Node *node = Object::cast_to<Node>(holder);
		Ref<DataResult> result;
		result.instantiate();
		const TypedArray<Dictionary> records = NodeRecords::collect(node, Ref<PropertySelection>(), NodeRecords::SCOPE_SELF_AND_DESCENDANTS, options->get_mapping(), result.ptr());
		if (!result->is_ok()) {
			r_message = result->get_error_message();
			return false;
		}
		Array source;
		for (int i = 0; i < records.size(); i++) {
			source.push_back(records[i]);
		}
		value = source;
	} else {
		value = request.get_value();
	}
	return collect_rows(value, key_column, rows, columns, r_message);
}

Ref<SQLiteDatabase> DataSaveInSQLiteDatabaseDialog::_open_database(String &r_message) const {
	const String path = database_edit->get_text().strip_edges();
	r_message = check_database_path(path);
	if (!r_message.is_empty()) {
		return Ref<SQLiteDatabase>();
	}
	Ref<SQLiteDatabase> db;
	db.instantiate();
	const Error err = db->open(get_open_path(path), SQLiteDatabase::OPEN_MODE_CREATE);
	if (err != OK) {
		r_message = vformat(TTR("Cannot open \"%s\": %s"), path.get_file(), db->get_last_error_message());
		return Ref<SQLiteDatabase>();
	}
	return db;
}

void DataSaveInSQLiteDatabaseDialog::_add_source_row(VBoxContainer *p_parent) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_child(DataTransferStyle::make_label(TTR("Source"), DataTransferStyle::label_head(), 110));
	source_edit = memnew(LineEdit);
	source_edit->set_editable(false);
	source_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	DataTransferStyle::apply_input(source_edit);
	row->add_child(source_edit);
	p_parent->add_child(row);
}

void DataSaveInSQLiteDatabaseDialog::_add_database_row(VBoxContainer *p_parent, bool p_with_new) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_child(DataTransferStyle::make_label(TTR("Database"), DataTransferStyle::label_head(), 110));
	database_edit = memnew(LineEdit);
	database_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	DataTransferStyle::apply_input(database_edit);
	database_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSaveInSQLiteDatabaseDialog::_database_text_changed));
	row->add_child(database_edit);
	database_button = memnew(Button);
	database_button->set_text("...");
	database_button->set_tooltip_text(TTR("Pick a database file."));
	DataTransferStyle::apply_button(database_button);
	database_button->connect(SceneStringName(pressed), callable_mp(this, &DataSaveInSQLiteDatabaseDialog::_browse_database));
	row->add_child(database_button);
	if (p_with_new) {
		new_database_button = memnew(Button);
		new_database_button->set_text("+");
		new_database_button->set_tooltip_text(TTR("Create a new database file."));
		DataTransferStyle::apply_button(new_database_button);
		new_database_button->connect(SceneStringName(pressed), callable_mp(this, &DataSaveInSQLiteDatabaseDialog::_new_database));
		row->add_child(new_database_button);
	}
	p_parent->add_child(row);
}

void DataSaveInSQLiteDatabaseDialog::_database_text_changed(const String &) {
	_database_changed();
}

void DataSaveInSQLiteDatabaseDialog::_browse_database() {
	database_new = false;
	database_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	database_dialog->popup_file_dialog();
}

void DataSaveInSQLiteDatabaseDialog::_new_database() {
	database_new = true;
	database_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	database_dialog->set_current_file(target_name + ".db3");
	database_dialog->popup_file_dialog();
}

void DataSaveInSQLiteDatabaseDialog::_database_selected(const String &p_path) {
	database_edit->set_text(p_path);
	_database_changed();
}

void DataSaveInSQLiteDatabaseDialog::popup_for(const DataTransferRequest &p_request) {
	request = p_request;
	target_name = request.get_target_name();
	String message;
	if (!_collect(message)) {
		EditorNode::get_singleton()->show_warning(message);
		return;
	}
	if (source_edit) {
		source_edit->set_text(vformat(U"%s · %s (%d)", request.get_origin(), request.get_member(), rows.size()));
	}
}

void DataSaveInSQLiteDatabaseDialog::open_from_menu(int p_kind, int64_t p_object, const StringName &p_property, int p_action) {
	DataTransferRequest request;
	request.target_kind = DataTransferRequest::TargetKind(p_kind);
	request.target = ObjectID((uint64_t)p_object);
	request.property = p_property;
	Control *base = EditorNode::get_singleton()->get_gui_base();
	if (!create_dialog) {
		create_dialog = memnew(DataCreateTableDialog);
		base->add_child(create_dialog);
		insert_dialog = memnew(DataInsertIntoTableDialog);
		base->add_child(insert_dialog);
	}
	if (p_action == DataSerializeMenuPlugin::SQLITE_CREATE_TABLE) {
		create_dialog->popup_for(request);
	} else {
		insert_dialog->popup_for(request);
	}
}

void DataSaveInSQLiteDatabaseDialog::register_handler() {
	DataSerializeMenuPlugin::set_sqlite_handler(callable_mp_static(&DataSaveInSQLiteDatabaseDialog::open_from_menu));
}

void DataSaveInSQLiteDatabaseDialog::_bind_methods() {
}

DataSaveInSQLiteDatabaseDialog::DataSaveInSQLiteDatabaseDialog() {
	DataTransferStyle::apply_dialog(this);
	database_dialog = memnew(EditorFileDialog);
	database_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	database_dialog->add_filter("*.db3,*.db,*.sqlite,*.sqlite3", TTR("SQLite Database"));
	database_dialog->connect("file_selected", callable_mp(this, &DataSaveInSQLiteDatabaseDialog::_database_selected));
	add_child(database_dialog);
}
