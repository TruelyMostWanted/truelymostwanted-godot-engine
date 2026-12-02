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

#include "editor/docks/node_table_dialog.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"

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

} // namespace TestNodeTableDialog

#endif // TOOLS_ENABLED
