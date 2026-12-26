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

#include "core/object/message_queue.h"
#include "editor/scene/2d/sprite_layer_dock.h"
#include "editor/scene/2d/sprite_layer_editor_plugin.h"
#include "editor/scene/2d/sprite_set_entry_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/sprite_sheet.h"
#include "scene/resources/style_box.h"
#include "scene/resources/theme.h"

#include "modules/modules_enabled.gen.h" // For freetype.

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

TEST_CASE("[SpriteLayer][Editor] The length of an animation is one turn in seconds") {
	const Ref<SpriteFrames> frames = _make_frames(3);
	CHECK(SpriteLayerDock::get_animation_length(frames, "default") == doctest::Approx(0.3));
	frames->set_animation_loop_mode("default", SpriteFrames::LOOP_PINGPONG);
	CHECK(SpriteLayerDock::get_animation_length(frames, "default") == doctest::Approx(0.4));
	CHECK(SpriteLayerDock::get_animation_length(frames, "missing") == 0);
	frames->set_animation_speed("default", 0);
	CHECK(SpriteLayerDock::get_animation_length(frames, "default") == 0);
	CHECK(SpriteLayerDock::get_animation_length(Ref<SpriteFrames>(), "default") == 0);
}

TEST_CASE("[SpriteLayer][Editor] The brush keeps the distance in the whole stroke") {
	RandomPCG random(932);
	for (const real_t snap : { 0, 16 }) {
		ScatterStroke stroke;
		stroke.start(24);
		PackedVector2Array places;
		for (const Vector2 &center : { Vector2(-40, 10), Vector2(0, 10), Vector2(40, 10) }) {
			const PackedVector2Array added = stroke.fill(center, 96, snap, random);
			for (const Vector2 &place : added) {
				CHECK(place == SpriteLayerEditorPlugin::snap_position(place, snap));
				// The snap moves a place by at most half a step on each axis.
				CHECK(place.distance_to(center) <= 96 + MAX(snap, (real_t)1) * 0.75);
			}
			places.append_array(added);
		}
		CHECK(places.size() > 10);
		int too_close = 0;
		for (int i = 0; i < places.size(); i++) {
			for (int j = 0; j < i; j++) {
				too_close += places[i].distance_to(places[j]) < 24;
			}
		}
		CHECK(too_close == 0);
	}

	// One click always places a sprite, also with a distance larger than the brush. The next stroke starts anew.
	ScatterStroke small_stroke;
	small_stroke.start(200);
	CHECK(small_stroke.fill(Vector2(), 10, 0, random).size() == 1);
	CHECK(small_stroke.fill(Vector2(), 10, 0, random).is_empty());
	small_stroke.start(200);
	CHECK(small_stroke.fill(Vector2(), 10, 0, random).size() == 1);
}

TEST_CASE("[SpriteLayer][Editor] The brush mixes the chosen entries and their start times") {
	Ref<SpriteSet> set;
	set.instantiate();
	Ref<SpriteSetEntry> tree;
	tree.instantiate();
	Ref<SpriteSetEntry> soldier;
	soldier.instantiate();
	soldier->set_sprite_frames(_make_frames(4));
	soldier->set_animation("default");
	const int32_t tree_id = set->add_entry(tree);
	const int32_t soldier_id = set->add_entry(soldier);

	PackedVector2Array positions;
	for (int i = 0; i < 200; i++) {
		positions.push_back(Vector2(i, -i));
	}
	Ref<PlacedSprites> sprites;
	sprites.instantiate();
	RandomPCG random(932);
	const PackedInt32Array ids = SpriteLayerEditorPlugin::scatter_sprites(sprites, set, { tree_id, soldier_id }, StringName(), positions, random);
	REQUIRE(ids.size() == 200);
	int trees = 0;
	double earliest = 0;
	double latest = -1;
	for (int i = 0; i < ids.size(); i++) {
		CHECK(sprites->get_sprite_position(ids[i]) == positions[i]);
		const double start_time = sprites->get_sprite_start_time(ids[i]);
		if (sprites->get_sprite_entry(ids[i]) == tree_id) {
			trees++;
			CHECK(start_time == 0);
		} else {
			CHECK(sprites->get_sprite_entry(ids[i]) == soldier_id);
			earliest = MIN(earliest, start_time);
			latest = MAX(latest, start_time);
		}
	}
	// Half of them, with much room for chance.
	CHECK(trees > 50);
	CHECK(trees < 150);
	// The animation lasts 0.4 seconds.
	CHECK(earliest >= -0.4);
	CHECK(earliest < -0.3);
	CHECK(latest <= 0);
	CHECK(latest > -0.1);

	CHECK(SpriteLayerEditorPlugin::scatter_sprites(sprites, set, {}, StringName(), positions, random).is_empty());
	CHECK(sprites->get_sprite_count() == 200);
}

