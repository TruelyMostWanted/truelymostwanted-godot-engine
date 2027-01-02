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

#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "scene/2d/animated_sprite_2d.h"
#include "scene/2d/sprite_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"

#ifdef TOOLS_ENABLED
#include "editor/inspector/multi_node_edit.h"
#endif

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

// "walk" loops, "swing" goes back and forth, "attack" plays once. Frames of different length, 8 per second.
static Ref<SpriteSet> make_animated_set() {
	Ref<SpriteFrames> frames;
	frames.instantiate();
	frames->remove_animation("default");
	const float durations[] = { 1.0, 2.0, 0.5, 1.0 };
	const SpriteFrames::LoopMode modes[] = { SpriteFrames::LOOP_LINEAR, SpriteFrames::LOOP_PINGPONG, SpriteFrames::LOOP_NONE };
	const char *names[] = { "walk", "swing", "attack" };
	for (int i = 0; i < 3; i++) {
		frames->add_animation(names[i]);
		frames->set_animation_loop_mode(names[i], modes[i]);
		frames->set_animation_speed(names[i], 8.0);
		for (int j = 0; j < 4; j++) {
			frames->add_frame(names[i], make_texture(Size2(4 + j, 8)), durations[j]);
		}
	}
	Ref<SpriteSetEntry> entry;
	entry.instantiate();
	entry->set_sprite_frames(frames);
	entry->set_animation("walk");
	Ref<SpriteSet> set;
	set.instantiate();
	set->add_entry(entry);
	return set;
}

static void tick(double p_delta) {
	SceneTree::get_singleton()->process(p_delta);
}

// What `animation_finished` emitted for one sprite.
static Array finished(int p_sprite) {
	Array arguments;
	arguments.push_back(p_sprite);
	Array ret;
	ret.push_back(arguments);
	return ret;
}

