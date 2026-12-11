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
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/string/translation_server.h"
#include "editor/data/data_transfer_style.h"
#include "editor/docks/node_records_dialog.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_file_dialog.h"
#include "scene/main/node.h"

static String _cell_text(const Variant &p_value) {
	if (p_value.get_type() == Variant::NIL) {
		return String();
	}
	String text = p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME ? String(p_value) : p_value.get_construct_string();
	text = text.replace("\n", " ");
	return text.length() > 48 ? text.left(45) + "..." : text;
}

void DataDeserializeFromDialog::_add_note(int p_line, const String &p_where, const String &p_note, bool p_bad) {
	TreeItem *root = notes_tree->get_root() ? notes_tree->get_root() : notes_tree->create_item();
	TreeItem *item = notes_tree->create_item(root);
	item->set_text(0, p_line > 0 ? itos(p_line) : String());
	item->set_text(1, p_where);
	item->set_text(2, p_note);
	if (p_bad) {
		item->set_custom_color(1, DataTransferStyle::bad_text());
		item->set_custom_bg_color(1, DataTransferStyle::bad_background());
	}
	notes_tree->set_custom_minimum_size(Size2(0, (30 + 28 * MIN(root->get_child_count(), 4)) * EDSCALE));
}

void DataDeserializeFromDialog::_set_blocked(const String &p_message) {
	pending.valid = false;
	footer_label->add_theme_color_override("font_color", DataTransferStyle::warning());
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

void DataDeserializeFromDialog::_load_collection(const Ref<Resource> &p_options) {
	const String path = file_edit->get_text().strip_edges();
	const Variant current = request.get_value();
	const bool append = append_radio->is_pressed();
	const Ref<DataResult> result = DataSerializeBackend::read_file(format, path, current, p_options, _get_binary_layout(path));
	if (result.is_null()) {
		_set_blocked(vformat(TTR("%s cannot read this value."), format.name));
		return;
	}
	if (!result->is_ok()) {
		_show_failure(result->get_error_message(), result->get_error_line(), result->get_error_variable());
		return;
	}
	const Variant loaded = result->get_value();
	for (const String &warning : result->get_warnings()) {
		_add_note(0, String(), warning, false);
	}

	// What the property gets.
	int count_now = 0;
	int count_file = 0;
	if (current.get_type() == Variant::ARRAY) {
		Array merged = Array(loaded);
		count_now = Array(current).size();
		count_file = merged.size();
		if (append) {
			merged = Array(current).duplicate();
			merged.append_array(Array(loaded));
		}
		pending.new_value = merged;
	} else {
		Dictionary merged = Dictionary(loaded);
		count_now = Dictionary(current).size();
		count_file = merged.size();
		if (append) {
			merged = Dictionary(current).duplicate();
			merged.merge(Dictionary(loaded), true);
		}
		pending.new_value = merged;
	}
	replace_radio->set_text(vformat(TTR("Replace the %d entries"), count_now));

	// The preview: the first records as the class will get them.
	const Ref<DataMapperOptions> mapping = Ref<DataMapperOptions>();
	const Variant plain = DataMapper::get_singleton()->to_values(loaded, mapping);
	PackedStringArray columns;
	Array records;
	if (plain.get_type() == Variant::ARRAY) {
		records = plain;
	} else if (plain.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = plain;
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
	const int shown = MIN(records.size(), 4);
	for (int i = 0; i < shown; i++) {
		if (records[i].get_type() == Variant::DICTIONARY) {
			for (const Variant &key : Dictionary(records[i]).get_key_list()) {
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
		item->set_custom_color(0, DataTransferStyle::text_dim());
		for (int c = 0; c < columns.size(); c++) {
			Variant cell;
			if (records[i].get_type() == Variant::DICTIONARY) {
				cell = Dictionary(records[i]).get(columns[c], Variant());
			} else {
				cell = records[i];
			}
			item->set_text(c + 1, _cell_text(cell));
			if (cell.get_type() == Variant::INT || cell.get_type() == Variant::FLOAT) {
				item->set_custom_color(c + 1, DataTransferStyle::number());
				item->set_text_alignment(c + 1, HORIZONTAL_ALIGNMENT_RIGHT);
			} else if (cell.get_type() == Variant::NIL) {
				item->set_custom_color(c + 1, DataTransferStyle::text_dim());
			}
		}
	}
	preview_label->set_text(vformat(TTR("Preview: the first %d of %d records"), shown, count_file));
	pending.valid = true;
	footer_label->add_theme_color_override("font_color", DataTransferStyle::text_dim());
	footer_label->set_text(append ? vformat(TTR("Appends %d records to the %d entries of %s."), count_file, count_now, request.get_member()) : vformat(TTR("Replaces the %d entries of %s with %d records of the file."), count_now, request.get_member(), count_file));
	get_ok_button()->set_disabled(false);
}

void DataDeserializeFromDialog::_load_resource(const Ref<Resource> &p_options) {
	const String path = file_edit->get_text().strip_edges();
	Object *holder = request.get_holder();
	ERR_FAIL_NULL(holder);
	Variant type;
	const Ref<Script> script = holder->get_script();
	if (script.is_valid()) {
		type = script;
	} else {
		type = holder->get_class();
	}
	const Ref<DataResult> result = DataSerializeBackend::read_file(format, path, type, p_options, _get_binary_layout(path));
	if (result.is_null()) {
		_set_blocked(vformat(TTR("%s cannot read this value."), format.name));
		return;
	}
	if (!result->is_ok()) {
		_show_failure(result->get_error_message(), result->get_error_line(), result->get_error_variable());
		return;
	}
	for (const String &warning : result->get_warnings()) {
		_add_note(0, String(), warning, false);
	}
	Object *loaded = result->get_value();
	LocalVector<PropertyInfo> properties;
	DataMapper::get_mapped_properties(holder, properties);
	preview_tree->clear();
	preview_tree->set_columns(3);
	preview_tree->set_column_title(0, TTR("Variable"));
	preview_tree->set_column_title(1, TTR("Now"));
	preview_tree->set_column_title(2, TTR("In the file"));
	TreeItem *root = preview_tree->create_item();
	pending.changes.clear();
	for (const PropertyInfo &info : properties) {
		const Variant now = holder->get(info.name);
		const Variant in_file = loaded ? loaded->get(info.name) : Variant();
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, info.name);
		item->set_text(1, _cell_text(now));
		item->set_text(2, _cell_text(in_file));
		if (now != in_file) {
			item->set_custom_color(2, DataTransferStyle::number());
			NodeRecords::Change change;
			change.object = holder->get_instance_id();
			change.property = info.name;
			change.old_value = now;
			change.new_value = in_file;
			pending.changes.push_back(change);
		}
	}
	preview_label->set_text(vformat(TTR("Preview: %d variables change"), pending.changes.size()));
	pending.valid = true;
	footer_label->add_theme_color_override("font_color", DataTransferStyle::text_dim());
	footer_label->set_text(vformat(TTR("Replaces %d variables of %s with the values of the file."), pending.changes.size(), request.get_member().is_empty() ? request.get_origin() : request.get_member()));
	get_ok_button()->set_disabled(false);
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
		item->set_custom_color(0, DataTransferStyle::text_dim());
		item->set_text(1, node_path);
		item->set_text(2, file_type);
		if (!node) {
			missing++;
			for (int c = 1; c <= columns.size(); c++) {
				item->set_custom_color(c, DataTransferStyle::text_dim());
			}
			_add_note(i + 2, node_path, TTR("No such node. The row is skipped; no node is created."), false);
			continue;
		}
		if (!file_type.is_empty() && node->get_class() != file_type && !ClassDB::is_parent_class(node->get_class(), file_type)) {
			blocked = true;
			item->set_custom_color(2, DataTransferStyle::bad_text());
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
			item->set_text(column + 1, _cell_text(change.old_value) + " → " + _cell_text(change.new_value));
			item->set_custom_color(column + 1, DataTransferStyle::number());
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
	footer_label->add_theme_color_override("font_color", DataTransferStyle::text_dim());
	footer_label->set_text(vformat(TTR("Changes %d values on %d nodes; %d rows have no node and are skipped."), pending.changes.size(), found, missing));
	get_ok_button()->set_disabled(false);
}

void DataDeserializeFromDialog::_load() {
	pending = Pending();
	notes_tree->clear();
	notes_tree->set_columns(3);
	notes_tree->create_item();
	preview_tree->clear();
	get_ok_button()->set_disabled(true);
	const String path = file_edit->get_text().strip_edges();
	has_format = false;
	for (const DataSerializeBackend::Format &candidate : DataSerializeBackend::get_formats()) {
		if (path.get_extension().to_lower() == candidate.ending || (candidate.name == "YAML" && path.get_extension().to_lower() == "yml")) {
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
	if (!has_format || !FileAccess::exists(path)) {
		preview_label->set_text(String());
		_set_blocked(path.is_empty() ? TTR("Pick a file.") : (has_format ? vformat(TTR("\"%s\" does not exist."), path) : vformat(TTR("No format reads \".%s\"."), path.get_extension())));
		return;
	}
	set_title(vformat(TTR("Deserialize From · %s → %s"), path.get_file(), request.get_member().is_empty() ? request.get_origin() : request.get_member()));

	Ref<Resource> options = DataSerializeBackend::create_options(format);
	const Dictionary file_memory = DataTransferMemory::load_file(path, format.name);
	if (!file_memory.is_empty() && !bool(file_memory.get("use_project_defaults", true))) {
		DataTransferMemory::options_from_dict(options, file_memory.get("options", Dictionary()));
	}
	if (node) {
		_load_nodes(options);
	} else if (collection) {
		_load_collection(options);
	} else {
		_load_resource(options);
	}
	if (notes_tree->get_root()->get_child_count() == 0) {
		notes_tree->set_custom_minimum_size(Size2(0, 0));
	}
	notes_tree->set_visible(notes_tree->get_root()->get_child_count() > 0);
}

void DataDeserializeFromDialog::_file_selected(const String &p_path) {
	file_edit->set_text(p_path);
	_load();
	if (!is_visible()) {
		popup_centered(Size2(780, 0) * EDSCALE);
	}
}

void DataDeserializeFromDialog::_file_text_submitted(const String &) {
	_load();
}

void DataDeserializeFromDialog::_mode_toggled(bool p_on, int p_which) {
	if (updating) {
		return;
	}
	updating = true;
	replace_radio->set_pressed(p_which == 0 ? p_on : !p_on);
	append_radio->set_pressed(p_which == 1 ? p_on : !p_on);
	updating = false;
	_load();
}

void DataDeserializeFromDialog::_browse() {
	file_dialog->popup_file_dialog();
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
	} else {
		NodeRecordsDialog::add_apply_changes(pending.changes, undo_redo);
	}
	undo_redo->commit_action();

	Dictionary memory = DataTransferMemory::load_format(format.name);
	memory["last_dir"] = file_edit->get_text().get_base_dir();
	DataTransferMemory::store_format(format.name, memory);
}

void DataDeserializeFromDialog::popup_for(const DataTransferRequest &p_request) {
	request = p_request;
	updating = true;
	replace_radio->set_pressed(true);
	append_radio->set_pressed(false);
	updating = false;
	file_edit->set_text(String());
	file_dialog->clear_filters();
	String all;
	for (const DataSerializeBackend::Format &candidate : DataSerializeBackend::get_formats()) {
		all += (all.is_empty() ? String() : String(",")) + "*." + candidate.ending;
		file_dialog->add_filter("*." + candidate.ending, candidate.name);
	}
	file_dialog->add_filter(all, TTR("Data Files"));
	file_dialog->popup_file_dialog();
}

DataDeserializeFromDialog::DataDeserializeFromDialog() {
	set_ok_button_text(TTR("Deserialize"));
	DataTransferStyle::apply_dialog(this);
	connect(SceneStringName(confirmed), callable_mp(this, &DataDeserializeFromDialog::_confirmed));

	VBoxContainer *root = memnew(VBoxContainer);
	root->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(root);

	HBoxContainer *file_row = memnew(HBoxContainer);
	file_row->add_child(DataTransferStyle::make_label(TTR("File"), DataTransferStyle::text_label(), 110));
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

	HBoxContainer *mode_row = memnew(HBoxContainer);
	mode_label = DataTransferStyle::make_label(TTR("Mode"), DataTransferStyle::text_label(), 110);
	mode_row->add_child(mode_label);
	replace_radio = memnew(CheckBox);
	replace_radio->set_theme_type_variation("RadioButton");
	replace_radio->set_text(TTR("Replace the entries"));
	replace_radio->set_pressed_no_signal(true);
	replace_radio->connect(SceneStringName(toggled), callable_mp(this, &DataDeserializeFromDialog::_mode_toggled).bind(0));
	append_radio = memnew(CheckBox);
	append_radio->set_theme_type_variation("RadioButton");
	append_radio->set_text(TTR("Append"));
	append_radio->set_tooltip_text(TTR("Keeps the entries and adds the records of the file. For a Dictionary the value of the file wins on the same key."));
	append_radio->connect(SceneStringName(toggled), callable_mp(this, &DataDeserializeFromDialog::_mode_toggled).bind(1));
	mode_row->add_child(replace_radio);
	mode_row->add_child(append_radio);
	root->add_child(mode_row);

	preview_label = DataTransferStyle::make_label(String(), DataTransferStyle::text_label());
	root->add_child(preview_label);
	preview_tree = memnew(Tree);
	DataTransferStyle::apply_table(preview_tree);
	preview_tree->set_select_mode(Tree::SELECT_ROW);
	preview_tree->set_custom_minimum_size(Size2(0, 180) * EDSCALE);
	preview_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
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
	root->add_child(notes_tree);

	footer_label = DataTransferStyle::make_label(String(), DataTransferStyle::warning());
	footer_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(footer_label);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_title(TTR("Deserialize From"));
	file_dialog->connect("file_selected", callable_mp(this, &DataDeserializeFromDialog::_file_selected));
	add_child(file_dialog);
}
