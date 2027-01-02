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

#include "core/io/data_layout.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/string/translation_server.h"
#include "editor/data/data_serialize_layout_dialog.h"
#include "editor/data/data_serialize_settings_popup.h"
#include "editor/data/data_transfer_style.h"
#include "editor/data/editor_data_document.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/docks/node_records_dialog.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/node.h"

static Label *_row_label(const String &p_text) {
	return DataTransferStyle::make_label(p_text, DataTransferStyle::label_head(), 110);
}

static TreeItem *_first_item(Tree *p_tree) {
	return p_tree->get_root() ? p_tree->get_root()->get_first_child() : nullptr;
}

void DataSerializeAsDialog::load_start(const DataSerializeBackend::Format &p_format, const String &p_path, DataTransferRequest &r_request, Ref<Resource> &r_custom, Dictionary &r_file_memory) {
	const Dictionary memory = DataTransferMemory::load_format(p_format.name);
	r_request.write_data = memory.get("write_data", true);
	r_request.write_layout = memory.get("write_layout", true);
	r_file_memory = DataTransferMemory::load_file(p_path, p_format.name);
	// Own settings belong to one file: a target never changed uses the project defaults (#868), whatever the format memory says.
	r_request.use_project_defaults = r_file_memory.get("use_project_defaults", true);
	r_custom = DataSerializeBackend::create_options(p_format);
	if (r_custom.is_valid()) {
		const Dictionary own = r_file_memory.get("options", Dictionary());
		DataTransferMemory::options_from_dict(r_custom, own.is_empty() ? Dictionary(memory.get("options", Dictionary())) : own);
	}
}

Ref<Resource> DataSerializeAsDialog::resolve_options(const DataSerializeBackend::Format &p_format, bool p_use_defaults, const Ref<Resource> &p_custom, const Dictionary &p_fields) {
	Ref<Resource> options = DataSerializeBackend::create_options(p_format);
	if (options.is_null()) {
		return options;
	}
	if (!p_use_defaults && p_custom.is_valid()) {
		DataTransferMemory::options_from_dict(options, DataTransferMemory::options_to_dict(p_custom));
	}
	// The dialog fields win: found by property name. An empty entry name or key keeps the default of the format.
	for (const Variant &field : p_fields.get_key_list()) {
		const String text = String(p_fields[field]).strip_edges();
		if (field == "name" || !text.is_empty()) {
			DataSerializeBackend::set_field(options, StringName(field), text);
		}
	}
	return options;
}

Dictionary DataSerializeAsDialog::make_file_memory(bool p_use_defaults, const Ref<Resource> &p_custom, const Dictionary &p_fields, const Ref<Resource> &p_layout, const String &p_saved_as) {
	Dictionary file = p_fields.duplicate();
	file["use_project_defaults"] = p_use_defaults;
	Dictionary options = DataTransferMemory::options_to_dict(p_custom);
	options.erase("check_counts"); // No setting of this dialog: Deserialize From takes it from the Project Settings.
	file["options"] = options; // Also while ticked: unticking brings them back (#810).
	String layout;
	if (p_layout.is_valid()) {
		layout = p_layout->get_path().is_resource_file() ? p_layout->get_path() : p_saved_as;
	}
	file["layout"] = layout;
	return file;
}

String DataSerializeAsDialog::get_layout_note(const Ref<Resource> &p_layout, const String &p_saved_as) {
	if (p_layout.is_null() || p_layout->get_path().is_resource_file() || !p_saved_as.is_empty()) {
		return String();
	}
	return TTR("The layout is not saved, so it is not remembered for this file. Save it, or tick BinaryLayout to write it next to the data.");
}

String DataSerializeAsDialog::get_target_path(const DataSerializeBackend::Format &p_format, const String &p_text) {
	const String path = p_text.strip_edges();
	if (path.get_file().get_basename().is_empty()) {
		return String(); // Nothing, only a folder, or only an ending.
	}
	const String ending = path.get_extension();
	return ending.is_empty() ? path.trim_suffix(".") + "." + p_format.ending : path;
}

String DataSerializeAsDialog::get_ending_note(const DataSerializeBackend::Format &p_format, const String &p_path) {
	if (p_path.is_empty() || DataSerializeBackend::is_ending_of(p_format, p_path.get_extension())) {
		return String();
	}
	return vformat(TTR("\"%s\" will hold %s, but its ending is not \".%s\": other tools and the editor may not read it as %s."), p_path.get_file(), p_format.name, p_format.ending, p_format.name);
}

