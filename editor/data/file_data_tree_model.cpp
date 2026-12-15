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

#include "core/config/project_settings.h"
#include "core/io/data_layout_column.h"
#include "core/io/data_table.h"
#include "core/io/data_table_load_task.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/text_file.h"
#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"
#include "core/variant/variant.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_formats.h"

// The names of the keys of an XML element tree (core XML): the tag, the attributes, the children.
static const char *const XML_NAME = "name";
static const char *const XML_ATTRIBUTES = "attributes";
static const char *const XML_CHILDREN = "children";

static bool _is_container(const Variant &p_node) {
	return p_node.get_type() == Variant::DICTIONARY || (p_node.get_type() == Variant::ARRAY && [&]() {
		for (const Variant &item : Array(p_node)) {
			if (item.get_type() == Variant::DICTIONARY || item.get_type() == Variant::ARRAY) {
				return true;
			}
		}
		return false;
	}());
}

Ref<EditorDataFormat> FileDataTreeModel::get_format_of(const Ref<Resource> &p_resource) {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	if (p_resource.is_null() || !formats) {
		return Ref<EditorDataFormat>();
	}
	String path = p_resource->get_path();
	if (path.is_empty()) {
		const TextFile *file = Object::cast_to<TextFile>(p_resource.ptr());
		path = file ? file->get_file_path() : String();
	}
	const Ref<EditorDataFormat> format = formats->get_format_for_file(path);
	// A table format (CSV) is the Tables dock's; Markdown has no edits, so the Tree dock does not open it by itself.
	if (format.is_null() || format->get_layout_class() != StringName() || format->get_format_name() == "CSV" || format->get_format_name() == "Markdown") {
		return Ref<EditorDataFormat>();
	}
	return format;
}

bool FileDataTreeModel::is_tree_file(const Ref<Resource> &p_resource) {
	return Object::cast_to<TextFile>(p_resource.ptr()) && EditorDataDocument::is_supported(p_resource) && get_format_of(p_resource).is_valid();
}

