/**************************************************************************/
/*  test_node_records_dialog.cpp                                          */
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

TEST_FORCE_LINK(test_node_records_dialog)

#ifdef TOOLS_ENABLED

#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "editor/docks/node_records_dialog.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"

namespace TestNodeRecordsDialog {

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

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] The class is registered and its signals are connected") {
	CHECK(ClassDB::class_exists("NodeRecordsDialog"));
	NodeRecordsDialog *dialog = memnew(NodeRecordsDialog);
	// The connections of the constructor fail with an error when the class is not registered.
	CHECK(dialog->has_connections("confirmed"));
	CHECK(dialog->has_connections("canceled"));
	CHECK(dialog->has_connections("visibility_changed"));
	memdelete(dialog);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] The nodes follow the scope") {
	Node *root = make_tree();
	LocalVector<Node *> nodes;
	NodeRecordsDialog::collect_nodes(root, NodeRecords::SCOPE_CHILDREN, nodes);
	CHECK(nodes.size() == 2);
	nodes.clear();
	NodeRecordsDialog::collect_nodes(root, NodeRecords::SCOPE_DESCENDANTS, nodes);
	CHECK(nodes.size() == 3);
	nodes.clear();
	NodeRecordsDialog::collect_nodes(root, NodeRecords::SCOPE_SELF_AND_DESCENDANTS, nodes);
	REQUIRE(nodes.size() == 4);
	CHECK(nodes[0] == root);
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] The class tree has parents first and the counts of derived classes") {
	Node *root = make_tree();
	LocalVector<Node *> nodes;
	NodeRecordsDialog::collect_nodes(root, NodeRecords::SCOPE_DESCENDANTS, nodes);
	LocalVector<NodeRecordsDialog::ClassEntry> classes;
	NodeRecordsDialog::collect_classes(nodes, classes);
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

TEST_CASE("[Editor][NodeRecordsDialog] The filter text and the entries round-trip") {
	const PackedStringArray filter = NodeRecordsDialog::parse_filter(" p:visible ,, c:Control,position ");
	REQUIRE(filter.size() == 3);
	CHECK(filter[0] == "p:visible");
	CHECK(NodeRecordsDialog::join_filter(filter) == "p:visible, c:Control, position");
	CHECK(NodeRecordsDialog::parse_filter(String()).is_empty());

	PackedStringArray added = NodeRecordsDialog::set_filter_entry(filter, "c:Node2D", true);
	CHECK(added.size() == 4);
	CHECK(added[3] == "c:Node2D");
	CHECK(NodeRecordsDialog::set_filter_entry(added, "c:Node2D", true).size() == 4);
	// No prefix is `p:`: the same entry.
	PackedStringArray removed = NodeRecordsDialog::set_filter_entry(filter, "p:position", false);
	CHECK(removed.size() == 2);
	PackedStringArray plain = NodeRecordsDialog::set_filter_entry(PackedStringArray{ "visible" }, "p:visible", false);
	CHECK(plain.is_empty());
}

TEST_CASE("[Editor][NodeRecordsDialog] The filter becomes a PropertySelection") {
	CHECK(NodeRecordsDialog::make_selection(PackedStringArray()).is_null());
	const Ref<PropertySelection> selection = NodeRecordsDialog::make_selection(NodeRecordsDialog::parse_filter("p:visible, c:Control, position, p:material.albedo_color"));
	REQUIRE(selection.is_valid());
	CHECK(selection->get_classes() == PackedStringArray{ "Control" });
	CHECK(selection->get_properties() == PackedStringArray{ "visible", "position", "material.albedo_color" });
}

// Root with A (Node2D at 1,2) and B (Node2D).
static Node *make_apply_tree() {
	Node *root = memnew(Node);
	root->set_name("Root");
	Node2D *a = memnew(Node2D);
	a->set_name("A");
	a->set_position(Vector2(1, 2));
	root->add_child(a);
	Node2D *b = memnew(Node2D);
	b->set_name("B");
	root->add_child(b);
	return root;
}

