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
#include "scene/resources/image_texture.h"
#include "scene/resources/paint_brush.h"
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

static Ref<PaintLayer> _make_empty_layer(int p_width, int p_height) {
	return _make_layer(p_width, p_height, Color(0, 0, 0, 0));
}

static Ref<PaintBrush> _make_brush(int p_size, float p_hardness = 1.0f, float p_opacity = 1.0f, float p_spacing = 0.25f) {
	Ref<PaintBrush> brush;
	brush.instantiate();
	brush->set_size(p_size);
	brush->set_hardness(p_hardness);
	brush->set_opacity(p_opacity);
	brush->set_spacing(p_spacing);
	return brush;
}

static int _count_visible_pixels(const Ref<PaintLayer> &p_layer) {
	const Ref<Image> image = p_layer->get_image();
	int count = 0;
	for (int y = 0; y < image->get_height(); y++) {
		for (int x = 0; x < image->get_width(); x++) {
			if (image->get_pixel(x, y).a > 0.0f) {
				count++;
			}
		}
	}
	return count;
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

TEST_CASE("[SceneTree][PaintLayer] REQ-7: a brush of size 1 and hardness 1 changes exactly one pixel") {
	Ref<PaintLayer> layer = _make_empty_layer(8, 8);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_stroke({ Vector2(3.2, 4.9) }, Color(1, 0, 0), _make_brush(1));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(3, 4, 1, 1)));
	CHECK(layer->get_image()->get_pixel(3, 4) == Color(1, 0, 0));
	CHECK(_count_visible_pixels(layer) == 1);

	layer->draw_stroke({ Vector2(0.5, 1.5), Vector2(7.5, 1.5) }, Color(1, 0, 0), _make_brush(1));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 1, 8, 1)));
	CHECK_MESSAGE(_count_visible_pixels(layer) == 9, "A line has no gaps and reaches its last point.");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[PaintLayer] REQ-7: hardness is full up to its part of the radius, then falls straight to 0") {
	// Radius 4.5, full up to 2.25. The middle of the dab is the pixel (8, 8).
	Ref<PaintLayer> soft = _make_empty_layer(17, 17);
	soft->draw_stroke({ Vector2(8.5, 8.5) }, Color(1, 1, 1), _make_brush(9, 0.5));
	Ref<Image> image = soft->get_image();
	CHECK(image->get_pixel(8, 8).get_a8() == 255);
	CHECK(image->get_pixel(10, 8).get_a8() == 255);
	CHECK(image->get_pixel(11, 8).get_a8() == 170); // (4.5 - 3) / 2.25
	CHECK(image->get_pixel(8, 12).get_a8() == 57); // (4.5 - 4) / 2.25
	CHECK(image->get_pixel(13, 8).get_a8() == 0);

	Ref<PaintLayer> hard = _make_empty_layer(17, 17);
	hard->draw_stroke({ Vector2(8.5, 8.5) }, Color(1, 1, 1), _make_brush(9));
	image = hard->get_image();
	CHECK(image->get_pixel(12, 8).get_a8() == 255);
	CHECK(image->get_pixel(13, 8).get_a8() == 0);
	CHECK_MESSAGE(image->get_pixel(12, 12).get_a8() == 0, "The brush is round.");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-7: a spacing over 1 gives a dotted line, independent of the points between") {
	Ref<PaintLayer> layer = _make_empty_layer(40, 4);
	Ref<PaintBrush> brush = _make_brush(2, 1.0, 1.0, 5.0); // One dab every 10 px.
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_stroke({ Vector2(1, 1), Vector2(35, 1) }, Color(1, 0, 0), brush);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 32, 2)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
	CHECK_MESSAGE(_count_visible_pixels(layer) == 16, "Four dabs of 2 x 2 px.");
	for (int x = 0; x <= 30; x += 10) {
		CHECK(layer->get_image()->get_pixel(x, 0).get_a8() == 255);
		CHECK(layer->get_image()->get_pixel(x + 5, 0).get_a8() == 0);
	}

	Ref<PaintLayer> more_points = _make_empty_layer(40, 4);
	more_points->draw_stroke({ Vector2(1, 1), Vector2(4, 1), Vector2(4, 1), Vector2(18, 1), Vector2(35, 1) }, Color(1, 0, 0), brush);
	CHECK(more_points->get_image()->get_data() == layer->get_image()->get_data());
}

