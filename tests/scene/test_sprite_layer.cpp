/**************************************************************************/
/*  test_sprite_layer.cpp                                                 */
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

TEST_FORCE_LINK(test_sprite_layer)

#include "core/object/message_queue.h"
#include "scene/2d/sprite_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/placeholder_textures.h"

namespace TestSpriteLayer {

static Ref<PlaceholderTexture2D> make_texture(const Size2 &p_size) {
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(p_size);
	return texture;
}

static Ref<SpriteSetEntry> make_entry(const Size2 &p_size) {
	Ref<SpriteSetEntry> entry;
	entry.instantiate();
	entry->set_texture(make_texture(p_size));
	return entry;
}

static Ref<SpriteSet> make_set(int p_entries) {
	Ref<SpriteSet> set;
	set.instantiate();
	for (int i = 0; i < p_entries; i++) {
		set->add_entry(make_entry(Size2(16, 32)));
	}
	return set;
}

static SpriteLayer *add_layer(const Ref<SpriteSet> &p_set, Node *p_parent = nullptr) {
	SpriteLayer *layer = memnew(SpriteLayer);
	layer->set_sprite_set(p_set);
	(p_parent ? p_parent : SceneTree::get_singleton()->get_root())->add_child(layer);
	return layer;
}

static void end_frame() {
	MessageQueue::get_singleton()->flush();
}

static PackedInt32Array row_sprites(const SpriteLayer *p_layer, int p_row) {
	PackedInt32Array ret;
	for (const int32_t id : p_layer->get_row_sprites(p_row)) {
		ret.push_back(id);
	}
	return ret;
}

TEST_CASE("[SceneTree][SpriteLayer] Defaults") {
	SpriteLayer *layer = memnew(SpriteLayer);
	SpriteLayer *other = memnew(SpriteLayer);
	CHECK(layer->get_sprite_set().is_null());
	CHECK(layer->is_y_sort_enabled());
	REQUIRE(layer->get_placed_sprites().is_valid());
	CHECK(layer->get_placed_sprites() != other->get_placed_sprites());
	memdelete(layer);
	memdelete(other);
}

TEST_CASE("[SceneTree][SpriteLayer] Sprites of one pixel row are drawn together, sorted inside") {
	SpriteLayer *layer = add_layer(make_set(1));
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	sprites->add_sprite(Vector2(0, 10.75), 0);
	sprites->add_sprite(Vector2(5, 10.25), 0);
	sprites->add_sprite(Vector2(9, 10.75), 0);
	sprites->add_sprite(Vector2(0, -0.5), 0);
	end_frame();
	const LocalVector<int32_t> rows = layer->get_row_numbers();
	REQUIRE(rows.size() == 2);
	CHECK(rows[0] == -1);
	CHECK(rows[1] == 10);
	CHECK(row_sprites(layer, 10) == PackedInt32Array({ 1, 0, 2 }));
	CHECK(layer->get_row_canvas_item_count(10) == 1);

	// Without sorting, they lie in the order they were placed.
	layer->set_y_sort_enabled(false);
	end_frame();
	REQUIRE(layer->get_row_numbers().size() == 1);
	CHECK(row_sprites(layer, 0) == PackedInt32Array({ 0, 1, 2, 3 }));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] Standing sprites cost nothing, a change fills only its rows") {
	const Ref<SpriteSet> set = make_set(2);
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	for (int i = 0; i < 20; i++) {
		sprites->add_sprite(Vector2(i, i * 10), i < 15 ? 0 : 1);
	}
	end_frame();
	uint64_t filled = layer->get_filled_row_count();
	CHECK(filled == 20);

	end_frame();
	SceneTree::get_singleton()->process(0.1);
	CHECK(layer->get_filled_row_count() == filled);

	// Moved twice in one frame: the old and the new row, once each.
	sprites->set_sprite_position(3, Vector2(0, 500));
	sprites->set_sprite_position(3, Vector2(0, 501));
	end_frame();
	CHECK(layer->get_filled_row_count() == filled + 2);
	CHECK(row_sprites(layer, 30).is_empty());
	CHECK(row_sprites(layer, 501) == PackedInt32Array({ 3 }));