bool FileDataTreeModel::is_too_large(const Ref<Resource> &p_resource) {
	const TextFile *file = Object::cast_to<TextFile>(p_resource.ptr());
	if (!file) {
		return false;
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	const char *setting = "data_files/docks/max_file_size_mb";
	const int megabytes = settings && settings->has_setting(setting) ? int(settings->get_setting(setting)) : 4;
	int64_t limit = int64_t(MAX(megabytes, 1)) * 1024 * 1024;
	const int64_t document_limit = DataTableLoadTask::get_document_limit();
	limit = document_limit > 0 ? MIN(limit, document_limit) : limit;
	if (EditorDataDocument::get_text_of(file).length() > limit) {
		return true;
	}
	const String path = p_resource->get_path();
	return path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > limit;
}

bool FileDataTreeModel::text_writes_float(const String &p_text, const String &p_key) {
	const String &text = p_text;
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

bool FileDataTreeModel::json_writes_float(const Resource *p_resource, const String &p_key) {
	const JSON *json = Object::cast_to<JSON>(p_resource);
	return json && text_writes_float(json->get_parsed_text(), p_key);
}

String FileDataTreeModel::escape_segment(const String &p_segment) {
	return p_segment.replace("~", "~0").replace("/", "~1");
}

String FileDataTreeModel::unescape_segment(const String &p_segment) {
	return p_segment.replace("~1", "/").replace("~0", "~");
}

String FileDataTreeModel::join_path(const PackedStringArray &p_path) {
	String text;
	for (int i = 0; i < p_path.size(); i++) {
		text += (i > 0 ? "/" : "") + escape_segment(p_path[i]);
	}
	return text;
}

PackedStringArray FileDataTreeModel::split_path(const String &p_text) {
	PackedStringArray path;
	if (p_text.is_empty()) {
		return path;
	}
	for (const String &segment : p_text.split("/", true)) {
		path.push_back(unescape_segment(segment));
	}
	return path;
}

bool FileDataTreeModel::is_plain_name(const String &p_segment) {
	if (p_segment.is_empty() || is_digit(p_segment[0])) {
		return false;
	}
	for (int i = 0; i < p_segment.length(); i++) {
		const char32_t c = p_segment[i];
		if (!is_ascii_alphanumeric_char(c) && c != '_' && c != '-') {
			return false;
		}
	}
	return true;
}

void FileDataTreeModel::setup(const Ref<EditorDataFormat> &p_format, const String &p_text) {
	format = p_format;
	source = p_text;
	xml = format.is_valid() && format->get_format_name() == "XML";
	ini = format.is_valid() && format->get_format_name() == "INI";
	tree = format.is_valid() ? format->get_tree_from_text(p_text) : Variant();
}

// The tree

bool FileDataTreeModel::_is_leaf_element(const Variant &p_element) const {
	// An element without attributes whose children are text only: its text is its value.
	const Dictionary element = p_element;
	if (!Dictionary(element.get(XML_ATTRIBUTES, Dictionary())).is_empty()) {
		return false;
	}
	for (const Variant &child : Array(element.get(XML_CHILDREN, Array()))) {
		if (child.get_type() != Variant::STRING) {
			return false;
		}
	}
	return true;
}

FileDataTreeModel::NodeKind FileDataTreeModel::_get_kind(const Variant &p_node) const {
	if (p_node.get_type() == Variant::DICTIONARY) {
		return xml && _is_leaf_element(p_node) ? NODE_KIND_VALUE : NODE_KIND_NAMED;
	}
	return p_node.get_type() == Variant::ARRAY && _is_container(p_node) ? NODE_KIND_INDEXED : NODE_KIND_VALUE;
}

Variant FileDataTreeModel::_get_root() const {
	if (!xml) {
		return tree;
	}
	Dictionary root;
	Array children;
	if (tree.get_type() == Variant::DICTIONARY) {
		children.push_back(tree);
	}
	root[XML_ATTRIBUTES] = Dictionary();
	root[XML_CHILDREN] = children;
	return root;
}

void FileDataTreeModel::_get_children(const Variant &p_node, LocalVector<Child> &r_children, bool p_list_items) const {
	if (xml && p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary element = p_node;
		const Dictionary attributes = element.get(XML_ATTRIBUTES, Dictionary());
		for (const Variant &name : attributes.get_key_list()) {
			Child child;
			child.segment = "@" + String(name);
			child.key = child.segment;
			child.node = attributes[name];
			r_children.push_back(child);
		}
		const Array children = element.get(XML_CHILDREN, Array());
		for (int i = 0; i < children.size(); i++) {
			Child child;
			child.segment = itos(i);
			child.node = children[i];
			child.key = child.node.get_type() == Variant::DICTIONARY ? String(Dictionary(child.node).get(XML_NAME, String())) : String("#text");
			child.kind = _get_kind(child.node);
			r_children.push_back(child);
		}
		return;
	}
	if (p_node.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_node;
		for (const Variant &key : dictionary.get_key_list()) {
			Child child;
			child.segment = String(key);
			child.key = child.segment;
			child.node = dictionary[key];
			child.kind = _get_kind(child.node);
			r_children.push_back(child);
		}
	} else if (p_node.get_type() == Variant::ARRAY && (p_list_items || _is_container(p_node))) {
		const Array array = p_node;
		for (int i = 0; i < array.size(); i++) {
			Child child;
			child.segment = itos(i);
			child.key = child.segment;
			child.node = array[i];
			child.kind = _get_kind(child.node);
			r_children.push_back(child);
		}
	}
}

bool FileDataTreeModel::_resolve(const PackedStringArray &p_path, Variant &r_node) const {
	if (tree.get_type() == Variant::NIL) {
		return false;
	}
	r_node = _get_root();
	for (int i = 0; i < p_path.size(); i++) {
		const String &segment = p_path[i];
		LocalVector<Child> children;
		_get_children(r_node, children, i == 0);
		bool found = false;
		for (const Child &child : children) {
			if (child.segment == segment) {
				r_node = child.node;
				found = true;
				break;
			}
		}
		if (!found) {
			return false;
		}
	}
	return true;
}

FileDataTreeModel::NodeKind FileDataTreeModel::get_kind(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node)) {
		return NODE_KIND_VALUE;
	}
	return p_path.is_empty() && (xml || node.get_type() == Variant::DICTIONARY) ? NODE_KIND_NAMED : _get_kind(node);
}

