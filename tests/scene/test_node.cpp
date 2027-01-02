/**************************************************************************/
/*  test_node.cpp                                                         */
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

TEST_FORCE_LINK(test_node)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "core/input/input_event.h"
#include "editor/inspector/editor_properties.h"
#include "scene/gui/base_button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#endif // TOOLS_ENABLED

namespace TestNode {

class TestNode : public Node {
	GDCLASS(TestNode, Node);

protected:
	void _notification(int p_what) {
		switch (p_what) {
			case NOTIFICATION_INTERNAL_PROCESS: {
				internal_process_counter++;
				push_self();
			} break;
			case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
				internal_physics_process_counter++;
				push_self();
			} break;
			case NOTIFICATION_PROCESS: {
				process_counter++;
				push_self();
			} break;
			case NOTIFICATION_PHYSICS_PROCESS: {
				physics_process_counter++;
				push_self();
			} break;
		}
	}

	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_exported_node", "node"), &TestNode::set_exported_node);
		ClassDB::bind_method(D_METHOD("get_exported_node"), &TestNode::get_exported_node);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "exported_node", PROPERTY_HINT_NODE_TYPE, "Node"), "set_exported_node", "get_exported_node");

		ClassDB::bind_method(D_METHOD("set_exported_nodes", "node"), &TestNode::set_exported_nodes);
		ClassDB::bind_method(D_METHOD("get_exported_nodes"), &TestNode::get_exported_nodes);
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "exported_nodes", PROPERTY_HINT_TYPE_STRING, "24/34:Node"), "set_exported_nodes", "get_exported_nodes");
	}

private:
	void push_self() {
		if (callback_list) {
			callback_list->push_back(this);
		}
	}

public:
	int internal_process_counter = 0;
	int internal_physics_process_counter = 0;
	int process_counter = 0;
	int physics_process_counter = 0;

	Node *exported_node = nullptr;
	Array exported_nodes;

	List<Node *> *callback_list = nullptr;

	void set_exported_node(Node *p_node) { exported_node = p_node; }
	Node *get_exported_node() const { return exported_node; }

	void set_exported_nodes(const Array &p_nodes) { exported_nodes = p_nodes; }
	Array get_exported_nodes() const { return exported_nodes; }

	TestNode() {
		Node *internal = memnew(Node);
		add_child(internal, false, INTERNAL_MODE_FRONT);
		internal = memnew(Node);
		add_child(internal, false, INTERNAL_MODE_BACK);
	}
};

TEST_CASE("[SceneTree][Node] Testing node operations with a very simple scene tree") {
	Node *node = memnew(Node);

	// Check initial scene tree setup.
	CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 0);
	CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 1);

	// Check initial node setup.
	CHECK(node->get_name() == StringName());
	CHECK_FALSE(node->is_inside_tree());
	CHECK_EQ(node->get_parent(), nullptr);
	ERR_PRINT_OFF;
	CHECK(node->get_path().is_empty());
	ERR_PRINT_ON;
	CHECK_EQ(node->get_child_count(), 0);

	SceneTree::get_singleton()->get_root()->add_child(node);

	CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 1);
	CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 2);

	CHECK(node->get_name() != StringName());
	CHECK(node->is_inside_tree());
	CHECK_EQ(SceneTree::get_singleton()->get_root(), node->get_parent());
	CHECK_FALSE(node->get_path().is_empty());
	CHECK_EQ(node->get_child_count(), 0);

	SUBCASE("Node should be accessible as first child") {
		Node *child = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child, node);
	}

	SUBCASE("Node should be accessible via the node path") {
		Node *child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(node->get_path());
		CHECK_EQ(child_by_path, node);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("Node"));
		CHECK_EQ(child_by_path, nullptr);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("/root/Node"));
		CHECK_EQ(child_by_path, nullptr);

		node->set_name("Node");

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(node->get_path());
		CHECK_EQ(child_by_path, node);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("Node"));
		CHECK_EQ(child_by_path, node);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("/root/Node"));
		CHECK_EQ(child_by_path, node);
	}

	SUBCASE("Node should be accessible via group") {
		Vector<Node *> nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK(nodes.is_empty());

		node->add_to_group("nodes");

		nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK_EQ(nodes.size(), 1);
		Node *E = nodes.get(0);
		CHECK_EQ(E, node);
	}

	SUBCASE("Node should be possible to find") {
		Node *child = SceneTree::get_singleton()->get_root()->find_child("Node", true, false);
		CHECK_EQ(child, nullptr);

		node->set_name("Node");

		child = SceneTree::get_singleton()->get_root()->find_child("Node", true, false);
		CHECK_EQ(child, node);
	}

	SUBCASE("Node should be possible to remove") {
		SceneTree::get_singleton()->get_root()->remove_child(node);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 0);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 1);

		CHECK_FALSE(node->is_inside_tree());
		CHECK_EQ(node->get_parent(), nullptr);
		ERR_PRINT_OFF;
		CHECK(node->get_path().is_empty());
		ERR_PRINT_ON;
	}

	SUBCASE("Node should be possible to move") {
		SceneTree::get_singleton()->get_root()->move_child(node, 0);

		Node *child = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child, node);
		CHECK(node->is_inside_tree());
	}

	SUBCASE("Node should be possible to reparent") {
		node->reparent(SceneTree::get_singleton()->get_root());

		Node *child = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child, node);
		CHECK(node->is_inside_tree());
	}

	SUBCASE("Node should be possible to duplicate") {
		node->set_name("MyName");

		Node *duplicate = node->duplicate();

		CHECK_FALSE(node == duplicate);
		CHECK_FALSE(duplicate->is_inside_tree());
		CHECK_EQ(duplicate->get_name(), node->get_name());

		memdelete(duplicate);
	}

	memdelete(node);
}

