/**************************************************************************/
/*  test_paint_picture.cpp                                                */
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

TEST_FORCE_LINK(test_paint_picture)

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_defs.h"
#include "scene/resources/paint_layer.h"
#include "scene/resources/paint_picture.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestPaintPicture {

static Ref<PaintLayer> _make_layer(int p_width, int p_height, const Color &p_color) {
	Ref<Image> image = Image::create_empty(p_width, p_height, false, Image::FORMAT_RGBA8);
	image->fill(p_color);
	Ref<PaintLayer> layer;
	layer.instantiate();
	layer->set_image(image);
	return layer;
}

// The picture of the guide: Shield at the bottom, then Star, then Scratches.
static Ref<PaintPicture> _make_shield() {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(4, 4), Color(0, 0, 1));
	picture->get_layer(0)->set_name("Shield");
	picture->add_layer()->set_name("Star");
	Ref<PaintLayer> scratches = picture->add_layer(_make_layer(4, 4, Color(1, 0, 0)));
	scratches->set_name("Scratches");
	scratches->set_opacity(0.75);
	return picture;
}

static String _get_names(const Ref<PaintPicture> &p_picture) {
	PackedStringArray names;
	for (int i = 0; i < p_picture->get_layer_count(); i++) {
		names.push_back(p_picture->get_layer(i)->get_name());
	}
	return String(",").join(names);
}

// What SIGNAL_CHECK expects for one emission.
static Array _one_emission() {
	Array result;
	result.push_back(Array());
	return result;
}

// What SIGNAL_CHECK expects for one emission of region_changed.
static Array _one_region(const Rect2i &p_region) {
	Array arguments;
	arguments.push_back(p_region);
	Array result;
	result.push_back(arguments);
	return result;
}

static uint32_t _get_rgba(const Ref<Image> &p_image, int p_x, int p_y) {
	return p_image->get_pixel(p_x, p_y).to_rgba32();
}

TEST_CASE("[PaintPicture] REQ-17: create gives one layer filled with the color") {
	const Color steel_blue = Color::from_rgba8(70, 130, 180);
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(512, 512), steel_blue);
	REQUIRE(picture.is_valid());
	CHECK(picture->get_size() == Vector2i(512, 512));
	REQUIRE(picture->get_layer_count() == 1);
	const Ref<Image> image = picture->get_layer(0)->get_image();
	CHECK(image->get_format() == Image::FORMAT_RGBA8);
	CHECK(image->get_size() == Vector2i(512, 512));
	CHECK(image->get_pixel(0, 0).is_equal_approx(steel_blue));
	CHECK(image->get_pixel(511, 511).is_equal_approx(steel_blue));

	picture = PaintPicture::create(Vector2i(3, 2));
	REQUIRE(picture.is_valid());
	CHECK(picture->get_size() == Vector2i(3, 2));
	CHECK_MESSAGE(picture->get_layer(0)->get_image()->get_pixel(2, 1) == Color(0, 0, 0, 0), "Without a color, it is transparent.");
}

TEST_CASE("[PaintPicture] REQ-24: a picture made with new() has no size and takes no layer") {
	Ref<PaintPicture> picture;
	picture.instantiate();
	CHECK(picture->get_size() == Vector2i(0, 0));
	CHECK(picture->get_layer_count() == 0);
	ERR_PRINT_OFF;
	CHECK(picture->add_layer().is_null());
	CHECK(picture->add_layer(_make_layer(4, 4, Color(1, 0, 0))).is_null());
	ERR_PRINT_ON;
	CHECK(picture->get_layer_count() == 0);
}

