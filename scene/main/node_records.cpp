/**************************************************************************/
/*  node_records.cpp                                                      */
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

#include "node_records.h"

#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"
#include "scene/main/node.h"
#include "scene/main/window.h"

// Whether the node is of the class (native or script class, by name or path); precedent Node::find_children().
static bool _is_a(const Node *p_node, const String &p_type) {
	if (p_node->is_class(p_type)) {
		return true;
	}
	const ScriptInstance *instance = p_node->get_script_instance();
	if (instance == nullptr) {
		return false;
	}
	for (Ref<Script> script = instance->get_script(); script.is_valid(); script = script->get_base_script()) {
		if ((ScriptServer::is_global_class(p_type) && ScriptServer::get_global_class_path(p_type) == script->get_path()) || p_type == script->get_path()) {
			return true;
		}
	}
	return false;
}

// `classes` of the selection: empty = any class.
static bool _passes_classes(const Node *p_node, const PropertySelection *p_selection) {
	if (p_selection == nullptr) {
		return true;
	}
	bool any = false;
	for (const String &entry : p_selection->get_classes()) {
		const String type = entry.strip_edges();
		if (type.is_empty()) {
			continue;
		}
		any = true;
		if (_is_a(p_node, type)) {
			return true;
		}
	}
	return !any;
}

// The entries of `properties` that name the variable `p_snake` (snake_case): true if it is chosen; `r_child` holds the parts
// below it (`reward.gold` gives `gold`), empty for the whole variable.
static bool _select_variable(const PropertySelection *p_selection, const String &p_snake, PackedStringArray &r_child) {
	r_child.clear();
	bool selected = false;
	const String prefix = p_snake + ".";
	for (const String &entry : p_selection->get_properties()) {
		Vector<String> parts = entry.strip_edges().split(".");
		for (int i = 0; i < parts.size(); i++) {
			parts.write[i] = parts[i].to_snake_case();
		}
		const String normalized = String(".").join(parts);
		if (normalized == p_snake) {
			r_child.clear();
			return true;
		}
		if (normalized.begins_with(prefix)) {
			r_child.push_back(normalized.substr(prefix.length()));
			selected = true;
		}
	}
	return selected;
}

static bool _has_properties(const PropertySelection *p_selection) {
	if (p_selection == nullptr) {
		return false;
	}
	for (const String &entry : p_selection->get_properties()) {
		if (!entry.strip_edges().is_empty()) {
			return true;
		}
	}
	return false;
}

// The nodes below `p_node` in tree order; internal nodes are skipped.
static void _gather(Node *p_node, bool p_recursive, LocalVector<Node *> &r_nodes) {
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		Node *child = p_node->get_child(i, false);
		r_nodes.push_back(child);
		if (p_recursive) {
			_gather(child, true, r_nodes);
		}
	}
}

static void _fail(DataResult *r_result, Error p_error, const String &p_message, const String &p_variable = String()) {
	if (r_result != nullptr) {
		r_result->set_data(Variant(), p_error, p_message, p_variable, PackedStringArray());
	}
}

static bool _is_fixed_key(const String &p_name) {
	const String snake = p_name.to_snake_case();
	return snake == "node_path" || snake == "type" || snake == "script";
}

DataMapper::Settings NodeRecords::make_settings(const Ref<DataMapperOptions> &p_options, const Ref<PropertySelection> &p_selection) {
	DataMapper::Settings settings;
	if (p_options.is_valid()) {
		settings.enum_form = p_options->get_enum_form();
		settings.color_form = p_options->get_color_form();
		settings.name_case = p_options->get_name_case();
	} else if (DataMapper::get_singleton() != nullptr) {
		settings = DataMapper::get_singleton()->get_project_settings();
	}
	const Ref<PropertySelection> selection = p_selection.is_valid() ? p_selection : (p_options.is_valid() ? p_options->get_selection() : Ref<PropertySelection>());
	settings.selection = selection.ptr();
	return settings;
}

