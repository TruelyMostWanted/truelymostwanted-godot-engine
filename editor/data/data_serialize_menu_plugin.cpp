/**************************************************************************/
/*  data_serialize_menu_plugin.cpp                                        */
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

#include "data_serialize_menu_plugin.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/data/data_deserialize_from_dialog.h"
#include "editor/data/data_serialize_as_dialog.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/node.h"

void DataSerializeMenuPlugin::_ensure_dialogs() {
	if (serialize_dialog) {
		return;
	}
	Control *base = EditorNode::get_singleton()->get_gui_base();
	serialize_dialog = memnew(DataSerializeAsDialog);
	base->add_child(serialize_dialog);
	deserialize_dialog = memnew(DataDeserializeFromDialog);
	base->add_child(deserialize_dialog);
}

Dictionary DataSerializeMenuPlugin::_target_from_property(Object *p_object, const StringName &p_property) {
	Dictionary target;
	if (!p_object || p_property == StringName()) {
		return target;
	}
	const Variant value = p_object->get(p_property);
	if (value.get_type() == Variant::ARRAY || value.get_type() == Variant::DICTIONARY) {
		target["kind"] = (int)DataTransferRequest::TARGET_COLLECTION;
		target["object"] = (int64_t)p_object->get_instance_id();
		target["property"] = p_property;
	} else if (value.get_type() == Variant::OBJECT) {
		Resource *resource = Object::cast_to<Resource>(value);
		if (resource) {
			return _target_for_resource(resource);
		}
	}
	return target;
}

Dictionary DataSerializeMenuPlugin::_target_for_resource(Object *p_resource) {
	Dictionary target;
	if (p_resource) {
		target["kind"] = (int)DataTransferRequest::TARGET_RESOURCE;
		target["object"] = (int64_t)p_resource->get_instance_id();
		target["property"] = StringName();
	}
	return target;
}

Dictionary DataSerializeMenuPlugin::_target_for_node(Object *p_node) {
	Dictionary target;
	if (p_node) {
		target["kind"] = (int)DataTransferRequest::TARGET_NODE_TREE;
		target["object"] = (int64_t)p_node->get_instance_id();
		target["property"] = StringName();
	}
	return target;
}

DataTransferRequest DataSerializeMenuPlugin::_make_request(const Dictionary &p_target) {
	DataTransferRequest request;
	request.target_kind = DataTransferRequest::TargetKind((int)p_target.get("kind", 0));
	request.target = ObjectID((uint64_t)(int64_t)p_target.get("object", 0));
	request.property = p_target.get("property", StringName());
	return request;
}

PopupMenu *DataSerializeMenuPlugin::create_format_menu(const Dictionary &p_target) {
	PopupMenu *menu = memnew(PopupMenu);
	const Vector<DataSerializeBackend::Format> &formats = DataSerializeBackend::get_formats();
	for (int i = 0; i < formats.size(); i++) {
		if (formats[i].binary) {
			menu->add_separator();
		}
		menu->add_item(formats[i].name, i);
	}
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataSerializeMenuPlugin::_format_pressed).bind(p_target));
	return menu;
}

PopupMenu *DataSerializeMenuPlugin::create_sqlite_menu(const Dictionary &p_target) {
	PopupMenu *menu = memnew(PopupMenu);
	menu->add_item(TTR("Create New Table..."), SQLITE_CREATE_TABLE);
	menu->add_item(TTR("Insert Into Table..."), SQLITE_INSERT_INTO_TABLE);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &DataSerializeMenuPlugin::_sqlite_pressed).bind(p_target));
	return menu;
}

void DataSerializeMenuPlugin::_format_pressed(int p_index, const Dictionary &p_target) {
	const Vector<DataSerializeBackend::Format> &formats = DataSerializeBackend::get_formats();
	ERR_FAIL_INDEX(p_index, formats.size());
	_ensure_dialogs();
	serialize_dialog->popup_for(_make_request(p_target), formats[p_index].name);
}

void DataSerializeMenuPlugin::_sqlite_pressed(int p_index, const Dictionary &p_target) {
	if (sqlite_handler.is_valid()) {
		sqlite_handler.call((int)p_target.get("kind", 0), p_target.get("object", 0), p_target.get("property", StringName()), p_index);
	}
}

void DataSerializeMenuPlugin::_deserialize(const Dictionary &p_target) {
	_ensure_dialogs();
	deserialize_dialog->popup_for(_make_request(p_target));
}

void DataSerializeMenuPlugin::serialize_resource(Object *p_resource, int p_format_index) {
	_format_pressed(p_format_index, _target_for_resource(p_resource));
}

void DataSerializeMenuPlugin::deserialize_resource(Object *p_resource) {
	_deserialize(_target_for_resource(p_resource));
}

void DataSerializeMenuPlugin::save_resource_in_sqlite(Object *p_resource, int p_action) {
	_sqlite_pressed(p_action, _target_for_resource(p_resource));
}