bool FileDataTreeModel::get_entry(const PackedStringArray &p_path, Entry &r_entry) const {
	Variant node;
	if (!_resolve(p_path, node)) {
		return false;
	}
	r_entry.segment = p_path.is_empty() ? String() : p_path[p_path.size() - 1];
	r_entry.key = r_entry.segment;
	r_entry.kind = get_kind(p_path);
	r_entry.child_count = get_child_count(p_path);
	if (xml && !p_path.is_empty() && node.get_type() == Variant::DICTIONARY) {
		r_entry.key = String(Dictionary(node).get(XML_NAME, String()));
	}
	return true;
}

int FileDataTreeModel::get_child_count(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node) || (!p_path.is_empty() && _get_kind(node) == NODE_KIND_VALUE)) {
		return 0;
	}
	LocalVector<Child> children;
	_get_children(node, children, p_path.is_empty());
	return children.size();
}

void FileDataTreeModel::get_children(const PackedStringArray &p_path, int p_from, int p_count, LocalVector<Entry> &r_entries) const {
	Variant node;
	if (!_resolve(p_path, node) || (!p_path.is_empty() && _get_kind(node) == NODE_KIND_VALUE)) {
		return;
	}
	LocalVector<Child> children;
	_get_children(node, children, p_path.is_empty());
	const int end = p_count < 0 ? (int)children.size() : MIN((int)children.size(), p_from + p_count);
	for (int i = MAX(p_from, 0); i < end; i++) {
		Entry entry;
		entry.segment = children[i].segment;
		entry.key = children[i].key;
		entry.kind = children[i].kind;
		if (entry.kind != NODE_KIND_VALUE) {
			LocalVector<Child> grandchildren;
			_get_children(children[i].node, grandchildren);
			entry.child_count = grandchildren.size();
		}
		r_entries.push_back(entry);
	}
}

int FileDataTreeModel::get_row_count() const {
	if (!xml) {
		return get_child_count(PackedStringArray());
	}
	int count = 0;
	LocalVector<Entry> entries;
	get_children(PackedStringArray({ "0" }), 0, -1, entries);
	for (const Entry &entry : entries) {
		count += entry.segment.begins_with("@") ? 0 : 1;
	}
	return count;
}

Variant FileDataTreeModel::get_value(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node)) {
		return Variant();
	}
	if (xml && node.get_type() == Variant::DICTIONARY && !p_path.is_empty()) {
		String text;
		for (const Variant &child : Array(Dictionary(node).get(XML_CHILDREN, Array()))) {
			if (child.get_type() == Variant::STRING) {
				text += String(child);
			}
		}
		return _get_kind(node) == NODE_KIND_VALUE ? Variant(text) : node;
	}
	if (ini && node.get_type() == Variant::STRING) {
		const String text = String(node).strip_edges();
		const String lower = text.to_lower();
		if (lower == "true" || lower == "false") {
			return lower == "true";
		}
		if (text.is_valid_int()) {
			return text.to_int();
		}
		return text.is_valid_float() && !text.begins_with("+") && !text.ends_with(".") ? Variant(text.to_float()) : node;
	}
	if (node.get_type() != Variant::FLOAT || p_path.is_empty() || !format.is_valid() || format->get_format_name() != "JSON") {
		return node;
	}
	// A whole JSON number written without a decimal point is an int, as in the Tables dock; edits keep it an int.
	const double number = node;
	if (Math::is_finite(number) && number == Math::floor(number) && Math::abs(number) < 9007199254740992.0 && !text_writes_float(source, p_path[p_path.size() - 1])) {
		return int64_t(number);
	}
	return node;
}

Variant FileDataTreeModel::get_container(const PackedStringArray &p_path) const {
	Variant node;
	if (!_resolve(p_path, node) || node.get_type() == Variant::NIL) {
		return Variant();
	}
	return node.get_type() == Variant::DICTIONARY || node.get_type() == Variant::ARRAY ? node.duplicate(true) : node;
}