TEST_CASE("[SceneTree][SpriteLayer] Defaults") {
	SpriteLayer *layer = memnew(SpriteLayer);
	SpriteLayer *other = memnew(SpriteLayer);
	CHECK(layer->get_sprite_set().is_null());
	CHECK(layer->is_y_sort_enabled());
	REQUIRE(layer->get_placed_sprites().is_valid());
	CHECK(layer->get_placed_sprites() != other->get_placed_sprites());
	// The list of one node is not the default of all others, else a revert in the Inspector would share it.
	const Ref<PlacedSprites> default_value = ClassDB::class_get_default_property_value(SpriteLayer::get_class_static(), "placed_sprites");
	CHECK(default_value.is_null());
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

// The frame of make_animated_set() after some seconds, by the rule of SpriteFrames: a frame lasts its duration divided by
// the speed of the animation, and ping-pong shows the first and the last frame once per turn.
static int get_expected_frame(int p_animation, double p_played) {
	const double ends[] = { 0.125, 0.375, 0.4375, 0.5625, 0.625, 0.875 };
	const int frames[] = { 0, 1, 2, 3, 2, 1 };
	if (p_animation == 2 && p_played >= ends[3]) {
		return 3; // "attack" keeps its last frame.
	}
	const double in_turn = Math::fmod(p_played, p_animation == 1 ? ends[5] : ends[3]);
	int i = 0;
	while (in_turn >= ends[i]) {
		i++;
	}
	return frames[i];
}

static void add_shown_frame(LocalVector<int> &r_frames, int p_frame) {
	if (r_frames.is_empty() || r_frames[r_frames.size() - 1] != p_frame) {
		r_frames.push_back(p_frame);
	}
}

TEST_CASE("[SceneTree][SpriteLayer] Animations show the same frames as an AnimatedSprite2D") {
	const Ref<SpriteSet> set = make_animated_set();
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const char *names[] = { "walk", "swing", "attack" };
	AnimatedSprite2D *nodes[3];
	for (int i = 0; i < 3; i++) {
		sprites->add_sprite(Vector2(0, i * 10), 0, names[i]);
		nodes[i] = memnew(AnimatedSprite2D);
		nodes[i]->set_sprite_frames(set->get_entry(0)->get_sprite_frames());
		SceneTree::get_singleton()->get_root()->add_child(nodes[i]);
		nodes[i]->play(names[i]);
	}
	end_frame();

	// AnimatedSprite2D plays the rest of a tick after a change of the frame with the speed of the frame before, so it runs
	// off by a part of a tick. The time is checked against SpriteFrames, and the node gives the order of the pictures.
	double played = 0;
	LocalVector<int> layer_frames[3];
	LocalVector<int> node_frames[3];
	for (int step = 0; step < 70; step++) {
		if (step == 10) {
			// Slower from here on, without a jump.
			for (int i = 0; i < 3; i++) {
				layer->set_sprite_animation_speed(i, 0.5);
				nodes[i]->set_speed_scale(0.5);
				CHECK(layer->get_sprite_frame(i) == get_expected_frame(i, played));
			}
		}
		tick(0.037);
		played += step < 10 ? 0.037 : 0.037 * 0.5;
		for (int i = 0; i < 3; i++) {
			CHECK_MESSAGE(layer->get_sprite_frame(i) == get_expected_frame(i, played), vformat("Animation %s, step %d.", names[i], step));
			add_shown_frame(layer_frames[i], layer->get_sprite_frame(i));
			add_shown_frame(node_frames[i], nodes[i]->get_frame());
		}
	}
	for (int i = 0; i < 3; i++) {
		const uint32_t count = MIN(layer_frames[i].size(), node_frames[i].size());
		CHECK(count >= (i == 2 ? 4u : 8u)); // More than one turn.
		for (uint32_t j = 0; j < count; j++) {
			CHECK_MESSAGE(layer_frames[i][j] == node_frames[i][j], vformat("Animation %s, picture %d.", names[i], j));
		}
	}
	SpriteLayer::Drawing drawing;
	REQUIRE(layer->get_drawing(2, drawing));
	CHECK(drawing.texture->get_width() == 7); // The last frame of "attack" stays.

	for (AnimatedSprite2D *node : nodes) {
		memdelete(node);
	}
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] Every sprite plays from its own time, and a row is filled only for another frame") {
	SpriteLayer *layer = add_layer(make_animated_set());
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	sprites->add_sprite(Vector2(0, 10), 0); // An empty name plays the animation of the entry.
	sprites->add_sprite(Vector2(0, 20), 0, "walk", -0.2);
	sprites->add_sprite(Vector2(0, 30), 0, "walk", 0.5);
	end_frame();
	CHECK(layer->get_sprite_frame(0) == 0);
	CHECK(layer->get_sprite_frame(1) == 1);
	CHECK(layer->get_sprite_frame(2) == 0);

	uint64_t filled = layer->get_filled_row_count();
	tick(0.1);
	CHECK(layer->get_animation_time() == doctest::Approx(0.1));
	CHECK(layer->get_filled_row_count() == filled);
	tick(0.05); // 0.15: only the first sprite reaches its second frame.
	CHECK(layer->get_sprite_frame(0) == 1);
	CHECK(layer->get_filled_row_count() == filled + 1);

	layer->set_animation_time(0.6);
	CHECK(layer->get_sprite_frame(0) == 0);
	CHECK(layer->get_sprite_frame(1) == 1);
	CHECK(layer->get_sprite_frame(2) == 0);
	layer->set_animation_time(0.65);
	CHECK(layer->get_sprite_frame(2) == 1);

	ERR_PRINT_OFF;
	layer->set_animation_time(Math::NaN);
	ERR_PRINT_ON;
	CHECK(layer->get_animation_time() == 0.65);

	// The clock stands still while the node is paused, and starts again at 0 in the tree.
	layer->set_process_mode(Node::PROCESS_MODE_DISABLED);
	tick(0.1);
	CHECK(layer->get_animation_time() == 0.65);
	layer->set_process_mode(Node::PROCESS_MODE_INHERIT);
	Node *parent = layer->get_parent();
	parent->remove_child(layer);
	parent->add_child(layer);
	CHECK(layer->get_animation_time() == 0.0);
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] The game is told once when an animation that plays once is over") {
	SpriteLayer *layer = add_layer(make_animated_set());
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int soldier = sprites->add_sprite(Vector2(0, 10), 0);
	const int slow = sprites->add_sprite(Vector2(0, 20), 0);
	const int still = sprites->add_sprite(Vector2(0, 30), 0);
	sprites->add_sprite(Vector2(0, 40), 0, "attack", -100.0); // Over long ago, nobody waits for it.
	layer->set_sprite_animation_speed(slow, 0.5);
	layer->set_sprite_animation_speed(still, 0);
	end_frame();
	tick(0.3);
	layer->play_sprite(soldier, "attack");
	layer->play_sprite(slow, "attack");
	layer->play_sprite(still, "attack");
	CHECK(sprites->get_sprite_start_time(soldier) == layer->get_animation_time());
	CHECK(sprites->get_sprite_animation_speed(slow) == 0.5f);
	CHECK(sprites->get_sprite_start_time(still) == 0.0);

	SIGNAL_WATCH(layer, SceneStringName(animation_finished));
	tick(0.5); // "attack" lasts 0.5625 seconds.
	CHECK(layer->get_sprite_frame(soldier) == 3);
	SIGNAL_CHECK_FALSE(SceneStringName(animation_finished));
	layer->hide(); // Goes on while hidden.
	tick(0.1);
	SIGNAL_CHECK(SceneStringName(animation_finished), finished(soldier));
	layer->set_sprite_animation_speed(soldier, 0.3);
	tick(0.1);
	SIGNAL_CHECK_FALSE(SceneStringName(animation_finished));
	CHECK(layer->get_sprite_frame(soldier) == 3);
	tick(0.5);
	SIGNAL_CHECK(SceneStringName(animation_finished), finished(slow));
	tick(10.0);
	SIGNAL_CHECK_FALSE(SceneStringName(animation_finished));
	CHECK(layer->get_sprite_frame(still) == 0);
	SIGNAL_UNWATCH(layer, SceneStringName(animation_finished));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A sprite stands still at speed 0 and goes on from there") {
	SpriteLayer *layer = add_layer(make_animated_set());
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int soldier = sprites->add_sprite(Vector2(0, 10), 0, "walk");
	end_frame();
	tick(0.4); // The third frame, from 0.375 to 0.4375.
	layer->set_sprite_animation_speed(soldier, 0);
	CHECK(sprites->get_sprite_start_time(soldier) == doctest::Approx(0.4));
	CHECK(layer->get_sprite_frame(soldier) == 2);
	tick(3.0);
	CHECK(layer->get_sprite_frame(soldier) == 2);
	layer->set_sprite_animation_speed(soldier, 2.0);
	CHECK(layer->get_sprite_frame(soldier) == 2);
	tick(0.03); // 0.46 seconds played.
	CHECK(layer->get_sprite_frame(soldier) == 3);

	ERR_PRINT_OFF;
	layer->set_sprite_animation_speed(soldier, -1.0);
	layer->set_sprite_animation_speed(soldier, Math::NaN);
	layer->set_sprite_animation_speed(soldier, Math::INF);
	layer->set_sprite_animation_speed(99, 1.0);
	layer->play_sprite(99, "walk");
	layer->play_sprite(soldier, "swim");
	ERR_PRINT_ON;
	CHECK(sprites->get_sprite_animation_speed(soldier) == 2.0f);
	CHECK(sprites->get_sprite_animation(soldier) == StringName("walk"));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A missing animation plays the one of the entry until it is there") {
	const Ref<SpriteSet> set = make_animated_set();
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int soldier = sprites->add_sprite(Vector2(0, 10), 0, "swim");
	end_frame();
	tick(0.2);
	CHECK(layer->get_sprite_frame(soldier) == 1);
	CHECK(sprites->get_sprite_animation(soldier) == StringName("swim"));

	const Ref<SpriteFrames> frames = set->get_entry(0)->get_sprite_frames();
	frames->add_animation("swim");
	frames->add_frame("swim", make_texture(Size2(50, 50)));
	SpriteLayer::Drawing drawing;
	REQUIRE(layer->get_drawing(soldier, drawing));
	CHECK(drawing.texture->get_width() == 50);

	// Animations without a frame draw nothing.
	frames->clear("swim");
	end_frame();
	tick(0.2);
	CHECK_FALSE(layer->get_drawing(soldier, drawing));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] Every position has its quadrant") {
	SpriteLayer *layer = memnew(SpriteLayer);
	CHECK(layer->get_first_quadrant() == Rect2(0, 0, 1024, 1024));
	layer->set_first_quadrant(Rect2(0, 0, 400, 250));
	CHECK(layer->get_quadrant_at(Vector2(450, 100)) == Vector2i(1, 0));

	layer->set_first_quadrant(Rect2(100, -50, 400, 250));
	CHECK(layer->get_quadrant_at(Vector2(100, -50)) == Vector2i(0, 0));
	CHECK(layer->get_quadrant_at(Vector2(499, 199)) == Vector2i(0, 0));
	CHECK(layer->get_quadrant_at(Vector2(500, 200)) == Vector2i(1, 1));
	CHECK(layer->get_quadrant_at(Vector2(99, -51)) == Vector2i(-1, -1));
	CHECK(layer->get_quadrant_at(Vector2(-301, 0)) == Vector2i(-2, 0));
	CHECK(layer->get_quadrant_rect(Vector2i(0, 0)) == Rect2(100, -50, 400, 250));
	CHECK(layer->get_quadrant_rect(Vector2i(-2, 1)) == Rect2(-700, 200, 400, 250));

	ERR_PRINT_OFF;
	CHECK(layer->get_quadrant_at(Vector2(Math::NaN, 0)) == Vector2i(0, 0));
	layer->set_first_quadrant(Rect2(0, 0, 0, 10));
	layer->set_first_quadrant(Rect2(0, 0, 10, -10));
	layer->set_first_quadrant(Rect2(0, Math::INF, 10, 10));
	ERR_PRINT_ON;
	CHECK(layer->get_first_quadrant() == Rect2(100, -50, 400, 250));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] The numbers of quadrants can swap X and Y and run backwards") {
	SpriteLayer *layer = memnew(SpriteLayer);
	layer->set_first_quadrant(Rect2(10, 20, 100, 50));
	const Vector2 position(10 + 250, 20 - 25); // Two to the right, one up.
	const Vector2i expected[] = {
		Vector2i(2, -1),
		Vector2i(-2, -1),
		Vector2i(2, 1),
		Vector2i(-2, 1), // Not swapped: none, X, Y, both backwards.
		Vector2i(-1, 2),
		Vector2i(1, 2),
		Vector2i(-1, -2),
		Vector2i(1, -2), // Swapped.
	};
	for (int i = 0; i < 8; i++) {
		layer->set_quadrant_swap_x_and_y_axis(i & 4);
		layer->set_quadrant_flip_x(i & 1);
		layer->set_quadrant_flip_y(i & 2);
		CHECK_MESSAGE(layer->get_quadrant_at(position) == expected[i], vformat("Combination %d.", i));
		CHECK_MESSAGE(layer->get_quadrant_rect(expected[i]) == Rect2(210, -30, 100, 50), vformat("Combination %d.", i));
		CHECK(layer->get_quadrant_rect(Vector2i(0, 0)) == Rect2(10, 20, 100, 50));
	}
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] Quadrants go on and off, a sprite is hidden as a whole") {
	SpriteLayer *layer = add_layer(make_set(1));
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	layer->set_first_quadrant(Rect2(0, 0, 100, 100));
	const int left = sprites->add_sprite(Vector2(98, 50), 0); // Its image reaches into the next quadrant.
	const int right = sprites->add_sprite(Vector2(150, 50), 0);
	const int below = sprites->add_sprite(Vector2(150, 150), 0);
	end_frame();

	uint64_t filled = layer->get_filled_row_count();
	layer->set_quadrant_enabled(Vector2i(1, 0), false);
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(1, 0)));
	CHECK(layer->is_quadrant_enabled(Vector2i(0, 0)));
	end_frame();
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ left }));
	CHECK(layer->get_filled_row_count() == filled + 1);

	// A sprite comes and goes with its quadrant.
	sprites->set_sprite_position(left, Vector2(101, 50));
	sprites->set_sprite_position(right, Vector2(99, 50));
	end_frame();
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ right }));

	layer->set_quadrants_enabled(Rect2i(0, 0, 2, 2), false);
	end_frame();
	CHECK(layer->get_row_numbers().is_empty());
	CHECK(layer->get_disabled_quadrants() == Array({ Vector2i(0, 0), Vector2i(0, 1), Vector2i(1, 0), Vector2i(1, 1) }));
	layer->set_quadrants_enabled(Rect2i(0, 1, 5, 5), true);
	end_frame();
	CHECK(row_sprites(layer, 150) == PackedInt32Array({ below }));

	layer->set_quadrants_enabled(Rect2i(5, 5, 0, 3), false);
	ERR_PRINT_OFF;
	layer->set_quadrants_enabled(Rect2i(5, 5, -1, 3), false);
	ERR_PRINT_ON;
	CHECK(layer->get_disabled_quadrants().size() == 2);

	TypedArray<Vector2i> disabled;
	disabled.push_back(Vector2i(1, 1));
	disabled.push_back(Vector2i(-3, 0));
	disabled.push_back(Vector2i(1, 1));
	layer->set_disabled_quadrants(disabled);
	end_frame();
	CHECK(layer->get_disabled_quadrants() == Array({ Vector2i(-3, 0), Vector2i(1, 1) }));
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ left, right }));
	CHECK(row_sprites(layer, 150).is_empty());

	// Other numbers mean other places, so all are on again.
	ERR_PRINT_OFF;
	layer->set_quadrant_flip_x(true);
	ERR_PRINT_ON;
	CHECK(layer->get_disabled_quadrants().is_empty());
	end_frame();
	CHECK(row_sprites(layer, 150) == PackedInt32Array({ below }));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] The state of the quadrants is saved") {
	SpriteLayer *layer = memnew(SpriteLayer);
	layer->set_first_quadrant(Rect2(0, 0, 400, 250));
	layer->set_quadrant_flip_y(true);
	layer->set_quadrant_enabled(Vector2i(2, 3), false);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(layer) == OK);
	SpriteLayer *copy = Object::cast_to<SpriteLayer>(scene->instantiate());
	REQUIRE(copy);
	CHECK(copy->get_first_quadrant() == Rect2(0, 0, 400, 250));
	CHECK(copy->is_quadrant_flip_y());
	CHECK_FALSE(copy->is_quadrant_enabled(Vector2i(2, 3)));
	memdelete(copy);
	memdelete(layer);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][SpriteLayer] Undo of a quadrant setting brings back the quadrants that were off") {
	const Rect2 old_rect = Rect2(0, 0, 100, 100);
	const Array off = { Vector2i(-3, 0), Vector2i(1, 0) };
	SpriteLayer *layer = add_layer(make_set(1));
	layer->set_first_quadrant(old_rect);
	const int id = layer->get_placed_sprites()->add_sprite(Vector2(150, 50), 0);
	layer->set_disabled_quadrants(off);
	end_frame();
	REQUIRE(row_sprites(layer, 50).is_empty());

	const StringName properties[] = { "first_quadrant", "quadrant_swap_x_and_y_axis", "quadrant_flip_x", "quadrant_flip_y" };
	const Variant values[] = { Rect2(0, 0, 400, 250), true, true, true };
	UndoRedo *undo_redo = memnew(UndoRedo);
	for (int i = 0; i < 4; i++) {
		INFO(properties[i]);
		const Variant old_value = layer->get(properties[i]);

		// The same steps in the same order as EditorInspector::_edit_set().
		undo_redo->create_action("Set");
		undo_redo->add_do_property(layer, properties[i], values[i]);
		undo_redo->add_undo_property(layer, properties[i], old_value);
		List<StringName> linked;
		ClassDB::get_linked_properties_info(layer->get_class_name(), properties[i], &linked);
		for (const StringName &property : linked) {
			undo_redo->add_undo_property(layer, property, layer->get(property));
		}
		ERR_PRINT_OFF;
		undo_redo->commit_action();
		ERR_PRINT_ON;
		CHECK(layer->get(properties[i]) == values[i]);
		CHECK(layer->get_disabled_quadrants().is_empty());
		end_frame();
		CHECK(row_sprites(layer, 50) == PackedInt32Array({ id }));

		undo_redo->undo();
		CHECK(layer->get(properties[i]) == old_value);
		CHECK(layer->get_disabled_quadrants() == off);
		end_frame();
		CHECK(row_sprites(layer, 50).is_empty());

		ERR_PRINT_OFF;
		undo_redo->redo();
		ERR_PRINT_ON;
		CHECK(layer->get_disabled_quadrants().is_empty());
		undo_redo->undo();
		CHECK(layer->get_disabled_quadrants() == off);
	}
	memdelete(undo_redo);
	memdelete(layer);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][SpriteLayer] A huge block of quadrants goes on and off at once") {
	SpriteLayer *layer = add_layer(make_set(1));
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	layer->set_first_quadrant(Rect2(0, 0, 100, 100));
	const int inside = sprites->add_sprite(Vector2(150, 50), 0);
	const int outside = sprites->add_sprite(Vector2(-50, 50), 0);
	layer->set_quadrant_enabled(Vector2i(2, 0), false);
	end_frame();

	// One by one, these 10 billion quadrants would take minutes and all memory.
	const Rect2i block = Rect2i(0, 0, 100000, 100000);
	layer->set_quadrants_enabled(block, false);
	end_frame();
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ outside }));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(0, 0)));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(2, 0)));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(99999, 99999)));
	CHECK(layer->is_quadrant_enabled(Vector2i(100000, 0)));
	CHECK(layer->is_quadrant_enabled(Vector2i(0, 100000)));
	CHECK(layer->is_quadrant_enabled(Vector2i(-1, 0)));
	CHECK(layer->get_disabled_quadrants() == Array({ Vector2i(1, 0) })); // Only where a sprite stands.

	// Single quadrants inside the block.
	layer->set_quadrants_enabled(Rect2i(0, 0, 3, 1), true);
	end_frame();
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ inside, outside }));
	CHECK(layer->is_quadrant_enabled(Vector2i(2, 0)));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(3, 0)));
	CHECK(layer->get_disabled_quadrants().is_empty());
	layer->set_quadrant_enabled(Vector2i(1, 0), false);
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(1, 0)));

	// A second block over a part of the first one, then all on again.
	layer->set_quadrants_enabled(Rect2i(50000, 0, 100000, 100000), true);
	CHECK(layer->is_quadrant_enabled(Vector2i(50000, 0)));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(49999, 0)));
	layer->set_quadrants_enabled(block, true);
	end_frame();
	CHECK(layer->is_quadrant_enabled(Vector2i(1, 0)));
	CHECK(layer->is_quadrant_enabled(Vector2i(49999, 0)));
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ inside, outside }));

	// The list replaces blocks too.
	layer->set_quadrants_enabled(block, false);
	layer->set_disabled_quadrants(Array({ Vector2i(-1, 0) }));
	end_frame();
	CHECK(layer->is_quadrant_enabled(Vector2i(5, 5)));
	CHECK(row_sprites(layer, 50) == PackedInt32Array({ inside }));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A block of quadrants ends at the largest number") {
	SpriteLayer *layer = memnew(SpriteLayer);
	layer->set_quadrants_enabled(Rect2i(INT32_MAX - 1, INT32_MAX, 10, 10), false);
	CHECK(layer->get_disabled_quadrants() == Array({ Vector2i(INT32_MAX - 1, INT32_MAX), Vector2i(INT32_MAX, INT32_MAX) }));
	CHECK(layer->is_quadrant_enabled(Vector2i(INT32_MIN, INT32_MAX)));
	CHECK(layer->is_quadrant_enabled(Vector2i(INT32_MAX, INT32_MIN)));

	layer->set_quadrants_enabled(Rect2i(1, 1, INT32_MAX, INT32_MAX), false);
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(1, 1)));
	CHECK_FALSE(layer->is_quadrant_enabled(Vector2i(INT32_MAX, INT32_MAX)));
	CHECK(layer->is_quadrant_enabled(Vector2i(0, 0)));
	CHECK(layer->is_quadrant_enabled(Vector2i(INT32_MIN, INT32_MIN)));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] The game finds sprites under a point and in a rectangle") {
	const Ref<SpriteSet> set = make_set(2); // 16 x 32 pixels, the feet in the middle of the lower edge.
	set->get_entry(1)->set_size(Vector2(200, 300));
	set->get_entry(1)->set_y_sort_origin(-100);
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int front = sprites->add_sprite(Vector2(100, 110), 0);
	const int back = sprites->add_sprite(Vector2(100, 100), 0);
	const int distant = sprites->add_sprite(Vector2(5000, 100), 0);

	// Also before the first picture.
	CHECK(layer->get_sprite_rect(front) == Rect2(92, 78, 16, 32));
	CHECK(layer->get_sprite_at(Vector2(100, 90)) == front);
	CHECK(layer->get_sprite_at(Vector2(100, 70)) == back);
	CHECK(layer->get_sprite_at(Vector2(92, 68)) == back);
	CHECK(layer->get_sprite_at(Vector2(108, 90)) == -1);
	CHECK(layer->get_sprites_in_rect(Rect2(0, 0, 200, 200)) == PackedInt32Array({ back, front }));
	CHECK(layer->get_sprites_in_rect(Rect2(200, 200, -200, -200)) == PackedInt32Array({ back, front }));
	CHECK(layer->get_sprites_in_rect(Rect2(0, 0, 200, 78)) == PackedInt32Array({ back }));
	CHECK(layer->get_sprites_in_rect(Rect2(-10000, -10000, 20000, 20000)) == PackedInt32Array({ back, distant, front }));

	// A tall image is found at its top, and a sprite where it stands now.
	const int elephant = sprites->add_sprite(Vector2(1000, 1000), 1);
	CHECK(layer->get_sprite_at(Vector2(950, 701)) == elephant);
	sprites->set_sprite_flip_v(elephant, true);
	CHECK(layer->get_sprite_at(Vector2(950, 701)) == -1);
	CHECK(layer->get_sprite_at(Vector2(950, 1299)) == elephant);
	sprites->set_sprite_position(back, Vector2(300, 100));
	CHECK(layer->get_sprite_at(Vector2(100, 70)) == -1);
	CHECK(layer->get_sprite_at(Vector2(300, 90)) == back);
	end_frame();
	CHECK(layer->get_sprite_at(Vector2(300, 90)) == back);

	// Without sorting, the one that was placed last is in front.
	layer->set_y_sort_enabled(false);
	sprites->set_sprite_position(back, Vector2(100, 100));
	CHECK(layer->get_sprite_at(Vector2(100, 90)) == back);
	layer->set_y_sort_enabled(true);

	// What is not drawn is not found, but has its rectangle.
	layer->set_quadrant_enabled(Vector2i(0, 0), false);
	CHECK(layer->get_sprite_at(Vector2(100, 90)) == -1);
	CHECK(layer->get_sprite_rect(front) == Rect2(92, 78, 16, 32));
	layer->set_quadrant_enabled(Vector2i(0, 0), true);
	layer->hide();
	CHECK(layer->get_sprites_in_rect(Rect2(0, 0, 200, 200)).is_empty());
	layer->show();

	const int lost = sprites->add_sprite(Vector2(0, 0), 9);
	ERR_PRINT_OFF;
	CHECK(layer->get_sprite_rect(lost) == Rect2());
	CHECK(layer->get_sprite_rect(99) == Rect2());
	CHECK(layer->get_sprite_at(Vector2(0, Math::NaN)) == -1);
	CHECK(layer->get_sprites_in_rect(Rect2(0, 0, Math::INF, 10)).is_empty());
	ERR_PRINT_ON;
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] The right sprites stay when many others are removed, in every layer") {
	const Ref<SpriteSet> set = make_set(1);
	SpriteLayer *layer = add_layer(set);
	SpriteLayer *shadow = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	shadow->set_placed_sprites(sprites);
	shadow->set_first_quadrant(Rect2(0, 0, 1000, 1000));
	shadow->set_quadrant_enabled(Vector2i(0, 0), false); // Only what stands below 1,000.
	for (int i = 0; i < 1000; i++) {
		sprites->add_sprite(Vector2(i, i * 2), 0);
	}
	end_frame();

	// Nearly all pages of the first sprites are freed, one stays between them, and moved ones find their rows.
	for (int i = 0; i < 990; i++) {
		if (i != 300) {
			sprites->remove_sprite(i);
		}
	}
	sprites->set_sprite_position(995, Vector2(0, 3000));
	const int late = sprites->add_sprite(Vector2(5, 600), 0);
	CHECK(late == 1000);
	end_frame();
	CHECK(layer->get_row_numbers().size() == 11);
	CHECK(shadow->get_row_numbers().size() == 10);
	CHECK(row_sprites(layer, 600) == PackedInt32Array({ 300, late }));
	CHECK(row_sprites(shadow, 600).is_empty());
	for (const SpriteLayer *shown : { layer, shadow }) {
		CHECK(row_sprites(shown, 1990).is_empty());
		CHECK(row_sprites(shown, 1998) == PackedInt32Array({ 999 }));
		CHECK(row_sprites(shown, 3000) == PackedInt32Array({ 995 }));
	}
	SpriteLayer::Drawing drawing;
	REQUIRE(layer->get_drawing(995, drawing));
	CHECK(drawing.rect == Rect2(-8, 2968, 16, 32));
	CHECK_FALSE(layer->get_drawing(995 - 1000, drawing));
	CHECK(layer->get_sprite_frame(-1) == -1);
	memdelete(layer);
	memdelete(shadow);
}