TEST_CASE("[SceneTree][Node] Testing node operations with a more complex simple scene tree") {
	Node *node1 = memnew(Node);
	Node *node2 = memnew(Node);
	Node *node1_1 = memnew(Node);
	Node *root = SceneTree::get_singleton()->get_root();

	root->add_child(node1);
	root->add_child(node2);

	node1->add_child(node1_1);

	CHECK(node1_1->is_inside_tree());
	CHECK_EQ(node1_1->get_parent(), node1);
	CHECK_EQ(node1->get_child_count(), 1);

	CHECK_EQ(root->is_ancestor_of(node1), true);
	CHECK_EQ(root->is_ancestor_of(node2), true);
	CHECK_EQ(root->is_ancestor_of(node1_1), true);
	CHECK_EQ(node1->is_ancestor_of(node1), false);
	CHECK_EQ(node1->is_ancestor_of(node1_1), true);
	CHECK_EQ(node2->is_ancestor_of(node1_1), false);
	CHECK_EQ(node2->is_ancestor_of(node1), false);

	CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 2);
	CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 4);

	SUBCASE("Nodes should be accessible via get_child(..)") {
		Node *child1 = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child1, node1);

		Node *child2 = SceneTree::get_singleton()->get_root()->get_child(1);
		CHECK_EQ(child2, node2);

		Node *child1_1 = node1->get_child(0);
		CHECK_EQ(child1_1, node1_1);
	}

	SUBCASE("Removed nodes should also remove their children from the scene tree") {
		// Should also remove node1_1 from the scene tree.
		SceneTree::get_singleton()->get_root()->remove_child(node1);

		CHECK_EQ(node1->get_child_count(), 1);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 1);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 2);

		// First child should now be the second node.
		Node *child1 = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child1, node2);
	}

	SUBCASE("Removed children nodes should not affect their parent in the scene tree") {
		node1->remove_child(node1_1);

		CHECK_EQ(node1_1->get_parent(), nullptr);
		CHECK_EQ(node1->get_child_count(), 0);

		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 3);
	}

	SUBCASE("Nodes should be in the expected order when a node is moved to the back") {
		SceneTree::get_singleton()->get_root()->move_child(node1, 1);

		Node *child1 = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child1, node2);

		Node *child2 = SceneTree::get_singleton()->get_root()->get_child(1);
		CHECK_EQ(child2, node1);
	}

	SUBCASE("Nodes should be in the expected order when a node is moved to the front") {
		SceneTree::get_singleton()->get_root()->move_child(node2, 0);

		Node *child1 = SceneTree::get_singleton()->get_root()->get_child(0);
		CHECK_EQ(child1, node2);

		Node *child2 = SceneTree::get_singleton()->get_root()->get_child(1);
		CHECK_EQ(child2, node1);
	}

	SUBCASE("Nodes should be in the expected order when reparented (remove/add)") {
		CHECK_EQ(node2->get_child_count(), 0);

		node1->remove_child(node1_1);
		CHECK_EQ(node1->get_child_count(), 0);
		CHECK_EQ(node1_1->get_parent(), nullptr);

		node2->add_child(node1_1);
		CHECK_EQ(node2->get_child_count(), 1);
		CHECK_EQ(node1_1->get_parent(), node2);

		Node *child = node2->get_child(0);
		CHECK_EQ(child, node1_1);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 2);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 4);
	}

	SUBCASE("Nodes should be in the expected order when reparented") {
		CHECK_EQ(node2->get_child_count(), 0);

		node1_1->reparent(node2);

		CHECK_EQ(node1->get_child_count(), 0);
		CHECK_EQ(node2->get_child_count(), 1);
		CHECK_EQ(node1_1->get_parent(), node2);

		Node *child = node2->get_child(0);
		CHECK_EQ(child, node1_1);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 2);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 4);
	}

	SUBCASE("Nodes should be possible to find") {
		Node *child = SceneTree::get_singleton()->get_root()->find_child("NestedNode", true, false);
		CHECK_EQ(child, nullptr);

		TypedArray<Node> children = SceneTree::get_singleton()->get_root()->find_children("NestedNode", "", true, false);
		CHECK_EQ(children.size(), 0);

		node1->set_name("Node1");
		node2->set_name("Node2");
		node1_1->set_name("NestedNode");

		child = SceneTree::get_singleton()->get_root()->find_child("NestedNode", true, false);
		CHECK_EQ(child, node1_1);

		children = SceneTree::get_singleton()->get_root()->find_children("NestedNode", "", true, false);
		CHECK_EQ(children.size(), 1);
		CHECK_EQ(Object::cast_to<Node>(children[0]), node1_1);

		// First node that matches with the name is node1.
		child = SceneTree::get_singleton()->get_root()->find_child("Node?", true, false);
		CHECK_EQ(child, node1);

		children = SceneTree::get_singleton()->get_root()->find_children("Node?", "", true, false);
		CHECK_EQ(children.size(), 2);
		CHECK_EQ(Object::cast_to<Node>(children[0]), node1);
		CHECK_EQ(Object::cast_to<Node>(children[1]), node2);

		SceneTree::get_singleton()->get_root()->move_child(node2, 0);

		// It should be node2, as it is now the first one in the tree.
		child = SceneTree::get_singleton()->get_root()->find_child("Node?", true, false);
		CHECK_EQ(child, node2);

		children = SceneTree::get_singleton()->get_root()->find_children("Node?", "", true, false);
		CHECK_EQ(children.size(), 2);
		CHECK_EQ(Object::cast_to<Node>(children[0]), node2);
		CHECK_EQ(Object::cast_to<Node>(children[1]), node1);
	}

	SUBCASE("Nodes should be accessible via their node path") {
		Node *child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(node1->get_path());
		CHECK_EQ(child_by_path, node1);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(node2->get_path());
		CHECK_EQ(child_by_path, node2);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(node1_1->get_path());
		CHECK_EQ(child_by_path, node1_1);

		node1->set_name("Node1");
		node1_1->set_name("NestedNode");

		child_by_path = node1->get_node_or_null(NodePath("NestedNode"));
		CHECK_EQ(child_by_path, node1_1);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("/root/Node1/NestedNode"));
		CHECK_EQ(child_by_path, node1_1);

		child_by_path = SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("Node1/NestedNode"));
		CHECK_EQ(child_by_path, node1_1);
	}

	SUBCASE("Nodes should be accessible via their groups") {
		Vector<Node *> nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK(nodes.is_empty());

		nodes = SceneTree::get_singleton()->get_nodes_in_group("other_nodes");
		CHECK(nodes.is_empty());

		node1->add_to_group("nodes");
		node2->add_to_group("other_nodes");
		node1_1->add_to_group("nodes");
		node1_1->add_to_group("other_nodes");

		nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK_EQ(nodes.size(), 2);

		Node *E = nodes.get(0);
		CHECK_EQ(E, node1);
		E = nodes.get(1);
		CHECK_EQ(E, node1_1);

		// Clear and try again with the other group.
		nodes.clear();

		nodes = SceneTree::get_singleton()->get_nodes_in_group("other_nodes");
		CHECK_EQ(nodes.size(), 2);

		E = nodes.get(0);
		CHECK_EQ(E, node1_1);
		E = nodes.get(1);
		CHECK_EQ(E, node2);

		// Clear and try again with the other group and one node removed.
		nodes.clear();

		node1->remove_from_group("nodes");
		nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK_EQ(nodes.size(), 1);

		E = nodes.get(0);
		CHECK_EQ(E, node1_1);
	}

	SUBCASE("Nodes added as siblings of another node should be right next to it") {
		node1->remove_child(node1_1);

		node1->add_sibling(node1_1);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 3);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 4);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child(0), node1);
		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child(1), node1_1);
		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child(2), node2);
	}

	SUBCASE("Replaced nodes should be be removed and the replacing node added") {
		SceneTree::get_singleton()->get_root()->remove_child(node2);

		node1->replace_by(node2);

		CHECK_EQ(SceneTree::get_singleton()->get_root()->get_child_count(), 1);
		CHECK_EQ(SceneTree::get_singleton()->get_node_count(), 3);

		CHECK_FALSE(node1->is_inside_tree());
		CHECK(node2->is_inside_tree());

		CHECK_EQ(node1->get_parent(), nullptr);
		CHECK_EQ(node2->get_parent(), SceneTree::get_singleton()->get_root());
		CHECK_EQ(node2->get_child_count(), 1);
		CHECK_EQ(node2->get_child(0), node1_1);
	}

	SUBCASE("Replacing nodes should keep the groups of the replaced nodes") {
		SceneTree::get_singleton()->get_root()->remove_child(node2);

		node1->add_to_group("nodes");
		node1->replace_by(node2, true);

		Vector<Node *> nodes = SceneTree::get_singleton()->get_nodes_in_group("nodes");
		CHECK_EQ(nodes.size(), 1);

		Node *E = nodes.get(0);
		CHECK_EQ(E, node2);
	}

	SUBCASE("Duplicating a node should also duplicate the children") {
		node1->set_name("MyName1");
		node1_1->set_name("MyName1_1");
		Node *duplicate1 = node1->duplicate();

		CHECK_EQ(duplicate1->get_child_count(), node1->get_child_count());
		Node *duplicate1_1 = duplicate1->get_child(0);

		CHECK_EQ(duplicate1_1->get_child_count(), node1_1->get_child_count());

		CHECK_EQ(duplicate1->get_name(), node1->get_name());
		CHECK_EQ(duplicate1_1->get_name(), node1_1->get_name());

		CHECK_FALSE(duplicate1->is_inside_tree());
		CHECK_FALSE(duplicate1_1->is_inside_tree());

		memdelete(duplicate1_1);
		memdelete(duplicate1);
	}

	memdelete(node1_1);
	memdelete(node1);
	memdelete(node2);
}