TypedArray<Dictionary> NodeRecords::collect(Node *p_node, const Ref<PropertySelection> &p_selection, Scope p_scope, const Ref<DataMapperOptions> &p_options, DataResult *r_result) {
	TypedArray<Dictionary> records;
	DataMapper *mapper = DataMapper::get_singleton();
	if (p_node == nullptr || mapper == nullptr) {
		_fail(r_result, ERR_INVALID_PARAMETER, "The node is null.");
		return records;
	}
	if (!p_node->is_readable_from_caller_thread()) {
		_fail(r_result, ERR_UNAVAILABLE, "The nodes can't be read from this thread.");
		return records;
	}
	const DataMapper::Settings settings = make_settings(p_options, p_selection);
	const PropertySelection *selection = settings.selection;
	const bool named = _has_properties(selection);
	LocalVector<Node *> nodes;
	if (p_scope == SCOPE_SELF_AND_CHILDREN || p_scope == SCOPE_SELF_AND_DESCENDANTS) {
		nodes.push_back(p_node);
	}
	_gather(p_node, p_scope == SCOPE_DESCENDANTS || p_scope == SCOPE_SELF_AND_DESCENDANTS, nodes);
	PackedStringArray warnings;
	for (Node *node : nodes) {
		if (!_passes_classes(node, selection)) {
			continue;
		}
		const String node_path = String(node->get_path_from_node(p_node));
		Dictionary record;
		record["node_path"] = node_path;
		record["type"] = node->get_class();
		const Ref<Script> script = node->get_script();
		record["script"] = script.is_valid() ? script->get_path() : String();
		LocalVector<PropertyInfo> properties;
		DataMapper::get_mapped_properties(node, properties);
		int chosen = 0;
		for (const PropertyInfo &info : properties) {
			PackedStringArray child;
			if (named ? !_select_variable(selection, String(info.name).to_snake_case(), child) : !(info.usage & PROPERTY_USAGE_SCRIPT_VARIABLE)) {
				continue;
			}
			const String name = DataMapper::convert_name(info.name, settings.name_case);
			const String variable = vformat("%s.%s", node_path, name);
			if (_is_fixed_key(name)) {
				_fail(r_result, ERR_DUPLICATE_SYMBOL, vformat("The variable \"%s\" collides with a fixed key of a node record (node_path, type, script).", name), variable);
				return TypedArray<Dictionary>();
			}
			DataMapper::Settings variable_settings = settings;
			variable_settings.holder = node;
			Ref<PropertySelection> inner;
			variable_settings.selection = nullptr;
			if (!child.is_empty()) {
				inner.instantiate();
				inner->set_properties(child);
				variable_settings.selection = inner.ptr();
			}
			Ref<DataResult> part;
			part.instantiate();
			const Variant plain = mapper->value_to_plain(node->get(info.name), info, variable_settings, variable, part.ptr());
			if (!part->is_ok()) {
				_fail(r_result, part->get_error(), part->get_error_message(), part->get_error_variable());
				return TypedArray<Dictionary>();
			}
			warnings.append_array(part->get_warnings());
			record[name] = plain;
			chosen++;
		}
		if (chosen > 0) {
			records.push_back(record);
		}
	}
	if (r_result != nullptr) {
		r_result->set_data(records, OK, String(), String(), warnings);
	}
	return records;
}

TypedArray<Dictionary> NodeRecords::collect(Node *p_node, const Ref<PropertySelection> &p_selection, Scope p_scope, const Ref<DataMapperOptions> &p_options) {
	Ref<DataResult> result;
	result.instantiate();
	const TypedArray<Dictionary> records = collect(p_node, p_selection, p_scope, p_options, result.ptr());
	if (!result->is_ok()) {
		ERR_PRINT(vformat("NodeRecords.collect(): %s%s", result->get_error_message(), result->get_error_variable().is_empty() ? String() : vformat(" (variable \"%s\")", result->get_error_variable())));
	}
	return records;
}