void DataSerializeMenuPlugin::_add_entries(const Dictionary &p_target) {
	if (p_target.is_empty() || DataSerializeBackend::get_formats().is_empty()) {
		return;
	}
	add_context_submenu_item(TTR("Serialize As"), create_format_menu(p_target), Ref<Texture2D>());
	add_context_menu_item(TTR("Deserialize From..."), callable_mp(this, &DataSerializeMenuPlugin::_deserialize_item).bind(p_target), Ref<Texture2D>());
	if (sqlite_handler.is_valid()) {
		add_context_submenu_item(TTR("Save In SQLite Database"), create_sqlite_menu(p_target), Ref<Texture2D>());
	}
}

void DataSerializeMenuPlugin::_deserialize_item(const Variant &, const Dictionary &p_target) {
	_deserialize(p_target);
}

void DataSerializeMenuPlugin::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	if (p_data.has("property_name")) {
		_add_entries(_target_from_property(p_data.get("object", Variant()), p_data.get("property_name", StringName())));
	} else if (p_data.has("selected_files")) {
		const PackedStringArray files = p_data.get("selected_files", PackedStringArray());
		if (files.size() != 1 || (files[0].get_extension() != "tres" && files[0].get_extension() != "res")) {
			return;
		}
		const String type = ResourceLoader::get_resource_type(files[0]);
		if (type.is_empty() || !ClassDB::is_parent_class(type, "Resource")) {
			return;
		}
		const Ref<Resource> resource = ResourceLoader::load(files[0]);
		if (resource.is_valid()) {
			_add_entries(_target_for_resource(resource.ptr()));
		}
	} else if (p_data.has("selected_nodes")) {
		const TypedArray<Node> nodes = p_data.get("selected_nodes", TypedArray<Node>());
		if (nodes.size() == 1) {
			_add_entries(_target_for_node(nodes[0]));
		}
	}
}

void DataSerializeMenuPlugin::_file_moved(const String &p_old, const String &p_new) {
	DataTransferMemory::paths_moved(p_old, p_new);
}

void DataSerializeMenuPlugin::create() {
	ERR_FAIL_NULL(EditorContextMenuPluginManager::get_singleton());
	// One plugin per slot: a plugin knows only one.
	const ContextMenuSlot slots[] = { CONTEXT_SLOT_INSPECTOR_PROPERTY, CONTEXT_SLOT_FILESYSTEM, CONTEXT_SLOT_SCENE_TREE };
	for (const ContextMenuSlot slot : slots) {
		Ref<DataSerializeMenuPlugin> plugin;
		plugin.instantiate();
		if (!singleton) {
			singleton = plugin.ptr();
		}
		plugins.push_back(plugin);
		EditorContextMenuPluginManager::get_singleton()->add_plugin(slot, plugin);
	}
	if (FileSystemDock *dock = FileSystemDock::get_singleton()) {
		dock->connect("files_moved", callable_mp(singleton, &DataSerializeMenuPlugin::_file_moved));
		dock->connect("folder_moved", callable_mp(singleton, &DataSerializeMenuPlugin::_file_moved));
	}
}

void DataSerializeMenuPlugin::cleanup() {
	for (const Ref<DataSerializeMenuPlugin> &plugin : plugins) {
		if (EditorContextMenuPluginManager::get_singleton()) {
			EditorContextMenuPluginManager::get_singleton()->remove_plugin(plugin);
		}
	}
	plugins.clear();
	singleton = nullptr;
}

void DataSerializeMenuPlugin::open(const String &p_action, Object *p_object, const StringName &p_property, const String &p_argument) {
	ERR_FAIL_NULL(singleton);
	ERR_FAIL_NULL(p_object);
	Dictionary target;
	if (!p_property.is_empty()) {
		target = _target_from_property(p_object, p_property);
	} else if (Object::cast_to<Node>(p_object)) {
		target = _target_for_node(p_object);
	} else {
		target = _target_for_resource(p_object);
	}
	ERR_FAIL_COND(target.is_empty());
	singleton->_ensure_dialogs();
	if (p_action == "serialize") {
		const Vector<DataSerializeBackend::Format> &formats = DataSerializeBackend::get_formats();
		for (int i = 0; i < formats.size(); i++) {
			if (formats[i].name == p_argument) {
				singleton->_format_pressed(i, target);
				return;
			}
		}
		ERR_FAIL_MSG("Unknown format.");
	} else if (p_action == "deserialize") {
		deserialize_dialog->popup_for(_make_request(target), p_argument);
	} else if (p_action == "sqlite_create") {
		singleton->_sqlite_pressed(SQLITE_CREATE_TABLE, target);
	} else if (p_action == "sqlite_insert") {
		singleton->_sqlite_pressed(SQLITE_INSERT_INTO_TABLE, target);
	}
}

void DataSerializeMenuPlugin::_bind_methods() {
	ClassDB::bind_static_method("DataSerializeMenuPlugin", D_METHOD("open", "action", "object", "property", "argument"), &DataSerializeMenuPlugin::open, DEFVAL(String()));
}

DataSerializeMenuPlugin::~DataSerializeMenuPlugin() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
