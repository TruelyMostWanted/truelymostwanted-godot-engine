/**************************************************************************/
/*  data_tree_adapter.cpp                                                 */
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

#include "data_tree_adapter.h"

#include "core/core_string_names.h"
#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/data_table_schema.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/key_value_scanner.h"
#include "core/io/number_text.h"
#include "core/io/record_reader.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/script/data_table_schema_lookup.h"

// The index of p_segment in an Array of p_size items, -1 if it is not one.
static int _data_tree_adapter_index_of(const String &p_segment, int p_size) {
	if (!p_segment.is_valid_int()) {
		return -1;
	}
	const int64_t index = NumberText::to_int(p_segment);
	return index >= 0 && index < p_size ? (int)index : -1;
}

// DataTreeAdapter

void DataTreeAdapter::register_adapter(const char *p_class_name, CreateFunc p_create) {
	for (int i = 0; i < factory_count; i++) {
		if (String(factories[i].class_name) == p_class_name) {
			factories[i].create = p_create;
			return;
		}
	}
	ERR_FAIL_COND_MSG(factory_count >= MAX_FACTORIES, "Too many data tree adapters.");
	factories[factory_count].class_name = p_class_name;
	factories[factory_count].create = p_create;
	factory_count++;
}

Ref<DataTreeAdapter> DataTreeAdapter::create_for(const Ref<Resource> &p_resource) {
	Ref<DataTreeAdapter> adapter;
	Object *object = p_resource.ptr();
	if (object == nullptr) {
		return adapter;
	}
	if (Object::cast_to<JSON>(object)) {
		adapter = Ref<DataTreeAdapter>(memnew(JSONTreeAdapter));
	} else if (Object::cast_to<INI>(object)) {
		adapter = Ref<DataTreeAdapter>(memnew(INITreeAdapter));
	} else if (Object::cast_to<CFG>(object)) {
		adapter = Ref<DataTreeAdapter>(memnew(CFGTreeAdapter));
	} else if (Object::cast_to<XML>(object)) {
		adapter = Ref<DataTreeAdapter>(memnew(XMLTreeAdapter));
	} else if (Object::cast_to<CSV>(object)) {
		if (CSVTreeAdapter::is_path_form(Ref<CSV>(p_resource))) {
			adapter = Ref<DataTreeAdapter>(memnew(CSVTreeAdapter));
		}
	} else {
		for (int i = 0; i < factory_count; i++) {
			if (object->is_class(factories[i].class_name)) {
				adapter = factories[i].create(p_resource);
				if (adapter.is_valid()) {
					break; // A factory of a base class (TextFile) may decline a resource that another one takes.
				}
			}
		}
	}
	if (adapter.is_valid()) {
		adapter->setup(p_resource);
	}
	return adapter;
}

String DataTreeAdapter::escape_segment(const String &p_segment) {
	return p_segment.replace("~", "~0").replace("/", "~1");
}

String DataTreeAdapter::unescape_segment(const String &p_segment) {
	return p_segment.replace("~1", "/").replace("~0", "~");
}

String DataTreeAdapter::join_path(const PackedStringArray &p_path) {
	String text;
	for (int i = 0; i < p_path.size(); i++) {
		text += (i > 0 ? "/" : "") + escape_segment(p_path[i]);
	}
	return text;
}

PackedStringArray DataTreeAdapter::split_path(const String &p_text) {
	// Empty segments are skipped, as in YAML.get_value(); a leading "/" (JSON Pointer) is allowed.
	PackedStringArray path;
	for (const String &part : p_text.split("/", false)) {
		path.push_back(unescape_segment(part));
	}
	return path;
}

PackedInt32Array DataTreeAdapter::make_types(std::initializer_list<Variant::Type> p_types) {
	PackedInt32Array types;
	for (const Variant::Type type : p_types) {
		types.push_back(type);
	}
	return types;
}

bool DataTreeAdapter::find_key(const Dictionary &p_dictionary, const String &p_segment, Variant &r_key) {
	if (p_dictionary.has(p_segment)) {
		r_key = p_segment;
		return true;
	}
	for (const KeyValue<Variant, Variant> &kv : p_dictionary) {
		if (String(kv.key) == p_segment) {
			r_key = kv.key;
			return true;
		}
	}
	return false;
}

bool DataTreeAdapter::is_list(const Dictionary &p_dictionary) {
	const int size = p_dictionary.size();
	if (size == 0) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &kv : p_dictionary) {
		if (kv.key.get_type() != Variant::STRING || _data_tree_adapter_index_of(kv.key, size) < 0 || itos(NumberText::to_int(String(kv.key))) != String(kv.key)) {
			return false;
		}
	}
	return true;
}

Vector<Variant> DataTreeAdapter::get_list_values(const Dictionary &p_list) {
	Vector<Variant> values;
	values.resize(p_list.size());
	for (const KeyValue<Variant, Variant> &kv : p_list) {
		values.write[NumberText::to_int(String(kv.key))] = kv.value;
	}
	return values;
}

void DataTreeAdapter::renumber(Dictionary p_list, const Vector<Variant> &p_values) {
	p_list.clear();
	for (int i = 0; i < p_values.size(); i++) {
		p_list[itos(i)] = p_values[i];
	}
}

String DataTreeAdapter::short_text(const Variant &p_value) {
	String text;
	switch (p_value.get_type()) {
		case Variant::NIL: {
			text = "null";
		} break;
		case Variant::ARRAY: {
			// Item by item, so a big Array is not turned into text as a whole.
			const Array array = p_value;
			text = "[";
			for (int i = 0; i < array.size() && text.length() <= MAX_VALUE_LENGTH; i++) {
				text += (i > 0 ? ", " : "") + short_text(array[i]);
			}
			text += "]";
		} break;
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			text = "{";
			int index = 0;
			for (const KeyValue<Variant, Variant> &kv : dictionary) {
				if (text.length() > MAX_VALUE_LENGTH) {
					break;
				}
				text += (index++ > 0 ? ", " : "") + short_text(kv.key) + ": " + short_text(kv.value);
			}
			text += "}";
		} break;
		default: {
			text = String(p_value);
		} break;
	}
	text = text.replace("\n", " ");
	if (text.length() > MAX_VALUE_LENGTH) {
		text = text.left(MAX_VALUE_LENGTH) + "...";
	}
	return text;
}

PackedStringArray DataTreeAdapter::parent_of(const PackedStringArray &p_path) {
	PackedStringArray parent = p_path;
	if (!parent.is_empty()) {
		parent.resize(parent.size() - 1);
	}
	return parent;
}

DataTreeAdapter::Entry DataTreeAdapter::_make_entry(const String &p_segment, const Variant &p_node, int p_depth) const {
	Entry entry;
	entry.segment = p_segment;
	entry.key = p_segment;
	entry.data = p_node;
	entry.kind = _get_kind(p_node);
	if (entry.kind == NODE_KIND_VALUE) {
		const Variant value = _get_node_value(p_node);
		entry.type = Variant::get_type_name(value.get_type());
		entry.value = short_text(value);
	} else {
		entry.child_count = _get_child_count(p_node);
		if (entry.kind == NODE_KIND_NAMED) {
			entry.type = "Dictionary";
			entry.value = vformat(TTRN("%d key", "%d keys", entry.child_count), entry.child_count);
		} else {
			entry.type = p_node.get_type() == Variant::ARRAY ? String("Array") : TTR("List");
			entry.value = vformat(TTRN("%d item", "%d items", entry.child_count), entry.child_count);
		}
	}
	_decorate(entry, p_depth);
	return entry;
}

DataTreeAdapter::NodeKind DataTreeAdapter::_get_kind(const Variant &p_node) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		return NODE_KIND_NAMED;
	}
	if (p_node.get_type() == Variant::ARRAY) {
		// Only an Array that holds containers is a node of the tree; an Array of scalars is one value.
		const Array array = p_node;
		for (const Variant &item : array) {
			if (item.get_type() == Variant::DICTIONARY || item.get_type() == Variant::ARRAY) {
				return NODE_KIND_INDEXED;
			}
		}
	}
	return NODE_KIND_VALUE;
}

int DataTreeAdapter::_get_child_count(const Variant &p_node) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		return Dictionary(p_node).size();
	}
	if (p_node.get_type() == Variant::ARRAY) {
		return Array(p_node).size();
	}
	return 0;
}

void DataTreeAdapter::_get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		int index = 0;
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			if (index >= p_end) {
				break;
			}
			if (index >= p_from) {
				r_entries.push_back(_make_entry(String(kv.key), kv.value, p_depth));
			}
			index++;
		}
	} else if (p_node.get_type() == Variant::ARRAY) {
		const Array array = p_node;
		for (int i = p_from; i < MIN(p_end, array.size()); i++) {
			r_entries.push_back(_make_entry(itos(i), array[i], p_depth));
		}
	}
}

bool DataTreeAdapter::_get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		Variant key;
		if (!find_key(dictionary, p_segment, key)) {
			return false;
		}
		r_child = dictionary[key];
		return true;
	}
	if (p_node.get_type() == Variant::ARRAY) {
		const Array array = p_node;
		const int index = _data_tree_adapter_index_of(p_segment, array.size());
		if (index < 0) {
			return false;
		}
		r_child = array[index];
		return true;
	}
	return false;
}

DataTreeAdapter::NodeKind DataTreeAdapter::_get_kind_at(const Variant &p_node, bool p_root) const {
	const NodeKind kind = _get_kind(p_node);
	// A root Array of scalars still lists its items (one value would hide the whole file).
	return p_root && kind == NODE_KIND_VALUE && p_node.get_type() == Variant::ARRAY ? NODE_KIND_INDEXED : kind;
}

Variant DataTreeAdapter::_new_container(NodeKind p_kind) {
	return p_kind == NODE_KIND_INDEXED ? Variant(Array()) : Variant(Dictionary());
}

bool DataTreeAdapter::_resolve(const PackedStringArray &p_path, Variant &r_node) const {
	Variant node = _get_root();
	bool root = true;
	for (const String &segment : p_path) {
		Variant child;
		if (_get_kind_at(node, root) == NODE_KIND_VALUE || !_get_child(node, segment, child)) {
			return false;
		}
		node = child;
		root = false;
	}
	r_node = node;
	return true;
}

bool DataTreeAdapter::get_entry(const PackedStringArray &p_path, Entry &r_entry) const {
	Variant node;
	if (!_resolve(p_path, node)) {
		return false;
	}
	r_entry = _make_entry(p_path.is_empty() ? String() : p_path[p_path.size() - 1], node, p_path.size());
	if (p_path.is_empty() && r_entry.kind != _get_kind_at(node, true)) {
		r_entry.kind = NODE_KIND_INDEXED;
		r_entry.child_count = _get_child_count(node);
	}
	return true;
}

DataTreeAdapter::NodeKind DataTreeAdapter::get_kind(const PackedStringArray &p_path) const {
	Variant node;
	return _resolve(p_path, node) ? _get_kind_at(node, p_path.is_empty()) : NODE_KIND_VALUE;
}

int DataTreeAdapter::get_child_count(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node) || _get_kind_at(node, p_path.is_empty()) == NODE_KIND_VALUE) {
		return 0;
	}
	return _get_child_count(node);
}

void DataTreeAdapter::get_children(const PackedStringArray &p_path, int p_from, int p_count, LocalVector<Entry> &r_entries) const {
	Variant node;
	if (!_resolve(p_path, node) || _get_kind_at(node, p_path.is_empty()) == NODE_KIND_VALUE) {
		return;
	}
	const int total = _get_child_count(node);
	const int end = p_count < 0 ? total : MIN(total, p_from + p_count);
	if (p_from < 0 || p_from >= end) {
		return;
	}
	_get_children(node, p_path.size() + 1, p_from, end, r_entries);
}

Variant DataTreeAdapter::get_value(const PackedStringArray &p_path) const {
	Variant node;
	return _resolve(p_path, node) ? _get_node_value(node) : Variant();
}

void DataTreeAdapter::_find_in(const Variant &p_node, const String &p_query, int p_max, PackedStringArray &r_path, Vector<PackedStringArray> &r_paths) const {
	LocalVector<Entry> entries;
	_get_children(p_node, r_path.size() + 1, 0, _get_child_count(p_node), entries);
	for (const Entry &entry : entries) {
		if (r_paths.size() >= p_max) {
			return;
		}
		r_path.push_back(entry.segment);
		// Only values: containers show their size.
		if (entry.key.findn(p_query) != -1 || (entry.kind == NODE_KIND_VALUE && entry.value.findn(p_query) != -1)) {
			r_paths.push_back(r_path);
		}
		if (entry.child_count > 0) {
			_find_in(entry.data, p_query, p_max, r_path, r_paths);
		}
		r_path.resize(r_path.size() - 1);
	}
}

Vector<PackedStringArray> DataTreeAdapter::find(const String &p_query, int p_max) const {
	Vector<PackedStringArray> paths;
	const Variant root = _get_root();
	if (!p_query.is_empty() && p_max > 0 && _get_kind_at(root, true) != NODE_KIND_VALUE) {
		PackedStringArray path;
		_find_in(root, p_query, p_max, path, paths);
	}
	return paths;
}

bool DataTreeAdapter::is_plain_name(const String &p_segment) {
	if (p_segment.is_empty() || is_digit(p_segment[0])) {
		return false;
	}
	for (int i = 0; i < p_segment.length(); i++) {
		const char32_t c = p_segment[i];
		if (!is_ascii_alphanumeric_char(c) && c != U'_' && c != U'-') {
			return false;
		}
	}
	return true;
}

String DataTreeAdapter::format_path(const PackedStringArray &p_path) const {
	// JSON and YAML (#824, decision of 2026-12-15): `stats.knight`, `stats[0]`; a key that is no plain name: `stats["a.b"]`.
	String text;
	Variant node = _get_root();
	for (const String &segment : p_path) {
		if (node.get_type() == Variant::ARRAY) {
			text += "[" + segment + "]";
		} else if (is_plain_name(segment)) {
			text += (text.is_empty() ? "" : ".") + segment;
		} else {
			text += "[\"" + segment.c_escape() + "\"]";
		}
		Variant child;
		node = _get_child(node, segment, child) ? child : Variant();
	}
	return text;
}

Error DataTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Variant parent;
	if (p_path.is_empty() || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	const String segment = p_path[p_path.size() - 1];
	if (parent.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = parent;
		Variant key;
		if (!find_key(dictionary, segment, key)) {
			return ERR_DOES_NOT_EXIST;
		}
		dictionary[key] = p_value;
	} else if (parent.get_type() == Variant::ARRAY) {
		Array array = parent;
		const int index = _data_tree_adapter_index_of(segment, array.size());
		if (index < 0) {
			return ERR_DOES_NOT_EXIST;
		}
		array[index] = p_value;
	} else {
		return ERR_DOES_NOT_EXIST;
	}
	_commit();
	return OK;
}

Error DataTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	Variant node;
	if (!_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	const NodeKind kind = _get_kind(node);
	if (node.get_type() == Variant::DICTIONARY && kind != NODE_KIND_VALUE) {
		Dictionary dictionary = node;
		if (kind == NODE_KIND_INDEXED) {
			dictionary[itos(dictionary.size())] = p_value;
		} else {
			Variant key;
			if (p_key.is_empty()) {
				return ERR_INVALID_PARAMETER;
			}
			if (find_key(dictionary, p_key, key)) {
				return ERR_ALREADY_EXISTS;
			}
			dictionary[p_key] = p_value;
		}
	} else if (node.get_type() == Variant::ARRAY) {
		Array array = node;
		array.push_back(p_value);
	} else {
		return ERR_INVALID_PARAMETER;
	}
	_commit();
	return OK;
}

Error DataTreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	if (p_kind == NODE_KIND_VALUE) {
		return ERR_INVALID_PARAMETER;
	}
	return add_value(p_path, p_key, _new_container(p_kind));
}

Error DataTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	Variant parent;
	if (p_path.is_empty() || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_key.is_empty() || parent.get_type() != Variant::DICTIONARY || _get_kind(parent) != NODE_KIND_NAMED) {
		return ERR_INVALID_PARAMETER;
	}
	Dictionary dictionary = parent;
	Variant key;
	Variant existing;
	if (!find_key(dictionary, p_path[p_path.size() - 1], key)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (find_key(dictionary, p_key, existing)) {
		return existing == key ? OK : ERR_ALREADY_EXISTS;
	}
	// In place, so the order of the keys stays.
	const Dictionary old = dictionary.duplicate();
	dictionary.clear();
	for (const KeyValue<Variant, Variant> &kv : old) {
		dictionary[kv.key == key ? Variant(p_key) : kv.key] = kv.value;
	}
	_commit();
	return OK;
}

