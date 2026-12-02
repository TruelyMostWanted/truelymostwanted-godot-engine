/**************************************************************************/
/*  node_table_dialog.cpp                                                 */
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

#include "node_table_dialog.h"

#include "core/io/property_filter.h"
#include "core/io/serializer_options.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"
#include "editor/data/data_table_editor.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/node.h"
#include "scene/main/timer.h"
#include "servers/display/display_server.h"

namespace {

// The classes a node belongs to, innermost first: its script classes (`class_name`), then the native classes up to Node.
void _node_table_get_chain(const Node *p_node, LocalVector<StringName> &r_chain) {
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

bool _node_table_chain_has(const LocalVector<StringName> &p_chain, const StringName &p_class) {
	for (const StringName &name : p_chain) {
		if (name == p_class) {
			return true;
		}
	}
	return false;
}

String _node_table_normalize(const String &p_entry) {
	String prefix, value;
	PropertyFilter::split_entry(p_entry, prefix, value);
	return prefix + ":" + value;
}

// The object that owns the last property of a dotted column (`material.albedo_color`: the material), or null.
Object *_node_table_get_holder(Object *p_object, const Vector<String> &p_parts) {
	Object *object = p_object;
	for (int i = 0; i + 1 < p_parts.size() && object != nullptr; i++) {
		bool valid = false;
		const Variant value = object->get(p_parts[i], &valid);
		object = valid && value.get_type() == Variant::OBJECT ? value.get_validated_object() : nullptr;
	}
	return object;
}

struct _NodeTableSnapshot {
	ObjectID holder;
	StringName property;
	Variant before;
};

// Arrays and Dictionaries are shared references: a copy keeps the value from before.
Variant _node_table_copy(const Variant &p_value) {
	const Variant::Type type = p_value.get_type();
	return type == Variant::ARRAY || type == Variant::DICTIONARY ? p_value.duplicate(false) : p_value;
}

// Snapshots a property; a Dictionary cell over an object changes the fields of that object in place, so the fields too.
void _node_table_snapshot(Object *p_holder, const StringName &p_property, const Variant &p_cell, HashSet<String> &r_seen, LocalVector<_NodeTableSnapshot> &r_list) {
	bool valid = false;
	const Variant value = p_holder->get(p_property, &valid);
	if (!valid) {
		return;
	}
	const String key = itos(p_holder->get_instance_id()) + ":" + String(p_property);
	if (!r_seen.has(key)) {
		r_seen.insert(key);
		_NodeTableSnapshot item;
		item.holder = p_holder->get_instance_id();
		item.property = p_property;
		item.before = _node_table_copy(value);
		r_list.push_back(item);
	}
	if (p_cell.get_type() == Variant::DICTIONARY && value.get_type() == Variant::OBJECT) {
		Object *object = value.get_validated_object();
		if (object) {
			const Dictionary fields = p_cell;
			for (const Variant &field : fields.get_key_list()) {
				_node_table_snapshot(object, StringName(String(field)), fields[field], r_seen, r_list);
			}
		}
	}
}

} // namespace

void NodeTableDialog::collect_nodes(Node *p_root, bool p_descendants, bool p_include_root, LocalVector<Node *> &r_nodes) {
	ERR_FAIL_NULL(p_root);
	if (p_include_root) {
		r_nodes.push_back(p_root);
	}
	// The order of DataTable::create_from_nodes(): children in tree order, descendants depth first, no internal nodes.
	for (int idx = 0; idx < p_root->get_child_count(false); idx++) {
		Node *child = p_root->get_child(idx, false);
		r_nodes.push_back(child);
		if (p_descendants) {
			collect_nodes(child, true, false, r_nodes);
		}
	}
}

void NodeTableDialog::collect_classes(const LocalVector<Node *> &p_nodes, LocalVector<ClassEntry> &r_classes) {
	r_classes.clear();
	HashMap<StringName, int> index;
	HashMap<StringName, LocalVector<StringName>> children;
	LocalVector<ClassEntry> found;
	for (const Node *node : p_nodes) {
		LocalVector<StringName> chain;
		_node_table_get_chain(node, chain);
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

PackedStringArray NodeTableDialog::parse_filter(const String &p_text) {
	PackedStringArray filter;
	for (const String &part : p_text.split(",")) {
		const String entry = part.strip_edges();
		if (!entry.is_empty()) {
			filter.push_back(entry);
		}
	}
	return filter;
}

String NodeTableDialog::join_filter(const PackedStringArray &p_filter) {
	return String(", ").join(p_filter);
}

PackedStringArray NodeTableDialog::set_filter_entry(const PackedStringArray &p_filter, const String &p_entry, bool p_on) {
	const String wanted = _node_table_normalize(p_entry);
	PackedStringArray result;
	bool found = false;
	for (const String &entry : p_filter) {
		if (_node_table_normalize(entry) == wanted) {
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

Node *NodeTableDialog::_get_node() const {
	return ObjectDB::get_instance<Node>(node_id);
}

int NodeTableDialog::_get_table_mode() const {
	const bool descendants = mode_button->get_selected() == 1;
	if (include_check->is_pressed()) {
		return descendants ? Node::NODE_TABLE_SELF_AND_DESCENDANTS : Node::NODE_TABLE_SELF_AND_CHILDREN;
	}
	return descendants ? Node::NODE_TABLE_DESCENDANTS : Node::NODE_TABLE_CHILDREN;
}

void NodeTableDialog::_collect() {
	nodes.clear();
	stored_properties.clear();
	Node *node = _get_node();
	ERR_FAIL_NULL(node);
	collect_nodes(node, mode_button->get_selected() == 1, include_check->is_pressed(), nodes);
	for (const Node *item : nodes) {
		List<PropertyInfo> list;
		item->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			if (info.usage & PROPERTY_USAGE_STORAGE) {
				stored_properties.insert(info.name);
			}
		}
	}
}

Ref<DataTable> NodeTableDialog::_create_table(bool p_preview) const {
	Node *node = _get_node();
	ERR_FAIL_NULL_V(node, Ref<DataTable>());
	// Only entries that match something are given on: a filter being typed must not warn in the console.
	const PackedStringArray entries = parse_filter(filter_edit->get_text());
	PackedStringArray valid;
	for (const String &entry : entries) {
		if (PropertyFilter::is_entry_valid(entry, stored_properties)) {
			valid.push_back(entry);
		}
	}
	if (!entries.is_empty() && valid.is_empty()) {
		return Ref<DataTable>();
	}
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_property_filter(valid);
	Ref<DataTable> table;
	if (p_preview && nodes.size() > (uint32_t)PREVIEW_ROWS) {
		// The first PREVIEW_ROWS nodes, the first node of each class first so that its columns show.
		LocalVector<bool> taken;
		taken.resize(nodes.size());
		HashSet<String> kinds;
		int count = 0;
		for (uint32_t idx = 0; idx < nodes.size(); idx++) {
			taken[idx] = false;
			const Ref<Script> script = nodes[idx]->get_script();
			const String kind = String(nodes[idx]->get_class_name()) + ":" + (script.is_valid() ? script->get_path() : String());
			if (count < PREVIEW_ROWS && !kinds.has(kind)) {
				kinds.insert(kind);
				taken[idx] = true;
				count++;
			}
		}
		for (uint32_t idx = 0; idx < nodes.size() && count < PREVIEW_ROWS; idx++) {
			if (!taken[idx]) {
				taken[idx] = true;
				count++;
			}
		}
		LocalVector<Node *> subset;
		for (uint32_t idx = 0; idx < nodes.size(); idx++) {
			if (taken[idx]) {
				subset.push_back(nodes[idx]);
			}
		}
		table = DataTable::create_from_node_list(node, subset, options, relative_check->is_pressed());
	} else {
		table = DataTable::create_from_node_list(node, nodes, options, relative_check->is_pressed());
	}
	if (table.is_valid()) {
		table->set_name(vformat(TTR("%s nodes"), String(node->get_name())));
	}
	return table;
}

String NodeTableDialog::_get_metadata_key(const Node *p_node) const {
	const Node *scene = EditorNode::get_singleton()->get_edited_scene();
	// An unsaved scene has no path: its root name keeps the unsaved scenes apart.
	const String scene_path = scene ? (scene->get_scene_file_path().is_empty() ? "unsaved:" + String(scene->get_name()) : scene->get_scene_file_path()) : String();
	const String node_path = scene && (scene == p_node || scene->is_ancestor_of(p_node)) ? String(scene->get_path_to(p_node)) : String(".");
	return (scene_path + "::" + node_path).md5_text();
}

void NodeTableDialog::_save_choice() const {
	const Node *node = _get_node();
	if (!node) {
		return;
	}
	Dictionary choice;
	choice["descendants"] = mode_button->get_selected() == 1;
	choice["include_node"] = include_check->is_pressed();
	choice["relative_paths"] = relative_check->is_pressed();
	choice["filter"] = filter_edit->get_text();
	EditorSettings::get_singleton()->set_project_metadata(METADATA_SECTION, _get_metadata_key(node), choice);
}

void NodeTableDialog::_load_choice(const Node *p_node) {
	const Dictionary choice = EditorSettings::get_singleton()->get_project_metadata(METADATA_SECTION, _get_metadata_key(p_node), Dictionary());
	mode_button->select(bool(choice.get("descendants", true)) ? 1 : 0);
	include_check->set_pressed(choice.get("include_node", false));
	relative_check->set_pressed(choice.get("relative_paths", true));
	filter_edit->set_text(choice.get("filter", String()));
}

void NodeTableDialog::_rebuild_classes() {
	Node *node = _get_node();
	ERR_FAIL_NULL(node);
	_collect();
	collect_classes(nodes, classes);
	const TreeItem *previous = class_tree->get_selected();
	const StringName selected = previous ? StringName(String(previous->get_metadata(0))) : StringName();
	updating = true;
	class_tree->clear();
	TreeItem *root = class_tree->create_item();
	HashMap<StringName, TreeItem *> items;
	TreeItem *to_select = nullptr;
	for (const ClassEntry &entry : classes) {
		HashMap<StringName, TreeItem *>::Iterator parent_item = items.find(entry.parent);
		TreeItem *item = class_tree->create_item(parent_item != items.end() ? parent_item->value : root);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_editable(0, true);
		item->set_text(0, vformat("%s (%d)", String(entry.name), entry.count));
		item->set_icon(0, EditorNode::get_singleton()->get_class_icon(entry.name, "Node"));
		item->set_metadata(0, String(entry.name));
		items.insert(entry.name, item);
		if (entry.name == selected || (!to_select && selected == StringName() && entry.parent == StringName())) {
			to_select = item;
		}
	}
	if (to_select) {
		to_select->select(0);
	}
	updating = false;
	_rebuild_properties();
	_update_checks();
}

void NodeTableDialog::_rebuild_properties() {
	updating = true;
	property_tree->clear();
	TreeItem *root = property_tree->create_item();
	const TreeItem *selected = class_tree->get_selected();
	if (selected == nullptr) {
		property_label->set_text(TTR("Properties"));
		updating = false;
		return;
	}
	const StringName class_name = StringName(String(selected->get_metadata(0)));
	property_label->set_text(vformat(TTR("Properties of %s"), String(class_name)));
	// The types come from the first node of the class.
	HashMap<String, Variant::Type> types;
	for (const Node *item : nodes) {
		LocalVector<StringName> chain;
		_node_table_get_chain(item, chain);
		if (!_node_table_chain_has(chain, class_name)) {
			continue;
		}
		List<PropertyInfo> list;
		item->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			types[info.name] = info.type;
		}
		break;
	}
	LocalVector<String> names;
	PropertyFilter::get_declared_properties(class_name, names);
	for (const String &name : names) {
		TreeItem *item = property_tree->create_item(root);
		const Variant::Type type = types.has(name) ? types[name] : Variant::NIL;
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_editable(0, true);
		item->set_text(0, name);
		item->set_metadata(0, name);
		if (type != Variant::NIL) {
			item->set_icon(0, get_editor_theme_icon(Variant::get_type_name(type)));
			item->set_tooltip_text(0, Variant::get_type_name(type));
		}
	}
	updating = false;
}

void NodeTableDialog::_update_checks() {
	HashSet<String> set;
	for (const String &entry : parse_filter(filter_edit->get_text())) {
		set.insert(_node_table_normalize(entry));
	}
	updating = true;
	if (class_tree->get_root()) {
		for (TreeItem *item = class_tree->get_root()->get_first_child(); item; item = item->get_next_in_tree()) {
			item->set_checked(0, set.has("c:" + String(item->get_metadata(0))));
		}
	}
	if (property_tree->get_root()) {
		for (TreeItem *item = property_tree->get_root()->get_first_child(); item; item = item->get_next()) {
			item->set_checked(0, set.has("p:" + String(item->get_metadata(0))));
		}
	}
	PopupMenu *popup = type_button->get_popup();
	for (int idx = 0; idx < popup->get_item_count(); idx++) {
		popup->set_item_checked(idx, set.has("t:" + Variant::get_type_name(Variant::Type(popup->get_item_id(idx)))));
	}
	updating = false;
}

void NodeTableDialog::_update_preview() {
	if (!_get_node()) {
		return;
	}
	const Ref<DataTable> table = _create_table(true);
	preview->set_table(table);
	const PackedStringArray entries = parse_filter(filter_edit->get_text());
	PackedStringArray ignored;
	for (const String &entry : entries) {
		if (!PropertyFilter::is_entry_valid(entry, stored_properties)) {
			ignored.push_back(entry);
		}
	}
	String text;
	if (table.is_null()) {
		text = entries.is_empty() ? TTR("No nodes.") : TTR("The filter matches no property.");
	} else {
		text = vformat(TTR("Preview: the first %d of %d rows, %d columns"), MIN((int)nodes.size(), PREVIEW_ROWS), (int)nodes.size(), table->get_column_count());
	}
	if (!ignored.is_empty()) {
		text += " " + vformat(TTR("Ignored: %s"), join_filter(ignored));
	}
	preview_label->set_text(text);
	// A filter that matches nothing is shown in the error color.
	if (table.is_null() && !entries.is_empty()) {
		filter_edit->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("error_color"), EditorStringName(Editor)));
	} else {
		filter_edit->remove_theme_color_override(SceneStringName(font_color));
	}
}

void NodeTableDialog::_set_entry(const String &p_entry, bool p_on) {
	filter_edit->set_text(join_filter(set_filter_entry(parse_filter(filter_edit->get_text()), p_entry, p_on)));
	_update_checks();
	_update_preview();
}

void NodeTableDialog::_class_selected() {
	if (!updating) {
		_rebuild_properties();
		_update_checks();
	}
}

void NodeTableDialog::_class_edited() {
	const TreeItem *item = class_tree->get_edited();
	if (item && !updating) {
		_set_entry("c:" + String(item->get_metadata(0)), item->is_checked(0));
	}
}

void NodeTableDialog::_property_edited() {
	const TreeItem *item = property_tree->get_edited();
	if (item && !updating) {
		_set_entry("p:" + String(item->get_metadata(0)), item->is_checked(0));
	}
}

void NodeTableDialog::_type_menu_pressed(int p_id) {
	PopupMenu *popup = type_button->get_popup();
	const int index = popup->get_item_index(p_id);
	_set_entry("t:" + Variant::get_type_name(Variant::Type(p_id)), !popup->is_item_checked(index));
}

void NodeTableDialog::_options_changed() {
	if (updating) {
		return;
	}
	_rebuild_classes();
	_update_preview();
}

void NodeTableDialog::_filter_changed(const String &) {
	// The checks follow at once, the preview when the typing pauses.
	_update_checks();
	if (filter_timer->is_inside_tree()) {
		filter_timer->start();
	}
}

void NodeTableDialog::_visibility_changed() {
	// Closing with the window button saves the choice too.
	if (!is_visible()) {
		_save_choice();
	}
}

void NodeTableDialog::_copy_filter() {
	DisplayServer::get_singleton()->clipboard_set(filter_edit->get_text());
}

void NodeTableDialog::_confirmed() {
	_save_choice();
	const Ref<DataTable> table = _create_table(false);
	if (table.is_null()) {
		EditorToaster::get_singleton()->popup_str(TTR("The node table is empty: no node or no property matches."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	DataTableEditor *editor = DataTableEditor::get_singleton();
	ERR_FAIL_NULL(editor);
	editor->edit(table);
	editor->make_visible();
}

void NodeTableDialog::popup_create(Node *p_node) {
	ERR_FAIL_NULL(p_node);
	node_id = p_node->get_instance_id();
	set_title(vformat(TTR("Create Node Table - %s"), String(p_node->get_name())));
	updating = true;
	include_check->set_text(vformat(TTR("Include \"%s\""), String(p_node->get_name())));
	_load_choice(p_node);
	updating = false;
	_rebuild_classes();
	_update_preview();
	popup_centered_clamped(Size2(900, 700) * EDSCALE, 0.8);
}

void NodeTableDialog::popup_apply(Node *p_node) {
	ERR_FAIL_NULL(p_node);
	apply_node_id = p_node->get_instance_id();
	apply_dialog->clear_filters();
	for (int format = 0; format < DataTable::FORMAT_MAX; format++) {
		const DataTableCodec *codec = DataTable::get_codec(DataTable::Format(format));
		if (codec) {
			apply_dialog->add_filter("*." + String(codec->extensions).replace(",", ", *."), DataTable::get_format_name(DataTable::Format(format)));
		}
	}
	apply_dialog->popup_file_dialog();
}

Error NodeTableDialog::compute_apply(Node *p_root, const Ref<DataTable> &p_table, LocalVector<ApplyChange> &r_changes) {
	ERR_FAIL_NULL_V(p_root, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	r_changes.clear();
	int path_column = p_table->find_column("node_path");
	if (path_column == -1 && p_table->get_key_column() != StringName()) {
		path_column = p_table->find_column(p_table->get_key_column());
	}
	if (path_column == -1) {
		return ERR_INVALID_DATA;
	}
	// The values before: every cell's property on the node of its row (or on the resource of a dotted column).
	HashSet<String> seen;
	LocalVector<_NodeTableSnapshot> before;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		if (!p_table->has_cell(row, path_column)) {
			continue;
		}
		Node *target = p_root->get_node_or_null(NodePath(String(p_table->get_cell(row, path_column))));
		if (!target) {
			continue;
		}
		for (int column = 0; column < p_table->get_column_count(); column++) {
			if (column == path_column || !p_table->has_cell(row, column)) {
				continue;
			}
			const Vector<String> parts = String(p_table->get_column_name(column)).split(".");
			Object *holder = _node_table_get_holder(target, parts);
			if (holder) {
				_node_table_snapshot(holder, StringName(parts[parts.size() - 1]), p_table->get_cell(row, column), seen, before);
			}
		}
	}
	const Error err = p_table->apply_to_nodes(p_root);
	// The nodes get their old values back: the undo action sets the new ones, so that it is one consistent action.
	for (const _NodeTableSnapshot &item : before) {
		Object *holder = ObjectDB::get_instance(item.holder);
		if (!holder) {
			continue;
		}
		const Variant now = holder->get(item.property);
		if (now.get_type() == item.before.get_type() && now == item.before) {
			continue;
		}
		ApplyChange change;
		change.holder = item.holder;
		change.property = item.property;
		change.before = item.before;
		change.after = _node_table_copy(now);
		r_changes.push_back(change);
	}
	for (int idx = (int)r_changes.size() - 1; idx >= 0; idx--) {
		ObjectDB::get_instance(r_changes[idx].holder)->set(r_changes[idx].property, r_changes[idx].before);
	}
	return err;
}

Error NodeTableDialog::compute_apply_file(Node *p_root, const String &p_path, LocalVector<ApplyChange> &r_changes) {
	r_changes.clear();
	Ref<DataTable> table;
	table.instantiate();
	if (table->load(p_path) != OK) {
		return ERR_FILE_CANT_READ;
	}
	return compute_apply(p_root, table, r_changes);
}

void NodeTableDialog::_apply_file_selected(const String &p_path) {
	Node *node = ObjectDB::get_instance<Node>(apply_node_id);
	ERR_FAIL_NULL(node);
	LocalVector<ApplyChange> changes;
	const Error err = compute_apply_file(node, p_path, changes);
	if (err == ERR_FILE_CANT_READ) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Can't read the table \"%s\"."), p_path.get_file()), EditorToaster::SEVERITY_ERROR);
		return;
	}
	if (err == ERR_INVALID_DATA) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" has no node_path column."), p_path.get_file()), EditorToaster::SEVERITY_ERROR);
		return;
	}
	if (changes.is_empty()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" changes no property."), p_path.get_file()), EditorToaster::SEVERITY_INFO);
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Apply Node Table"), UndoRedo::MERGE_DISABLE, EditorNode::get_singleton()->get_edited_scene());
	add_apply_changes(changes, undo_redo);
	undo_redo->commit_action();
	EditorToaster::get_singleton()->popup_str(vformat(TTR("Applied \"%s\": %d properties changed."), p_path.get_file(), (int)changes.size()), EditorToaster::SEVERITY_INFO);
}

void NodeTableDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			copy_button->set_button_icon(get_editor_theme_icon(SNAME("ActionCopy")));
		} break;
	}
}

NodeTableDialog::NodeTableDialog() {
	set_ok_button_text(TTR("Open in Data Table Dock"));
	connect(SceneStringName(confirmed), callable_mp(this, &NodeTableDialog::_confirmed));
	connect(SNAME("canceled"), callable_mp(this, &NodeTableDialog::_save_choice));
	connect(SceneStringName(visibility_changed), callable_mp(this, &NodeTableDialog::_visibility_changed));

	VBoxContainer *main = memnew(VBoxContainer);
	add_child(main);

	HBoxContainer *options = memnew(HBoxContainer);
	main->add_child(options);
	options->add_child(memnew(Label(TTR("Nodes"))));
	mode_button = memnew(OptionButton);
	mode_button->add_item(TTR("Children"));
	mode_button->add_item(TTR("Descendants"));
	mode_button->select(1);
	mode_button->connect(SceneStringName(item_selected), callable_mp(this, &NodeTableDialog::_options_changed).unbind(1));
	options->add_child(mode_button);
	include_check = memnew(CheckBox);
	include_check->connect(SceneStringName(toggled), callable_mp(this, &NodeTableDialog::_options_changed).unbind(1));
	options->add_child(include_check);
	relative_check = memnew(CheckBox(TTR("Relative paths")));
	relative_check->set_pressed(true);
	relative_check->connect(SceneStringName(toggled), callable_mp(this, &NodeTableDialog::_options_changed).unbind(1));
	options->add_child(relative_check);
	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	options->add_child(spacer);
	type_button = memnew(MenuButton);
	type_button->set_text(TTR("Types"));
	type_button->set_flat(false);
	type_button->set_tooltip_text(TTR("Adds every property of a Variant type to the filter (t:Type)."));
	PopupMenu *types = type_button->get_popup();
	types->set_hide_on_checkable_item_selection(false);
	for (int type = Variant::BOOL; type < Variant::VARIANT_MAX; type++) {
		if (type == Variant::RID || type == Variant::CALLABLE || type == Variant::SIGNAL) {
			continue;
		}
		types->add_check_item(Variant::get_type_name(Variant::Type(type)), type);
	}
	types->connect(SceneStringName(id_pressed), callable_mp(this, &NodeTableDialog::_type_menu_pressed));
	options->add_child(type_button);

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main->add_child(split);

	VBoxContainer *class_box = memnew(VBoxContainer);
	class_box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(class_box);
	class_box->add_child(memnew(Label(TTR("Classes"))));
	class_tree = memnew(Tree);
	class_tree->set_hide_root(true);
	class_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	class_tree->set_custom_minimum_size(Size2(260, 200) * EDSCALE);
	class_tree->connect(SceneStringName(item_selected), callable_mp(this, &NodeTableDialog::_class_selected));
	class_tree->connect(SNAME("item_edited"), callable_mp(this, &NodeTableDialog::_class_edited));
	class_box->add_child(class_tree);

	VBoxContainer *property_box = memnew(VBoxContainer);
	property_box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(property_box);
	property_label = memnew(Label(TTR("Properties")));
	property_box->add_child(property_label);
	property_tree = memnew(Tree);
	property_tree->set_hide_root(true);
	property_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	property_tree->set_custom_minimum_size(Size2(260, 200) * EDSCALE);
	property_tree->connect(SNAME("item_edited"), callable_mp(this, &NodeTableDialog::_property_edited));
	property_box->add_child(property_tree);

	HBoxContainer *filter_box = memnew(HBoxContainer);
	main->add_child(filter_box);
	filter_box->add_child(memnew(Label(TTR("Filter"))));
	filter_edit = memnew(LineEdit);
	filter_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	filter_edit->set_clear_button_enabled(true);
	filter_edit->set_placeholder(TTR("All stored properties: c:Control, p:visible, t:Color"));
	filter_edit->set_tooltip_text(TTR("The property filter of the table: p:property, c:Class (the properties the class declares), t:Type."));
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &NodeTableDialog::_filter_changed));
	filter_box->add_child(filter_edit);
	copy_button = memnew(Button);
	copy_button->set_text(TTR("Copy"));
	copy_button->connect(SceneStringName(pressed), callable_mp(this, &NodeTableDialog::_copy_filter));
	filter_box->add_child(copy_button);
	filter_timer = memnew(Timer);
	filter_timer->set_one_shot(true);
	filter_timer->set_wait_time(0.3);
	filter_timer->connect(SNAME("timeout"), callable_mp(this, &NodeTableDialog::_update_preview));
	add_child(filter_timer);

	preview_label = memnew(Label);
	main->add_child(preview_label);
	preview = memnew(EditorDataTableGrid);
	preview->set_editable(false);
	preview->set_row_limit(PREVIEW_ROWS);
	preview->set_custom_minimum_size(Size2(0, 220) * EDSCALE);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main->add_child(preview);

	apply_dialog = memnew(EditorFileDialog);
	apply_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	apply_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	apply_dialog->set_title(TTR("Apply Node Table"));
	apply_dialog->connect(SNAME("file_selected"), callable_mp(this, &NodeTableDialog::_apply_file_selected));
	add_child(apply_dialog);
}