String FileDataTreeModel::format_path(const PackedStringArray &p_path) const {
	const String name = format.is_valid() ? format->get_format_name() : String();
	if (xml) {
		String text;
		Variant node = _get_root();
		for (const String &segment : p_path) {
			LocalVector<Child> children;
			_get_children(node, children);
			for (const Child &child : children) {
				if (child.segment != segment) {
					continue;
				}
				if (segment.begins_with("@")) {
					text += "/" + segment;
				} else {
					int same = 0;
					int position = 0;
					for (const Child &other : children) {
						if (other.key == child.key && !other.segment.begins_with("@")) {
							same++;
							position = other.segment == segment ? same : position;
						}
					}
					text += "/" + child.key + (same > 1 ? vformat("[%d]", position) : String());
				}
				node = child.node;
				break;
			}
		}
		return text.is_empty() ? String("/") : text;
	}
	if (name == "INI" || name == "CFG") {
		// A section as its header (nested sections joined with `/`), a key after the header of its section.
		const PackedStringArray section = get_kind(p_path) == NODE_KIND_NAMED ? p_path : p_path.slice(0, MAX(p_path.size() - 1, 0));
		const String header = section.is_empty() ? String() : "[" + String("/").join(section) + "]";
		return get_kind(p_path) == NODE_KIND_NAMED ? header : (header.is_empty() ? String() : header + " ") + (p_path.is_empty() ? String() : p_path[p_path.size() - 1]);
	}
	if (name == "TOML") {
		// A table as its header `[a.b]`, an array of tables as `[[a]]`, its items as `[[a]][1]`, a key as a dotted key.
		const NodeKind kind = get_kind(p_path);
		if (kind == NODE_KIND_NAMED && !p_path.is_empty()) {
			const PackedStringArray parent = p_path.slice(0, p_path.size() - 1);
			return get_kind(parent) == NODE_KIND_INDEXED ? "[[" + _dotted_path(parent, true) + "]][" + p_path[p_path.size() - 1] + "]" : "[" + _dotted_path(p_path, true) + "]";
		}
		return kind == NODE_KIND_INDEXED ? "[[" + _dotted_path(p_path, true) + "]]" : _dotted_path(p_path, true);
	}
	return _dotted_path(p_path);
}

String FileDataTreeModel::_dotted_path(const PackedStringArray &p_path, bool p_toml) {
	String text;
	for (const String &segment : p_path) {
		if (segment.is_valid_int() && !text.is_empty()) {
			text += "[" + segment + "]";
		} else if (is_plain_name(segment)) {
			text += (text.is_empty() ? "" : ".") + segment;
		} else {
			text += p_toml ? (text.is_empty() ? "" : ".") + String("\"") + segment.c_escape() + "\"" : "[\"" + segment.c_escape() + "\"]";
		}
	}
	return text;
}

void FileDataTreeModel::_find_in(const Variant &p_node, const String &p_query, int p_max, PackedStringArray &r_path, Vector<PackedStringArray> &r_paths) const {
	LocalVector<Child> children;
	_get_children(p_node, children, r_path.is_empty());
	for (const Child &child : children) {
		if ((int)r_paths.size() >= p_max) {
			return;
		}
		r_path.push_back(child.segment);
		bool matches = child.key.to_lower().contains(p_query);
		if (!matches && child.kind == NODE_KIND_VALUE) {
			PackedStringArray path = r_path;
			matches = get_value_text(get_value(path)).to_lower().contains(p_query);
		}
		if (matches) {
			r_paths.push_back(r_path);
		}
		if (child.kind != NODE_KIND_VALUE) {
			_find_in(child.node, p_query, p_max, r_path, r_paths);
		}
		r_path.resize(r_path.size() - 1);
	}
}

Vector<PackedStringArray> FileDataTreeModel::find(const String &p_query, int p_max) const {
	Vector<PackedStringArray> paths;
	if (tree.get_type() == Variant::NIL || p_query.is_empty()) {
		return paths;
	}
	PackedStringArray path;
	_find_in(_get_root(), p_query.to_lower(), p_max, path, paths);
	return paths;
}

// Tables