TEST_CASE("[SceneTree][PaintLayer] REQ-7: the transparency of a tip is the shape of the brush") {
	Ref<Image> tip_image = _make_image(4, 2, Color(1, 0, 0, 0));
	tip_image->fill_rect(Rect2i(0, 0, 2, 2), Color(1, 0, 0));
	Ref<PaintBrush> brush = _make_brush(4);
	brush->set_tip(ImageTexture::create_from_image(tip_image));

	Ref<PaintLayer> layer = _make_empty_layer(16, 16);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_stroke({ Vector2(4, 4) }, Color(0, 0, 1), brush);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(2, 3, 2, 2)));
	CHECK_MESSAGE(layer->get_image()->get_pixel(2, 3) == Color(0, 0, 1), "The colors of the tip are ignored.");
	CHECK(_count_visible_pixels(layer) == 4);

	// Larger and smaller, both keep the proportions of 2 to 1.
	brush->set_tip(ImageTexture::create_from_image(_make_image(4, 2, Color(1, 1, 1))));
	brush->set_size(8);
	layer->draw_stroke({ Vector2(8, 8) }, Color(0, 1, 0), brush);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(4, 6, 8, 4)));
	brush->set_size(2);
	layer->draw_stroke({ Vector2(8, 13.5) }, Color(1, 0, 0), brush);
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(7, 13, 2, 1)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[PaintLayer] REQ-8: a half transparent stroke covers evenly, also where it crosses itself") {
	Ref<PaintLayer> layer = _make_empty_layer(16, 16);
	Ref<PaintBrush> brush = _make_brush(3, 1.0, 0.5);
	const PackedVector2Array points = { Vector2(2, 8), Vector2(14, 8), Vector2(2, 8), Vector2(8, 8), Vector2(8, 2), Vector2(8, 14) };
	layer->draw_stroke(points, Color(1, 0, 0), brush);
	Ref<Image> image = layer->get_image();
	for (int y = 0; y < 16; y++) {
		for (int x = 0; x < 16; x++) {
			const int alpha = image->get_pixel(x, y).get_a8();
			CHECK((alpha == 0 || alpha == 128));
		}
	}
	CHECK(image->get_pixel(8, 8).get_a8() == 128);
	CHECK(image->get_pixel(8, 8).get_r8() == 255);

	layer->draw_stroke(points, Color(1, 0, 0), brush);
	const int second_coat = layer->get_image()->get_pixel(8, 8).get_a8();
	CHECK_MESSAGE((second_coat == 191 || second_coat == 192), "The next stroke adds to the first: 0.75.");

	Ref<PaintLayer> both = _make_empty_layer(4, 4);
	both->draw_stroke({ Vector2(1.5, 1.5) }, Color(1, 0, 0, 0.5), _make_brush(1, 1.0, 0.5));
	CHECK_MESSAGE(both->get_image()->get_pixel(1, 1).get_a8() == 64, "The transparency of the color and of the brush count together.");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-9: the eraser takes away transparency only") {
	Ref<PaintLayer> layer = _make_layer(6, 6, Color(1, 0, 0));
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->erase_stroke({ Vector2(2.5, 3.5) }, _make_brush(1));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(2, 3, 1, 1)));
	CHECK(layer->get_image()->get_pixel(2, 3) == Color(1, 0, 0, 0));
	CHECK(_count_visible_pixels(layer) == 35);

	layer->erase_stroke({ Vector2(2.5, 3.5) }, _make_brush(1));
	SIGNAL_CHECK_FALSE("region_changed");

	layer->erase_stroke({ Vector2(0.5, 0.5), Vector2(4.5, 0.5), Vector2(0.5, 0.5) }, _make_brush(1, 1.0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 5, 1)));
	CHECK_MESSAGE(layer->get_image()->get_pixel(1, 0).get_a8() == 128, "The opacity of the brush is how much it takes away.");
	CHECK(layer->get_image()->get_pixel(1, 0).get_r8() == 255);
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-10: the outline of a rectangle is one stroke") {
	Ref<PaintLayer> layer = _make_empty_layer(10, 8);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_rectangle(Rect2i(2, 1, 5, 4), Color(1, 0, 0), _make_brush(1, 1.0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(2, 1, 5, 4)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
	Ref<Image> image = layer->get_image();
	CHECK(_count_visible_pixels(layer) == 14);
	CHECK_MESSAGE(image->get_pixel(2, 1).get_a8() == 128, "The corner where the stroke closes is not darker.");
	CHECK(image->get_pixel(6, 4).get_a8() == 128);
	CHECK(image->get_pixel(4, 2).get_a8() == 0);

	Ref<PaintLayer> turned = _make_empty_layer(10, 8);
	turned->draw_rectangle(Rect2i(7, 5, -5, -4), Color(1, 0, 0), _make_brush(1, 1.0, 0.5));
	CHECK_MESSAGE(turned->get_image()->get_data() == image->get_data(), "A negative size is turned around.");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-10: the outline of an ellipse fits into the rectangle") {
	Ref<PaintLayer> layer = _make_empty_layer(12, 12);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_ellipse(Rect2i(1, 1, 9, 9), Color(1, 0, 0), _make_brush(1, 1.0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 1, 9, 9)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
	Ref<Image> image = layer->get_image();
	CHECK(image->get_pixel(5, 1).get_a8() == 128);
	CHECK(image->get_pixel(5, 9).get_a8() == 128);
	CHECK(image->get_pixel(1, 5).get_a8() == 128);
	CHECK(image->get_pixel(9, 5).get_a8() == 128);
	CHECK(image->get_pixel(5, 5).get_a8() == 0);
	CHECK(image->get_pixel(1, 1).get_a8() == 0);

	Ref<PaintLayer> turned = _make_empty_layer(12, 12);
	turned->draw_ellipse(Rect2i(10, 10, -9, -9), Color(1, 0, 0), _make_brush(1, 1.0, 0.5));
	CHECK(turned->get_image()->get_data() == image->get_data());
}

TEST_CASE("[SceneTree][PaintLayer] REQ-10: a filled rectangle mixes with the pixels below") {
	Ref<PaintLayer> layer = _make_layer(6, 6, Color(0, 0, 1));
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->fill_rectangle(Rect2i(1, 2, 3, 2), Color(1, 0, 0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 2, 3, 2)));
	const Color mixed = layer->get_image()->get_pixel(3, 3);
	CHECK(mixed.get_r8() == 128);
	CHECK(mixed.get_g8() == 0);
	CHECK(mixed.get_b8() == 128);
	CHECK(mixed.get_a8() == 255);
	CHECK(layer->get_image()->get_pixel(4, 3) == Color(0, 0, 1));

	layer->fill_rectangle(Rect2i(2, 2, -4, -4), Color(0, 1, 0));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 2, 2)));
	layer->fill_rectangle(Rect2i(3, 3, 0, 2), Color(0, 1, 0));
	layer->fill_rectangle(Rect2i(20, 20, 4, 4), Color(0, 1, 0));
	layer->fill_rectangle(Rect2i(0, 0, 6, 6), Color(0, 1, 0, 0));
	SIGNAL_CHECK_FALSE("region_changed");

	layer->fill_rectangle(Rect2i(-2000000000, -2000000000, 2147483647, 2147483647), Color(1, 1, 1));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 6, 6)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-10: a filled ellipse mixes with the pixels below") {
	Ref<PaintLayer> layer = _make_empty_layer(12, 12);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->fill_ellipse(Rect2i(1, 1, 10, 10), Color(1, 0, 0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(1, 1, 10, 10)));
	Ref<Image> image = layer->get_image();
	CHECK(image->get_pixel(6, 6).get_a8() == 128);
	// In the first row, the ellipse is 4.36 px wide.
	CHECK(image->get_pixel(3, 1).get_a8() == 0);
	CHECK(image->get_pixel(4, 1).get_a8() == 128);
	CHECK(image->get_pixel(7, 1).get_a8() == 128);
	CHECK(image->get_pixel(8, 1).get_a8() == 0);

	Ref<PaintLayer> turned = _make_empty_layer(12, 12);
	turned->fill_ellipse(Rect2i(11, 11, -10, -10), Color(1, 0, 0, 0.5));
	CHECK(turned->get_image()->get_data() == image->get_data());

	layer->fill_ellipse(Rect2i(3, 3, 4, 0), Color(0, 1, 0));
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[SceneTree][PaintLayer] REQ-11: fill replaces connected pixels only") {
	Ref<Image> image = _make_image(5, 5, Color(0, 0, 1));
	image->fill_rect(Rect2i(2, 0, 1, 5), Color(0, 0, 0));
	Ref<PaintLayer> layer;
	layer.instantiate();
	layer->set_image(image);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->fill_area(Vector2i(0, 4), Color(1, 0, 0, 0.5));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 0, 2, 5)));
	CHECK_MESSAGE(layer->get_image()->get_pixel(1, 0).to_rgba32() == 0xff000080, "The color is replaced, not mixed.");
	CHECK(layer->get_image()->get_pixel(2, 2) == Color(0, 0, 0));
	CHECK(layer->get_image()->get_pixel(3, 0) == Color(0, 0, 1));
	layer->fill_area(Vector2i(0, 0), Color(1, 0, 0, 0.5));
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");

	// A spiral corridor: the fill has to turn around corners.
	const char *rows[] = { ".....", "####.", "...#.", ".###.", "....." };
	Ref<Image> spiral = _make_image(5, 5, Color(0, 0, 0));
	for (int y = 0; y < 5; y++) {
		for (int x = 0; x < 5; x++) {
			if (rows[y][x] == '.') {
				spiral->set_pixel(x, y, Color(1, 1, 1));
			}
		}
	}
	layer->set_image(spiral);
	layer->fill_area(Vector2i(0, 0), Color(1, 0, 0));
	for (int y = 0; y < 5; y++) {
		for (int x = 0; x < 5; x++) {
			CHECK(layer->get_image()->get_pixel(x, y) == (rows[y][x] == '.' ? Color(1, 0, 0) : Color(0, 0, 0)));
		}
	}
}

