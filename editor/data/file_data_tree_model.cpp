/**************************************************************************/
/*  file_data_tree_model.cpp                                              */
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

#include "file_data_tree_model.h"

#include "core/io/csv_format.h"
#include "core/io/data_layout_column.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"
#include "core/variant/variant.h"
#include "editor/data/editor_data_document.h"

bool FileDataTreeModel::is_tree_file(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || Object::cast_to<CSV>(p_resource.ptr())) {
		return false;
	}
	if (!EditorDataDocument::is_supported(p_resource)) {
		return false;
	}
	const INI *ini = Object::cast_to<INI>(p_resource.ptr());
	if (ini && !ini->is_recognized_path(ini->get_path())) {
		return false; // Nothing to save the edits to.
	}
	return DataTreeAdapter::create_for(p_resource).is_valid();
}

Ref<DataTreeAdapter> FileDataTreeModel::create_adapter(const Ref<Resource> &p_resource) {
	if (!is_tree_file(p_resource)) {
		return Ref<DataTreeAdapter>();
	}
	return DataTreeAdapter::create_for(p_resource);
}

bool FileDataTreeModel::json_writes_float(const Resource *p_resource, const String &p_key) {
	const JSON *json = Object::cast_to<JSON>(p_resource);
	if (!json) {
		return false;
	}
	const String text = json->get_parsed_text();
	const String quoted = "\"" + p_key.json_escape() + "\"";
	const int length = text.length();
	for (int from = text.find(quoted); from != -1; from = text.find(quoted, from + quoted.length())) {
		int i = from + quoted.length();
		while (i < length && is_whitespace(text[i])) {
			i++;
		}
		if (i >= length || text[i] != ':') {
			continue;
		}
		i++;
		while (i < length && is_whitespace(text[i])) {
			i++;
		}
		for (int end = (i < length && text[i] == '-') ? i + 1 : i; end < length && (is_digit(text[end]) || text[end] == '.' || text[end] == 'e' || text[end] == 'E' || text[end] == '+' || text[end] == '-'); end++) {
			if (text[end] == '.' || text[end] == 'e' || text[end] == 'E') {
				return true;
			}
		}
	}
	return false;
}

Variant FileDataTreeModel::get_value(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	ERR_FAIL_NULL_V(p_adapter, Variant());
	const Variant value = p_adapter->get_value(p_path);
	if (value.get_type() != Variant::FLOAT || p_path.is_empty()) {
		return value;
	}
	// A whole JSON number written without a decimal point is an int, as in the Tables dock; edits keep it an int.
	const double number = value;
	const Resource *resource = p_adapter->get_resource().ptr();
	if (Math::is_finite(number) && number == Math::floor(number) && Math::abs(number) < 9007199254740992.0 && Object::cast_to<JSON>(resource) && !json_writes_float(resource, p_path[p_path.size() - 1])) {
		return int64_t(number);
	}
	return value;
}

void FileDataTreeModel::get_attributes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, Vector<Attribute> &r_attributes, const Ref<DataLayout> &p_layout) {
	ERR_FAIL_NULL(p_adapter);
	LocalVector<DataTreeAdapter::Entry> entries;
	p_adapter->get_children(p_path, 0, -1, entries);
	for (const DataTreeAdapter::Entry &entry : entries) {
		if (entry.kind != DataTreeAdapter::NODE_KIND_VALUE) {
			continue;
		}
		PackedStringArray path = p_path;
		path.push_back(entry.segment);
		Attribute attribute;
		attribute.segment = entry.segment;
		attribute.name = entry.key;
		attribute.value = get_value(p_adapter, path);
		attribute.type = attribute.value.get_type();
		const Ref<DataLayoutColumn> column = p_layout.is_valid() ? p_layout->get_column(entry.key) : Ref<DataLayoutColumn>();
		if (column.is_valid() && column->get_value_type() != Variant::NIL) {
			attribute.type = column->get_value_type();
			Variant typed;
			if (attribute.value.get_type() == Variant::STRING && parse_value(attribute.value, attribute.type, typed)) {
				attribute.value = typed;
			}
		}
		r_attributes.push_back(attribute);
	}
}

String FileDataTreeModel::read_typed_value(const Ref<DataLayout> &p_layout, const String &p_name, const Variant &p_old_value, const String &p_text, Variant &r_value) {
	const Ref<DataLayoutColumn> column = p_layout.is_valid() ? p_layout->get_column(p_name) : Ref<DataLayoutColumn>();
	if (column.is_valid() && column->get_value_type() != Variant::NIL) {
		if (parse_value(p_text, column->get_value_type(), r_value)) {
			return String();
		}
		return vformat(TTR("\"%s\" does not fit \"%s\": the DataLayout gives it the type %s. The old value stays."), p_text, p_name, get_type_name(column->get_value_type()));
	}
	const Variant::Type type = p_old_value.get_type() == Variant::NIL ? Variant::STRING : p_old_value.get_type();
	if (parse_value(p_text, type, r_value)) {
		return String();
	}
	return vformat(TTR("\"%s\" is not a valid %s."), p_text, get_type_name(type));
}

