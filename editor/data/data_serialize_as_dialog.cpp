/**************************************************************************/
/*  data_serialize_as_dialog.cpp                                          */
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

#include "data_serialize_as_dialog.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/data/data_serialize_settings_popup.h"
#include "editor/data/data_transfer_style.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/docks/node_records_dialog.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "scene/gui/option_button.h"
#include "scene/main/node.h"

static Label *_row_label(const String &p_text) {
	return DataTransferStyle::make_label(p_text, DataTransferStyle::text_label(), 110);
}

static TreeItem *_first_item(Tree *p_tree) {
	return p_tree->get_root() ? p_tree->get_root()->get_first_child() : nullptr;
}

Ref<Resource> DataSerializeAsDialog::_resolve_options() const {
	Ref<Resource> options = DataSerializeBackend::create_options(format);
	if (options.is_null()) {
		return options;
	}
	if (!request.use_project_defaults && custom_options.is_valid()) {
		DataTransferMemory::options_from_dict(options, DataTransferMemory::options_to_dict(custom_options));
	}
	// The dialog fields win: found by property name.
	if (format.has_name) {
		DataSerializeBackend::set_field(options, "name", name_edit->get_text().strip_edges());
	}
	if (format.has_entry_name && !entry_edit->get_text().strip_edges().is_empty()) {
		DataSerializeBackend::set_field(options, "record_name", entry_edit->get_text().strip_edges());
	}
	return options;
}

Ref<Resource> DataSerializeAsDialog::_get_binary_layout() const {
	if (!format.binary) {
		return Ref<Resource>();
	}
	const int selected = layout_choice->get_selected();
	if (selected > 0 && layout_choice->get_item_metadata(selected).get_type() == Variant::STRING) {
		return ResourceLoader::load(layout_choice->get_item_metadata(selected));
	}
	// New from the class: `BinaryLayout.create_from_class(type)`.
	const MethodBind *method = ClassDB::get_method("BinaryLayout", "create_from_class");
	if (!method || value.get_type() == Variant::NIL) {
		return Ref<Resource>();
	}
	Variant type = value;
	if (value.get_type() == Variant::ARRAY && Array(value).is_typed() == false && request.target_kind == DataTransferRequest::TARGET_NODE_TREE) {
		return Ref<Resource>();
	}
	const Variant *args[1] = { &type };
	Callable::CallError error;
	return method->call(nullptr, args, 1, error);
}

String DataSerializeAsDialog::_make_default_path() const {
	const Dictionary memory = DataTransferMemory::load_format(format.name);
	const String dir = String(memory.get("last_dir", "res://")).trim_suffix("/");
	return dir.path_join(request.get_target_name() + "." + format.ending);
}

void DataSerializeAsDialog::_update_plan() {
	plan.clear();
	String message;
	const Error err = DataSerializeBackend::plan_files(format, path_edit->get_text().strip_edges(), value, _resolve_options(), _get_binary_layout(), data_check->is_pressed(), layout_check->is_pressed(), plan, message);
	message_label->set_text(err == OK ? String() : message);
	if (err == OK && !data_check->is_pressed() && !layout_check->is_pressed()) {
		message_label->set_text(TTR("Tick Data, DataLayout or both."));
	}
	_fill_files();
}

