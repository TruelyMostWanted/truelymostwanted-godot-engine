/**************************************************************************/
/*  data_deserialize_from_dialog.cpp                                      */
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

#include "data_deserialize_from_dialog.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/string/translation_server.h"
#include "editor/data/data_transfer_style.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_formats.h"
#include "editor/docks/node_records_dialog.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_file_dialog.h"
#include "scene/gui/option_button.h"
#include "scene/main/node.h"

static String _cell_text(const Variant &p_value) {
	if (p_value.get_type() == Variant::NIL) {
		return String();
	}
	String text = p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME ? String(p_value) : p_value.get_construct_string();
	text = text.replace("\n", " ");
	return text.length() > 48 ? text.left(45) + "..." : text;
}

Ref<EditorDataFormat> DataDeserializeFromDialog::_get_editor_format() const {
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	return formats ? formats->get_format(format.name) : Ref<EditorDataFormat>();
}

String DataDeserializeFromDialog::_get_cell_text(const Variant &p_value) const {
	const Ref<EditorDataFormat> editor_format = _get_editor_format();
	const String text = editor_format.is_valid() ? editor_format->get_cell_text(p_value) : String();
	return _cell_text(text.is_empty() ? p_value : Variant(text));
}

void DataDeserializeFromDialog::_add_note(int p_line, const String &p_where, const String &p_note, bool p_bad) {
	TreeItem *root = notes_tree->get_root() ? notes_tree->get_root() : notes_tree->create_item();
	TreeItem *item = notes_tree->create_item(root);
	item->set_text(0, p_line > 0 ? itos(p_line) : String());
	item->set_text(1, p_where);
	item->set_text(2, p_note);
	if (p_bad) {
		item->set_custom_color(1, DataTransferStyle::color(item->get_tree(), SNAME("bad_text")));
		item->set_custom_bg_color(1, DataTransferStyle::color(item->get_tree(), SNAME("bad_background")));
	}
}

void DataDeserializeFromDialog::_set_blocked(const String &p_message) {
	pending.valid = false;
	footer_label->set_theme_type_variation(DataTransferStyle::label_warning());
	footer_label->set_text(p_message);
	get_ok_button()->set_disabled(true);
}

void DataDeserializeFromDialog::_show_failure(const String &p_message, int p_line, const String &p_variable) {
	_add_note(p_line, p_variable, p_message, true);
	_set_blocked(TTR("1 value does not fit. Fix the file first."));
}

Ref<Resource> DataDeserializeFromDialog::_get_binary_layout(const String &p_path) const {
	const String layout_path = p_path.get_basename() + "_binary_layout.tres";
	if (ResourceLoader::exists(layout_path)) {
		return ResourceLoader::load(layout_path);
	}
	return Ref<Resource>();
}

// The rows of a plain value: an Array is its records, a Dictionary one row per key.
static Array _plain_rows(const Variant &p_plain) {
	Array records;
	if (p_plain.get_type() == Variant::ARRAY) {
		records = p_plain;
	} else if (p_plain.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_plain;
		for (const Variant &key : dictionary.get_key_list()) {
			Dictionary row;
			row["key"] = key;
			if (dictionary[key].get_type() == Variant::DICTIONARY) {
				row.merge(dictionary[key]);
			} else {
				row["value"] = dictionary[key];
			}
			records.push_back(row);
		}
	}
	return records;
}

String DataDeserializeFromDialog::get_empty_resource_class(const Object *p_owner, const StringName &p_property) {
	if (!p_owner) {
		return String();
	}
	List<PropertyInfo> properties;
	p_owner->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		if (info.name != p_property) {
			continue;
		}
		const String name = info.hint_string;
		if (info.type != Variant::OBJECT || info.hint != PROPERTY_HINT_RESOURCE_TYPE || name == "Resource" || Object::cast_to<Object>(p_owner->get(p_property))) {
			return String();
		}
		const bool is_script = ScriptServer::is_global_class(name);
		if (is_script ? ScriptServer::is_global_class_abstract(name) : !ClassDB::class_exists(name) || !ClassDB::can_instantiate(name)) {
			return String();
		}
		return ClassDB::is_parent_class(is_script ? ScriptServer::get_global_class_native_base(name) : StringName(name), "Resource") ? name : String();
	}
	return String();
}

Object *DataDeserializeFromDialog::_get_holder() const {
	return created.is_valid() ? created.ptr() : request.get_holder();
}

String DataDeserializeFromDialog::_get_member() const {
	return created.is_valid() ? String(request.property).capitalize() : request.get_member();
}

// RON: the name of a group of fields, beside them in the plain values. The mapper never gets it: it is no variable.
static constexpr const char *GROUP_NAME_KEY = "$struct";

static String _unknown_name(const String &p_warning) {
	if (!p_warning.contains(" unknown in ")) {
		return String();
	}
	return p_warning.get_slicec('"', 1);
}

Variant DataDeserializeFromDialog::apply_mode(const Variant &p_current, const Variant &p_read, bool p_append) {
	if (p_current.get_type() == Variant::ARRAY) {
		Array merged = Array(p_read);
		if (p_append) {
			merged = Array(p_current).duplicate();
			merged.append_array(Array(p_read));
		}
		return merged;
	}
	Dictionary merged = Dictionary(p_read);
	if (p_append) {
		merged = Dictionary(p_current).duplicate();
		merged.merge(Dictionary(p_read), true);
	}
	return merged;
}

String DataDeserializeFromDialog::find_variable(const Variant &p_record, const String &p_column) {
	const Object *object = p_record.get_validated_object();
	if (!object) {
		return p_column;
	}
	String path;
	for (const String &part : DataMapper::split_column(p_column)) {
		LocalVector<PropertyInfo> properties;
		DataMapper::get_mapped_properties(object, properties);
		const String snake = part.to_snake_case();
		StringName found;
		for (const PropertyInfo &info : properties) {
			if (String(info.name).to_snake_case() == snake) {
				found = info.name;
				break;
			}
		}
		if (found == StringName()) {
			return String();
		}
		path += (path.is_empty() ? String() : String(".")) + found;
		object = object->get(found).get_validated_object();
		if (!object) {
			break; // A simple value, a part of one (`position.x`), or an object that is null here.
		}
	}
	return path;
}

