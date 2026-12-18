/**************************************************************************/
/*  data_transfer_request.cpp                                             */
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

#include "data_transfer_request.h"

#include "core/io/property_selection.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/node.h"

Object *DataTransferRequest::get_holder() const {
	return ObjectDB::get_instance(target);
}

Variant DataTransferRequest::get_value() const {
	Object *holder = get_holder();
	if (!holder) {
		return Variant();
	}
	switch (target_kind) {
		case TARGET_COLLECTION:
			return holder->get(property);
		case TARGET_RESOURCE:
			return Variant(holder);
		default:
			return Variant();
	}
}

String DataTransferRequest::get_origin() const {
	Object *holder = get_holder();
	if (const Resource *resource = Object::cast_to<Resource>(holder)) {
		return resource->get_path().is_empty() || resource->is_built_in() ? resource->get_class() : resource->get_path().get_file();
	}
	if (const Node *node = Object::cast_to<Node>(holder)) {
		if (node->get_scene_file_path().is_empty() && node->get_owner()) {
			return node->get_owner()->get_scene_file_path().get_file();
		}
		return node->get_scene_file_path().get_file();
	}
	return String();
}

String DataTransferRequest::get_member() const {
	Object *holder = get_holder();
	if (target_kind == TARGET_COLLECTION) {
		return String(property).capitalize();
	}
	if (const Node *node = Object::cast_to<Node>(holder)) {
		return vformat("%s (%s)", node->get_name(), node->get_class());
	}
	return String();
}

String DataTransferRequest::get_target_name() const {
	Object *holder = get_holder();
	if (target_kind == TARGET_COLLECTION) {
		return String(property);
	}
	if (const Resource *resource = Object::cast_to<Resource>(holder)) {
		return resource->get_path().is_empty() || resource->is_built_in() ? String("resource") : resource->get_path().get_file().get_basename();
	}
	if (const Node *node = Object::cast_to<Node>(holder)) {
		return String(node->get_name()).to_snake_case();
	}
	return "data";
}

Dictionary DataTransferMemory::load_format(const String &p_format) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL_V(settings, Dictionary());
	const Dictionary all = settings->get_project_metadata(SECTION, "formats", Dictionary());
	const Variant entry = all.get(p_format, Variant());
	return entry.get_type() == Variant::DICTIONARY ? Dictionary(entry) : Dictionary();
}

void DataTransferMemory::store_format(const String &p_format, const Dictionary &p_memory) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL(settings);
	Dictionary all = settings->get_project_metadata(SECTION, "formats", Dictionary());
	all[p_format] = p_memory;
	settings->set_project_metadata(SECTION, "formats", all);
}

Dictionary DataTransferMemory::load_file(const String &p_path, const String &p_format) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL_V(settings, Dictionary());
	const Dictionary files = settings->get_project_metadata(SECTION, "files", Dictionary());
	const Variant per_file = files.get(p_path, Variant());
	if (per_file.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Variant entry = Dictionary(per_file).get(p_format, Variant());
	return entry.get_type() == Variant::DICTIONARY ? Dictionary(entry) : Dictionary();
}

void DataTransferMemory::store_file(const String &p_path, const String &p_format, Dictionary p_memory) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL(settings);
	Dictionary files = settings->get_project_metadata(SECTION, "files", Dictionary());
	p_memory["used"] = (int64_t)OS::get_singleton()->get_unix_time();
	Dictionary per_file = files.get(p_path, Dictionary());
	per_file[p_format] = p_memory;
	files.erase(p_path); // Last in the order too: within one second (`used` ties) the oldest use still goes first.
	files[p_path] = per_file;
	// At most MAX_FILES paths: the oldest `used` goes first.
	while (files.size() > MAX_FILES) {
		String oldest;
		int64_t oldest_time = INT64_MAX;
		for (const Variant &key : files.get_key_list()) {
			int64_t newest = 0;
			const Dictionary formats = files[key];
			for (const Variant &format : formats.get_key_list()) {
				newest = MAX(newest, (int64_t)Dictionary(formats[format]).get("used", 0));
			}
			if (newest < oldest_time) {
				oldest_time = newest;
				oldest = key;
			}
		}
		files.erase(oldest);
	}
	settings->set_project_metadata(SECTION, "files", files);
}

static Dictionary _object_to_dict(const Object *p_object, bool p_with_mapping) {
	Dictionary values;
	List<PropertyInfo> properties;
	p_object->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		if (!(info.usage & PROPERTY_USAGE_STORAGE) || info.name == "resource_local_to_scene" || info.name == "resource_name" || info.name == "resource_path") {
			continue;
		}
		if (info.name == "layout" || info.name == "build_on_worker") {
			continue;
		}
		if (info.name == "mapping") {
			if (p_with_mapping) {
				const Ref<Resource> mapping = p_object->get("mapping");
				if (mapping.is_valid()) {
					Dictionary mapped = _object_to_dict(mapping.ptr(), false);
					mapped.erase("selection");
					const Ref<PropertySelection> selection = mapping->get("selection");
					if (selection.is_valid() && !selection->is_empty()) {
						mapped["selection_properties"] = selection->get_properties();
					}
					values["mapping"] = mapped;
				}
			}
			continue;
		}
		if (info.type == Variant::OBJECT) {
			continue;
		}
		values[info.name] = p_object->get(info.name);
	}
	return values;
}