void DataSerializeAsDialog::_fill_files() {
	files_tree->clear();
	TreeItem *root = files_tree->create_item();
	for (const DataSerializeBackend::PlannedFile &file : plan) {
		TreeItem *item = files_tree->create_item(root);
		item->set_text(0, file.path.get_file());
		item->set_tooltip_text(0, file.path);
		item->set_text(1, file.content);
		item->set_text(2, DataSerializeBackend::human_size(file.size));
		item->set_text_alignment(2, HORIZONTAL_ALIGNMENT_RIGHT);
	}
	files_tree->set_custom_minimum_size(Size2(0, (30 + 28 * MAX(plan.size(), 1)) * EDSCALE));
	const bool several = plan.size() > 1 && format.flat;
	flat_label->set_visible(several);
	if (several) {
		flat_label->set_text(vformat(TTR("%s is flat. This value has lists of objects inside, so it is written as %d files:"), format.name, plan.size()));
	}
	settings_label->set_text(request.use_project_defaults ? TTR("Settings: project defaults.") : TTR("Settings: remembered for this file."));
	const bool ok = !plan.is_empty() && message_label->get_text().is_empty() && !path_edit->get_text().strip_edges().is_empty();
	get_ok_button()->set_disabled(!ok);
	get_ok_button()->set_text(plan.size() > 1 ? vformat(TTR("Save %d Files"), plan.size()) : TTR("Save"));
}

void DataSerializeAsDialog::_refresh() {
	if (building) {
		return;
	}
	name_label->set_visible(format.has_name);
	name_edit->set_visible(format.has_name);
	entry_label->set_visible(format.has_entry_name && request.target_kind != DataTransferRequest::TARGET_RESOURCE);
	entry_edit->set_visible(entry_label->is_visible());
	layout_label->set_visible(format.binary);
	layout_choice->get_parent_control()->set_visible(format.binary);
	layout_check->set_text(format.binary ? TTR("BinaryLayout") : TTR("DataLayout"));
	_update_plan();
}

void DataSerializeAsDialog::_text_changed(const String &) {
	_refresh();
}

void DataSerializeAsDialog::_field_toggled(bool) {
	_refresh();
}

void DataSerializeAsDialog::_browse_path() {
	path_dialog->clear_filters();
	path_dialog->add_filter(vformat("*.%s", format.ending), format.name);
	path_dialog->set_current_path(path_edit->get_text());
	path_dialog->popup_file_dialog();
}

void DataSerializeAsDialog::_path_selected(const String &p_path) {
	path_edit->set_text(p_path);
	_refresh();
}

void DataSerializeAsDialog::_layout_choice_selected(int p_index) {
	if (p_index > 0 && layout_choice->get_item_metadata(p_index).get_type() == Variant::NIL) {
		layout_choice->select(0);
		layout_dialog->popup_file_dialog();
		return;
	}
	_refresh();
}

void DataSerializeAsDialog::_layout_file_selected(const String &p_path) {
	layout_choice->add_item(p_path.get_file());
	layout_choice->set_item_metadata(-1, p_path);
	layout_choice->select(layout_choice->get_item_count() - 1);
	_refresh();
}

void DataSerializeAsDialog::_custom_action(const String &p_action) {
	if (p_action != "settings") {
		return;
	}
	if (custom_options.is_null()) {
		custom_options = DataSerializeBackend::create_options(format);
		DataTransferMemory::options_from_dict(custom_options, DataTransferMemory::load_format(format.name).get("options", Dictionary()));
	}
	if (custom_options.is_valid()) {
		settings_popup->popup_for(format, custom_options, request.use_project_defaults, TTR("this file"));
	}
}

void DataSerializeAsDialog::_settings_confirmed(bool p_use_defaults) {
	request.use_project_defaults = p_use_defaults;
	_refresh();
}

NodeRecords::Scope DataSerializeAsDialog::_get_scope() const {
	const bool self = self_check->is_pressed();
	if (children_radio->is_pressed()) {
		return self ? NodeRecords::SCOPE_SELF_AND_CHILDREN : NodeRecords::SCOPE_CHILDREN;
	}
	return self ? NodeRecords::SCOPE_SELF_AND_DESCENDANTS : NodeRecords::SCOPE_DESCENDANTS;
}

void DataSerializeAsDialog::_scope_toggled(bool p_on, int p_which) {
	if (building) {
		return;
	}
	if (p_which < 2) {
		// The two radios exclude each other.
		building = true;
		children_radio->set_pressed(p_which == 0 ? p_on : !p_on);
		below_radio->set_pressed(p_which == 1 ? p_on : !p_on);
		building = false;
	}
	_refresh_node_classes();
}