TEST_CASE("[SceneTree][Node] Duplicating node with internal children") {
	GDREGISTER_CLASS(TestNode);

	TestNode *node = memnew(TestNode);
	Node *child = memnew(Node);
	child->set_name("Child");
	node->add_child(child);

	int child_count = node->get_child_count();

	Node *dup = node->duplicate();
	CHECK(dup->get_child_count() == child_count);
	CHECK(dup->has_node(String("Child")));

	memdelete(node);
	memdelete(dup);
}

TEST_CASE("[SceneTree][Node]Exported node checks") {
	TestNode *node = memnew(TestNode);
	SceneTree::get_singleton()->get_root()->add_child(node);

	Node *child = memnew(Node);
	child->set_name("Child");
	node->add_child(child);
	child->set_owner(node);

	Node *child2 = memnew(Node);
	child2->set_name("Child2");
	node->add_child(child2);
	child2->set_owner(node);

	Array children;
	children.append(child);

	node->set("exported_node", child);
	node->set("exported_nodes", children);

	SUBCASE("Property of duplicated node should point to duplicated child") {
		GDREGISTER_CLASS(TestNode);

		TestNode *dup = Object::cast_to<TestNode>(node->duplicate());
		Node *new_exported = Object::cast_to<Node>(dup->get("exported_node"));
		CHECK(new_exported == dup->get_child(0, false));

		memdelete(dup);
	}

#ifdef TOOLS_ENABLED
	SUBCASE("Saving instance with exported nodes should not store the unchanged property") {
		Ref<PackedScene> ps;
		ps.instantiate();
		ps->pack(node);

		String scene_path = TestUtils::get_temp_path("test_scene.tscn");
		ps->set_path(scene_path);

		Node *root = memnew(Node);

		Node *sub_child = ps->instantiate(PackedScene::GEN_EDIT_STATE_MAIN);
		root->add_child(sub_child);
		sub_child->set_owner(root);

		Ref<PackedScene> ps2;
		ps2.instantiate();
		ps2->pack(root);

		scene_path = TestUtils::get_temp_path("new_test_scene.tscn");
		ResourceSaver::save(ps2, scene_path);
		memdelete(root);

		bool is_wrong = false;
		Ref<FileAccess> fa = FileAccess::open(scene_path, FileAccess::READ);
		while (!fa->eof_reached()) {
			const String line = fa->get_line();
			if (line.begins_with("exported_node")) {
				// The property was saved, while it shouldn't.
				is_wrong = true;
				break;
			}
		}
		CHECK_FALSE(is_wrong);
	}

	SUBCASE("Saving instance with exported nodes should store property if changed") {
		Ref<PackedScene> ps;
		ps.instantiate();
		ps->pack(node);

		String scene_path = TestUtils::get_temp_path("test_scene.tscn");
		ps->set_path(scene_path);

		Node *root = memnew(Node);

		Node *sub_child = ps->instantiate(PackedScene::GEN_EDIT_STATE_MAIN);
		root->add_child(sub_child);
		sub_child->set_owner(root);

		sub_child->set("exported_node", sub_child->get_child(1, false));

		children = Array();
		children.append(sub_child->get_child(1, false));
		sub_child->set("exported_nodes", children);

		Ref<PackedScene> ps2;
		ps2.instantiate();
		ps2->pack(root);

		scene_path = TestUtils::get_temp_path("new_test_scene2.tscn");
		ResourceSaver::save(ps2, scene_path);
		memdelete(root);

		int stored_properties = 0;
		Ref<FileAccess> fa = FileAccess::open(scene_path, FileAccess::READ);
		while (!fa->eof_reached()) {
			const String line = fa->get_line();
			if (line.begins_with("exported_node")) {
				stored_properties++;
			}
		}
		CHECK_EQ(stored_properties, 2);
	}
#endif // TOOLS_ENABLED

	memdelete(node);
}

TEST_CASE("[Node] Processing checks") {
	Node *node = memnew(Node);

	SUBCASE("Processing") {
		CHECK_FALSE(node->is_processing());

		node->set_process(true);

		CHECK(node->is_processing());

		node->set_process(false);

		CHECK_FALSE(node->is_processing());
	}

	SUBCASE("Physics processing") {
		CHECK_FALSE(node->is_physics_processing());

		node->set_physics_process(true);

		CHECK(node->is_physics_processing());

		node->set_physics_process(false);

		CHECK_FALSE(node->is_physics_processing());
	}

	SUBCASE("Unhandled input processing") {
		CHECK_FALSE(node->is_processing_unhandled_input());

		node->set_process_unhandled_input(true);

		CHECK(node->is_processing_unhandled_input());

		node->set_process_unhandled_input(false);

		CHECK_FALSE(node->is_processing_unhandled_input());
	}

	SUBCASE("Input processing") {
		CHECK_FALSE(node->is_processing_input());

		node->set_process_input(true);

		CHECK(node->is_processing_input());

		node->set_process_input(false);

		CHECK_FALSE(node->is_processing_input());
	}

	SUBCASE("Unhandled key input processing") {
		CHECK_FALSE(node->is_processing_unhandled_key_input());

		node->set_process_unhandled_key_input(true);

		CHECK(node->is_processing_unhandled_key_input());

		node->set_process_unhandled_key_input(false);

		CHECK_FALSE(node->is_processing_unhandled_key_input());
	}

	SUBCASE("Shortcut input processing") {
		CHECK_FALSE(node->is_processing_shortcut_input());

		node->set_process_shortcut_input(true);

		CHECK(node->is_processing_shortcut_input());

		node->set_process_shortcut_input(false);

		CHECK_FALSE(node->is_processing_shortcut_input());
	}

	SUBCASE("Internal processing") {
		CHECK_FALSE(node->is_processing_internal());

		node->set_process_internal(true);

		CHECK(node->is_processing_internal());

		node->set_process_internal(false);

		CHECK_FALSE(node->is_processing_internal());
	}

	SUBCASE("Process priority") {
		CHECK_EQ(0, node->get_process_priority());

		node->set_process_priority(1);

		CHECK_EQ(1, node->get_process_priority());
	}

	SUBCASE("Physics process priority") {
		CHECK_EQ(0, node->get_physics_process_priority());

		node->set_physics_process_priority(1);

		CHECK_EQ(1, node->get_physics_process_priority());
	}

	memdelete(node);
}

