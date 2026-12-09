/**************************************************************************/
/*  resource_data_transfer.cpp                                            */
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

#include "resource_data_transfer.h"

#include "core/io/csv_format.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/scene_string_names.h"

typedef ResourceTextSerializer RTS;

static constexpr int PREVIEW_TEXT_LENGTH = 80;
// The keys at the root of a resource file, read exactly. A CSV holds one list of resources: its key is the property of the list.
static bool _rdt_get_file_keys(const Ref<Resource> &p_resource, RTS::Format p_format, const String &p_text, HashSet<String> &r_keys) {
	Variant root;
	String error;
	switch (p_format) {
		case RTS::FORMAT_CSV: {
			LocalVector<PropertyInfo> properties;
			RTS::get_serialized_properties(p_resource.ptr(), properties);
			StringName list;
			int found = 0;
			for (const PropertyInfo &info : properties) {
				if (info.type == Variant::ARRAY && p_resource->get(info.name).operator Array().get_typed_builtin() == Variant::OBJECT) {
					list = info.name;
					found++;
				}
			}
			if (found != 1) {
				return false;
			}
			r_keys.insert(list);
			return true;
		}
		case RTS::FORMAT_JSON: {
			root = JSON::parse_string(p_text);
		} break;
		case RTS::FORMAT_INI: {
			Dictionary tree;
			if (INI::parse_tree(p_text, tree, error) != OK) {
				return false;
			}
			root = tree;
		} break;
		case RTS::FORMAT_XML: {
			Dictionary element;
			int line = 0;
			if (XML::parse_text(p_text, element, error, line) != OK) {
				return false;
			}
			for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
				if (child.get_type() == Variant::DICTIONARY) {
					const Dictionary child_element = child;
					const String name = child_element.get(XML::KEY_NAME, String());
					r_keys.insert(name == "entry" ? String(Dictionary(child_element.get(XML::KEY_ATTRIBUTES, Dictionary())).get("key", name)) : name);
				}
			}
			return true;
		}
		case RTS::FORMAT_TOML:
		case RTS::FORMAT_YAML: {
			const Ref<TextDataFile> data_format = RTS::create_data_format(p_format);
			if (data_format.is_null() || data_format->parse(p_text) != OK) {
				return false;
			}
			root = data_format->get_data();
		} break;
		default:
			return false;
	}
	if (root.get_type() != Variant::DICTIONARY) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &kv : Dictionary(root)) {
		r_keys.insert(String(kv.key));
	}
	return true;
}

static String _rdt_preview_text(const Variant &p_value) {
	const Ref<Resource> resource = p_value;
	String text;
	if (resource.is_valid()) {
		text = resource->get_path().is_resource_file() ? vformat("%s (%s)", RTS::get_type_name(resource.ptr()), resource->get_path().get_file()) : RTS::get_type_name(resource.ptr());
	} else {
		text = p_value.get_type() == Variant::NIL ? String("null") : String(p_value);
	}
	return text.length() > PREVIEW_TEXT_LENGTH ? text.left(PREVIEW_TEXT_LENGTH) + String::chr(0x2026) : text;
}

/////////////////////////////////////////////////////////////////////////////
// Rules.

Vector<ResourceDataTransfer::Format> ResourceDataTransfer::get_export_formats() {
	return { RTS::FORMAT_JSON, RTS::FORMAT_CSV, RTS::FORMAT_INI, RTS::FORMAT_XML, RTS::FORMAT_YAML, RTS::FORMAT_TOML };
}

Vector<ResourceDataTransfer::Format> ResourceDataTransfer::get_create_formats() {
	return { RTS::FORMAT_CSV, RTS::FORMAT_JSON, RTS::FORMAT_INI, RTS::FORMAT_XML, RTS::FORMAT_YAML, RTS::FORMAT_TOML };
}