void DataSerializeAsDialog::_node_item_edited() {
	_refresh_node_variables();
}

void DataSerializeAsDialog::_node_variable_edited() {
	_refresh_node_records();
}

void DataSerializeAsDialog::_refresh_node_classes() {
	Node *root = Object::cast_to<Node>(request.get_holder());
	if (!root) {
		return;
	}
	HashSet<StringName> previous_off;
	for (TreeItem *item = _first_item(class_tree); item; item = item->get_next()) {
		if (!item->is_checked(0)) {
			previous_off.insert(item->get_metadata(0));
		}
	}
	LocalVector<Node *> nodes;
	NodeRecordsDialog::collect_nodes(root, _get_scope(), nodes);
	HashMap<StringName, int> counts;
	Vector<StringName> order;
	for (Node *node : nodes) {
		const StringName name = node->get_class();
		if (!counts.has(name)) {
			order.push_back(name);
		}
		counts[name]++;
	}
	order.sort_custom<StringName::AlphCompare>();
	class_tree->clear();
	TreeItem *tree_root = class_tree->create_item();
	for (const StringName &name : order) {
		TreeItem *item = class_tree->create_item(tree_root);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_editable(0, true);
		item->set_checked(0, !previous_off.has(name));
		item->set_text(0, vformat("%s (%d)", name, counts[name]));
		item->set_metadata(0, name);
	}
	_refresh_node_variables();
}

void DataSerializeAsDialog::_refresh_node_variables() {
	Node *root = Object::cast_to<Node>(request.get_holder());
	if (!root) {
		return;
	}
	HashSet<StringName> classes;
	for (TreeItem *item = _first_item(class_tree); item; item = item->get_next()) {
		if (item->is_checked(0)) {
			classes.insert(item->get_metadata(0));
		}
	}
	HashSet<String> previous_off;
	for (TreeItem *item = _first_item(variable_tree); item; item = item->get_next()) {
		if (!item->is_checked(0)) {
			previous_off.insert(item->get_metadata(0));
		}
	}
	LocalVector<Node *> nodes;
	NodeRecordsDialog::collect_nodes(root, _get_scope(), nodes);
	Vector<String> names;
	for (Node *node : nodes) {
		if (!classes.has(node->get_class())) {
			continue;
		}
		LocalVector<PropertyInfo> properties;
		DataMapper::get_stored_properties(node, properties);
		for (const PropertyInfo &info : properties) {
			if (!names.has(String(info.name)) && !DataMapper::is_reserved_name(info.name) && info.name != "name" && info.name != "owner") {
				names.push_back(info.name);
			}
		}
	}
	variable_tree->clear();
	TreeItem *tree_root = variable_tree->create_item();
	for (const String &name : names) {
		TreeItem *item = variable_tree->create_item(tree_root);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_editable(0, true);
		item->set_checked(0, !previous_off.has(name));
		item->set_text(0, name);
		item->set_metadata(0, name);
	}
	_refresh_node_records();
}