TEST_CASE("[PaintPicture] REQ-25: sides from 1 to 4096 are allowed, all others give null") {
	CHECK(PaintPicture::create(Vector2i(1, 1)).is_valid());
	CHECK(PaintPicture::create(Vector2i(4096, 1)).is_valid());
	CHECK(PaintPicture::create(Vector2i(1, 4096)).is_valid());

	ERR_PRINT_OFF;
	CHECK(PaintPicture::create(Vector2i(0, 4)).is_null());
	CHECK(PaintPicture::create(Vector2i(4, -1)).is_null());
	CHECK(PaintPicture::create(Vector2i(4097, 1)).is_null());
	CHECK(PaintPicture::create(Vector2i(1, 4097)).is_null());
	CHECK(PaintPicture::create(Vector2i(4, 4), Color(Math::NaN, 0, 0)).is_null());
	CHECK(PaintPicture::create(Vector2i(4, 4), Color(0, 0, 0, Math::INF)).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[PaintPicture] REQ-24: create_from_image copies the pixels and cuts float colors to 8 bits") {
	Ref<Image> image = Image::create_empty(3, 2, false, Image::FORMAT_RGBAF);
	image->fill(Color(2, -1, 1, 1));
	Ref<PaintPicture> picture = PaintPicture::create_from_image(image);
	REQUIRE(picture.is_valid());
	CHECK(picture->get_size() == Vector2i(3, 2));
	REQUIRE(picture->get_layer_count() == 1);
	CHECK(picture->get_layer(0)->get_image()->get_format() == Image::FORMAT_RGBA8);
	CHECK(picture->get_layer(0)->get_image()->get_pixel(2, 1) == Color(1, 0, 1, 1));
	CHECK_MESSAGE(image->get_format() == Image::FORMAT_RGBAF, "The given image does not change.");

	Ref<Image> empty;
	empty.instantiate();
	ERR_PRINT_OFF;
	CHECK(PaintPicture::create_from_image(Ref<Image>()).is_null());
	CHECK(PaintPicture::create_from_image(empty).is_null());
	CHECK(PaintPicture::create_from_image(Image::create_empty(4097, 1, false, Image::FORMAT_RGBA8)).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[SceneTree][PaintPicture] REQ-13: add_layer puts a layer on top or at an index") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(4, 4), Color(0, 0, 1));
	picture->get_layer(0)->set_name("Shield");
	SIGNAL_WATCH(picture.ptr(), "layers_changed");

	Ref<PaintLayer> top = picture->add_layer();
	REQUIRE(top.is_valid());
	SIGNAL_CHECK("layers_changed", _one_emission());
	CHECK(picture->get_layer(1) == top);
	CHECK(top->get_image()->get_size() == Vector2i(4, 4));
	CHECK(top->get_image()->get_pixel(3, 3) == Color(0, 0, 0, 0));
	top->set_name("Scratches");
	SIGNAL_CHECK("layers_changed", _one_emission());

	Ref<PaintLayer> star = _make_layer(4, 4, Color(1, 1, 0));
	star->set_name("Star");
	CHECK(picture->add_layer(star, 1) == star);
	SIGNAL_CHECK("layers_changed", _one_emission());
	CHECK(_get_names(picture) == "Shield,Star,Scratches");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-24: a wrong layer or index changes nothing") {
	Ref<PaintPicture> picture = _make_shield();
	SIGNAL_WATCH(picture.ptr(), "layers_changed");
	Ref<PaintLayer> without_pixels;
	without_pixels.instantiate();

	ERR_PRINT_OFF;
	CHECK(picture->add_layer(_make_layer(4, 5, Color(1, 0, 0))).is_null());
	CHECK(picture->add_layer(without_pixels).is_null());
	CHECK(picture->add_layer(picture->get_layer(1)).is_null());
	CHECK(picture->add_layer(Ref<PaintLayer>(), 4).is_null());
	CHECK(picture->add_layer(Ref<PaintLayer>(), -2).is_null());
	CHECK(picture->get_layer(-1).is_null());
	CHECK(picture->get_layer(3).is_null());
	picture->move_layer(-1, 0);
	picture->move_layer(0, 3);
	picture->remove_layer(-1);
	picture->remove_layer(3);
	ERR_PRINT_ON;

	CHECK(_get_names(picture) == "Shield,Star,Scratches");
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-25: the 17th layer is refused") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(2, 2));
	for (int i = 1; i < 16; i++) {
		REQUIRE(picture->add_layer().is_valid());
	}
	CHECK(picture->get_layer_count() == 16);
	SIGNAL_WATCH(picture.ptr(), "layers_changed");
	ERR_PRINT_OFF;
	CHECK(picture->add_layer().is_null());
	ERR_PRINT_ON;
	CHECK(picture->get_layer_count() == 16);
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-13: move_layer and remove_layer change the order") {
	Ref<PaintPicture> picture = _make_shield();
	SIGNAL_WATCH(picture.ptr(), "layers_changed");

	picture->move_layer(0, 2);
	CHECK(_get_names(picture) == "Star,Scratches,Shield");
	SIGNAL_CHECK("layers_changed", _one_emission());
	picture->move_layer(2, 0);
	CHECK(_get_names(picture) == "Shield,Star,Scratches");
	SIGNAL_CHECK("layers_changed", _one_emission());

	const Ref<PaintLayer> star = picture->get_layer(1);
	picture->remove_layer(1);
	CHECK(_get_names(picture) == "Shield,Scratches");
	SIGNAL_CHECK("layers_changed", _one_emission());
	star->set_name("Moon");
	SIGNAL_CHECK_FALSE("layers_changed");

	picture->remove_layer(0);
	SIGNAL_CHECK("layers_changed", _one_emission());
	ERR_PRINT_OFF;
	picture->remove_layer(0);
	ERR_PRINT_ON;
	CHECK_MESSAGE(_get_names(picture) == "Scratches", "The last layer stays.");
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-13: name, visibility and opacity of a layer emit layers_changed") {
	Ref<PaintPicture> picture = _make_shield();
	SIGNAL_WATCH(picture.ptr(), "layers_changed");
	picture->get_layer(1)->set_name("Moon");
	SIGNAL_CHECK("layers_changed", _one_emission());
	picture->get_layer(1)->set_visible(false);
	SIGNAL_CHECK("layers_changed", _one_emission());
	picture->get_layer(0)->set_opacity(0.5);
	SIGNAL_CHECK("layers_changed", _one_emission());
	picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 2, 2), Color(1, 0, 0));
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-2, REQ-22: saved and loaded with all layers") {
	const Ref<PaintPicture> picture = _make_shield();
	const String paths[] = { TestUtils::get_temp_path("paint_picture.tres"), TestUtils::get_temp_path("paint_picture.res") };
	for (const String &path : paths) {
		REQUIRE(ResourceSaver::save(picture, path) == OK);
		Ref<PaintPicture> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_size() == Vector2i(4, 4));
		REQUIRE(_get_names(loaded) == "Shield,Star,Scratches");
		CHECK(loaded->get_layer(2)->get_opacity() == doctest::Approx(0.75));
		for (int i = 0; i < 3; i++) {
			CHECK(loaded->get_layer(i) != picture->get_layer(i));
			CHECK(loaded->get_layer(i)->get_image()->get_data() == picture->get_layer(i)->get_image()->get_data());
		}

		SIGNAL_WATCH(loaded.ptr(), "layers_changed");
		loaded->get_layer(1)->set_visible(false);
		SIGNAL_CHECK("layers_changed", _one_emission());
		SIGNAL_UNWATCH(loaded.ptr(), "layers_changed");
	}
}