TEST_CASE("[PaintLayer] REQ-11: the tolerance is the largest difference of the four channels") {
	Ref<Image> image = _make_image(4, 1, Color::from_rgba8(100, 100, 100));
	image->set_pixel(1, 0, Color::from_rgba8(110, 95, 100));
	image->set_pixel(2, 0, Color::from_rgba8(100, 100, 100, 245));
	image->set_pixel(3, 0, Color::from_rgba8(100, 111, 100));
	Ref<PaintLayer> layer;
	layer.instantiate();

	layer->set_image(image);
	layer->fill_area(Vector2i(0, 0), Color(1, 0, 0));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));
	CHECK_MESSAGE(layer->get_image()->get_pixel(1, 0).get_r8() == 110, "0 means only the same color.");

	layer->set_image(image);
	layer->fill_area(Vector2i(0, 0), Color(1, 0, 0), 10.0f / 255.0f);
	CHECK(layer->get_image()->get_pixel(1, 0) == Color(1, 0, 0));
	CHECK(layer->get_image()->get_pixel(2, 0) == Color(1, 0, 0));
	CHECK(layer->get_image()->get_pixel(3, 0).get_g8() == 111);

	// The new color is similar to the old one, the fill still ends.
	layer->set_image(image);
	layer->fill_area(Vector2i(0, 0), Color::from_rgba8(101, 101, 101), 1.0f);
	for (int x = 0; x < 4; x++) {
		CHECK(layer->get_image()->get_pixel(x, 0).to_rgba32() == 0x656565ff);
	}
}