bool FileDataTreeModel::_has_table_in(const Variant &p_node, int p_depth) const {
	if (p_depth > 8) {
		return false;
	}
	LocalVector<Child> children;
	_get_children(p_node, children);
	if (children.is_empty()) {
		return false;
	}
	bool all_named = true;
	bool has_field = false;
	for (const Child &child : children) {
		all_named = all_named && child.kind == NODE_KIND_NAMED;
		if (child.kind == NODE_KIND_NAMED) {
			LocalVector<Child> fields;
			_get_children(child.node, fields);
			has_field = has_field || !fields.is_empty();
		}
	}
	const bool is_list = p_node.get_type() == Variant::ARRAY;
	if (all_named && has_field) {
		if (xml) {
			// Two or more elements of one tag below an element: its rows.
			bool same = children.size() >= 2;
			for (const Child &child : children) {
				same = same && child.key == children[0].key;
			}
			if (same) {
				return true;
			}
		} else if (is_list) {
			// A list of records with a key that every record has.
			const Dictionary first = children[0].node;
			for (const Variant &key : first.get_key_list()) {
				bool shared = true;
				for (const Child &child : children) {
					shared = shared && Dictionary(child.node).has(key);
				}
				if (shared) {
					return true;
				}
			}
			return false; // The rows of a list are not tables.
		}
	}
	// The rows of a map of records are no tables, but a list inside them may be.
	const bool rows = all_named && has_field && !is_list;
	for (const Child &child : children) {
		if (child.kind == NODE_KIND_INDEXED || (child.kind == NODE_KIND_NAMED && !rows)) {
			if (_has_table_in(child.node, p_depth + 1)) {
				return true;
			}
		}
	}
	return false;
}

bool FileDataTreeModel::holds_table() const {
	if (!format.is_valid() || tree.get_type() == Variant::NIL) {
		return false;
	}
	const String name = format->get_format_name();
	if (name == "CSV") {
		return true;
	}
	if (name == "CFG") {
		return false;
	}
	if (name == "INI") {
		// Numbered sections (`[items/0]`, `[items.1]`, `[item_1]`) are a table (#823 decision of 2026-12-15); named sections are a tree.
		const Dictionary sections = tree;
		for (const Variant &key : sections.get_key_list()) {
			const String name = key;
			const int cut = MAX(name.rfind_char('_'), MAX(name.rfind_char('.'), name.rfind_char('/')));
			if (cut > 0 && name.substr(cut + 1).is_valid_int()) {
				return true;
			}
			if (_is_container(sections[key]) && sections[key].get_type() == Variant::ARRAY) {
				return true; // The numbered sections of one name are read as a list.
			}
			if (sections[key].get_type() == Variant::DICTIONARY) {
				for (const Variant &child : Dictionary(sections[key]).get_key_list()) {
					if (String(child).is_valid_int() && Dictionary(sections[key])[child].get_type() == Variant::DICTIONARY) {
						return true;
					}
				}
			}
		}
		return false;
	}
	if (!xml && tree.get_type() == Variant::DICTIONARY) {
		// A single record with plain values is a table of one row (#823 decision of 2026-12-15).
		const Dictionary record = tree;
		bool plain = !record.is_empty();
		for (const Variant &key : record.get_key_list()) {
			plain = plain && !_is_container(record[key]);
		}
		if (plain) {
			return true;
		}
	}
	return _has_table_in(_get_root(), 0);
}

// Attributes and nodes