// Stands for a texture with a script that changes the sprites and asks the layer, once, while it is drawn.
class ChangingTexture : public Texture2D {
public:
	enum Step {
		NOTHING,
		MOVE_OTHERS,
		STOP_SORTING,
		CLEAR,
	};
	SpriteLayer *layer = nullptr;
	mutable Step next = NOTHING;
	mutable int found = -1;

	virtual int get_width() const override { return 16; }
	virtual int get_height() const override { return 32; }
	virtual void draw_rect(RID p_canvas_item, const Rect2 &p_rect, bool p_tile, const Color &p_modulate, bool p_transpose) const override {
		const Step step = next;
		next = NOTHING;
		const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
		if (step == MOVE_OTHERS) {
			for (int i = 1; i <= 200; i++) {
				sprites->set_sprite_position(i, Vector2(0, 1000 + i));
			}
			found = layer->get_sprite_at(Vector2(0, 1199));
		} else if (step == STOP_SORTING) {
			layer->set_y_sort_enabled(false);
		} else if (step == CLEAR) {
			sprites->clear();
			const int late = sprites->add_sprite(Vector2(0, 300), 1);
			found = layer->get_sprite_at(Vector2(0, 290)) == late ? 1 : -1;
		}
	}
};

TEST_CASE("[SceneTree][SpriteLayer] A texture that changes sprites and asks the layer while it is drawn") {
	const Ref<SpriteSet> set = make_set(2);
	Ref<ChangingTexture> texture;
	texture.instantiate();
	set->get_entry(0)->set_texture(texture);
	SpriteLayer *layer = add_layer(set);
	texture->layer = layer;
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	sprites->add_sprite(Vector2(0, 10), 0);
	for (int i = 1; i <= 200; i++) {
		sprites->add_sprite(Vector2(0, 100 + i), 1);
	}
	end_frame();
	CHECK(layer->get_row_numbers().size() == 201);

	// Twice as many rows change as in the frame before, so a list that is walked would move in memory.
	texture->next = ChangingTexture::MOVE_OTHERS;
	sprites->set_sprite_position(0, Vector2(1, 10));
	end_frame();
	CHECK(texture->found == 200);
	CHECK(layer->get_row_numbers().size() == 201);
	int drawn = 0;
	for (int i = 1; i <= 200; i++) {
		drawn += layer->get_row_canvas_item_count(1000 + i);
	}
	CHECK(drawn == 200);

	// All rows are freed while one of them is drawn.
	texture->next = ChangingTexture::STOP_SORTING;
	sprites->set_sprite_position(0, Vector2(2, 10));
	end_frame();
	CHECK(layer->get_row_numbers().size() == 1);
	CHECK(row_sprites(layer, 0).size() == 201);
	CHECK(layer->get_row_canvas_item_count(0) == 1);

	texture->found = -1;
	texture->next = ChangingTexture::CLEAR;
	sprites->set_sprite_position(0, Vector2(3, 10));
	end_frame();
	CHECK(texture->found == 1);
	CHECK(row_sprites(layer, 0).size() == 1);
	CHECK(layer->get_row_canvas_item_count(0) == 1);
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A row that begins where another one ends has its own canvas items") {
	const Ref<SpriteSet> set = make_set(2);
	Ref<CanvasItemMaterial> material;
	material.instantiate();
	set->get_entry(1)->set_material(material);
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int first = sprites->add_sprite(Vector2(0, 10), 0);
	const int second = sprites->add_sprite(Vector2(5, 10), 1);
	end_frame();
	CHECK(layer->get_row_canvas_item_count(10) == 2);

	// Two items in one row become one item in each of two rows, and back again.
	const uint64_t filled = layer->get_filled_row_count();
	sprites->set_sprite_position(first, Vector2(0, 20));
	sprites->set_sprite_position(second, Vector2(5, 30));
	end_frame();
	CHECK(layer->get_filled_row_count() == filled + 3);
	CHECK(layer->get_row_numbers().size() == 2);
	CHECK(layer->get_row_canvas_item_count(10) == 0);
	CHECK(layer->get_row_canvas_item_count(20) == 1);
	CHECK(layer->get_row_canvas_item_count(30) == 1);
	sprites->set_sprite_positions(PackedInt32Array({ first, second }), PackedVector2Array({ Vector2(0, 40), Vector2(5, 40) }));
	end_frame();
	CHECK(layer->get_row_numbers().size() == 1);
	CHECK(layer->get_row_canvas_item_count(40) == 2);
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A change of an animation is seen at once") {
	const Ref<SpriteSet> set = make_animated_set();
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int walking = sprites->add_sprite(Vector2(0, 10), 0);
	const int swinging = sprites->add_sprite(Vector2(0, 10), 0, "swing");
	end_frame();
	tick(0.2);
	SpriteLayer::Drawing drawing;
	REQUIRE(layer->get_drawing(walking, drawing));
	CHECK(drawing.texture->get_width() == 5);

	const Ref<SpriteFrames> frames = set->get_entry(0)->get_sprite_frames();
	frames->set_frame("walk", 1, make_texture(Size2(40, 8)), 2.0);
	REQUIRE(layer->get_drawing(walking, drawing));
	CHECK(drawing.texture->get_width() == 40);
	REQUIRE(layer->get_drawing(swinging, drawing));
	CHECK(drawing.texture->get_width() == 5);
	frames->set_animation_speed("walk", 16.0); // 0.2 seconds are 3.2 of 4.5 then, the third picture.
	CHECK(layer->get_sprite_frame(walking) == 2);
	set->get_entry(0)->set_animation("swing");
	CHECK(layer->get_sprite_frame(walking) == layer->get_sprite_frame(swinging));
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] A sprite stays in its row when its entry becomes an animation and back") {
	const Ref<SpriteSet> set = make_set(2);
	const Ref<SpriteFrames> frames = make_animated_set()->get_entry(0)->get_sprite_frames();
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	const int changing = sprites->add_sprite(Vector2(0, 10), 1);
	const int still = sprites->add_sprite(Vector2(5, 10), 0);
	const int apart = sprites->add_sprite(Vector2(2000, 10), 1); // In the quadrant (1, 0).
	end_frame();
	const PackedInt32Array both = { changing, still };
	const PackedInt32Array all = { changing, still, apart };
	CHECK(row_sprites(layer, 10) == all);
	CHECK(layer->get_sprite_frame(changing) == -1);

	set->get_entry(1)->set_sprite_frames(frames);
	set->get_entry(1)->set_animation("walk");
	end_frame();
	CHECK(row_sprites(layer, 10) == all);
	CHECK(layer->get_sprite_frame(changing) == 0);
	CHECK(layer->get_sprite_frame(still) == -1);

	// Off while it is animated, a picture again while it is off.
	layer->set_quadrant_enabled(Vector2i(1, 0), false);
	end_frame();
	CHECK(row_sprites(layer, 10) == both);
	CHECK(layer->get_sprite_frame(apart) == 0);
	set->get_entry(1)->set_sprite_frames(Ref<SpriteFrames>());
	end_frame();
	CHECK(row_sprites(layer, 10) == both);
	CHECK(layer->get_sprite_frame(changing) == -1);
	CHECK(layer->get_sprite_frame(apart) == -1);
	layer->set_quadrant_enabled(Vector2i(1, 0), true);
	end_frame();
	CHECK(row_sprites(layer, 10) == all);

	// An animated one is moved and removed in one frame with a change of its entry.
	set->get_entry(1)->set_sprite_frames(frames);
	sprites->set_sprite_position(changing, Vector2(0, 30));
	sprites->remove_sprite(apart);
	end_frame();
	CHECK(row_sprites(layer, 10) == PackedInt32Array({ still }));
	CHECK(row_sprites(layer, 30) == PackedInt32Array({ changing }));
	sprites->remove_sprite(changing);
	end_frame();
	CHECK(layer->get_row_numbers().size() == 1);
	CHECK(layer->get_sprite_frame(changing) == -1);
	memdelete(layer);
}

