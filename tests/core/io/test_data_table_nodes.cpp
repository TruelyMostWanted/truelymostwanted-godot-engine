/**************************************************************************/
/*  test_data_table_nodes.cpp                                             */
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

TEST_FORCE_LINK(test_data_table_nodes)

#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/serializer_options.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "scene/2d/node_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/canvas_item_material.h"

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace TestDataTableNodes {

// Root (Node) with A (Node2D), B (Node2D) and B/C (Node2D).
static Node *make_tree() {
	Node *root = memnew(Node);
	root->set_name("Root");
	Node2D *a = memnew(Node2D);
	a->set_name("A");
	a->set_position(Vector2(1, 2));
	root->add_child(a);
	Node2D *b = memnew(Node2D);
	b->set_name("B");
	b->set_visible(false);
	root->add_child(b);
	Node2D *c = memnew(Node2D);
	c->set_name("C");
	b->add_child(c);
	return root;
}

static PackedStringArray get_paths(const Ref<DataTable> &p_table) {
	PackedStringArray paths;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		paths.push_back(p_table->get_cell(row, 0));
	}
	return paths;
}

static Ref<SerializerOptions> make_filter(const PackedStringArray &p_filter, SerializerOptions::FilterRule p_mode = SerializerOptions::FILTER_INCLUDE_ONLY) {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_property_filter(p_filter);
	options->set_filter_mode(p_mode);
	return options;
}

TEST_CASE("[SceneTree][DataTable][Nodes] The modes choose children or descendants, with or without the root") {
	Node *root = make_tree();
	CHECK(get_paths(DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN)) == PackedStringArray{ "A", "B" });
	CHECK(get_paths(DataTable::create_from_nodes(root, Node::NODE_TABLE_DESCENDANTS)) == PackedStringArray{ "A", "B", "B/C" });
	CHECK(get_paths(DataTable::create_from_nodes(root, Node::NODE_TABLE_SELF_AND_CHILDREN)) == PackedStringArray{ ".", "A", "B" });
	CHECK(get_paths(DataTable::create_from_nodes(root, Node::NODE_TABLE_SELF_AND_DESCENDANTS)) == PackedStringArray{ ".", "A", "B", "B/C" });

	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_DESCENDANTS);
	CHECK(table->get_column_name(0) == StringName("node_path"));
	CHECK(table->get_key_column() == StringName("node_path"));
	CHECK(table->get_value("A", "position") == Variant(Vector2(1, 2)));
	CHECK(table->get_value("B", "visible") == Variant(false));
	memdelete(root);
}

TEST_CASE("[SceneTree][DataTable][Nodes] Relative and absolute paths") {
	Node *root = make_tree();
	ERR_PRINT_OFF;
	CHECK(DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN, Ref<SerializerOptions>(), false).is_null());
	ERR_PRINT_ON;

	SceneTree::get_singleton()->get_root()->add_child(root);
	const Ref<DataTable> absolute = root->create_node_table(Node::NODE_TABLE_SELF_AND_DESCENDANTS, PackedStringArray{ "p:position" }, false);
	CHECK(get_paths(absolute) == PackedStringArray{ "/root/Root", "/root/Root/A", "/root/Root/B", "/root/Root/B/C" });
	absolute->set_value("/root/Root/B/C", "position", Vector2(7, 8));
	CHECK(root->apply_node_table(absolute) == OK);
	CHECK(Object::cast_to<Node2D>(root->get_node(NodePath("B/C")))->get_position() == Vector2(7, 8));

	// The paths are relative to the node the table is made from.
	Node *b = root->get_node(NodePath("B"));
	CHECK(get_paths(b->create_node_table(Node::NODE_TABLE_SELF_AND_CHILDREN)) == PackedStringArray{ ".", "C" });
	memdelete(root);
}

TEST_CASE("[SceneTree][DataTable][Nodes] Mixed filters order the columns, a missing property is an absent cell") {
	Node *root = make_tree();
	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_SELF_AND_CHILDREN, PackedStringArray{ "p:visible", "c:Node2D", "t:Color", "visible" });
	REQUIRE(table->get_column_count() >= 7);
	const char *names[] = { "node_path", "visible", "position", "rotation", "scale", "skew" };
	for (int column = 0; column < 6; column++) {
		CHECK(table->get_column_name(column) == StringName(names[column]));
	}
	CHECK(table->find_column("modulate") > 5);
	CHECK(table->find_column("self_modulate") > 5);
	CHECK(table->get_column_types()["position"] == Variant(int(Variant::VECTOR2)));
	// The root is a plain Node: no cell in the Node2D columns, the type comes from the first present value.
	CHECK_FALSE(table->has_cell(0, table->find_column("visible")));
	CHECK_FALSE(table->has_cell(0, table->find_column("position")));
	CHECK(table->get_column_types()["visible"] == Variant(int(Variant::BOOL)));

	const Ref<DataTable> excluded = DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN, make_filter(PackedStringArray{ "c:Node", "c:CanvasItem" }, SerializerOptions::FILTER_EXCLUDE));
	CHECK(excluded->find_column("visible") == -1);
	CHECK(excluded->find_column("process_mode") == -1);
	CHECK(excluded->find_column("position") != -1);

	ERR_PRINT_OFF;
	const Ref<DataTable> unknown = DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN, make_filter(PackedStringArray{ "c:NoSuchClass", "p:position" }));
	ERR_PRINT_ON;
	CHECK(unknown->get_column_count() == 2);
	memdelete(root);
}

