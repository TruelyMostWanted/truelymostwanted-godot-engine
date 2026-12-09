/**************************************************************************/
/*  data_table_nodes.cpp                                                  */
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

#include "core/io/data_table.h"
#include "core/io/number_text.h"
#include "core/io/property_filter.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_text_serializer.h"
#include "core/object/class_db.h"
#include "scene/main/node.h" // Node tables need the node API; core includes it like resource.cpp does.

namespace {

const StringName &_nodes_path_column() {
	static const StringName column = "node_path";
	return column;
}

void _nodes_collect(Node *p_node, bool p_recursive, LocalVector<Node *> &r_nodes) {
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		Node *child = p_node->get_child(i, false);
		r_nodes.push_back(child);
		if (p_recursive) {
			_nodes_collect(child, true, r_nodes);
		}
	}
}

// The object that holds the last part of `p_parts` (`material.albedo_color`: the material), or null.
Object *_nodes_get_holder(Object *p_object, const Vector<String> &p_parts) {
	Object *object = p_object;
	for (int i = 0; i + 1 < p_parts.size() && object != nullptr; i++) {
		bool valid = false;
		const Variant value = object->get(p_parts[i], &valid);
		object = valid && value.get_type() == Variant::OBJECT ? value.get_validated_object() : nullptr;
	}
	return object;
}

// A property value as a cell: a resource is a Dictionary of its fields (NESTED_DEFAULT, NESTED_OBJECT) or its path
// (NESTED_PATH, and NESTED_FLATTEN below the flatten depth); a resource without a path and other objects have no cell.
bool _nodes_to_cell(const Variant &p_value, SerializerOptions::NestedLayout p_nested, const ResourceTextSerializer::Options &p_text, Variant &r_cell) {
	if (p_value.get_type() == Variant::NIL) {
		return false;
	}
	if (p_value.get_type() != Variant::OBJECT) {
		if (!DataTableColumn::is_data_type(p_value.get_type())) {
			return false;
		}
		r_cell = p_value;
		return true;
	}
	const Ref<Resource> resource = p_value;
	if (resource.is_null()) {
		return false;
	}
	if (p_nested == SerializerOptions::NESTED_DEFAULT || p_nested == SerializerOptions::NESTED_OBJECT) {
		Dictionary tree;
		String error;
		if (ResourceTextSerializer::encode_resource(resource, p_text, true, tree, error) != OK) {
			return false;
		}
		r_cell = tree;
		return true;
	}
	if (resource->get_path().is_empty()) {
		return false;
	}
	r_cell = resource->get_path();
	return true;
}

// The type a property declares; for a null value from the property list.
Variant::Type _nodes_property_type(const Object *p_object, const StringName &p_property, const Variant &p_current) {
	if (p_current.get_type() != Variant::NIL) {
		return p_current.get_type();
	}
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (info.name == p_property) {
			return info.type;
		}
	}
	return Variant::NIL;
}