TEST_CASE("[SceneTree][PaintPicture] REQ-2: a file with another size is loaded in place") {
	const String paths[] = { TestUtils::get_temp_path("paint_picture_replaced.tres"), TestUtils::get_temp_path("paint_picture_replaced.res") };
	for (const String &path : paths) {
		// The same ids, so the loader uses the old layer objects again.
		Ref<PaintPicture> old_picture = PaintPicture::create(Vector2i(8, 8), Color(1, 0, 0));
		old_picture->get_layer(0)->set_scene_unique_id("lower");
		old_picture->get_layer(0)->set_opacity(0.5);
		old_picture->add_layer()->set_scene_unique_id("upper");
		REQUIRE(ResourceSaver::save(old_picture, path) == OK);
		const Ref<PaintPicture> loaded = ResourceLoader::load(path);
		REQUIRE(loaded.is_valid());
		REQUIRE(loaded->get_size() == Vector2i(8, 8));
		const Ref<PaintLayer> old_upper_layer = loaded->get_layer(1);

		Ref<PaintPicture> new_picture = PaintPicture::create(Vector2i(4, 2), Color(0, 1, 0));
		new_picture->get_layer(0)->set_scene_unique_id("lower");
		REQUIRE(ResourceSaver::save(new_picture, path) == OK);
		const Ref<PaintPicture> loaded_again = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
		CHECK(loaded_again == loaded);
		CHECK(loaded->get_size() == Vector2i(4, 2));
		REQUIRE(loaded->get_layer_count() == 1);
		CHECK_MESSAGE(loaded->get_layer(0)->get_opacity() == 1.0f, "The default value does not stand in the file.");
		CHECK(loaded->get_image()->get_size() == Size2i(4, 2));
		CHECK(loaded->get_image()->get_pixel(3, 1) == Color(0, 1, 0));

		SIGNAL_WATCH(loaded.ptr(), "layers_changed");
		old_upper_layer->set_visible(false);
		SIGNAL_CHECK_FALSE("layers_changed");
		SIGNAL_UNWATCH(loaded.ptr(), "layers_changed");
	}
}