TEST_CASE("[SceneTree][Node] Test the processing") {
	TestNode *node = memnew(TestNode);
	SceneTree::get_singleton()->get_root()->add_child(node);

	SUBCASE("No process") {
		CHECK_EQ(0, node->process_counter);
		CHECK_EQ(0, node->physics_process_counter);
	}

	SUBCASE("Process") {
		node->set_process(true);
		SceneTree::get_singleton()->process(0);

		CHECK_EQ(1, node->process_counter);
		CHECK_EQ(0, node->physics_process_counter);
		CHECK_EQ(0, node->internal_process_counter);
		CHECK_EQ(0, node->internal_physics_process_counter);
	}

	SUBCASE("Physics process") {
		node->set_physics_process(true);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(0, node->process_counter);
		CHECK_EQ(1, node->physics_process_counter);
		CHECK_EQ(0, node->internal_process_counter);
		CHECK_EQ(0, node->internal_physics_process_counter);
	}

	SUBCASE("Normal and physics process") {
		node->set_process(true);
		node->set_physics_process(true);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(1, node->process_counter);
		CHECK_EQ(1, node->physics_process_counter);
		CHECK_EQ(0, node->internal_process_counter);
		CHECK_EQ(0, node->internal_physics_process_counter);
	}

	SUBCASE("Internal, normal and physics process") {
		node->set_process_internal(true);
		node->set_physics_process_internal(true);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(0, node->process_counter);
		CHECK_EQ(0, node->physics_process_counter);
		CHECK_EQ(1, node->internal_process_counter);
		CHECK_EQ(1, node->internal_physics_process_counter);
	}

	SUBCASE("All processing") {
		node->set_process(true);
		node->set_physics_process(true);
		node->set_process_internal(true);
		node->set_physics_process_internal(true);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(1, node->process_counter);
		CHECK_EQ(1, node->physics_process_counter);
		CHECK_EQ(1, node->internal_process_counter);
		CHECK_EQ(1, node->internal_physics_process_counter);
	}

	SUBCASE("All processing twice") {
		node->set_process(true);
		node->set_physics_process(true);
		node->set_process_internal(true);
		node->set_physics_process_internal(true);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(2, node->process_counter);
		CHECK_EQ(2, node->physics_process_counter);
		CHECK_EQ(2, node->internal_process_counter);
		CHECK_EQ(2, node->internal_physics_process_counter);
	}

	SUBCASE("Enable and disable processing") {
		node->set_process(true);
		node->set_physics_process(true);
		node->set_process_internal(true);
		node->set_physics_process_internal(true);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		node->set_process(false);
		node->set_physics_process(false);
		node->set_process_internal(false);
		node->set_physics_process_internal(false);
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(1, node->process_counter);
		CHECK_EQ(1, node->physics_process_counter);
		CHECK_EQ(1, node->internal_process_counter);
		CHECK_EQ(1, node->internal_physics_process_counter);
	}

	memdelete(node);
}

TEST_CASE("[SceneTree][Node] Test the process priority") {
	List<Node *> process_order;

	TestNode *node = memnew(TestNode);
	node->callback_list = &process_order;
	SceneTree::get_singleton()->get_root()->add_child(node);

	TestNode *node2 = memnew(TestNode);
	node2->callback_list = &process_order;
	SceneTree::get_singleton()->get_root()->add_child(node2);

	TestNode *node3 = memnew(TestNode);
	node3->callback_list = &process_order;
	SceneTree::get_singleton()->get_root()->add_child(node3);

	TestNode *node4 = memnew(TestNode);
	node4->callback_list = &process_order;
	SceneTree::get_singleton()->get_root()->add_child(node4);

	SUBCASE("Process priority") {
		node->set_process(true);
		node->set_process_priority(20);
		node2->set_process(true);
		node2->set_process_priority(10);
		node3->set_process(true);
		node3->set_process_priority(40);
		node4->set_process(true);
		node4->set_process_priority(30);

		SceneTree::get_singleton()->process(0);

		CHECK_EQ(4, process_order.size());
		List<Node *>::Element *E = process_order.front();
		CHECK_EQ(E->get(), node2);
		E = E->next();
		CHECK_EQ(E->get(), node);
		E = E->next();
		CHECK_EQ(E->get(), node4);
		E = E->next();
		CHECK_EQ(E->get(), node3);
	}

	SUBCASE("Physics process priority") {
		node->set_physics_process(true);
		node->set_physics_process_priority(20);
		node2->set_physics_process(true);
		node2->set_physics_process_priority(10);
		node3->set_physics_process(true);
		node3->set_physics_process_priority(40);
		node4->set_physics_process(true);
		node4->set_physics_process_priority(30);

		SceneTree::get_singleton()->physics_process(0);

		CHECK_EQ(4, process_order.size());
		List<Node *>::Element *E = process_order.front();
		CHECK_EQ(E->get(), node2);
		E = E->next();
		CHECK_EQ(E->get(), node);
		E = E->next();
		CHECK_EQ(E->get(), node4);
		E = E->next();
		CHECK_EQ(E->get(), node3);
	}

	memdelete(node);
	memdelete(node2);
	memdelete(node3);
	memdelete(node4);
}

// Sets the names of node tags for one test and collects the texts of errors and warnings.
struct NodeTagsScope {
	ErrorHandlerList handler;
	PackedStringArray messages;

	static String setting(int p_layer) {
		return vformat("layer_names/node_tags/layer_%d", p_layer);
	}

	static void on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<NodeTagsScope *>(p_self)->messages.push_back(String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error));
	}

	void set_name(int p_layer, const String &p_name) {
		ProjectSettings::get_singleton()->set_setting(setting(p_layer), p_name);
		Node::update_node_tag_names();
	}

	NodeTagsScope() {
		handler.errfunc = on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		set_name(1, "enemy");
		set_name(2, "flying");
		set_name(3, "burning");
		set_name(4, "boss");
	}

	~NodeTagsScope() {
		remove_error_handler(&handler);
		for (int i = 1; i <= Node::MAX_NODE_TAGS; i++) {
			ProjectSettings::get_singleton()->set_setting(setting(i), "");
		}
		Node::update_node_tag_names();
	}
};

static const char *UNKNOWN_NODE_TAG = "Node tag \"%s\" does not exist. Add it in Project Settings > Layer Names > Node Tags.";
static constexpr uint64_t NODE_TAG_64 = uint64_t(1) << 63;

static Node *add_tagged_child(Node *p_parent, const String &p_name, uint64_t p_tags) {
	Node *node = memnew(Node);
	node->set_name(p_name);
	node->set_node_tags(p_tags);
	p_parent->add_child(node);
	return node;
}

static String join_node_names(const TypedArray<Node> &p_nodes) {
	PackedStringArray names;
	for (int i = 0; i < p_nodes.size(); i++) {
		names.push_back(Object::cast_to<Node>(p_nodes[i])->get_name());
	}
	return String(",").join(names);
}

// Adds the nodes of the group and of both lists of tag 1, as a receiver of `tree_changed` sees them.
static void record_node_lists(Array p_lists) {
	SceneTree *tree = SceneTree::get_singleton();
	p_lists.push_back(join_node_names(tree->call("get_nodes_in_group", "enemies")));
	p_lists.push_back(join_node_names(tree->get_nodes_with_any_tag(1)));
	p_lists.push_back(join_node_names(tree->get_nodes_with_all_tags(1)));
}

static void set_node_tags_in_turn(Node *p_node, const PackedInt64Array &p_tags) {
	for (int64_t tags : p_tags) {
		p_node->set_node_tags(tags);
	}
}