// The value a cell gives a property that now holds `p_current`; false if the cell does not convert.
bool _nodes_from_cell(const Object *p_object, const StringName &p_property, const Variant &p_current, const Variant &p_cell, Variant &r_value) {
	const Variant::Type type = _nodes_property_type(p_object, p_property, p_current);
	if (type == Variant::NIL || type == p_cell.get_type()) {
		r_value = p_cell;
		return true;
	}
	if (type == Variant::INT && (p_cell.get_type() == Variant::STRING || p_cell.get_type() == Variant::STRING_NAME)) {
		// An enum or flags property may be written by the name of its value ("Mix", "Add:1").
		const String text = String(p_cell).strip_edges();
		List<PropertyInfo> list;
		p_object->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			if (info.name != p_property) {
				continue;
			}
			if (info.hint == PROPERTY_HINT_ENUM || info.hint == PROPERTY_HINT_FLAGS) {
				int64_t next_value = info.hint == PROPERTY_HINT_FLAGS ? 1 : 0;
				for (const String &part : info.hint_string.split(",")) {
					String name = part.strip_edges();
					const int colon = name.rfind(":");
					if (colon >= 0 && name.substr(colon + 1).strip_edges().is_valid_int()) {
						next_value = NumberText::to_int(name.substr(colon + 1).strip_edges());
						name = name.substr(0, colon).strip_edges();
					}
					if (name == text) {
						r_value = next_value;
						return true;
					}
					next_value = int64_t(info.hint == PROPERTY_HINT_FLAGS ? uint64_t(next_value) * 2 : uint64_t(next_value) + 1); // Wraps (#721).
				}
			}
			break;
		}
	}
	if (type != Variant::OBJECT) {
		return DataTableColumn::coerce(type, p_cell, r_value);
	}
	const Ref<Resource> current = p_current;
	if (p_cell.get_type() == Variant::STRING || p_cell.get_type() == Variant::STRING_NAME) {
		const String path = p_cell;
		if (current.is_valid() && current->get_path() == path) {
			r_value = p_current;
			return true;
		}
		const Ref<Resource> loaded = path.is_empty() ? Ref<Resource>() : ResourceLoader::load(path);
		r_value = loaded;
		return loaded.is_valid();
	}
	if (p_cell.get_type() == Variant::DICTIONARY) {
		const String type_hint = current.is_valid() ? ResourceTextSerializer::get_type_name(current.ptr()) : String();
		Ref<Resource> decoded;
		String error;
		if (ResourceTextSerializer::decode_resource(p_cell, type_hint, decoded, error) != OK || decoded.is_null()) {
			return false;
		}
		// The same fields as now: keep the current resource (it may be shared).
		ResourceTextSerializer::Options text = ResourceTextSerializer::get_options(Ref<SerializerOptions>());
		text.include_type_marker = false;
		text.include_format_version = false;
		Dictionary old_tree;
		Dictionary new_tree;
		if (current.is_valid() && ResourceTextSerializer::encode_resource(current, text, true, old_tree, error) == OK && ResourceTextSerializer::encode_resource(decoded, text, true, new_tree, error) == OK && old_tree == new_tree) {
			r_value = p_current;
			return true;
		}
		r_value = decoded;
		return true;
	}
	return false;
}

constexpr int NODES_MAX_FLATTEN_DEPTH = 4; // Levels of nested resources that become columns, as in the array serializer.

// The first resource at the dotted `p_name` of the nodes, to flatten into the columns of its fields.
Ref<Resource> _nodes_sample_resource(const LocalVector<Node *> &p_nodes, const String &p_name) {
	const Vector<String> parts = p_name.split(".");
	for (Node *node : p_nodes) {
		Object *holder = _nodes_get_holder(node, parts);
		if (holder == nullptr) {
			continue;
		}
		bool valid = false;
		const Variant value = holder->get(parts[parts.size() - 1], &valid);
		const Ref<Resource> resource = valid && value.get_type() == Variant::OBJECT ? Ref<Resource>(value) : Ref<Resource>();
		if (resource.is_valid()) {
			return resource;
		}
	}
	return Ref<Resource>();
}

// NESTED_FLATTEN: a column that holds a resource becomes one column per field (`material.albedo_color`).
void _nodes_add_flat_columns(const LocalVector<Node *> &p_nodes, const String &p_name, const HashSet<String> &p_excluded, int p_depth, LocalVector<String> &r_names) {
	const Ref<Resource> resource = _nodes_sample_resource(p_nodes, p_name);
	if (resource.is_null() || p_depth >= NODES_MAX_FLATTEN_DEPTH) {
		r_names.push_back(p_name);
		return;
	}
	LocalVector<PropertyInfo> properties;
	ResourceTextSerializer::get_serialized_properties(resource.ptr(), properties);
	for (const PropertyInfo &info : properties) {
		const String sub = p_name + "." + info.name;
		if (!ClassDB::has_property("Resource", info.name) && !p_excluded.has(sub)) {
			_nodes_add_flat_columns(p_nodes, sub, p_excluded, p_depth + 1, r_names);
		}
	}
}