TEST_CASE("[SpriteLayer][Editor] The quadrant grid finds the quadrants in the view") {
	SpriteLayer *layer = memnew(SpriteLayer);
	layer->set_first_quadrant(Rect2(0, 0, 224, 160));
	const Rect2 view = Rect2(-10, 10, 300, 200);
	CHECK(SpriteLayerEditorPlugin::get_quadrants_in_rect(layer, view) == Rect2i(-1, 0, 3, 2));
	layer->set_quadrant_flip_x(true);
	CHECK(SpriteLayerEditorPlugin::get_quadrants_in_rect(layer, view) == Rect2i(-1, 0, 3, 2));
	layer->set_quadrant_flip_x(false);
	layer->set_quadrant_flip_y(true);
	CHECK(SpriteLayerEditorPlugin::get_quadrants_in_rect(layer, view) == Rect2i(-1, -1, 3, 2));
	layer->set_quadrant_flip_y(false);
	layer->set_quadrant_swap_x_and_y_axis(true);
	CHECK(SpriteLayerEditorPlugin::get_quadrants_in_rect(layer, view) == Rect2i(0, -1, 2, 3));
	memdelete(layer);
}

TEST_CASE("[SpriteLayer][Editor] The preview of an entry fits into the Inspector") {
	// Small figures grow in whole steps, large ones shrink as a whole.
	CHECK(SpriteSetEntryPreview::get_zoom(Size2(24, 36), Size2(400, 112)) == 3);
	CHECK(SpriteSetEntryPreview::get_zoom(Size2(24, 60), Size2(400, 112)) == 1);
	CHECK(SpriteSetEntryPreview::get_zoom(Size2(1600, 224), Size2(400, 112)) == doctest::Approx(0.25));
	CHECK(SpriteSetEntryPreview::get_zoom(Size2(), Size2(400, 112)) == 1);

	CHECK(SpriteSetEntryPreview::get_bounds(Ref<SpriteSetEntry>()) == Rect2());
	Ref<SpriteSetEntry> entry;
	entry.instantiate();
	entry->set_size(Vector2(20, 40));
	CHECK(SpriteSetEntryPreview::get_bounds(entry) == Rect2());

	Ref<GradientTexture2D> image;
	image.instantiate();
	entry->set_texture(image);
	entry->set_origin_ratio(Vector2(0.5, 0.9));
	CHECK(SpriteSetEntryPreview::get_bounds(entry) == Rect2(-10, -36, 20, 40));
	// The point where the figure stands stays in the picture.
	entry->set_origin_ratio(Vector2(0.5, 1.5));
	CHECK(SpriteSetEntryPreview::get_bounds(entry) == Rect2(-10, -60, 20, 60));

	// All frames count, not only the first one. Frames without an image do not.
	Ref<GradientTexture2D> wide_image;
	wide_image.instantiate();
	wide_image->set_width(100);
	wide_image->set_height(10);
	const Ref<SpriteFrames> frames = _make_frames(1);
	entry->set_sprite_frames(frames);
	entry->set_animation("default");
	entry->set_size(Vector2());
	entry->set_origin_ratio(Vector2(0, 1));
	CHECK(SpriteSetEntryPreview::get_bounds(entry) == Rect2());
	frames->add_frame("default", image);
	frames->add_frame("default", wide_image);
	CHECK(SpriteSetEntryPreview::get_bounds(entry) == Rect2(0, -64, 100, 64));
}

#ifdef MODULE_FREETYPE_ENABLED
TEST_CASE("[SceneTree][SpriteLayer][Editor] The number line of a missing entry is never cut (#3111)") {
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);

	for (const float scale : { 1.0f, 2.0f }) {
		CAPTURE(scale);
		EditorScale::set_scale(scale);
		// As the editor theme: its font, and margins around every Label.
		Ref<StyleBoxEmpty> label_style;
		label_style.instantiate();
		label_style->set_content_margin_individual(8 * scale, 4 * scale, 8 * scale, 4 * scale);
		Ref<Theme> theme;
		theme.instantiate();
		theme->set_default_font(font);
		theme->set_default_font_size(14 * scale);
		theme->set_stylebox("normal", "Label", label_style);

		SpriteSetEntryTile *tile = memnew(SpriteSetEntryTile);
		tile->set_theme(theme);
		SceneTree::get_singleton()->get_root()->add_child(tile);
		const Label *line = Object::cast_to<Label>(tile->get_child(1));
		REQUIRE(line);
		for (const int count : { 12, 1234 }) {
			CAPTURE(count);
			tile->setup(2, Ref<SpriteSetEntry>(), count);
			MessageQueue::get_singleton()->flush();
			tile->set_size(Size2()); // As narrow as the dock can make it.
			CHECK(line->get_text() == vformat("2, %d sprites", count));
			const float room = line->get_size().width - line->get_theme_stylebox("normal")->get_minimum_size().width;
			CHECK(room >= font->get_string_size(line->get_text(), HORIZONTAL_ALIGNMENT_LEFT, -1, line->get_theme_font_size("font_size")).width);
			CHECK(line->get_position().x + line->get_size().width <= tile->get_size().width);
			if (count == 12) {
				CHECK(tile->get_size().width == doctest::Approx(92 * scale)); // The tile of the MOCKUP.
			}
		}
		memdelete(tile);
	}
	EditorScale::set_scale(1.0);
}
#endif // MODULE_FREETYPE_ENABLED

} // namespace TestSpriteLayerDock

#endif // TOOLS_ENABLED