String DataSerializeAsDialog::get_refusal(const DataSerializeBackend::Format &p_format, const String &p_message) {
	// The call says `Writing Parquet: "effects" in record 1 is a list of objects. ...`, or `Writing "res://drops.parquet": ...`: in
	// the dialog the way out is a button away.
	if (!p_format.typed_bytes || !p_message.contains(" is a list of objects.")) {
		return p_message;
	}
	const int start = p_message.find(": \"");
	const int end = start < 0 ? -1 : p_message.find("\" in record ", start);
	if (end < 0) {
		return p_message;
	}
	const String variable = p_message.substr(start + 3, end - start - 3);
	return vformat(TTR("\"%s\" is a list of objects. Parquet holds one flat table."), variable) + "\n" + TTR("Leave the variable out in Settings, or save as JSON.");
}

bool DataSerializeAsDialog::shows_name(const DataSerializeBackend::Format &p_format) {
	return p_format.has_name;
}

bool DataSerializeAsDialog::shows_entry_name(const DataSerializeBackend::Format &p_format, DataTransferRequest::TargetKind p_kind) {
	return p_format.has_entry_name && p_kind != DataTransferRequest::TARGET_RESOURCE;
}

bool DataSerializeAsDialog::shows_key(const DataSerializeBackend::Format &p_format) {
	const Ref<Resource> options = DataSerializeBackend::create_options(p_format);
	return DataSerializeBackend::has_property(options.ptr(), "key");
}

bool DataSerializeAsDialog::shows_settings(const DataSerializeBackend::Format &p_format) {
	return DataSerializeBackend::create_options(p_format).is_valid();
}

Dictionary DataSerializeAsDialog::_get_fields() const {
	Dictionary fields;
	if (format.has_name) {
		fields["name"] = name_edit->get_text();
	}
	if (entry_edit->is_visible()) {
		fields["record_name"] = entry_edit->get_text();
	}
	if (key_edit->is_visible()) {
		fields["key"] = key_edit->get_text();
	}
	return fields;
}

Ref<Resource> DataSerializeAsDialog::_resolve_options() const {
	return resolve_options(format, request.use_project_defaults, custom_options, _get_fields());
}

Ref<Resource> DataSerializeAsDialog::_get_binary_layout() const {
	if (!format.binary) {
		return Ref<Resource>();
	}
	const int selected = layout_choice->get_selected();
	if (selected > 0 && layout_choice->get_item_metadata(selected).get_type() == Variant::STRING) {
		return ResourceLoader::load(layout_choice->get_item_metadata(selected));
	}
	if (working_layout.is_valid()) {
		return working_layout;
	}
	// New from the value: `BinaryLayout.create_from_data_layout()` of the layout the text formats write, so a Resource,
	// a Dictionary and a node tree get one like an Array of records (#868).
	const MethodBind *method = ClassDB::get_method("BinaryLayout", "create_from_data_layout");
	if (!method || value.get_type() == Variant::NIL) {
		return Ref<Resource>();
	}
	Ref<DataLayout> source = DataSerializeBackend::make_binary_source_layout(value);
	if (source.is_null() && value.get_type() == Variant::OBJECT) {
		source = DataLayout::create_from_array(Array{ value }); // An instance whose class gives no layout: its properties.
	}
	if (source.is_null() || source->get_columns().is_empty()) {
		return Ref<Resource>();
	}
	const Variant layout_arg = source;
	const Variant *args[1] = { &layout_arg };
	Callable::CallError error;
	const_cast<DataSerializeAsDialog *>(this)->working_layout = method->call(nullptr, args, 1, error);
	return working_layout;
}

// ` (enum as name, color as hex code, snake_case, tab indent)` from the options the format has now.
String DataSerializeAsDialog::_get_defaults_summary() const {
	const Ref<Resource> options = _resolve_options();
	if (options.is_null()) {
		return String();
	}
	Vector<String> parts;
	const Ref<Resource> mapping = DataSerializeBackend::has_property(options.ptr(), "mapping") ? Ref<Resource>(options->get("mapping")) : Ref<Resource>();
	const auto add_enum = [&](const Object *p_object, const StringName &p_property, const String &p_format) {
		List<PropertyInfo> properties;
		p_object->get_property_list(&properties);
		for (const PropertyInfo &info : properties) {
			if (info.name == p_property) {
				const Vector<String> names = info.hint_string.split(",");
				const int index = p_object->get(p_property);
				if (index >= 0 && index < names.size()) {
					parts.push_back(vformat(p_format, names[index].to_lower()));
				}
			}
		}
	};
	if (mapping.is_valid()) {
		add_enum(mapping.ptr(), "enum_form", "enum as %s");
		add_enum(mapping.ptr(), "color_form", "color as %s");
		add_enum(mapping.ptr(), "name_case", "%s");
	}
	if (DataSerializeBackend::has_property(options.ptr(), "indent")) {
		const String indent = options->get("indent");
		if (indent == "\t") {
			parts.push_back("tab indent");
		} else if (indent.is_empty()) {
			parts.push_back("no indent");
		} else {
			parts.push_back(vformat("%d-space indent", indent.length()));
		}
	}
	String text;
	for (int i = 0; i < parts.size(); i++) {
		text += (i ? ", " : "") + parts[i];
	}
	return text.is_empty() ? String() : " (" + text + ")";
}

