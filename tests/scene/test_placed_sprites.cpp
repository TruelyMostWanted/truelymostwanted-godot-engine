/**************************************************************************/
/*  test_placed_sprites.cpp                                               */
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

TEST_FORCE_LINK(test_placed_sprites)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/resources/2d/placed_sprites.h"
#include "tests/signal_watcher.h"

namespace TestPlacedSprites {

static Ref<PlacedSprites> make_sprites() {
	Ref<PlacedSprites> sprites;
	sprites.instantiate();
	return sprites;
}

static Array emissions(int p_count) {
	Array ret;
	for (int i = 0; i < p_count; i++) {
		ret.push_back(Array());
	}
	return ret;
}

TEST_CASE("[PlacedSprites] A sprite keeps what it was given") {
	Ref<PlacedSprites> sprites = make_sprites();
	const int tree = sprites->add_sprite(Vector2(320, 200), 4);
	CHECK(tree == 0);
	CHECK(sprites->get_sprite_position(tree) == Vector2(320, 200));
	CHECK(sprites->get_sprite_entry(tree) == 4);
	CHECK(sprites->get_sprite_animation(tree) == StringName());
	CHECK(sprites->get_sprite_start_time(tree) == 0.0);
	CHECK(sprites->get_sprite_animation_speed(tree) == 1.0f);
	CHECK(sprites->get_sprite_modulate(tree) == Color(1, 1, 1, 1));
	CHECK_FALSE(sprites->is_sprite_flipped_h(tree));
	CHECK_FALSE(sprites->is_sprite_flipped_v(tree));

	const int soldier = sprites->add_sprite(Vector2(-1.5, 0), 0, "walk", -0.4);
	CHECK(sprites->get_sprite_animation(soldier) == StringName("walk"));
	CHECK(sprites->get_sprite_start_time(soldier) == -0.4);
}

TEST_CASE("[PlacedSprites] Many sprites are added, moved, changed and removed") {
	Ref<PlacedSprites> sprites = make_sprites();
	const PackedInt32Array ids = sprites->add_sprites(PackedVector2Array({ Vector2(1, 1), Vector2(2, 2), Vector2(3, 3), Vector2(4, 4) }), 7);
	CHECK(ids == PackedInt32Array({ 0, 1, 2, 3 }));
	CHECK(sprites->get_sprite_count() == 4);
	CHECK(sprites->get_sprite_entry(2) == 7);

	sprites->set_sprite_position(1, Vector2(20, 20));
	sprites->set_sprite_positions(PackedInt32Array({ 3, 0 }), PackedVector2Array({ Vector2(40, 40), Vector2(10, 10) }));
	CHECK(sprites->get_sprite_position(0) == Vector2(10, 10));
	CHECK(sprites->get_sprite_position(1) == Vector2(20, 20));
	CHECK(sprites->get_sprite_position(2) == Vector2(3, 3));
	CHECK(sprites->get_sprite_position(3) == Vector2(40, 40));

	sprites->set_sprite_entry(0, 8);
	sprites->set_sprite_animation(0, "burn", 2.5);
	sprites->set_sprite_flip_h(0, true);
	sprites->set_sprite_flip_v(0, true);
	sprites->set_sprite_flip_h(0, false);
	CHECK(sprites->get_sprite_entry(0) == 8);
	CHECK(sprites->get_sprite_animation(0) == StringName("burn"));
	CHECK(sprites->get_sprite_start_time(0) == 2.5);
	CHECK_FALSE(sprites->is_sprite_flipped_h(0));
	CHECK(sprites->is_sprite_flipped_v(0));
	sprites->set_sprite_animation_speed(0, 0.5, 3.0);
	CHECK(sprites->get_sprite_animation_speed(0) == 0.5f);
	CHECK(sprites->get_sprite_start_time(0) == 3.0);

	// The others keep their values when one in the middle goes.
	sprites->remove_sprite(1);
	CHECK_FALSE(sprites->has_sprite(1));
	CHECK(sprites->get_sprite_ids() == PackedInt32Array({ 0, 2, 3 }));
	CHECK(sprites->get_sprite_position(3) == Vector2(40, 40));
	CHECK(sprites->get_sprite_position(2) == Vector2(3, 3));

	sprites->clear();
	CHECK(sprites->get_sprite_count() == 0);
	CHECK(sprites->get_sprite_ids().is_empty());
}

TEST_CASE("[PlacedSprites] The number of a removed sprite is not given again") {
	Ref<PlacedSprites> sprites = make_sprites();
	const int soldier = sprites->add_sprite(Vector2(), 0);
	sprites->remove_sprite(soldier);
	CHECK(sprites->add_sprite(Vector2(), 0) == soldier + 1);
	sprites->clear();
	CHECK(sprites->add_sprite(Vector2(), 0) == soldier + 2);
	CHECK_FALSE(sprites->has_sprite(soldier));
}

TEST_CASE("[PlacedSprites] A color is kept in 256 steps and cut to 0 to 1") {
	Ref<PlacedSprites> sprites = make_sprites();
	const int tree = sprites->add_sprite(Vector2(), 0);
	sprites->set_sprite_modulate(tree, Color::hex(0x80ff8040));
	CHECK(sprites->get_sprite_modulate(tree) == Color::hex(0x80ff8040));
	sprites->set_sprite_modulate(tree, Color(2, -1, 1, 5));
	CHECK(sprites->get_sprite_modulate(tree) == Color(1, 0, 1, 1));
}

TEST_CASE("[SceneTree][PlacedSprites] All changes of a frame give one signal at its end") {
	Ref<PlacedSprites> sprites = make_sprites();
	SIGNAL_WATCH(sprites.ptr(), CoreStringName(changed));
	const PackedInt32Array ids = sprites->add_sprites(PackedVector2Array({ Vector2(1, 1), Vector2(2, 2) }), 0);
	sprites->set_sprite_position(ids[0], Vector2(5, 5));
	sprites->remove_sprite(ids[1]);
	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK(CoreStringName(changed), emissions(1));

	// The same value again is no change.
	sprites->set_sprite_position(ids[0], Vector2(5, 5));
	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	SIGNAL_UNWATCH(sprites.ptr(), CoreStringName(changed));
}

// What a layer is told, for a callable without an object.
struct Recorder {
	PlacedSprites *sprites = nullptr;
	int calls = 0;
	bool all_changed = false;
	HashMap<int32_t, int> seen; // -1 for a removed sprite.
};

static Recorder *recorder = nullptr;

static void record_changes() {
	recorder->calls++;
	recorder->all_changed = recorder->sprites->are_all_changed();
	recorder->seen.clear();
	for (const int32_t id : recorder->sprites->get_changed_sprites()) {
		const PlacedSprites::Sprite *sprite = recorder->sprites->find_sprite(id);
		CHECK_FALSE(recorder->seen.has(id));
		recorder->seen[id] = sprite ? sprite->changes : -1;
	}
}

TEST_CASE("[SceneTree][PlacedSprites] A layer is told which sprites changed, and how") {
	Ref<PlacedSprites> sprites = make_sprites();
	const PackedInt32Array ids = sprites->add_sprites(PackedVector2Array({ Vector2(1, 1), Vector2(2, 2), Vector2(3, 3), Vector2(4, 4) }), 0);
	MessageQueue::get_singleton()->flush();

	Recorder on_stack;
	recorder = &on_stack;
	recorder->sprites = sprites.ptr();
	const Callable on_changes = callable_mp_static(&record_changes);
	sprites->add_layer(on_changes);
	sprites->set_sprite_position(ids[0], Vector2(9, 9));
	sprites->set_sprite_position(ids[0], Vector2(8, 8));
	sprites->set_sprite_flip_h(ids[1], true);
	sprites->remove_sprite(ids[2]);
	const int added = sprites->add_sprite(Vector2(), 0);
	MessageQueue::get_singleton()->flush();
	CHECK(recorder->calls == 1);
	CHECK_FALSE(recorder->all_changed);
	CHECK(recorder->seen.size() == 4);
	CHECK(recorder->seen[ids[0]] == PlacedSprites::CHANGE_MOVED);
	CHECK(recorder->seen[ids[1]] == PlacedSprites::CHANGE_OTHER);
	CHECK(recorder->seen[ids[2]] == -1);
	CHECK(recorder->seen[added] == PlacedSprites::CHANGE_ADDED);

	// The next frame starts empty.
	sprites->set_sprite_position(ids[3], Vector2(7, 7));
	MessageQueue::get_singleton()->flush();
	CHECK(recorder->calls == 2);
	CHECK(recorder->seen.size() == 1);
	CHECK(recorder->seen[ids[3]] == PlacedSprites::CHANGE_MOVED);

	sprites->clear();
	sprites->add_sprite(Vector2(), 0);
	MessageQueue::get_singleton()->flush();
	CHECK(recorder->calls == 3);
	CHECK(recorder->all_changed);

	sprites->remove_layer(on_changes);
	sprites->clear();
	MessageQueue::get_singleton()->flush();
	CHECK(recorder->calls == 3);
	recorder = nullptr;
}

TEST_CASE("[PlacedSprites] Wrong input gives an error and changes nothing") {
	Ref<PlacedSprites> sprites = make_sprites();
	const int tree = sprites->add_sprite(Vector2(1, 2), 3, "sway", 0.5);
	const int stone = sprites->add_sprite(Vector2(5, 6), 3);
	SIGNAL_WATCH(sprites.ptr(), CoreStringName(changed));

	ERR_PRINT_OFF;
	SUBCASE("Adding") {
		CHECK(sprites->add_sprite(Vector2(), -1) == -1);
		CHECK(sprites->add_sprite(Vector2(NAN, 0), 0) == -1);
		CHECK(sprites->add_sprite(Vector2(0, INFINITY), 0) == -1);
		CHECK(sprites->add_sprite(Vector2(), 0, "walk", NAN) == -1);
		CHECK(sprites->add_sprites(PackedVector2Array({ Vector2() }), -1).is_empty());
		CHECK(sprites->add_sprites(PackedVector2Array({ Vector2(), Vector2(0, NAN) }), 0).is_empty());
	}
	SUBCASE("Changing with a wrong value") {
		sprites->set_sprite_position(tree, Vector2(NAN, 0));
		sprites->set_sprite_entry(tree, -1);
		sprites->set_sprite_animation(tree, "walk", INFINITY);
		sprites->set_sprite_animation_speed(tree, -1, 0);
		sprites->set_sprite_animation_speed(tree, 1, NAN);
	}
	SUBCASE("Moving many") {
		sprites->set_sprite_positions(PackedInt32Array({ tree, stone }), PackedVector2Array({ Vector2() }));
		sprites->set_sprite_positions(PackedInt32Array({ tree, 99 }), PackedVector2Array({ Vector2(), Vector2() }));
		sprites->set_sprite_positions(PackedInt32Array({ tree, stone }), PackedVector2Array({ Vector2(), Vector2(NAN, 0) }));
	}
	SUBCASE("An unknown sprite") {
		sprites->remove_sprite(99);
		sprites->set_sprite_position(99, Vector2());
		sprites->set_sprite_entry(99, 0);
		sprites->set_sprite_animation(99, "walk");
		sprites->set_sprite_flip_h(99, true);
		sprites->set_sprite_flip_v(99, true);
		sprites->set_sprite_modulate(99, Color());
		CHECK(sprites->get_sprite_position(99) == Vector2());
		CHECK(sprites->get_sprite_entry(99) == -1);
		CHECK(sprites->get_sprite_animation(99) == StringName());
		CHECK(sprites->get_sprite_start_time(99) == 0.0);
		CHECK(sprites->get_sprite_animation_speed(99) == 1.0f);
		CHECK(sprites->get_sprite_modulate(99) == Color(1, 1, 1, 1));
		CHECK_FALSE(sprites->is_sprite_flipped_h(99));
		CHECK_FALSE(sprites->is_sprite_flipped_v(99));
		CHECK_FALSE(sprites->has_sprite(-1));
	}
	ERR_PRINT_ON;

	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	CHECK(sprites->get_sprite_ids() == PackedInt32Array({ tree, stone }));
	CHECK(sprites->get_sprite_position(tree) == Vector2(1, 2));
	CHECK(sprites->get_sprite_entry(tree) == 3);
	CHECK(sprites->get_sprite_animation(tree) == StringName("sway"));
	CHECK(sprites->get_sprite_start_time(tree) == 0.5);
	CHECK(sprites->get_sprite_animation_speed(tree) == 1.0f);
	CHECK(sprites->get_sprite_position(stone) == Vector2(5, 6));
	SIGNAL_UNWATCH(sprites.ptr(), CoreStringName(changed));
}

} // namespace TestPlacedSprites
