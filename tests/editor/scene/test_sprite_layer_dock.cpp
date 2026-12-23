/**************************************************************************/
/*  test_sprite_layer_dock.cpp                                            */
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

TEST_FORCE_LINK(test_sprite_layer_dock)

#ifdef TOOLS_ENABLED

#include "editor/scene/2d/sprite_layer_dock.h"
#include "editor/scene/2d/sprite_layer_editor_plugin.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/sprite_sheet.h"

namespace TestSpriteLayerDock {

static Ref<SpriteFrames> _make_frames(int p_count) {
	Ref<SpriteFrames> frames;
	frames.instantiate();
	frames->set_animation_speed("default", 10);
	for (int i = 0; i < p_count; i++) {
		frames->add_frame("default", Ref<Texture2D>());
	}
	return frames;
}

TEST_CASE("[SpriteLayer][Editor] What is dropped into the dock becomes entries") {
	Ref<GradientTexture2D> image;
	image.instantiate();
	image->set_name("oak");
	Vector<Ref<SpriteSetEntry>> entries = SpriteLayerDock::create_entries(image);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0]->get_name() == "oak");
	CHECK(entries[0]->get_texture() == image);

	const Ref<SpriteFrames> frames = _make_frames(2);
	frames->set_name("soldier");
	entries = SpriteLayerDock::create_entries(frames);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0]->get_name() == "soldier");
	CHECK(entries[0]->get_sprite_frames() == frames);
	CHECK(entries[0]->get_texture().is_null());

	Ref<SpriteSheet> sheet;
	sheet.instantiate();
	sheet->set_texture(image);
	CHECK(SpriteLayerDock::create_entries(sheet).is_empty());
	sheet->set_region("pine", Rect2i(0, 0, 8, 8));
	sheet->set_region("stone", Rect2i(8, 0, 8, 8));
	entries = SpriteLayerDock::create_entries(sheet);
	REQUIRE(entries.size() == 2);
	for (const Ref<SpriteSetEntry> &entry : entries) {
		CHECK(sheet->has_region(entry->get_name()));
		CHECK(entry->get_texture() == sheet->get_region_texture(entry->get_name()));
	}

	Ref<Resource> other;
	other.instantiate();
	CHECK(SpriteLayerDock::create_entries(other).is_empty());
	CHECK(SpriteLayerDock::create_entries(Ref<Resource>()).is_empty());
}

TEST_CASE("[SpriteLayer][Editor] The dock knows sprites that are saved in another scene") {
	const String base = "res://base_level.tscn";
	CHECK(SpriteLayerDock::get_foreign_scene(base + "::PlacedSprites_1", "res://level.tscn") == base);
	CHECK(SpriteLayerDock::get_foreign_scene(base + "::PlacedSprites_1", base).is_empty());
	CHECK(SpriteLayerDock::get_foreign_scene("res://trees.tres", "res://level.tscn").is_empty());
	CHECK(SpriteLayerDock::get_foreign_scene("", "res://level.tscn").is_empty());
}

TEST_CASE("[SpriteLayer][Editor] The dock counts the layers that share their sprites") {
	Ref<PlacedSprites> shared;
	shared.instantiate();
	Node *root = memnew(Node);
	SpriteLayer *first = memnew(SpriteLayer);
	SpriteLayer *second = memnew(SpriteLayer);
	SpriteLayer *third = memnew(SpriteLayer);
	root->add_child(first);
	first->add_child(second);
	root->add_child(third);
	first->set_placed_sprites(shared);
	second->set_placed_sprites(shared);
	CHECK(SpriteLayerDock::count_layers(root, shared) == 2);
	memdelete(root);
}

TEST_CASE("[SpriteLayer][Editor] The dock plays every animation as a loop") {
	const Ref<SpriteFrames> frames = _make_frames(3);
	frames->set_animation_loop_mode("default", SpriteFrames::LOOP_NONE);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.05) == 0);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.25) == 2);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.35) == 0);

	frames->set_animation_loop_mode("default", SpriteFrames::LOOP_PINGPONG);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.25) == 2);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.35) == 1);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 0.45) == 0);

	frames->set_animation_speed("default", 0);
	CHECK(SpriteLayerDock::get_frame_at(frames, "default", 5) == 0);
	CHECK(SpriteLayerDock::get_frame_at(_make_frames(0), "default", 5) == 0);
}

TEST_CASE("[SpriteLayer][Editor] The feet of a sprite snap to the grid") {
	CHECK(SpriteLayerEditorPlugin::snap_position(Vector2(23, -9), 16) == Vector2(16, -16));
	CHECK(SpriteLayerEditorPlugin::snap_position(Vector2(25, 7), 16) == Vector2(32, 0));
	CHECK(SpriteLayerEditorPlugin::snap_position(Vector2(2.6, -1.2), 0) == Vector2(3, -1));
}

TEST_CASE("[SpriteLayer][Editor] A copy has everything of its sprite and a number of its own") {
	Ref<PlacedSprites> sprites;
	sprites.instantiate();
	const int plain = sprites->add_sprite(Vector2(1, 2), 0);
	const int rich = sprites->add_sprite(Vector2(10, 20), 3, "run", -1.5);
	sprites->set_sprite_animation_speed(rich, 2, -1.5);
	sprites->set_sprite_flip_h(rich, true);
	sprites->set_sprite_modulate(rich, Color(1, 0, 0));
	const PackedByteArray before = sprites->get_sprite_data();

	const PackedInt32Array copies = SpriteLayerEditorPlugin::duplicate_sprites(sprites, { plain, rich }, Vector2(16, 16));
	REQUIRE(copies.size() == 2);
	CHECK(sprites->get_sprite_count() == 4);
	CHECK(copies[0] != plain);
	CHECK(copies[1] != rich);
	CHECK(sprites->get_sprite_position(copies[0]) == Vector2(17, 18));
	CHECK(sprites->get_sprite_position(copies[1]) == Vector2(26, 36));
	CHECK(sprites->get_sprite_entry(copies[1]) == 3);
	CHECK(sprites->get_sprite_animation(copies[1]) == StringName("run"));
	CHECK(sprites->get_sprite_start_time(copies[1]) == doctest::Approx(-1.5));
	CHECK(sprites->get_sprite_animation_speed(copies[1]) == doctest::Approx(2));
	CHECK(sprites->is_sprite_flipped_h(copies[1]));
	CHECK_FALSE(sprites->is_sprite_flipped_v(copies[1]));
	CHECK(sprites->get_sprite_modulate(copies[1]) == Color(1, 0, 0));
	CHECK_FALSE(sprites->is_sprite_flipped_h(copies[0]));

	// The undo step: the old bytes bring back exactly the sprites from before.
	sprites->set_sprite_data(before);
	CHECK(sprites->get_sprite_count() == 2);
	CHECK(sprites->has_sprite(rich));
	CHECK_FALSE(sprites->has_sprite(copies[1]));
}

} // namespace TestSpriteLayerDock

#endif // TOOLS_ENABLED