Dictionary DataTransferMemory::options_to_dict(const Ref<Resource> &p_options) {
	return p_options.is_valid() ? _object_to_dict(p_options.ptr(), true) : Dictionary();
}

static void _object_from_dict(Object *p_object, const Dictionary &p_values) {
	List<PropertyInfo> properties;
	p_object->get_property_list(&properties);
	for (const Variant &key : p_values.get_key_list()) {
		if (String(key) == "selection_properties") {
			Ref<PropertySelection> selection = p_object->get("selection");
			if (selection.is_null()) {
				selection.instantiate();
				p_object->set("selection", selection);
			}
			selection->set_properties(p_values[key]);
			continue;
		}
		bool found = false;
		for (const PropertyInfo &info : properties) {
			if (info.name == String(key)) {
				found = true;
				break;
			}
		}
		if (!found) {
			WARN_PRINT(vformat("Data transfer memory: unknown option \"%s\" skipped.", String(key)));
			continue;
		}
		if (String(key) == "mapping") {
			const Ref<Resource> mapping = p_object->get("mapping");
			if (mapping.is_valid() && p_values[key].get_type() == Variant::DICTIONARY) {
				_object_from_dict(mapping.ptr(), p_values[key]);
			}
			continue;
		}
		p_object->set(String(key), p_values[key]);
	}
}

void DataTransferMemory::options_from_dict(const Ref<Resource> &p_options, const Dictionary &p_values) {
	if (p_options.is_valid()) {
		_object_from_dict(p_options.ptr(), p_values);
	}
}

static String _rewrite_prefix(const String &p_text, const String &p_old, const String &p_new) {
	if (p_text == p_old) {
		return p_new;
	}
	if (p_text.begins_with(p_old + "/")) {
		return p_new + p_text.substr(p_old.length());
	}
	return p_text;
}

void DataTransferMemory::paths_moved(const String &p_old, const String &p_new) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL(settings);
	const String old_path = p_old.trim_suffix("/");
	const String new_path = p_new.trim_suffix("/");
	Dictionary files = settings->get_project_metadata(SECTION, "files", Dictionary());
	Dictionary moved;
	bool changed = false;
	for (const Variant &key : files.get_key_list()) {
		Dictionary per_file = files[key];
		for (const Variant &format : per_file.get_key_list()) {
			Dictionary entry = per_file[format];
			if (entry.has("layouts")) { // The Tree dock: one layout file per node.
				Dictionary layouts = entry["layouts"];
				for (const Variant &node : layouts.get_key_list()) {
					const String layout = _rewrite_prefix(layouts[node], old_path, new_path);
					if (layout != String(layouts[node])) {
						layouts[node] = layout;
						changed = true;
					}
				}
			}
			if (entry.has("layout")) {
				const String layout = _rewrite_prefix(entry["layout"], old_path, new_path);
				if (layout != String(entry["layout"])) {
					entry["layout"] = layout;
					per_file[format] = entry;
					changed = true;
				}
			}
		}
		const String new_key = _rewrite_prefix(key, old_path, new_path);
		changed = changed || new_key != String(key);
		moved[new_key] = per_file;
	}
	Dictionary formats = settings->get_project_metadata(SECTION, "formats", Dictionary());
	for (const Variant &format : formats.get_key_list()) {
		Dictionary entry = formats[format];
		if (entry.has("last_dir")) {
			const String dir = _rewrite_prefix(String(entry["last_dir"]).trim_suffix("/"), old_path, new_path);
			if (dir != String(entry["last_dir"]).trim_suffix("/")) {
				entry["last_dir"] = dir;
				formats[format] = entry;
				changed = true;
				settings->set_project_metadata(SECTION, "formats", formats);
			}
		}
	}
	if (changed) {
		settings->set_project_metadata(SECTION, "files", moved);
	}
}

String DataTransferMemory::find_format_for_file(const String &p_path) {
	EditorSettings *settings = EditorSettings::get_singleton();
	ERR_FAIL_NULL_V(settings, String());
	const Dictionary files = settings->get_project_metadata(SECTION, "files", Dictionary());
	const Variant per_file = files.get(p_path, Variant());
	if (per_file.get_type() != Variant::DICTIONARY) {
		return String();
	}
	String best;
	int64_t best_used = -1;
	const Dictionary formats = per_file;
	for (const Variant &format : formats.get_key_list()) {
		if (String(format) == TREE_DOCK) {
			continue;
		}
		const int64_t used = Dictionary(formats[format]).get("used", 0);
		if (used > best_used) {
			best_used = used;
			best = format;
		}
	}
	return best;
}

Dictionary DataTransferMemory::load_tree_layouts(const String &p_path) {
	return load_file(p_path, TREE_DOCK).get("layouts", Dictionary());
}

void DataTransferMemory::store_tree_layouts(const String &p_path, const Dictionary &p_layouts) {
	Dictionary memory;
	memory["layouts"] = p_layouts.duplicate();
	store_file(p_path, TREE_DOCK, memory);
}