Ref<DataTable> _nodes_create_bind(Node *p_root, Node::NodeTableMode p_mode, const Ref<SerializerOptions> &p_options, bool p_use_relative_paths) {
	return DataTable::create_from_nodes(p_root, p_mode, p_options, p_use_relative_paths);
}

} // namespace

Ref<DataTable> DataTable::create_from_nodes(Node *p_root, int p_mode, const Ref<SerializerOptions> &p_options, bool p_use_relative_paths) {
	ERR_FAIL_NULL_V(p_root, Ref<DataTable>());
	ERR_FAIL_INDEX_V(p_mode, Node::NODE_TABLE_SELF_AND_DESCENDANTS + 1, Ref<DataTable>());
	ERR_FAIL_COND_V_MSG(!p_use_relative_paths && !p_root->is_inside_tree(), Ref<DataTable>(), "Absolute node paths need the root node inside the scene tree.");
	LocalVector<Node *> nodes;
	if (p_mode == Node::NODE_TABLE_SELF_AND_CHILDREN || p_mode == Node::NODE_TABLE_SELF_AND_DESCENDANTS) {
		nodes.push_back(p_root);
	}
	_nodes_collect(p_root, p_mode == Node::NODE_TABLE_DESCENDANTS || p_mode == Node::NODE_TABLE_SELF_AND_DESCENDANTS, nodes);
	return create_from_node_list(p_root, nodes, p_options, p_use_relative_paths);
}

Ref<DataTable> DataTable::create_from_node_list(Node *p_root, const LocalVector<Node *> &p_nodes, const Ref<SerializerOptions> &p_options, bool p_use_relative_paths) {
	ERR_FAIL_NULL_V(p_root, Ref<DataTable>());
	ERR_FAIL_COND_V_MSG(!p_use_relative_paths && !p_root->is_inside_tree(), Ref<DataTable>(), "Absolute node paths need the root node inside the scene tree.");
	const LocalVector<Node *> &nodes = p_nodes;

	// The stored properties of all nodes, in the order they are first seen.
	LocalVector<PropertyFilter::Property> available;
	HashSet<String> known;
	known.insert(_nodes_path_column());
	for (Node *node : nodes) {
		LocalVector<PropertyInfo> properties;
		ResourceTextSerializer::get_serialized_properties(node, properties);
		for (const PropertyInfo &info : properties) {
			if (!known.has(info.name)) {
				known.insert(info.name);
				PropertyFilter::Property property;
				property.name = info.name;
				property.type = info.type;
				available.push_back(property);
			}
		}
	}
	LocalVector<String> names;
	HashSet<String> excluded;
	const PackedStringArray filter = p_options.is_valid() ? p_options->get_property_filter() : PackedStringArray();
	if (!PropertyFilter::select(available, filter, p_options.is_valid() ? p_options->get_filter_mode() : SerializerOptions::FILTER_INCLUDE_ONLY, names, excluded)) {
		for (const PropertyFilter::Property &property : available) {
			names.push_back(property.name);
		}
	}
	const SerializerOptions::NestedLayout nested = p_options.is_valid() ? p_options->get_nested_mode() : SerializerOptions::NESTED_DEFAULT;
	if (nested == SerializerOptions::NESTED_FLATTEN) {
		LocalVector<String> flat;
		for (const String &name : names) {
			_nodes_add_flat_columns(nodes, name, excluded, 0, flat);
		}
		names = flat;
	}
	ResourceTextSerializer::Options text = ResourceTextSerializer::get_options(p_options);
	text.include_type_marker = false;
	text.include_format_version = false;

	// One record per node; a column has the type of its first present cell.
	const String path_key = _nodes_path_column();
	LocalVector<Dictionary> records;
	records.resize(nodes.size());
	for (uint32_t row = 0; row < nodes.size(); row++) {
		const NodePath path = p_use_relative_paths ? p_root->get_path_to(nodes[row]) : nodes[row]->get_path();
		records[row][path_key] = String(path);
	}
	Ref<DataTable> table;
	table.instantiate();
	table->add_column(_nodes_path_column(), Variant::STRING);
	for (const String &name : names) {
		const Vector<String> parts = name.split(".");
		Variant::Type type = Variant::NIL;
		bool typed = false;
		bool warned = false;
		for (uint32_t row = 0; row < nodes.size(); row++) {
			Object *holder = _nodes_get_holder(nodes[row], parts);
			if (holder == nullptr) {
				continue;
			}
			bool valid = false;
			const Variant value = holder->get(parts[parts.size() - 1], &valid);
			Variant cell;
			if (!valid || !_nodes_to_cell(value, nested, text, cell)) {
				continue;
			}
			if (!typed) {
				typed = true;
				type = cell.get_type();
			} else if (cell.get_type() != type) {
				Variant converted;
				if (!DataTableColumn::coerce(type, cell, converted)) {
					if (!warned) {
						warned = true;
						WARN_PRINT(vformat("Node table column \"%s\": the value of \"%s\" is %s, not %s; its cell is left absent.", name, records[row][path_key], Variant::get_type_name(cell.get_type()), Variant::get_type_name(type)));
					}
					continue;
				}
				cell = converted;
			}
			records[row][name] = cell;
		}
		table->add_column(name, type);
	}
	TypedArray<Dictionary> rows;
	for (const Dictionary &record : records) {
		rows.push_back(record);
	}
	table->add_rows(rows);
	table->set_key_column(_nodes_path_column());
	table->set_meta("node_table", true);
	return table;
}

