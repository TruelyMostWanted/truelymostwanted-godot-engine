/**************************************************************************/
/*  test_sprite_set.cpp                                                   */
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

TEST_FORCE_LINK(test_sprite_set)

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/resources/2d/sprite_set.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestSpriteSet {

static Ref<SpriteSetEntry> make_entry(const String &p_name) {
	Ref<SpriteSetEntry> entry;
	entry.instantiate();
	entry->set_name(p_name);
	return entry;
}

static Ref<PlaceholderTexture2D> make_texture(const Size2 &p_size) {
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(p_size);
	return texture;
}

static Array emissions(int p_count) {
	Array ret;
	for (int i = 0; i < p_count; i++) {
		ret.push_back(Array());
	}
	return ret;
}

TEST_CASE("[SceneTree][SpriteSet] An entry has its own size, standing point, sort point and material") {
	Ref<SpriteSetEntry> tree = make_entry("tree");
	CHECK(tree->get_size() == Vector2(0, 0));
	CHECK(tree->get_origin_ratio() == Vector2(0.5, 1));
	CHECK(tree->get_y_sort_origin() == 0);
	CHECK(tree->get_material().is_null());
	CHECK(tree->get_animation() == StringName("default"));

	Ref<CanvasItemMaterial> material;
	material.instantiate();
	Ref<SpriteSetEntry> mouse = make_entry("mouse");
	mouse->set_size(Vector2(8, 4));
	mouse->set_origin_ratio(Vector2(0, 0.5));
	mouse->set_y_sort_origin(-3);
	mouse->set_material(material);

	Ref<SpriteSet> set;
	set.instantiate();
	const int tree_id = set->add_entry(tree);
	const int mouse_id = set->add_entry(mouse);
	CHECK(set->get_entry(tree_id)->get_size() == Vector2(0, 0));
	CHECK(set->get_entry(mouse_id)->get_size() == Vector2(8, 4));
	CHECK(set->get_entry(mouse_id)->get_origin_ratio() == Vector2(0, 0.5));
	CHECK(set->get_entry(mouse_id)->get_y_sort_origin() == -3);
	CHECK(set->get_entry(mouse_id)->get_material() == material);

	// The size of the image counts where the entry has none, and the origin is rounded to whole pixels.
	const Ref<Texture2D> texture = make_texture(Size2(33, 48));
	CHECK(tree->get_texture_rect(texture) == Rect2(-17, -48, 33, 48));
	CHECK(mouse->get_texture_rect(texture) == Rect2(0, -2, 8, 4));
}

TEST_CASE("[SceneTree][SpriteSet] The Inspector lists the properties of an entry in the planned order") {
	List<PropertyInfo> properties;
	ClassDB::get_property_list(SpriteSetEntry::get_class_static(), &properties, true);
	Vector<String> names;
	for (const PropertyInfo &property : properties) {
		if (property.usage & PROPERTY_USAGE_EDITOR) {
			names.push_back(property.name);
		}
	}
	CHECK(String(", ").join(names) == "texture, sprite_frames, animation, size, origin_ratio, y_sort_origin, material");
}

TEST_CASE("[SceneTree][SpriteSet] An unknown animation falls back to the one of the entry, then to the first one") {
	const Ref<Texture2D> walk = make_texture(Size2(4, 4));
	const Ref<Texture2D> idle = make_texture(Size2(5, 5));
	Ref<SpriteFrames> frames;
	frames.instantiate();
	frames->remove_animation("default");
	frames->add_animation("walk");
	frames->add_frame("walk", walk);
	frames->add_animation("idle");
	frames->add_frame("idle", idle);

	Ref<SpriteSetEntry> soldier = make_entry("soldier");
	soldier->set_texture(make_texture(Size2(6, 6)));
	soldier->set_sprite_frames(frames);
	soldier->set_animation("walk");
	CHECK(soldier->resolve_animation("idle") == StringName("idle"));
	CHECK(soldier->resolve_animation("swim") == StringName("walk"));
	CHECK(soldier->get_first_texture() == walk);

	soldier->set_animation("missing");
	CHECK(soldier->get_animation() == StringName("missing"));
	CHECK(soldier->resolve_animation() == StringName("idle"));
	CHECK(soldier->get_first_texture() == idle);
}

TEST_CASE("[SceneTree][SpriteSet] Changes of an entry, its image and its animations reach the list") {
	Ref<PlaceholderTexture2D> image = make_texture(Size2(4, 4));
	Ref<AtlasTexture> part;
	part.instantiate();
	part->set_atlas(image);
	Ref<SpriteFrames> frames;
	frames.instantiate();

	Ref<SpriteSetEntry> entry = make_entry("tree");
	Ref<SpriteSet> set;
	set.instantiate();
	const int id = set->add_entry(entry);
	const int second_id = set->add_entry(entry); // The same entry under two numbers.

	entry->set_texture(part);
	entry->set_sprite_frames(frames);
	SIGNAL_WATCH(entry.ptr(), CoreStringName(changed));
	SIGNAL_WATCH(set.ptr(), CoreStringName(changed));

	uint64_t version = set->get_version();
	part->set_region(Rect2(0, 0, 2, 2));
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	CHECK(set->get_entries_changed_since(version).size() == 2);

	frames->add_frame("default", image);
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	frames->set_animation_speed("default", 12.0);
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	frames->set_animation_loop_mode("default", SpriteFrames::LOOP_NONE);
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	frames->add_animation("walk");
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	frames->rename_animation("walk", "run");
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));
	frames->remove_animation("run");
	SIGNAL_CHECK(CoreStringName(changed), emissions(3));

	// A removed number is let go, the other one still follows.
	set->remove_entry(second_id);
	SIGNAL_DISCARD(CoreStringName(changed));
	version = set->get_version();
	entry->set_y_sort_origin(2);
	SIGNAL_CHECK(CoreStringName(changed), emissions(2));
	const LocalVector<int32_t> touched = set->get_entries_changed_since(version);
	REQUIRE(touched.size() == 1);
	CHECK(touched[0] == id);

	// Neither an old image nor a removed entry is followed.
	entry->set_texture(Ref<Texture2D>());
	set->remove_entry(id);
	SIGNAL_DISCARD(CoreStringName(changed));
	part->set_region(Rect2(0, 0, 3, 3));
	SIGNAL_CHECK_FALSE(CoreStringName(changed));

	SIGNAL_UNWATCH(entry.ptr(), CoreStringName(changed));
	SIGNAL_UNWATCH(set.ptr(), CoreStringName(changed));
}