void DataSerializeAsDialog::_edit_layout() {
	const Ref<Resource> binary = _get_binary_layout();
	if (binary.is_valid()) {
		layout_edited = true;
		layout_editor->popup_for(binary);
	}
}

// The text fields of the layout with the longest value of each, as a help for the sizes (`serialize-dialog-binary.png`).
void DataSerializeAsDialog::_update_size_hint() {
	size_hint_label->hide();
	const Ref<Resource> binary = format.binary ? _get_binary_layout() : Ref<Resource>();
	if (binary.is_null()) {
		return;
	}
	Vector<String> names;
	const int count = binary->call("get_field_count");
	for (int i = 0; i < count; i++) {
		if (int(binary->call("get_field_kind", i)) == 11) { // BinaryLayout.FIELD_TEXT
			names.push_back(binary->call("get_field_name", i));
		}
	}
	if (names.is_empty()) {
		return;
	}
	Vector<int> longest;
	longest.resize_initialized(names.size());
	Array records;
	if (value.get_type() == Variant::ARRAY) {
		records = value;
	} else if (value.get_type() == Variant::DICTIONARY) {
		records = Dictionary(value).values();
	} else if (value.get_type() == Variant::OBJECT) {
		records.push_back(value);
	}
	const int scanned = MIN(records.size(), 5000);
	for (int r = 0; r < scanned; r++) {
		Object *record = records[r];
		Dictionary dictionary = records[r].get_type() == Variant::DICTIONARY ? Dictionary(records[r]) : Dictionary();
		for (int n = 0; n < names.size(); n++) {
			bool valid = false;
			Variant field = record ? record->get(names[n], &valid) : dictionary.get(names[n], Variant());
			longest.write[n] = MAX(longest[n], (int)String(field).utf8().length());
		}
	}
	String sizes;
	String list;
	for (int n = 0; n < names.size(); n++) {
		list += (n ? ", " : "") + names[n];
		sizes += (n ? ", " : "") + itos(longest[n]);
	}
	size_hint_label->set_text(layout_edited ? vformat(TTR("Longest values now: %s bytes."), sizes) : vformat(TTR("%d text fields need a size: %s. Longest values now: %s bytes."), names.size(), list, sizes));
	size_hint_label->show();
}

String DataSerializeAsDialog::_get_layout_saved_as() const {
	return format.binary && layout_check->is_pressed() ? _get_path().get_basename() + "_binary_layout.tres" : String();
}

String DataSerializeAsDialog::_get_path() const {
	return get_target_path(format, path_edit->get_text());
}

String DataSerializeAsDialog::_make_default_path() const {
	const Dictionary memory = DataTransferMemory::load_format(format.name);
	// `path_join` keeps "res://" whole; trimming its slash would give "res:/items.json".
	const String dir = memory.get("last_dir", "res://");
	return dir.path_join(request.get_target_name() + "." + format.ending);
}

void DataSerializeAsDialog::_update_plan() {
	plan.clear();
	String message;
	const String path = _get_path();
	const Error err = path.is_empty() ? ERR_FILE_BAD_PATH : DataSerializeBackend::plan_files(format, path, value, _resolve_options(), _get_binary_layout(), data_check->is_pressed(), layout_check->is_pressed(), plan, message);
	if (path.is_empty()) {
		message = TTR("\"Save to\" needs a file name.");
	}
	ending_label->set_text(get_ending_note(format, path));
	ending_label->set_visible(!ending_label->get_text().is_empty());
	message_label->set_text(err == OK ? String() : message);
	if (err == OK && !data_check->is_pressed() && !layout_check->is_pressed()) {
		message_label->set_text(TTR("Tick Data, DataLayout or both."));
	}
	const bool has_message = !message_label->get_text().is_empty(); // An empty line would leave a gap above the footer.
	message_label->set_visible(has_message && !format.typed_bytes);
	error_label->set_text(get_refusal(format, message_label->get_text()));
	error_bar->set_visible(has_message && format.typed_bytes);
	layout_note_label->set_text(format.binary ? get_layout_note(_get_binary_layout(), _get_layout_saved_as()) : String());
	layout_note_label->set_visible(!layout_note_label->get_text().is_empty());
	_fill_files();
	_update_size_hint();
}