namespace {

// The leaves of nested Dictionaries as dotted names, in the order they are first seen.
void _nodes_flat_names(const String &p_prefix, const Dictionary &p_tree, LocalVector<String> &r_names) {
	for (const Variant &key : p_tree.get_key_list()) {
		const String name = p_prefix + "." + String(key);
		if (p_tree[key].get_type() == Variant::DICTIONARY) {
			_nodes_flat_names(name, p_tree[key], r_names);
		} else if (!r_names.has(name)) {
			r_names.push_back(name);
		}
	}
}

bool _nodes_flat_value(const Dictionary &p_tree, const Vector<String> &p_parts, int p_index, Variant &r_value) {
	if (!p_tree.has(p_parts[p_index])) {
		return false;
	}
	const Variant value = p_tree[p_parts[p_index]];
	if (p_index == p_parts.size() - 1) {
		r_value = value;
		return value.get_type() != Variant::DICTIONARY;
	}
	return value.get_type() == Variant::DICTIONARY && _nodes_flat_value(value, p_parts, p_index + 1, r_value);
}

} //namespace

Ref<DataTable> DataTable::_get_flat_node_table(Format p_format, const Ref<SerializerOptions> &p_options) const {
	if (p_format != FORMAT_CSV || !get_meta("node_table", false) || (p_options.is_valid() && p_options->get_nested_mode() != SerializerOptions::NESTED_DEFAULT)) {
		return Ref<DataTable>();
	}
	bool nested = false;
	for (int column = 0; column < get_column_count(); column++) {
		nested = nested || get_column_type(column) == Variant::DICTIONARY;
	}
	if (!nested) {
		return Ref<DataTable>();
	}
	Ref<DataTable> flat;
	flat.instantiate();
	TypedArray<Dictionary> rows;
	for (int row = 0; row < get_row_count(); row++) {
		rows.push_back(Dictionary());
	}
	for (int column = 0; column < get_column_count(); column++) {
		const String column_name = get_column_name(column);
		if (get_column_type(column) != Variant::DICTIONARY) {
			flat->add_column(column_name, get_column_type(column));
			for (int row = 0; row < get_row_count(); row++) {
				if (has_cell(row, column)) {
					Dictionary record = rows[row];
					record[column_name] = get_cell(row, column);
				}
			}
			continue;
		}
		LocalVector<String> names;
		for (int row = 0; row < get_row_count(); row++) {
			if (has_cell(row, column) && get_cell(row, column).get_type() == Variant::DICTIONARY) {
				_nodes_flat_names(column_name, get_cell(row, column), names);
			}
		}
		for (const String &leaf : names) {
			const Vector<String> parts = leaf.split(".");
			Variant::Type type = Variant::NIL;
			for (int row = 0; row < get_row_count(); row++) {
				Variant value;
				if (!has_cell(row, column) || get_cell(row, column).get_type() != Variant::DICTIONARY || !_nodes_flat_value(get_cell(row, column), parts, 1, value)) {
					continue;
				}
				if (type == Variant::NIL) {
					type = value.get_type();
				}
				Variant converted;
				if (type == value.get_type() || DataTableColumn::coerce(type, value, converted)) {
					Dictionary record = rows[row];
					record[leaf] = type == value.get_type() ? value : converted;
				}
			}
			flat->add_column(leaf, type);
		}
	}
	flat->add_rows(rows);
	flat->set_key_column(get_key_column());
	return flat;
}

