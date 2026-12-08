/**************************************************************************/
/*  test_node_table_dialog.cpp                                            */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_node_table_dialog)

#ifdef TOOLS_ENABLED

#include "core/io/property_filter.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "editor/docks/node_table_dialog.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "scene/resources/canvas_item_material.h"

namespace TestNodeTableDialog {

static Node *make_tree() {
	Node *root = memnew(Node);
	root->set_name("Root");
	Node2D *a = memnew(Node2D);
	a->set_name("A");
	root->add_child(a);
	Node2D *b = memnew(Node2D);
	b->set_name("B");
	root->add_child(b);
	Control *c = memnew(Control);
	c->set_name("C");
	b->add_child(c);
	return root;
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] The class is registered and its signals are connected") {
	CHECK(ClassDB::class_exists("NodeTableDialog"));
	NodeTableDialog *dialog = memnew(NodeTableDialog);
	// The connections of the constructor fail with an error when the class is not registered.
	CHECK(dialog->has_connections("confirmed"));
	CHECK(dialog->has_connections("canceled"));
	CHECK(dialog->has_connections("visibility_changed"));
	memdelete(dialog);
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] The nodes follow the mode and the root flag") {
	Node *root = make_tree();
	LocalVector<Node *> nodes;
	NodeTableDialog::collect_nodes(root, false, false, nodes);
	CHECK(nodes.size() == 2);
	nodes.clear();
	NodeTableDialog::collect_nodes(root, true, false, nodes);
	CHECK(nodes.size() == 3);
	nodes.clear();
	NodeTableDialog::collect_nodes(root, true, true, nodes);
	REQUIRE(nodes.size() == 4);
	CHECK(nodes[0] == root);
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] The class tree has parents first and the counts of derived classes") {
	Node *root = make_tree();
	LocalVector<Node *> nodes;
	NodeTableDialog::collect_nodes(root, true, false, nodes);
	LocalVector<NodeTableDialog::ClassEntry> classes;
	NodeTableDialog::collect_classes(nodes, classes);
	REQUIRE(classes.size() == 4);
	CHECK(classes[0].name == StringName("Node"));
	CHECK(classes[0].parent == StringName());
	CHECK(classes[0].count == 3);
	CHECK(classes[1].name == StringName("CanvasItem"));
	CHECK(classes[1].parent == StringName("Node"));
	CHECK(classes[1].count == 3);
	CHECK(classes[2].name == StringName("Control"));
	CHECK(classes[2].parent == StringName("CanvasItem"));
	CHECK(classes[2].count == 1);
	CHECK(classes[3].name == StringName("Node2D"));
	CHECK(classes[3].count == 2);
	memdelete(root);
}

TEST_CASE("[Editor][NodeTableDialog] The filter text and the entries round-trip") {
	const PackedStringArray filter = NodeTableDialog::parse_filter(" p:visible ,, c:Control,t:Color ");
	REQUIRE(filter.size() == 3);
	CHECK(filter[0] == "p:visible");
	CHECK(NodeTableDialog::join_filter(filter) == "p:visible, c:Control, t:Color");
	CHECK(NodeTableDialog::parse_filter(String()).is_empty());

	PackedStringArray added = NodeTableDialog::set_filter_entry(filter, "c:Node2D", true);
	CHECK(added.size() == 4);
	CHECK(added[3] == "c:Node2D");
	CHECK(NodeTableDialog::set_filter_entry(added, "c:Node2D", true).size() == 4);
	// No prefix is `p:`: the same entry.
	PackedStringArray removed = NodeTableDialog::set_filter_entry(filter, "p:visible", false);
	CHECK(removed.size() == 2);
	PackedStringArray plain = NodeTableDialog::set_filter_entry(PackedStringArray{ "visible" }, "p:visible", false);
	CHECK(plain.is_empty());
}

TEST_CASE("[Editor][NodeTableDialog] The filter entries are split and validated by PropertyFilter") {
	String prefix, value;
	PropertyFilter::split_entry(" c: Control ", prefix, value);
	CHECK(prefix == "c");
	CHECK(value == "Control");
	PropertyFilter::split_entry("visible", prefix, value);
	CHECK(prefix == "p");
	CHECK(value == "visible");
	PropertyFilter::split_entry("x:y", prefix, value);
	CHECK(prefix == "p");
	CHECK(value == "x:y");

	HashSet<String> stored;
	stored.insert("material");
	CHECK(PropertyFilter::is_entry_valid("p:material.albedo_color", stored));
	CHECK_FALSE(PropertyFilter::is_entry_valid("p:missing", stored));
	CHECK(PropertyFilter::is_entry_valid("c:Control", stored));
	CHECK_FALSE(PropertyFilter::is_entry_valid("c:NoSuchClass", stored));
	CHECK(PropertyFilter::is_entry_valid("t:Color", stored));
	CHECK_FALSE(PropertyFilter::is_entry_valid("t:Nope", stored));
	CHECK_FALSE(PropertyFilter::is_entry_valid("p:", stored));
}