Error DataTreeAdapter::remove(const PackedStringArray &p_path) {
	Variant parent;
	if (p_path.is_empty() || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	const String segment = p_path[p_path.size() - 1];
	if (parent.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = parent;
		Variant key;
		if (!find_key(dictionary, segment, key)) {
			return ERR_DOES_NOT_EXIST;
		}
		if (_get_kind(parent) == NODE_KIND_INDEXED) {
			Vector<Variant> values = get_list_values(dictionary);
			values.remove_at(NumberText::to_int(segment));
			renumber(dictionary, values);
		} else {
			dictionary.erase(key);
		}
	} else if (parent.get_type() == Variant::ARRAY) {
		Array array = parent;
		const int index = _data_tree_adapter_index_of(segment, array.size());
		if (index < 0) {
			return ERR_DOES_NOT_EXIST;
		}
		array.remove_at(index);
	} else {
		return ERR_DOES_NOT_EXIST;
	}
	_commit();
	return OK;
}

Error DataTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	Variant parent;
	if (p_path.is_empty() || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	const String segment = p_path[p_path.size() - 1];
	if (parent.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = parent;
		Variant key;
		if (!find_key(dictionary, segment, key)) {
			return ERR_DOES_NOT_EXIST;
		}
		if (_get_kind(parent) == NODE_KIND_INDEXED) {
			Vector<Variant> values = get_list_values(dictionary);
			const Variant item = values[NumberText::to_int(segment)];
			values.remove_at(NumberText::to_int(segment));
			values.insert(CLAMP(p_index, 0, values.size()), item);
			renumber(dictionary, values);
		} else {
			Array keys = dictionary.keys();
			keys.erase(key);
			keys.insert(CLAMP(p_index, 0, keys.size()), key);
			const Dictionary old = dictionary.duplicate();
			dictionary.clear();
			for (const Variant &each_key : keys) {
				dictionary[each_key] = old[each_key];
			}
		}
	} else if (parent.get_type() == Variant::ARRAY) {
		Array array = parent;
		const int index = _data_tree_adapter_index_of(segment, array.size());
		if (index < 0) {
			return ERR_DOES_NOT_EXIST;
		}
		const Variant item = array[index];
		array.remove_at(index);
		array.insert(CLAMP(p_index, 0, array.size()), item);
	} else {
		return ERR_DOES_NOT_EXIST;
	}
	_commit();
	return OK;
}

Variant DataTreeAdapter::_get_data(const Variant &p_node) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		if (_get_kind(p_node) == NODE_KIND_INDEXED) {
			Array list;
			for (const Variant &item : get_list_values(dictionary)) {
				list.push_back(_get_data(item));
			}
			return list;
		}
		Dictionary copy;
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			copy[kv.key] = _get_data(kv.value);
		}
		return copy;
	}
	if (p_node.get_type() == Variant::ARRAY) {
		Array copy;
		for (const Variant &item : Array(p_node)) {
			copy.push_back(_get_data(item));
		}
		return copy;
	}
	return p_node;
}

Error DataTreeAdapter::_set_root(const Variant &p_data) {
	if (TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		format->set_data(p_data); // Emits `changed`.
		return OK;
	}
	return ERR_UNAVAILABLE;
}

// Text-preserving edits (#477, #577)

bool DataTreeAdapter::_is_same_data(const Variant &p_a, const Variant &p_b) const {
	const Variant::Type a_type = p_a.get_type();
	const Variant::Type b_type = p_b.get_type();
	if ((a_type == Variant::INT || a_type == Variant::FLOAT) && (b_type == Variant::INT || b_type == Variant::FLOAT)) {
		return double(p_a) == double(p_b);
	}
	if (a_type != b_type) {
		return false;
	}
	if (a_type == Variant::DICTIONARY) {
		const Dictionary a = p_a;
		const Dictionary b = p_b;
		if (a.size() != b.size()) {
			return false;
		}
		const Array a_keys = a.keys();
		const Array b_keys = b.keys();
		for (int i = 0; i < a_keys.size(); i++) {
			if (a_keys[i] != b_keys[i] || !_is_same_data(a[a_keys[i]], b[b_keys[i]])) { // The order of the keys is part of the text.
				return false;
			}
		}
		return true;
	}
	if (a_type == Variant::ARRAY) {
		const Array a = p_a;
		const Array b = p_b;
		if (a.size() != b.size()) {
			return false;
		}
		for (int i = 0; i < a.size(); i++) {
			if (!_is_same_data(a[i], b[i])) {
				return false;
			}
		}
		return true;
	}
	return p_a == p_b;
}

Error DataTreeAdapter::_refuse(const String &p_reason, Error p_error) {
	refusal = p_reason;
	return p_error;
}

String DataTreeAdapter::take_refusal() {
	const String reason = refusal;
	refusal = String();
	return reason;
}

bool DataTreeAdapter::_patch_value(const String &p_text, const Vector<Vector2i> &p_spans, const String &p_value_text, String &r_text) const {
	if (p_text.length() > MAX_PATCH_SIZE || p_value_text.contains_char('\n')) {
		return false;
	}
	// Every span is a parse of the whole text: at least MAX_VALUE_SPANS tries, more for a small text (a long list of elements).
	const int tries = MAX(MAX_VALUE_SPANS, int(MAX_PATCH_SIZE * 8 / MAX(p_text.length(), 1)));
	for (int i = 0; i < MIN(p_spans.size(), tries); i++) {
		const Vector2i span = p_spans[i];
		const String text = p_text.substr(0, span.x) + p_value_text + p_text.substr(span.y);
		if (_reads_as_edited(text)) {
			r_text = text;
			return true;
		}
	}
	return false;
}

// The last name of a YAML or TOML key text (`"a b"`, `a.b` in TOML), unquoted.
static String _data_tree_adapter_key_name(const String &p_key, bool p_toml) {
	String key = p_key.strip_edges();
	if (p_toml) {
		char32_t quote = 0;
		int last_dot = -1;
		for (int i = 0; i < key.length(); i++) {
			if (quote == 0 && (key[i] == '"' || key[i] == '\'')) {
				quote = key[i];
			} else if (quote != 0 && key[i] == quote) {
				quote = 0;
			} else if (quote == 0 && key[i] == '.') {
				last_dot = i;
			}
		}
		key = key.substr(last_dot + 1).strip_edges();
	}
	if (key.length() >= 2 && (key[0] == '"' || key[0] == '\'') && key[key.length() - 1] == key[0]) {
		key = key.substr(1, key.length() - 2);
		return key.contains_char('\\') ? key.c_unescape() : key;
	}
	return key;
}

void DataTreeAdapter::_find_key_value_spans(const String &p_text, const String &p_key, bool p_toml, int p_from_line, int p_to_line, Vector<Vector2i> &r_spans) {
	int line = 0;
	for (int start = 0; start <= p_text.length() && (p_to_line < 0 || line <= p_to_line); line++) {
		int end = p_text.find_char('\n', start);
		end = end < 0 ? p_text.length() : end;
		if (line >= p_from_line) {
			int at = start;
			while (at < end && (p_text[at] == ' ' || p_text[at] == '\t')) {
				at++;
			}
			while (!p_toml && at + 1 < end && p_text[at] == '-' && p_text[at + 1] == ' ') { // A YAML list item: `- key: value`.
				at += 2;
				while (at < end && p_text[at] == ' ') {
					at++;
				}
			}
			// The separator outside quotes: `:` followed by a space or the end (YAML), `=` (TOML).
			char32_t quote = 0;
			int separator = -1;
			for (int i = at; i < end && separator < 0; i++) {
				const char32_t c = p_text[i];
				if (quote == 0 && (c == '"' || c == '\'')) {
					quote = c;
				} else if (quote != 0 && c == quote) {
					quote = 0;
				} else if (quote == 0 && (c == '#' || (p_toml && c == '['))) {
					break;
				} else if (quote == 0 && (p_toml ? c == '=' : (c == ':' && (i + 1 == end || p_text[i + 1] == ' ' || p_text[i + 1] == '\r')))) {
					separator = i;
				}
			}
			if (separator > at && _data_tree_adapter_key_name(p_text.substr(at, separator - at), p_toml) == p_key) {
				int from = separator + 1;
				while (from < end && (p_text[from] == ' ' || p_text[from] == '\t')) {
					from++;
				}
				// The value ends before a comment (`#` after a space, outside quotes and brackets) or the line end.
				int to = from;
				quote = 0;
				int depth = 0;
				for (int i = from; i < end; i++) {
					const char32_t c = p_text[i];
					if (quote != 0) {
						if (c == '\\' && quote == '"') {
							i++;
						} else if (c == quote) {
							quote = 0;
						}
					} else if (c == '"' || c == '\'') {
						quote = c;
					} else if (c == '[' || c == '{') {
						depth++;
					} else if (c == ']' || c == '}') {
						depth--;
					} else if (c == '#' && depth <= 0 && i > from && (p_text[i - 1] == ' ' || p_text[i - 1] == '\t')) {
						break;
					}
					if (c != ' ' && c != '\t' && c != '\r') {
						to = i + 1;
					}
				}
				if (to > from) {
					r_spans.push_back(Vector2i(from, to));
				}
			}
		}
		start = end + 1;
	}
}

void DataTreeAdapter::_emit_changed() {
	if (resource.is_valid()) {
		resource->emit_changed();
	}
}

bool DataTreeAdapter::_begin_patch(String &r_text) {
	if (batch_depth > 0 && batch_failed) {
		return false;
	}
	r_text = batch_depth > 0 && !batch_text.is_empty() ? batch_text : _get_kept_text();
	if (r_text.is_empty()) {
		return false;
	}
	patch.had_text = true;
	if (r_text.length() > MAX_PATCH_SIZE) {
		_fail_patch(); // Too big to patch: the text is dropped, before anything is located.
		return false;
	}
	return true;
}

int DataTreeAdapter::_splice(String &r_text, int p_from, int p_to, const String &p_text) {
	String inserted = p_text;
	if (r_text.contains("\r\n")) {
		inserted = inserted.replace("\r\n", "\n").replace("\n", "\r\n"); // New lines use the line ending of the file.
	}
	r_text = r_text.substr(0, p_from) + inserted + r_text.substr(p_to);
	return inserted.length();
}

void DataTreeAdapter::_stage_patch(const String &p_text, int p_from, int p_to, const Variant &p_fragment) {
	patch.text = p_text;
	patch.from = p_from;
	patch.to = p_to;
	patch.fragment = p_fragment;
	patch.staged = true;
}

void DataTreeAdapter::_fail_patch() {
	patch.failed = true;
}

void DataTreeAdapter::_clear_patch() {
	patch = Patch();
}

bool DataTreeAdapter::_verify_patch(const String &p_text, int p_from, int p_to, const Variant &p_fragment) const {
	if (p_text.length() > MAX_PATCH_SIZE) {
		return false;
	}
	Variant parsed;
	if (p_from < 0 || p_text.length() <= WHOLE_VERIFY_SIZE) {
		return _parse_text(p_text, parsed) && _is_same_data(parsed, _get_root());
	}
	// Above 256 KiB only the changed part is parsed (the tests compare a whole parse at every size).
	return _parse_fragment(p_text.substr(p_from, p_to - p_from), parsed) && _is_same_data(parsed, p_fragment);
}

void DataTreeAdapter::_set_lost_notice() {
	text_notice = TTR("This edit could not keep the text of the file: comments and formatting will be rewritten on save.");
}

void DataTreeAdapter::_flush_edit(bool p_ok, const String &p_text, bool p_had_text) {
	if (p_ok) {
		_set_kept_text(p_text);
	} else {
		_drop_kept_text();
		if (p_had_text) {
			_set_lost_notice();
		}
	}
	_emit_changed();
}

void DataTreeAdapter::_finish_edit() {
	if (batch_depth > 0) {
		// One verify at the end of the batch: the staged text is the text the next edit patches.
		batch_had_text = batch_had_text || patch.had_text;
		if (patch.staged && !patch.failed) {
			batch_text = patch.text;
		} else if (patch.had_text) {
			batch_failed = true;
		}
		batch_dirty = true;
		patch = Patch();
		return;
	}
	const bool ok = patch.had_text && patch.staged && !patch.failed && _verify_patch(patch.text, patch.from, patch.to, patch.fragment);
	const String text = patch.text;
	const bool had_text = patch.had_text;
	patch = Patch();
	_flush_edit(ok, text, had_text);
}

void DataTreeAdapter::begin_batch() {
	batch_depth++;
}

void DataTreeAdapter::end_batch() {
	ERR_FAIL_COND(batch_depth == 0);
	if (--batch_depth > 0 || !batch_dirty) {
		return;
	}
	const bool ok = batch_had_text && !batch_failed && !batch_text.is_empty() && _verify_patch(batch_text, -1, -1, Variant());
	const String text = batch_text;
	const bool had_text = batch_had_text;
	batch_dirty = batch_failed = batch_had_text = false;
	batch_text = String();
	_flush_edit(ok, text, had_text);
}

Variant DataTreeAdapter::get_container(const PackedStringArray &p_path) const {
	Variant node;
	return _resolve(p_path, node) ? _get_data(node) : Variant();
}

// Text of a key in the kept text of a YAML or TOML file (#481, #477, #581): the encoder writes the whole file again, so
// an edit of a container would lose every comment. Only the lines of the key that holds the edited container are
// replaced, the rest of the text stays as it is. Comments inside that key are lost (the encoder does not write them).
static bool _data_tree_adapter_is_yaml_key_line(const String &p_line, const String &p_key) {
	if (p_line.is_empty() || p_line[0] == ' ' || p_line[0] == '\t' || p_line[0] == '#' || p_line[0] == '-') {
		return false;
	}
	String name;
	int colon = -1;
	if (p_line[0] == '"' || p_line[0] == '\'') {
		const int close = p_line.find_char(p_line[0], 1);
		if (close < 0) {
			return false;
		}
		name = p_line.substr(1, close - 1);
		colon = close + 1;
		while (colon < p_line.length() && p_line[colon] == ' ') {
			colon++;
		}
		if (colon >= p_line.length() || p_line[colon] != ':') {
			return false;
		}
	} else {
		for (int idx = 0; idx < p_line.length(); idx++) {
			if (p_line[idx] == ':' && (idx + 1 == p_line.length() || p_line[idx + 1] == ' ' || p_line[idx + 1] == '\r')) {
				colon = idx;
				break;
			}
		}
		if (colon < 0) {
			return false;
		}
		name = p_line.substr(0, colon).strip_edges();
	}
	return name == p_key;
}

// The first segment of a TOML header line ("[[items.sub]]" is "items"), or an empty String for any other line.
static String _data_tree_adapter_get_toml_header(const String &p_line, bool &r_is_header) {
	const String line = p_line.strip_edges();
	r_is_header = line.begins_with("[");
	if (!r_is_header) {
		return String();
	}
	String inner = line.trim_prefix("[").trim_prefix("[").strip_edges();
	if (inner.begins_with("\"") || inner.begins_with("'")) {
		const int close = inner.find_char(inner[0], 1);
		return close < 0 ? String() : inner.substr(1, close - 1);
	}
	const int end = MIN(inner.find_char('.') < 0 ? inner.length() : inner.find_char('.'), inner.find_char(']') < 0 ? inner.length() : inner.find_char(']'));
	return inner.substr(0, end).strip_edges();
}

static bool _data_tree_adapter_is_blank_or_comment(const String &p_line) {
	const String line = p_line.strip_edges();
	return line.is_empty() || line.begins_with("#");
}

// Sets the container at p_path[p_index..] inside p_node (shared, not copied): a Dictionary key or an Array index.
static bool _data_tree_adapter_set_nested(const Variant &p_node, const PackedStringArray &p_path, int p_index, const Variant &p_value) {
	const String &segment = p_path[p_index];
	const bool last = p_index == p_path.size() - 1;
	if (p_node.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_node;
		for (const KeyValue<Variant, Variant> &kv : dictionary) {
			if (String(kv.key) == segment) {
				if (last) {
					dictionary[kv.key] = p_value;
					return true;
				}
				return _data_tree_adapter_set_nested(kv.value, p_path, p_index + 1, p_value);
			}
		}
		return false;
	}
	if (p_node.get_type() == Variant::ARRAY && segment.is_valid_int()) {
		Array array = p_node;
		const int index = _data_tree_adapter_index_of(segment, array.size());
		if (index < 0) {
			return false;
		}
		if (last) {
			array[index] = p_value;
			return true;
		}
		return _data_tree_adapter_set_nested(array[index], p_path, p_index + 1, p_value);
	}
	return false;
}

// Leading spaces of a YAML line.
static int _data_tree_adapter_get_yaml_indent(const String &p_line) {
	int indent = 0;
	while (indent < p_line.length() && p_line[indent] == ' ') {
		indent++;
	}
	return indent;
}