void DataSerializeAsDialog::_refresh_node_records() {
	Node *root = Object::cast_to<Node>(request.get_holder());
	if (!root) {
		return;
	}
	bool all_classes = true;
	bool all_variables = true;
	for (TreeItem *item = _first_item(class_tree); item; item = item->get_next()) {
		all_classes = all_classes && item->is_checked(0);
	}
	for (TreeItem *item = _first_item(variable_tree); item; item = item->get_next()) {
		all_variables = all_variables && item->is_checked(0);
	}
	PackedStringArray filter;
	for (TreeItem *item = _first_item(class_tree); item && !all_classes; item = item->get_next()) {
		if (item->is_checked(0)) {
			filter.push_back("c:" + String(item->get_metadata(0)));
		}
	}
	for (TreeItem *item = _first_item(variable_tree); item && !all_variables; item = item->get_next()) {
		if (item->is_checked(0)) {
			filter.push_back(item->get_metadata(0));
		}
	}
	const Ref<PropertySelection> selection = NodeRecordsDialog::make_selection(filter);
	const Ref<Resource> options = _resolve_options();
	Ref<DataMapperOptions> mapping;
	if (options.is_valid() && DataSerializeBackend::has_property(options.ptr(), "mapping")) {
		mapping = options->get("mapping");
	}
	Ref<DataResult> result;
	result.instantiate();
	const TypedArray<Dictionary> collected = NodeRecords::collect(root, selection, _get_scope(), mapping, result.ptr());
	const String needle = filter_edit->get_text().strip_edges().to_lower();
	node_records.clear();
	for (int i = 0; i < collected.size(); i++) {
		const Dictionary record = collected[i];
		if (needle.is_empty() || String(record.get("node_path", "")).to_lower().contains(needle)) {
			node_records.push_back(record);
		}
	}
	value = node_records;

	// The preview: node_path, type and the first variables.
	PackedStringArray columns;
	columns.push_back("node_path");
	columns.push_back("type");
	for (int i = 0; i < node_records.size(); i++) {
		const Dictionary record = node_records[i];
		for (const Variant &key : record.get_key_list()) {
			const String name = key;
			if (name != "script" && !columns.has(name) && columns.size() < 6) {
				columns.push_back(name);
			}
		}
	}
	node_preview->clear();
	node_preview->set_columns(columns.size());
	for (int c = 0; c < columns.size(); c++) {
		node_preview->set_column_title(c, columns[c]);
		node_preview->set_column_expand(c, c < 2);
	}
	TreeItem *tree_root = node_preview->create_item();
	for (int i = 0; i < MIN(node_records.size(), 10); i++) {
		const Dictionary record = node_records[i];
		TreeItem *item = node_preview->create_item(tree_root);
		for (int c = 0; c < columns.size(); c++) {
			const Variant cell = record.get(columns[c], Variant());
			item->set_text(c, cell.get_type() == Variant::NIL ? String() : String(cell));
			if (cell.get_type() == Variant::FLOAT || cell.get_type() == Variant::INT) {
				item->set_custom_color(c, DataTransferStyle::number());
				item->set_text_alignment(c, HORIZONTAL_ALIGNMENT_RIGHT);
			}
		}
	}
	node_preview_label->set_text(vformat(TTR("Preview: %d nodes"), node_records.size()));
	_refresh();
}