	filled = layer->get_filled_row_count();
	sprites->set_sprite_flip_h(4, true);
	sprites->remove_sprite(5);
	end_frame();
	CHECK(layer->get_filled_row_count() == filled + 2);

	// An entry touches the rows of its own sprites only, also together with a change of a sprite in one of them.
	filled = layer->get_filled_row_count();
	set->get_entry(1)->set_size(Vector2(8, 8));
	sprites->set_sprite_flip_h(15, true);
	end_frame();
	CHECK(layer->get_filled_row_count() == filled + 5);

	// Away and back again in one frame: still there once.
	sprites->set_sprite_position(6, Vector2(0, 700));
	sprites->set_sprite_position(6, Vector2(6, 60));
	end_frame();
	CHECK(row_sprites(layer, 60) == PackedInt32Array({ 6 }));

	// A hidden layer does nothing, and is up to date when it is shown.
	layer->hide();
	end_frame();
	filled = layer->get_filled_row_count();
	sprites->set_sprite_position(6, Vector2(6, 900));
	end_frame();
	CHECK(layer->get_filled_row_count() == filled);
	layer->show();
	end_frame();
	CHECK(row_sprites(layer, 60).is_empty());
	CHECK(row_sprites(layer, 900) == PackedInt32Array({ 6 }));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] An entry is drawn with its size, standing point, sort point and material") {
	const Ref<SpriteSet> set = make_set(2);
	const Ref<SpriteSetEntry> mouse = set->get_entry(1);
	mouse->set_size(Vector2(10, 20));
	mouse->set_origin_ratio(Vector2(0.2, 1));
	mouse->set_y_sort_origin(-5);
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int tree = sprites->add_sprite(Vector2(100, 50), 0);
	const int first_mouse = sprites->add_sprite(Vector2(100, 55), 1);
	const int second_tree = sprites->add_sprite(Vector2(200, 50), 0);
	end_frame();

	SpriteLayer::Drawing drawing;
	REQUIRE(layer->get_drawing(tree, drawing));
	CHECK(drawing.texture == set->get_entry(0)->get_texture());
	CHECK(drawing.rect == Rect2(92, 18, 16, 32));
	REQUIRE(layer->get_drawing(first_mouse, drawing));
	CHECK(drawing.rect == Rect2(98, 35, 10, 20));
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ tree, first_mouse, second_tree }));
	CHECK(layer->get_row_canvas_item_count(50) == 1);

	// A flip mirrors the image around the feet.
	sprites->set_sprite_flip_h(first_mouse, true);
	REQUIRE(layer->get_drawing(first_mouse, drawing));
	CHECK(drawing.rect.position == Vector2(92, 35));
	CHECK(drawing.rect.size == Vector2(-10, 20));

	// Another material in the middle splits the row.
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	mouse->set_material(material);
	end_frame();
	CHECK(layer->get_row_canvas_item_count(50) == 3);
	mouse->set_y_sort_origin(0);
	end_frame();
	CHECK(layer->get_row_canvas_item_count(50) == 1);
	CHECK(row_sprites(layer, 55) == PackedInt32Array({ first_mouse }));

	// Without an image there is nothing to draw.
	mouse->set_texture(Ref<Texture2D>());
	end_frame();
	CHECK_FALSE(layer->get_drawing(first_mouse, drawing));
	CHECK(layer->get_row_canvas_item_count(55) == 0);
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A change of a shared list reaches every layer, a replaced list none") {
	const Ref<SpriteSet> set = make_set(1);
	SpriteLayer *layer = add_layer(set);
	SpriteLayer *shadow = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	shadow->set_placed_sprites(sprites);
	sprites->add_sprite(Vector2(0, 10), 0);
	end_frame();
	CHECK(row_sprites(layer, 10) == PackedInt32Array({ 0 }));
	CHECK(row_sprites(shadow, 10) == PackedInt32Array({ 0 }));

	set->get_entry(0)->set_y_sort_origin(4);
	end_frame();
	CHECK(row_sprites(layer, 14) == PackedInt32Array({ 0 }));
	CHECK(row_sprites(shadow, 14) == PackedInt32Array({ 0 }));

	Ref<PlacedSprites> others;
	others.instantiate();
	others->add_sprite(Vector2(0, 100), 0);
	shadow->set_placed_sprites(others);
	sprites->set_sprite_position(0, Vector2(0, 20));
	end_frame();
	CHECK(row_sprites(layer, 24) == PackedInt32Array({ 0 }));
	CHECK(row_sprites(shadow, 24).is_empty());
	CHECK(row_sprites(shadow, 104) == PackedInt32Array({ 0 }));

	shadow->set_sprite_set(make_set(1));
	end_frame();
	CHECK(row_sprites(shadow, 100) == PackedInt32Array({ 0 }));
	shadow->set_placed_sprites(Ref<PlacedSprites>());
	layer->set_sprite_set(Ref<SpriteSet>());
	end_frame();
	CHECK(shadow->get_row_numbers().is_empty());
	CHECK(layer->get_row_numbers().is_empty());

	// A layer that leaves the tree follows again when it comes back.
	layer->set_sprite_set(set);
	Node *parent = layer->get_parent();
	parent->remove_child(layer);
	sprites->set_sprite_position(0, Vector2(0, 30));
	end_frame();
	parent->add_child(layer);
	end_frame();
	CHECK(row_sprites(layer, 34) == PackedInt32Array({ 0 }));

	memdelete(layer);
	memdelete(shadow);
}