void DataSerializeAsDialog::_fill_files() {
	files_tree->clear();
	int data_files = 0;
	for (const DataSerializeBackend::PlannedFile &file : plan) {
		data_files += file.is_layout ? 0 : 1;
	}
	// Several flat data files (`nested-files-dialog.png`): File, Content, Rows, Linked by; else File, Content, Size
	// (`serialize-dialog.png`, `serialize-dialog-binary.png`).
	const bool several = data_files > 1 && format.flat && !format.binary;
	files_tree->set_columns(several ? 4 : (format.typed_bytes ? 2 : 3)); // `serialize-as-parquet.png`: File, Content.
	files_tree->set_column_title(0, TTR("File"));
	files_tree->set_column_title(1, TTR("Content"));
	files_tree->set_column_expand(0, false);
	files_tree->set_column_custom_minimum_width(0, 200 * EDSCALE);
	files_tree->set_column_expand(1, true);
	if (!format.typed_bytes) {
		files_tree->set_column_title(2, several ? TTR("Rows") : TTR("Size"));
		files_tree->set_column_expand(2, false);
		files_tree->set_column_custom_minimum_width(2, (several ? 60 : 80) * EDSCALE);
	}
	if (several) {
		files_tree->set_column_title(3, TTR("Linked by"));
		files_tree->set_column_expand(3, true);
		files_tree->set_column_expand_ratio(3, 1);
	}
	DataTransferStyle::align_titles_left(files_tree);
	TreeItem *root = files_tree->create_item();
	for (const DataSerializeBackend::PlannedFile &file : plan) {
		TreeItem *item = files_tree->create_item(root);
		item->set_text(0, file.path.get_file());
		item->set_tooltip_text(0, file.path);
		item->set_text(1, file.content);
		if (several) {
			item->set_text(2, itos(file.rows));
			item->set_text(3, file.linked_by);
		} else if (!format.typed_bytes) {
			item->set_text(2, DataSerializeBackend::human_size(file.size));
			item->set_text_alignment(2, HORIZONTAL_ALIGNMENT_RIGHT);
		}
	}
	if (format.typed_bytes && plan.is_empty()) {
		TreeItem *item = files_tree->create_item(root);
		item->set_text(0, TTR("Nothing to write"));
		item->set_custom_color(0, DataTransferStyle::color(files_tree, SNAME("text_dim")));
	}
	flat_label->set_visible(several);
	if (several) {
		flat_label->set_text(vformat(TTR("%s is flat. This %s has lists of objects inside, so the data is %d files:"), format.name, value.get_type() == Variant::DICTIONARY ? TTR("dictionary") : TTR("array"), data_files));
	}
	const String settings_text = request.use_project_defaults ? vformat(TTR("Settings: project defaults%s."), format.typed_bytes ? String() : _get_defaults_summary()) : TTR("Settings: remembered for this file.");
	settings_label->set_text(format.flat && !format.binary ? vformat(TTR("%s has no Name field: the file name is the name. %s"), format.name, settings_text) : settings_text);
	settings_label->set_visible(!format.binary);
	const bool ok = !plan.is_empty() && message_label->get_text().is_empty();
	get_ok_button()->set_disabled(!ok);
	// "Save" for one data file and its layout (`serialize-dialog.png`); the count only for several data files.
	get_ok_button()->set_text(several ? vformat(TTR("Save %d Files"), plan.size()) : TTR("Save"));
}

