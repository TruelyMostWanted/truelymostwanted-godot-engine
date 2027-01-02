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

#include "core/core_bind.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/main/node.h"
#include "scene/resources/2d/placed_sprites.h"
#include "scene/resources/2d/sprite_pages.h"
#include "scene/resources/packed_scene.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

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

static void check_same(const Ref<PlacedSprites> &p_a, const Ref<PlacedSprites> &p_b) {
	REQUIRE(p_a->get_sprite_ids() == p_b->get_sprite_ids());
	for (const int id : p_a->get_sprite_ids()) {
		CHECK(p_a->get_sprite_position(id) == p_b->get_sprite_position(id));
		CHECK(p_a->get_sprite_entry(id) == p_b->get_sprite_entry(id));
		CHECK(p_a->get_sprite_animation(id) == p_b->get_sprite_animation(id));
		CHECK(p_a->get_sprite_start_time(id) == p_b->get_sprite_start_time(id));
		CHECK(p_a->get_sprite_animation_speed(id) == p_b->get_sprite_animation_speed(id));
		CHECK(p_a->is_sprite_flipped_h(id) == p_b->is_sprite_flipped_h(id));
		CHECK(p_a->is_sprite_flipped_v(id) == p_b->is_sprite_flipped_v(id));
		CHECK(p_a->get_sprite_modulate(id) == p_b->get_sprite_modulate(id));
	}
}

static const char *EXAMPLE = "AQADAAAAAQAEAHdhbGsCAAAAAAAAAAAAoEMAAEhDAAAAAAAAAAAAAAAA////////AAAAgD8CAAAAAECwQwAAWEMBAAAAmpmZmZmZ2b+A/4D/AAABAAAAPw==";

TEST_CASE("[SceneTree][PlacedSprites] The bytes of the documented example give its two sprites") {
	const PackedByteArray data = CoreBind::Marshalls::get_singleton()->base64_to_raw(EXAMPLE);
	Ref<PlacedSprites> sprites = make_sprites();
	sprites->set_sprite_data(data);
	REQUIRE(sprites->get_sprite_ids() == PackedInt32Array({ 0, 2 }));

	CHECK(sprites->get_sprite_position(0) == Vector2(320, 200));
	CHECK(sprites->get_sprite_entry(0) == 0);
	CHECK(sprites->get_sprite_animation(0) == StringName());
	CHECK(sprites->get_sprite_start_time(0) == 0.0);
	CHECK(sprites->get_sprite_animation_speed(0) == 1.0f);
	CHECK_FALSE(sprites->is_sprite_flipped_h(0));
	CHECK(sprites->get_sprite_modulate(0) == Color(1, 1, 1, 1));

	CHECK(sprites->get_sprite_position(2) == Vector2(352.5, 216));
	CHECK(sprites->get_sprite_entry(2) == 1);
	CHECK(sprites->get_sprite_animation(2) == StringName("walk"));
	CHECK(sprites->get_sprite_start_time(2) == -0.4);
	CHECK(sprites->get_sprite_animation_speed(2) == 0.5f);
	CHECK(sprites->is_sprite_flipped_h(2));
	CHECK_FALSE(sprites->is_sprite_flipped_v(2));
	CHECK(sprites->get_sprite_modulate(2) == Color::hex(0x80ff80ff));

	CHECK(sprites->get_sprite_data() == data);
	CHECK(sprites->add_sprite(Vector2(), 0) == 3);
}

TEST_CASE("[SceneTree][PlacedSprites] Saving and loading keeps every sprite and never gives a number again") {
	Ref<PlacedSprites> sprites = make_sprites();
	CHECK(sprites->get_sprite_data().is_empty());
	sprites->add_sprite(Vector2(1.25, -7), 3);
	sprites->add_sprite(Vector2(100000, 2), 0, String(U"läuft"), 86400.123456);
	sprites->add_sprite(Vector2(3, 3), 1, "removed");
	sprites->add_sprite(Vector2(4, 4), 2, "idle", -2);
	sprites->set_sprite_animation_speed(1, 0, 0.75);
	sprites->set_sprite_flip_v(3, true);
	sprites->set_sprite_modulate(0, Color::hex(0x10203040));
	const int last = sprites->add_sprite(Vector2(5, 5), 2);
	sprites->remove_sprite(last);
	sprites->remove_sprite(2);

	for (const String extension : { "tres", "res" }) {
		const String path = TestUtils::get_temp_path("placed_sprites." + extension);
		REQUIRE(ResourceSaver::save(sprites, path) == OK);
		Ref<PlacedSprites> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->is_local_to_scene());
		check_same(sprites, loaded);
		CHECK(loaded->get_sprite_data() == sprites->get_sprite_data());
		CHECK(loaded->add_sprite(Vector2(), 0) == last + 1);
	}

	// An empty list still knows its next number, and an older save game does not lower it.
	const PackedByteArray saved = sprites->get_sprite_data();
	const int added = sprites->add_sprite(Vector2(), 0);
	sprites->set_sprite_data(saved);
	CHECK(sprites->add_sprite(Vector2(), 0) == added + 1);
	sprites->set_sprite_data(PackedByteArray());
	CHECK(sprites->get_sprite_count() == 0);
	Ref<PlacedSprites> copy = make_sprites();
	copy->set_sprite_data(sprites->get_sprite_data());
	CHECK(copy->add_sprite(Vector2(), 0) == added + 2);
}