String DataDeserializeFromDialog::get_column_note(const DataSerializeBackend::FileColumn &p_column, const String &p_variable, bool p_has_defaults) {
	if (p_variable.is_empty()) {
		return TTR("skipped, no such variable");
	}
	if (p_column.missing == 0) {
		return String();
	}
	return vformat(p_has_defaults ? TTR("%d missing, keeps the default") : TTR("%d missing"), p_column.missing);
}

const Vector<DataSerializeBackend::FileColumn> &DataDeserializeFromDialog::_get_file_columns() {
	if (!has_file_columns) {
		file_columns = DataSerializeBackend::get_file_columns(format, file_edit->get_text().strip_edges());
		has_file_columns = true;
	}
	return file_columns;
}

// Parquet names its columns: which column fits which variable, in place of the first records (`serialize-as-parquet.png`).
void DataDeserializeFromDialog::_show_columns(const Variant &p_record, const String &p_key_column) {
	preview_tree->clear();
	preview_tree->set_columns(3);
	preview_tree->set_column_title(0, TTR("Column"));
	preview_tree->set_column_title(1, TTR("Variable"));
	preview_tree->set_column_title(2, String());
	for (int i = 0; i < 3; i++) {
		preview_tree->set_column_custom_minimum_width(i, 0);
		preview_tree->set_column_expand(i, true);
	}
	const Color dim = DataTransferStyle::color(preview_tree, SNAME("text_dim"));
	TreeItem *root = preview_tree->create_item();
	for (const DataSerializeBackend::FileColumn &column : _get_file_columns()) {
		const String variable = find_variable(p_record, column.name);
		const bool is_key = variable.is_empty() && column.name == p_key_column;
		const String note = is_key ? TTR("the key of the entry") : get_column_note(column, variable, p_record.get_type() == Variant::OBJECT);
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, column.name);
		item->set_text(1, variable.is_empty() ? note : variable);
		if (variable.is_empty()) {
			item->set_custom_color(0, dim);
			item->set_custom_color(1, dim);
		} else {
			item->set_text(2, note);
			item->set_custom_color(2, dim);
		}
	}
}

// The warnings of a read that the columns do not show already: a variable without a column, a value that lost something.
void DataDeserializeFromDialog::_add_warnings(const PackedStringArray &p_warnings) {
	HashSet<String> shown;
	if (format.typed_bytes) {
		for (const DataSerializeBackend::FileColumn &column : _get_file_columns()) {
			for (const String &part : DataMapper::split_column(column.name)) {
				shown.insert(part.to_snake_case());
			}
		}
	}
	for (const String &warning : p_warnings) {
		const bool is_column = warning.contains("\" unknown in ") || warning.contains("\" missing in ");
		if (!is_column || !shown.has(warning.get_slicec('"', 1))) {
			_add_note(0, String(), warning, false);
		}
	}
}

PackedStringArray DataDeserializeFromDialog::get_list_names(const Variant &p_plain) {
	PackedStringArray names;
	if (p_plain.get_type() != Variant::DICTIONARY) {
		return names;
	}
	const Dictionary document = p_plain;
	for (const Variant &key : document.get_key_list()) {
		if (document[key].get_type() == Variant::ARRAY) {
			names.push_back(key);
		}
	}
	return names;
}

int DataDeserializeFromDialog::get_list_index(const PackedStringArray &p_names, const String &p_chosen) {
	return MAX((int)p_names.find(p_chosen), 0);
}

static bool _is_key_char(char32_t p_char) {
	return is_unicode_identifier_continue(p_char) || p_char == '-';
}

int DataDeserializeFromDialog::find_key_line(const String &p_text, const String &p_key, int p_occurrence, int p_from_line) {
	if (p_key.is_empty() || p_occurrence < 0) {
		return 0;
	}
	const Vector<String> lines = p_text.split("\n");
	int seen = 0;
	for (int line = MAX(p_from_line, 1) - 1; line < lines.size(); line++) {
		const String &text = lines[line];
		for (int at = text.find(p_key); at >= 0; at = text.find(p_key, at + 1)) {
			const char32_t before = at > 0 ? text[at - 1] : ' ';
			if (_is_key_char(before)) {
				continue;
			}
			int after = at + p_key.length();
			if (after < text.length() && _is_key_char(text[after])) {
				continue;
			}
			bool is_key = false;
			if (before == '<') {
				is_key = after < text.length() && (text[after] == '>' || text[after] == ' ' || text[after] == '/');
			} else {
				if (after < text.length() && (text[after] == '"' || text[after] == '\'')) {
					after++;
				}
				while (after < text.length() && (text[after] == ' ' || text[after] == '\t')) {
					after++;
				}
				is_key = after < text.length() && (text[after] == ':' || text[after] == '=');
			}
			if (is_key && seen++ == p_occurrence) {
				return line + 1;
			}
		}
	}
	return 0;
}

int DataDeserializeFromDialog::get_bad_line(bool p_flat, const String &p_text, const Array &p_records, int p_record, const String &p_variable, const String &p_list) {
	if (p_flat) {
		return p_record + 2;
	}
	if (p_record < 0 || p_record >= p_records.size()) {
		return 0;
	}
	// The key as the file writes it, and how many records before this one have it.
	const auto key_of = [&](int p_index) {
		if (p_records[p_index].get_type() != Variant::DICTIONARY) {
			return String();
		}
		for (const Variant &key : Dictionary(p_records[p_index]).get_key_list()) {
			if (String(key) == p_variable || String(key).to_snake_case() == p_variable) {
				return String(key);
			}
		}
		return String();
	};
	const String key = key_of(p_record);
	if (key.is_empty()) {
		return 0;
	}
	int before = 0;
	for (int i = 0; i < p_record; i++) {
		before += key_of(i) == key ? 1 : 0;
	}
	const int from_line = p_list.is_empty() ? 1 : MAX(find_key_line(p_text, p_list, 0), 1);
	return find_key_line(p_text, key, before, from_line);
}

Dictionary DataDeserializeFromDialog::make_format_memory(const Dictionary &p_memory, const String &p_dir) {
	Dictionary memory = p_memory.duplicate();
	memory["last_dir"] = p_dir;
	return memory;
}

Dictionary DataDeserializeFromDialog::make_file_memory(const Dictionary &p_memory, const String &p_list_name) {
	Dictionary memory = p_memory.duplicate();
	memory["list_name"] = p_list_name;
	return memory;
}