void DataSerializeAsDialog::_refresh() {
	if (building) {
		return;
	}
	name_label->set_visible(shows_name(format));
	name_edit->set_visible(name_label->is_visible());
	entry_label->set_visible(shows_entry_name(format, request.target_kind));
	entry_edit->set_visible(entry_label->is_visible());
	key_label->set_visible(shows_key(format));
	key_edit->set_visible(key_label->is_visible());
	settings_button->set_visible(shows_settings(format));
	layout_label->set_visible(format.binary);
	layout_choice->get_parent_control()->set_visible(format.binary);
	layout_check->set_text(format.binary ? TTR("BinaryLayout") : TTR("DataLayout"));
	data_check->get_parent_control()->set_visible(format.has_layout_file); // Else one file, nothing to choose.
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
	if (p_index == 0) {
		layout_edited = false;
	}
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

void DataSerializeAsDialog::_popup_settings() {
	if (custom_options.is_valid()) {
		settings_popup->popup_for(format, custom_options, request.use_project_defaults, TTR("this file"), DataSerializeBackend::get_variables(value), _get_path(), _resolve_options());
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
	if (p_which < 2 && !p_on) {
		// The two radios share a ButtonGroup: refresh once, on the one turned on.
		return;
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
	if (use_memory_classes) {
		for (const String &name : PackedStringArray(node_memory.get("classes_off", PackedStringArray()))) {
			previous_off.insert(name);
		}
		use_memory_classes = false;
	}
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
	if (use_memory_variables) {
		for (const String &name : PackedStringArray(node_memory.get("variables_off", PackedStringArray()))) {
			previous_off.insert(name);
		}
		use_memory_variables = false;
	}
	for (TreeItem *item = _first_item(variable_tree); item; item = item->get_next()) {
		if (!item->is_checked(0)) {
			previous_off.insert(item->get_metadata(0));
		}
	}
	LocalVector<Node *> nodes;
	NodeRecordsDialog::collect_nodes(root, _get_scope(), nodes);
	// Script and class variables (`node-serialize-dialog.png`: position, interval...), not the internals of Node and CanvasItem.
	HashSet<StringName> internals;
	for (const StringName &base : { StringName("CanvasItem"), StringName("Node") }) {
		List<PropertyInfo> base_properties;
		ClassDB::get_property_list(base, &base_properties);
		for (const PropertyInfo &info : base_properties) {
			internals.insert(info.name);
		}
	}
	Vector<String> names;
	for (Node *node : nodes) {
		if (!classes.has(node->get_class())) {
			continue;
		}
		LocalVector<PropertyInfo> properties;
		DataMapper::get_stored_properties(node, properties);
		for (const PropertyInfo &info : properties) {
			const bool internal = internals.has(info.name) && !(info.usage & PROPERTY_USAGE_SCRIPT_VARIABLE);
			if (!internal && !names.has(String(info.name)) && !DataMapper::is_reserved_name(info.name)) {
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
	// The ticked classes and variables, always named: an empty selection would only collect script variables.
	PackedStringArray filter;
	for (TreeItem *item = _first_item(class_tree); item; item = item->get_next()) {
		if (item->is_checked(0)) {
			filter.push_back("c:" + String(item->get_metadata(0)));
		}
	}
	for (TreeItem *item = _first_item(variable_tree); item; item = item->get_next()) {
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
		node_preview->set_column_title_alignment(c, HORIZONTAL_ALIGNMENT_LEFT);
		// The type keeps its text; the path and the variables share the rest and are cut with an ellipsis, also in a narrow column.
		node_preview->set_column_expand(c, true);
		node_preview->set_column_clip_content(c, c >= 2);
	}
	TreeItem *tree_root = node_preview->create_item();
	for (int i = 0; i < MIN(node_records.size(), 10); i++) {
		const Dictionary record = node_records[i];
		TreeItem *item = node_preview->create_item(tree_root);
		for (int c = 0; c < columns.size(); c++) {
			const Variant cell = record.get(columns[c], Variant());
			// One line, cut with an ellipsis; the whole value in the tooltip. A nested value keeps the full text color.
			const String text = cell.get_type() == Variant::NIL ? String() : String(cell).replace("\n", " ").replace("\t", " ");
			item->set_text(c, text);
			item->set_tooltip_text(c, text);
			item->set_text_overrun_behavior(c, c == 1 ? TextServer::OVERRUN_NO_TRIMMING : TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE);
			if (cell.get_type() == Variant::FLOAT || cell.get_type() == Variant::INT) {
				item->set_custom_color(c, DataTransferStyle::color(item->get_tree(), SNAME("number")));
				item->set_text_alignment(c, HORIZONTAL_ALIGNMENT_RIGHT);
			}
		}
	}
	node_preview_label->set_text(vformat(TTR("Preview: %d nodes"), node_records.size()));
	_refresh();
}

void DataSerializeAsDialog::_build_nodes_picker() {
	node_box = memnew(VBoxContainer);
	node_box->set_theme_type_variation(SNAME("FileDataGapStack"));

	HBoxContainer *scope_row = memnew(HBoxContainer);
	scope_row->add_child(_row_label(TTR("Nodes")));
	children_radio = memnew(CheckBox);
	children_radio->set_text(TTR("Children"));
	below_radio = memnew(CheckBox);
	below_radio->set_text(TTR("All nodes below"));
	below_radio->set_pressed_no_signal(true);
	// A shared ButtonGroup makes CheckBox draw the radio icon and keeps one of the two on.
	Ref<ButtonGroup> scope_group;
	scope_group.instantiate();
	children_radio->set_button_group(scope_group);
	below_radio->set_button_group(scope_group);
	self_check = memnew(CheckBox);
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
	lists->set_theme_type_variation(SNAME("FileDataListsRow"));
	node_box->add_child(lists);
	const auto make_list = [&](const String &p_title, Tree *&r_tree, int p_width) {
		VBoxContainer *column = memnew(VBoxContainer);
		column->set_custom_minimum_size(Size2(p_width, 0) * EDSCALE);
		column->add_child(DataTransferStyle::make_label(p_title, DataTransferStyle::label_head()));
		r_tree = memnew(Tree);
		r_tree->set_hide_root(true);
		r_tree->set_custom_minimum_size(Size2(0, 130) * EDSCALE);
		r_tree->set_theme_type_variation(SNAME("FileDataList"));
		column->add_child(r_tree);
		lists->add_child(column);
	};
	make_list(TTR("Node classes"), class_tree, 230);
	make_list(TTR("Variables"), variable_tree, 230);
	class_tree->connect("item_edited", callable_mp(this, &DataSerializeAsDialog::_node_item_edited));
	variable_tree->connect("item_edited", callable_mp(this, &DataSerializeAsDialog::_node_variable_edited));

	VBoxContainer *preview_column = memnew(VBoxContainer);
	preview_column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	node_preview_label = DataTransferStyle::make_label(String(), DataTransferStyle::label_head());
	preview_column->add_child(node_preview_label);
	node_preview = memnew(Tree);
	DataTransferStyle::apply_table(node_preview);
	node_preview->set_select_mode(Tree::SELECT_ROW);
	node_preview->set_custom_minimum_size(Size2(0, 130) * EDSCALE);
	preview_column->add_child(node_preview);
	lists->add_child(preview_column);
}

String DataSerializeAsDialog::_get_scene_key() const {
	const Node *root = Object::cast_to<Node>(request.get_holder());
	const Node *scene = root ? (root->get_owner() ? root->get_owner() : root) : nullptr;
	const String path = scene ? scene->get_scene_file_path() : String();
	return path.is_empty() ? String("res://unsaved_scene") : path;
}

void DataSerializeAsDialog::_remember() {
	Dictionary memory = DataTransferMemory::load_format(format.name);
	memory["last_dir"] = _get_path().get_base_dir();
	memory["write_data"] = data_check->is_pressed();
	memory["write_layout"] = layout_check->is_pressed();
	memory["use_project_defaults"] = request.use_project_defaults;
	if (!request.use_project_defaults && custom_options.is_valid()) {
		memory["options"] = DataTransferMemory::options_to_dict(custom_options);
	}
	DataTransferMemory::store_format(format.name, memory);

	const Ref<Resource> layout = _get_binary_layout();
	Dictionary file = make_file_memory(request.use_project_defaults, custom_options, _get_fields(), layout, _get_layout_saved_as());
	if (request.target_kind == DataTransferRequest::TARGET_NODE_TREE) {
		file["scope"] = (int)_get_scope();
		// The picker of this scene: what is unticked and the scope, offered again the next time.
		Dictionary picks;
		PackedStringArray classes_off;
		for (TreeItem *item = _first_item(class_tree); item; item = item->get_next()) {
			if (!item->is_checked(0)) {
				classes_off.push_back(item->get_metadata(0));
			}
		}
		PackedStringArray variables_off;
		for (TreeItem *item = _first_item(variable_tree); item; item = item->get_next()) {
			if (!item->is_checked(0)) {
				variables_off.push_back(item->get_metadata(0));
			}
		}
		picks["classes_off"] = classes_off;
		picks["variables_off"] = variables_off;
		picks["scope"] = (int)_get_scope();
		DataTransferMemory::store_file(_get_scene_key(), "Nodes", picks);
	}
	DataTransferMemory::store_file(_get_path(), format.name, file);
}

void DataSerializeAsDialog::_confirmed() {
	_update_plan(); // The disk may have changed since the dialog opened.
	if (get_ok_button()->is_disabled()) {
		return;
	}
	const PackedStringArray existing = DataSerializeBackend::get_existing_files(plan);
	if (existing.is_empty()) {
		_write();
		return;
	}
	PackedStringArray names;
	for (const String &file : existing) {
		names.push_back(file.get_file());
	}
	overwrite_dialog->set_text(vformat(TTRN("%s exists already. Write over it?", "These files exist already: %s. Write over them?", existing.size()), String(", ").join(names)));
	DataTransferStyle::popup_in_editor(overwrite_dialog, Size2());
}

void DataSerializeAsDialog::_write() {
	const String path = _get_path();
	PackedStringArray written;
	String message;
	const Error err = DataSerializeBackend::write_files(format, path, value, _resolve_options(), _get_binary_layout(), data_check->is_pressed(), layout_check->is_pressed(), written, message);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Serialize As %s failed: %s"), format.name, message.is_empty() ? vformat(TTR("error %d"), (int)err) : message));
		return;
	}
	hide();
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
	// The written file opens like a double-click in the FileSystem dock: its data docks and the Inspector show it (#868).
	if (!written.is_empty() && ResourceLoader::exists(written[0])) {
		const Ref<Resource> written_resource = ResourceLoader::load(written[0]);
		if (written_resource.is_valid()) {
			if (written_resource->editor_can_reload_from_file()) {
				EditorDataDocument::reload_from_disk(written_resource); // A cached copy would show the text before the write.
			}
			EditorNode::get_singleton()->edit_resource(written_resource);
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

	// The memory of the format (last folder, checkboxes), then of the file (tick, own values, dialog fields).
	const String path = _make_default_path();
	Dictionary file_memory;
	load_start(format, path, request, custom_options, file_memory);
	data_check->set_pressed_no_signal(request.write_data);
	layout_check->set_pressed_no_signal(request.write_layout);
	path_edit->set_text(path);

	const bool node = request.target_kind == DataTransferRequest::TARGET_NODE_TREE;
	value = request.get_value();
	if (node) {
		source_edit->set_text(vformat(U"%s · %s", request.get_origin(), request.get_member()));
	} else {
		source_edit->set_text(DataSerializeBackend::describe_source(request.get_origin(), request.target_kind == DataTransferRequest::TARGET_COLLECTION ? request.get_member() : String(), value));
	}
	set_title(vformat(TTR(U"Serialize As · %s"), format.name));
	String name = file_memory.get("name", String());
	if (name.is_empty() && (format.name == "TOML" || format.name == "XML")) {
		name = request.get_target_name().capitalize().replace(" ", "");
	}
	name_edit->set_text(name);
	entry_edit->set_text(file_memory.get("record_name", String()));
	key_edit->set_text(file_memory.get("key", String()));

	layout_choice->clear();
	const String record_class = DataSerializeBackend::get_record_class(value);
	layout_choice->add_item(record_class.is_empty() ? TTR("New from the class") : vformat(TTR("New from the class %s"), record_class));
	layout_choice->add_item(TTR("Pick a saved layout..."));
	layout_choice->select(0);
	working_layout.unref();
	layout_edited = false;

	node_box->set_visible(node);
	if (node) {
		node_memory = DataTransferMemory::load_file(_get_scene_key(), "Nodes");
		use_memory_classes = true;
		use_memory_variables = true;
		const int scope = node_memory.get("scope", (int)NodeRecords::SCOPE_SELF_AND_DESCENDANTS);
		const bool children = scope == NodeRecords::SCOPE_CHILDREN || scope == NodeRecords::SCOPE_SELF_AND_CHILDREN;
		const bool self = scope == NodeRecords::SCOPE_SELF_AND_CHILDREN || scope == NodeRecords::SCOPE_SELF_AND_DESCENDANTS;
		children_radio->set_pressed_no_signal(children);
		below_radio->set_pressed_no_signal(!children);
		self_check->set_pressed_no_signal(self);
		const Node *holder = Object::cast_to<Node>(request.get_holder());
		self_check->set_text(vformat(TTR("Include %s itself"), holder ? String(holder->get_name()) : TTR("the node")));
	}
	building = false;
	if (node) {
		_refresh_node_classes();
	}
	_refresh();
	DataTransferStyle::popup_in_editor(this, Size2(node ? 820 : 660, 0) * EDSCALE, scroll, content);
}

void DataSerializeAsDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible() && settings_popup) {
		settings_popup->hide();
	}
	if (p_what == NOTIFICATION_THEME_CHANGED && error_icon) {
		error_icon->set_texture(get_editor_theme_icon(SNAME("StatusError")));
	}
}

DataSerializeAsDialog::DataSerializeAsDialog() {
	set_ok_button_text(TTR("Save"));
	DataTransferStyle::apply_dialog(this);
	connect(SceneStringName(confirmed), callable_mp(this, &DataSerializeAsDialog::_confirmed));
	set_hide_on_ok(false); // Stays open while the overwrite question is asked; closes after the write.
	overwrite_dialog = memnew(ConfirmationDialog);
	overwrite_dialog->set_title(TTR("Overwrite"));
	overwrite_dialog->set_ok_button_text(TTR("Overwrite"));
	overwrite_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DataSerializeAsDialog::_write)); // Cancel keeps the files.
	add_child(overwrite_dialog);

	scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	add_child(scroll);
	VBoxContainer *root = memnew(VBoxContainer);
	root->set_theme_type_variation(SNAME("FileDataDialogBody"));
	root->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->add_child(root);
	content = root;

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
	name_edit->set_placeholder(TTR("Optional: the name of the list in the file"));
	name_edit->set_tooltip_text(TTR("The name of the list in the file. Empty in JSON writes just the list; a name writes { \"Items\": [ ... ] }."));
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	add_row(TTR("Name"), name_edit, &name_label);
	entry_edit = memnew(LineEdit);
	DataTransferStyle::apply_input(entry_edit);
	entry_edit->set_tooltip_text(TTR("XML only, when the source is a list. Empty means record. The engine never fills in a class name."));
	entry_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	add_row(TTR("Entry name"), entry_edit, &entry_label);
	key_edit = memnew(LineEdit);
	DataTransferStyle::apply_input(key_edit);
	key_edit->set_placeholder(TTR("None"));
	key_edit->set_tooltip_text(TTR("The variable whose value names each row. Empty: none; a Dictionary gets a generated key column. Remembered for this file; Use Project Defaults does not cover it."));
	key_edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeAsDialog::_text_changed));
	add_row(TTR("Key"), key_edit, &key_label);

	layout_choice = memnew(OptionButton);
	layout_choice->connect(SceneStringName(item_selected), callable_mp(this, &DataSerializeAsDialog::_layout_choice_selected));
	HBoxContainer *layout_row = add_row(TTR("Binary layout"), layout_choice, &layout_label);
	layout_edit_button = memnew(Button);
	layout_edit_button->set_text(TTR("Edit..."));
	layout_edit_button->set_tooltip_text(TTR("Set the size of the text fields and make number types narrower."));
	DataTransferStyle::apply_button(layout_edit_button);
	layout_edit_button->connect(SceneStringName(pressed), callable_mp(this, &DataSerializeAsDialog::_edit_layout));
	layout_row->add_child(layout_edit_button);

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

	flat_label = DataTransferStyle::make_label(String(), DataTransferStyle::label_head());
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
	DataTransferStyle::fit_table_to_rows(files_tree);
	root->add_child(files_tree);

	error_bar = memnew(PanelContainer);
	error_bar->set_theme_type_variation(SNAME("FileDataErrorBar"));
	error_bar->hide();
	HBoxContainer *error_row = memnew(HBoxContainer);
	error_icon = memnew(TextureRect);
	error_icon->set_stretch_mode(TextureRect::STRETCH_KEEP);
	error_icon->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	error_row->add_child(error_icon);
	error_label = DataTransferStyle::make_wrap_label(String(), SNAME("FileDataBadLabel"));
	error_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	error_row->add_child(error_label);
	error_bar->add_child(error_row);
	root->add_child(error_bar);

	size_hint_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning());
	size_hint_label->hide();
	root->add_child(size_hint_label);

	settings_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_dim());
	settings_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	HBoxContainer *settings_row = memnew(HBoxContainer);
	settings_row->add_child(settings_label);
	settings_button = memnew(Button(TTR("Settings...")));
	DataTransferStyle::apply_button(settings_button);
	settings_button->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	settings_button->set_tooltip_text(TTR("The options of this format for this export, filled with the Project Settings. It never changes the Project Settings."));
	settings_button->connect(SceneStringName(pressed), callable_mp(this, &DataSerializeAsDialog::_popup_settings));
	settings_row->add_child(settings_button);
	root->add_child(settings_row);
	message_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning());
	root->add_child(message_label);
	ending_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_warning());
	ending_label->hide();
	root->add_child(ending_label);
	layout_note_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_dim());
	layout_note_label->hide();
	root->add_child(layout_note_label);

	DataTransferStyle::arrange_footer(this);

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
	layout_editor = memnew(DataSerializeLayoutDialog);
	layout_editor->connect("layout_changed", callable_mp(this, &DataSerializeAsDialog::_update_plan));
	add_child(layout_editor);

	settings_popup->connect("settings_confirmed", callable_mp(this, &DataSerializeAsDialog::_settings_confirmed));
	add_child(settings_popup);
}
