/**************************************************************************/
/*  editor_data_format.cpp                                                */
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

#include "editor_data_format.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

String EditorDataFormat::get_format_name() const {
	String name;
	GDVIRTUAL_CALL(_get_format_name, name);
	return name;
}

PackedStringArray EditorDataFormat::get_file_endings() const {
	PackedStringArray endings;
	GDVIRTUAL_CALL(_get_file_endings, endings);
	return endings;
}

bool EditorDataFormat::nests() const {
	bool nested = false;
	GDVIRTUAL_CALL(_nests, nested);
	return nested;
}

bool EditorDataFormat::handles_file(const String &p_path) const {
	const String ending = p_path.get_extension().to_lower();
	for (const String &candidate : get_file_endings()) {
		if (candidate.trim_prefix(".").to_lower() == ending) {
			return true;
		}
	}
	return false;
}

Ref<DataResult> EditorDataFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	Ref<DataResult> result;
	if (GDVIRTUAL_CALL(_write_file, p_path, p_values, p_options, p_layout, result) && result.is_valid()) {
		return result;
	}
	return DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" does not write files.", get_format_name()));
}

Ref<DataResult> EditorDataFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	Ref<DataResult> result;
	if (GDVIRTUAL_CALL(_read_file, p_path, p_options, p_layout, result) && result.is_valid()) {
		return result;
	}
	return DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" does not read files.", get_format_name()));
}

PackedStringArray EditorDataFormat::list_tables(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	PackedStringArray tables;
	GDVIRTUAL_CALL(_list_tables, p_path, p_options, p_layout, tables);
	return tables;
}

Variant EditorDataFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	Variant tree;
	GDVIRTUAL_CALL(_get_tree, p_path, p_options, p_layout, tree);
	return tree;
}

StringName EditorDataFormat::get_layout_class() const {
	StringName layout_class;
	GDVIRTUAL_CALL(_get_layout_class, layout_class);
	return layout_class;
}

Ref<Resource> EditorDataFormat::create_options() const {
	Ref<Resource> options;
	GDVIRTUAL_CALL(_create_options, options);
	return options;
}

Variant EditorDataFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	Variant tree;
	GDVIRTUAL_CALL(_get_tree_from_text, p_text, p_options, tree);
	return tree;
}

Ref<DataResult> EditorDataFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	Ref<DataResult> result;
	GDVIRTUAL_CALL(_check_text, p_text, p_options, result);
	return result.is_valid() ? result : DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" does not check its text.", get_format_name()));
}

String EditorDataFormat::get_cell_text(const Variant &p_value) const {
	String text;
	GDVIRTUAL_CALL(_get_cell_text, p_value, text);
	return text;
}

String EditorDataFormat::get_cell_type(const Variant &p_value) const {
	String type;
	GDVIRTUAL_CALL(_get_cell_type, p_value, type);
	return type;
}

Ref<DataResult> EditorDataFormat::parse_cell_text(const String &p_text) const {
	Ref<DataResult> result;
	if (GDVIRTUAL_CALL(_parse_cell_text, p_text, result) && result.is_valid()) {
		return result;
	}
	return DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" does not read the text of a cell.", get_format_name()));
}

String EditorDataFormat::get_child_cell_text(const Variant &p_parent, const Variant &p_value) const {
	if (p_value.get_type() == Variant::DICTIONARY && p_parent.get_type() == Variant::DICTIONARY) {
		const Dictionary parent = p_parent;
		if (parent.size() == 1 && String(parent.get_key_at_index(0)).begins_with("$")) {
			return String();
		}
	}
	return get_cell_text(p_value);
}

uint32_t EditorDataFormat::hash_value(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		uint32_t hash = 0;
		for (const KeyValue<Variant, Variant> &entry : Dictionary(p_value)) {
			hash += hash_fmix32(hash_murmur3_one_32(hash_value(entry.value), hash_value(entry.key)));
		}
		return hash;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		uint32_t hash = Variant::ARRAY;
		for (const Variant &element : Array(p_value)) {
			hash = hash_murmur3_one_32(hash_value(element), hash);
		}
		return hash_fmix32(hash);
	}
	return p_value.hash();
}

const char *const EditorDataFormat::ACTION_SET_VALUE = "set_value";
const char *const EditorDataFormat::ACTION_ADD_VALUE = "add_value";
const char *const EditorDataFormat::ACTION_ADD_CONTAINER = "add_container";
const char *const EditorDataFormat::ACTION_RENAME = "rename";
const char *const EditorDataFormat::ACTION_REMOVE = "remove";
const char *const EditorDataFormat::ACTION_MOVE = "move";

Dictionary EditorDataFormat::make_edit(const String &p_action, const PackedStringArray &p_path, const String &p_key, const Variant &p_value, int p_index) {
	Dictionary edit;
	edit["action"] = p_action;
	edit["path"] = p_path;
	edit["key"] = p_key;
	edit["value"] = p_value;
	edit["index"] = p_index;
	return edit;
}

static void _make_read_only(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_value;
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			_make_read_only(kv.value);
		}
		dictionary.make_read_only();
	} else if (p_value.get_type() == Variant::ARRAY) {
		Array array = p_value;
		for (const Variant &element : array) {
			_make_read_only(element);
		}
		array.make_read_only();
	}
}