void DataSerializeAsDialog::_build_nodes_picker() {
	node_box = memnew(VBoxContainer);
	node_box->add_theme_constant_override("separation", 6 * EDSCALE);

	HBoxContainer *scope_row = memnew(HBoxContainer);
	scope_row->add_child(_row_label(TTR("Nodes")));
	children_radio = memnew(CheckBox);
	children_radio->set_text(TTR("Children"));
	children_radio->set_theme_type_variation("RadioButton");
	below_radio = memnew(CheckBox);
	below_radio->set_text(TTR("All nodes below"));
	below_radio->set_pressed_no_signal(true);
	self_check = memnew(CheckBox);
	self_check->set_text(TTR("Include the node itself"));
	children_radio->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeAsDialog::_scope_toggled).bind(0));
	below_radio->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeAsDialog::_scope_toggled).bind(1));
	self_check->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeAsDialog::_scope_toggled).bind(2));
	scope_row->add_child(children_radio);
	scope_row->add_child(below_radio);
	scope_row->add_child(self_check);
	filter_edit = memnew(LineEdit);
	filter_edit->set_placeholder(TTR("Filter nodes"));
	filter_edit->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
	DataTransferStyle::apply_input(filter_edit);
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_node_variable_edited).unbind(1));
	scope_row->add_child(filter_edit);
	node_box->add_child(scope_row);

	HBoxContainer *lists = memnew(HBoxContainer);
	lists->add_theme_constant_override("separation", 12 * EDSCALE);
	node_box->add_child(lists);
	const auto make_list = [&](const String &p_title, Tree *&r_tree, int p_width) {
		VBoxContainer *column = memnew(VBoxContainer);
		column->set_custom_minimum_size(Size2(p_width, 0) * EDSCALE);
		column->add_child(DataTransferStyle::make_label(p_title, DataTransferStyle::text_label()));
		r_tree = memnew(Tree);
		r_tree->set_hide_root(true);
		r_tree->set_custom_minimum_size(Size2(0, 130) * EDSCALE);
		r_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		const Ref<StyleBoxFlat> none = DataTransferStyle::make_box(Color(0, 0, 0, 0), 0, 0, 0);
		r_tree->add_theme_style_override("panel", none);
		r_tree->add_theme_style_override("focus", none);
		r_tree->add_theme_style_override("selected", none);
		r_tree->add_theme_style_override("selected_focus", none);
		r_tree->add_theme_color_override("font_color", DataTransferStyle::text());
		r_tree->add_theme_color_override("font_selected_color", DataTransferStyle::text());
		column->add_child(r_tree);
		lists->add_child(column);
	};
	make_list(TTR("Node classes"), class_tree, 230);
	make_list(TTR("Variables"), variable_tree, 230);
	class_tree->connect("item_edited", callable_mp(this, &DataSerializeAsDialog::_node_item_edited));
	variable_tree->connect("item_edited", callable_mp(this, &DataSerializeAsDialog::_node_variable_edited));

	VBoxContainer *preview_column = memnew(VBoxContainer);
	preview_column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	node_preview_label = DataTransferStyle::make_label(String(), DataTransferStyle::text_label());
	preview_column->add_child(node_preview_label);
	node_preview = memnew(Tree);
	DataTransferStyle::apply_table(node_preview);
	node_preview->set_select_mode(Tree::SELECT_ROW);
	node_preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	preview_column->add_child(node_preview);
	lists->add_child(preview_column);
}

void DataSerializeAsDialog::_remember() {
	Dictionary memory = DataTransferMemory::load_format(format.name);
	memory["last_dir"] = path_edit->get_text().get_base_dir();
	memory["write_data"] = data_check->is_pressed();
	memory["write_layout"] = layout_check->is_pressed();
	memory["use_project_defaults"] = request.use_project_defaults;
	if (!request.use_project_defaults && custom_options.is_valid()) {
		memory["options"] = DataTransferMemory::options_to_dict(custom_options);
	}
	DataTransferMemory::store_format(format.name, memory);

	Dictionary file;
	file["name"] = name_edit->get_text();
	file["use_project_defaults"] = request.use_project_defaults;
	file["options"] = request.use_project_defaults ? Dictionary() : DataTransferMemory::options_to_dict(custom_options);
	file["layout"] = String();
	if (request.target_kind == DataTransferRequest::TARGET_NODE_TREE) {
		file["scope"] = (int)_get_scope();
	}
	DataTransferMemory::store_file(path_edit->get_text().strip_edges(), format.name, file);
}

void DataSerializeAsDialog::_confirmed() {
	const String path = path_edit->get_text().strip_edges();
	PackedStringArray written;
	String message;
	const Error err = DataSerializeBackend::write_files(format, path, value, _resolve_options(), _get_binary_layout(), data_check->is_pressed(), layout_check->is_pressed(), written, message);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Serialize As %s failed: %s"), format.name, message.is_empty() ? vformat(TTR("error %d"), (int)err) : message));
		return;
	}
	_remember();
	EditorFileSystem *file_system = EditorFileSystem::get_singleton();
	for (const String &file : written) {
		if (file_system) {
			file_system->update_file(file);
		}
	}
	if (FileSystemDock *dock = FileSystemDock::get_singleton()) {
		if (!written.is_empty()) {
			dock->navigate_to_path(written[0]);
		}
	}
}