// Root with A (Node2D with a CanvasItemMaterial) and B (Node2D).
static Node *make_apply_tree(Ref<CanvasItemMaterial> &r_material) {
	Node *root = memnew(Node);
	root->set_name("Root");
	Node2D *a = memnew(Node2D);
	a->set_name("A");
	a->set_position(Vector2(1, 2));
	r_material.instantiate();
	r_material->set_particles_animation(false);
	a->set_material(r_material);
	root->add_child(a);
	Node2D *b = memnew(Node2D);
	b->set_name("B");
	root->add_child(b);
	return root;
}

static Ref<DataTable> make_apply_table() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("node_path", Variant::STRING);
	table->add_column("position", Variant::VECTOR2);
	table->add_column("visible", Variant::BOOL);
	table->add_column("material.particles_animation", Variant::BOOL);
	TypedArray<Dictionary> rows;
	Dictionary a;
	a["node_path"] = "A";
	a["position"] = Vector2(5, 6);
	a["material.particles_animation"] = true;
	rows.push_back(a);
	Dictionary missing;
	missing["node_path"] = "Missing";
	missing["position"] = Vector2(9, 9);
	rows.push_back(missing);
	Dictionary b;
	b["node_path"] = "B";
	b["visible"] = false;
	rows.push_back(b);
	table->add_rows(rows);
	table->set_key_column("node_path");
	return table;
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] Apply is one undo action that restores nested resource values too") {
	Ref<CanvasItemMaterial> material;
	Node *root = make_apply_tree(material);
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	Node2D *b = Object::cast_to<Node2D>(root->get_node(NodePath("B")));

	LocalVector<NodeTableDialog::ApplyChange> changes;
	ERR_PRINT_OFF;
	CHECK(NodeTableDialog::compute_apply(root, make_apply_table(), changes) == OK);
	ERR_PRINT_ON;
	// The missing node is skipped; position and nested material of A and visible of B change.
	CHECK(changes.size() == 3);
	// The nodes are not changed by the computation.
	CHECK(a->get_position() == Vector2(1, 2));
	CHECK_FALSE(material->get_particles_animation());
	CHECK(b->is_visible());

	UndoRedo undo_redo;
	undo_redo.create_action("Apply Node Table");
	NodeTableDialog::add_apply_changes(changes, &undo_redo);
	undo_redo.commit_action();
	CHECK(undo_redo.get_history_count() == 1);
	CHECK(a->get_position() == Vector2(5, 6));
	CHECK(material->get_particles_animation());
	CHECK_FALSE(b->is_visible());

	CHECK(undo_redo.undo());
	CHECK(a->get_position() == Vector2(1, 2));
	CHECK_FALSE(material->get_particles_animation());
	CHECK(b->is_visible());
	CHECK(undo_redo.redo());
	CHECK(material->get_particles_animation());
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] Apply of a table without changes or with a missing node changes nothing") {
	Ref<CanvasItemMaterial> material;
	Node *root = make_apply_tree(material);
	Ref<DataTable> same;
	same.instantiate();
	same->add_column("node_path", Variant::STRING);
	same->add_column("position", Variant::VECTOR2);
	TypedArray<Dictionary> rows;
	Dictionary row;
	row["node_path"] = "A";
	row["position"] = Vector2(1, 2);
	rows.push_back(row);
	Dictionary missing;
	missing["node_path"] = "Nowhere";
	missing["position"] = Vector2(3, 3);
	rows.push_back(missing);
	same->add_rows(rows);
	same->set_key_column("node_path");
	LocalVector<NodeTableDialog::ApplyChange> changes;
	ERR_PRINT_OFF;
	CHECK(NodeTableDialog::compute_apply(root, same, changes) == OK);
	ERR_PRINT_ON;
	CHECK(changes.is_empty());
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeTableDialog] Apply reports a bad file and a table without node_path") {
	Ref<CanvasItemMaterial> material;
	Node *root = make_apply_tree(material);
	LocalVector<NodeTableDialog::ApplyChange> changes;
	ERR_PRINT_OFF;
	CHECK(NodeTableDialog::compute_apply_file(root, OS::get_singleton()->get_cache_path().path_join("node_table_dialog_missing.csv"), changes) == ERR_FILE_CANT_READ);
	ERR_PRINT_ON;
	CHECK(changes.is_empty());

	Ref<DataTable> no_path;
	no_path.instantiate();
	no_path->add_column("position", Variant::VECTOR2);
	CHECK(NodeTableDialog::compute_apply(root, no_path, changes) == ERR_INVALID_DATA);

	// A file gives the same changes as the table.
	const String path = OS::get_singleton()->get_cache_path().path_join("node_table_dialog_apply.csv");
	CHECK(make_apply_table()->save(path) == OK);
	ERR_PRINT_OFF;
	CHECK(NodeTableDialog::compute_apply_file(root, path, changes) == OK);
	ERR_PRINT_ON;
	CHECK(changes.size() == 3);
	memdelete(root);
}

} // namespace TestNodeTableDialog

#endif // TOOLS_ENABLED
