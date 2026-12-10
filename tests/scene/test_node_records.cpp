/**************************************************************************/
/*  test_node_records.cpp                                                 */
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

TEST_FORCE_LINK(test_node_records)

#include "core/io/data_mapper.h"
#include "core/io/property_selection.h"
#include "scene/2d/marker_2d.h"
#include "scene/main/node.h"
#include "scene/main/node_records.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestNodeRecords {

// Level > Spawners > RatSpawner (Marker2D), Level > Chest (Node2D); every node owned by Level.
struct Scene {
	Node *level = nullptr;
	Node *spawners = nullptr;
	Marker2D *spawner = nullptr;
	Node2D *chest = nullptr;

	Scene() {
		level = memnew(Node);
		level->set_name("Level");
		spawners = memnew(Node);
		spawners->set_name("Spawners");
		spawner = memnew(Marker2D);
		spawner->set_name("RatSpawner");
		spawner->set_position(Vector2(1, 2));
		chest = memnew(Node2D);
		chest->set_name("Chest");
		level->add_child(spawners);
		spawners->add_child(spawner);
		level->add_child(chest);
		spawners->set_owner(level);
		spawner->set_owner(level);
		chest->set_owner(level);
	}
	~Scene() {
		if (level->is_inside_tree()) {
			level->get_parent()->remove_child(level);
		}
		memdelete(level);
	}
};

static Ref<PropertySelection> make_selection(const PackedStringArray &p_classes, const PackedStringArray &p_properties) {
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_classes(p_classes);
	selection->set_properties(p_properties);
	return selection;
}

TEST_CASE("[SceneTree][Node] Path calls from and to the root, the window, the viewport and a node") {
	Scene scene;
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(scene.level);
	CHECK(scene.spawner->get_path_from_node(scene.level) == NodePath("Spawners/RatSpawner"));
	CHECK(scene.spawner->get_path_from_root() == NodePath("Level/Spawners/RatSpawner"));
	CHECK(scene.spawner->get_path_from_window() == NodePath("Level/Spawners/RatSpawner"));
	CHECK(scene.spawner->get_path_from_viewport() == NodePath("Level/Spawners/RatSpawner"));
	CHECK(scene.spawner->get_path_to_root() == NodePath("../../.."));
	CHECK(scene.spawner->get_path_to_window() == NodePath("../../.."));
	CHECK(scene.spawner->get_path_to_viewport() == NodePath("../../.."));
	CHECK(root->get_path_from_root() == NodePath("."));
	CHECK(root->get_path_from_window() == NodePath("."));
	// Godot's call is unchanged: the path from this node to the other one.
	CHECK(scene.spawner->get_path_to(scene.level) == NodePath("../.."));
	root->remove_child(scene.level);
	ERR_PRINT_OFF;
	CHECK(scene.spawner->get_path_from_root().is_empty());
	CHECK(scene.spawner->get_path_to_window().is_empty());
	ERR_PRINT_ON;
	CHECK(scene.spawner->get_path_from_node(scene.level) == NodePath("Spawners/RatSpawner"));
}