void FileDataTreeModel::get_attributes(const PackedStringArray &p_path, Vector<Attribute> &r_attributes, const Ref<DataLayout> &p_layout) const {
	LocalVector<Entry> entries;
	get_children(p_path, 0, -1, entries);
	for (const Entry &entry : entries) {
		if (entry.kind != NODE_KIND_VALUE) {
			continue;
		}
		PackedStringArray path = p_path;
		path.push_back(entry.segment);
		Attribute attribute;
		attribute.segment = entry.segment;
		attribute.name = entry.key;
		attribute.value = get_value(path);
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

void FileDataTreeModel::get_nodes(const PackedStringArray &p_path, LocalVector<Entry> &r_nodes) const {
	LocalVector<Entry> entries;
	get_children(p_path, 0, -1, entries);
	for (const Entry &entry : entries) {
		if (entry.kind != NODE_KIND_VALUE) {
			r_nodes.push_back(entry);
		}
	}
}

bool FileDataTreeModel::has_nodes(const PackedStringArray &p_path) const {
	// A node with very many children is taken as expandable without looking at all of them.
	constexpr int SCAN_LIMIT = 2000;
	LocalVector<Entry> entries;
	get_children(p_path, 0, SCAN_LIMIT, entries);
	for (const Entry &entry : entries) {
		if (entry.kind != NODE_KIND_VALUE) {
			return true;
		}
	}
	return (int)entries.size() >= SCAN_LIMIT;
}

int FileDataTreeModel::count_nodes(const PackedStringArray &p_path) const {
	LocalVector<Entry> nodes;
	get_nodes(p_path, nodes);
	int count = nodes.size();
	for (const Entry &node : nodes) {
		PackedStringArray path = p_path;
		path.push_back(node.segment);
		count += count_nodes(path);
	}
	return count;
}

bool FileDataTreeModel::is_record_list(const PackedStringArray &p_path) const {
	if (get_kind(p_path) != NODE_KIND_INDEXED) {
		return false;
	}
	LocalVector<Entry> entries;
	get_children(p_path, 0, -1, entries);
	if (entries.is_empty()) {
		return false;
	}
	for (const Entry &entry : entries) {
		if (entry.kind != NODE_KIND_NAMED) {
			return false;
		}
	}
	return true;
}

Vector<Variant::Type> FileDataTreeModel::get_attribute_types(const PackedStringArray &p_path) const {
	Vector<Variant::Type> types;
	if (xml) {
		types.push_back(Variant::STRING); // An XML file holds text only.
		return types;
	}
	for (const Variant::Type type : { Variant::STRING, Variant::INT, Variant::FLOAT, Variant::BOOL, Variant::ARRAY, Variant::NIL }) {
		types.push_back(type);
	}
	return types;
}

bool FileDataTreeModel::find_match(const String &p_query, int p_index, PackedStringArray &r_node, String &r_attribute) const {
	const Vector<PackedStringArray> found = find(p_query, 500);
	if (found.is_empty()) {
		return false;
	}
	r_node = found[Math::posmod(p_index, found.size())];
	r_attribute = String();
	if (!r_node.is_empty() && get_kind(r_node) == NODE_KIND_VALUE) {
		r_attribute = r_node[r_node.size() - 1];
		r_node.resize(r_node.size() - 1);
	}
	return true;
}

String FileDataTreeModel::get_delete_question(const PackedStringArray &p_path) const {
	const int count = p_path.is_empty() ? 0 : get_child_count(p_path);
	if (count == 0) {
		return String();
	}
	return vformat(TTR("Delete \"%s\" and the %d entries in it?"), p_path[p_path.size() - 1], count);
}

String FileDataTreeModel::get_unique_name(const PackedStringArray &p_path, const String &p_base) const {
	LocalVector<Entry> entries;
	get_children(p_path, 0, -1, entries);
	HashSet<String> names;
	for (const Entry &entry : entries) {
		names.insert(entry.key);
		names.insert(entry.segment);
	}
	String name = p_base;
	for (int index = 2; names.has(name); index++) {
		name = vformat("%s_%d", p_base, index);
	}
	return name;
}

// Edits

PackedStringArray FileDataTreeModel::_to_edit_path(const PackedStringArray &p_path) const {
	if (!xml) {
		return p_path;
	}
	PackedStringArray path;
	for (int i = 0; i < p_path.size(); i++) {
		if (i == 0) {
			continue; // The root element is the tree itself.
		}
		if (p_path[i].begins_with("@")) {
			path.push_back(XML_ATTRIBUTES);
			path.push_back(p_path[i].substr(1));
		} else {
			path.push_back(XML_CHILDREN);
			path.push_back(p_path[i]);
		}
	}
	return path;
}

String FileDataTreeModel::get_new_segment(const PackedStringArray &p_path, const String &p_key) const {
	Variant node;
	if (!_resolve(p_path, node)) {
		return p_key;
	}
	if (xml && node.get_type() == Variant::DICTIONARY) {
		return itos(Array(Dictionary(node).get(XML_CHILDREN, Array())).size());
	}
	return get_kind(p_path) == NODE_KIND_INDEXED ? itos(get_child_count(p_path)) : p_key;
}

String FileDataTreeModel::get_renamed_segment(const PackedStringArray &p_path, const String &p_key) const {
	if (xml && !p_path.is_empty()) {
		return p_path[p_path.size() - 1].begins_with("@") ? "@" + p_key.trim_prefix("@") : p_path[p_path.size() - 1];
	}
	return p_key;
}

String FileDataTreeModel::get_refusal(const PackedStringArray &p_path, bool p_remove) const {
	if (xml && p_path.size() <= 1) {
		return p_remove ? TTR("The root element cannot be deleted: the file would be empty.") : TTR("The root element cannot be moved, renamed or duplicated: a file has one root element.");
	}
	return String();
}

Dictionary FileDataTreeModel::make_set_value(const PackedStringArray &p_path, const Variant &p_value) const {
	PackedStringArray path = _to_edit_path(p_path);
	if (xml) {
		Variant node;
		if (_resolve(p_path, node) && node.get_type() == Variant::DICTIONARY && !p_path.is_empty()) {
			// The text of a text-only element; an empty element gets one.
			path.push_back(XML_CHILDREN);
			if (Array(Dictionary(node).get(XML_CHILDREN, Array())).is_empty()) {
				return EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, path, String(), String(p_value));
			}
			path.push_back("0");
		}
		return EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path, String(), String(p_value));
	}
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path, String(), p_value);
}