// The value at the keys of p_path[0..p_count) inside p_node, or false when one is missing.
static bool _data_tree_adapter_get_nested(const Variant &p_node, const PackedStringArray &p_path, int p_count, Variant &r_value) {
	Variant node = p_node;
	for (int idx = 0; idx < p_count; idx++) {
		if (node.get_type() != Variant::DICTIONARY) {
			return false;
		}
		bool found = false;
		for (const KeyValue<Variant, Variant> &kv : Dictionary(node)) {
			if (String(kv.key) == p_path[idx]) {
				node = kv.value;
				found = true;
				break;
			}
		}
		if (!found) {
			return false;
		}
	}
	r_value = node;
	return true;
}

// True when the lines of the key that holds `p_path` were replaced and the result parses to the expected data; false
// changes nothing. YAML: the deepest key of the path written as a block key line (`root:` then `  sub:`), so only that
// key's block changes; TOML: the tables of the top-level key. r_formatting_lost is set when the replaced lines held a
// comment or more blank lines than the new ones (the encoder writes no comments).
static bool _data_tree_adapter_splice_text(TextDataFile *p_format, const PackedStringArray &p_path, const Variant &p_container, bool &r_formatting_lost) {
	const String key = p_path[0];
	const String class_name = p_format->get_class();
	const bool yaml = class_name == "YAML";
	if ((!yaml && class_name != "TOML") || p_format->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	const String text = p_format->get_parsed_text();
	Dictionary expected = Dictionary(p_format->get_data()).duplicate(true);
	if (text.is_empty() || !_data_tree_adapter_set_nested(expected, p_path, 0, p_container)) {
		return false;
	}
	const Vector<String> lines = text.split("\n", true);
	int first = -1;
	int last = -1;
	int depth = 1; // Segments of p_path whose block is replaced.
	int key_indent = 0;
	if (yaml) {
		int indent = 0;
		int scope_from = 0;
		int scope_to = lines.size() - 1;
		for (int level = 0; level < p_path.size(); level++) {
			int found = -1;
			for (int idx = scope_from; idx <= scope_to && found < 0; idx++) {
				const String &line = lines[idx];
				if (_data_tree_adapter_get_yaml_indent(line) == indent && _data_tree_adapter_is_yaml_key_line(line.substr(indent), p_path[level])) {
					found = idx;
				}
			}
			if (found < 0) {
				break;
			}
			// The block: deeper lines, blank and comment lines, and a block sequence at the indent of the key.
			int block_last = found;
			for (int idx = found + 1; idx <= scope_to; idx++) {
				const String &line = lines[idx];
				const String rest = line.substr(indent);
				if (line.strip_edges().is_empty() || line.strip_edges().begins_with("#") || _data_tree_adapter_get_yaml_indent(line) > indent || (_data_tree_adapter_get_yaml_indent(line) == indent && (rest == "-" || rest.begins_with("- ") || rest.begins_with("-\r")))) {
					block_last = idx;
				} else {
					break;
				}
			}
			first = found;
			last = block_last;
			depth = level + 1;
			key_indent = indent;
			// The keys of the next level: the indent of the first line with content in the block.
			int child_indent = -1;
			for (int idx = found + 1; idx <= block_last && child_indent < 0; idx++) {
				if (!_data_tree_adapter_is_blank_or_comment(lines[idx])) {
					child_indent = _data_tree_adapter_get_yaml_indent(lines[idx]);
				}
			}
			if (child_indent <= indent) {
				break; // A value on the key line or a sequence: no deeper key line.
			}
			indent = child_indent;
			scope_from = found + 1;
			scope_to = block_last;
		}
		if (first < 0) {
			return false;
		}
	} else {
		bool in_block = false;
		for (int idx = 0; idx < lines.size(); idx++) {
			bool is_header = false;
			const String name = _data_tree_adapter_get_toml_header(lines[idx], is_header);
			if (is_header && name == key) {
				if (first >= 0 && !in_block) {
					return false; // The tables of the key are not together.
				}
				first = first < 0 ? idx : first;
				in_block = true;
			} else if (is_header) {
				in_block = false;
			}
			if (in_block) {
				last = idx;
			}
		}
		if (first < 0) {
			// A key before the first header, on one line.
			for (int idx = 0; idx < lines.size(); idx++) {
				const bool is_header = lines[idx].strip_edges().begins_with("[");
				const String line = lines[idx].strip_edges();
				if (is_header) {
					break;
				}
				if (line.begins_with(key) && line.substr(key.length()).strip_edges().begins_with("=")) {
					first = last = idx;
					break;
				}
			}
			if (first < 0) {
				return false;
			}
		}
	}
	// Comments and blank lines after the key belong to what follows.
	while (last > first && _data_tree_adapter_is_blank_or_comment(lines[last])) {
		last--;
	}
	Variant value;
	if (!_data_tree_adapter_get_nested(expected, p_path, depth, value)) {
		return false;
	}
	Ref<TextDataFile> encoder = p_format->duplicate(); // Keeps the text options of the format.
	ERR_FAIL_COND_V(encoder.is_null(), false);
	Dictionary single;
	single[p_path[depth - 1]] = value;
	encoder->set_data(single);
	const String node_text = encoder->encode_to_text();
	if (node_text.strip_edges().is_empty()) {
		return false;
	}
	PackedStringArray result;
	for (int idx = 0; idx < first; idx++) {
		result.push_back(lines[idx]);
	}
	const String prefix = String(" ").repeat(key_indent);
	int new_blank_count = 0;
	for (const String &line : node_text.trim_suffix("\n").split("\n", true)) {
		new_blank_count += line.strip_edges().is_empty() ? 1 : 0;
		result.push_back(line.strip_edges().is_empty() ? line : prefix + line);
	}
	for (int idx = last + 1; idx < lines.size(); idx++) {
		result.push_back(lines[idx]);
	}
	const String new_text = String("\n").join(result);
	// Only a result that reads back as exactly the edited data is used.
	Ref<TextDataFile> checker = p_format->duplicate();
	ERR_FAIL_COND_V(checker.is_null(), false);
	if (checker->parse(new_text) != OK || Variant(checker->get_data()) != Variant(expected)) {
		return false;
	}
	int old_blank_count = 0;
	for (int idx = first; idx <= last; idx++) {
		old_blank_count += lines[idx].strip_edges().is_empty() ? 1 : 0;
		if (lines[idx].contains("#")) { // Also a '#' in a string: the notice errs on the side of telling.
			r_formatting_lost = true;
		}
	}
	r_formatting_lost = r_formatting_lost || old_blank_count > new_blank_count;
	p_format->parse(new_text, true);
	p_format->emit_changed();
	return true;
}

Error DataTreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr());
	if (p_path.is_empty()) {
		// The data as a whole is encoded again (TOML, a root table of mixed rows): its comments are gone (#477, #729).
		const String text_before = format ? format->get_parsed_text() : String();
		const Error err = _set_root(p_data);
		if (err == OK && !text_before.is_empty() && format->get_parsed_text() != text_before) {
			_set_lost_notice();
		}
		return err;
	}
	bool formatting_lost = false;
	if (format && _data_tree_adapter_splice_text(format, p_path, p_data, formatting_lost)) {
		if (formatting_lost) {
			_set_lost_notice();
		}
		return OK;
	}
	return set_value(p_path, p_data);
}

// JSONTreeAdapter

// Locators for the kept text. They scan with the token rules of JSON (strings with escapes, brackets, the rest of a
// value up to a separator) and build no tree: an entry is a range of the text.
struct JSONTreeMember {
	int from = 0; // The entry: the key (objects) or the value.
	int to = 0;
	int key_from = -1;
	int key_to = -1;
	int val_from = 0;
	int val_to = 0;
};

struct JSONTreeContainer {
	int open = 0;
	int close = 0;
	bool object = false;
	LocalVector<JSONTreeMember> members;
};

static int _json_tree_skip(const char32_t *p_text, int p_length, int p_at) {
	while (p_at < p_length && (p_text[p_at] <= 32 || p_text[p_at] == 0xFEFF)) {
		p_at++;
	}
	return p_at;
}

// The index after the string that starts at p_at, -1 if it is not closed.
static int _json_tree_string_end(const char32_t *p_text, int p_length, int p_at) {
	for (p_at++; p_at < p_length; p_at++) {
		if (p_text[p_at] == '\\') {
			p_at++;
		} else if (p_text[p_at] == '"') {
			return p_at + 1;
		}
	}
	return -1;
}

// The index after the value that starts at p_at, -1 if there is none.
static int _json_tree_value_end(const char32_t *p_text, int p_length, int p_at) {
	if (p_at >= p_length) {
		return -1;
	}
	if (p_text[p_at] == '"') {
		return _json_tree_string_end(p_text, p_length, p_at);
	}
	if (p_text[p_at] == '{' || p_text[p_at] == '[') {
		int depth = 0;
		while (p_at < p_length) {
			const char32_t c = p_text[p_at];
			if (c == '"') {
				p_at = _json_tree_string_end(p_text, p_length, p_at);
				if (p_at < 0) {
					return -1;
				}
				continue;
			}
			if (c == '{' || c == '[') {
				depth++;
			} else if ((c == '}' || c == ']') && --depth == 0) {
				return p_at + 1;
			}
			p_at++;
		}
		return -1;
	}
	const int start = p_at;
	while (p_at < p_length && p_text[p_at] > 32 && p_text[p_at] != ',' && p_text[p_at] != ']' && p_text[p_at] != '}' && p_text[p_at] != ':') {
		p_at++;
	}
	return p_at > start ? p_at : -1;
}

// The members of the object or array that opens at p_open.
static bool _json_tree_scan(const char32_t *p_text, int p_length, int p_open, JSONTreeContainer &r_container) {
	r_container.open = p_open;
	r_container.object = p_text[p_open] == '{';
	r_container.members.clear();
	const char32_t closer = r_container.object ? '}' : ']';
	int at = p_open + 1;
	while (true) {
		at = _json_tree_skip(p_text, p_length, at);
		if (at >= p_length) {
			return false;
		}
		if (p_text[at] == closer) {
			r_container.close = at;
			return true;
		}
		JSONTreeMember member;
		member.from = at;
		if (r_container.object) {
			if (p_text[at] != '"') {
				return false;
			}
			member.key_from = at;
			member.key_to = _json_tree_string_end(p_text, p_length, at);
			if (member.key_to < 0) {
				return false;
			}
			at = _json_tree_skip(p_text, p_length, member.key_to);
			if (at >= p_length || p_text[at] != ':') {
				return false;
			}
			at = _json_tree_skip(p_text, p_length, at + 1);
		}
		member.val_from = at;
		member.val_to = _json_tree_value_end(p_text, p_length, at);
		if (member.val_to < 0) {
			return false;
		}
		member.to = member.val_to;
		r_container.members.push_back(member);
		at = _json_tree_skip(p_text, p_length, member.val_to);
		if (at < p_length && p_text[at] == ',') {
			at++;
		} else if (at >= p_length || p_text[at] != closer) {
			return false;
		}
	}
}

struct JSONTreeLocation {
	JSONTreeMember member; // The node of the path (the root value for an empty path).
	JSONTreeContainer parent; // The container of the node, if it has one.
	int index = -1; // The node in parent.members.
};

static String _json_tree_key_of(const String &p_text, const JSONTreeMember &p_member) {
	const String raw = p_text.substr(p_member.key_from + 1, p_member.key_to - p_member.key_from - 2);
	return raw.contains_char('\\') ? String(JSON::parse_string(p_text.substr(p_member.key_from, p_member.key_to - p_member.key_from))) : raw;
}

// The node of p_path; of repeated keys the last, as the reader keeps it.
static bool _json_tree_locate(const String &p_text, const PackedStringArray &p_path, JSONTreeLocation &r_location) {
	const char32_t *text = p_text.ptr();
	const int length = p_text.length();
	const int start = _json_tree_skip(text, length, 0);
	JSONTreeMember &member = r_location.member;
	member.val_from = member.from = start;
	member.val_to = member.to = _json_tree_value_end(text, length, start);
	if (member.val_to < 0) {
		return false;
	}
	for (const String &segment : p_path) {
		if (text[member.val_from] != '{' && text[member.val_from] != '[') {
			return false;
		}
		JSONTreeContainer container;
		if (!_json_tree_scan(text, length, member.val_from, container)) {
			return false;
		}
		int index = -1;
		if (container.object) {
			for (int i = (int)container.members.size() - 1; i >= 0 && index < 0; i--) {
				index = _json_tree_key_of(p_text, container.members[i]) == segment ? i : -1;
			}
		} else {
			index = _data_tree_adapter_index_of(segment, container.members.size());
		}
		if (index < 0) {
			return false;
		}
		member = container.members[index];
		r_location.index = index;
		r_location.parent = container;
	}
	return true;
}

static String _json_tree_line_indent(const String &p_text, int p_at) {
	int start = p_at;
	while (start > 0 && p_text[start - 1] != '\n') {
		start--;
	}
	int end = start;
	while (end < p_at && (p_text[end] == ' ' || p_text[end] == '\t')) {
		end++;
	}
	return p_text.substr(start, end - start);
}

// The indentation of the first indented line; empty for a file on one line.
static String _json_tree_indent_unit(const String &p_text) {
	const int length = p_text.length();
	int at = p_text.find_char('\n');
	while (at >= 0 && at + 1 < length) {
		int end = at + 1;
		while (end < length && (p_text[end] == ' ' || p_text[end] == '\t')) {
			end++;
		}
		if (end > at + 1 && p_text[end] != '\r' && p_text[end] != '\n') {
			return p_text.substr(at + 1, end - at - 1);
		}
		at = p_text.find_char('\n', at + 1);
	}
	return String();
}

static String _json_tree_value_text(const Variant &p_value, const String &p_unit, const String &p_indent) {
	const String text = JSON::stringify(p_value, p_unit, false, true);
	return p_indent.is_empty() ? text : text.replace("\n", "\n" + p_indent);
}

// Whether a value holds an infinity or a NaN, also inside arrays and dictionaries.
static bool _json_tree_has_non_finite(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return !Math::is_finite(double(p_value));
		case Variant::ARRAY: {
			const Array array = p_value;
			for (const Variant &element : array) {
				if (_json_tree_has_non_finite(element)) {
					return true;
				}
			}
			return false;
		}
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			for (const KeyValue<Variant, Variant> &kv : dictionary) {
				if (_json_tree_has_non_finite(kv.value)) {
					return true;
				}
			}
			return false;
		}
		default:
			return false;
	}
}