Vector<NodeRecords::Change> NodeRecords::plan_apply(Node *p_node, const Array &p_records, const DataMapper::Settings &p_settings, DataResult *r_result) {
	Vector<Change> changes;
	DataMapper *mapper = DataMapper::get_singleton();
	if (p_node == nullptr || mapper == nullptr) {
		_fail(r_result, ERR_INVALID_PARAMETER, "The node is null.");
		return changes;
	}
	if (!p_node->is_accessible_from_caller_thread()) {
		_fail(r_result, ERR_UNAVAILABLE, "The nodes can only be changed from the thread that owns them.");
		return changes;
	}
	const PropertySelection *selection = p_settings.selection;
	// `properties` of the selection: only these variables are written; the parts below one go into its own selection.
	HashSet<String> only;
	HashMap<String, PackedStringArray> parts;
	if (_has_properties(selection)) {
		for (const String &entry : selection->get_properties()) {
			const String top = entry.strip_edges().get_slicec('.', 0).to_snake_case();
			if (top.is_empty()) {
				continue;
			}
			only.insert(top);
			PackedStringArray child;
			_select_variable(selection, top, child);
			parts[top] = child;
		}
	}
	PackedStringArray warnings;
	// A second row for the same node: the last one wins.
	HashMap<String, int> last_row;
	for (int i = 0; i < p_records.size(); i++) {
		if (p_records[i].get_type() == Variant::DICTIONARY) {
			last_row[String(Dictionary(p_records[i]).get("node_path", "."))] = i;
		}
	}
	HashSet<String> repeated;
	int applied = 0;
	for (int i = 0; i < p_records.size(); i++) {
		if (p_records[i].get_type() != Variant::DICTIONARY) {
			warnings.push_back(vformat("records[%d] is no record", i));
			continue;
		}
		const Dictionary row = p_records[i];
		const String node_path = row.get("node_path", ".");
		if (last_row[node_path] != i) {
			if (!repeated.has(node_path)) {
				repeated.insert(node_path);
				warnings.push_back(vformat("records[%d]: a later row for \"%s\" wins", i, node_path));
			}
			continue;
		}
		Node *target = p_node->get_node_or_null(NodePath(node_path));
		if (target == nullptr) {
			warnings.push_back(vformat("records[%d]: no node at \"%s\"", i, node_path));
			continue;
		}
		if (!_passes_classes(target, selection)) {
			continue;
		}
		if (row.has("type") && String(row["type"]) != String(target->get_class())) {
			warnings.push_back(vformat("records[%d]: the node \"%s\" is a %s, not a %s", i, node_path, target->get_class(), String(row["type"])));
			continue;
		}
		applied++;
		Dictionary columns;
		for (const Variant &key : row.get_key_list()) {
			if (!_is_fixed_key(String(key))) {
				columns[key] = row[key];
			}
		}
		const Dictionary record = DataMapper::group_columns(columns);
		HashMap<String, Variant> by_name;
		for (const Variant &key : record.get_key_list()) {
			by_name[String(key).to_snake_case()] = record[key];
		}
		LocalVector<PropertyInfo> properties;
		DataMapper::get_mapped_properties(target, properties);
		HashSet<String> used;
		for (const PropertyInfo &info : properties) {
			const String snake = String(info.name).to_snake_case();
			const Variant *found = by_name.getptr(snake);
			if (found == nullptr) {
				continue;
			}
			used.insert(snake);
			if (!only.is_empty() && !only.has(snake)) {
				continue;
			}
			const String variable = vformat("records[%d].%s", i, snake);
			DataMapper::Settings variable_settings = p_settings;
			variable_settings.holder = target;
			variable_settings.selection = nullptr;
			Ref<PropertySelection> inner;
			if (parts.has(snake) && !parts[snake].is_empty()) {
				inner.instantiate();
				inner->set_properties(parts[snake]);
				variable_settings.selection = inner.ptr();
			}
			Ref<DataResult> part;
			part.instantiate();
			const Variant value = mapper->plain_to_value(*found, info, variable_settings, variable, part.ptr());
			if (!part->is_ok()) {
				warnings.push_back(vformat("%s: %s", variable, part->get_error_message()));
				continue;
			}
			warnings.append_array(part->get_warnings());
			const Variant old_value = target->get(info.name);
			if (old_value.get_type() == value.get_type() && old_value == value) {
				continue;
			}
			Change change;
			change.object = target->get_instance_id();
			change.property = info.name;
			change.old_value = old_value;
			change.new_value = value;
			changes.push_back(change);
		}
		for (const KeyValue<String, Variant> &entry : by_name) {
			if (!used.has(entry.key)) {
				warnings.push_back(vformat("records[%d]: \"%s\" is no variable of the node", i, entry.key));
			}
		}
	}
	if (r_result != nullptr) {
		r_result->set_data(applied, OK, String(), String(), warnings);
	}
	return changes;
}