DataTable::Format ResourceDataTransfer::get_table_format(Format p_format) {
	DataTable::Format result = DataTable::FORMAT_MAX;
	switch (p_format) {
		case RTS::FORMAT_JSON:
			result = DataTable::FORMAT_JSON;
			break;
		case RTS::FORMAT_CSV:
			result = DataTable::FORMAT_CSV;
			break;
		case RTS::FORMAT_INI:
			result = DataTable::FORMAT_INI;
			break;
		case RTS::FORMAT_XML:
			result = DataTable::FORMAT_XML;
			break;
		case RTS::FORMAT_YAML:
			result = DataTable::FORMAT_YAML;
			break;
		case RTS::FORMAT_TOML:
			result = DataTable::FORMAT_TOML;
			break;
		default:
			break;
	}
	return result != DataTable::FORMAT_MAX && DataTable::get_codec(result) != nullptr ? result : DataTable::FORMAT_MAX;
}

bool ResourceDataTransfer::is_table_array(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array array = p_value;
	if (array.get_typed_builtin() == Variant::OBJECT) {
		const Ref<Script> script = array.get_typed_script();
		const StringName native = script.is_valid() ? script->get_instance_base_type() : array.get_typed_class_name();
		return ClassDB::class_exists(native) && ClassDB::is_parent_class(native, RefCounted::get_class_static()) && ClassDB::can_instantiate(native);
	}
	if (array.get_typed_builtin() != Variant::NIL && array.get_typed_builtin() != Variant::DICTIONARY) {
		return false;
	}
	for (const Variant &element : array) {
		if (element.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return !array.is_empty() || array.get_typed_builtin() == Variant::DICTIONARY;
}

Ref<DataTable> ResourceDataTransfer::get_resource_table(const Ref<Resource> &p_resource) {
	const Ref<DataTable> table = p_resource;
	if (table.is_valid()) {
		return table;
	}
	const Ref<CSV> csv = p_resource;
	String text;
	String error;
	if (csv.is_valid() && csv->get_save_text(text, error) == OK) {
		return DataTable::create_from_text(text, DataTable::FORMAT_CSV);
	}
	return Ref<DataTable>();
}
Error ResourceDataTransfer::get_import_changes(const Ref<Resource> &p_resource, Format p_format, const String &p_text, Vector<Change> &r_changes, String &r_error) {
	r_changes.clear();
	ERR_FAIL_COND_V(p_resource.is_null(), ERR_INVALID_PARAMETER);
	const RTS::Options options = RTS::get_options(Ref<SerializerOptions>());
	const String type = RTS::get_type_name(p_resource.ptr());
	Ref<Resource> imported;
	Error err = RTS::parse_format(p_format, p_text, type, options, imported, r_error);
	if (err != OK) {
		return err;
	}
	Dictionary current_tree;
	Dictionary imported_tree;
	err = RTS::encode_resource(p_resource, options, false, current_tree, r_error);
	if (err == OK) {
		err = RTS::encode_resource(imported, options, false, imported_tree, r_error);
	}
	if (err != OK) {
		return err;
	}
	HashSet<String> file_keys;
	const bool exact = _rdt_get_file_keys(p_resource, p_format, p_text, file_keys);
	Dictionary default_tree;
	if (!exact) {
		// A property equal to a new instance is taken as not in the file.
		String error;
		const Ref<Resource> fresh = RTS::instantiate_type(type, error);
		if (fresh.is_valid()) {
			RTS::encode_resource(fresh, options, false, default_tree, error);
		}
	}
	LocalVector<PropertyInfo> properties;
	RTS::get_serialized_properties(p_resource.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		const Variant key = info.name;
		if (!imported_tree.has(key)) {
			continue;
		}
		const Variant value = imported_tree[key];
		const bool in_file = exact ? file_keys.has(info.name) : (!default_tree.has(key) || default_tree[key] != value);
		if (!in_file || (current_tree.has(key) && current_tree[key] == value)) {
			continue;
		}
		r_changes.push_back({ info.name, p_resource->get(info.name), imported->get(info.name) });
	}
	return OK;
}

/////////////////////////////////////////////////////////////////////////////
// Dialogs.

void ResourceDataTransfer::_fail(const String &p_message) {
	EditorToaster::get_singleton()->popup_str(p_message, EditorToaster::SEVERITY_ERROR);
}

String ResourceDataTransfer::_get_base_path(const Object *p_object) {
	String path;
	if (const Resource *res = Object::cast_to<Resource>(p_object)) {
		path = res->get_path();
	} else if (const Node *node = Object::cast_to<Node>(p_object)) {
		const Node *scene = node->get_owner() ? node->get_owner() : node;
		path = scene->get_scene_file_path();
	}
	return path.is_resource_file() ? path.get_base_dir() : String("res://");
}

void ResourceDataTransfer::_prepare_export_menu() {
	const Ref<Resource> current = Object::cast_to<Resource>(InspectorDock::get_inspector_singleton()->get_edited_object());
	const Ref<DataTable> table = current.is_valid() ? get_resource_table(current) : Ref<DataTable>();
	for (int idx = 0; idx < export_menu->get_item_count(); idx++) {
		const Format item_format = Format(export_menu->get_item_id(idx));
		String reason;
		bool can = false;
		if (!RTS::has_format_implementation(item_format)) {
			reason = vformat(TTR("%s is not in this build."), RTS::get_format_display_name(item_format));
		} else if (table.is_valid()) {
			reason = table->get_format_issue(get_table_format(item_format));
			can = reason.is_empty();
		} else {
			can = current.is_valid() && ResourceTextSerializer::get_singleton()->can_serialize(current, item_format);
			reason = can ? String() : TTR("CSV holds one list of resources with single values only.");
		}
		export_menu->set_item_disabled(idx, !can);
		export_menu->set_item_tooltip(idx, reason);
	}
}

void ResourceDataTransfer::_export_id_pressed(int p_id) {
	resource = Ref<Resource>(Object::cast_to<Resource>(InspectorDock::get_inspector_singleton()->get_edited_object()));
	ERR_FAIL_COND(resource.is_null());
	const String path = resource->get_path();
	String file_name = path.is_resource_file() ? path.get_file().get_basename() : resource->get_name();
	if (file_name.is_empty()) {
		file_name = RTS::get_type_name(resource.ptr()).to_snake_case();
	}
	_ask_path(ACTION_EXPORT, Format(p_id), _get_base_path(resource.ptr()).path_join(file_name + "." + RTS::get_format_file_extension(Format(p_id))));
}

void ResourceDataTransfer::_ask_path(Action p_action, Format p_format, const String &p_path) {
	action = p_action;
	format = p_format;
	save_dialog->clear_filters();
	if (p_action == ACTION_CREATE_TABLE) {
		save_dialog->add_filter("*.tres", TTR("DataTable"));
		save_dialog->set_title(TTR("Create Table"));
	} else {
		const String extension = RTS::get_format_file_extension(p_format);
		save_dialog->add_filter("*." + extension, RTS::get_format_display_name(p_format));
		save_dialog->set_title(vformat(p_action == ACTION_EXPORT ? TTR("Export Data As %s") : TTR("Create %s File"), RTS::get_format_display_name(p_format)));
	}
	save_dialog->set_current_path(p_path);
	save_dialog->popup_file_dialog();
}

void ResourceDataTransfer::_save_path_selected(const String &p_path) {
	Error err = OK;
	String error;
	if (action == ACTION_EXPORT) {
		ERR_FAIL_COND(resource.is_null());
		const Ref<DataTable> table = get_resource_table(resource);
		if (table.is_valid()) {
			err = table->save(p_path);
		} else {
			String text;
			err = RTS::write_format(format, resource, RTS::get_options(Ref<SerializerOptions>()), text, error);
			if (err == OK) {
				Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
				if (file.is_valid()) {
					file->store_string(text);
				}
			}
		}
	} else {
		Object *object = ObjectDB::get_instance(object_id);
		ERR_FAIL_NULL(object);
		const Array array = object->get(property);
		if (action == ACTION_CREATE_TABLE) {
			const Ref<DataTable> table = DataTable::create_from_array(array);
			ERR_FAIL_COND(table.is_null());
			err = ResourceSaver::save(table, p_path);
		} else {
			err = DataTable::save_array(array, p_path);
		}
	}
	if (err != OK) {
		_fail(vformat(TTR("Can't write \"%s\": %s"), p_path, error.is_empty() ? String(error_names[err]) : error));
		return;
	}
	EditorFileSystem::get_singleton()->update_file(p_path);
	if (action == ACTION_EXPORT) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Exported \"%s\"."), p_path.get_file()));
	} else {
		_open_file(p_path);
	}
}