TEST_CASE("[Node][NodeTags] Checks by number and by name") {
	NodeTagsScope scope;
	Node *node = memnew(Node);
	CHECK(node->get_node_tags() == 0);

	SUBCASE("REQ-1: 64 tags at once, on every type") {
		Node *timer = memnew(Timer);
		for (Node *n : { node, timer }) {
			n->set_node_tags(UINT64_MAX);
			CHECK(n->get_node_tags() == UINT64_MAX);
			CHECK(n->has_all_node_tags(UINT64_MAX));
			CHECK(n->has_any_node_tag(NODE_TAG_64));
		}
		memdelete(timer);
	}

	SUBCASE("REQ-4: One tag by its name") {
		node->set_node_tag("enemy", true);
		node->set_node_tag("flying", true);
		CHECK(node->get_node_tags() == 3);
		CHECK(node->has_node_tag("flying"));
		CHECK_FALSE(node->has_node_tag("boss"));
		node->set_node_tag("flying", true);
		node->set_node_tag("boss", false);
		CHECK(node->get_node_tags() == 3);
		node->set_node_tag("enemy", false);
		CHECK(node->get_node_tags() == 2);
		CHECK(scope.messages.is_empty());
	}

	SUBCASE("REQ-5, REQ-15: Any, all, and no tag at all") {
		node->set_node_tags(3);
		CHECK(node->has_any_node_tag(6));
		CHECK_FALSE(node->has_all_node_tags(6));
		CHECK(node->has_all_node_tags(3));
		CHECK_FALSE(node->has_any_node_tag(4));
		CHECK_FALSE(node->has_any_node_tag(0));
		CHECK_FALSE(node->has_all_node_tags(0));
		CHECK(scope.messages.is_empty());
	}

	SUBCASE("REQ-14: A wrong name gives an error and changes nothing") {
		node->set_node_tags(2);
		ERR_PRINT_OFF;
		CHECK_FALSE(node->has_node_tag("bos"));
		node->set_node_tag("fire", true);
		CHECK_FALSE(node->has_node_tag("Boss"));
		CHECK_FALSE(node->has_node_tag(""));
		node->set_node_tag("", true);
		CHECK(Node::get_node_tag_mask({ "flyng", "burning" }) == 0);
		ERR_PRINT_ON;
		CHECK(node->get_node_tags() == 2);
		PackedStringArray expected;
		for (const char *name : { "bos", "fire", "Boss", "", "", "flyng" }) {
			expected.push_back(vformat(UNKNOWN_NODE_TAG, name));
		}
		CHECK(scope.messages == expected);
	}

	SUBCASE("REQ-16: A renamed tag stays on the node") {
		node->set_node_tags(8);
		scope.set_name(4, "chief");
		CHECK(node->get_node_tags() == 8);
		CHECK(node->has_node_tag("chief"));
		ERR_PRINT_OFF;
		CHECK_FALSE(node->has_node_tag("boss"));
		ERR_PRINT_ON;
	}

	SUBCASE("The property is an int with the hint for node tags") {
		node->set("node_tags", 3);
		CHECK(int64_t(node->get("node_tags")) == 3);
		node->set("node_tags", INT64_MIN);
		CHECK(node->get_node_tags() == NODE_TAG_64);
		CHECK(int64_t(node->get("node_tags")) == INT64_MIN);

		List<PropertyInfo> properties;
		node->get_property_list(&properties);
		String group;
		bool first = false;
		bool found = false;
		for (const PropertyInfo &property : properties) {
			if (property.usage & PROPERTY_USAGE_GROUP) {
				group = property.name;
				first = true;
				continue;
			}
			if (property.name == "node_tags") {
				found = true;
				CHECK(group == "Tags");
				CHECK(first);
				CHECK(property.type == Variant::INT);
				CHECK(property.hint == PROPERTY_HINT_LAYERS_NODE_TAGS);
			}
			first = false;
		}
		CHECK(found);
	}

	memdelete(node);
}

TEST_CASE("[Node][NodeTags] Names and numbers") {
	NodeTagsScope scope;

	SUBCASE("REQ-18: Names to a number and back") {
		CHECK(Node::get_node_tag_mask({ "flying", "burning" }) == 6);
		CHECK(Node::get_node_tag_mask({}) == 0);
		CHECK(Node::get_node_tag_names(5) == PackedStringArray({ "enemy", "burning" }));
		CHECK(Node::get_node_tag_names(0).is_empty());
		scope.set_name(64, "last");
		CHECK(Node::get_node_tag_mask({ "last", "enemy" }) == (NODE_TAG_64 | 1));
		CHECK(Node::get_node_tag_names(NODE_TAG_64 | 1) == PackedStringArray({ "enemy", "last" }));
		CHECK(scope.messages.is_empty());
	}

	SUBCASE("A tag without a name is left out, with a warning") {
		ERR_PRINT_OFF;
		CHECK(Node::get_node_tag_names(NODE_TAG_64 | 256 | 1) == PackedStringArray({ "enemy" }));
		ERR_PRINT_ON;
		CHECK(scope.messages == PackedStringArray({ "Node tag 9 has no name.", "Node tag 64 has no name." }));
	}

	SUBCASE("Of two equal names the lower one counts, with a warning") {
		ERR_PRINT_OFF;
		scope.set_name(7, "boss");
		ERR_PRINT_ON;
		CHECK(scope.messages == PackedStringArray({ "Node tag \"boss\" exists twice. Layer 4 counts." }));
		CHECK(Node::get_node_tag_mask({ "boss" }) == 8);
	}
}

TEST_CASE("[SceneTree][Node][NodeTags] A new name counts at once only in the editor") {
	NodeTagsScope scope;
	MessageQueue::get_singleton()->flush();

	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
#ifdef TOOLS_ENABLED
	const Vector<bool> hints = { false, true };
#else
	const Vector<bool> hints = { false }; // An export template has no editor hint.
#endif // TOOLS_ENABLED
	for (const bool editor : hints) {
		Engine::get_singleton()->set_editor_hint(editor);
		ProjectSettings::get_singleton()->set_setting(NodeTagsScope::setting(5), editor ? "icy" : "wet");
		MessageQueue::get_singleton()->flush();
		Engine::get_singleton()->set_editor_hint(editor_hint);
		ERR_PRINT_OFF;
		CHECK(Node::get_node_tag_mask({ editor ? "icy" : "wet" }) == (editor ? 16 : 0));
		ERR_PRINT_ON;
	}
}

