/**************************************************************************/
/*  test_paint_layer.cpp                                                  */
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

TEST_FORCE_LINK(test_paint_layer)

#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_defs.h"
#include "scene/resources/paint_layer.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestPaintLayer {

static Ref<Image> _make_image(int p_width, int p_height, const Color &p_color, Image::Format p_format = Image::FORMAT_RGBA8, bool p_mipmaps = false) {
	Ref<Image> image = Image::create_empty(p_width, p_height, p_mipmaps, p_format);
	image->fill(p_color);
	return image;
}

static Ref<PaintLayer> _make_layer(int p_width, int p_height, const Color &p_color) {
	Ref<PaintLayer> layer;
	layer.instantiate();
	layer->set_image(_make_image(p_width, p_height, p_color));
	return layer;
}

// What SIGNAL_CHECK expects for one emission.
static Array _one_emission() {
	Array result;
	result.push_back(Array());
	return result;
}

static Array _one_region(const Rect2i &p_region) {
	Array arguments;
	arguments.push_back(p_region);
	Array result;
	result.push_back(arguments);
	return result;
}

TEST_CASE("[PaintLayer] REQ-13: a new layer has the values of the class page") {
	Ref<PaintLayer> layer;
	layer.instantiate();
	CHECK(layer->get_image().is_null());
	CHECK(layer->get_opacity() == doctest::Approx(1.0));
	CHECK(layer->is_visible());
}

TEST_CASE("[SceneTree][PaintLayer] REQ-13: opacity, visible and the name emit changed, not region_changed") {
	Ref<PaintLayer> layer = _make_layer(4, 4, Color(1, 0, 0));
	SIGNAL_WATCH(layer.ptr(), "changed");
	SIGNAL_WATCH(layer.ptr(), "region_changed");

	layer->set_opacity(0.75);
	CHECK(layer->get_opacity() == doctest::Approx(0.75));
	SIGNAL_CHECK("changed", _one_emission());
	layer->set_visible(false);
	CHECK_FALSE(layer->is_visible());
	SIGNAL_CHECK("changed", _one_emission());
	layer->set_name("Scratches");
	CHECK(layer->get_name() == "Scratches");
	SIGNAL_CHECK("changed", _one_emission());
	SIGNAL_CHECK_FALSE("region_changed");
	CHECK_MESSAGE(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0), "The pixels do not change.");

	SIGNAL_UNWATCH(layer.ptr(), "changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-13: region_changed names the smallest rectangle with new pixels") {
	Ref<PaintLayer> layer;
	layer.instantiate();
	SIGNAL_WATCH(layer.ptr(), "region_changed");

	Ref<Image> image = _make_image(8, 6, Color(0, 0, 1));
	layer->set_image(image);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 8, 6)));

	image->set_pixel(5, 1, Color(1, 0, 0));
	image->set_pixel(2, 4, Color(1, 0, 0));
	layer->set_image(image);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(2, 1, 4, 4)));

	layer->set_image(image);
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[PaintLayer] Reading and writing the image copies it") {
	Ref<PaintLayer> layer;
	layer.instantiate();
	Ref<Image> image = _make_image(4, 4, Color(1, 0, 0));
	layer->set_image(image);

	image->set_pixel(0, 0, Color(0, 1, 0));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));

	Ref<Image> copy = layer->get_image();
	copy->set_pixel(0, 0, Color(0, 1, 0));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));
}

TEST_CASE("[PaintLayer] REQ-24: other formats are converted to RGBA8") {
	const Image::Format formats[] = { Image::FORMAT_RGB8, Image::FORMAT_RGBAF, Image::FORMAT_RGBAH };
	for (Image::Format format : formats) {
		Ref<Image> image = _make_image(4, 4, Color(1, 0, 0), format, true);
		Ref<PaintLayer> layer;
		layer.instantiate();
		layer->set_image(image);
		Ref<Image> result = layer->get_image();
		REQUIRE(result.is_valid());
		CHECK(result->get_format() == Image::FORMAT_RGBA8);
		CHECK_FALSE(result->has_mipmaps());
		CHECK(result->get_size() == Size2i(4, 4));
		CHECK(result->get_pixel(3, 3) == Color(1, 0, 0));
		CHECK_MESSAGE(image->get_format() == format, "The image of the caller stays as it is.");
	}
}

TEST_CASE("[SceneTree][PaintLayer] REQ-24: wrong input changes nothing") {
	Ref<PaintLayer> layer = _make_layer(4, 4, Color(1, 0, 0));
	layer->set_opacity(0.5);
	SIGNAL_WATCH(layer.ptr(), "changed");
	SIGNAL_WATCH(layer.ptr(), "region_changed");

	Ref<Image> empty_image;
	empty_image.instantiate();
	ERR_PRINT_OFF;
	layer->set_image(Ref<Image>());
	layer->set_image(empty_image);
	layer->set_image(_make_image(4, 5, Color(0, 1, 0)));
	layer->set_opacity(-0.01);
	layer->set_opacity(1.01);
	layer->set_opacity(Math::NaN);
	ERR_PRINT_ON;

	CHECK(layer->get_opacity() == 0.5f);
	REQUIRE(layer->get_image().is_valid());
	CHECK(layer->get_image()->get_size() == Size2i(4, 4));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(layer.ptr(), "changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[PaintLayer] REQ-13: a duplicate has its own pixels") {
	Ref<PaintLayer> layer = _make_layer(4, 4, Color(1, 0, 0));
	layer->set_name("Star");
	layer->set_opacity(0.5);
	layer->set_visible(false);

	Ref<PaintLayer> copy = layer->duplicate(true);
	REQUIRE(copy.is_valid());
	CHECK(copy->get_name() == "Star");
	CHECK(copy->get_opacity() == 0.5f);
	CHECK_FALSE(copy->is_visible());
	copy->set_image(_make_image(4, 4, Color(0, 1, 0)));
	CHECK(copy->get_image()->get_pixel(0, 0) == Color(0, 1, 0));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));
}

TEST_CASE("[SceneTree][PaintLayer] A layer is saved with its pixels, as text and as binary") {
	Ref<PaintLayer> layer = _make_layer(4, 2, Color(0, 0, 1));
	layer->set_name("Shield");
	layer->set_opacity(0.75);
	layer->set_visible(false);

	const String paths[] = { TestUtils::get_temp_path("paint_layer.tres"), TestUtils::get_temp_path("paint_layer.res") };
	for (const String &path : paths) {
		REQUIRE(ResourceSaver::save(layer, path) == OK);
		Ref<PaintLayer> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_name() == "Shield");
		CHECK(loaded->get_opacity() == doctest::Approx(0.75));
		CHECK_FALSE(loaded->is_visible());
		REQUIRE(loaded->get_image().is_valid());
		CHECK(loaded->get_image()->get_data() == layer->get_image()->get_data());
	}
}

} // namespace TestPaintLayer