TEST_CASE("[SceneTree][PaintPicture] REQ-2, REQ-24: a hidden layer with a name is loaded in place") {
	const String paths[] = { TestUtils::get_temp_path("paint_picture_named.tres"), TestUtils::get_temp_path("paint_picture_named.res") };
	for (const String &path : paths) {
		Ref<PaintPicture> old_picture = PaintPicture::create(Vector2i(8, 8), Color(1, 0, 0));
		old_picture->get_layer(0)->set_scene_unique_id("lower");
		old_picture->get_layer(0)->set_name("Shield");
		old_picture->get_layer(0)->set_visible(false);
		REQUIRE(ResourceSaver::save(old_picture, path) == OK);
		const Ref<PaintPicture> loaded = ResourceLoader::load(path);
		REQUIRE(loaded.is_valid());
		REQUIRE_FALSE(loaded->get_layer(0)->is_visible());

		Ref<PaintPicture> new_picture = PaintPicture::create(Vector2i(4, 2), Color(0, 1, 0));
		new_picture->get_layer(0)->set_scene_unique_id("lower");
		new_picture->get_layer(0)->set_name("Sun");
		REQUIRE(ResourceSaver::save(new_picture, path) == OK);
		// The name arrives before the pixels.
		ErrorDetector errors;
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE) == loaded);
		CHECK_FALSE(errors.has_error);
		CHECK(_get_names(loaded) == "Sun");
		CHECK(loaded->get_size() == Vector2i(4, 2));
		CHECK(loaded->get_image()->get_pixel(3, 1) == Color(0, 1, 0));
	}
}

TEST_CASE("[SceneTree][PaintPicture] REQ-24: a layer that lost its pixels or its size is not shown") {
	const String path = TestUtils::get_temp_path("paint_layer_of_its_own.tres");
	REQUIRE(ResourceSaver::save(_make_layer(8, 8, Color(1, 0, 0)), path) == OK);
	const Ref<PaintLayer> layer = ResourceLoader::load(path);
	REQUIRE(layer.is_valid());
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(8, 8), Color(0, 0, 1));
	const Vector<uint8_t> blue_pixels = picture->get_image()->get_data();
	picture->add_layer(layer);
	REQUIRE(picture->get_image()->get_data() != blue_pixels);
	SIGNAL_WATCH(picture.ptr(), "region_changed");
	ErrorDetector errors;

	SUBCASE("Smaller") {
		REQUIRE(ResourceSaver::save(_make_layer(2, 2, Color(1, 0, 0)), path) == OK);
		REQUIRE(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE) == layer);
		REQUIRE(layer->get_image()->get_size() == Size2i(2, 2));
		SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 8, 8)));
	}
	SUBCASE("Larger") {
		REQUIRE(ResourceSaver::save(_make_layer(16, 16, Color(1, 0, 0)), path) == OK);
		REQUIRE(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE) == layer);
		SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 8, 8)));
	}
	SUBCASE("Without pixels") {
		layer->reset_state();
		layer->set_visible(false);
		layer->set_visible(true);
		SIGNAL_CHECK_FALSE("region_changed");
	}
	CHECK(picture->get_image()->get_data() == blue_pixels);
	CHECK_FALSE(errors.has_error);
	SIGNAL_UNWATCH(picture.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-24: damaged layers of a file are left out") {
	const String path = TestUtils::get_temp_path("paint_picture_damaged.tres");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(R"([gd_resource type="PaintPicture" format=3]

[sub_resource type="PaintLayer" id="PaintLayer_empty"]
resource_name = "Empty"

[sub_resource type="Image" id="Image_shield"]
data = {
"data": PackedByteArray(255, 0, 0, 255, 0, 255, 0, 255),
"format": "RGBA8",
"height": 1,
"mipmaps": false,
"width": 2
}

[sub_resource type="PaintLayer" id="PaintLayer_shield"]
resource_name = "Shield"
image = SubResource("Image_shield")

[sub_resource type="Image" id="Image_small"]
data = {
"data": PackedByteArray(255, 0, 0, 255),
"format": "RGBA8",
"height": 1,
"mipmaps": false,
"width": 1
}

[sub_resource type="PaintLayer" id="PaintLayer_small"]
resource_name = "Small"
image = SubResource("Image_small")

[resource]
_layers = Array[PaintLayer]([SubResource("PaintLayer_empty"), SubResource("PaintLayer_shield"), SubResource("PaintLayer_small")])
)");
	}
	ERR_PRINT_OFF;
	Ref<PaintPicture> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	ERR_PRINT_ON;
	REQUIRE(loaded.is_valid());
	CHECK(_get_names(loaded) == "Shield");
	CHECK(loaded->get_size() == Vector2i(2, 1));
	REQUIRE(loaded->get_layer_count() == 1);
	CHECK(loaded->get_layer(0)->get_image()->get_pixel(1, 0) == Color(0, 1, 0));
}