TEST_CASE("[SceneTree][DataTable][Nodes] apply_node_table writes changed cells back") {
	Node *root = make_tree();
	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_DESCENDANTS, PackedStringArray{ "p:visible", "p:position" });
	table->set_value("A", "position", Vector2(5, 6));
	table->set_value("B", "visible", true);
	table->erase_cell(table->find_row("B/C"), table->find_column("position"));
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	Node2D *c = Object::cast_to<Node2D>(root->get_node(NodePath("B/C")));
	c->set_position(Vector2(3, 3));
	CHECK(root->apply_node_table(table) == OK);
	CHECK(a->get_position() == Vector2(5, 6));
	CHECK(Object::cast_to<Node2D>(root->get_node(NodePath("B")))->is_visible());
	CHECK(c->get_position() == Vector2(3, 3)); // An absent cell leaves the property unchanged.

	// A cell of another type is converted to the property's type; one that does not convert is skipped with a warning.
	table->set_column_type(table->find_column("position"), Variant::NIL);
	table->set_value("A", "position", "Vector2(9, 9)");
	CHECK(root->apply_node_table(table) == OK);
	CHECK(a->get_position() == Vector2(9, 9));
	table->set_value("A", "position", Dictionary());
	ERR_PRINT_OFF;
	CHECK(root->apply_node_table(table) == OK);
	ERR_PRINT_ON;
	CHECK(a->get_position() == Vector2(9, 9));

	// A missing node is skipped with a warning.
	table->set_value("Gone", "visible", false);
	ERR_PRINT_OFF;
	CHECK(root->apply_node_table(table) == OK);
	ERR_PRINT_ON;

	// Without a node_path column the key column holds the paths (a CSV file reads it back as `Key`).
	Ref<DataTable> keyed;
	keyed.instantiate();
	keyed->add_column("Key", Variant::STRING);
	keyed->add_column("visible", Variant::BOOL);
	keyed->set_key_column("Key");
	keyed->set_value("B", "visible", false);
	CHECK(root->apply_node_table(keyed) == OK);
	CHECK_FALSE(Object::cast_to<Node2D>(root->get_node(NodePath("B")))->is_visible());

	Ref<DataTable> plain;
	plain.instantiate();
	plain->add_column("visible", Variant::BOOL);
	ERR_PRINT_OFF;
	CHECK(root->apply_node_table(plain) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	memdelete(root);
}

TEST_CASE("[SceneTree][DataTable][Nodes] Nested resources follow nested_mode") {
	Node *root = make_tree();
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	material->set_particles_animation(true);
	a->set_material(material);
	const PackedStringArray filter{ "p:material" };

	// The default is the object layout: one Dictionary cell, also for a resource without a path.
	const Ref<DataTable> object = root->create_node_table(Node::NODE_TABLE_CHILDREN, filter);
	CHECK(object->get_column_types()["material"] == Variant(int(Variant::DICTIONARY)));
	CHECK(object->get_value("A", "material").get_type() == Variant::DICTIONARY);
	CHECK_FALSE(object->has_cell(object->find_row("B"), object->find_column("material")));

	// A CSV file is flat: the default object cells are written as dotted columns, and read back into the nested resource.
	const String csv_path = OS::get_singleton()->get_cache_path().path_join("test_data_table_nodes.csv");
	CHECK(object->save(csv_path) == OK);
	const Ref<DataTable> loaded = DataTable::load_table(csv_path);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->find_column("material") == -1);
	REQUIRE(loaded->find_column("material.particles_animation") != -1);
	CHECK(loaded->to_text(DataTable::FORMAT_CSV).contains("material.particles_animation"));
	loaded->set_cell(0, loaded->find_column("material.particles_animation"), false); // Row 0 is A.
	CHECK(root->apply_node_table(loaded) == OK);
	CHECK_FALSE(material->get_particles_animation());
	DirAccess::remove_absolute(csv_path);
	material->set_particles_animation(true);

	Ref<SerializerOptions> flatten = make_filter(filter);
	flatten->set_nested_mode(SerializerOptions::NESTED_FLATTEN);
	const Ref<DataTable> flat = DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN, flatten);
	CHECK(flat->find_column("material") == -1);
	REQUIRE(flat->find_column("material.particles_animation") != -1);
	CHECK(flat->get_value("A", "material.particles_animation") == Variant(true));
	CHECK_FALSE(flat->has_cell(flat->find_row("B"), flat->find_column("material.particles_animation")));

	// A dotted column is written back into the nested resource.
	flat->set_value("A", "material.particles_animation", false);
	CHECK(root->apply_node_table(flat) == OK);
	CHECK_FALSE(material->get_particles_animation());

	Ref<SerializerOptions> path = make_filter(filter);
	path->set_nested_mode(SerializerOptions::NESTED_PATH);
	const Ref<DataTable> by_path = DataTable::create_from_nodes(root, Node::NODE_TABLE_CHILDREN, path);
	CHECK_FALSE(by_path->has_cell(by_path->find_row("A"), by_path->find_column("material"))); // No path.
	memdelete(root);
}