TEST_CASE("[SceneTree][SpriteLayer] The Scene dock says what is missing and why nothing is sorted") {
	Node2D *world = memnew(Node2D);
	world->set_name("World");
	SceneTree::get_singleton()->get_root()->add_child(world);
	SpriteLayer *layer = add_layer(Ref<SpriteSet>(), world);
	const String unsorted = "The parent World does not sort by Y, so these sprites are not sorted with other nodes. Turn on Y Sort Enabled in World.";

	CHECK(layer->get_configuration_warnings() == PackedStringArray({ "This layer has no SpriteSet. Create or load one in the Inspector, field Sprite Set.", unsorted }));
	layer->set_sprite_set(make_set(1));
	CHECK(layer->get_configuration_warnings() == PackedStringArray({ unsorted }));
	layer->set_y_sort_enabled(false);
	CHECK(layer->get_configuration_warnings().is_empty());
	layer->set_y_sort_enabled(true);
	world->set_y_sort_enabled(true);
	CHECK(layer->get_configuration_warnings().is_empty());

	PackedVector2Array positions;
	positions.resize_initialized(12);
	layer->get_placed_sprites()->add_sprites(positions, 2);
	CHECK(layer->get_configuration_warnings() == PackedStringArray({ "12 sprites use entry 2, which the SpriteSet does not have. They are not drawn." }));
	memdelete(world);
}

TEST_CASE("[SceneTree][SpriteLayer] A sprite without its entry stays in the list and comes back with it") {
	const Ref<SpriteSet> set = make_set(2);
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	sprites->add_sprite(Vector2(0, 10), 1);
	const int lost = sprites->add_sprite(Vector2(0, 20), 7);
	end_frame();
	SpriteLayer::Drawing drawing;
	CHECK_FALSE(layer->get_drawing(lost, drawing));
	CHECK(layer->get_row_numbers().size() == 1);

	const Ref<SpriteSetEntry> entry = set->get_entry(1);
	set->remove_entry(1);
	end_frame();
	CHECK(layer->get_row_numbers().is_empty());
	CHECK(sprites->get_sprite_count() == 2);
	set->add_entry(entry, 1);
	end_frame();
	CHECK(row_sprites(layer, 10) == PackedInt32Array({ 0 }));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] No sprite, one and 100,000") {
	SpriteLayer *layer = add_layer(make_set(1));
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	end_frame();
	CHECK(layer->get_row_numbers().is_empty());

	sprites->add_sprite(Vector2(0, 5), 0);
	end_frame();
	CHECK(layer->get_row_numbers().size() == 1);

	sprites->clear();
	PackedVector2Array positions;
	for (int i = 0; i < 100000; i++) {
		positions.push_back(Vector2(i / 1000, i % 1000));
	}
	sprites->add_sprites(positions, 0);
	end_frame();
	CHECK(layer->get_row_numbers().size() == 1000);
	CHECK(layer->get_row_sprites(999).size() == 100);

	sprites->clear();
	end_frame();
	CHECK(layer->get_row_numbers().is_empty());
	memdelete(layer);
}

} // namespace TestSpriteLayer