void DataSerializeAsDialog::popup_for(const DataTransferRequest &p_request, const String &p_format) {
	const DataSerializeBackend::Format *found = DataSerializeBackend::find_format(p_format);
	ERR_FAIL_NULL(found);
	building = true;
	request = p_request;
	format = *found;
	custom_options.unref();

	// The memory of the format (last folder, checkboxes, tick), then of the file.
	const Dictionary memory = DataTransferMemory::load_format(format.name);
	request.write_data = memory.get("write_data", true);
	request.write_layout = memory.get("write_layout", true);
	request.use_project_defaults = memory.get("use_project_defaults", true);
	const String path = _make_default_path();
	const Dictionary file_memory = DataTransferMemory::load_file(path, format.name);
	if (!file_memory.is_empty()) {
		request.use_project_defaults = file_memory.get("use_project_defaults", request.use_project_defaults);
	}
	data_check->set_pressed_no_signal(request.write_data);
	layout_check->set_pressed_no_signal(request.write_layout);
	path_edit->set_text(path);

	const bool node = request.target_kind == DataTransferRequest::TARGET_NODE_TREE;
	value = request.get_value();
	if (node) {
		source_edit->set_text(vformat("%s · %s", request.get_origin(), request.get_member()));
	} else {
		source_edit->set_text(DataSerializeBackend::describe_source(request.get_origin(), request.target_kind == DataTransferRequest::TARGET_COLLECTION ? request.get_member() : String(), value));
	}
	set_title(vformat(TTR("Serialize As · %s"), format.name));
	String name = file_memory.get("name", String());
	if (name.is_empty() && (format.name == "TOML" || format.name == "XML")) {
		name = request.get_target_name().capitalize().replace(" ", "");
	}
	name_edit->set_text(name);
	entry_edit->set_text(String());

	layout_choice->clear();
	const String record_class = DataSerializeBackend::get_record_class(value);
	layout_choice->add_item(record_class.is_empty() ? TTR("New from the class") : vformat(TTR("New from the class %s"), record_class));
	layout_choice->add_item(TTR("Pick a saved layout..."));
	layout_choice->select(0);

	node_box->set_visible(node);
	building = false;
	if (node) {
		_refresh_node_classes();
	}
	_refresh();
	popup_centered(Size2(node ? 820 : 660, 0) * EDSCALE);
}

void DataSerializeAsDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible() && settings_popup) {
		settings_popup->hide();
	}
}