TEST_CASE("[SceneTree][SpriteLayer] Still and animated sprites come back with their quadrant, in their rows") {
	const Ref<SpriteSet> set = make_animated_set();
	set->add_entry(make_entry(Size2(16, 32)));
	SpriteLayer *layer = add_layer(set);
	const Ref<PlacedSprites> sprites = layer->get_placed_sprites();
	for (int i = 0; i < 400; i++) {
		sprites->add_sprite(Vector2(i / 40 % 2 * 1024, i % 20), i % 3 == 0 ? 0 : 1); // 40 in one quadrant, then 40 in the next.
	}
	end_frame();
	LocalVector<PackedInt32Array> before;
	for (int row = 0; row < 20; row++) {
		before.push_back(row_sprites(layer, row));
		CHECK(before[row].size() == 20);
	}

	layer->set_quadrant_enabled(Vector2i(0, 0), false);
	end_frame();
	CHECK(row_sprites(layer, 3).size() == 10);
	layer->set_quadrant_enabled(Vector2i(1, 0), false);
	end_frame();
	CHECK(layer->get_row_numbers().is_empty());
	layer->set_quadrant_enabled(Vector2i(1, 0), true);
	end_frame();
	CHECK(row_sprites(layer, 3).size() == 10);
	layer->set_quadrant_enabled(Vector2i(0, 0), true);
	end_frame();
	for (int row = 0; row < 20; row++) {
		CHECK(row_sprites(layer, row) == before[row]);
	}
	CHECK(layer->get_sprite_frame(0) == 0);
	CHECK(layer->get_sprite_frame(1) == -1);
	memdelete(layer);
}