void ResourceDataTransfer::_open_file(const String &p_path) {
	const Ref<Resource> created = ResourceLoader::load(p_path, "", ResourceLoader::CACHE_MODE_REPLACE);
	if (created.is_null()) {
		_fail(vformat(TTR("Can't open \"%s\"."), p_path));
		return;
	}
	EditorNode::get_singleton()->edit_resource(created);
}

void ResourceDataTransfer::import_data(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	resource = p_resource;
	open_dialog->clear_filters();
	PackedStringArray patterns;
	for (Format item_format : get_export_formats()) {
		if (RTS::has_format_implementation(item_format)) {
			patterns.push_back("*." + RTS::get_format_file_extension(item_format));
		}
	}
	open_dialog->add_filter(String(",").join(patterns), TTR("Data Files"));
	open_dialog->set_current_dir(_get_base_path(p_resource.ptr()));
	open_dialog->popup_file_dialog();
}

void ResourceDataTransfer::_open_path_selected(const String &p_path) {
	ERR_FAIL_COND(resource.is_null());
	const Format file_format = RTS::get_format_for_extension(p_path.get_extension());
	ERR_FAIL_COND(file_format == RTS::FORMAT_MAX);
	String error;
	const Error err = get_import_changes(resource, file_format, FileAccess::get_file_as_string(p_path), changes, error);
	if (err != OK) {
		_fail(vformat(TTR("Can't import \"%s\": %s"), p_path.get_file(), error));
		return;
	}
	if (changes.is_empty()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" changes no property."), p_path.get_file()));
		return;
	}
	preview_tree->clear();
	TreeItem *root = preview_tree->create_item();
	for (const Change &change : changes) {
		TreeItem *item = preview_tree->create_item(root);
		item->set_text(0, String(change.property).capitalize());
		item->set_tooltip_text(0, change.property);
		item->set_text(1, _rdt_preview_text(change.old_value));
		item->set_text(2, _rdt_preview_text(change.new_value));
		item->set_tooltip_text(1, String(change.old_value));
		item->set_tooltip_text(2, String(change.new_value));
	}
	preview_dialog->set_title(vformat(TTR("Import Data From \"%s\""), p_path.get_file()));
	preview_dialog->popup_centered_clamped(Size2(720, 360) * EDSCALE);
}