Dictionary FileDataTreeModel::make_add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) const {
	PackedStringArray path = _to_edit_path(p_path);
	if (xml && p_value.get_type() != Variant::DICTIONARY) {
		// A new value of an element is an attribute.
		path.push_back(XML_ATTRIBUTES);
		return EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, path, p_key.trim_prefix("@"), String(p_value));
	}
	if (xml) {
		path.push_back(XML_CHILDREN);
		return EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, path, String(), p_value);
	}
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, path, p_key, p_value);
}

Dictionary FileDataTreeModel::make_add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) const {
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_CONTAINER, _to_edit_path(p_path), p_key, p_kind == NODE_KIND_INDEXED ? Variant(Array()) : Variant(Dictionary()));
}

Dictionary FileDataTreeModel::make_rename(const PackedStringArray &p_path, const String &p_key) const {
	PackedStringArray path = _to_edit_path(p_path);
	if (xml) {
		Variant node;
		if (!p_path.is_empty() && !p_path[p_path.size() - 1].begins_with("@") && _resolve(p_path, node) && node.get_type() == Variant::DICTIONARY) {
			path.push_back(XML_NAME); // The tag of an element.
			return EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, path, String(), p_key);
		}
		return EditorDataFormat::make_edit(EditorDataFormat::ACTION_RENAME, path, p_key.trim_prefix("@"));
	}
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_RENAME, path, p_key);
}

Dictionary FileDataTreeModel::make_remove(const PackedStringArray &p_path) const {
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, _to_edit_path(p_path));
}

Dictionary FileDataTreeModel::make_move(const PackedStringArray &p_path, int p_index) const {
	int index = p_index;
	if (xml && p_path.size() > 1) {
		// The index counts the attributes first; the children of the element follow them.
		PackedStringArray parent = p_path.slice(0, p_path.size() - 1);
		Variant node;
		if (_resolve(parent, node) && node.get_type() == Variant::DICTIONARY) {
			index = MAX(0, p_index - int(Dictionary(Dictionary(node).get(XML_ATTRIBUTES, Dictionary())).size()));
		}
	}
	return EditorDataFormat::make_edit(EditorDataFormat::ACTION_MOVE, _to_edit_path(p_path), String(), Variant(), index);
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

String FileDataTreeModel::get_type_name(Variant::Type p_type) {
	return p_type == Variant::NIL ? String("null") : Variant::get_type_name(p_type);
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