void JSONTreeAdapter::_stage(PatchKind p_kind, const PackedStringArray &p_path, const String &p_key, const Variant &p_value, int p_index) {
	String text;
	if (!_begin_patch(text)) {
		return;
	}
	// JSON spells an infinity `1e99999` and String::to_float() warns on every read of it (the verify reads the text
	// back); JSON.stringify() warns on a NaN and writes `null`. Such an edit keeps the data and drops the text
	// with the notice (#721).
	if ((p_kind == PATCH_SET_VALUE || p_kind == PATCH_ADD) && _json_tree_has_non_finite(p_value)) {
		_fail_patch();
		return;
	}
	JSONTreeLocation location;
	if (!_json_tree_locate(text, p_path, location)) {
		_fail_patch();
		return;
	}
	const String unit = _json_tree_indent_unit(text);
	const JSONTreeMember &member = location.member;
	// Above 256 KiB only a fragment is verified: the located entry must be the one of the path.
	if (!p_path.is_empty() && location.index >= 0) {
		const String &last = p_path[p_path.size() - 1];
		const bool same = location.parent.object ? _json_tree_key_of(text, member) == last : location.index == _data_tree_adapter_index_of(last, location.parent.members.size());
		if (!same) {
			_fail_patch();
			return;
		}
	}
	// Remove and move change a container: above 256 KiB the container must read as its data.
	Variant fragment;
	JSONTreeContainer container;
	if (p_kind == PATCH_ADD) {
		if ((text[member.val_from] != '{' && text[member.val_from] != '[') || !_json_tree_scan(text.ptr(), text.length(), member.val_from, container)) {
			_fail_patch();
			return;
		}
	} else if (p_kind != PATCH_SET_VALUE) {
		if (p_path.is_empty() || (p_kind == PATCH_RENAME && !location.parent.object)) {
			_fail_patch();
			return;
		}
		container = location.parent;
		_resolve(parent_of(p_path), fragment);
	}
	String result = text;
	switch (p_kind) {
		case PATCH_SET_VALUE: {
			const int length = _splice(result, member.val_from, member.val_to, _json_tree_value_text(p_value, unit, _json_tree_line_indent(text, member.from)));
			if (result.length() != text.length() - (member.val_to - member.val_from) + length) {
				_fail_patch();
				return;
			}
			_stage_patch(result, member.val_from, member.val_from + length, p_value);
			return;
		}
		case PATCH_RENAME: {
			const int length = _splice(result, member.key_from, member.key_to, JSON::stringify(p_key));
			if (result.length() != text.length() - (member.key_to - member.key_from) + length) {
				_fail_patch();
				return;
			}
			// A repeated key (the old or the new one) makes the fragment say less than the whole: parse the whole.
			if (text.length() > WHOLE_VERIFY_SIZE) {
				for (int i = 0; i < (int)location.parent.members.size(); i++) {
					const String other = _json_tree_key_of(text, location.parent.members[i]);
					if (i != location.index && (other == p_path[p_path.size() - 1] || other == p_key)) {
						_fail_patch();
						return;
					}
				}
			}
			_stage_patch(result, member.key_from, member.key_from + length, p_key);
			return;
		}
		case PATCH_ADD: {
			const String entry_key = container.object ? JSON::stringify(p_key) : String();
			int inserted = 0;
			int removed = 0;
			if (container.members.is_empty()) {
				// A pretty-printed file gets the entry on a line of its own, a compact one stays compact.
				const String parent_indent = _json_tree_line_indent(text, container.open);
				const String inner = unit.is_empty() ? String() : parent_indent + unit;
				const String entry = (container.object ? entry_key + (unit.is_empty() ? ":" : ": ") : String()) + _json_tree_value_text(p_value, unit, inner);
				removed = container.close - container.open - 1;
				inserted = _splice(result, container.open + 1, container.close, unit.is_empty() ? entry : "\n" + inner + entry + "\n" + parent_indent);
			} else {
				// Like the last entry: the white space before it and around its colon.
				const JSONTreeMember &last = container.members[container.members.size() - 1];
				int lead = last.from;
				while (lead > container.open + 1 && text[lead - 1] <= 32) {
					lead--;
				}
				const String gap = container.object ? text.substr(last.key_to, last.val_from - last.key_to) : String();
				const String entry = entry_key + gap + _json_tree_value_text(p_value, unit, _json_tree_line_indent(text, last.from));
				inserted = _splice(result, last.to, last.to, "," + text.substr(lead, last.from - lead) + entry);
			}
			if (result.length() != text.length() - removed + inserted) {
				_fail_patch();
				return;
			}
			// The new value is the last member of the container: only it is parsed again above 256 KiB.
			JSONTreeContainer changed;
			if (!_json_tree_scan(result.ptr(), result.length(), container.open, changed) || changed.members.is_empty()) {
				_fail_patch();
				return;
			}
			const JSONTreeMember &added = changed.members[changed.members.size() - 1];
			_stage_patch(result, added.val_from, added.val_to, p_value);
			return;
		}
		case PATCH_REMOVE: {
			const int count = container.members.size();
			if (count == 1) {
				_splice(result, container.open + 1, container.close, String());
			} else if (location.index < count - 1) {
				_splice(result, member.from, container.members[location.index + 1].from, String());
			} else {
				_splice(result, container.members[location.index - 1].to, member.to, String());
			}
		} break;
		case PATCH_MOVE: {
			const int count = container.members.size();
			LocalVector<int> order;
			for (int i = 0; i < count; i++) {
				order.push_back(i);
			}
			order.remove_at(location.index);
			order.insert(CLAMP(p_index, 0, count - 1), location.index);
			// The entries change places, the separators (comma, line break, indentation) stay where they are.
			String moved;
			for (int i = 0; i < count; i++) {
				const JSONTreeMember &entry = container.members[order[i]];
				moved += text.substr(entry.from, entry.to - entry.from);
				if (i < count - 1) {
					moved += text.substr(container.members[i].to, container.members[i + 1].from - container.members[i].to);
				}
			}
			_splice(result, container.members[0].from, container.members[count - 1].to, moved);
		} break;
	}
	// The end of the container moved by the difference in length.
	const int close = container.close + (result.length() - text.length());
	_stage_patch(result, container.open, close + 1, fragment);
}

Variant JSONTreeAdapter::_get_root() const {
	const Ref<JSON> json = resource;
	return json.is_valid() ? json->get_data() : Variant();
}

void JSONTreeAdapter::_commit() {
	ERR_FAIL_COND(Ref<JSON>(resource).is_null());
	_finish_edit();
}

String JSONTreeAdapter::_get_kept_text() const {
	const Ref<JSON> json = resource;
	return json.is_valid() && json->get_error_message().is_empty() ? json->get_parsed_text() : String();
}

void JSONTreeAdapter::_set_kept_text(const String &p_text) {
	Ref<JSON> json = resource;
	json->set_parsed_text(p_text);
}

void JSONTreeAdapter::_drop_kept_text() {
	Ref<JSON> json = resource;
	json->set_parsed_text(String()); // A save writes the data.
}

bool JSONTreeAdapter::_parse_text(const String &p_text, Variant &r_data) const {
	Ref<JSON> checker;
	checker.instantiate();
	if (checker->parse(p_text.trim_prefix(String::chr(0xFEFF))) != OK) { // A byte order mark belongs to the text, not to the JSON.
		return false;
	}
	r_data = checker->get_data();
	return true;
}

bool JSONTreeAdapter::_parse_fragment(const String &p_text, Variant &r_data) const {
	return _parse_text(p_text, r_data);
}

Error JSONTreeAdapter::_set_root(const Variant &p_data) {
	Ref<JSON> json = resource;
	ERR_FAIL_COND_V(json.is_null(), ERR_UNAVAILABLE);
	_stage(PATCH_SET_VALUE, PackedStringArray(), String(), p_data, -1);
	json->set_block_signals(true); // _commit() emits changed once.
	json->set_data(p_data);
	json->set_block_signals(false);
	_commit();
	return OK;
}

Error JSONTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Variant current;
	if (!p_path.is_empty() && _resolve(p_path, current) && _is_same_data(current, p_value)) {
		return OK; // `1.50` committed unchanged: nothing to write.
	}
	_stage(PATCH_SET_VALUE, p_path, String(), p_value, -1);
	const Error err = DataTreeAdapter::set_value(p_path, p_value);
	_clear_patch();
	return err;
}

Error JSONTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	_stage(PATCH_ADD, p_path, p_key, p_value, -1);
	const Error err = DataTreeAdapter::add_value(p_path, p_key, p_value);
	_clear_patch();
	return err;
}

Error JSONTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	_stage(PATCH_RENAME, p_path, p_key, Variant(), -1);
	const Error err = DataTreeAdapter::rename(p_path, p_key);
	_clear_patch();
	return err;
}

Error JSONTreeAdapter::remove(const PackedStringArray &p_path) {
	_stage(PATCH_REMOVE, p_path, String(), Variant(), -1);
	const Error err = DataTreeAdapter::remove(p_path);
	_clear_patch();
	return err;
}

Error JSONTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	_stage(PATCH_MOVE, p_path, String(), Variant(), p_index);
	const Error err = DataTreeAdapter::move(p_path, p_index);
	_clear_patch();
	return err;
}

PackedInt32Array JSONTreeAdapter::get_value_types(const PackedStringArray &p_path) const {
	return make_types({ Variant::NIL, Variant::BOOL, Variant::FLOAT, Variant::STRING, Variant::ARRAY, Variant::DICTIONARY });
}

// FlatDataTreeAdapter

void FlatDataTreeAdapter::setup(const Ref<Resource> &p_resource) {
	DataTreeAdapter::setup(p_resource);
	dirty = true;
	// Event-driven: the tree is built again on the next read after the data changed.
	const Callable on_changed = callable_mp(this, &FlatDataTreeAdapter::_resource_changed);
	if (p_resource.is_valid() && !p_resource->is_connected(CoreStringName(changed), on_changed)) {
		p_resource->connect(CoreStringName(changed), on_changed);
	}
}

void FlatDataTreeAdapter::_build() const {
	if (!dirty) {
		return;
	}
	dirty = false;
	root = Dictionary();
	containers.clear();
	containers.insert(root.id());
	_build_flat();
}

void FlatDataTreeAdapter::_add_flat(const String &p_container_name, const String &p_key, const Variant &p_value) const {
	Dictionary container = root;
	if (!p_container_name.is_empty()) {
		// Verbatim segments, so _get_container_name() gives the name back unchanged ("res://a.gd", "a~b").
		for (const String &segment : _split_container_name(p_container_name)) {
			const Variant child = container.get(segment, Variant());
			if (_is_container(child)) {
				container = child;
				continue;
			}
			// A container wins over a value of the same name.
			Dictionary created;
			containers.insert(created.id());
			container[segment] = created;
			container = created;
		}
	}
	if (!p_key.is_empty() && !_is_container(container.get(p_key, Variant()))) {
		container[p_key] = p_value;
	}
}

bool FlatDataTreeAdapter::_is_container(const Variant &p_node) const {
	return p_node.get_type() == Variant::DICTIONARY && containers.has(Dictionary(p_node).id());
}

String FlatDataTreeAdapter::_get_container_name(const PackedStringArray &p_path) const {
	return String("/").join(p_path);
}

Variant FlatDataTreeAdapter::_get_root() const {
	_build();
	return root;
}

DataTreeAdapter::NodeKind FlatDataTreeAdapter::_get_kind(const Variant &p_node) const {
	if (!_is_container(p_node)) {
		return NODE_KIND_VALUE; // Arrays and Dictionaries in a value are one value.
	}
	return is_list(p_node) ? NODE_KIND_INDEXED : NODE_KIND_NAMED;
}

Error FlatDataTreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	if (p_kind == NODE_KIND_VALUE) {
		return ERR_INVALID_PARAMETER;
	}
	// A list is a container with the keys "0" .. "n-1"; until its first item it is a named one. Built first, so a
	// rebuild pending since the last edit does not forget the new container; forgotten again if it is not added.
	_build();
	Dictionary created;
	containers.insert(created.id());
	const Error err = DataTreeAdapter::add_value(p_path, p_key, created);
	if (err != OK) {
		containers.erase(created.id());
	}
	return err;
}

void FlatDataTreeAdapter::_flatten(const Dictionary &p_container, const PackedStringArray &p_path, Vector<String> &r_names, Vector<Dictionary> &r_values) const {
	Dictionary values;
	bool has_containers = false;
	for (const KeyValue<Variant, Variant> &kv : p_container) {
		if (_is_container(kv.value)) {
			has_containers = true;
		} else {
			values[kv.key] = kv.value;
		}
	}
	// An empty container is written once with no values; the top level only if it has values.
	if (!values.is_empty() || (!has_containers && !p_path.is_empty())) {
		r_names.push_back(_get_container_name(p_path));
		r_values.push_back(values);
	}
	for (const KeyValue<Variant, Variant> &kv : p_container) {
		if (_is_container(kv.value)) {
			PackedStringArray path = p_path;
			path.push_back(String(kv.key));
			_flatten(kv.value, path, r_names, r_values);
		}
	}
}

void FlatDataTreeAdapter::_commit() {
	_build();
	Vector<String> names;
	Vector<Dictionary> values;
	_flatten(root, PackedStringArray(), names, values);
	dirty = true;
	_write_flat(names, values);
}