Error DataTable::apply_to_nodes(Node *p_root) const {
	ERR_FAIL_NULL_V(p_root, ERR_INVALID_PARAMETER);
	// The `node_path` column, else the key column: a CSV file reads the marked key column back as `Key`.
	int path_column = find_column(_nodes_path_column());
	if (path_column == -1 && get_key_column() != StringName()) {
		path_column = find_column(get_key_column());
	}
	ERR_FAIL_COND_V_MSG(path_column == -1, ERR_INVALID_DATA, "The table has no \"node_path\" column and no key column.");
	LocalVector<Vector<String>> parts;
	LocalVector<bool> warned;
	for (int column = 0; column < get_column_count(); column++) {
		parts.push_back(String(get_column_name(column)).split("."));
		warned.push_back(false);
	}
	for (int row = 0; row < get_row_count(); row++) {
		const NodePath path = has_cell(row, path_column) ? NodePath(String(get_cell(row, path_column))) : NodePath();
		Node *node = nullptr;
		if (!path.is_empty() && (!path.is_absolute() || p_root->is_inside_tree())) {
			node = p_root->get_node_or_null(path);
		}
		if (node == nullptr) {
			WARN_PRINT(vformat("Node table row %d: there is no node \"%s\"; the row is skipped.", row, String(path)));
			continue;
		}
		for (int column = 0; column < get_column_count(); column++) {
			if (column == path_column || !has_cell(row, column)) {
				continue;
			}
			Object *holder = _nodes_get_holder(node, parts[column]);
			if (holder == nullptr) {
				continue;
			}
			const StringName property = parts[column][parts[column].size() - 1];
			bool valid = false;
			const Variant current = holder->get(property, &valid);
			if (!valid) {
				continue; // The node does not have this property.
			}
			Variant value;
			if (!_nodes_from_cell(holder, property, current, get_cell(row, column), value)) {
				if (!warned[column]) {
					warned[column] = true;
					WARN_PRINT(vformat("Node table column \"%s\": the cell of \"%s\" does not convert to the property; it is skipped.", get_column_name(column), String(path)));
				}
				continue;
			}
			if (value.get_type() != current.get_type() || value != current) {
				holder->set(property, value);
			}
		}
	}
	return OK;
}

void DataTable::_bind_node_methods() {
	ClassDB::bind_static_method("DataTable", D_METHOD("create_from_nodes", "root", "mode", "options", "use_relative_paths"), &_nodes_create_bind, DEFVAL(Ref<SerializerOptions>()), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("apply_to_nodes", "root"), &DataTable::apply_to_nodes);
}