TEST_CASE("[PaintPicture] REQ-25: layers of a file beyond the 16th are left out") {
	TypedArray<PaintLayer> layers;
	for (int i = 0; i < 17; i++) {
		layers.push_back(_make_layer(2, 2, Color(1, 0, 0)));
	}
	Ref<PaintPicture> picture;
	picture.instantiate();
	ERR_PRINT_OFF;
	picture->set("_layers", layers);
	ERR_PRINT_ON;
	REQUIRE(picture->get_layer_count() == 16);
	CHECK(picture->get_layer(15) == Ref<PaintLayer>(layers[15]));
}

TEST_CASE("[PaintPicture] REQ-24, REQ-25: missing, repeated and too large layers of _layers are left out") {
	const Ref<PaintLayer> too_wide = _make_layer(4097, 1, Color(1, 0, 0));
	const Ref<PaintLayer> shield = _make_layer(2, 1, Color(0, 1, 0));
	const Ref<PaintLayer> star = _make_layer(2, 1, Color(1, 1, 0));
	TypedArray<PaintLayer> layers;
	layers.push_back(too_wide); // The lowest one, so the next valid layer gives the size.
	layers.push_back(Ref<PaintLayer>());
	layers.push_back(shield);
	layers.push_back(shield);
	layers.push_back(star);

	Ref<PaintPicture> picture;
	picture.instantiate();
	ERR_PRINT_OFF;
	picture->set("_layers", layers);
	ERR_PRINT_ON;
	CHECK(picture->get_size() == Vector2i(2, 1));
	REQUIRE(picture->get_layer_count() == 2);
	CHECK(picture->get_layer(0) == shield);
	CHECK(picture->get_layer(1) == star);
}

TEST_CASE("[SceneTree][PaintPicture] REQ-22: duplicate(true) copies the pixels, also of layers in own files") {
	const String path = TestUtils::get_temp_path("paint_picture_layer.res");
	REQUIRE(ResourceSaver::save(_make_layer(4, 4, Color(1, 1, 0)), path) == OK);
	Ref<PaintLayer> from_file = ResourceLoader::load(path);
	REQUIRE(from_file.is_valid());
	REQUIRE_FALSE(from_file->is_built_in());
	from_file->set_name("From file");

	Ref<PaintPicture> picture = _make_shield();
	REQUIRE(picture->add_layer(from_file) == from_file);
	Ref<PaintPicture> copy = picture->duplicate(true);
	REQUIRE(copy.is_valid());
	CHECK(copy->get_size() == Vector2i(4, 4));
	REQUIRE(_get_names(copy) == "Shield,Star,Scratches,From file");
	CHECK(copy->get_layer(2)->get_opacity() == doctest::Approx(0.75));
	for (int i = 0; i < 4; i++) {
		const PackedByteArray before = picture->get_layer(i)->get_image()->get_data();
		CHECK(copy->get_layer(i) != picture->get_layer(i));
		CHECK(copy->get_layer(i)->get_image()->get_data() == before);
		copy->get_layer(i)->fill_rectangle(Rect2i(0, 0, 4, 4), Color(0, 1, 0));
		CHECK_MESSAGE(picture->get_layer(i)->get_image()->get_data() == before, "Painting on the copy does not change the original.");
	}

	SIGNAL_WATCH(copy.ptr(), "layers_changed");
	from_file->set_visible(false);
	SIGNAL_CHECK_FALSE("layers_changed");
	copy->get_layer(3)->set_visible(false);
	SIGNAL_CHECK("layers_changed", _one_emission());
	SIGNAL_UNWATCH(copy.ptr(), "layers_changed");
}