// The data of a list item or a value: a record is a container, so is a list of records.
static bool _data_tree_adapter_is_container_data(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		return true;
	}
	if (p_value.get_type() != Variant::ARRAY || Array(p_value).is_empty()) {
		return false;
	}
	for (const Variant &item : Array(p_value)) {
		if (item.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

static PackedStringArray _data_tree_adapter_child_path(const PackedStringArray &p_path, const String &p_segment) {
	PackedStringArray child = p_path;
	child.push_back(p_segment);
	return child;
}

Error FlatDataTreeAdapter::_add_child(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	if (!_data_tree_adapter_is_container_data(p_value)) {
		return add_value(p_path, p_key, p_value);
	}
	const Error err = add_container(p_path, p_key, p_value.get_type() == Variant::ARRAY ? NODE_KIND_INDEXED : NODE_KIND_NAMED);
	if (err != OK) {
		return err;
	}
	// An item of a list has no key: it is the last one.
	return set_container(_data_tree_adapter_child_path(p_path, p_key.is_empty() ? itos(get_child_count(p_path) - 1) : p_key), p_value);
}

Error FlatDataTreeAdapter::_set_child(const PackedStringArray &p_path, const Variant &p_value, NodeKind p_old_kind) {
	const bool container_data = _data_tree_adapter_is_container_data(p_value);
	if (p_old_kind != NODE_KIND_VALUE && container_data) {
		return set_container(p_path, p_value);
	}
	if (p_old_kind == NODE_KIND_VALUE && !container_data) {
		const Variant old_value = get_value(p_path);
		return old_value.get_type() == p_value.get_type() && old_value == p_value ? OK : set_value(p_path, p_value);
	}
	// A value became a container or the other way round: the node is replaced.
	const Error err = remove(p_path);
	return err != OK ? err : _add_child(parent_of(p_path), p_path[p_path.size() - 1], p_value);
}

Error FlatDataTreeAdapter::_set_named(const PackedStringArray &p_path, const Dictionary &p_data, const PackedInt32Array &p_origin) {
	LocalVector<Entry> old;
	get_children(p_path, 0, -1, old);
	const Array keys = p_data.keys();
	HashSet<String> new_keys;
	for (const Variant &key : keys) {
		new_keys.insert(String(key));
	}
	Error first = OK;
	// A key that changed keeps its place and content.
	for (int row = 0; row < keys.size() && row < p_origin.size(); row++) {
		if (p_origin[row] < 0 || p_origin[row] >= (int)old.size()) {
			continue;
		}
		const String from = old[p_origin[row]].segment;
		const String to = keys[row];
		if (from != to && !new_keys.has(from)) {
			const Error err = rename(_data_tree_adapter_child_path(p_path, from), to);
			first = first == OK ? err : first;
			old[p_origin[row]].segment = to;
		}
	}
	HashMap<String, NodeKind> kinds;
	for (const Entry &entry : old) {
		if (new_keys.has(entry.segment)) {
			kinds[entry.segment] = entry.kind;
		} else {
			const Error err = remove(_data_tree_adapter_child_path(p_path, entry.segment));
			first = first == OK ? err : first;
		}
	}
	for (const Variant &key : keys) {
		const String segment = key;
		const NodeKind *kind = kinds.getptr(segment);
		const Error err = kind ? _set_child(_data_tree_adapter_child_path(p_path, segment), p_data[key], *kind) : _add_child(p_path, segment, p_data[key]);
		first = first == OK ? err : first;
	}
	return first;
}

Error FlatDataTreeAdapter::_set_list(const PackedStringArray &p_path, const Array &p_data, const PackedInt32Array &p_origin) {
	LocalVector<Entry> old;
	get_children(p_path, 0, -1, old);
	const int old_count = old.size();
	LocalVector<int> origin;
	HashSet<int> kept;
	for (int row = 0; row < p_data.size(); row++) {
		int from = row < p_origin.size() ? p_origin[row] : (p_origin.is_empty() ? row : -1);
		from = from < old_count ? from : -1;
		origin.push_back(from);
		if (from >= 0) {
			kept.insert(from);
		}
	}
	Error first = OK;
	for (int item = old_count - 1; item >= 0; item--) {
		if (!kept.has(item)) {
			const Error err = remove(_data_tree_adapter_child_path(p_path, itos(item)));
			first = first == OK ? err : first;
		}
	}
	// The old items that stay, in the order they have now; rows take them one by one, new items are added at the end.
	LocalVector<int> current;
	for (int item = 0; item < old_count; item++) {
		if (kept.has(item)) {
			current.push_back(item);
		}
	}
	for (int row = 0; row < p_data.size(); row++) {
		Error err = OK;
		int position = origin[row] >= 0 ? current.find(origin[row]) : (int)current.size();
		if (origin[row] < 0) {
			// The first item of an empty container makes it a list: it is added under "0".
			err = _add_child(p_path, current.is_empty() ? String("0") : String(), p_data[row]);
			current.push_back(-1);
		}
		if (position != row) {
			err = err == OK ? move(_data_tree_adapter_child_path(p_path, itos(position)), row) : err;
			current.remove_at(position);
			current.insert(row, origin[row]);
		}
		if (origin[row] >= 0) {
			err = err == OK ? _set_child(_data_tree_adapter_child_path(p_path, itos(row)), p_data[row], old[origin[row]].kind) : err;
		}
		first = first == OK ? err : first;
	}
	return first;
}

Error FlatDataTreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	Variant node;
	if (!_resolve(p_path, node) || !_is_container(node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_data.get_type() == Variant::ARRAY) {
		return _set_list(p_path, p_data, p_origin);
	}
	if (p_data.get_type() == Variant::DICTIONARY) {
		return _set_named(p_path, p_data, p_origin);
	}
	return ERR_INVALID_PARAMETER;
}

// CFGTreeAdapter

Variant CFGTreeAdapter::_get_root() const {
	const Ref<CFG> cfg = resource;
	return cfg.is_valid() ? cfg->get_data() : Variant();
}

void CFGTreeAdapter::_commit() {
	Ref<CFG> cfg = resource;
	ERR_FAIL_COND(cfg.is_null());
	cfg->set_data(cfg->get_data()); // A save writes the data.
}

// INITreeAdapter

Vector<String> INITreeAdapter::_split_container_name(const String &p_name) const {
	const String group = INIRecordReader::get_section_table(p_name);
	if (group.length() >= p_name.length() || p_name[group.length()] != '.') {
		return FlatDataTreeAdapter::_split_container_name(p_name);
	}
	const Vector<String> segments = p_name.split(".");
	section_names[join_path(segments)] = p_name;
	dot_groups.insert(group);
	return segments;
}

String INITreeAdapter::_get_container_name(const PackedStringArray &p_path) const {
	if (const String *name = section_names.getptr(join_path(p_path))) {
		return *name;
	}
	if (p_path.size() > 1 && dot_groups.has(p_path[0])) {
		return String(".").join(p_path); // A new section of a "." group.
	}
	return FlatDataTreeAdapter::_get_container_name(p_path);
}

void INITreeAdapter::_build_flat() const {
	section_names.clear();
	dot_groups.clear();
	const Ref<INI> ini = resource;
	if (ini.is_null() || ini->get_data().get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary sections = ini->get_data();
	for (const KeyValue<Variant, Variant> &section : sections) {
		if (section.value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary keys = section.value;
		if (keys.is_empty()) {
			_add_flat(section.key, String(), Variant());
		}
		for (const KeyValue<Variant, Variant> &kv : keys) {
			_add_flat(section.key, kv.key, kv.value);
		}
	}
}

void INITreeAdapter::_write_flat(const Vector<String> &p_names, const Vector<Dictionary> &p_values) {
	Ref<INI> ini = resource;
	ERR_FAIL_COND(ini.is_null());
	Dictionary sections;
	for (int i = 0; i < p_names.size(); i++) {
		sections[p_names[i]] = p_values[i];
	}
	ini->set_data(sections);
}

void INITreeAdapter::_decorate(Entry &r_entry, int p_depth) const {
	if (r_entry.kind == NODE_KIND_NAMED) {
		r_entry.type = TTR("Section");
	} else if (r_entry.kind == NODE_KIND_INDEXED) {
		r_entry.type = TTR("List");
	}
}

String INITreeAdapter::format_path(const PackedStringArray &p_path) const {
	if (p_path.is_empty()) {
		return String();
	}
	if (get_kind(p_path) != NODE_KIND_VALUE) {
		return "[" + _get_container_name(p_path) + "]";
	}
	const String section = _get_container_name(parent_of(p_path));
	const String key = p_path[p_path.size() - 1];
	return section.is_empty() ? key : "[" + section + "] " + key;
}

// What one line of INI text is, by KeyValueScanner (the scanner of INI::parse_sections()): one item per line,
// `;` and `#` start a comment line, keys before the first header belong to the section "".
struct INITreeTextLine {
	enum Kind {
		KIND_OTHER, // Comment or blank line.
		KIND_HEADER,
		KIND_KEY,
	};
	Kind kind = KIND_OTHER;
	String section; // The section of the line; a header's own name.
	String key;
};

static LocalVector<INITreeTextLine> _ini_tree_scan(const Vector<String> &p_lines) {
	LocalVector<INITreeTextLine> result;
	result.resize(p_lines.size());
	String current;
	for (int i = 0; i < p_lines.size(); i++) {
		INITreeTextLine &info = result[i];
		String name;
		String value;
		String error;
		const KeyValueScanner::Kind kind = KeyValueScanner::classify(p_lines[i], i == 0, name, value, error);
		if (kind == KeyValueScanner::KIND_SECTION) {
			current = name;
			info.kind = INITreeTextLine::KIND_HEADER;
		} else if (kind == KeyValueScanner::KIND_ENTRY) {
			info.kind = INITreeTextLine::KIND_KEY;
			info.key = name;
		}
		info.section = current;
	}
	return result;
}

// Replaces the text of a line and keeps its "\r" (CRLF files).
static void _ini_tree_set_line(Vector<String> &r_lines, int p_index, const String &p_text) {
	r_lines.write[p_index] = p_text + (r_lines[p_index].ends_with("\r") ? "\r" : "");
}

// The start of p_section that puts it under p_name: p_name and the separator after it ("A/" for "A/B", "A." for the
// section "A.B" of the group A, #729), or an empty string when p_section is not under p_name.
static String _ini_tree_under(const String &p_section, const String &p_name) {
	if (p_name.is_empty() || p_section.length() <= p_name.length() || !p_section.begins_with(p_name)) {
		return String();
	}
	const char32_t separator = p_section[p_name.length()];
	return separator == '/' || separator == '.' ? p_section.substr(0, p_name.length() + 1) : String();
}

// The first segment of a section name: up to its first "/" or ".".
static String _ini_tree_first_segment(const String &p_name) {
	for (int i = 0; i < p_name.length(); i++) {
		if (p_name[i] == '/' || p_name[i] == '.') {
			return p_name.substr(0, i);
		}
	}
	return p_name;
}

// True if p_section is p_name or a section under it ("A/B" or "A.B" under "A").
static bool _ini_tree_in_section(const String &p_section, const String &p_name) {
	return p_section == p_name || !_ini_tree_under(p_section, p_name).is_empty();
}

// True if a key (or with p_section a section name) cannot be written as one line that reads back the same: the
// reader ends a key at its first `=`, and a line break starts a new line.
static bool _ini_tree_bad_name(const String &p_name, bool p_section) {
	return p_name.contains_char('\n') || p_name.contains_char('\r') || (!p_section && (p_name.contains_char('=') || p_name.begins_with("#")));
}

// The list index a key or section segment p_text is, -1 if none: a whole number from 0 to INT32_MAX. A number
// beyond int is not an index, so "4294967296" does not become item 0.
static int _ini_tree_index(const String &p_text) {
	return _data_tree_adapter_index_of(p_text, INT32_MAX);
}

// The index of the item of list p_list that section p_section is (or is under), -1 if none: "L/2", "L/2/x" and "L.2"
// are item 2 of "L"; an empty p_list is the top level ("2", "2/x").
static int _ini_tree_item_of(const String &p_section, const String &p_list) {
	const String prefix = _ini_tree_under(p_section, p_list);
	if (!p_list.is_empty() && prefix.is_empty()) {
		return -1;
	}
	const String item = _ini_tree_first_segment(p_section.substr(prefix.length()));
	return _ini_tree_index(item);
}

// Removes the lines marked in r_remove, but keeps the comment lines directly above a header that stays: they
// describe that header, though the scan counts them to the section before it.
static void _ini_tree_remove_lines(Vector<String> &r_lines, const LocalVector<INITreeTextLine> &p_info, LocalVector<bool> &r_remove) {
	bool above_kept_header = false;
	for (int i = (int)p_info.size() - 1; i >= 0; i--) {
		if (p_info[i].kind == INITreeTextLine::KIND_OTHER) {
			above_kept_header = above_kept_header && !r_lines[i].strip_edges().is_empty();
			r_remove[i] = r_remove[i] && !above_kept_header;
		} else {
			above_kept_header = p_info[i].kind == INITreeTextLine::KIND_HEADER && !r_remove[i];
		}
		if (r_remove[i]) {
			r_lines.remove_at(i);
		}
	}
}

// The first line of the comment lines directly above line p_index (p_index itself without any): they describe it
// and move with it.
static int _ini_tree_block_start(const Vector<String> &p_lines, const LocalVector<INITreeTextLine> &p_info, int p_index) {
	int start = p_index;
	while (start > 0 && p_info[start - 1].kind == INITreeTextLine::KIND_OTHER && !p_lines[start - 1].strip_edges().is_empty()) {
		start--;
	}
	return start;
}

// The index of list item p_index after the item p_from moved to p_to.
static int _ini_tree_moved_index(int p_index, int p_from, int p_to) {
	if (p_index == p_from) {
		return p_to;
	}
	if (p_from < p_to && p_index > p_from && p_index <= p_to) {
		return p_index - 1;
	}
	if (p_from > p_to && p_index >= p_to && p_index < p_from) {
		return p_index + 1;
	}
	return p_index;
}

// The headers of the text (line index and first line with their comments) and whether the file separates its
// sections with a blank line.
static void _ini_tree_headers(const Vector<String> &p_lines, const LocalVector<INITreeTextLine> &p_info, LocalVector<int> &r_headers, LocalVector<int> &r_starts, bool &r_spaced) {
	r_spaced = false;
	for (int i = 0; i < (int)p_lines.size(); i++) {
		if (p_info[i].kind == INITreeTextLine::KIND_HEADER) {
			const int start = _ini_tree_block_start(p_lines, p_info, i);
			r_headers.push_back(i);
			r_starts.push_back(start);
			r_spaced = r_spaced || (start > 0 && p_lines[start - 1].strip_edges().is_empty());
		}
	}
}

// Moves the lines [p_start, p_line] to p_at (a line of the text before the move); the other lines keep their order.
static void _ini_tree_move_lines(Vector<String> &r_lines, int p_start, int p_line, int p_at) {
	Vector<String> moved;
	for (int i = p_start; i <= p_line; i++) {
		moved.push_back(r_lines[i]);
	}
	const int at = p_at > p_line ? p_at - moved.size() : p_at;
	for (int i = p_line; i >= p_start; i--) {
		r_lines.remove_at(i);
	}
	for (int i = 0; i < moved.size(); i++) {
		r_lines.insert(at + i, moved[i]);
	}
}

// The lines with the ones marked in p_moving moved to p_at (a line of the text before the move, p_end: after the
// last line with text). A file that separates its sections with blank lines does so after the move, and the blank
// lines at its end stay the ones it had.
static Vector<String> _ini_tree_move_blocks(const Vector<String> &p_lines, const LocalVector<bool> &p_moving, int p_at, int p_end, bool p_spaced, const String &p_cr) {
	Vector<String> moved;
	Vector<String> kept;
	int kept_at = -1;
	for (int i = 0; i < (int)p_lines.size(); i++) {
		kept_at = i == p_at ? (int)kept.size() : kept_at;
		if (p_moving[i]) {
			moved.push_back(p_lines[i]);
		} else {
			kept.push_back(p_lines[i]);
		}
	}
	kept_at = kept_at < 0 ? kept.size() : kept_at;
	while (!moved.is_empty() && moved[moved.size() - 1].strip_edges().is_empty()) {
		moved.remove_at(moved.size() - 1);
	}
	Vector<String> result;
	for (int i = 0; i < kept_at; i++) {
		result.push_back(kept[i]);
	}
	if (p_spaced && kept_at > 0 && !kept[kept_at - 1].strip_edges().is_empty()) {
		result.push_back(p_cr);
	}
	for (const String &line : moved) {
		result.push_back(line);
	}
	if (p_spaced && kept_at < kept.size() && !kept[kept_at].strip_edges().is_empty()) {
		result.push_back(p_cr);
	}
	for (int i = kept_at; i < kept.size(); i++) {
		result.push_back(kept[i]);
	}
	while (!result.is_empty() && result[result.size() - 1].strip_edges().is_empty()) {
		result.remove_at(result.size() - 1);
	}
	for (int i = p_end; i < (int)p_lines.size(); i++) {
		result.push_back(p_lines[i]);
	}
	return result;
}

bool INITreeAdapter::_edit_text(INITextChange p_change, const String &p_section, const String &p_key, const String &p_to, const Variant &p_value) {
	Ref<INI> ini = resource;
	if (ini.is_null() || ini->get_parsed_text().is_empty() || !ini->get_error_message().is_empty()) {
		return false;
	}
	const String old_text = ini->get_parsed_text();
	Vector<String> lines = old_text.split("\n");
	const LocalVector<INITreeTextLine> info = _ini_tree_scan(lines);
	const String cr = old_text.contains("\r\n") ? "\r" : "";
	const bool plain = ini->get_value_style() == INI::VALUE_SYNTAX_PLAIN;
	// Where appended lines go: before the empty element of a final line break.
	const int end = lines.size() > 0 && lines[lines.size() - 1].is_empty() ? lines.size() - 1 : lines.size();

	switch (p_change) {
		case INI_TEXT_SET_VALUE: {
			// The last line of a repeated key wins when the file is read.
			for (int i = (int)info.size() - 1; i >= 0; i--) {
				if (info[i].kind == INITreeTextLine::KIND_KEY && info[i].section == p_section && info[i].key == p_key) {
					const String line = lines[i].trim_suffix("\r");
					const int equal = line.find_char('=');
					const bool space = line.substr(equal + 1).begins_with(" ");
					_ini_tree_set_line(lines, i, line.substr(0, equal + 1) + (space ? " " : "") + INI::value_to_text(p_value, plain));
					break;
				}
			}
		} break;
		case INI_TEXT_RENAME_KEY: {
			for (uint32_t i = 0; i < info.size(); i++) {
				if (info[i].kind == INITreeTextLine::KIND_KEY && info[i].section == p_section && info[i].key == p_key) {
					// Keeps the indentation and the spaces around `=`.
					const String line = lines[i].trim_suffix("\r");
					const int start = line.length() - line.strip_edges(true, false).length();
					const int equal = line.find_char('=');
					const String spaces = line.substr(start, equal - start);
					_ini_tree_set_line(lines, i, line.substr(0, start) + p_to.property_name_encode() + spaces.substr(spaces.strip_edges(false, true).length()) + line.substr(equal));
				}
			}
		} break;
		case INI_TEXT_REMOVE_KEY: {
			for (int i = (int)info.size() - 1; i >= 0; i--) {
				if (info[i].kind == INITreeTextLine::KIND_KEY && info[i].section == p_section && info[i].key == p_key) {
					lines.remove_at(i);
				}
			}
		} break;
		case INI_TEXT_ADD_KEY: {
			// After the section's last key or header; keys without a section before the first header.
			int at = -1;
			int first_header = -1;
			for (uint32_t i = 0; i < info.size(); i++) {
				if (info[i].kind == INITreeTextLine::KIND_HEADER && first_header < 0) {
					first_header = i;
				}
				if (info[i].kind != INITreeTextLine::KIND_OTHER && info[i].section == p_section && (info[i].kind == INITreeTextLine::KIND_KEY || !p_section.is_empty())) {
					at = i + 1;
				}
			}
			if (at < 0) {
				if (!p_section.is_empty()) {
					return false; // A section without its own header ("A" of "[A/B]").
				}
				at = first_header >= 0 ? first_header : end;
				if (first_header >= 0) {
					lines.insert(at, cr); // A blank line before the first header.
				}
			}
			lines.insert(at, p_key.property_name_encode() + "=" + INI::value_to_text(p_value, plain) + cr);
		} break;
		case INI_TEXT_ADD_SECTION: {
			// Right after its parent and the sections under it (`[knight/newnode]` next to `[knight]`, #876 E3); a top-level
			// section at the end.
			int at = end;
			const int slash = p_section.rfind_char('/');
			if (slash > 0) {
				int last = -1;
				for (uint32_t i = 0; i < info.size(); i++) {
					if (info[i].kind != INITreeTextLine::KIND_OTHER && _ini_tree_in_section(info[i].section, p_section.substr(0, slash))) {
						last = i;
					}
				}
				at = last >= 0 ? last + 1 : end;
			}
			if (at > 0 && !lines[at - 1].strip_edges().is_empty()) {
				lines.insert(at++, cr);
			}
			lines.insert(at, "[" + p_section + "]" + cr);
			if (at == lines.size() - 1) {
				lines.push_back(String()); // The file ends with a line break.
			} else if (!lines[at + 1].strip_edges().is_empty()) {
				lines.insert(at + 1, cr); // A blank line before the next section.
			}
		} break;
		case INI_TEXT_RENAME_SECTION: {
			// The section and the sections under it ("[A/B]" when "A" is renamed).
			for (uint32_t i = 0; i < info.size(); i++) {
				if (info[i].kind == INITreeTextLine::KIND_HEADER && _ini_tree_in_section(info[i].section, p_section)) {
					const String line = lines[i].trim_suffix("\r");
					_ini_tree_set_line(lines, i, line.substr(0, line.find_char('[')) + "[" + p_to + info[i].section.substr(p_section.length()) + "]");
				}
			}
		} break;
		case INI_TEXT_REMOVE_SECTION: {
			// Every block of the section and the sections under it, with their comments.
			LocalVector<bool> remove;
			remove.resize(info.size());
			for (uint32_t i = 0; i < info.size(); i++) {
				remove[i] = _ini_tree_in_section(info[i].section, p_section);
			}
			_ini_tree_remove_lines(lines, info, remove);
		} break;
		case INI_TEXT_REMOVE_ITEM: {
			// Item p_key of list p_section: its key line or its sections go, the later items move down by one.
			const int item = _ini_tree_index(p_key);
			if (item < 0) {
				return false;
			}
			LocalVector<bool> remove;
			remove.resize(info.size());
			for (uint32_t i = 0; i < info.size(); i++) {
				remove[i] = false;
				const String line = lines[i].trim_suffix("\r");
				if (info[i].kind == INITreeTextLine::KIND_KEY && info[i].section == p_section && info[i].key.is_valid_int()) {
					const int index = _ini_tree_index(info[i].key);
					remove[i] = index == item;
					if (index > item) {
						const int start = line.length() - line.strip_edges(true, false).length();
						const int equal = line.find_char('=');
						const String spaces = line.substr(start, equal - start);
						_ini_tree_set_line(lines, i, line.substr(0, start) + itos(index - 1) + spaces.substr(spaces.strip_edges(false, true).length()) + line.substr(equal));
					}
					continue;
				}
				const int index = info[i].section == p_section ? -1 : _ini_tree_item_of(info[i].section, p_section);
				remove[i] = index == item;
				if (index > item && info[i].kind == INITreeTextLine::KIND_HEADER) {
					const String prefix = _ini_tree_under(info[i].section, p_section);
					const String rest = info[i].section.substr(prefix.length() + itos(index).length());
					_ini_tree_set_line(lines, i, line.substr(0, line.find_char('[')) + "[" + prefix + itos(index - 1) + rest + "]");
				}
			}
			_ini_tree_remove_lines(lines, info, remove);
		} break;
	}

	const String new_text = String("\n").join(lines);
	if (new_text == old_text) {
		return false;
	}
	// The text is parsed, not the data set: comments, blank lines and formatting stay. Emits `changed`.
	return ini->parse(new_text, true) == OK;
}

// Scans the keys of p_section for a move: r_line is the first key p_key (a list: the item with that number), r_last
// the last other key, r_first the first line of every key (a list: of every item number).
static void _ini_tree_scan_keys(const LocalVector<INITreeTextLine> &p_info, const String &p_section, const String &p_key, bool p_list, int &r_line, int &r_last, HashMap<String, int> &r_first) {
	for (int i = 0; i < (int)p_info.size(); i++) {
		if (p_info[i].kind != INITreeTextLine::KIND_KEY || p_info[i].section != p_section || (p_list && !p_info[i].key.is_valid_int())) {
			continue;
		}
		const String id = p_list ? itos(NumberText::to_int(p_info[i].key)) : p_info[i].key;
		if (!r_first.has(id)) {
			r_first[id] = i;
		}
		if (id == p_key && r_line < 0) {
			r_line = i;
		} else {
			r_last = i;
		}
	}
}

// The lines p_from .. p_to - 1 move: a flag per line.
static void _ini_tree_mark(LocalVector<bool> &r_moving, int p_from, int p_to) {
	for (int i = p_from; i < p_to; i++) {
		r_moving[i] = true;
	}
}

static LocalVector<bool> _ini_tree_no_flags(int p_count) {
	LocalVector<bool> flags;
	flags.resize(p_count);
	for (int i = 0; i < p_count; i++) {
		flags[i] = false;
	}
	return flags;
}

bool INITreeAdapter::_has_kept_text() const {
	const Ref<INI> ini = resource;
	return ini.is_valid() && !ini->get_parsed_text().is_empty() && ini->get_error_message().is_empty();
}

void INITreeAdapter::_note_lost_text(bool p_had_text, Error p_error) {
	if (p_error == OK && p_had_text) {
		_set_lost_notice();
	}
}

bool INITreeAdapter::_move_text(const PackedStringArray &p_path, int p_index) {
	if (!_has_kept_text() || p_path.is_empty()) {
		return false;
	}
	Ref<INI> ini = resource;
	const PackedStringArray parent_path = parent_of(p_path);
	Variant node;
	Variant parent;
	if (!_resolve(p_path, node) || !_resolve(parent_path, parent)) {
		return false;
	}
	LocalVector<Entry> siblings;
	get_children(parent_path, 0, -1, siblings);
	const String segment = p_path[p_path.size() - 1];
	const bool is_list = _get_kind(parent) == NODE_KIND_INDEXED;
	// A list is numbered by its keys, whatever the order of its entries.
	int from = is_list ? _ini_tree_index(segment) : -1;
	Vector<String> order;
	HashSet<String> sections; // The siblings that are containers.
	for (uint32_t i = 0; i < siblings.size(); i++) {
		order.push_back(siblings[i].segment);
		if (siblings[i].kind != NODE_KIND_VALUE) {
			sections.insert(siblings[i].segment);
		}
		if (!is_list && siblings[i].segment == segment) {
			from = i;
		}
	}
	if (from < 0 || from >= (int)siblings.size()) {
		return false;
	}
	const int to = CLAMP(p_index, 0, (int)siblings.size() - 1);
	if (from == to) {
		return true;
	}
	if (!is_list) {
		order.remove_at(from);
		order.insert(to, segment);
	}

	const String section = _get_container_name(parent_path);
	const String old_text = ini->get_parsed_text();
	Vector<String> lines = old_text.split("\n");
	LocalVector<INITreeTextLine> info = _ini_tree_scan(lines);
	const String cr = old_text.contains("\r\n") ? "\r" : "";
	int end = lines.size(); // The blank lines at the end of the file stay at the end.
	while (end > 0 && lines[end - 1].strip_edges().is_empty()) {
		end--;
	}

	if (is_list) {
		// The numbers of the items change (keys and headers) ...
		for (int i = 0; i < (int)lines.size(); i++) {
			const String line = lines[i].trim_suffix("\r");
			if (info[i].kind == INITreeTextLine::KIND_KEY && info[i].section == section && info[i].key.is_valid_int()) {
				const int index = _ini_tree_index(info[i].key);
				const int moved = index < 0 ? index : _ini_tree_moved_index(index, from, to);
				if (moved != index) {
					const int start = line.length() - line.strip_edges(true, false).length();
					const int equal = line.find_char('=');
					const String spaces = line.substr(start, equal - start);
					_ini_tree_set_line(lines, i, line.substr(0, start) + itos(moved) + spaces.substr(spaces.strip_edges(false, true).length()) + line.substr(equal));
				}
			} else if (info[i].kind == INITreeTextLine::KIND_HEADER && info[i].section != section) {
				const int index = _ini_tree_item_of(info[i].section, section);
				const int moved = index < 0 ? index : _ini_tree_moved_index(index, from, to);
				if (moved != index) {
					const String item_prefix = _ini_tree_under(info[i].section, section);
					const String rest = info[i].section.substr(item_prefix.length() + itos(index).length());
					_ini_tree_set_line(lines, i, line.substr(0, line.find_char('[')) + "[" + item_prefix + itos(moved) + rest + "]");
				}
			}
		}
		// ... and the lines of the moved item go to its new place, as the entries of a list follow the text.
		info = _ini_tree_scan(lines);
		const int count = lines.size();
		if (_is_container(node)) {
			LocalVector<int> headers;
			LocalVector<int> starts;
			bool spaced = false;
			_ini_tree_headers(lines, info, headers, starts, spaced);
			LocalVector<bool> moving = _ini_tree_no_flags(count);
			HashMap<int, int> first_start;
			int last_end = -1;
			for (uint32_t j = 0; j < headers.size(); j++) {
				const int item = info[headers[j]].section == section ? -1 : _ini_tree_item_of(info[headers[j]].section, section);
				const int stop = j + 1 < headers.size() ? starts[j + 1] : end;
				if (item == to) {
					_ini_tree_mark(moving, starts[j], stop);
				} else if (item >= 0) {
					if (!first_start.has(item)) {
						first_start[item] = starts[j];
					}
					last_end = MAX(last_end, stop);
				}
			}
			const int *next = first_start.getptr(to + 1);
			const int at = next ? *next : last_end;
			if (at < 0) {
				return false;
			}
			lines = _ini_tree_move_blocks(lines, moving, at, end, spaced, cr);
		} else {
			int line = -1;
			int last = -1;
			HashMap<String, int> first;
			_ini_tree_scan_keys(info, section, itos(to), true, line, last, first);
			if (line < 0) {
				return false;
			}
			const int *next = first.getptr(itos(to + 1));
			const int at = next ? _ini_tree_block_start(lines, info, *next) : last + 1;
			if (at <= 0) {
				return false;
			}
			_ini_tree_move_lines(lines, _ini_tree_block_start(lines, info, line), line, at);
		}
	} else if (!_is_container(node)) {
		// A key: its lines go before the next key of the section, or after the last one.
		int line = -1;
		int last = -1;
		HashMap<String, int> first;
		_ini_tree_scan_keys(info, section, segment, false, line, last, first);
		if (line < 0) {
			return false;
		}
		int at = -1;
		for (int k = to + 1; k < order.size() && at < 0; k++) {
			if (!sections.has(order[k]) && first.has(order[k])) {
				at = _ini_tree_block_start(lines, info, first[order[k]]);
			}
		}
		if (at < 0) {
			if (last < 0) {
				return false; // The only key.
			}
			at = last + 1;
		}
		_ini_tree_move_lines(lines, _ini_tree_block_start(lines, info, line), line, at);
	} else {
		// A section: its blocks, with the sections under it, go before the next sibling section, or after the last one.
		const String name = _get_container_name(p_path);
		const int count = lines.size();
		LocalVector<int> headers;
		LocalVector<int> starts;
		bool spaced = false;
		_ini_tree_headers(lines, info, headers, starts, spaced);
		LocalVector<bool> moving = _ini_tree_no_flags(count);
		// Where each sibling section starts in the text, and where its last block ends.
		HashMap<String, int> first_start;
		HashMap<String, int> last_end;
		for (uint32_t j = 0; j < headers.size(); j++) {
			const String &header = info[headers[j]].section;
			const int stop = j + 1 < headers.size() ? starts[j + 1] : end;
			if (_ini_tree_in_section(header, name)) {
				_ini_tree_mark(moving, starts[j], stop);
				continue;
			}
			const String child_prefix = _ini_tree_under(header, section);
			const String child = section.is_empty() || !child_prefix.is_empty() ? _ini_tree_first_segment(header.substr(child_prefix.length())) : String();
			if (child.is_empty() || !sections.has(child)) {
				continue;
			}
			if (!first_start.has(child)) {
				first_start[child] = starts[j];
			}
			last_end[child] = stop;
		}
		int at = -1;
		for (int k = to + 1; k < order.size() && at < 0; k++) {
			const int *start = first_start.getptr(order[k]);
			at = start ? *start : -1;
		}
		if (at < 0) {
			for (const KeyValue<String, int> &kv : last_end) {
				at = MAX(at, kv.value);
			}
		}
		if (at < 0) {
			return false;
		}
		lines = _ini_tree_move_blocks(lines, moving, at, end, spaced, cr);
	}

	const String new_text = String("\n").join(lines);
	if (new_text == old_text) {
		return false;
	}
	// The new text must read as the same data in the new order, else the whole file is written.
	Ref<INI> check;
	check.instantiate();
	if (check->parse(new_text, true) != OK) {
		return false;
	}
	Ref<INITreeAdapter> tree;
	tree.instantiate();
	tree->setup(check);
	LocalVector<Entry> after;
	tree->get_children(parent_path, 0, -1, after);
	if (after.size() != siblings.size()) {
		return false;
	}
	for (uint32_t i = 0; i < after.size(); i++) {
		if (after[i].segment != (is_list ? itos(i) : order[i])) {
			return false;
		}
	}
	if (is_list) {
		Array expected = get_container(parent_path);
		const Variant item = expected[from];
		expected.remove_at(from);
		expected.insert(to, item);
		if (Variant(expected) != tree->get_container(parent_path)) {
			return false;
		}
	} else if (get_container(PackedStringArray()) != tree->get_container(PackedStringArray())) {
		return false;
	}
	return ini->parse(new_text, true) == OK;
}

bool INITreeAdapter::_is_named_section(const PackedStringArray &p_path) const {
	Variant node;
	Variant parent;
	return !p_path.is_empty() && _resolve(p_path, node) && _is_container(node) && _resolve(parent_of(p_path), parent) && _get_kind(parent) == NODE_KIND_NAMED;
}

Error INITreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Variant node;
	if (p_path.is_empty() || !_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_value.get_type() == Variant::NIL) {
		return ERR_INVALID_PARAMETER; // INI erases a key set to null.
	}
	if (_is_container(node)) {
		return DataTreeAdapter::set_value(p_path, p_value);
	}
	if (node.get_type() == p_value.get_type() && node == p_value) {
		return OK; // The same value: nothing to write.
	}
	const String section = _get_container_name(parent_of(p_path));
	const String key = p_path[p_path.size() - 1];
	const bool had_text = _has_kept_text();
	if (!_edit_text(INI_TEXT_SET_VALUE, section, key, String(), p_value)) {
		Ref<INI> ini = resource;
		ini->set_value(section, key, p_value);
		_note_lost_text(had_text);
	}
	return OK;
}

Error INITreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	Variant node;
	if (!_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_value.get_type() == Variant::NIL) {
		return ERR_INVALID_PARAMETER; // INI erases a key set to null.
	}
	if (_ini_tree_bad_name(p_key, false)) {
		return ERR_INVALID_DATA;
	}
	if (p_key.is_empty() || !_is_container(node) || _get_kind(node) != NODE_KIND_NAMED) {
		return DataTreeAdapter::add_value(p_path, p_key, p_value); // A list item, or an error.
	}
	if (Dictionary(node).has(p_key)) {
		return ERR_ALREADY_EXISTS;
	}
	if (_data_tree_adapter_is_container_data(p_value)) {
		// A node (Duplicate Node): a section next to its parent, never a `key={}` line (#876 E3).
		Error err = add_container(p_path, p_key, p_value.get_type() == Variant::ARRAY ? NODE_KIND_INDEXED : NODE_KIND_NAMED);
		if (err == OK && (p_value.get_type() == Variant::ARRAY || !Dictionary(p_value).is_empty())) {
			PackedStringArray path = p_path;
			path.push_back(p_key);
			err = set_container(path, p_value);
		}
		return err;
	}
	const String section = _get_container_name(p_path);
	const bool had_text = _has_kept_text();
	if (!_edit_text(INI_TEXT_ADD_KEY, section, p_key, String(), p_value)) {
		Ref<INI> ini = resource;
		ini->set_value(section, p_key, p_value);
		_note_lost_text(had_text);
	}
	return OK;
}

Error INITreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	if (_ini_tree_bad_name(p_key, true)) {
		return ERR_INVALID_DATA;
	}
	Variant node;
	if (p_kind != NODE_KIND_VALUE && !p_key.is_empty() && !p_key.contains_char('/') && !p_key.contains_char(']') && _resolve(p_path, node) && _is_container(node) && _get_kind(node) == NODE_KIND_NAMED) {
		// A list is a section with the items "0" .. "n-1"; until its first item it is an empty section.
		if (Dictionary(node).has(p_key)) {
			return ERR_ALREADY_EXISTS;
		}
		PackedStringArray path = p_path;
		path.push_back(p_key);
		if (_edit_text(INI_TEXT_ADD_SECTION, _get_container_name(path), String(), String(), Variant())) {
			return OK;
		}
	}
	const bool had_text = _has_kept_text();
	const Error err = FlatDataTreeAdapter::add_container(p_path, p_key, p_kind);
	_note_lost_text(had_text, err);
	return err;
}

Error INITreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	Variant node;
	Variant parent;
	if (p_path.is_empty() || !_resolve(p_path, node) || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	const String from = p_path[p_path.size() - 1];
	if (_ini_tree_bad_name(p_key, _is_container(node))) {
		return ERR_INVALID_DATA;
	}
	if (p_key.is_empty() || p_key == from || _get_kind(parent) != NODE_KIND_NAMED || p_key.contains_char('/') || p_key.contains_char(']')) {
		return DataTreeAdapter::rename(p_path, p_key); // Nothing to do, or an error.
	}
	if (Dictionary(parent).has(p_key)) {
		return ERR_ALREADY_EXISTS;
	}
	if (_is_container(node)) {
		PackedStringArray to = parent_of(p_path);
		to.push_back(p_key);
		if (_edit_text(INI_TEXT_RENAME_SECTION, _get_container_name(p_path), String(), _get_container_name(to), Variant())) {
			return OK;
		}
	} else if (_edit_text(INI_TEXT_RENAME_KEY, _get_container_name(parent_of(p_path)), from, p_key, Variant())) {
		return OK;
	}
	const bool had_text = _has_kept_text();
	const Error err = DataTreeAdapter::rename(p_path, p_key);
	_note_lost_text(had_text, err);
	return err;
}

Error INITreeAdapter::remove(const PackedStringArray &p_path) {
	Variant node;
	Variant parent;
	if (p_path.is_empty() || !_resolve(p_path, node) || !_resolve(parent_of(p_path), parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	const String section = _get_container_name(parent_of(p_path));
	const String key = p_path[p_path.size() - 1];
	const bool item = _get_kind(parent) == NODE_KIND_INDEXED;
	bool done = false;
	if (item) {
		done = _edit_text(INI_TEXT_REMOVE_ITEM, section, key, String(), Variant());
	} else if (_is_container(node)) {
		done = _is_named_section(p_path) && _edit_text(INI_TEXT_REMOVE_SECTION, _get_container_name(p_path), String(), String(), Variant());
	} else {
		done = _edit_text(INI_TEXT_REMOVE_KEY, section, key, String(), Variant()); // The header stays with no keys.
	}
	if (done) {
		return OK;
	}
	// Without kept text: INI erases a section with its last key, a list renumbers its items. Both write the whole tree.
	const bool had_text = _has_kept_text();
	Error err = OK;
	if (_is_container(node) || item || Dictionary(parent).size() == 1) {
		err = DataTreeAdapter::remove(p_path);
	} else {
		Ref<INI> ini = resource;
		ini->erase_section_key(section, key);
	}
	_note_lost_text(had_text, err);
	return err;
}

Error INITreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	const bool had_text = _has_kept_text();
	if (_move_text(p_path, p_index)) {
		return OK;
	}
	const Error err = DataTreeAdapter::move(p_path, p_index);
	_note_lost_text(had_text, err);
	return err;
}

Error INITreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	Variant node;
	if (p_data.get_type() != Variant::DICTIONARY || !_resolve(p_path, node) || !_is_container(node) || _get_kind(node) != NODE_KIND_NAMED) {
		return FlatDataTreeAdapter::set_container(p_path, p_data, p_origin);
	}
	LocalVector<Entry> before;
	get_children(p_path, 0, -1, before);
	HashSet<String> old_keys;
	for (const Entry &entry : before) {
		old_keys.insert(entry.segment);
	}
	Error first = FlatDataTreeAdapter::set_container(p_path, p_data, p_origin);
	// The new keys were added at the end of the section: each moves behind the key of its previous column.
	const Array keys = Dictionary(p_data).keys();
	for (int c = 0; c < keys.size() && first == OK; c++) {
		const String key = keys[c];
		if (old_keys.has(key)) {
			continue;
		}
		LocalVector<Entry> now;
		get_children(p_path, 0, -1, now);
		const auto index_of = [&](const String &p_segment) {
			for (uint32_t i = 0; i < now.size(); i++) {
				if (now[i].segment == p_segment) {
					return (int)i;
				}
			}
			return -1;
		};
		const int current = index_of(key);
		int target = -1;
		for (int p = c - 1; p >= 0 && target < 0; p--) {
			const int at = index_of(String(keys[p]));
			target = at >= 0 ? at + 1 : -1;
		}
		for (int n = c + 1; n < keys.size() && target < 0; n++) {
			const int at = index_of(String(keys[n]));
			target = at;
		}
		if (current >= 0 && target >= 0 && target != current) {
			first = move(_data_tree_adapter_child_path(p_path, key), target);
		}
	}
	return first;
}

// CSVTreeAdapter

bool CSVTreeAdapter::is_path_form(const Ref<CSV> &p_csv) {
	if (p_csv.is_null()) {
		return false;
	}
	const PackedStringArray header = p_csv->get_header();
	return header.size() == 3 && header[0].strip_edges().to_lower() == "path" && header[1].strip_edges().to_lower() == "key" && header[2].strip_edges().to_lower() == "value";
}

void CSVTreeAdapter::_build_flat() const {
	value_rows.clear();
	const Ref<CSV> csv = resource;
	if (csv.is_null()) {
		return;
	}
	const Array rows = csv->get_data();
	for (int i = 0; i < rows.size(); i++) {
		const PackedStringArray cells = rows[i];
		const String container_name = cells.size() > 0 ? cells[0].strip_edges() : String();
		const String key = cells.size() > 1 ? cells[1] : String();
		_add_flat(container_name, key, cells.size() > 2 ? cells[2] : String());
		if (!key.is_empty()) {
			PackedStringArray path;
			if (!container_name.is_empty()) {
				path = container_name.split("/");
			}
			path.push_back(key);
			value_rows[join_path(path)] = i;
		}
	}
}

void CSVTreeAdapter::_write_flat(const Vector<String> &p_names, const Vector<Dictionary> &p_values) {
	Ref<CSV> csv = resource;
	ERR_FAIL_COND(csv.is_null());
	Array rows;
	for (int i = 0; i < p_names.size(); i++) {
		if (p_values[i].is_empty()) {
			rows.push_back(PackedStringArray({ p_names[i], String(), String() }));
		}
		for (const KeyValue<Variant, Variant> &kv : p_values[i]) {
			rows.push_back(PackedStringArray({ p_names[i], String(kv.key), String(kv.value) }));
		}
	}
	csv->set_data(rows);
}

int CSVTreeAdapter::_get_row(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node) || _is_container(node)) {
		return -1;
	}
	const int *row = value_rows.getptr(join_path(p_path));
	return row ? *row : -1;
}