Dictionary FileDataTreeModel::make_record(const Ref<DataLayout> &p_layout) {
	Dictionary record;
	if (p_layout.is_null()) {
		return record;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		Variant value = String();
		if (column->get_value_type() != Variant::NIL) {
			Callable::CallError error;
			Variant::construct(column->get_value_type(), value, nullptr, 0, error);
		}
		record[String(column->get_name())] = value;
	}
	return record;
}

bool FileDataTreeModel::attribute_matches(const Attribute &p_attribute, const String &p_query) {
	return p_query.is_empty() || p_attribute.name.to_lower().contains(p_query) || get_value_text(p_attribute.value).to_lower().contains(p_query);
}

bool FileDataTreeModel::find_match(const DataTreeAdapter *p_adapter, const String &p_query, int p_index, PackedStringArray &r_node, String &r_attribute) {
	ERR_FAIL_NULL_V(p_adapter, false);
	const Vector<PackedStringArray> found = p_adapter->find(p_query, 500);
	if (found.is_empty()) {
		return false;
	}
	r_node = found[Math::posmod(p_index, found.size())];
	r_attribute = String();
	if (!r_node.is_empty() && p_adapter->get_kind(r_node) == DataTreeAdapter::NODE_KIND_VALUE) {
		r_attribute = r_node[r_node.size() - 1];
		r_node.resize(r_node.size() - 1);
	}
	return true;
}

String FileDataTreeModel::get_delete_question(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	ERR_FAIL_NULL_V(p_adapter, String());
	const int count = p_path.is_empty() ? 0 : p_adapter->get_child_count(p_path);
	if (count == 0) {
		return String();
	}
	return vformat(TTR("Delete \"%s\" and the %d entries in it?"), p_path[p_path.size() - 1], count);
}

void FileDataTreeModel::get_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, LocalVector<DataTreeAdapter::Entry> &r_nodes) {
	ERR_FAIL_NULL(p_adapter);
	LocalVector<DataTreeAdapter::Entry> entries;
	p_adapter->get_children(p_path, 0, -1, entries);
	for (const DataTreeAdapter::Entry &entry : entries) {
		if (entry.kind != DataTreeAdapter::NODE_KIND_VALUE) {
			r_nodes.push_back(entry);
		}
	}
}

bool FileDataTreeModel::has_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	ERR_FAIL_NULL_V(p_adapter, false);
	// A node with very many children is taken as expandable without looking at all of them.
	constexpr int SCAN_LIMIT = 2000;
	LocalVector<DataTreeAdapter::Entry> entries;
	p_adapter->get_children(p_path, 0, SCAN_LIMIT, entries);
	for (const DataTreeAdapter::Entry &entry : entries) {
		if (entry.kind != DataTreeAdapter::NODE_KIND_VALUE) {
			return true;
		}
	}
	return (int)entries.size() >= SCAN_LIMIT;
}

int FileDataTreeModel::count_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	LocalVector<DataTreeAdapter::Entry> nodes;
	get_nodes(p_adapter, p_path, nodes);
	int count = nodes.size();
	for (const DataTreeAdapter::Entry &node : nodes) {
		PackedStringArray path = p_path;
		path.push_back(node.segment);
		count += count_nodes(p_adapter, path);
	}
	return count;
}

bool FileDataTreeModel::is_record_list(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	ERR_FAIL_NULL_V(p_adapter, false);
	if (p_adapter->get_kind(p_path) != DataTreeAdapter::NODE_KIND_INDEXED) {
		return false;
	}
	LocalVector<DataTreeAdapter::Entry> entries;
	p_adapter->get_children(p_path, 0, -1, entries);
	if (entries.is_empty()) {
		return false;
	}
	for (const DataTreeAdapter::Entry &entry : entries) {
		if (entry.kind != DataTreeAdapter::NODE_KIND_NAMED) {
			return false;
		}
	}
	return true;
}

String FileDataTreeModel::get_type_name(Variant::Type p_type) {
	return p_type == Variant::NIL ? String("null") : Variant::get_type_name(p_type);
}

Vector<Variant::Type> FileDataTreeModel::get_attribute_types(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path) {
	Vector<Variant::Type> types;
	const PackedInt32Array allowed = p_adapter ? p_adapter->get_value_types(p_path) : PackedInt32Array();
	for (const Variant::Type type : { Variant::STRING, Variant::INT, Variant::FLOAT, Variant::BOOL, Variant::ARRAY, Variant::NIL }) {
		if (allowed.is_empty() || allowed.has(type)) {
			types.push_back(type);
		}
	}
	return types;
}