Vector<NodeRecords::Change> DataDeserializeFromDialog::get_resource_changes(Object *p_holder, Object *p_loaded) {
	Vector<NodeRecords::Change> changes;
	ERR_FAIL_NULL_V(p_holder, changes);
	LocalVector<PropertyInfo> properties;
	DataMapper::get_mapped_properties(p_holder, properties);
	for (const PropertyInfo &info : properties) {
		const Variant now = p_holder->get(info.name);
		const Variant in_file = p_loaded ? p_loaded->get(info.name) : Variant();
		if (now != in_file) {
			NodeRecords::Change change;
			change.object = p_holder->get_instance_id();
			change.property = info.name;
			change.old_value = now;
			change.new_value = in_file;
			changes.push_back(change);
		}
	}
	return changes;
}

Vector<NodeRecords::Change> DataDeserializeFromDialog::get_metadata_changes(Object *p_holder, const Object *p_loaded, const Object *p_new) {
	Vector<NodeRecords::Change> changes;
	ERR_FAIL_NULL_V(p_holder, changes);
	if (!p_loaded) {
		return changes;
	}
	List<StringName> names;
	p_loaded->get_meta_list(&names);
	for (const StringName &name : names) {
		const Variant now = p_holder->has_meta(name) ? p_holder->get_meta(name) : Variant(); // Null on undo removes it.
		const Variant in_file = p_loaded->get_meta(name);
		if (p_new && p_new->has_meta(name) && p_new->get_meta(name) == in_file) {
			continue; // A script set it in `_init()`.
		}
		if (now != in_file) {
			NodeRecords::Change change;
			change.object = p_holder->get_instance_id();
			change.property = "metadata/" + String(name);
			change.old_value = now;
			change.new_value = in_file;
			changes.push_back(change);
		}
	}
	return changes;
}

void DataDeserializeFromDialog::_pick_list(const Ref<Resource> &p_options) {
	list_label->get_parent_control()->hide(); // The whole row, so it leaves no gap.
	list_choice->clear();
	if (!format.has_name || p_options.is_null() || !DataSerializeBackend::has_property(p_options.ptr(), "name") || !String(p_options->get("name")).is_empty()) {
		return;
	}
	const Ref<DataResult> plain = DataSerializeBackend::read_plain(format, file_edit->get_text().strip_edges(), p_options);
	if (plain.is_null() || !plain->is_ok() || plain->get_value().get_type() != Variant::DICTIONARY) {
		return;
	}
	const PackedStringArray names = get_list_names(plain->get_value());
	if (names.is_empty()) {
		return;
	}
	_show_list_choice(names);
	p_options->set("name", chosen_list);
}

void DataDeserializeFromDialog::_show_list_choice(const PackedStringArray &p_names) {
	list_choice->clear();
	list_label->get_parent_control()->set_visible(p_names.size() > 1);
	if (p_names.is_empty()) {
		return;
	}
	for (const String &name : p_names) {
		list_choice->add_item(name);
	}
	const int selected = get_list_index(p_names, chosen_list);
	list_choice->select(selected);
	chosen_list = p_names[selected];
}

bool DataDeserializeFromDialog::has_no_known_variable(const Variant &p_plain, const PackedStringArray &p_warnings) {
	HashSet<String> unknown;
	for (const String &warning : p_warnings) {
		unknown.insert(_unknown_name(warning));
	}
	const Array records = p_plain.get_type() == Variant::ARRAY ? Array(p_plain) : Array({ p_plain });
	bool has_keys = false;
	for (const Variant &record : records) {
		if (record.get_type() != Variant::DICTIONARY) {
			return false;
		}
		for (const Variant &key : Dictionary(record).get_key_list()) {
			if (unknown.has(String(key).to_snake_case())) { // The mapper names them so.
				has_keys = true;
			} else if (String(key) != GROUP_NAME_KEY) {
				return false;
			}
		}
	}
	return has_keys;
}

Ref<DataResult> DataDeserializeFromDialog::read_resource(const DataSerializeBackend::Format &p_format, const String &p_path, const Variant &p_type, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, const String &p_chosen, PackedStringArray &r_names) {
	r_names.clear();
	const Ref<DataResult> result = DataSerializeBackend::read_file(p_format, p_path, p_type, p_options, p_binary_layout);
	if (!p_format.has_name || result.is_null() || !result->is_ok() || p_options.is_null() || !String(p_options->get("name")).is_empty()) {
		return result;
	}
	const Ref<DataResult> plain = DataSerializeBackend::read_plain(p_format, p_path, p_options);
	if (plain.is_null() || !plain->is_ok() || plain->get_value().get_type() != Variant::DICTIONARY || !has_no_known_variable(plain->get_value(), result->get_warnings())) {
		return result;
	}
	// Serialize As writes a resource under its name (TOML: `[Resource]`): the variables are one level below.
	const Dictionary document = plain->get_value();
	for (const Variant &key : document.get_key_list()) {
		const Variant &entry = document[key];
		// INI writes a named record as the first of a list: `[Resource/0]`.
		const bool first_of_list = p_format.name == "INI" && entry.get_type() == Variant::ARRAY && Array(entry).size() == 1 && Array(entry)[0].get_type() == Variant::DICTIONARY;
		if (entry.get_type() == Variant::DICTIONARY || first_of_list) {
			r_names.push_back(key);
		}
	}
	if (r_names.is_empty()) {
		return result;
	}
	String name = r_names[get_list_index(r_names, p_chosen)];
	if (p_format.name == "INI") {
		name = name.replace("%", "%25").replace("/", "%2F"); // The name is a section path there.
	}
	p_options->set("name", name);
	const Ref<DataResult> named = DataSerializeBackend::read_plain(p_format, p_path, p_options);
	if (named.is_valid() && named->is_ok() && named->get_value().get_type() == Variant::ARRAY && Array(named->get_value()).size() == 1) {
		return DataMapper::get_singleton()->try_from_values(Array(named->get_value())[0], p_type, p_options->get("mapping"));
	}
	return DataSerializeBackend::read_file(p_format, p_path, p_type, p_options, p_binary_layout);
}