TEST_CASE("[SceneTree][SpriteSet] A removed number is not given again, also after saving and loading") {
	Ref<SpriteSet> set;
	set.instantiate();
	CHECK(set->add_entry(make_entry("tree")) == 0);
	CHECK(set->add_entry(make_entry("stone")) == 1);
	CHECK(set->add_entry(make_entry("bush")) == 2);
	set->remove_entry(2);

	for (const String extension : { "tres", "res" }) {
		const String path = TestUtils::get_temp_path("sprite_set." + extension);
		REQUIRE(ResourceSaver::save(set, path) == OK);
		Ref<SpriteSet> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_entry_ids() == PackedInt32Array({ 0, 1 }));
		CHECK(loaded->get_entry(0)->get_name() == "tree");
		CHECK(loaded->get_entry(1)->get_name() == "stone");
		CHECK(loaded->add_entry(make_entry("house")) == 3);
		CHECK_FALSE(loaded->has_entry(2));
		// The old number comes back only when it is asked for.
		CHECK(loaded->add_entry(make_entry("bush"), 2) == 2);
		CHECK(loaded->get_entry_ids() == PackedInt32Array({ 0, 1, 2, 3 }));
	}
}

TEST_CASE("[SceneTree][SpriteSet] The next number is hidden, and a missing or too small one is repaired") {
	Ref<SpriteSet> set;
	set.instantiate();
	List<PropertyInfo> properties;
	set->get_property_list(&properties);
	bool found = false;
	for (const PropertyInfo &property : properties) {
		if (property.name == "next_id") {
			found = true;
			CHECK((property.usage & PROPERTY_USAGE_STORAGE) != 0);
			CHECK((property.usage & PROPERTY_USAGE_EDITOR) == 0);
		}
	}
	CHECK(found);

	TypedDictionary<int, SpriteSetEntry> entries;
	entries[7] = make_entry("tree");
	set->set("next_id", 3);
	set->set_entries(entries);
	CHECK(int(set->get("next_id")) == 8);
	set->set("next_id", 2);
	CHECK(set->add_entry(make_entry("stone")) == 8);
}