TEST_CASE("[SceneTree][DataTable][Nodes] A column without any value stays untyped") {
	Node *root = make_tree();
	// No node has a material: every cell is absent, the column stays untyped (NIL) and apply skips it.
	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_DESCENDANTS, PackedStringArray{ "p:material", "p:visible" });
	REQUIRE(table->find_column("material") != -1);
	CHECK(table->get_column_types()["material"] == Variant(int(Variant::NIL)));
	for (int row = 0; row < table->get_row_count(); row++) {
		CHECK_FALSE(table->has_cell(row, table->find_column("material")));
	}
	CHECK(root->apply_node_table(table) == OK);
	memdelete(root);
}

#ifdef MODULE_GDSCRIPT_ENABLED
TEST_CASE("[SceneTree][DataTable][Nodes] c: takes a script class_name") {
	GDScriptLanguage::get_singleton()->init();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = "user://test_data_table_nodes_player.gd";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("extends Node2D\n@export var speed: float = 2.5\n@export var lives: int = 3\n");
	}
	ScriptServer::add_global_class("NodeTablePlayer", "Node2D", "GDScript", path, false, false);
	const Ref<Script> script = ResourceLoader::load(path, "Script");
	REQUIRE(script.is_valid());

	Node *root = make_tree();
	root->get_node(NodePath("A"))->set_script(script);
	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_CHILDREN, PackedStringArray{ "c:NodeTablePlayer" });
	REQUIRE(table->get_column_count() == 3);
	CHECK(table->get_column_name(1) == StringName("speed"));
	CHECK(table->get_column_name(2) == StringName("lives"));
	CHECK(table->get_value("A", "lives") == Variant(3));
	CHECK_FALSE(table->has_cell(table->find_row("B"), 2));

	table->set_value("A", "lives", 9);
	CHECK(root->apply_node_table(table) == OK);
	CHECK(root->get_node(NodePath("A"))->get("lives") == Variant(9));

	memdelete(root);
	ScriptServer::remove_global_class("NodeTablePlayer");
	DirAccess::remove_absolute(path);
}
#endif // MODULE_GDSCRIPT_ENABLED

TEST_CASE("[SceneTree][DataTable][Nodes] Enum properties read back from a CSV text, by name or by number") {
	Node *root = make_tree();
	Node2D *a = Object::cast_to<Node2D>(root->get_node(NodePath("A")));
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	material->set_blend_mode(CanvasItemMaterial::BLEND_MODE_ADD);
	material->set_light_mode(CanvasItemMaterial::LIGHT_MODE_UNSHADED);
	a->set_material(material);
	const Ref<DataTable> table = root->create_node_table(Node::NODE_TABLE_CHILDREN, PackedStringArray{ "p:material" });
	const String text = table->to_text(DataTable::FORMAT_CSV);
	material->set_blend_mode(CanvasItemMaterial::BLEND_MODE_MIX);
	material->set_light_mode(CanvasItemMaterial::LIGHT_MODE_NORMAL);
	const Ref<DataTable> loaded = DataTable::create_from_text(text, DataTable::FORMAT_CSV);
	CHECK(root->apply_node_table(loaded) == OK);
	CHECK(material->get_blend_mode() == CanvasItemMaterial::BLEND_MODE_ADD);
	CHECK(material->get_light_mode() == CanvasItemMaterial::LIGHT_MODE_UNSHADED);

	// Names as spelled in the hint, and a numeric string.
	REQUIRE(loaded->find_column("material.blend_mode") != -1);
	loaded->set_column_type(loaded->find_column("material.blend_mode"), Variant::NIL);
	loaded->set_value("A", "material.blend_mode", "Mix");
	CHECK(root->apply_node_table(loaded) == OK);
	CHECK(material->get_blend_mode() == CanvasItemMaterial::BLEND_MODE_MIX);
	loaded->set_value("A", "material.blend_mode", "3");
	CHECK(root->apply_node_table(loaded) == OK);
	CHECK(material->get_blend_mode() == CanvasItemMaterial::BLEND_MODE_PREMULT_ALPHA);
	memdelete(root);
}

} // namespace TestDataTableNodes