DataSerializeAsDialog::DataSerializeAsDialog() {
	set_ok_button_text(TTR("Save"));
	DataTransferStyle::apply_dialog(this);
	connect(SceneStringName(confirmed), callable_mp(this, &DataSerializeAsDialog::_confirmed));

	VBoxContainer *root = memnew(VBoxContainer);
	root->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(root);

	const auto add_row = [&](const String &p_label, Control *p_control, Label **r_label = nullptr) {
		HBoxContainer *row = memnew(HBoxContainer);
		Label *label = _row_label(p_label);
		row->add_child(label);
		p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(p_control);
		root->add_child(row);
		if (r_label) {
			*r_label = label;
		}
		return row;
	};

	source_edit = memnew(LineEdit);
	source_edit->set_editable(false);
	DataTransferStyle::apply_input(source_edit);
	add_row(TTR("Source"), source_edit);

	_build_nodes_picker();
	root->add_child(node_box);

	path_edit = memnew(LineEdit);
	DataTransferStyle::apply_input(path_edit);
	path_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	HBoxContainer *path_row = add_row(TTR("Save to"), path_edit);
	path_button = memnew(Button);
	path_button->set_text("...");
	path_button->set_tooltip_text(TTR("Pick the folder and the file name."));
	DataTransferStyle::apply_button(path_button);
	path_button->connect(SceneStringName(pressed), callable_mp(this, &DataSerializeAsDialog::_browse_path));
	path_row->add_child(path_button);

	name_edit = memnew(LineEdit);
	DataTransferStyle::apply_input(name_edit);
	name_edit->set_tooltip_text(TTR("The name of the list in the file. Empty in JSON writes just the list; a name writes { \"Items\": [ ... ] }."));
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	add_row(TTR("Name"), name_edit, &name_label);
	entry_edit = memnew(LineEdit);
	DataTransferStyle::apply_input(entry_edit);
	entry_edit->set_tooltip_text(TTR("XML only, when the source is a list. Empty means record. The engine never fills in a class name."));
	entry_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	add_row(TTR("Entry name"), entry_edit, &entry_label);

	layout_choice = memnew(OptionButton);
	layout_choice->connect(SceneStringName(item_selected), callable_mp(this, &DataSerializeAsDialog::_layout_choice_selected));
	add_row(TTR("Binary layout"), layout_choice, &layout_label);

	HBoxContainer *write_row = memnew(HBoxContainer);
	write_row->add_child(_row_label(TTR("Write")));
	data_check = memnew(CheckBox);
	data_check->set_text(TTR("Data"));
	data_check->set_pressed_no_signal(true);
	data_check->set_tooltip_text(TTR("Write the data file."));
	data_check->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeAsDialog::_field_toggled));
	layout_check = memnew(CheckBox);
	layout_check->set_text(TTR("DataLayout"));
	layout_check->set_pressed_no_signal(true);
	layout_check->set_tooltip_text(TTR("Write the layout: the names and types of the columns. Each file can be exported alone."));
	layout_check->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeAsDialog::_field_toggled));
	write_row->add_child(data_check);
	write_row->add_child(layout_check);
	root->add_child(write_row);

	flat_label = DataTransferStyle::make_label(String(), DataTransferStyle::text_label());
	root->add_child(flat_label);

	files_tree = memnew(Tree);
	files_tree->set_columns(3);
	files_tree->set_column_titles_visible(true);
	files_tree->set_column_title(0, TTR("File"));
	files_tree->set_column_title(1, TTR("Content"));
	files_tree->set_column_title(2, TTR("Size"));
	files_tree->set_column_expand(0, false);
	files_tree->set_column_custom_minimum_width(0, 200 * EDSCALE);
	files_tree->set_column_expand(2, false);
	files_tree->set_column_custom_minimum_width(2, 80 * EDSCALE);
	files_tree->set_select_mode(Tree::SELECT_ROW);
	DataTransferStyle::apply_table(files_tree);
	root->add_child(files_tree);

	settings_label = DataTransferStyle::make_label(String(), DataTransferStyle::text_dim());
	settings_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(settings_label);
	message_label = DataTransferStyle::make_label(String(), DataTransferStyle::warning());
	message_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(message_label);

	settings_button = add_button(TTR("Settings..."), false, "settings");
	DataTransferStyle::apply_button(settings_button);
	settings_button->set_tooltip_text(TTR("The options of this format for this export, filled with the Project Settings. It never changes the Project Settings."));
	connect("custom_action", callable_mp(this, &DataSerializeAsDialog::_custom_action));

	path_dialog = memnew(EditorFileDialog);
	path_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	path_dialog->connect("file_selected", callable_mp(this, &DataSerializeAsDialog::_path_selected));
	add_child(path_dialog);
	layout_dialog = memnew(EditorFileDialog);
	layout_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	layout_dialog->add_filter("*.tres,*.res", TTR("Binary Layout"));
	layout_dialog->connect("file_selected", callable_mp(this, &DataSerializeAsDialog::_layout_file_selected));
	add_child(layout_dialog);

	settings_popup = memnew(DataSerializeSettingsPopup);
	settings_popup->connect("settings_confirmed", callable_mp(this, &DataSerializeAsDialog::_settings_confirmed));
	add_child(settings_popup);
}