// The line of a row of a TOON table at the top of the file, 1-based; 0 when the records are no such table.
static int _get_toon_row_line(const String &p_text, const String &p_list, int p_record) {
	const Vector<String> lines = p_text.split("\n");
	int row = -1; // -1: the header is not found yet.
	for (int i = 0; i < lines.size(); i++) {
		const String line = lines[i].strip_edges();
		if (row < 0) {
			if (lines[i].begins_with(p_list.is_empty() ? line : p_list + "[") && line.contains("]{") && line.ends_with("}:")) {
				row = 0;
			}
		} else if (!line.is_empty() && !line.begins_with("#")) {
			if (!lines[i].begins_with(" ")) {
				break;
			}
			if (row == p_record) {
				return i + 1;
			}
			row++;
		}
	}
	return 0;
}

void DataDeserializeFromDialog::_list_selected(int p_index) {
	chosen_list = list_choice->get_item_text(p_index);
	_load();
}

void DataDeserializeFromDialog::collect_bad(const Array &p_records, const Variant &p_type, const Ref<Resource> &p_options, Vector<BadValue> &r_bad, HashSet<String> &r_unknown, const Ref<EditorDataFormat> &p_editor_format) {
	Ref<DataMapperOptions> mapping;
	if (p_options.is_valid() && DataSerializeBackend::has_property(p_options.ptr(), "mapping")) {
		mapping = p_options->get("mapping");
	}
	const int limit = MIN(p_records.size(), 5000);
	for (int i = 0; i < limit; i++) {
		if (p_records[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary record = Dictionary(p_records[i]).duplicate();
		// Take out each value that fails and try again: one record can hold several.
		for (int attempt = 0; attempt < 8; attempt++) {
			Array one;
			one.push_back(record);
			Ref<DataResult> result = p_editor_format.is_valid() ? p_editor_format->read_values(one, p_type, p_options) : Ref<DataResult>();
			if (result.is_null()) {
				result = DataMapper::get_singleton()->try_from_values(one, p_type, mapping);
			}
			if (result.is_null()) {
				break;
			}
			for (const String &warning : result->get_warnings()) {
				const String name = _unknown_name(warning);
				if (!name.is_empty()) {
					r_unknown.insert(name);
				}
			}
			if (result->is_ok()) {
				break;
			}
			String variable = result->get_error_variable();
			if (variable.begins_with("[")) {
				variable = variable.substr(variable.find_char(']') + 1);
			}
			if (variable.begins_with(".")) {
				variable = variable.substr(1);
			}
			const int cut = variable.find_char('.');
			variable = cut >= 0 ? variable.left(cut) : variable;
			const int bracket = variable.find_char('[');
			variable = bracket >= 0 ? variable.left(bracket) : variable;
			BadValue bad;
			bad.record = i;
			bad.variable = variable;
			bad.message = result->get_error_message();
			r_bad.push_back(bad);
			Variant key_found;
			bool has_key = false;
			for (const Variant &key : record.get_key_list()) {
				if (String(key) == variable || String(key).to_snake_case() == variable) {
					key_found = key;
					has_key = true;
					break;
				}
			}
			if (!has_key) {
				break;
			}
			record.erase(key_found);
		}
	}
}

void DataDeserializeFromDialog::_load_collection(const Ref<Resource> &p_options) {
	const String path = file_edit->get_text().strip_edges();
	const Variant current = request.get_value();
	const bool append = append_radio->is_pressed();
	_pick_list(p_options);
	const Ref<DataResult> result = DataSerializeBackend::read_file(format, path, current, p_options, _get_binary_layout(path));
	if (result.is_null()) {
		_set_blocked(vformat(TTR("%s cannot read this value."), format.name));
		return;
	}
	const Ref<DataResult> plain_result = DataSerializeBackend::read_plain(format, path, p_options);
	Array records;
	if (plain_result.is_valid() && plain_result->is_ok()) {
		records = _plain_rows(plain_result->get_value());
	}
	const String record_class = DataSerializeBackend::get_record_class(current);

	Vector<BadValue> bad;
	HashSet<String> unknown;
	HashSet<String> bad_cells;
	if (!result->is_ok()) {
		const String text = format.binary ? String() : FileAccess::get_file_as_string(path);
		const String list_name = p_options.is_valid() && DataSerializeBackend::has_property(p_options.ptr(), "name") ? String(p_options->get("name")) : String();
		if (current.get_type() == Variant::ARRAY) {
			collect_bad(records, current, p_options, bad, unknown, _get_editor_format());
		}
		if (bad.is_empty()) {
			_show_failure(result->get_error_message(), result->get_error_line(), result->get_error_variable());
			return;
		}
		for (int i = 0; i < bad.size(); i++) {
			int line = format.name == "TOON" ? _get_toon_row_line(text, list_name, bad[i].record) : 0;
			if (line == 0) {
				line = get_bad_line(format.flat, text, records, bad[i].record, bad[i].variable, list_name);
			}
			if (line == 0 && i == 0 && format.name == "TOON") {
				line = result->get_error_line(); // A row of a table has no keys to find; the result names the first wrong record.
			}
			_add_note(line, bad[i].variable, bad[i].message + (bad[i].message.ends_with(".") ? String() : String(".")) + TTR(" The file is not read."), true);
			bad_cells.insert(itos(bad[i].record) + "\n" + bad[i].variable);
		}
	} else {
		PackedStringArray others;
		for (const String &warning : result->get_warnings()) {
			const String name = _unknown_name(warning);
			if (name.is_empty()) {
				others.push_back(warning);
			} else {
				unknown.insert(name);
			}
		}
		_add_warnings(others);
	}
	if (format.typed_bytes) {
		unknown.clear(); // The table of the columns says it.
	}
	for (const String &name : unknown) {
		_add_note(format.flat ? 1 : 0, name, record_class.is_empty() ? TTR("Not a variable. Ignored.") : vformat(TTR("Not a variable of %s. Ignored."), record_class), false);
	}

	// The preview shows what the class gets.
	for (int i = 0; i < records.size() && !record_class.is_empty() && !unknown.has(GROUP_NAME_KEY); i++) {
		if (records[i].get_type() == Variant::DICTIONARY && Dictionary(records[i]).has(GROUP_NAME_KEY)) {
			Dictionary record = Dictionary(records[i]).duplicate();
			record.erase(GROUP_NAME_KEY);
			records[i] = record;
		}
	}

	const Variant loaded = result->is_ok() ? result->get_value() : Variant();
	int count_now = 0;
	int count_file = records.size();
	if (current.get_type() == Variant::ARRAY) {
		count_now = Array(current).size();
	} else {
		count_now = Dictionary(current).size();
	}
	if (result->is_ok()) {
		count_file = current.get_type() == Variant::ARRAY ? Array(loaded).size() : Dictionary(loaded).size();
		pending.new_value = apply_mode(current, loaded, append);
		if (records.is_empty()) {
			records = _plain_rows(DataMapper::get_singleton()->to_values(loaded, Ref<DataMapperOptions>()));
		}
	}
	replace_radio->set_text(vformat(TTR("Replace the %d entries"), count_now));

	if (format.typed_bytes) {
		const Array values = loaded.get_type() == Variant::DICTIONARY ? Dictionary(loaded).values() : (loaded.get_type() == Variant::ARRAY ? Array(loaded) : Array());
		String key_column;
		if (current.get_type() == Variant::DICTIONARY) {
			key_column = p_options.is_valid() ? String(p_options->get("key")) : String();
			key_column = key_column.is_empty() ? String("key") : key_column; // ParquetSerializer::KEY_COLUMN.
		}
		_show_columns(values.is_empty() ? Variant() : values[0], key_column);
	} else {
		_show_records(records, count_file, unknown, bad_cells);
	}
	if (!result->is_ok()) {
		_set_blocked(vformat(TTRN("%d value does not fit. Fix the file first.", "%d values do not fit. Fix the file first.", bad.size()), bad.size()));
		return;
	}
	if (!record_class.is_empty() && plain_result.is_valid() && has_no_known_variable(plain_result->get_value(), result->get_warnings())) {
		_set_blocked(vformat(TTR("The file has no variable of %s."), record_class));
		return;
	}
	pending.valid = true;
	footer_label->set_theme_type_variation(DataTransferStyle::label_dim());
	footer_label->set_text(append ? vformat(TTR("Appends %d records to the %d entries of %s."), count_file, count_now, _get_member()) : vformat(TTR("Replaces the %d entries of %s with %d records of the file."), count_now, _get_member(), count_file));
	get_ok_button()->set_disabled(false);
}

void DataDeserializeFromDialog::_show_records(const Array &p_records, int p_count, const HashSet<String> &p_unknown, const HashSet<String> &p_bad_cells) {
	// The preview: the first records as the class will get them.
	PackedStringArray columns;
	const int shown = MIN(p_records.size(), 4);
	for (int i = 0; i < shown; i++) {
		if (p_records[i].get_type() == Variant::DICTIONARY) {
			for (const Variant &key : Dictionary(p_records[i]).get_key_list()) {
				if (!columns.has(String(key)) && columns.size() < 8) {
					columns.push_back(key);
				}
			}
		} else if (!columns.has("value")) {
			columns.push_back("value");
		}
	}
	preview_tree->clear();
	preview_tree->set_columns(columns.size() + 1);
	preview_tree->set_column_title(0, String());
	preview_tree->set_column_expand(0, false);
	preview_tree->set_column_custom_minimum_width(0, 36 * EDSCALE);
	for (int c = 0; c < columns.size(); c++) {
		preview_tree->set_column_title(c + 1, columns[c]);
	}
	TreeItem *root = preview_tree->create_item();
	for (int i = 0; i < shown; i++) {
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, itos(i + 1));
		item->set_custom_color(0, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
		for (int c = 0; c < columns.size(); c++) {
			Variant cell;
			if (p_records[i].get_type() == Variant::DICTIONARY) {
				cell = Dictionary(p_records[i]).get(columns[c], Variant());
			} else {
				cell = p_records[i];
			}
			const String cell_string = cell.get_type() == Variant::STRING ? String(cell) : String();
			const bool has_cell = p_records[i].get_type() != Variant::DICTIONARY || Dictionary(p_records[i]).has(columns[c]);
			item->set_text(c + 1, has_cell ? _get_cell_text(cell) : String());
			if (p_bad_cells.has(itos(i) + "\n" + columns[c])) {
				item->set_custom_color(c + 1, DataTransferStyle::color(item->get_tree(), SNAME("bad_text")));
				item->set_custom_bg_color(c + 1, DataTransferStyle::color(item->get_tree(), SNAME("bad_background")));
			} else if (p_unknown.has(columns[c]) || cell.get_type() == Variant::NIL) {
				item->set_custom_color(c + 1, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
			} else if (cell.get_type() == Variant::INT || cell.get_type() == Variant::FLOAT || (!cell_string.is_empty() && cell_string.is_valid_float())) {
				item->set_custom_color(c + 1, DataTransferStyle::color(item->get_tree(), SNAME("number")));
				item->set_text_alignment(c + 1, HORIZONTAL_ALIGNMENT_RIGHT);
			}
		}
	}
	preview_label->set_text(vformat(TTR("Preview: the first %d of %d records"), shown, p_count));
}

void DataDeserializeFromDialog::_load_resource(const Ref<Resource> &p_options) {
	const String path = file_edit->get_text().strip_edges();
	Object *holder = _get_holder();
	ERR_FAIL_NULL(holder);
	Variant type;
	const Ref<Script> script = holder->get_script();
	if (script.is_valid()) {
		type = script;
	} else {
		type = holder->get_class();
	}
	PackedStringArray names;
	const Ref<DataResult> result = read_resource(format, path, type, p_options, _get_binary_layout(path), chosen_list, names);
	_show_list_choice(names);
	if (result.is_null()) {
		_set_blocked(vformat(TTR("%s cannot read this value."), format.name));
		return;
	}
	if (!result->is_ok()) {
		_show_failure(result->get_error_message(), result->get_error_line(), result->get_error_variable());
		return;
	}
	_add_warnings(result->get_warnings());
	Object *loaded = result->get_value();
	LocalVector<PropertyInfo> properties;
	DataMapper::get_mapped_properties(holder, properties);
	pending.changes = get_resource_changes(holder, loaded);
	List<StringName> meta_names;
	if (loaded) {
		loaded->get_meta_list(&meta_names);
	}
	if (!meta_names.is_empty()) {
		const Ref<DataResult> made = DataMapper::get_singleton()->try_make_object(type);
		pending.metadata_changes = get_metadata_changes(holder, loaded, made->get_value().get_validated_object());
	}
	if (format.typed_bytes) {
		_show_columns(loaded);
	} else {
		_show_changes(holder, loaded, properties);
	}
	const Ref<DataResult> plain = DataSerializeBackend::read_plain(format, path, p_options);
	if (plain.is_valid() && has_no_known_variable(plain->get_value(), result->get_warnings())) {
		_set_blocked(vformat(TTR("The file has no variable of %s."), DataSerializeBackend::get_record_class(holder)));
		return;
	}
	pending.valid = true;
	footer_label->set_theme_type_variation(DataTransferStyle::label_dim());
	footer_label->set_text(vformat(TTR("Replaces %d variables of %s with the values of the file."), pending.changes.size(), _get_member().is_empty() ? request.get_origin() : _get_member()));
	if (created.is_valid()) {
		footer_label->set_text(vformat(TTR("Creates a new %s in %s with the values of the file."), DataSerializeBackend::get_record_class(created), _get_member()));
	}
	get_ok_button()->set_disabled(created.is_null() && pending.changes.is_empty() && pending.metadata_changes.is_empty());
}

void DataDeserializeFromDialog::_show_changes(const Object *p_holder, const Object *p_loaded, const LocalVector<PropertyInfo> &p_properties) {
	preview_tree->clear();
	preview_tree->set_columns(3);
	preview_tree->set_column_title(0, TTR("Variable"));
	preview_tree->set_column_title(1, TTR("Now"));
	preview_tree->set_column_title(2, TTR("In the file"));
	TreeItem *root = preview_tree->create_item();
	for (const PropertyInfo &info : p_properties) {
		const Variant now = p_holder->get(info.name);
		const Variant in_file = p_loaded ? p_loaded->get(info.name) : Variant();
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, info.name);
		item->set_text(1, created.is_valid() || now.get_type() == Variant::NIL ? String() : _get_cell_text(now)); // There is no value yet.
		item->set_text(2, in_file.get_type() == Variant::NIL ? String() : _get_cell_text(in_file));
		if (now != in_file) {
			item->set_custom_color(2, DataTransferStyle::color(item->get_tree(), SNAME("number")));
		}
	}
	preview_label->set_text(vformat(TTR("Preview: %d variables change"), pending.changes.size()));
}

void DataDeserializeFromDialog::_load_nodes(const Ref<Resource> &p_options) {
	const String path = file_edit->get_text().strip_edges();
	Node *root_node = Object::cast_to<Node>(request.get_holder());
	ERR_FAIL_NULL(root_node);
	const Ref<DataResult> result = DataSerializeBackend::read_plain(format, path, p_options);
	if (result.is_null()) {
		_set_blocked(vformat(TTR("%s cannot read this value."), format.name));
		return;
	}
	if (!result->is_ok()) {
		_show_failure(result->get_error_message(), result->get_error_line(), result->get_error_variable());
		return;
	}
	const Array records = result->get_value();
	Ref<DataMapperOptions> mapping;
	if (p_options.is_valid() && DataSerializeBackend::has_property(p_options.ptr(), "mapping")) {
		mapping = p_options->get("mapping");
	}
	DataResult plan_result;
	pending.changes = NodeRecords::plan_apply(root_node, records, NodeRecords::make_settings(mapping, Ref<PropertySelection>()), &plan_result);

	// Rows by node_path: the node must exist and have the type of the file.
	int found = 0;
	int missing = 0;
	bool blocked = false;
	preview_tree->clear();
	PackedStringArray columns;
	columns.push_back("node_path");
	columns.push_back("type");
	for (const NodeRecords::Change &change : pending.changes) {
		if (!columns.has(String(change.property)) && columns.size() < 7) {
			columns.push_back(change.property);
		}
	}
	preview_tree->set_columns(columns.size() + 1);
	preview_tree->set_column_title(0, String());
	preview_tree->set_column_expand(0, false);
	preview_tree->set_column_custom_minimum_width(0, 36 * EDSCALE);
	for (int c = 0; c < columns.size(); c++) {
		preview_tree->set_column_title(c + 1, columns[c]);
	}
	TreeItem *tree_root = preview_tree->create_item();
	for (int i = 0; i < records.size(); i++) {
		const Dictionary record = records[i];
		const String node_path = record.get("node_path", "");
		const String file_type = record.get("type", "");
		Node *node = node_path.is_empty() || node_path == "." ? root_node : root_node->get_node_or_null(NodePath(node_path));
		TreeItem *item = preview_tree->create_item(tree_root);
		item->set_text(0, itos(i + 1));
		item->set_custom_color(0, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
		item->set_text(1, node_path);
		item->set_text(2, file_type);
		if (!node) {
			missing++;
			for (int c = 1; c <= columns.size(); c++) {
				item->set_custom_color(c, DataTransferStyle::color(item->get_tree(), SNAME("text_dim")));
			}
			_add_note(i + 2, node_path, TTR("No such node. The row is skipped; no node is created."), false);
			continue;
		}
		if (!file_type.is_empty() && node->get_class() != file_type && !ClassDB::is_parent_class(node->get_class(), file_type)) {
			blocked = true;
			item->set_custom_color(2, DataTransferStyle::color(item->get_tree(), SNAME("bad_text")));
			_add_note(i + 2, node_path, vformat(TTR("The node is a %s, the file says %s. The file is not read."), node->get_class(), file_type), true);
			continue;
		}
		found++;
		for (const NodeRecords::Change &change : pending.changes) {
			if (change.object != node->get_instance_id()) {
				continue;
			}
			const int column = columns.find(String(change.property));
			if (column < 0) {
				continue;
			}
			item->set_text(column + 1, _cell_text(change.old_value) + U" → " + _cell_text(change.new_value));
			item->set_custom_color(column + 1, DataTransferStyle::color(item->get_tree(), SNAME("number")));
		}
	}
	preview_label->set_text(vformat(TTR("Preview: %d rows, %d find their node"), records.size(), found));
	for (const String &warning : result->get_warnings()) {
		_add_note(0, String(), warning, false);
	}
	if (blocked) {
		_set_blocked(vformat(TTR("%d row does not fit. Fix the file first."), 1));
		return;
	}
	pending.valid = true;
	footer_label->set_theme_type_variation(DataTransferStyle::label_dim());
	footer_label->set_text(vformat(TTR("Changes %d values on %d nodes; %d rows have no node and are skipped."), pending.changes.size(), found, missing));
	// Grayed when it cannot change anything (`node-deserialize-preview.png`).
	get_ok_button()->set_disabled(pending.changes.is_empty());
}

void DataDeserializeFromDialog::_load() {
	pending = Pending();
	file_columns.clear();
	has_file_columns = false;
	notes_tree->clear();
	notes_tree->set_columns(3);
	notes_tree->create_item();
	preview_tree->clear();
	get_ok_button()->set_disabled(true);
	const String path = file_edit->get_text().strip_edges();
	has_format = false;
	for (const DataSerializeBackend::Format &candidate : DataSerializeBackend::get_formats()) {
		if (DataSerializeBackend::is_ending_of(candidate, path.get_extension())) {
			format = candidate;
			has_format = true;
			break;
		}
	}
	const bool node = request.target_kind == DataTransferRequest::TARGET_NODE_TREE;
	const bool collection = request.target_kind == DataTransferRequest::TARGET_COLLECTION;
	mode_label->set_visible(collection);
	replace_radio->set_visible(collection);
	append_radio->set_visible(collection);
	const bool typed_bytes = has_format && format.typed_bytes;
	into_edit->get_parent_control()->set_visible(typed_bytes);
	preview_label->set_visible(!typed_bytes || node);
	set_ok_button_text(typed_bytes ? TTR("Load") : TTR("Deserialize"));
	if (!has_format || !FileAccess::exists(path)) {
		preview_label->set_text(String());
		_set_blocked(path.is_empty() ? TTR("Pick a file.") : (has_format ? vformat(TTR("\"%s\" does not exist."), path) : vformat(TTR("No format reads \".%s\"."), path.get_extension())));
		return;
	}
	set_title(vformat(TTR(U"Deserialize From · %s → %s"), path.get_file(), _get_member().is_empty() ? request.get_origin() : _get_member()));
	if (format.typed_bytes) {
		set_title(vformat(TTR(U"Deserialize From · %s"), format.name));
		into_edit->set_text(collection ? DataSerializeBackend::describe_source(request.get_origin(), _get_member(), request.get_value(), false) : (node ? vformat(U"%s · %s", request.get_origin(), _get_member()) : DataSerializeBackend::describe_source(request.get_origin(), _get_member(), _get_holder(), false)));
	}

	// Read as text, such bytes would become replacement characters and end up in the values.
	if (format.has_text() && EditorDataDocument::is_not_utf8(path)) {
		preview_label->set_text(String());
		_set_blocked(vformat(TTR("\"%s\" is not valid UTF-8."), path) + " " + TTR("Convert the file to UTF-8 first."));
		notes_tree->set_visible(false);
		return;
	}

	Ref<Resource> options = DataSerializeBackend::create_options(format);
	const Dictionary file_memory = DataTransferMemory::load_file(path, format.name);
	if (!file_memory.is_empty() && !bool(file_memory.get("use_project_defaults", true))) {
		DataTransferMemory::options_from_dict(options, file_memory.get("options", Dictionary()));
	}
	if (DataSerializeBackend::has_no_records(format, path, options)) {
		preview_label->set_text(String());
		_set_blocked(TTR("The file is empty.")); // Nothing to load (#868): the Deserialize button stays disabled.
		notes_tree->set_visible(false);
		return;
	}
	if (node) {
		_load_nodes(options);
	} else if (collection) {
		_load_collection(options);
	} else {
		_load_resource(options);
	}
	DataTransferStyle::align_titles_left(preview_tree);
	notes_tree->set_visible(notes_tree->get_root()->get_child_count() > 0);
}

void DataDeserializeFromDialog::_file_selected(const String &p_path) {
	file_edit->set_text(p_path);
	chosen_list = String();
	_load();
	if (!is_visible()) {
		DataTransferStyle::popup_in_editor(this, Size2(780, 0) * EDSCALE);
	}
}

void DataDeserializeFromDialog::_file_text_submitted(const String &) {
	_load();
}

void DataDeserializeFromDialog::_mode_toggled(bool p_on, int p_which) {
	if (updating) {
		return;
	}
	if (!p_on) {
		// The two radios share a ButtonGroup: load once, on the one turned on.
		return;
	}
	_load();
}

void DataDeserializeFromDialog::_popup_file_dialog() {
	// The child of a hidden dialog has no owner window and is never drawn: open it on the window that is on the screen.
	Node *opener = is_visible() ? this : get_parent();
	ERR_FAIL_NULL(opener);
	if (file_dialog->get_parent() != opener) {
		file_dialog->reparent(opener, false);
	}
	file_dialog->popup_file_dialog();
}

void DataDeserializeFromDialog::_browse() {
	_popup_file_dialog();
}

void DataDeserializeFromDialog::_confirmed() {
	ERR_FAIL_COND(!pending.valid);
	Object *holder = request.get_holder();
	ERR_FAIL_NULL(holder);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Deserialize From"), UndoRedo::MERGE_DISABLE, holder);
	if (request.target_kind == DataTransferRequest::TARGET_COLLECTION) {
		undo_redo->add_do_property(holder, request.property, pending.new_value);
		undo_redo->add_undo_property(holder, request.property, holder->get(request.property));
	} else if (created.is_valid()) {
		for (const NodeRecords::Change &change : pending.changes) {
			created->set(change.property, change.new_value);
		}
		for (const NodeRecords::Change &change : pending.metadata_changes) {
			created->set(change.property, change.new_value);
		}
		undo_redo->add_do_property(holder, request.property, created);
		undo_redo->add_undo_property(holder, request.property, Variant());
	} else {
		NodeRecordsDialog::add_apply_changes(pending.changes, undo_redo);
		NodeRecordsDialog::add_apply_changes(pending.metadata_changes, undo_redo);
	}
	undo_redo->commit_action();
	created.unref();

	const String path = file_edit->get_text().strip_edges();
	DataTransferMemory::store_format(format.name, make_format_memory(DataTransferMemory::load_format(format.name), path.get_base_dir()));
	DataTransferMemory::store_file(path, format.name, make_file_memory(DataTransferMemory::load_file(path, format.name), chosen_list));
}

void DataDeserializeFromDialog::popup_for(const DataTransferRequest &p_request) {
	request = p_request;
	created.unref();
	if (request.target_kind == DataTransferRequest::TARGET_RESOURCE && request.property != StringName()) {
		const String name = get_empty_resource_class(request.get_holder(), request.property);
		created = ScriptServer::is_global_class(name) ? EditorNode::get_editor_data().script_class_instance(name) : Variant(ClassDB::instantiate(name));
		ERR_FAIL_COND_MSG(created.is_null(), vformat("Cannot create a \"%s\" for the property \"%s\".", name, request.property));
	}
	updating = true;
	replace_radio->set_pressed(true);
	append_radio->set_pressed(false);
	updating = false;
	file_edit->set_text(String());
	chosen_list = String();
	file_dialog->clear_filters();
	String all;
	for (const DataSerializeBackend::Format &candidate : DataSerializeBackend::get_formats()) {
		all += (all.is_empty() ? String() : String(",")) + "*." + candidate.ending;
		file_dialog->add_filter("*." + candidate.ending, candidate.name);
	}
	file_dialog->add_filter(all, TTR("Data Files"));
	_popup_file_dialog();
}

DataDeserializeFromDialog::DataDeserializeFromDialog() {
	set_ok_button_text(TTR("Deserialize"));
	DataTransferStyle::apply_dialog(this);
	connect(SceneStringName(confirmed), callable_mp(this, &DataDeserializeFromDialog::_confirmed));

	VBoxContainer *root = DataTransferStyle::make_scrolled_body(this); // Long previews and tables scroll inside.

	HBoxContainer *file_row = memnew(HBoxContainer);
	file_row->add_child(DataTransferStyle::make_label(TTR("File"), DataTransferStyle::label_head(), 110));
	file_edit = memnew(LineEdit);
	file_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	DataTransferStyle::apply_input(file_edit);
	file_edit->connect(SceneStringName(text_submitted), callable_mp(this, &DataDeserializeFromDialog::_file_text_submitted));
	file_row->add_child(file_edit);
	file_button = memnew(Button);
	file_button->set_text("...");
	DataTransferStyle::apply_button(file_button);
	file_button->connect(SceneStringName(pressed), callable_mp(this, &DataDeserializeFromDialog::_browse));
	file_row->add_child(file_button);
	root->add_child(file_row);

	HBoxContainer *into_row = memnew(HBoxContainer);
	into_row->add_child(DataTransferStyle::make_label(TTR("Into"), DataTransferStyle::label_head(), 110));
	into_edit = memnew(LineEdit);
	into_edit->set_editable(false);
	into_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	DataTransferStyle::apply_input(into_edit);
	into_row->add_child(into_edit);
	into_row->hide();
	root->add_child(into_row);

	HBoxContainer *mode_row = memnew(HBoxContainer);
	mode_label = DataTransferStyle::make_label(TTR("Mode"), DataTransferStyle::label_head(), 110);
	mode_row->add_child(mode_label);
	Ref<ButtonGroup> mode_group;
	mode_group.instantiate();
	replace_radio = memnew(CheckBox);
	replace_radio->set_button_group(mode_group);
	replace_radio->set_text(TTR("Replace the entries"));
	replace_radio->set_pressed_no_signal(true);
	replace_radio->connect(SceneStringName(toggled), callable_mp(this, &DataDeserializeFromDialog::_mode_toggled).bind(0));
	append_radio = memnew(CheckBox);
	append_radio->set_button_group(mode_group);
	append_radio->set_text(TTR("Append"));
	append_radio->set_tooltip_text(TTR("Keeps the entries and adds the records of the file. For a Dictionary the value of the file wins on the same key."));
	append_radio->connect(SceneStringName(toggled), callable_mp(this, &DataDeserializeFromDialog::_mode_toggled).bind(1));
	mode_row->add_child(replace_radio);
	mode_row->add_child(append_radio);
	root->add_child(mode_row);

	HBoxContainer *list_row = memnew(HBoxContainer);
	list_label = DataTransferStyle::make_label(TTR("List"), DataTransferStyle::label_head(), 110);
	list_row->add_child(list_label);
	list_choice = memnew(OptionButton);
	list_choice->set_tooltip_text(TTR("The file holds several named lists: pick the one to read."));
	list_choice->connect(SceneStringName(item_selected), callable_mp(this, &DataDeserializeFromDialog::_list_selected));
	list_row->add_child(list_choice);
	list_label->get_parent_control()->hide(); // The whole row, so it leaves no gap.
	root->add_child(list_row);

	preview_label = DataTransferStyle::make_label(String(), DataTransferStyle::label_head());
	root->add_child(preview_label);
	preview_tree = memnew(Tree);
	DataTransferStyle::apply_table(preview_tree);
	preview_tree->set_select_mode(Tree::SELECT_ROW);
	// Preview and notes are as tall as their rows (at most 4 preview records), so the footer stays in the dialog.
	DataTransferStyle::fit_table_to_rows(preview_tree, true);
	root->add_child(preview_tree);

	notes_tree = memnew(Tree);
	DataTransferStyle::apply_table(notes_tree);
	notes_tree->set_columns(3);
	notes_tree->set_column_title(0, TTR("Line"));
	notes_tree->set_column_title(1, TTR("Variable"));
	notes_tree->set_column_title(2, TTR("Note"));
	notes_tree->set_column_expand(0, false);
	notes_tree->set_column_custom_minimum_width(0, 60 * EDSCALE);
	notes_tree->set_column_expand_ratio(1, 1);
	notes_tree->set_column_expand_ratio(2, 3);
	notes_tree->set_select_mode(Tree::SELECT_ROW);
	DataTransferStyle::fit_table_to_rows(notes_tree);
	DataTransferStyle::align_titles_left(notes_tree);
	root->add_child(notes_tree);

	// `deserialize-preview.png`: the footer line sits left in the button row, [Cancel] [Deserialize] right.
	DataTransferStyle::arrange_footer(this);
	footer_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning(), 360);
	footer_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	Node *footer = get_ok_button()->get_parent();
	footer->add_child(footer_label);
	footer->move_child(footer_label, 0);
	// The hint takes the free width (the spacers of the button row do not share it); the buttons keep one line height.
	for (int i = 0; i < footer->get_child_count(); i++) {
		Control *child = Object::cast_to<Control>(footer->get_child(i));
		if (Object::cast_to<Button>(child)) {
			child->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
		} else if (child && child != footer_label) {
			child->set_h_size_flags(Control::SIZE_FILL);
		}
	}

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_title(TTR("Deserialize From"));
	file_dialog->connect("file_selected", callable_mp(this, &DataDeserializeFromDialog::_file_selected));
	add_child(file_dialog);
}