TEST_CASE("[SceneTree][Node][NodeTags] Lists of the scene tree") {
	NodeTagsScope scope;
	SceneTree *tree = SceneTree::get_singleton();
	Node *root = memnew(Node);
	tree->get_root()->add_child(root);
	Node *left = add_tagged_child(root, "Left", 0);
	Node *right = add_tagged_child(root, "Right", 0);
	Node *dragon = add_tagged_child(right, "Dragon", 11);
	Node *bat = add_tagged_child(left, "Bat", 3);
	Node *knight = add_tagged_child(left, "Knight", 1);

	SUBCASE("REQ-6: Any and all, from top to bottom") {
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Bat,Knight,Dragon");
		CHECK(join_node_names(tree->get_nodes_with_any_tag(6)) == "Bat,Dragon");
		CHECK(join_node_names(tree->get_nodes_with_all_tags(3)) == "Bat,Dragon");
		CHECK(join_node_names(tree->get_nodes_with_all_tags(9)) == "Dragon");
		CHECK(tree->get_nodes_with_all_tags(6).is_empty());
		CHECK(tree->get_nodes_with_any_tag(1).get_typed_class_name() == StringName("Node"));
	}

	SUBCASE("REQ-15: No tag finds no node") {
		CHECK(tree->get_nodes_with_any_tag(0).is_empty());
		CHECK(tree->get_nodes_with_all_tags(0).is_empty());
		CHECK(scope.messages.is_empty());
	}

	SUBCASE("Tag 64") {
		knight->set_node_tags(NODE_TAG_64);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(NODE_TAG_64)) == "Knight");
		CHECK(join_node_names(tree->get_nodes_with_all_tags(NODE_TAG_64)) == "Knight");
	}

	SUBCASE("REQ-8: The next list knows a changed tag") {
		CHECK(join_node_names(tree->get_nodes_with_any_tag(6)) == "Bat,Dragon");
		knight->set_node_tag("burning", true);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(6)) == "Bat,Knight,Dragon");
		bat->set_node_tags(0);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(7)) == "Knight,Dragon");
		knight->set_node_tags(0);
		dragon->set_node_tags(0);
		CHECK(tree->get_nodes_with_any_tag(UINT64_MAX).is_empty());
		left->set_node_tags(1);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Left");
	}

	SUBCASE("Nodes leave and enter the list with the tree") {
		root->remove_child(left);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Dragon");
		knight->set_node_tags(0);
		bat->set_node_tags(4);
		CHECK(tree->get_nodes_with_any_tag(4).is_empty());
		root->add_child(left);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(5)) == "Dragon,Bat");
	}

	SUBCASE("The order follows a moved node and a moved parent without tags") {
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Bat,Knight,Dragon");
		left->move_child(knight, 0);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Knight,Bat,Dragon");
		root->move_child(right, 0);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Dragon,Knight,Bat");
		bat->reparent(right);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(1)) == "Dragon,Bat,Knight");
	}

	SUBCASE("Tags change and nodes are freed while walking through the list") {
		int visited = 0;
		const TypedArray<Node> nodes = tree->get_nodes_with_any_tag(1);
		for (int i = 0; i < nodes.size(); i++) {
			Node *node = Object::cast_to<Node>(nodes[i]);
			REQUIRE(node);
			visited++;
			if (node == knight) {
				node->set_node_tags(0);
			} else {
				memdelete(node);
			}
		}
		CHECK(visited == 3);
		CHECK(tree->get_nodes_with_any_tag(UINT64_MAX).is_empty());
		knight->set_node_tags(2);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(2)) == "Knight");
	}

	SUBCASE("A tag set by the last signals of a leaving node leaves nothing behind") {
		const Callable tag_it = callable_mp(knight, &Node::set_node_tags).bind(uint64_t(4));
		knight->set_node_tags(0);
		SUBCASE("tree_exiting") {
			knight->connect("tree_exiting", tag_it);
		}
		SUBCASE("tree_changed") {
			tree->connect("tree_changed", tag_it, Object::CONNECT_ONE_SHOT);
		}
		left->remove_child(knight);
		CHECK(knight->get_node_tags() == 4);
		CHECK(tree->get_nodes_with_any_tag(4).is_empty());
		memdelete(knight);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(UINT64_MAX)) == "Bat,Dragon");
	}

	SUBCASE("A leaving node is out of the lists when the tree tells about it, as with groups") {
		for (Node *node : { bat, knight, dragon }) {
			node->add_to_group("enemies");
		}
		Array lists;
		const Callable record = callable_mp_static(&record_node_lists).bind(lists);
		tree->connect("tree_changed", record);
		root->remove_child(left);
		tree->disconnect("tree_changed", record);

		// Knight leaves first, then Bat, then Left, which has no tag.
		Array expected;
		for (const char *names : { "Bat,Dragon", "Dragon", "Dragon" }) {
			for (int i = 0; i < 3; i++) {
				expected.push_back(String(names));
			}
		}
		CHECK(lists == expected);
		CHECK(scope.messages.is_empty());
		memdelete(left);
	}

	SUBCASE("Tags of a tagged node change while the tree tells that it leaves") {
		PackedInt64Array tags;
		SUBCASE("Cleared") {
			tags = { 0 };
		}
		SUBCASE("Changed") {
			tags = { 4 };
		}
		SUBCASE("Cleared and set again") {
			tags = { 0, 4 };
		}
		SUBCASE("Cleared, set and cleared again") {
			tags = { 0, 4, 0 };
		}
		tree->connect("tree_changed", callable_mp_static(&set_node_tags_in_turn).bind(knight, tags), Object::CONNECT_ONE_SHOT);
		left->remove_child(knight);
		CHECK(int64_t(knight->get_node_tags()) == tags[tags.size() - 1]);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(UINT64_MAX)) == "Bat,Dragon");
		memdelete(knight);
		CHECK(join_node_names(tree->get_nodes_with_any_tag(UINT64_MAX)) == "Bat,Dragon");
		CHECK(scope.messages.is_empty());
	}

	SUBCASE("REQ-11: Groups work as before") {
		knight->add_to_group("enemies");
		dragon->add_to_group("enemies");
		knight->set_node_tags(0);
		CHECK(knight->is_in_group("enemies"));
		CHECK(join_node_names(tree->call("get_nodes_in_group", "enemies")) == "Knight,Dragon");
		CHECK_FALSE(tree->has_group("enemy"));
	}

	memdelete(root);
	CHECK(tree->get_nodes_with_any_tag(UINT64_MAX).is_empty());
}

// The nodes with a tag of the mask from top to bottom, found without the lists of the tree.
static void walk_tagged_nodes(Node *p_node, uint64_t p_mask, TypedArray<Node> r_nodes) {
	if (p_node->get_node_tags() & p_mask) {
		r_nodes.push_back(p_node);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		walk_tagged_nodes(p_node->get_child(i), p_mask, r_nodes);
	}
}

static void check_tagged_nodes() {
	SceneTree *tree = SceneTree::get_singleton();
	TypedArray<Node> expected;
	walk_tagged_nodes(tree->get_root(), UINT64_MAX, expected);
	CHECK(tree->get_nodes_with_any_tag(UINT64_MAX) == expected);
}

TEST_CASE("[SceneTree][Node][NodeTags] The lists keep the order of the tree through random changes") {
	NodeTagsScope scope;
	SceneTree *tree = SceneTree::get_singleton();
	RandomPCG random(3328);
	Node *root = memnew(Node);
	tree->get_root()->add_child(root);
	LocalVector<Node *> nodes; // Without the root. A parent can be any of them.
	for (int i = 0; i < 200; i++) {
		Node *parent = i < 5 ? root : nodes[random.random(0, i - 1)];
		nodes.push_back(add_tagged_child(parent, "Node" + itos(i), random.random(0, 3)));
		if (i % 4 == 0) { // This one searches in the middle of a change.
			nodes[i]->connect("child_order_changed", callable_mp_static(&check_tagged_nodes));
		}
	}

	const int last = nodes.size() - 1;
	for (int i = 0; i < 200; i++) {
		INFO(i);
		Node *node = nodes[random.random(0, last)];
		Node *parent = node->get_parent();
		switch (random.random(0, 3)) {
			case 0: {
				node->set_node_tags(random.random(0, 3));
			} break;
			case 1: {
				parent->move_child(node, random.random(0, parent->get_child_count() - 1));
			} break;
			case 2: {
				parent->remove_child(node);
				parent->add_child(node);
			} break;
			case 3: {
				Node *target = nodes[random.random(0, last)];
				if (target != node && !node->is_ancestor_of(target)) {
					node->reparent(target);
				}
			} break;
		}
		const int mask = random.random(1, 3);
		TypedArray<Node> expected;
		walk_tagged_nodes(root, mask, expected);
		CHECK(tree->get_nodes_with_any_tag(mask) == expected);
	}

	memdelete(root);
	CHECK(tree->get_nodes_with_any_tag(UINT64_MAX).is_empty());
}