Variant EditorDataFormat::get_shared_tree(const String &p_text, const Ref<Resource> &p_options) const {
	// The options that change what a text reads as: their own values, or the project settings they are made from.
	String options = p_options.is_valid() ? String() : itos(ProjectSettings::get_singleton()->get_version());
	if (p_options.is_valid()) {
		List<PropertyInfo> properties;
		p_options->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (property.usage & PROPERTY_USAGE_STORAGE) {
				options += String(property.name) + "=" + p_options->get(property.name).stringify() + ";";
			}
		}
	}
	for (int i = 0; i < 2; i++) {
		if (shared_trees[i].format == get_instance_id() && shared_trees[i].options == options && shared_trees[i].text == p_text) {
			if (i > 0) {
				SWAP(shared_trees[0], shared_trees[i]);
			}
			return shared_trees[0].tree;
		}
	}
	const Variant tree = get_tree_from_text(p_text, p_options);
	_make_read_only(tree);
	shared_trees[1] = shared_trees[0];
	shared_trees[0] = { get_instance_id(), p_text, options, tree };
	return tree;
}

void EditorDataFormat::release_shared_trees(const String &p_text) {
	for (SharedTree &shared : shared_trees) {
		if (p_text.is_empty() || shared.text != p_text) {
			shared = SharedTree();
		}
	}
}

Ref<DataResult> EditorDataFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	Ref<DataResult> result;
	if (GDVIRTUAL_CALL(_edit_text, p_text, p_edit, p_options, result) && result.is_valid()) {
		if (result->is_ok()) {
			r_patch.text = result->get_value();
		}
		return result;
	}
	return DataResult::create(Variant(), ERR_UNAVAILABLE, vformat("The format \"%s\" does not change its text.", get_format_name()));
}

Ref<DataResult> EditorDataFormat::edit_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options) const {
	TextPatch patch;
	return patch_text(p_text, p_edit, p_options, patch);
}

void EditorDataFormat::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_format_name"), &EditorDataFormat::get_format_name);
	ClassDB::bind_method(D_METHOD("get_file_endings"), &EditorDataFormat::get_file_endings);
	ClassDB::bind_method(D_METHOD("nests"), &EditorDataFormat::nests);
	ClassDB::bind_method(D_METHOD("handles_file", "path"), &EditorDataFormat::handles_file);
	ClassDB::bind_method(D_METHOD("write_file", "path", "values", "options", "layout"), &EditorDataFormat::write_file, DEFVAL(Ref<Resource>()), DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("read_file", "path", "options", "layout"), &EditorDataFormat::read_file, DEFVAL(Ref<Resource>()), DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("list_tables", "path", "options", "layout"), &EditorDataFormat::list_tables, DEFVAL(Ref<Resource>()), DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("get_tree", "path", "options", "layout"), &EditorDataFormat::get_tree, DEFVAL(Ref<Resource>()), DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("get_tree_from_text", "text", "options"), &EditorDataFormat::get_tree_from_text, DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("check_text", "text", "options"), &EditorDataFormat::check_text, DEFVAL(Ref<Resource>()));
	ClassDB::bind_method(D_METHOD("get_layout_class"), &EditorDataFormat::get_layout_class);
	ClassDB::bind_method(D_METHOD("create_options"), &EditorDataFormat::create_options);
	ClassDB::bind_method(D_METHOD("get_cell_text", "value"), &EditorDataFormat::get_cell_text);
	ClassDB::bind_method(D_METHOD("get_cell_type", "value"), &EditorDataFormat::get_cell_type);
	ClassDB::bind_method(D_METHOD("parse_cell_text", "text"), &EditorDataFormat::parse_cell_text);
	ClassDB::bind_method(D_METHOD("edit_text", "text", "edit", "options"), &EditorDataFormat::edit_text, DEFVAL(Ref<Resource>()));
	ClassDB::bind_static_method("EditorDataFormat", D_METHOD("make_edit", "action", "path", "key", "value", "index"), &EditorDataFormat::make_edit, DEFVAL(String()), DEFVAL(Variant()), DEFVAL(-1));

	GDVIRTUAL_BIND(_get_format_name);
	GDVIRTUAL_BIND(_get_file_endings);
	GDVIRTUAL_BIND(_nests);
	GDVIRTUAL_BIND(_write_file, "path", "values", "options", "layout");
	GDVIRTUAL_BIND(_read_file, "path", "options", "layout");
	GDVIRTUAL_BIND(_list_tables, "path", "options", "layout");
	GDVIRTUAL_BIND(_get_tree, "path", "options", "layout");
	GDVIRTUAL_BIND(_get_tree_from_text, "text", "options");
	GDVIRTUAL_BIND(_check_text, "text", "options");
	GDVIRTUAL_BIND(_get_layout_class);
	GDVIRTUAL_BIND(_create_options);
	GDVIRTUAL_BIND(_get_cell_text, "value");
	GDVIRTUAL_BIND(_get_cell_type, "value");
	GDVIRTUAL_BIND(_parse_cell_text, "text");
	GDVIRTUAL_BIND(_edit_text, "text", "edit", "options");
}