TEST_CASE("[SceneTree][NodeRecords] collect gives one flat record per node with the fixed keys first") {
	Scene scene;
	const TypedArray<Dictionary> markers = NodeRecords::collect(scene.level, make_selection({ "Marker2D" }, { "position" }));
	REQUIRE(markers.size() == 1);
	const Dictionary record = markers[0];
	const Array keys = record.keys();
	CHECK(keys[0] == Variant("node_path"));
	CHECK(keys[1] == Variant("type"));
	CHECK(keys[2] == Variant("script"));
	CHECK(record["node_path"] == Variant("Spawners/RatSpawner"));
	CHECK(record["type"] == Variant("Marker2D"));
	CHECK(record["script"] == Variant(""));
	CHECK(Dictionary(record["position"])["x"] == Variant(1.0));

	// No class filter: every node with the variable, in tree order; a node without it gives no record.
	const TypedArray<Dictionary> all = NodeRecords::collect(scene.level, make_selection({}, { "position" }));
	REQUIRE(all.size() == 2);
	CHECK(Dictionary(all[0])["node_path"] == Variant("Spawners/RatSpawner"));
	CHECK(Dictionary(all[1])["node_path"] == Variant("Chest"));
	// The serialized node itself is ".".
	const TypedArray<Dictionary> self = NodeRecords::collect(scene.chest, make_selection({}, { "position" }), NodeRecords::SCOPE_SELF_AND_CHILDREN);
	REQUIRE(self.size() == 1);
	CHECK(Dictionary(self[0])["node_path"] == Variant("."));
	CHECK(NodeRecords::collect(scene.spawners, make_selection({}, { "position" }), NodeRecords::SCOPE_CHILDREN).size() == 1);
	CHECK(NodeRecords::collect(scene.level, make_selection({}, { "position" }), NodeRecords::SCOPE_CHILDREN).size() == 1);
	// Without a selection only script variables are chosen; these nodes have none.
	CHECK(NodeRecords::collect(scene.level).is_empty());
}

TEST_CASE("[SceneTree][NodeRecords] apply writes records back and lists what it could not apply") {
	Scene scene;
	Array records;
	Dictionary moved;
	moved["node_path"] = "Spawners/RatSpawner";
	moved["type"] = "Marker2D";
	moved["position.x"] = "5";
	moved["position.y"] = "6";
	records.push_back(moved);
	Dictionary missing;
	missing["node_path"] = "Nope";
	missing["position"] = Vector2();
	records.push_back(missing);
	Dictionary other_type;
	other_type["node_path"] = "Chest";
	other_type["type"] = "Node3D";
	other_type["position"] = Dictionary();
	records.push_back(other_type);
	const Ref<DataResult> result = NodeRecords::apply(scene.level, records);
	REQUIRE(result->is_ok());
	CHECK(int(result->get_value()) == 1);
	CHECK(scene.spawner->get_position() == Vector2(5, 6));
	CHECK(result->get_warnings().size() == 2);

	// A second row for the same node: the last one wins.
	Dictionary again = moved.duplicate();
	again["position.x"] = "7";
	records.clear();
	records.push_back(moved);
	records.push_back(again);
	const Ref<DataResult> twice = NodeRecords::apply(scene.level, records);
	CHECK(scene.spawner->get_position() == Vector2(7, 6));
	CHECK(twice->get_warnings().size() == 1);

	// An unchanged value gives no change for the undo action.
	Ref<DataResult> planned;
	planned.instantiate();
	records.clear();
	records.push_back(again);
	const Vector<NodeRecords::Change> changes = NodeRecords::plan_apply(scene.level, records, NodeRecords::make_settings(Ref<DataMapperOptions>(), Ref<PropertySelection>()), planned.ptr());
	CHECK(changes.is_empty());
	CHECK(int(planned->get_value()) == 1);
}

TEST_CASE("[SceneTree][NodeRecords] A node variable is a path from the holder's scene and reads back to the same node") {
	Scene scene;
	CHECK(NodeRecords::node_to_path(scene.chest, scene.spawner) == "Spawners/RatSpawner");
	CHECK(NodeRecords::path_to_node(scene.chest, "Spawners/RatSpawner") == scene.spawner);
	CHECK(NodeRecords::path_to_node(scene.chest, "Nope") == nullptr);
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings = mapper->get_project_settings();
	settings.holder = scene.chest;
	const PropertyInfo info(Variant::OBJECT, "target", PROPERTY_HINT_NODE_TYPE, "Marker2D");
	const Variant path = mapper->value_to_plain(scene.spawner, info, settings, "target", nullptr);
	CHECK(path == Variant("Spawners/RatSpawner"));
	const Variant node = mapper->plain_to_value(path, info, settings, "target", nullptr);
	CHECK(Object::cast_to<Node>(node) == scene.spawner);
}

} // namespace TestNodeRecords