Ref<DataResult> NodeRecords::apply(Node *p_node, const Array &p_records, const Ref<DataMapperOptions> &p_options) {
	Ref<DataResult> result;
	result.instantiate();
	const Vector<Change> changes = plan_apply(p_node, p_records, make_settings(p_options, Ref<PropertySelection>()), result.ptr());
	if (!result->is_ok()) {
		return result;
	}
	for (const Change &change : changes) {
		Object *object = ObjectDB::get_instance(change.object);
		if (object != nullptr) {
			object->set(change.property, change.new_value);
		}
	}
	return result;
}

// ---- Node variables (Values-And-Rules, "Paths") ----

// The anchor of a node variable: the nearest node of the holder's owner chain that holds the target, else the nearest Window
// above the holder. Null if there is none.
static const Node *_anchor(const Node *p_holder, const Node *p_target) {
	for (const Node *node = p_holder; node != nullptr; node = node->get_owner()) {
		if (node == p_target || node->is_ancestor_of(p_target)) {
			return node;
		}
	}
	if (p_holder->is_inside_tree() && p_target->is_inside_tree()) {
		return p_holder->get_window();
	}
	return nullptr;
}

String NodeRecords::node_to_path(Object *p_holder, Object *p_node) {
	const Node *holder = Object::cast_to<Node>(p_holder);
	const Node *target = Object::cast_to<Node>(p_node);
	if (holder == nullptr || target == nullptr) {
		return String();
	}
	const Node *anchor = _anchor(holder, target);
	return anchor == nullptr ? String() : String(target->get_path_from_node(anchor));
}

Object *NodeRecords::path_to_node(Object *p_holder, const String &p_path) {
	Node *holder = Object::cast_to<Node>(p_holder);
	if (holder == nullptr || p_path.is_empty()) {
		return nullptr;
	}
	const NodePath path(p_path);
	if (path.is_absolute()) {
		return holder->is_inside_tree() ? holder->get_node_or_null(path) : nullptr;
	}
	for (Node *node = holder; node != nullptr; node = node->get_owner()) {
		Node *found = node->get_node_or_null(path);
		if (found != nullptr) {
			return found;
		}
	}
	if (holder->is_inside_tree() && holder->get_window() != nullptr) {
		return holder->get_window()->get_node_or_null(path);
	}
	return nullptr;
}

void NodeRecords::register_hooks() {
	DataMapper::node_to_path = &NodeRecords::node_to_path;
	DataMapper::path_to_node = &NodeRecords::path_to_node;
}

void NodeRecords::unregister_hooks() {
	DataMapper::node_to_path = nullptr;
	DataMapper::path_to_node = nullptr;
}

void NodeRecords::_bind_methods() {
	ClassDB::bind_static_method("NodeRecords", D_METHOD("collect", "node", "selection", "scope", "options"), static_cast<TypedArray<Dictionary> (*)(Node *, const Ref<PropertySelection> &, Scope, const Ref<DataMapperOptions> &)>(&NodeRecords::collect), DEFVAL(Variant()), DEFVAL(SCOPE_SELF_AND_DESCENDANTS), DEFVAL(Variant()));
	ClassDB::bind_static_method("NodeRecords", D_METHOD("apply", "node", "records", "options"), &NodeRecords::apply, DEFVAL(Variant()));

	BIND_ENUM_CONSTANT(SCOPE_CHILDREN);
	BIND_ENUM_CONSTANT(SCOPE_DESCENDANTS);
	BIND_ENUM_CONSTANT(SCOPE_SELF_AND_CHILDREN);
	BIND_ENUM_CONSTANT(SCOPE_SELF_AND_DESCENDANTS);
}