#ifdef TOOLS_ENABLED
// What MultiNodeEdit saves for the undo of each selected node.
TEST_CASE("[SceneTree][SpriteLayer] Undo with several layers selected brings back the quadrants that were off") {
	const Pair<StringName, Variant> changes[] = {
		{ "first_quadrant", Rect2(0, 0, 512, 512) },
		{ "quadrant_swap_x_and_y_axis", true },
		{ "quadrant_flip_x", true },
		{ "quadrant_flip_y", true },
	};
	SpriteLayer *layers[] = { memnew(SpriteLayer), memnew(SpriteLayer) };
	layers[0]->set_quadrant_enabled(Vector2i(1, 2), false);
	layers[1]->set_quadrant_enabled(Vector2i(-3, 4), false);
	const Array off[] = { layers[0]->get_disabled_quadrants(), layers[1]->get_disabled_quadrants() };

	for (const Pair<StringName, Variant> &change : changes) {
		const StringName &property = change.first;
		CAPTURE(property);
		const Variant before = layers[0]->get(property);
		UndoRedo *undo_redo = memnew(UndoRedo);
		undo_redo->create_action("Set on 2 nodes");
		for (SpriteLayer *layer : layers) {
			undo_redo->add_do_property(layer, property, change.second);
			undo_redo->add_undo_property(layer, property, before);
			MultiNodeEdit::add_undo_linked_properties(undo_redo, layer, property);
		}
		ERR_PRINT_OFF; // The warning that all quadrants are on again.
		undo_redo->commit_action();
		ERR_PRINT_ON;
		CHECK(layers[0]->get_disabled_quadrants().is_empty());

		undo_redo->undo();
		for (int i = 0; i < 2; i++) {
			CHECK(layers[i]->get(property) == before);
			CHECK(layers[i]->get_disabled_quadrants() == off[i]);
		}
		memdelete(undo_redo);
	}

	memdelete(layers[0]);
	memdelete(layers[1]);
}
#endif // TOOLS_ENABLED

} // namespace TestSpriteLayer
