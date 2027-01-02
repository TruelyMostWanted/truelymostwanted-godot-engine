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

// The entries of `properties` in snake_case, split at the dots once per call.
static Vector<String> _normalize_entries(const PropertySelection *p_selection) {
	Vector<String> entries;
	if (p_selection == nullptr) {
		return entries;
	}
	for (const String &entry : p_selection->get_properties()) {
		Vector<String> parts = entry.strip_edges().split(".");
		for (int i = 0; i < parts.size(); i++) {
			parts.write[i] = parts[i].to_snake_case();
		}
		entries.push_back(String(".").join(parts));
	}
	return entries;
}

// The entries that name the variable `p_snake` (snake_case): true if it is chosen; `r_child` holds the parts below it
// (`reward.gold` gives `gold`), empty for the whole variable.
static bool _select_variable(const Vector<String> &p_entries, const String &p_snake, PackedStringArray &r_child) {
	r_child.clear();
	bool selected = false;
	const String prefix = p_snake + ".";
	for (const String &normalized : p_entries) {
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
	if (p_name == "node_path" || p_name == "type" || p_name == "script") {
		return true;
	}
	const String snake = p_name.to_snake_case();
	return snake == "node_path" || snake == "type" || snake == "script";
}

// What one call knows about a kind of node (native class and script): the property list and the selection are read from the
// first node of the kind, not once per node (#838 measurements); a node whose script has _get_property_list() is its own kind.
// apply() reads a node's own list for a key the kind lacks.
struct NodeRecordsKind {
	String type;
	String script_path;
	bool passes = true;
	String collision; // collect: a chosen variable named like a fixed key
	LocalVector<PropertyInfo> properties; // collect: the chosen variables; apply: all mapped variables
	LocalVector<String> names; // collect: the written names
	LocalVector<Ref<PropertySelection>> inner; // the parts below a variable, null for the whole variable
	LocalVector<bool> allowed; // apply: the variable may be written
	HashMap<String, int> by_snake; // apply: snake_case -> index
};

typedef HashMap<StringName, HashMap<ObjectID, NodeRecordsKind>> NodeRecordsKinds;

static void _init_kind(NodeRecordsKind &r_kind, const Node *p_node) {
	r_kind.type = p_node->get_class();
	const Ref<Script> script = p_node->get_script();
	r_kind.script_path = script.is_valid() ? script->get_path() : String();
}

// A script with `_get_property_list()` gives a node variables of its own: its list is read per node, not once per kind.
static bool _has_own_property_list(const Node *p_node) {
	const ScriptInstance *instance = p_node->get_script_instance();
	return instance != nullptr && instance->has_method(SNAME("_get_property_list"));
}

static NodeRecordsKind *_find_kind(NodeRecordsKinds &r_kinds, const Node *p_node, bool &r_created) {
	const Variant script = p_node->get_script();
	const Object *script_object = script.get_validated_object();
	const ObjectID id = script_object != nullptr ? script_object->get_instance_id() : ObjectID();
	HashMap<ObjectID, NodeRecordsKind> &by_script = r_kinds[p_node->get_class_name()];
	NodeRecordsKind *kind = by_script.getptr(id);
	r_created = kind == nullptr;
	if (kind == nullptr) {
		kind = &by_script.insert(id, NodeRecordsKind())->value;
		_init_kind(*kind, p_node);
	}
	return kind;
}

static Ref<PropertySelection> _inner_selection(const PackedStringArray &p_child) {
	Ref<PropertySelection> inner;
	if (!p_child.is_empty()) {
		inner.instantiate();
		inner->set_properties(p_child);
	}
	return inner;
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

// Whether no value is a number or a bool: the records of a file that keeps no types (CSV, INI, XML).
static bool _is_text_only(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
		case Variant::STRING:
			return true;
		case Variant::ARRAY: {
			for (const Variant &element : Array(p_value)) {
				if (!_is_text_only(element)) {
					return false;
				}
			}
			return true;
		}
		case Variant::DICTIONARY: {
			for (const KeyValue<Variant, Variant> &entry : Dictionary(p_value)) {
				if (!_is_text_only(entry.value)) {
					return false;
				}
			}
			return true;
		}
		default:
			return false;
	}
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
	const Vector<String> entries = _normalize_entries(selection);
	LocalVector<Node *> nodes;
	if (p_scope == SCOPE_SELF_AND_CHILDREN || p_scope == SCOPE_SELF_AND_DESCENDANTS) {
		nodes.push_back(p_node);
	}
	_gather(p_node, p_scope == SCOPE_DESCENDANTS || p_scope == SCOPE_SELF_AND_DESCENDANTS, nodes);
	const Variant key_path = String("node_path");
	const Variant key_type = String("type");
	const Variant key_script = String("script");
	NodeRecordsKinds kinds;
	HashMap<String, String> enum_cache;
	Ref<DataResult> part;
	part.instantiate();
	PackedStringArray warnings;
	for (Node *node : nodes) {
		bool created = false;
		NodeRecordsKind own_kind;
		NodeRecordsKind *kind = nullptr;
		if (_has_own_property_list(node)) {
			kind = &own_kind;
			created = true;
			_init_kind(own_kind, node);
		} else {
			kind = _find_kind(kinds, node, created);
		}
		if (created) {
			kind->passes = _passes_classes(node, selection);
			LocalVector<PropertyInfo> properties;
			DataMapper::get_stored_properties(node, properties);
			for (PropertyInfo &info : properties) {
				PackedStringArray child;
				if (named ? !_select_variable(entries, String(info.name).to_snake_case(), child) : !(info.usage & PROPERTY_USAGE_SCRIPT_VARIABLE)) {
					continue;
				}
				const String name = DataMapper::convert_name(info.name, settings.name_case);
				if (_is_fixed_key(name) && kind->collision.is_empty()) {
					kind->collision = name;
				}
				DataMapper::resolve_enum_info(node, info, enum_cache);
				kind->properties.push_back(info);
				kind->names.push_back(name);
				kind->inner.push_back(_inner_selection(child));
			}
		}
		if (!kind->passes || kind->properties.is_empty()) {
			continue;
		}
		const String node_path = String(node->get_path_from_node(p_node));
		if (!kind->collision.is_empty()) {
			_fail(r_result, ERR_DUPLICATE_SYMBOL, vformat("The variable \"%s\" collides with a fixed key of a node record (node_path, type, script).", kind->collision), node_path + "." + kind->collision);
			return TypedArray<Dictionary>();
		}
		Dictionary record;
		record[key_path] = node_path;
		record[key_type] = kind->type;
		record[key_script] = kind->script_path;
		DataMapper::Settings variable_settings = settings;
		variable_settings.holder = node;
		variable_settings.untyped = true; // The format comes later, and it may keep no types (#3417).
		for (uint32_t i = 0; i < kind->properties.size(); i++) {
			const PropertyInfo &info = kind->properties[i];
			const String &name = kind->names[i];
			variable_settings.selection = kind->inner[i].ptr();
			const Variant plain = mapper->value_to_plain(node->get(info.name), info, variable_settings, node_path + "." + name, part.ptr());
			if (!part->is_ok()) {
				_fail(r_result, part->get_error(), part->get_error_message(), part->get_error_variable());
				return TypedArray<Dictionary>();
			}
			if (!part->get_warnings().is_empty()) {
				warnings.append_array(part->get_warnings());
			}
			record[name] = plain;
		}
		records.push_back(record);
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

// One key of a row: whether it is a fixed key, whether it needs DataMapper::group_columns() (dotted or escaped), its snake_case.
struct NodeRecordsKey {
	bool fixed = false;
	bool grouped = false;
	String snake;
};

// One value of a row to write, by the order of the variables of the node.
struct NodeRecordsItem {
	uint32_t order = 0;
	const PropertyInfo *info = nullptr;
	const Ref<PropertySelection> *inner = nullptr;
	String snake;
	Variant value;
};

struct NodeRecordsItemLess {
	_FORCE_INLINE_ bool operator()(const NodeRecordsItem &p_a, const NodeRecordsItem &p_b) const {
		return p_a.order < p_b.order;
	}
};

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
		const Vector<String> entries = _normalize_entries(selection);
		for (const String &entry : selection->get_properties()) {
			const String top = entry.strip_edges().get_slicec('.', 0).to_snake_case();
			if (top.is_empty()) {
				continue;
			}
			only.insert(top);
			PackedStringArray child;
			_select_variable(entries, top, child);
			parts[top] = child;
		}
	}
	const Variant key_path = String("node_path");
	const Variant key_type = String("type");
	PackedStringArray warnings;
	// A second row for the same node: the last one wins.
	HashMap<String, int> last_row;
	for (int i = 0; i < p_records.size(); i++) {
		if (p_records[i].get_type() == Variant::DICTIONARY) {
			last_row[String(Dictionary(p_records[i]).get(key_path, "."))] = i;
		}
	}
	NodeRecordsKinds kinds;
	HashMap<String, NodeRecordsKey> keys;
	Ref<DataResult> part;
	part.instantiate();
	HashSet<String> repeated;
	LocalVector<NodeRecordsItem> items;
	LocalVector<const NodeRecordsKey *> row_keys;
	int applied = 0;
	const bool untyped = p_settings.enum_form == DataMapperOptions::ENUM_FORM_NUMBER && _is_text_only(p_records);
	for (int i = 0; i < p_records.size(); i++) {
		if (p_records[i].get_type() != Variant::DICTIONARY) {
			warnings.push_back(vformat("records[%d] is no record", i));
			continue;
		}
		const Dictionary row = p_records[i];
		const String node_path = row.get(key_path, ".");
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
		bool created = false;
		NodeRecordsKind *kind = _find_kind(kinds, target, created);
		if (created) {
			kind->passes = _passes_classes(target, selection);
			DataMapper::get_mapped_properties(target, kind->properties);
			for (uint32_t p = 0; p < kind->properties.size(); p++) {
				const String snake = String(kind->properties[p].name).to_snake_case();
				kind->by_snake[snake] = p;
				kind->allowed.push_back(only.is_empty() || only.has(snake));
				const PackedStringArray *child = parts.getptr(snake);
				kind->inner.push_back(child != nullptr ? _inner_selection(*child) : Ref<PropertySelection>());
			}
		}
		if (!kind->passes) {
			continue;
		}
		const Variant *type = row.getptr(key_type);
		if (type != nullptr && String(*type) != kind->type) {
			warnings.push_back(vformat("records[%d]: the node \"%s\" is a %s, not a %s", i, node_path, kind->type, String(*type)));
			continue;
		}
		applied++;
		// A row of plain keys is read as it is; a dotted key or a Dictionary value goes through group_columns() first.
		bool grouped = false;
		row_keys.clear();
		for (const KeyValue<Variant, Variant> &entry : row) {
			const String key = entry.key;
			NodeRecordsKey *known = keys.getptr(key);
			if (known == nullptr) {
				known = &keys.insert(key, NodeRecordsKey())->value;
				known->fixed = _is_fixed_key(key);
				known->grouped = key.contains_char('.') || key.contains_char('\\');
				known->snake = key.to_snake_case();
			}
			grouped = grouped || (!known->fixed && (known->grouped || entry.value.get_type() == Variant::DICTIONARY));
			row_keys.push_back(known);
		}
		Dictionary record = row;
		if (grouped) {
			Dictionary columns;
			for (const KeyValue<Variant, Variant> &entry : row) {
				if (!keys[String(entry.key)].fixed) {
					columns[entry.key] = entry.value;
				}
			}
			record = DataMapper::group_columns(columns);
		}
		// Variables the cached list of the kind lacks (a script that adds its own per node): the list of this node.
		LocalVector<PropertyInfo> own;
		bool own_read = false;
		items.clear();
		const String prefix = "records[" + itos(i) + "].";
		uint32_t position = 0;
		for (const KeyValue<Variant, Variant> &entry : record) {
			String snake;
			if (!grouped) {
				const NodeRecordsKey *known = row_keys[position++];
				if (known->fixed) {
					continue;
				}
				snake = known->snake;
			} else {
				const NodeRecordsKey *known = keys.getptr(String(entry.key));
				snake = known != nullptr ? known->snake : String(entry.key).to_snake_case();
			}
			NodeRecordsItem item;
			item.snake = snake;
			item.value = entry.value;
			const int *index = kind->by_snake.getptr(snake);
			if (index != nullptr) {
				if (!kind->allowed[*index]) {
					continue;
				}
				item.order = *index;
				item.info = &kind->properties[*index];
				item.inner = &kind->inner[*index];
			} else {
				if (!own_read) {
					own_read = true;
					DataMapper::get_mapped_properties(target, own);
				}
				for (uint32_t p = 0; p < own.size() && item.info == nullptr; p++) {
					if (String(own[p].name).to_snake_case() == snake) {
						item.order = kind->properties.size() + p;
						item.info = &own[p];
					}
				}
				if (item.info == nullptr) {
					warnings.push_back(vformat("records[%d]: \"%s\" is no variable of the node", i, snake));
					continue;
				}
				if (!only.is_empty() && !only.has(snake)) {
					continue;
				}
			}
			// Two keys for one variable (`max_hp`, `maxHp`): the later one wins.
			bool replaced = false;
			for (NodeRecordsItem &other : items) {
				if (other.info == item.info) {
					other.value = item.value;
					replaced = true;
				}
			}
			if (!replaced) {
				items.push_back(item);
			}
		}
		items.sort_custom<NodeRecordsItemLess>();
		DataMapper::Settings variable_settings = p_settings;
		variable_settings.holder = target;
		variable_settings.untyped = untyped;
		for (const NodeRecordsItem &item : items) {
			const String variable = prefix + item.snake;
			Ref<PropertySelection> own_inner;
			if (item.inner == nullptr) {
				const PackedStringArray *child = parts.getptr(item.snake);
				own_inner = child != nullptr ? _inner_selection(*child) : Ref<PropertySelection>();
			}
			variable_settings.selection = item.inner != nullptr ? item.inner->ptr() : own_inner.ptr();
			const Variant value = mapper->plain_to_value(item.value, *item.info, variable_settings, variable, part.ptr());
			if (!part->is_ok()) {
				warnings.push_back(vformat("%s: %s", variable, part->get_error_message()));
				continue;
			}
			if (!part->get_warnings().is_empty()) {
				warnings.append_array(part->get_warnings());
			}
			const Variant old_value = target->get(item.info->name);
			if (old_value.get_type() == value.get_type() && old_value == value) {
				continue;
			}
			Change change;
			change.object = target->get_instance_id();
			change.property = item.info->name;
			change.old_value = old_value;
			change.new_value = value;
			changes.push_back(change);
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