TEST_CASE("[PaintPicture] REQ-2, REQ-17: get_image mixes the visible layers from bottom to top") {
	Ref<PaintPicture> picture = _make_shield();
	Ref<Image> image = picture->get_image();
	REQUIRE(image.is_valid());
	CHECK(image->get_format() == Image::FORMAT_RGBA8);
	CHECK(image->get_size() == Vector2i(4, 4));
	CHECK_FALSE(image->has_mipmaps());
	CHECK_MESSAGE(_get_rgba(image, 3, 3) == 0xBF0040FF, "Red with 75 % over blue.");

	image->fill(Color(0, 1, 0));
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 3, 3) == 0xBF0040FF, "Each call returns a new copy.");

	picture->move_layer(2, 0);
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 3, 3) == 0x0000FFFF, "Blue covers red.");
	picture->move_layer(0, 2);
	picture->get_layer(2)->set_visible(false);
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 3, 3) == 0x0000FFFF, "A hidden layer is left out.");
	picture->get_layer(0)->set_opacity(0.5);
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 3, 3) == 0x0000FF80, "The opacity counts for the lowest layer too.");
	picture->get_layer(0)->set_visible(false);
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 3, 3) == 0x00000000, "Only the empty layer is left.");
}

TEST_CASE("[PaintPicture] REQ-24: get_image of a picture made with new() is empty") {
	Ref<PaintPicture> picture;
	picture.instantiate();
	REQUIRE(picture->get_image().is_valid());
	CHECK(picture->get_image()->is_empty());
	picture->merge_all_layers();
	CHECK(picture->get_layer_count() == 0);
}

TEST_CASE("[PaintPicture] REQ-26: a region is mixed like the same part of the whole picture") {
	Ref<PaintPicture> picture = _make_shield();
	picture->get_layer(1)->fill_rectangle(Rect2i(1, 0, 2, 3), Color(1, 1, 0, 0.5));
	const Rect2i region = Rect2i(1, 2, 3, 2);
	const Ref<Image> part = picture->get_region_image(region);
	CHECK(part->get_size() == Vector2i(3, 2));
	CHECK(part->get_data() == picture->get_image()->get_region(region)->get_data());
	CHECK_MESSAGE(picture->get_region_image(Rect2i(3, 3, 9, 9))->get_size() == Vector2i(1, 1), "Cut off at the edge.");
	CHECK(picture->get_region_image(Rect2i(4, 4, 2, 2))->is_empty());
}