TEST_CASE("[SceneTree][SpriteSet] Entries are found by name, the lower number first") {
	Ref<SpriteSet> set;
	set.instantiate();
	set->add_entry(make_entry("tree"), 5);
	set->add_entry(make_entry("tree"), 2);
	CHECK(set->find_entry("tree") == 2);
	CHECK(set->find_entry("unknown") == -1);
	CHECK(set->get_entry(9).is_null());
	CHECK_FALSE(set->has_entry(-1));

	// The getter returns a copy.
	TypedDictionary<int, SpriteSetEntry> entries = set->get_entries();
	entries.erase(2);
	CHECK(set->has_entry(2));
	set->set_entries(entries);
	CHECK(set->get_entry_ids() == PackedInt32Array({ 5 }));
}

TEST_CASE("[SceneTree][SpriteSet] Wrong input of the list gives an error and changes nothing") {
	Ref<SpriteSet> set;
	set.instantiate();
	const Ref<SpriteSetEntry> tree = make_entry("tree");
	CHECK(set->add_entry(tree) == 0);
	SIGNAL_WATCH(set.ptr(), CoreStringName(changed));

	TypedDictionary<int, SpriteSetEntry> negative;
	negative[1] = make_entry("stone");
	negative[-1] = make_entry("bush");
	TypedDictionary<int, SpriteSetEntry> empty;
	empty[1] = Ref<SpriteSetEntry>();

	ERR_PRINT_OFF;
	CHECK(set->add_entry(Ref<SpriteSetEntry>()) == -1);
	CHECK(set->add_entry(make_entry("stone"), 0) == -1);
	CHECK(set->add_entry(make_entry("stone"), -2) == -1);
	set->remove_entry(4);
	set->set_entries(negative);
	set->set_entries(empty);
	ERR_PRINT_ON;

	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	CHECK(set->get_entry_ids() == PackedInt32Array({ 0 }));
	CHECK(set->get_entry(0) == tree);
	SIGNAL_UNWATCH(set.ptr(), CoreStringName(changed));
}

TEST_CASE("[SceneTree][SpriteSet] Wrong input of an entry gives an error and changes nothing") {
	Ref<SpriteSetEntry> entry = make_entry("tree");
	entry->set_size(Vector2(3, 4));
	entry->set_origin_ratio(Vector2(-1, 2)); // Outside 0 to 1 is allowed.
	SIGNAL_WATCH(entry.ptr(), CoreStringName(changed));

	ERR_PRINT_OFF;
	entry->set_size(Vector2(-1, 4));
	entry->set_size(Vector2(NAN, 4));
	entry->set_size(Vector2(3, INFINITY));
	entry->set_origin_ratio(Vector2(NAN, 1));
	entry->set_origin_ratio(Vector2(0, -INFINITY));
	ERR_PRINT_ON;

	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	CHECK(entry->get_size() == Vector2(3, 4));
	CHECK(entry->get_origin_ratio() == Vector2(-1, 2));
	SIGNAL_UNWATCH(entry.ptr(), CoreStringName(changed));
}

} // namespace TestSpriteSet