TEST_CASE("[SceneTree][Node][NodeTags] Scenes and copies") {
	NodeTagsScope scope;
	Node *root = memnew(Node);
	root->set_name("Root");
	Node *bat = add_tagged_child(root, "Bat", 3);
	Node *last = add_tagged_child(root, "Last", NODE_TAG_64 | 1);
	Node *plain = add_tagged_child(root, "Plain", 0);
	for (Node *node : { bat, last, plain }) {
		node->set_owner(root);
	}

	SUBCASE("REQ-13: A copy keeps the tags") {
		Node *copy = root->duplicate();
		CHECK(copy->get_node(NodePath("Bat"))->get_node_tags() == 3);
		CHECK(copy->get_node(NodePath("Last"))->get_node_tags() == (NODE_TAG_64 | 1));
		CHECK(copy->get_node(NodePath("Plain"))->get_node_tags() == 0);
		memdelete(copy);
	}

	SUBCASE("REQ-9, REQ-10: Saved with the scene, no line without tags") {
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(root) == OK);
		const String path = TestUtils::get_temp_path("node_tags.tscn");
		REQUIRE(ResourceSaver::save(scene, path) == OK);

		const String text = FileAccess::get_file_as_string(path);
		CHECK(text.count("node_tags") == 2);
		CHECK(text.contains("\nnode_tags = 3\n"));
		CHECK(text.contains("\nnode_tags = -9223372036854775807\n"));

		Ref<PackedScene> loaded = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		Node *copy = loaded->instantiate();
		REQUIRE(copy);
		CHECK(copy->get_node(NodePath("Bat"))->get_node_tags() == 3);
		CHECK(copy->get_node(NodePath("Last"))->get_node_tags() == (NODE_TAG_64 | 1));
		CHECK(copy->get_node(NodePath("Plain"))->get_node_tags() == 0);
		memdelete(copy);
	}

	CHECK(scope.messages.is_empty());
	memdelete(root);
}

#ifdef TOOLS_ENABLED
// The layer grid of the inspector for one number, every change goes to the edited object.
// The object is not a Node: for nodes, `EditorProperty` asks the EditorNode, which does not exist here.
struct LayerGridScope {
	Object *object = memnew(Object);
	const StringName property = "metadata/value";
	EditorProperty *editor = nullptr;
	EditorPropertyLayersGrid *grid = nullptr;

	static void on_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing, Object *p_object, EditorProperty *p_editor) {
		p_object->set(p_property, p_value);
		p_editor->update_property();
	}

	int64_t get_value() const {
		return object->get(property);
	}

	void set_value(int64_t p_value) {
		object->set(property, p_value);
		editor->update_property();
	}

	// Finds a square by its tooltip, as the mouse does. Negative if it is not drawn.
	Point2 find_square(int p_square) const {
		const String tooltip = p_square <= grid->tooltips.size() ? grid->tooltips[p_square - 1] : String();
		for (int y = 0; y < grid->get_size().y && !tooltip.is_empty(); y += 4) {
			for (int x = 0; x < grid->get_size().x; x += 4) {
				if (grid->get_tooltip(Point2(x, y)) == tooltip) {
					return Point2(x, y);
				}
			}
		}
		return Point2(-1, -1);
	}

	void send_button_at(const Point2 &p_position, bool p_pressed, bool p_solo = false, MouseButton p_button = MouseButton::LEFT) {
		Ref<InputEventMouseButton> event;
		event.instantiate();
		event->set_button_index(p_button);
		event->set_pressed(p_pressed);
		event->set_position(p_position);
		if (p_solo) {
			event->set_command_or_control_autoremap(true);
		}
		grid->gui_input(event);
	}

	void send_button(int p_square, bool p_pressed, bool p_solo = false) {
		const Point2 position = find_square(p_square);
		REQUIRE(position.x >= 0);
		send_button_at(position, p_pressed, p_solo);
	}

	void click(int p_square, bool p_solo = false) {
		send_button(p_square, true, p_solo);
		send_button(p_square, false, p_solo);
	}

	void move_to(int p_square) {
		Ref<InputEventMouseMotion> event;
		event.instantiate();
		event->set_position(find_square(p_square));
		grid->gui_input(event);
	}

	void drag(int p_from, int p_to) {
		send_button(p_from, true);
		move_to(p_to);
		send_button(p_to, false);
	}

	void right_click(int p_square) {
		const Point2 position = find_square(p_square);
		REQUIRE(position.x >= 0);
		move_to(p_square);
		send_button_at(position, true, false, MouseButton::RIGHT);
		send_button_at(position, false, false, MouseButton::RIGHT);
	}

	// The arrow stands right of the last square of the first row, call this while the other rows are closed.
	Point2 find_arrow() const {
		for (int x = grid->get_size().x - 1; x >= 0; x--) {
			for (int y = grid->get_size().y - 1; y >= 0; y--) {
				if (!grid->get_tooltip(Point2(x, y)).is_empty()) {
					return Point2(x + 1, y + 1) + Point2(4, -2);
				}
			}
		}
		return Point2(-1, -1);
	}

	void click_arrow(const Point2 &p_arrow) {
		send_button_at(p_arrow, true);
		send_button_at(p_arrow, false);
		MessageQueue::get_singleton()->flush();
	}

	PopupMenu *get_rename_menu() const {
		const TypedArray<Node> menus = grid->find_children("*", "PopupMenu", false, false);
		REQUIRE(menus.size() == 1);
		return Object::cast_to<PopupMenu>(menus[0]);
	}

	PopupMenu *get_menu() const {
		for (int i = 0; i < editor->get_child_count(); i++) {
			PopupMenu *menu = Object::cast_to<PopupMenu>(editor->get_child(i));
			if (menu) {
				return menu;
			}
		}
		return nullptr;
	}

	LayerGridScope(PropertyHint p_hint, int64_t p_value = 0) {
		object->set(property, p_value);
		editor = EditorInspectorDefaultPlugin::get_editor_for_property(object, Variant::INT, property, p_hint, "", PROPERTY_USAGE_DEFAULT);
		REQUIRE(Object::cast_to<EditorPropertyLayers>(editor));
		editor->set_object_and_property(object, property);
		editor->connect("property_changed", callable_mp_static(&LayerGridScope::on_changed).bind(object, editor));
		SceneTree::get_singleton()->get_root()->add_child(editor);
		editor->set_size(Size2(3000, 200)); // Wide enough for all squares in one row.
		editor->update_property();
		const TypedArray<Node> grids = editor->find_children("*", "EditorPropertyLayersGrid", true, false);
		REQUIRE(grids.size() == 1);
		grid = Object::cast_to<EditorPropertyLayersGrid>(grids[0]);
		MessageQueue::get_singleton()->flush();
		grid->queue_redraw();
		MessageQueue::get_singleton()->flush();
	}

	~LayerGridScope() {
		memdelete(editor);
		memdelete(object);
	}
};