TEST_CASE("[PaintPicture] REQ-26: a single layer is not copied, but its pixels stay its own") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(4, 4), Color(0, 0, 1));
	const Ref<PaintLayer> layer = picture->get_layer(0);
	const Ref<Image> image = picture->get_image();
	CHECK_MESSAGE(image->ptr() == layer->get_image()->ptr(), "Nothing to mix.");
	layer->fill_rectangle(Rect2i(0, 0, 4, 4), Color(1, 0, 0));
	CHECK_MESSAGE(_get_rgba(image, 1, 1) == 0x0000FFFF, "The old image does not follow the layer.");
	const Ref<Image> new_image = picture->get_image();
	CHECK(_get_rgba(new_image, 1, 1) == 0xFF0000FF);
	new_image->fill(Color(0, 1, 0));
	CHECK_MESSAGE(_get_rgba(layer->get_image(), 1, 1) == 0xFF0000FF, "The layer does not follow the image.");

	picture->add_layer()->set_visible(false);
	CHECK_MESSAGE(picture->get_image()->ptr() == layer->get_image()->ptr(), "A hidden layer is nothing to mix.");
	layer->set_opacity(0.5);
	CHECK(_get_rgba(picture->get_image(), 1, 1) == 0xFF000080);
	layer->set_visible(false);
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 1, 1) == 0x00000000, "Without a visible layer, every pixel is cleared.");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-26: region_changed names only the part that looks different") {
	Ref<PaintPicture> picture = _make_shield();
	const Rect2i whole = Rect2i(0, 0, 4, 4);
	SIGNAL_WATCH(picture.ptr(), "region_changed");

	picture->get_layer(1)->fill_rectangle(Rect2i(1, 1, 2, 1), Color(1, 1, 0));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 1, 2, 1)));
	picture->get_layer(1)->set_name("Moon");
	SIGNAL_CHECK_FALSE("region_changed");
	picture->get_layer(1)->set_opacity(0.5);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 1, 2, 1)));
	picture->get_layer(1)->set_visible(false);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 1, 2, 1)));

	// Nothing of a hidden layer is seen.
	picture->get_layer(1)->set_opacity(1.0);
	picture->get_layer(1)->fill_rectangle(Rect2i(0, 0, 1, 1), Color(1, 1, 0));
	picture->move_layer(1, 2);
	picture->move_layer(2, 1);
	SIGNAL_CHECK_FALSE("region_changed");
	picture->get_layer(1)->set_visible(true);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 3, 2)));

	picture->move_layer(1, 2);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 3, 2)));
	picture->add_layer();
	SIGNAL_CHECK_FALSE("region_changed");
	const Ref<PaintLayer> green = picture->add_layer(_make_layer(4, 4, Color(0, 1, 0)));
	SIGNAL_CHECK("region_changed", _one_region(whole));
	picture->remove_layer(4);
	SIGNAL_CHECK("region_changed", _one_region(whole));
	green->fill_rectangle(whole, Color(1, 0, 0));
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(picture.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-13: merge_layer_down keeps the look and the name of the lower layer") {
	Ref<PaintPicture> picture = _make_shield();
	const PackedByteArray before = picture->get_image()->get_data();
	const Ref<PaintLayer> star = picture->get_layer(1);
	SIGNAL_WATCH(picture.ptr(), "layers_changed");
	SIGNAL_WATCH(picture.ptr(), "region_changed");

	picture->merge_layer_down(2);
	CHECK(_get_names(picture) == "Shield,Star");
	SIGNAL_CHECK("layers_changed", _one_emission());
	SIGNAL_CHECK_FALSE("region_changed");
	CHECK(picture->get_image()->get_data() == before);
	CHECK(picture->get_layer(1)->is_visible());
	CHECK(picture->get_layer(1)->get_opacity() == doctest::Approx(1.0));
	CHECK(_get_rgba(picture->get_layer(1)->get_image(), 0, 0) == 0xFF0000BF);
	CHECK_MESSAGE(_get_rgba(star->get_image(), 0, 0) == 0x00000000, "The merged layers themselves do not change.");

	picture->get_layer(1)->set_visible(false);
	SIGNAL_CHECK("layers_changed", _one_emission());
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 4, 4)));
	picture->merge_layer_down(1);
	CHECK(_get_names(picture) == "Shield");
	CHECK_MESSAGE(_get_rgba(picture->get_image(), 0, 0) == 0x0000FFFF, "A hidden layer is gone after it.");
	SIGNAL_CHECK("layers_changed", _one_emission());
	SIGNAL_CHECK_FALSE("region_changed");

	ERR_PRINT_OFF;
	picture->merge_layer_down(0);
	picture->merge_layer_down(1);
	picture->merge_layer_down(-1);
	ERR_PRINT_ON;
	CHECK(_get_names(picture) == "Shield");
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_UNWATCH(picture.ptr(), "region_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-13: merge_all_layers leaves one layer that looks the same") {
	Ref<PaintPicture> picture = _make_shield();
	picture->get_layer(1)->fill_rectangle(Rect2i(0, 0, 2, 2), Color(1, 1, 0, 0.3));
	picture->add_layer(_make_layer(4, 4, Color(0, 1, 0)))->set_visible(false);
	const PackedByteArray before = picture->get_image()->get_data();
	SIGNAL_WATCH(picture.ptr(), "layers_changed");
	SIGNAL_WATCH(picture.ptr(), "region_changed");

	picture->merge_all_layers();
	CHECK(_get_names(picture) == "Shield");
	CHECK(picture->get_image()->get_data() == before);
	SIGNAL_CHECK("layers_changed", _one_emission());

	const Ref<PaintLayer> layer = picture->get_layer(0);
	picture->merge_all_layers();
	CHECK_MESSAGE(picture->get_layer(0) == layer, "With one layer, nothing changes.");
	SIGNAL_CHECK_FALSE("layers_changed");
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(picture.ptr(), "region_changed");
	SIGNAL_UNWATCH(picture.ptr(), "layers_changed");
}

TEST_CASE("[SceneTree][PaintPicture] REQ-22: the flat image is the same after loading") {
	const Ref<PaintPicture> picture = _make_shield();
	const String path = TestUtils::get_temp_path("paint_picture_flat.res");
	REQUIRE(ResourceSaver::save(picture, path) == OK);
	const Ref<PaintPicture> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_image()->get_data() == picture->get_image()->get_data());
}

} // namespace TestPaintPicture