static Ref<DataTable> make_apply_table() {
	TypedArray<Dictionary> rows;
	Dictionary a;
	a["node_path"] = "A";
	// Text cells as a CSV file gives them: a Vector2 is the columns position.x and position.y.
	a["position.x"] = "5";
	a["position.y"] = "6";
	rows.push_back(a);
	Dictionary missing;
	missing["node_path"] = "Missing";
	missing["position.x"] = "9";
	missing["position.y"] = "9";
	rows.push_back(missing);
	Dictionary b;
	b["node_path"] = "B";
	b["visible"] = false;
	rows.push_back(b);
	return DataTable::create_from_records(rows);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] Apply is one undo action") {
	Node *root = make_apply_tree();
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	Node2D *b = Object::cast_to<Node2D>(root->get_node(NodePath("B")));

	Vector<NodeRecords::Change> changes;
	ERR_PRINT_OFF;
	CHECK(NodeRecordsDialog::plan_apply_table(root, make_apply_table(), changes) == OK);
	ERR_PRINT_ON;
	// The missing node is skipped; position of A and visible of B change.
	CHECK(changes.size() == 2);
	// The nodes are not changed by the plan.
	CHECK(a->get_position() == Vector2(1, 2));
	CHECK(b->is_visible());

	UndoRedo undo_redo;
	undo_redo.create_action("Apply Node Records");
	NodeRecordsDialog::add_apply_changes(changes, &undo_redo);
	undo_redo.commit_action();
	CHECK(undo_redo.get_history_count() == 1);
	CHECK(a->get_position() == Vector2(5, 6));
	CHECK_FALSE(b->is_visible());

	CHECK(undo_redo.undo());
	CHECK(a->get_position() == Vector2(1, 2));
	CHECK(b->is_visible());
	CHECK(undo_redo.redo());
	CHECK(a->get_position() == Vector2(5, 6));
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] Apply of a table without changes changes nothing") {
	Node *root = make_apply_tree();
	TypedArray<Dictionary> rows;
	Dictionary row;
	row["node_path"] = "A";
	row["position.x"] = "1";
	row["position.y"] = "2";
	rows.push_back(row);
	Vector<NodeRecords::Change> changes;
	CHECK(NodeRecordsDialog::plan_apply_table(root, DataTable::create_from_records(rows), changes) == OK);
	CHECK(changes.is_empty());
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] Apply reports a file that does not load") {
	Node *root = make_apply_tree();
	Vector<NodeRecords::Change> changes;
	ERR_PRINT_OFF;
	CHECK(NodeRecordsDialog::plan_apply_file(root, OS::get_singleton()->get_cache_path().path_join("node_records_dialog_missing.csv"), changes) == ERR_FILE_CANT_READ);
	ERR_PRINT_ON;
	CHECK(changes.is_empty());
	memdelete(root);
}

TEST_CASE("[SceneTree][Editor][NodeRecordsDialog] Apply takes a typed cell of a binary or SQLite table") {
	Node *root = make_apply_tree();
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	TypedArray<Dictionary> rows;
	Dictionary row_a;
	row_a["node_path"] = "A";
	row_a["position"] = Vector2(5, 6);
	rows.push_back(row_a);
	Dictionary row_b;
	row_b["node_path"] = "B";
	row_b["visible"] = false;
	rows.push_back(row_b);
	Vector<NodeRecords::Change> changes;
	CHECK(NodeRecordsDialog::plan_apply_table(root, DataTable::create_from_records(rows), changes) == OK);
	CHECK(changes.size() == 2);
	UndoRedo undo_redo;
	undo_redo.create_action("Apply Node Records");
	NodeRecordsDialog::add_apply_changes(changes, &undo_redo);
	undo_redo.commit_action();
	CHECK(a->get_position() == Vector2(5, 6));
	memdelete(root);
}

} // namespace TestNodeRecordsDialog

#endif // TOOLS_ENABLED