TEST_CASE("[PaintLayer] REQ-17: the example of the class page works by script") {
	Ref<PaintLayer> layer = _make_empty_layer(512, 512);
	const Color steel_blue = Color::named("STEEL_BLUE");
	const Color gold = Color::named("GOLD");
	layer->fill_rectangle(Rect2i(0, 0, 512, 512), steel_blue);
	layer->draw_ellipse(Rect2i(156, 156, 200, 200), gold, _make_brush(8));
	layer->fill_area(Vector2i(256, 256), gold, 0.1f);
	Ref<Image> image = layer->get_image();
	CHECK(image->get_pixel(256, 256).to_rgba32() == gold.to_rgba32());
	CHECK(image->get_pixel(190, 256).to_rgba32() == gold.to_rgba32());
	CHECK_MESSAGE(image->get_pixel(0, 0).to_rgba32() == steel_blue.to_rgba32(), "The outline has no gap.");
	CHECK(image->get_pixel(511, 256).to_rgba32() == steel_blue.to_rgba32());
}

TEST_CASE("[SceneTree][PaintLayer] What lies outside the picture is cut off") {
	Ref<PaintLayer> layer = _make_empty_layer(8, 5);
	SIGNAL_WATCH(layer.ptr(), "region_changed");
	layer->draw_stroke({ Vector2(-1e9, 2.5), Vector2(1e9, 2.5) }, Color(1, 0, 0), _make_brush(1));
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 2, 8, 1)));
	CHECK(_count_visible_pixels(layer) == 8);

	layer->draw_stroke({ Vector2(-20, -20), Vector2(-20, 40) }, Color(1, 0, 0), _make_brush(8));
	layer->draw_stroke({ Vector2(1e30, 1e30) }, Color(1, 0, 0), _make_brush(8));
	SIGNAL_CHECK_FALSE("region_changed");
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");
}

TEST_CASE("[PaintLayer] Painting does not change an image that was read before") {
	Ref<PaintLayer> layer = _make_layer(4, 4, Color(0, 0, 1));
	Ref<Image> before = layer->get_image();
	layer->fill_rectangle(Rect2i(0, 0, 4, 4), Color(1, 0, 0));
	CHECK(before->get_pixel(0, 0) == Color(0, 0, 1));
	CHECK(layer->get_image()->get_pixel(0, 0) == Color(1, 0, 0));
}