TEST_CASE("[SceneTree][Editor][Node][NodeTags] The grid of the inspector has 64 squares") {
	NodeTagsScope scope;
	scope.set_name(40, "ally");
	LayerGridScope tags(PROPERTY_HINT_LAYERS_NODE_TAGS);

	SUBCASE("Squares and tooltips") {
		CHECK(tags.grid->layer_count == 64);
		CHECK(tags.grid->layer_group_size == 4);
		for (int i = 1; i <= 64; i++) {
			CHECK(tags.find_square(i).x >= 0);
		}
		CHECK(tags.grid->tooltips[3] == "boss\n" + vformat(TTR("Bit %d, value %d"), 3, 8));
		CHECK(tags.grid->tooltips[8] == vformat(TTR("Layer %d"), 9) + "\n" + vformat(TTR("Bit %d, value %d"), 8, 256));
		CHECK(tags.grid->tooltips[39] == "ally\n" + vformat(TTR("Bit %d, value %d"), 39, int64_t(549755813888)));
		CHECK(tags.grid->tooltips[63].contains("-9223372036854775808"));
	}

	SUBCASE("REQ-3: A click sets one tag and removes it again") {
		tags.click(4);
		CHECK(tags.get_value() == 8);
		tags.click(40);
		CHECK(tags.get_value() == 549755813896);
		tags.click(64);
		CHECK(uint64_t(tags.get_value()) == (NODE_TAG_64 | (uint64_t(1) << 39) | 8));
		tags.click(40);
		tags.click(4);
		CHECK(tags.get_value() == INT64_MIN);
	}

	SUBCASE("REQ-3: A drag sets and removes several tags") {
		tags.drag(32, 33);
		CHECK(tags.get_value() == 6442450944);
		tags.drag(33, 32);
		CHECK(tags.get_value() == 0);
	}

	SUBCASE("Solo mode") {
		tags.set_value(15);
		tags.click(40, true);
		CHECK(tags.get_value() == 549755813888);
		tags.click(40, true);
		CHECK(uint64_t(tags.get_value()) == ~(uint64_t(1) << 39));
	}

	SUBCASE("The menu lists the tags with a name and changes them") {
		tags.set_value(549755813896);
		PopupMenu *menu = tags.get_menu();
		REQUIRE(menu);
		const TypedArray<Node> buttons = tags.editor->find_children("*", "TextureButton", true, false);
		REQUIRE(buttons.size() == 1);
		Object::cast_to<Node>(buttons[0])->emit_signal("pressed");

		REQUIRE(menu->get_item_count() == 7);
		PackedStringArray names;
		PackedInt32Array checked;
		for (int i = 0; i < 5; i++) {
			names.push_back(menu->get_item_text(i));
			checked.push_back(menu->is_item_checked(i));
		}
		CHECK(names == PackedStringArray({ "enemy", "flying", "burning", "boss", "ally" }));
		CHECK(checked == PackedInt32Array({ 0, 0, 0, 1, 1 }));
		CHECK(menu->is_item_separator(5));
		CHECK(menu->get_item_text(6) == TTR("Edit Layer Names"));

		menu->emit_signal("id_pressed", 39);
		CHECK(tags.get_value() == 8);
		CHECK_FALSE(menu->is_item_checked(4));
		menu->hide();
	}

	SUBCASE("REQ-2, REQ-16: A new name shows at once, the tag stays") {
		tags.click(40);
		ProjectSettings::get_singleton()->set_setting(NodeTagsScope::setting(40), "friend");
		MessageQueue::get_singleton()->flush();
		CHECK(tags.grid->tooltips[39].begins_with("friend\n"));
		CHECK(tags.get_value() == 549755813888);
	}

	SUBCASE("The tooltip after a rename has the same text as before") {
		// Without this the test would save the project settings.
		tags.grid->disconnect("rename_confirmed", callable_mp(Object::cast_to<EditorPropertyLayers>(tags.editor), &EditorPropertyLayers::set_layer_name));
		tags.right_click(2);
		tags.get_rename_menu()->hide();
		const TypedArray<Node> dialogs = tags.grid->find_children("*", "ConfirmationDialog", false, false);
		REQUIRE(dialogs.size() == 1);
		Node *dialog = Object::cast_to<Node>(dialogs[0]);
		const TypedArray<Node> edits = dialog->find_children("*", "LineEdit", true, false);
		REQUIRE(edits.size() == 1);
		Object::cast_to<LineEdit>(edits[0])->set_text("airborne");
		dialog->emit_signal("confirmed");
		CHECK(tags.grid->tooltips[1] == "airborne\n" + vformat(TTR("Bit %d, value %d"), 1, 2));
	}

	SUBCASE("Read-only") {
		tags.editor->set_read_only(true);
		tags.click(40);
		CHECK(tags.get_value() == 0);
	}

	CHECK(scope.messages.is_empty());
}

TEST_CASE("[SceneTree][Editor][Node][NodeTags] The arrow of a read-only grid works, the squares stay locked") {
	NodeTagsScope scope;
	for (const PropertyHint hint : { PROPERTY_HINT_LAYERS_NODE_TAGS, PROPERTY_HINT_LAYERS_2D_PHYSICS, PROPERTY_HINT_LAYERS_3D_RENDER }) {
		INFO(int(hint));
		LayerGridScope layers(hint, 10);
		const int last = layers.grid->layer_count;
		layers.editor->set_size(Size2(200, 200)); // Too narrow for all squares in one row.
		MessageQueue::get_singleton()->flush();
		REQUIRE(layers.find_square(1).x >= 0);
		REQUIRE(layers.find_square(last).x < 0);

		// The mouse rests on a square while the grid becomes read-only.
		layers.move_to(1);
		layers.editor->set_read_only(true);
		layers.send_button_at(layers.find_square(1), true, false, MouseButton::RIGHT);
		CHECK_FALSE(layers.get_rename_menu()->is_visible());

		const Point2 arrow = layers.find_arrow();
		layers.click_arrow(arrow);
		REQUIRE(layers.find_square(last).x >= 0);

		for (const int square : { 1, 2, last }) {
			layers.click(square);
			layers.click(square, true);
			layers.right_click(square);
			CHECK_FALSE(layers.get_rename_menu()->is_visible());
		}
		layers.drag(1, last);
		layers.drag(last, 2);
		const TypedArray<Node> buttons = layers.editor->find_children("*", "TextureButton", true, false);
		REQUIRE(buttons.size() == 1);
		CHECK(Object::cast_to<BaseButton>(buttons[0])->is_disabled());
		CHECK(layers.get_value() == 10);
		CHECK(layers.grid->value == 10);

		layers.click_arrow(arrow);
		CHECK(layers.find_square(last).x < 0);
	}
	CHECK(scope.messages.is_empty());
}

TEST_CASE("[SceneTree][Editor][Node][NodeTags] Collision layers keep their 32 squares and 32 bits") {
	NodeTagsScope scope;
	LayerGridScope layers(PROPERTY_HINT_LAYERS_2D_PHYSICS, -1);
	CHECK(layers.grid->layer_count == 32);
	CHECK(layers.grid->tooltips.size() == 32);
	CHECK(layers.find_square(32).x >= 0);

	// A field with -1 has all 32 layers, a click writes 32 bits.
	layers.click(1);
	CHECK(layers.get_value() == 4294967294);

	// Solo mode, then all others.
	layers.click(32, true);
	CHECK(layers.get_value() == 2147483648);
	layers.click(32, true);
	CHECK(layers.get_value() == 2147483647);
	CHECK(scope.messages.is_empty());
}
#endif // TOOLS_ENABLED

} // namespace TestNode