String CSVTreeAdapter::format_path(const PackedStringArray &p_path) const {
	if (p_path.is_empty() || get_kind(p_path) != NODE_KIND_VALUE) {
		return _get_container_name(p_path);
	}
	return _get_container_name(parent_of(p_path)) + "," + p_path[p_path.size() - 1];
}

PackedInt32Array CSVTreeAdapter::get_value_types(const PackedStringArray &p_path) const {
	return make_types({ Variant::STRING });
}

Error CSVTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	const int row = _get_row(p_path);
	if (row < 0) {
		return DataTreeAdapter::set_value(p_path, p_value);
	}
	Ref<CSV> csv = resource;
	csv->set_cell(row, 2, String(p_value));
	return OK;
}

Error CSVTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	Variant node;
	if (!_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_key.is_empty() || !_is_container(node) || _get_kind(node) != NODE_KIND_NAMED) {
		return DataTreeAdapter::add_value(p_path, p_key, p_value); // A list item, or an error.
	}
	if (Dictionary(node).has(p_key)) {
		return ERR_ALREADY_EXISTS;
	}
	Ref<CSV> csv = resource;
	csv->append_row(PackedStringArray({ _get_container_name(p_path), p_key, String(p_value) }));
	return OK;
}

Error CSVTreeAdapter::remove(const PackedStringArray &p_path) {
	const int row = _get_row(p_path);
	Variant parent;
	if (row < 0 || !_resolve(parent_of(p_path), parent) || _get_kind(parent) == NODE_KIND_INDEXED || Dictionary(parent).size() == 1) {
		return DataTreeAdapter::remove(p_path);
	}
	Ref<CSV> csv = resource;
	csv->remove_row(row);
	return OK;
}