TEST_CASE("[SceneTree][PaintLayer] REQ-24: wrong input of the painting methods changes nothing") {
	Ref<PaintLayer> layer = _make_layer(4, 4, Color(0, 0, 1));
	const PackedByteArray before = layer->get_image()->get_data();
	const Ref<PaintBrush> brush = _make_brush(1);
	const Color red = Color(1, 0, 0);
	SIGNAL_WATCH(layer.ptr(), "region_changed");

	layer->draw_stroke(PackedVector2Array(), red, brush);
	layer->erase_stroke(PackedVector2Array(), brush);
	ERR_PRINT_OFF;
	layer->draw_stroke({ Vector2(1, 1) }, red, Ref<PaintBrush>());
	layer->erase_stroke({ Vector2(1, 1) }, Ref<PaintBrush>());
	layer->draw_rectangle(Rect2i(0, 0, 3, 3), red, Ref<PaintBrush>());
	layer->draw_ellipse(Rect2i(0, 0, 3, 3), red, Ref<PaintBrush>());
	layer->draw_stroke({ Vector2(Math::NaN, 1) }, red, brush);
	layer->fill_rectangle(Rect2i(0, 0, 3, 3), Color(Math::NaN, 0, 0));
	layer->fill_area(Vector2i(-1, 0), red);
	layer->fill_area(Vector2i(0, 4), red);
	layer->fill_area(Vector2i(0, 0), red, -0.01f);
	layer->fill_area(Vector2i(0, 0), red, 1.01f);
	layer->fill_area(Vector2i(0, 0), red, Math::NaN);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("region_changed");
	CHECK(layer->get_image()->get_data() == before);

	ERR_PRINT_OFF;
	layer->draw_stroke({ Vector2(0.5, 1.5), Vector2(Math::NaN, 3), Vector2(2.5, 1.5) }, red, brush);
	ERR_PRINT_ON;
	SIGNAL_CHECK("region_changed", _one_region(Rect2i(0, 1, 3, 1)));
	SIGNAL_UNWATCH(layer.ptr(), "region_changed");

	Ref<PaintLayer> without_image;
	without_image.instantiate();
	ERR_PRINT_OFF;
	without_image->draw_stroke({ Vector2(1, 1) }, red, brush);
	without_image->fill_rectangle(Rect2i(0, 0, 3, 3), red);
	without_image->fill_ellipse(Rect2i(0, 0, 3, 3), red);
	without_image->fill_area(Vector2i(0, 0), red);
	ERR_PRINT_ON;
	CHECK(without_image->get_image().is_null());
}

TEST_CASE("[PaintLayer] REQ-8, REQ-26: a growing stroke gives the same pixels as draw_stroke") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	bool erase = false;
	SUBCASE("Soft and half transparent") {
		brush->set_size(7);
		brush->set_hardness(0.3);
		brush->set_opacity(0.5);
	}
	SUBCASE("Dotted") {
		brush->set_size(3);
		brush->set_spacing(2.5);
	}
	SUBCASE("Eraser") {
		brush->set_size(5);
		erase = true;
	}
	Ref<Image> image = Image::create_empty(60, 40, false, Image::FORMAT_RGBA8);
	image->fill(Color(0.2, 0.7, 0.4, 0.8));
	Ref<PaintLayer> grown;
	grown.instantiate();
	grown->set_image(image);
	Ref<PaintLayer> drawn;
	drawn.instantiate();
	drawn->set_image(image);

	PackedVector2Array points;
	points.push_back(Vector2(5.5, 5.5));
	points.push_back(Vector2(30.2, 12.7));
	points.push_back(Vector2(30.2, 12.7));
	points.push_back(Vector2(-20, 60)); // Leaves the picture.
	points.push_back(Vector2(59, 1));
	if (erase) {
		drawn->erase_stroke(points, brush);
	} else {
		drawn->draw_stroke(points, Color(1, 0, 0), brush);
	}
	PaintStroke stroke;
	REQUIRE(stroke.start(grown, points[0], Color(1, 0, 0), brush, erase));
	for (int i = 1; i < points.size(); i++) {
		stroke.add_point(points[i]);
	}
	stroke.finish();
	CHECK(grown->get_image()->get_data() == drawn->get_image()->get_data());
	CHECK(grown->get_image()->get_data() != image->get_data());

	grown->restore_region(image, Rect2i(0, 0, 60, 40));
	CHECK(grown->get_image()->get_data() == image->get_data());
}

} // namespace TestPaintLayer
