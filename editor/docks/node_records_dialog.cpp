/**************************************************************************/
/*  node_records_dialog.cpp                                               */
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

#include "node_records_dialog.h"

#include "core/io/data_result.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"
#include "scene/main/node.h"

namespace {

// The classes a node belongs to, innermost first: its script classes (`class_name`), then the native classes up to Node.
void _node_records_get_chain(const Node *p_node, LocalVector<StringName> &r_chain) {
	Ref<Script> script = p_node->get_script();
	while (script.is_valid()) {
		const StringName global_name = script->get_global_name();
		if (global_name != StringName()) {
			r_chain.push_back(global_name);
		}
		script = script->get_base_script();
	}
	StringName native = p_node->get_class_name();
	while (native != StringName() && native != SNAME("Object")) {
		r_chain.push_back(native);
		native = ClassDB::get_parent_class(native);
	}
}

// The prefix (`p`, `c` or `t`; `p` if there is none) and the value of an entry of the filter list of this dialog.
void _node_records_split_entry(const String &p_entry, String &r_prefix, String &r_value) {
	r_prefix = "p";
	r_value = p_entry.strip_edges();
	if (r_value.length() >= 2 && r_value[1] == ':' && (r_value[0] == 'p' || r_value[0] == 'c' || r_value[0] == 't')) {
		r_prefix = r_value.substr(0, 1);
		r_value = r_value.substr(2).strip_edges();
	}
}

String _node_records_normalize(const String &p_entry) {
	String prefix, value;
	_node_records_split_entry(p_entry, prefix, value);
	return prefix + ":" + value;
}

} // namespace

void NodeRecordsDialog::collect_nodes(Node *p_root, NodeRecords::Scope p_scope, LocalVector<Node *> &r_nodes) {
	ERR_FAIL_NULL(p_root);
	if (p_scope == NodeRecords::SCOPE_SELF_AND_CHILDREN || p_scope == NodeRecords::SCOPE_SELF_AND_DESCENDANTS) {
		r_nodes.push_back(p_root);
	}
	const bool descendants = p_scope == NodeRecords::SCOPE_DESCENDANTS || p_scope == NodeRecords::SCOPE_SELF_AND_DESCENDANTS;
	// The order of NodeRecords::collect(): children in tree order, descendants depth first, no internal nodes.
	for (int idx = 0; idx < p_root->get_child_count(false); idx++) {
		Node *child = p_root->get_child(idx, false);
		r_nodes.push_back(child);
		if (descendants) {
			collect_nodes(child, NodeRecords::SCOPE_DESCENDANTS, r_nodes);
		}
	}
}

void NodeRecordsDialog::collect_classes(const LocalVector<Node *> &p_nodes, LocalVector<ClassEntry> &r_classes) {
	r_classes.clear();
	HashMap<StringName, int> index;
	HashMap<StringName, LocalVector<StringName>> children;
	LocalVector<ClassEntry> found;
	for (const Node *node : p_nodes) {
		LocalVector<StringName> chain;
		_node_records_get_chain(node, chain);
		for (uint32_t idx = 0; idx < chain.size(); idx++) {
			HashMap<StringName, int>::Iterator at = index.find(chain[idx]);
			if (at == index.end()) {
				ClassEntry entry;
				entry.name = chain[idx];
				entry.parent = idx + 1 < chain.size() ? chain[idx + 1] : StringName();
				index.insert(entry.name, found.size());
				children[entry.parent].push_back(entry.name);
				found.push_back(entry);
				at = index.find(chain[idx]);
			}
			found[at->value].count++;
		}
	}
	// Tree order: parents first, siblings sorted.
	LocalVector<StringName> stack;
	stack.push_back(StringName());
	while (!stack.is_empty()) {
		const StringName current = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		if (current != StringName()) {
			r_classes.push_back(found[index[current]]);
		}
		LocalVector<StringName> *list = children.getptr(current);
		if (list) {
			list->sort_custom<StringName::AlphCompare>();
			for (int idx = (int)list->size() - 1; idx >= 0; idx--) {
				stack.push_back((*list)[idx]);
			}
		}
	}
}

PackedStringArray NodeRecordsDialog::parse_filter(const String &p_text) {
	PackedStringArray filter;
	for (const String &part : p_text.split(",")) {
		const String entry = part.strip_edges();
		if (!entry.is_empty()) {
			filter.push_back(entry);
		}
	}
	return filter;
}

String NodeRecordsDialog::join_filter(const PackedStringArray &p_filter) {
	return String(", ").join(p_filter);
}

PackedStringArray NodeRecordsDialog::set_filter_entry(const PackedStringArray &p_filter, const String &p_entry, bool p_on) {
	const String wanted = _node_records_normalize(p_entry);
	PackedStringArray result;
	bool found = false;
	for (const String &entry : p_filter) {
		if (_node_records_normalize(entry) == wanted) {
			found = true;
			if (!p_on) {
				continue;
			}
		}
		result.push_back(entry);
	}
	if (p_on && !found) {
		result.push_back(p_entry);
	}
	return result;
}

Ref<PropertySelection> NodeRecordsDialog::make_selection(const PackedStringArray &p_filter) {
	PackedStringArray class_entries;
	PackedStringArray property_entries;
	for (const String &entry : p_filter) {
		String prefix, value;
		_node_records_split_entry(entry, prefix, value);
		if (value.is_empty()) {
			continue;
		}
		(prefix == "c" ? class_entries : property_entries).push_back(value);
	}
	Ref<PropertySelection> selection;
	if (class_entries.is_empty() && property_entries.is_empty()) {
		return selection;
	}
	selection.instantiate();
	selection->set_classes(class_entries);
	selection->set_properties(property_entries);
	return selection;
}

Error NodeRecordsDialog::plan_apply_table(Node *p_root, const Ref<DataTable> &p_table, Vector<NodeRecords::Change> &r_changes, String *r_message) {
	ERR_FAIL_NULL_V(p_root, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	r_changes.clear();
	Ref<DataResult> result;
	result.instantiate();
	r_changes = NodeRecords::plan_apply(p_root, p_table->get_rows(), NodeRecords::make_settings(Ref<DataMapperOptions>(), Ref<PropertySelection>()), result.ptr());
	if (!result->is_ok()) {
		if (r_message) {
			*r_message = result->get_error_message();
		}
		r_changes.clear();
		return result->get_error();
	}
	return OK;
}

Error NodeRecordsDialog::plan_apply_file(Node *p_root, const String &p_path, Vector<NodeRecords::Change> &r_changes, String *r_message) {
	r_changes.clear();
	Ref<DataTable> table;
	table.instantiate();
	if (table->load(p_path) != OK) {
		return ERR_FILE_CANT_READ;
	}
	return plan_apply_table(p_root, table, r_changes, r_message);
}
