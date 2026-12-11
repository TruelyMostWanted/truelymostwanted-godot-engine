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
#include "core/io/property_filter.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"
#include "editor/data/data_table_editor.h"
#include "editor/data/data_table_editor_format.h"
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
#include "scene/gui/option_button.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/node.h"
#include "scene/main/timer.h"
#include "servers/display/display_server.h"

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

bool _node_records_chain_has(const LocalVector<StringName> &p_chain, const StringName &p_class) {
	for (const StringName &name : p_chain) {
		if (name == p_class) {
			return true;
		}
	}
	return false;
}

String _node_records_normalize(const String &p_entry) {
	String prefix, value;
	PropertyFilter::split_entry(p_entry, prefix, value);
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
		PropertyFilter::split_entry(entry, prefix, value);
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

Node *NodeRecordsDialog::_get_node() const {
	return ObjectDB::get_instance<Node>(node_id);
}

NodeRecords::Scope NodeRecordsDialog::_get_scope() const {
	const bool descendants = scope_button->get_selected() == 1;
	if (include_check->is_pressed()) {
		return descendants ? NodeRecords::SCOPE_SELF_AND_DESCENDANTS : NodeRecords::SCOPE_SELF_AND_CHILDREN;
	}
	return descendants ? NodeRecords::SCOPE_DESCENDANTS : NodeRecords::SCOPE_CHILDREN;
}

void NodeRecordsDialog::_collect() {
	nodes.clear();
	Node *node = _get_node();
	ERR_FAIL_NULL(node);
	collect_nodes(node, _get_scope(), nodes);
}

Ref<DataTable> NodeRecordsDialog::_create_table(String *r_message) const {
	Node *node = _get_node();
	ERR_FAIL_NULL_V(node, Ref<DataTable>());
	Ref<DataResult> result;
	result.instantiate();
	const TypedArray<Dictionary> records = NodeRecords::collect(node, make_selection(parse_filter(filter_edit->get_text())), _get_scope(), Ref<DataMapperOptions>(), result.ptr());
	if (!result->is_ok()) {
		if (r_message) {
			*r_message = result->get_error_message();
		}
		return Ref<DataTable>();
	}
	if (records.is_empty()) {
		return Ref<DataTable>();
	}
	Ref<DataTable> table = DataTable::create_from_records(records);
	if (table.is_valid()) {
		table->set_name(vformat(TTR("%s nodes"), String(node->get_name())));
	}
	return table;
}

String NodeRecordsDialog::_get_metadata_key(const Node *p_node) const {
	const Node *scene = EditorNode::get_singleton()->get_edited_scene();
	// An unsaved scene has no path: its root name keeps the unsaved scenes apart.
	const String scene_path = scene ? (scene->get_scene_file_path().is_empty() ? "unsaved:" + String(scene->get_name()) : scene->get_scene_file_path()) : String();
	const String node_path = scene && (scene == p_node || scene->is_ancestor_of(p_node)) ? String(scene->get_path_to(p_node)) : String(".");
	return (scene_path + "::" + node_path).md5_text();
}

void NodeRecordsDialog::_save_choice() const {
	const Node *node = _get_node();
	if (!node) {
		return;
	}
	Dictionary choice;
	choice["descendants"] = scope_button->get_selected() == 1;
	choice["include_node"] = include_check->is_pressed();
	choice["filter"] = filter_edit->get_text();
	EditorSettings::get_singleton()->set_project_metadata(METADATA_SECTION, _get_metadata_key(node), choice);
}

void NodeRecordsDialog::_load_choice(const Node *p_node) {
	const Dictionary choice = EditorSettings::get_singleton()->get_project_metadata(METADATA_SECTION, _get_metadata_key(p_node), Dictionary());
	scope_button->select(bool(choice.get("descendants", true)) ? 1 : 0);
	include_check->set_pressed(choice.get("include_node", false));
	filter_edit->set_text(choice.get("filter", String()));
}

void NodeRecordsDialog::_rebuild_classes() {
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

void NodeRecordsDialog::_rebuild_properties() {
	updating = true;
	property_tree->clear();
	TreeItem *root = property_tree->create_item();
	const TreeItem *selected = class_tree->get_selected();
	if (selected == nullptr) {
		property_label->set_text(TTR("Variables"));
		updating = false;
		return;
	}
	const StringName class_name = StringName(String(selected->get_metadata(0)));
	property_label->set_text(vformat(TTR("Variables of %s"), String(class_name)));
	// The types come from the first node of the class.
	HashMap<String, Variant::Type> types;
	for (const Node *item : nodes) {
		LocalVector<StringName> chain;
		_node_records_get_chain(item, chain);
		if (!_node_records_chain_has(chain, class_name)) {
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

void NodeRecordsDialog::_update_checks() {
	HashSet<String> set;
	for (const String &entry : parse_filter(filter_edit->get_text())) {
		set.insert(_node_records_normalize(entry));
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
	updating = false;
}

void NodeRecordsDialog::_update_preview() {
	if (!_get_node()) {
		return;
	}
	String message;
	const Ref<DataTable> full = _create_table(&message);
	Ref<DataTable> table = full;
	if (full.is_valid() && full->get_row_count() > PREVIEW_ROWS) {
		// The first PREVIEW_ROWS records, the first record of each kind first so that its columns show.
		const TypedArray<Dictionary> rows = full->get_rows();
		LocalVector<bool> taken;
		taken.resize(rows.size());
		HashSet<String> kinds;
		int count = 0;
		for (int idx = 0; idx < rows.size(); idx++) {
			taken[idx] = false;
			const Dictionary row = rows[idx];
			const String kind = String(row.get("type", String())) + ":" + String(row.get("script", String()));
			if (count < PREVIEW_ROWS && !kinds.has(kind)) {
				kinds.insert(kind);
				taken[idx] = true;
				count++;
			}
		}
		for (int idx = 0; idx < rows.size() && count < PREVIEW_ROWS; idx++) {
			if (!taken[idx]) {
				taken[idx] = true;
				count++;
			}
		}
		TypedArray<Dictionary> subset;
		for (int idx = 0; idx < rows.size(); idx++) {
			if (taken[idx]) {
				subset.push_back(rows[idx]);
			}
		}
		table = DataTable::create_from_records(subset);
	}
	preview->set_table(table);
	const PackedStringArray entries = parse_filter(filter_edit->get_text());
	String text;
	if (full.is_null()) {
		text = !message.is_empty() ? message : (entries.is_empty() ? TTR("No nodes.") : TTR("The filter matches no node or variable."));
	} else {
		const int rows_total = full->get_row_count();
		const int columns = full->get_column_count();
		const String records = vformat(TTRN("the first %d of %d record", "the first %d of %d records", rows_total), MIN(rows_total, PREVIEW_ROWS), rows_total);
		text = vformat(TTR("Preview: %s, %s"), records, vformat(TTRN("%d column", "%d columns", columns), columns));
	}
	preview_label->set_text(text);
	// A filter that matches nothing is shown in the error color and the message is the tooltip.
	if (full.is_null() && !entries.is_empty()) {
		const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
		filter_edit->add_theme_color_override(SceneStringName(font_color), error_color);
		preview_label->add_theme_color_override(SceneStringName(font_color), error_color);
		filter_edit->set_tooltip_text(text);
	} else {
		filter_edit->remove_theme_color_override(SceneStringName(font_color));
		preview_label->remove_theme_color_override(SceneStringName(font_color));
		filter_edit->set_tooltip_text(_filter_tooltip());
	}
}

String NodeRecordsDialog::_filter_tooltip() {
	return TTR("Which nodes and variables become records, separated by commas.\nc:Class keeps only nodes of that class, for example c:Control.\np:name adds a variable; a dot reads a value inside it, for example p:material.albedo_color is the albedo color of the material.\nAn empty filter takes all variables of the nodes' scripts.");
}

void NodeRecordsDialog::_set_entry(const String &p_entry, bool p_on) {
	filter_edit->set_text(join_filter(set_filter_entry(parse_filter(filter_edit->get_text()), p_entry, p_on)));
	_update_checks();
	_update_preview();
}

void NodeRecordsDialog::_class_selected() {
	if (!updating) {
		_rebuild_properties();
		_update_checks();
	}
}

void NodeRecordsDialog::_class_edited() {
	const TreeItem *item = class_tree->get_edited();
	if (item && !updating) {
		_set_entry("c:" + String(item->get_metadata(0)), item->is_checked(0));
	}
}

void NodeRecordsDialog::_property_edited() {
	const TreeItem *item = property_tree->get_edited();
	if (item && !updating) {
		_set_entry("p:" + String(item->get_metadata(0)), item->is_checked(0));
	}
}

void NodeRecordsDialog::_options_changed() {
	if (updating) {
		return;
	}
	_rebuild_classes();
	_update_preview();
}

void NodeRecordsDialog::_filter_changed(const String &) {
	// The checks follow at once, the preview when the typing pauses.
	_update_checks();
	if (filter_timer->is_inside_tree()) {
		filter_timer->start();
	}
}

void NodeRecordsDialog::_visibility_changed() {
	// Closing with the window button saves the choice too.
	if (!is_visible()) {
		_save_choice();
	}
}

void NodeRecordsDialog::_copy_filter() {
	DisplayServer::get_singleton()->clipboard_set(filter_edit->get_text());
}

void NodeRecordsDialog::_confirmed() {
	_save_choice();
	String message;
	const Ref<DataTable> table = _create_table(&message);
	if (table.is_null()) {
		EditorToaster::get_singleton()->popup_str(message.is_empty() ? TTR("There are no records: no node or variable matches.") : message, EditorToaster::SEVERITY_WARNING);
		return;
	}
	DataTableEditor *editor = DataTableEditor::get_singleton();
	ERR_FAIL_NULL(editor);
	editor->edit(table);
	editor->make_visible();
}

void NodeRecordsDialog::popup_create(Node *p_node) {
	ERR_FAIL_NULL(p_node);
	node_id = p_node->get_instance_id();
	set_title(vformat(TTR("Create Node Records - %s"), String(p_node->get_name())));
	updating = true;
	include_check->set_text(vformat(TTR("Include \"%s\""), String(p_node->get_name())));
	include_check->set_tooltip_text(vformat(TTR("Also make a record of \"%s\" itself."), String(p_node->get_name())));
	_load_choice(p_node);
	updating = false;
	_rebuild_classes();
	_update_preview();
	popup_centered_clamped(Size2(900, 700) * EDSCALE, 0.8);
}

void NodeRecordsDialog::popup_apply(Node *p_node) {
	ERR_FAIL_NULL(p_node);
	apply_node_id = p_node->get_instance_id();
	// Only the formats DataTable.load() reads by the ending.
	apply_dialog->set_filters(DataTableEditorFormat::get_table_file_filters());
	apply_dialog->popup_file_dialog();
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

void NodeRecordsDialog::_apply_file_selected(const String &p_path) {
	Node *node = ObjectDB::get_instance<Node>(apply_node_id);
	ERR_FAIL_NULL(node);
	Vector<NodeRecords::Change> changes;
	String message;
	const Error err = plan_apply_file(node, p_path, changes, &message);
	if (err == ERR_FILE_CANT_READ) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Can't read the table \"%s\"."), p_path.get_file()), EditorToaster::SEVERITY_ERROR);
		return;
	}
	if (err != OK) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Can't apply \"%s\": %s"), p_path.get_file(), message), EditorToaster::SEVERITY_ERROR);
		return;
	}
	if (changes.is_empty()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("\"%s\" changes no variable."), p_path.get_file()), EditorToaster::SEVERITY_INFO);
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Apply Node Records"), UndoRedo::MERGE_DISABLE, EditorNode::get_singleton()->get_edited_scene());
	add_apply_changes(changes, undo_redo);
	undo_redo->commit_action();
	const int changed = changes.size();
	EditorToaster::get_singleton()->popup_str(vformat(TTRN("Applied \"%s\": %d variable changed.", "Applied \"%s\": %d variables changed.", changed), p_path.get_file(), changed), EditorToaster::SEVERITY_INFO);
}

void NodeRecordsDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			copy_button->set_button_icon(get_editor_theme_icon(SNAME("ActionCopy")));
		} break;
	}
}

NodeRecordsDialog::NodeRecordsDialog() {
	set_ok_button_text(TTR("Open as Table"));
	connect(SceneStringName(confirmed), callable_mp(this, &NodeRecordsDialog::_confirmed));
	connect(SNAME("canceled"), callable_mp(this, &NodeRecordsDialog::_save_choice));
	connect(SceneStringName(visibility_changed), callable_mp(this, &NodeRecordsDialog::_visibility_changed));

	VBoxContainer *main = memnew(VBoxContainer);
	add_child(main);

	HBoxContainer *options = memnew(HBoxContainer);
	main->add_child(options);
	options->add_child(memnew(Label(TTR("Nodes"))));
	scope_button = memnew(OptionButton);
	scope_button->add_item(TTR("Children"));
	scope_button->add_item(TTR("Descendants"));
	scope_button->select(1);
	scope_button->set_tooltip_text(TTR("Children: only the direct child nodes.\nDescendants: the child nodes and all nodes below them."));
	scope_button->connect(SceneStringName(item_selected), callable_mp(this, &NodeRecordsDialog::_options_changed).unbind(1));
	options->add_child(scope_button);
	include_check = memnew(CheckBox);
	include_check->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	include_check->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	include_check->connect(SceneStringName(toggled), callable_mp(this, &NodeRecordsDialog::_options_changed).unbind(1));
	options->add_child(include_check);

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
	class_tree->set_custom_minimum_size(Size2(260, 120) * EDSCALE);
	class_tree->connect(SceneStringName(item_selected), callable_mp(this, &NodeRecordsDialog::_class_selected));
	class_tree->connect(SNAME("item_edited"), callable_mp(this, &NodeRecordsDialog::_class_edited));
	class_box->add_child(class_tree);

	VBoxContainer *property_box = memnew(VBoxContainer);
	property_box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(property_box);
	property_label = memnew(Label(TTR("Variables")));
	property_box->add_child(property_label);
	property_tree = memnew(Tree);
	property_tree->set_hide_root(true);
	property_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	property_tree->set_custom_minimum_size(Size2(260, 120) * EDSCALE);
	property_tree->connect(SNAME("item_edited"), callable_mp(this, &NodeRecordsDialog::_property_edited));
	property_box->add_child(property_tree);

	HBoxContainer *filter_box = memnew(HBoxContainer);
	main->add_child(filter_box);
	filter_box->add_child(memnew(Label(TTR("Filter"))));
	filter_edit = memnew(LineEdit);
	filter_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	filter_edit->set_clear_button_enabled(true);
	filter_edit->set_placeholder(TTR("e.g. c:Control, p:visible (empty: all script variables)"));
	filter_edit->set_tooltip_text(_filter_tooltip());
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &NodeRecordsDialog::_filter_changed));
	filter_box->add_child(filter_edit);
	copy_button = memnew(Button);
	copy_button->set_text(TTR("Copy"));
	copy_button->set_tooltip_text(TTR("Copy the filter text to the clipboard, to use it in a script."));
	copy_button->connect(SceneStringName(pressed), callable_mp(this, &NodeRecordsDialog::_copy_filter));
	filter_box->add_child(copy_button);
	filter_timer = memnew(Timer);
	filter_timer->set_one_shot(true);
	filter_timer->set_wait_time(0.3);
	filter_timer->connect(SNAME("timeout"), callable_mp(this, &NodeRecordsDialog::_update_preview));
	add_child(filter_timer);

	preview_label = memnew(Label);
	main->add_child(preview_label);
	preview = memnew(EditorDataTableGrid);
	preview->set_editable(false);
	preview->set_row_limit(PREVIEW_ROWS);
	preview->set_custom_minimum_size(Size2(0, 140) * EDSCALE);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main->add_child(preview);

	apply_dialog = memnew(EditorFileDialog);
	apply_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	apply_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	apply_dialog->set_title(TTR("Apply Node Records"));
	apply_dialog->connect(SNAME("file_selected"), callable_mp(this, &NodeRecordsDialog::_apply_file_selected));
	add_child(apply_dialog);
}