// XMLTreeAdapter

Variant XMLTreeAdapter::_get_root() const {
	// The document: an Array with the root element, empty without one.
	Array document;
	const Ref<XML> xml = resource;
	if (xml.is_valid() && xml->get_data().get_type() == Variant::DICTIONARY && !Dictionary(xml->get_data()).is_empty()) {
		document.push_back(xml->get_data());
	}
	return document;
}

void XMLTreeAdapter::setup(const Ref<Resource> &p_resource) {
	DataTreeAdapter::setup(p_resource);
	if (p_resource.is_valid()) {
		const Callable on_changed = callable_mp(this, &XMLTreeAdapter::_resource_changed);
		if (!p_resource->is_connected(CoreStringName(changed), on_changed)) {
			p_resource->connect(CoreStringName(changed), on_changed);
		}
		set_schema(EditorDataTableSchemaLookup::find_schema(p_resource->get_path()));
	}
}

void XMLTreeAdapter::set_schema(const Ref<DataTableSchema> &p_schema) {
	schema = p_schema;
	schemas_dirty = true;
}

void XMLTreeAdapter::_map_schemas(const Dictionary &p_element, const Ref<DataTableSchema> &p_schema) const {
	// As XML validation maps a schema: a field per child tag; an ARRAY field's element schema is the schema of
	// each item, any other field's schema the schema of the child.
	element_schemas.insert(p_element.id(), p_schema);
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	for (const Variant &child : children) {
		if (child.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary child_element = child;
		const Ref<DataTableColumn> field = p_schema->get_column(String(child_element.get(XML::KEY_NAME, String())));
		if (field.is_null()) {
			continue;
		}
		const Ref<DataTableSchema> child_schema = field->get_value_type() == Variant::ARRAY ? field->get_element_schema() : field->get_schema();
		if (child_schema.is_valid()) {
			_map_schemas(child_element, child_schema);
		}
	}
}

bool XMLTreeAdapter::_is_list(const Dictionary &p_element) const {
	if (schema.is_null()) {
		return is_list_element(p_element);
	}
	if (schemas_dirty) {
		schemas_dirty = false;
		element_schemas.clear();
		const Ref<XML> xml = resource;
		if (xml.is_valid() && xml->get_data().get_type() == Variant::DICTIONARY && !Dictionary(xml->get_data()).is_empty()) {
			_map_schemas(xml->get_data(), schema);
		}
	}
	const Ref<DataTableSchema> *element_schema = element_schemas.getptr(p_element.id());
	return is_list_element(p_element, element_schema ? *element_schema : Ref<DataTableSchema>());
}

bool XMLTreeAdapter::is_list_element(const Dictionary &p_element, const Ref<DataTableSchema> &p_schema) {
	if (!Dictionary(p_element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty() || !String(p_element.get(XML::KEY_TEXT, String())).strip_edges().is_empty()) {
		return false;
	}
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	String tag;
	int count = 0;
	for (const Variant &child : children) {
		if (child.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String child_tag = Dictionary(child).get(XML::KEY_NAME, String());
		if (count > 0 && child_tag != tag) {
			return false;
		}
		tag = child_tag;
		count++;
	}
	if (count > 0 && p_schema.is_valid()) {
		const Ref<DataTableColumn> field = p_schema->get_column(tag);
		if (field.is_valid()) {
			return field->get_value_type() == Variant::ARRAY; // The schema wins.
		}
	}
	if (count != 1) {
		return count >= 2;
	}
	// One child: a list if the element's tag is the plural of the child's tag.
	const String parent = String(p_element.get(XML::KEY_NAME, String())).to_lower();
	const String item = tag.to_lower();
	return !item.is_empty() && (parent == item + "s" || parent == item + "es" || (item.ends_with("y") && parent == item.left(-1) + "ies"));
}

String XMLTreeAdapter::_get_item_tag(const Dictionary &p_element) {
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	for (const Variant &child : children) {
		if (child.get_type() == Variant::DICTIONARY) {
			return Dictionary(child).get(XML::KEY_NAME, String());
		}
	}
	return "item";
}

void XMLTreeAdapter::_collect(const Variant &p_node, LocalVector<Child> &r_children) const {
	if (p_node.get_type() == Variant::ARRAY) {
		const Array document = p_node;
		for (int i = 0; i < document.size(); i++) {
			r_children.push_back({ String(Dictionary(document[i]).get(XML::KEY_NAME, String())), document[i], i });
		}
		return;
	}
	if (p_node.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary element = p_node;
	const Array children = element.get(XML::KEY_CHILDREN, Array());
	if (_is_list(element)) {
		int index = 0;
		for (int i = 0; i < children.size(); i++) {
			if (children[i].get_type() == Variant::DICTIONARY) {
				r_children.push_back({ itos(index++), children[i], i });
			}
		}
		return;
	}
	const Dictionary attributes = element.get(XML::KEY_ATTRIBUTES, Dictionary());
	int position = 0;
	for (const KeyValue<Variant, Variant> &kv : attributes) {
		r_children.push_back({ "@" + String(kv.key), kv.value, position++ });
	}
	const String text = element.get(XML::KEY_TEXT, String());
	if (!text.strip_edges().is_empty()) {
		r_children.push_back({ "#text", text, -1 });
	}
	HashMap<String, int> seen;
	for (int i = 0; i < children.size(); i++) {
		if (children[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String tag = Dictionary(children[i]).get(XML::KEY_NAME, String());
		int *count = seen.getptr(tag);
		r_children.push_back({ count ? vformat("%s[%d]", tag, *count) : tag, children[i], i });
		if (count) {
			(*count)++;
		} else {
			seen.insert(tag, 1);
		}
	}
}

DataTreeAdapter::NodeKind XMLTreeAdapter::_get_kind(const Variant &p_node) const {
	if (p_node.get_type() == Variant::ARRAY) {
		return NODE_KIND_NAMED; // The document.
	}
	if (p_node.get_type() != Variant::DICTIONARY) {
		return NODE_KIND_VALUE; // An attribute or "#text".
	}
	const Dictionary element = p_node;
	if (_is_list(element)) {
		return NODE_KIND_INDEXED;
	}
	if (!Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty()) {
		return NODE_KIND_NAMED;
	}
	const Array children = element.get(XML::KEY_CHILDREN, Array());
	for (const Variant &child : children) {
		if (child.get_type() == Variant::DICTIONARY) {
			return NODE_KIND_NAMED;
		}
	}
	return NODE_KIND_VALUE; // Only text.
}

int XMLTreeAdapter::_get_child_count(const Variant &p_node) const {
	LocalVector<Child> children;
	_collect(p_node, children);
	return children.size();
}

void XMLTreeAdapter::_get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const {
	LocalVector<Child> children;
	_collect(p_node, children);
	for (int i = p_from; i < MIN(p_end, (int)children.size()); i++) {
		r_entries.push_back(_make_entry(children[i].segment, children[i].node, p_depth));
	}
}

bool XMLTreeAdapter::_get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const {
	LocalVector<Child> children;
	_collect(p_node, children);
	for (const Child &child : children) {
		if (child.segment == p_segment) {
			r_child = child.node;
			return true;
		}
	}
	return false;
}

Variant XMLTreeAdapter::_get_node_value(const Variant &p_node) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		return Dictionary(p_node).get(XML::KEY_TEXT, String());
	}
	return p_node;
}

void XMLTreeAdapter::_decorate(Entry &r_entry, int p_depth) const {
	if (r_entry.segment.begins_with("@")) {
		r_entry.type = TTR("Attribute");
	} else if (r_entry.kind == NODE_KIND_VALUE) {
		r_entry.type = TTR("Text");
	} else if (r_entry.data.get_type() == Variant::DICTIONARY) {
		r_entry.type = TTR("Element");
		const Dictionary attributes = Dictionary(r_entry.data).get(XML::KEY_ATTRIBUTES, Dictionary());
		if (!attributes.is_empty()) {
			PackedStringArray parts;
			for (const KeyValue<Variant, Variant> &kv : attributes) {
				parts.push_back(vformat("%s=\"%s\"", kv.key, kv.value));
			}
			r_entry.value = short_text(String(" ").join(parts));
		}
	}
}

bool XMLTreeAdapter::_locate(const PackedStringArray &p_path, Variant &r_parent, Child &r_child) const {
	if (p_path.is_empty() || !_resolve(parent_of(p_path), r_parent)) {
		return false;
	}
	LocalVector<Child> children;
	_collect(r_parent, children);
	for (const Child &child : children) {
		if (child.segment == p_path[p_path.size() - 1]) {
			r_child = child;
			return true;
		}
	}
	return false;
}

Ref<XMLElement> XMLTreeAdapter::_view(const Dictionary &p_element) const {
	return XMLElement::create_view(p_element, resource.is_valid() ? resource->get_instance_id() : ObjectID());
}

String XMLTreeAdapter::format_path(const PackedStringArray &p_path) const {
	return p_path.is_empty() ? String() : "/" + join_path(p_path); // `/stats/knight` (#824).
}

PackedInt32Array XMLTreeAdapter::get_value_types(const PackedStringArray &p_path) const {
	return make_types({ Variant::STRING });
}

// Spans of the value of attribute p_name (`name="..."`) in an XML text.
static void _xml_tree_attribute_spans(const String &p_text, const String &p_name, Vector<Vector2i> &r_spans) {
	for (int at = p_text.find(p_name); at >= 0; at = p_text.find(p_name, at + 1)) {
		if (at == 0 || !is_whitespace(p_text[at - 1])) {
			continue;
		}
		int i = at + p_name.length();
		while (i < p_text.length() && is_whitespace(p_text[i])) {
			i++;
		}
		if (i >= p_text.length() || p_text[i] != '=') {
			continue;
		}
		i++;
		while (i < p_text.length() && is_whitespace(p_text[i])) {
			i++;
		}
		if (i < p_text.length() && (p_text[i] == '"' || p_text[i] == '\'')) {
			const int close = p_text.find_char(p_text[i], i + 1);
			if (close > i) {
				r_spans.push_back(Vector2i(i + 1, close));
			}
		}
	}
}

// Spans of the text of the elements called p_tag: between the start tag and the next tag (p_whole: up to `</p_tag>` with no
// tag between, for a text-only element), without the white space around it.
static void _xml_tree_text_spans(const String &p_text, const String &p_tag, bool p_whole, Vector<Vector2i> &r_spans) {
	const String open = "<" + p_tag;
	for (int at = p_text.find(open); at >= 0; at = p_text.find(open, at + 1)) {
		const int after = at + open.length();
		if (after >= p_text.length() || (p_text[after] != '>' && !is_whitespace(p_text[after]))) {
			continue;
		}
		const int end = p_text.find_char('>', after);
		if (end < 0 || p_text[end - 1] == '/') {
			continue;
		}
		int from = end + 1;
		int to = p_text.find_char('<', from);
		if (to < 0 || (p_whole && !p_text.substr(to).begins_with("</" + p_tag))) {
			continue;
		}
		while (from < to && is_whitespace(p_text[from])) {
			from++;
		}
		while (to > from && is_whitespace(p_text[to - 1])) {
			to--;
		}
		if (to > from || p_whole) {
			r_spans.push_back(Vector2i(from, to));
		}
	}
}

bool XMLTreeAdapter::_reads_as_edited(const String &p_text) const {
	const Ref<XML> xml = resource;
	Dictionary data;
	String error;
	int line = 0;
	return xml.is_valid() && XML::parse_text(p_text, data, error, line) == OK && Variant(data) == xml->get_data();
}

Error XMLTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	Variant parent;
	Child child;
	if (!_locate(p_path, parent, child)) {
		return ERR_DOES_NOT_EXIST;
	}
	Ref<XML> xml = resource;
	const String old_text = xml.is_valid() ? xml->get_parsed_text() : String();
	const String text = p_value;
	Vector<Vector2i> spans;
	String value_text = text.xml_escape(false);
	if (child.segment.begins_with("@")) {
		_view(parent)->set_attribute(child.segment.substr(1), text);
		_xml_tree_attribute_spans(old_text, child.segment.substr(1), spans);
		value_text = text.xml_escape(true);
	} else if (child.segment == "#text") {
		_view(parent)->set_text(text);
		_xml_tree_text_spans(old_text, Dictionary(parent).get(XML::KEY_NAME, String()), false, spans);
	} else if (child.node.get_type() == Variant::DICTIONARY && _get_kind(child.node) == NODE_KIND_VALUE) {
		_view(child.node)->set_text(text);
		_xml_tree_text_spans(old_text, Dictionary(child.node).get(XML::KEY_NAME, String()), true, spans); // Stays `<name>New</name>` (#824).
	} else {
		return ERR_INVALID_PARAMETER;
	}
	if (old_text.is_empty()) {
		return OK;
	}
	// Only the text of the value changes (#824, decision of 2026-12-15): the comments and the layout of the file stay.
	String patched;
	if (_patch_value(old_text, spans, value_text, patched)) {
		xml->parse(patched, true);
		return OK;
	}
	if (!rewrite_allowed) {
		xml->parse(old_text, true); // Nothing changes: the dock asks first.
		return ERR_SKIP;
	}
	return OK;
}

Error XMLTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	Variant node;
	if (!_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_path.is_empty() && !Array(node).is_empty()) {
		return _refuse(TTR("An XML file has one root element. Add the element inside it."));
	}
	if (node.get_type() != Variant::DICTIONARY) {
		return ERR_INVALID_PARAMETER;
	}
	const Dictionary element = node;
	const String text = p_value;
	if (_is_list(element)) {
		// A new item copies the tag of its siblings.
		Ref<XMLElement> item;
		item.instantiate();
		item->set_name(_get_item_tag(element));
		item->set_text(text);
		_view(element)->add_child(item);
		return OK;
	}
	// New values become attributes.
	const String attribute = p_key.trim_prefix("@");
	if (attribute.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	Ref<XMLElement> view = _view(element);
	if (view->has_attribute(attribute)) {
		return ERR_ALREADY_EXISTS;
	}
	view->set_attribute(attribute, text);
	return OK;
}

Error XMLTreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	Variant node;
	if (!_resolve(p_path, node)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_kind == NODE_KIND_VALUE) {
		return ERR_INVALID_PARAMETER;
	}
	if (p_path.is_empty() && !Array(node).is_empty()) {
		return _refuse(TTR("An XML file has one root element. Add the element inside it."));
	}
	if (node.get_type() == Variant::ARRAY) {
		// The document has one root element.
		if (!Array(node).is_empty()) {
			return ERR_ALREADY_EXISTS;
		}
		if (p_key.is_empty()) {
			return ERR_INVALID_PARAMETER;
		}
		Ref<XML> xml = resource;
		xml->create_root(p_key);
		return OK;
	}
	if (node.get_type() != Variant::DICTIONARY) {
		return ERR_INVALID_PARAMETER;
	}
	const Dictionary element = node;
	const String tag = _is_list(element) ? _get_item_tag(element) : p_key;
	if (tag.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	Ref<XMLElement> child;
	child.instantiate();
	child->set_name(tag);
	_view(element)->add_child(child);
	return OK;
}

Error XMLTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	Variant parent;
	Child child;
	if (!_locate(p_path, parent, child)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_key.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	if (child.segment.begins_with("@")) {
		const String old_name = child.segment.substr(1);
		const String new_name = p_key.trim_prefix("@");
		Dictionary attributes = Dictionary(parent).get(XML::KEY_ATTRIBUTES, Dictionary());
		if (attributes.has(new_name)) {
			return new_name == old_name ? OK : ERR_ALREADY_EXISTS;
		}
		// In place, so the order of the attributes stays.
		const Dictionary old = attributes.duplicate();
		attributes.clear();
		for (const KeyValue<Variant, Variant> &kv : old) {
			attributes[String(kv.key) == old_name ? Variant(new_name) : kv.key] = kv.value;
		}
		Ref<XML> xml = resource;
		xml->notify_tree_changed();
		return OK;
	}
	if (child.node.get_type() == Variant::DICTIONARY) {
		_view(child.node)->set_name(p_key);
		return OK;
	}
	return ERR_INVALID_PARAMETER; // "#text".
}

Error XMLTreeAdapter::remove(const PackedStringArray &p_path) {
	Variant parent;
	Child child;
	if (!_locate(p_path, parent, child)) {
		return ERR_DOES_NOT_EXIST;
	}
	Ref<XML> xml = resource;
	if (parent.get_type() == Variant::ARRAY) {
		return _refuse(TTR("The root element holds the whole file and cannot be deleted. Delete the elements inside it."), ERR_INVALID_PARAMETER);
	} else if (child.segment.begins_with("@")) {
		_view(parent)->remove_attribute(child.segment.substr(1));
	} else if (child.segment == "#text") {
		_view(parent)->set_text(String());
	} else {
		_view(parent)->remove_child(XMLElement::create_view(child.node, ObjectID()));
	}
	return OK;
}

Error XMLTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	// p_index counts the siblings of the same kind: attributes among attributes, elements among elements.
	Variant parent;
	Child child;
	if (!_locate(p_path, parent, child)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (parent.get_type() == Variant::ARRAY) {
		return _refuse(TTR("The root element is the only element at the top of an XML file; it cannot move."), ERR_INVALID_PARAMETER);
	}
	if (parent.get_type() != Variant::DICTIONARY || child.segment == "#text") {
		return ERR_INVALID_PARAMETER;
	}
	Dictionary element = parent;
	if (child.segment.begins_with("@")) {
		Dictionary attributes = element.get(XML::KEY_ATTRIBUTES, Dictionary());
		Array names = attributes.keys();
		const Variant moved_name = names[child.position];
		names.remove_at(child.position);
		names.insert(CLAMP(p_index, 0, names.size()), moved_name);
		const Dictionary old = attributes.duplicate();
		attributes.clear();
		for (const Variant &each_name : names) {
			attributes[each_name] = old[each_name];
		}
	} else {
		Array children = element.get(XML::KEY_CHILDREN, Array());
		const Variant moved = children[child.position];
		children.remove_at(child.position);
		int target = children.size();
		int index = 0;
		for (int i = 0; i < children.size(); i++) {
			if (children[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			if (index == p_index) {
				target = i;
				break;
			}
			index++;
		}
		children.insert(target, moved);
	}
	Ref<XML> xml = resource;
	xml->notify_tree_changed();
	return OK;
}

// XML containers as data (get_container(), set_container()): an element is the record of its attributes and text-only
// child elements, a text-only element is its text.

static bool _xml_adapter_is_text_element(const Variant &p_node) {
	if (p_node.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary element = p_node;
	if (!Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty()) {
		return false;
	}
	for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
		if (child.get_type() == Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

static int _xml_adapter_find_text_child(const Dictionary &p_element, const String &p_name) {
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	for (int i = 0; i < children.size(); i++) {
		if (_xml_adapter_is_text_element(children[i]) && Dictionary(children[i]).get(XML::KEY_NAME, String()) == p_name) {
			return i;
		}
	}
	return -1;
}

// The names (escaped) of the text-only child elements that are no attributes.
static void _xml_adapter_collect_element_names(const Dictionary &p_element, HashSet<String> &r_names) {
	const Dictionary attributes = p_element.get(XML::KEY_ATTRIBUTES, Dictionary());
	for (const Variant &child : Array(p_element.get(XML::KEY_CHILDREN, Array()))) {
		if (_xml_adapter_is_text_element(child)) {
			const String name = Dictionary(child).get(XML::KEY_NAME, String());
			if (!attributes.has(name)) {
				r_names.insert(name);
			}
		}
	}
}

// Writes the data of a row onto its element: cells of the record are written where the element has them (attribute or
// child element), a new cell as the kind of its column (p_element_names); what the record lacks is erased.
static void _xml_adapter_apply(const Variant &p_data, Dictionary p_element, const HashSet<String> &p_element_names) {
	if (!p_element.has(XML::KEY_ATTRIBUTES)) {
		p_element[XML::KEY_ATTRIBUTES] = Dictionary();
	}
	if (!p_element.has(XML::KEY_CHILDREN)) {
		p_element[XML::KEY_CHILDREN] = Array();
	}
	Dictionary attributes = p_element[XML::KEY_ATTRIBUTES];
	Array children = p_element[XML::KEY_CHILDREN];
	if (p_data.get_type() != Variant::DICTIONARY) {
		const String text = DataTableColumn::value_to_text(p_data);
		p_element[XML::KEY_CHILDREN] = text.is_empty() ? Array() : Array({ text });
		p_element[XML::KEY_TEXT] = text;
		return;
	}
	const Dictionary record = p_data;
	HashSet<String> current;
	for (const KeyValue<Variant, Variant> &kv : record) {
		current.insert(DataTableXml::escape_name(String(kv.key)));
	}
	for (const Variant &name : attributes.keys()) {
		if (!current.has(String(name))) {
			attributes.erase(name);
		}
	}
	for (int i = children.size() - 1; i >= 0; i--) {
		if (_xml_adapter_is_text_element(children[i]) && !current.has(String(Dictionary(children[i]).get(XML::KEY_NAME, String())))) {
			children.remove_at(i);
		}
	}
	for (const KeyValue<Variant, Variant> &kv : record) {
		const String name = DataTableXml::escape_name(String(kv.key));
		const String text = DataTableColumn::value_to_text(kv.value);
		const int child = _xml_adapter_find_text_child(p_element, name);
		if (attributes.has(name) || (child < 0 && !p_element_names.has(name))) {
			attributes[name] = text;
		} else if (child >= 0) {
			Dictionary element = children[child];
			element[XML::KEY_CHILDREN] = text.is_empty() ? Array() : Array({ text });
			element[XML::KEY_TEXT] = text;
		} else {
			Dictionary element;
			element[XML::KEY_NAME] = name;
			element[XML::KEY_ATTRIBUTES] = Dictionary();
			element[XML::KEY_CHILDREN] = text.is_empty() ? Array() : Array({ text });
			element[XML::KEY_TEXT] = text;
			children.push_back(element);
		}
	}
	// The attributes in the order of the record (the columns): a renamed column keeps its place in the file, so a reload
	// gives the columns in the same order and later column edits hit the column the user chose (#873).
	Dictionary ordered;
	for (const KeyValue<Variant, Variant> &kv : record) {
		const String name = DataTableXml::escape_name(String(kv.key));
		if (attributes.has(name)) {
			ordered[name] = attributes[name];
		}
	}
	if (ordered.size() == attributes.size() && ordered.keys() != attributes.keys()) {
		attributes.clear();
		for (const KeyValue<Variant, Variant> &kv : ordered) {
			attributes[kv.key] = kv.value;
		}
	}
}

Variant XMLTreeAdapter::_get_item_data(const Variant &p_node) const {
	if (p_node.get_type() != Variant::DICTIONARY) {
		return p_node;
	}
	const Dictionary element = p_node;
	if (_get_kind(element) == NODE_KIND_VALUE) {
		return String(element.get(XML::KEY_TEXT, String()));
	}
	Dictionary record;
	for (const KeyValue<Variant, Variant> &kv : Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary()))) {
		record[String(DataTableXml::unescape_name(String(kv.key)))] = String(kv.value);
	}
	for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
		if (_xml_adapter_is_text_element(child)) {
			const String name = String(DataTableXml::unescape_name(String(Dictionary(child).get(XML::KEY_NAME, String()))));
			if (!record.has(name)) {
				record[name] = String(Dictionary(child).get(XML::KEY_TEXT, String()));
			}
		}
	}
	return record;
}

PackedStringArray XMLTreeAdapter::_container_path(const PackedStringArray &p_path) const {
	if (!p_path.is_empty()) {
		return p_path;
	}
	LocalVector<Child> roots;
	_collect(_get_root(), roots);
	return roots.size() == 1 ? PackedStringArray({ roots[0].segment }) : p_path;
}

Variant XMLTreeAdapter::get_container(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(_container_path(p_path), node) || node.get_type() != Variant::DICTIONARY) {
		return Variant();
	}
	if (!_is_list(node)) {
		return _get_item_data(node);
	}
	LocalVector<Child> children;
	_collect(node, children);
	Array items;
	for (const Child &child : children) {
		items.push_back(_get_item_data(child.node));
	}
	return items;
}

Error XMLTreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	Variant node;
	Ref<XML> xml = resource;
	if (xml.is_null() || !_resolve(_container_path(p_path), node) || node.get_type() != Variant::DICTIONARY) {
		return ERR_DOES_NOT_EXIST;
	}
	Dictionary element = node;
	if (p_data.get_type() == Variant::DICTIONARY) {
		HashSet<String> element_names;
		_xml_adapter_collect_element_names(element, element_names);
		_xml_adapter_apply(p_data, element, element_names);
		xml->notify_tree_changed();
		return OK;
	}
	if (p_data.get_type() != Variant::ARRAY) {
		return ERR_INVALID_PARAMETER;
	}
	// A list: the row elements, in the order of the rows, take the places of the old ones; further rows follow the last.
	LocalVector<Child> items;
	if (_is_list(element)) {
		_collect(element, items);
	}
	const String tag = _get_item_tag(element);
	HashSet<String> element_names;
	for (const Child &item : items) {
		_xml_adapter_collect_element_names(item.node, element_names);
	}
	const Array data = p_data;
	Array rows;
	for (int row = 0; row < data.size(); row++) {
		const int from = row < p_origin.size() ? p_origin[row] : (p_origin.is_empty() ? row : -1);
		Dictionary item;
		if (from >= 0 && from < (int)items.size()) {
			item = items[from].node;
		} else {
			item[XML::KEY_NAME] = tag;
			item[XML::KEY_TEXT] = String();
		}
		_xml_adapter_apply(data[row], item, element_names);
		rows.push_back(item);
	}
	Array merged;
	int next = 0;
	int after_last = -1;
	for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
		if (child.get_type() == Variant::DICTIONARY && Dictionary(child).get(XML::KEY_NAME, String()) == tag) {
			if (next < rows.size()) {
				merged.push_back(rows[next++]);
			}
			after_last = merged.size();
		} else {
			merged.push_back(child);
		}
	}
	for (after_last = after_last < 0 ? merged.size() : after_last; next < rows.size(); next++) {
		merged.insert(after_last++, rows[next]);
	}
	if (element.has(XML::KEY_CHILDREN)) {
		Array children = element[XML::KEY_CHILDREN];
		children.clear();
		children.append_array(merged);
	} else {
		element[XML::KEY_CHILDREN] = merged;
	}
	xml->notify_tree_changed();
	return OK;
}