void ResourceDataTransfer::_apply_import() {
	ERR_FAIL_COND(resource.is_null());
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Import Data"), UndoRedo::MERGE_DISABLE, resource.ptr());
	for (const Change &change : changes) {
		undo_redo->add_do_property(resource.ptr(), change.property, change.new_value);
		undo_redo->add_undo_property(resource.ptr(), change.property, resource->get(change.property)); // As now, not as at the preview.
	}
	undo_redo->commit_action();
	changes.clear();
}

void ResourceDataTransfer::create_from_property(Object *p_object, const StringName &p_property, bool p_table, Format p_format) {
	ERR_FAIL_NULL(p_object);
	object_id = p_object->get_instance_id();
	property = p_property;
	const String extension = p_table ? String("tres") : RTS::get_format_file_extension(p_format);
	_ask_path(p_table ? ACTION_CREATE_TABLE : ACTION_CREATE_FILE, p_format, _get_base_path(p_object).path_join(String(p_property).get_file() + "." + extension));
}

ResourceDataTransfer::ResourceDataTransfer() {
	singleton = this;

	export_menu = memnew(PopupMenu);
	for (Format item_format : get_export_formats()) {
		export_menu->add_item(RTS::get_format_display_name(item_format), item_format);
	}
	export_menu->connect("about_to_popup", callable_mp(this, &ResourceDataTransfer::_prepare_export_menu));
	export_menu->connect(SceneStringName(id_pressed), callable_mp(this, &ResourceDataTransfer::_export_id_pressed));

	save_dialog = memnew(EditorFileDialog);
	save_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	save_dialog->connect("file_selected", callable_mp(this, &ResourceDataTransfer::_save_path_selected));
	add_child(save_dialog);

	open_dialog = memnew(EditorFileDialog);
	open_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	open_dialog->set_title(TTR("Import Data From"));
	open_dialog->connect("file_selected", callable_mp(this, &ResourceDataTransfer::_open_path_selected));
	add_child(open_dialog);

	preview_dialog = memnew(ConfirmationDialog);
	preview_dialog->set_ok_button_text(TTR("Import"));
	preview_dialog->connect(SceneStringName(confirmed), callable_mp(this, &ResourceDataTransfer::_apply_import));
	preview_tree = memnew(Tree);
	preview_tree->set_columns(3);
	preview_tree->set_column_titles_visible(true);
	preview_tree->set_column_title(0, TTR("Property"));
	preview_tree->set_column_title(1, TTR("Current Value"));
	preview_tree->set_column_title(2, TTR("Imported Value"));
	preview_tree->set_hide_root(true);
	preview_tree->set_custom_minimum_size(Size2(0, 200) * EDSCALE);
	preview_dialog->add_child(preview_tree);
	add_child(preview_dialog);

	if (EditorContextMenuPluginManager::get_singleton()) {
		EditorContextMenuPluginManager::get_singleton()->add_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_INSPECTOR_PROPERTY, memnew(EditorContextMenuPluginResourceData));
	}
}