String FileDataTreeModel::get_value_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL: {
			return "null";
		}
		case Variant::BOOL: {
			return bool(p_value) ? U"☑" : U"☐";
		}
		case Variant::FLOAT: {
			String text = String(p_value);
			if (!text.contains_char('.') && !text.contains_char('e') && !text.contains("inf") && !text.contains("nan")) {
				text += ".0";
			}
			return text;
		}
		case Variant::ARRAY: {
			return JSON::stringify(p_value);
		}
		default: {
			return String(p_value).replace("\n", " ");
		}
	}
}

bool FileDataTreeModel::parse_value(const String &p_text, Variant::Type p_type, Variant &r_value) {
	const String text = p_text.strip_edges();
	switch (p_type) {
		case Variant::NIL: {
			r_value = Variant();
			return true;
		}
		case Variant::BOOL: {
			const String lower = text.to_lower();
			if (lower == "true" || lower == "1") {
				r_value = true;
				return true;
			}
			if (lower == "false" || lower == "0") {
				r_value = false;
				return true;
			}
			return false;
		}
		case Variant::INT: {
			if (!text.is_valid_int()) {
				return false;
			}
			r_value = text.to_int();
			return true;
		}
		case Variant::FLOAT: {
			if (!text.is_valid_float()) {
				return false;
			}
			r_value = text.to_float();
			return true;
		}
		case Variant::ARRAY: {
			const Variant parsed = JSON::parse_string(text);
			if (parsed.get_type() != Variant::ARRAY) {
				return false;
			}
			r_value = parsed;
			return true;
		}
		default: {
			r_value = p_text;
			return true;
		}
	}
}

bool FileDataTreeModel::convert_value(const Variant &p_value, Variant::Type p_type, Variant &r_value) {
	if (p_value.get_type() == p_type) {
		r_value = p_value;
		return true;
	}
	switch (p_type) {
		case Variant::NIL: {
			r_value = Variant();
			return true;
		}
		case Variant::STRING: {
			r_value = p_value.get_type() == Variant::NIL ? String() : (p_value.get_type() == Variant::ARRAY ? JSON::stringify(p_value) : String(p_value));
			return true;
		}
		case Variant::ARRAY: {
			Array list;
			if (p_value.get_type() != Variant::NIL) {
				list.push_back(p_value);
			}
			r_value = list;
			return true;
		}
		case Variant::BOOL: {
			if (p_value.get_type() == Variant::STRING) {
				return parse_value(p_value, p_type, r_value);
			}
			if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
				r_value = double(p_value) != 0.0;
				return true;
			}
			r_value = false;
			return p_value.get_type() == Variant::NIL;
		}
		case Variant::INT:
		case Variant::FLOAT: {
			if (p_value.get_type() == Variant::STRING) {
				return parse_value(p_value, p_type, r_value);
			}
			if (p_value.get_type() == Variant::BOOL || p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
				if (p_type == Variant::INT) {
					r_value = int64_t(p_value);
				} else {
					r_value = double(p_value);
				}
				return true;
			}
			if (p_value.get_type() == Variant::NIL) {
				r_value = p_type == Variant::INT ? Variant(int64_t(0)) : Variant(0.0);
				return true;
			}
			return false;
		}
		default: {
			return false;
		}
	}
}

String FileDataTreeModel::get_unique_name(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, const String &p_base) {
	ERR_FAIL_NULL_V(p_adapter, p_base);
	LocalVector<DataTreeAdapter::Entry> entries;
	p_adapter->get_children(p_path, 0, -1, entries);
	HashSet<String> names;
	for (const DataTreeAdapter::Entry &entry : entries) {
		names.insert(entry.key);
		names.insert(entry.segment);
	}
	String name = p_base;
	for (int index = 2; names.has(name); index++) {
		name = vformat("%s_%d", p_base, index);
	}
	return name;
}

String FileDataTreeModel::elide_middle(const String &p_text, int p_max_length) {
	if (p_max_length < 5 || p_text.length() <= p_max_length) {
		return p_text;
	}
	// The ending stays visible: two thirds of the room go to the start.
	const int tail = (p_max_length - 1) / 3;
	const int head = p_max_length - 1 - tail;
	return p_text.left(head) + String::chr(0x2026) + p_text.right(tail);
}

String FileDataTreeModel::get_comment_question(const String &p_file, int p_comments, const String &p_node) {
	const String repeat = TTR("After \"Edit Anyway\", repeat the edit.");
	if (p_node.is_empty()) {
		return vformat(TTR("This edit rewrites %s. %d comments will be removed."), p_file, p_comments) + "\n" + repeat;
	}
	return vformat(TTR("This value of %s cannot be replaced on its own: the edit rewrites %s. The comments of %s may change, %d comments of the file will be removed."), p_node, p_file, p_node, p_comments) + "\n" + repeat;
}