TEST_CASE("[PlacedSprites] Sprites of a file in another order give the same bytes") {
	Ref<PlacedSprites> sprites = make_sprites();
	for (int i = 0; i < 100; i++) {
		sprites->add_sprite(Vector2(i, -i), i % 3, i % 2 ? "walk" : "idle", i * 0.5);
	}
	for (int i = 20; i < 90; i++) {
		if (i != 50) {
			sprites->remove_sprite(i);
		}
	}
	const PackedByteArray data = sprites->get_sprite_data();
	const int count = sprites->get_sprite_count();
	REQUIRE(count == 31);

	PackedByteArray turned = data;
	const int64_t first = data.size() - count * 35;
	for (int i = 0; i < count; i++) {
		memcpy(turned.ptrw() + first + i * 35, data.ptr() + first + (count - 1 - i) * 35, 35);
	}
	CHECK(turned != data);
	Ref<PlacedSprites> loaded = make_sprites();
	loaded->set_sprite_data(turned);
	check_same(sprites, loaded);
	CHECK(loaded->get_sprite_data() == data);
	CHECK(loaded->add_sprite(Vector2(), 0) == 100);
}

TEST_CASE("[PlacedSprites] The pages of the sprites find every number and forget removed ones") {
	SpritePages<int32_t> pages;
	constexpr int32_t HIGHEST = INT32_MAX - 1;
	CHECK(pages.find(0) == nullptr);
	pages.add(HIGHEST) = 2;
	pages.add(5) = 1;
	CHECK(pages.size() == 2);
	CHECK(pages.get_entry_count() == 2); // Nothing for the numbers between them.
	CHECK(pages.find(-1) == nullptr);
	CHECK(pages.find(4) == nullptr);
	CHECK(pages.find(1000) == nullptr);
	CHECK(pages.find(INT32_MAX) == nullptr);
	REQUIRE(pages.find(5));
	CHECK(*pages.find(5) == 1);
	REQUIRE(pages.find(HIGHEST));
	CHECK(*pages.find(HIGHEST) == 2);
	pages.remove(6); // Not there.
	pages.remove(HIGHEST);
	pages.remove(5);
	CHECK(pages.is_empty());
	CHECK(pages.get_entry_count() == 0);

	// One old sprite stays, many others come and go.
	pages.add(0) = 0;
	for (int i = 1; i <= 2000; i++) {
		pages.add(i) = i;
		if (i > 100) {
			pages.remove(i - 100);
		}
	}
	CHECK(pages.size() == 101);
	CHECK(pages.get_entry_count() <= 20);
	CHECK(pages.find(1900) == nullptr);
	CHECK(pages.find(2001) == nullptr);

	// Back again in the middle, then the walk is in order.
	pages.add(1000) = 1000;
	pages.add(500) = 500;
	LocalVector<int32_t> expected = { 0, 500, 1000 };
	for (int i = 1901; i <= 2000; i++) {
		expected.push_back(i);
	}
	uint32_t seen = 0;
	for (const SpritePages<int32_t>::Item item : pages) {
		REQUIRE(seen < expected.size());
		CHECK(item.sprite == expected[seen]);
		CHECK(item.value == item.sprite);
		REQUIRE(pages.find(item.sprite));
		CHECK(pages.find(item.sprite) == &item.value);
		seen++;
	}
	CHECK(seen == expected.size());
}

TEST_CASE("[SceneTree][PlacedSprites] Broken data gives an error and changes nothing") {
	const PackedByteArray data = CoreBind::Marshalls::get_singleton()->base64_to_raw(EXAMPLE);
	Ref<PlacedSprites> sprites = make_sprites();
	const int tree = sprites->add_sprite(Vector2(1, 2), 3, "sway");
	const PackedByteArray before = sprites->get_sprite_data();
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(sprites.ptr(), CoreStringName(changed));

	ERR_PRINT_OFF;
	for (int64_t size = 1; size < data.size(); size++) {
		sprites->set_sprite_data(data.slice(0, size));
	}
	PackedByteArray broken = data;
	broken.push_back(0);
	sprites->set_sprite_data(broken); // Too long.
	broken = data;
	broken.set(0, 2);
	sprites->set_sprite_data(broken); // Unknown format.
	const int64_t first = data.size() - 2 * 35;
	broken = data;
	encode_uint32(2, broken.ptrw() + first);
	sprites->set_sprite_data(broken); // The same number twice.
	broken = data;
	encode_float(NAN, broken.ptrw() + first + 4);
	sprites->set_sprite_data(broken); // A wrong position.
	broken = data;
	encode_uint16(1, broken.ptrw() + first + 28);
	sprites->set_sprite_data(broken); // An unknown animation.
	ERR_PRINT_ON;

	MessageQueue::get_singleton()->flush();
	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	CHECK(sprites->get_sprite_count() == 1);
	CHECK(sprites->get_sprite_animation(tree) == StringName("sway"));
	CHECK(sprites->get_sprite_data() == before);
	SIGNAL_UNWATCH(sprites.ptr(), CoreStringName(changed));
}

TEST_CASE("[SceneTree][PlacedSprites] Every started scene has its own copy") {
	Ref<PlacedSprites> sprites = make_sprites();
	const int tree = sprites->add_sprite(Vector2(1, 2), 0);
	Node *root = memnew(Node);
	root->set_meta("sprites", sprites);
	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(root) == OK);
	memdelete(root);

	Node *first = scene->instantiate();
	Node *second = scene->instantiate();
	Ref<PlacedSprites> of_first = first->get_meta("sprites");
	Ref<PlacedSprites> of_second = second->get_meta("sprites");
	REQUIRE(of_first.is_valid());
	REQUIRE(of_second.is_valid());
	CHECK(of_first != of_second);
	of_first->remove_sprite(tree);
	CHECK(of_second->has_sprite(tree));
	CHECK(sprites->has_sprite(tree));
	memdelete(first);
	memdelete(second);
}

} // namespace TestPlacedSprites