ResourceDataTransfer::~ResourceDataTransfer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

/////////////////////////////////////////////////////////////////////////////
// Property context menu.

void EditorContextMenuPluginResourceData::_create_table(const Dictionary &p_data) {
	ResourceDataTransfer *transfer = ResourceDataTransfer::get_singleton();
	Object *object = p_data.get("object", Variant());
	if (transfer && object) {
		transfer->create_from_property(object, p_data.get("property_name", StringName()), true, RTS::FORMAT_JSON);
	}
}

void EditorContextMenuPluginResourceData::_create_file_id_pressed(int p_id, ObjectID p_object, const StringName &p_property) {
	ResourceDataTransfer *transfer = ResourceDataTransfer::get_singleton();
	Object *object = ObjectDB::get_instance(p_object);
	if (transfer && object) {
		transfer->create_from_property(object, p_property, false, ResourceDataTransfer::Format(p_id));
	}
}

void EditorContextMenuPluginResourceData::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	Object *object = p_data.get("object", Variant());
	const StringName property_name = p_data.get("property_name", StringName());
	if (!object || property_name == StringName()) {
		return;
	}
	const Variant value = object->get(property_name);
	if (!ResourceDataTransfer::is_table_array(value)) {
		return;
	}
	Control *gui_base = EditorNode::get_singleton()->get_gui_base();
	add_context_menu_item(TTR("Create Table"), callable_mp(this, &EditorContextMenuPluginResourceData::_create_table), gui_base->get_editor_theme_icon(SNAME("Grid")));
	const Ref<DataTable> table = DataTable::create_from_array(value);
	ERR_FAIL_COND(table.is_null());
	PopupMenu *formats = memnew(PopupMenu);
	for (ResourceDataTransfer::Format item_format : ResourceDataTransfer::get_create_formats()) {
		const DataTable::Format table_format = ResourceDataTransfer::get_table_format(item_format);
		if (table_format == DataTable::FORMAT_MAX) {
			continue;
		}
		const String reason = table->get_format_issue(table_format);
		formats->add_item(RTS::get_format_display_name(item_format), item_format);
		formats->set_item_disabled(-1, !reason.is_empty());
		formats->set_item_tooltip(-1, reason);
	}
	formats->connect(SceneStringName(id_pressed), callable_mp(this, &EditorContextMenuPluginResourceData::_create_file_id_pressed).bind(object->get_instance_id(), property_name));
	add_context_submenu_item(TTR("Create Data File"), formats, gui_base->get_editor_theme_icon(SNAME("File")));
}
