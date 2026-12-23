/**************************************************************************/
/*  test_paint_step.cpp                                                   */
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

TEST_FORCE_LINK(test_paint_step)

#include "core/io/image.h"
#include "core/os/memory.h"
#include "scene/resources/paint_brush.h"
#include "scene/resources/paint_layer.h"
#include "scene/resources/paint_picture.h"
#include "scene/resources/paint_step.h"
#include "tests/signal_watcher.h"

namespace TestPaintStep {

static Vector<uint8_t> _get_pixels(const Ref<PaintLayer> &p_layer) {
	return p_layer->get_image()->get_data();
}

static Ref<PaintBrush> _make_brush(int p_size) {
	Ref<PaintBrush> brush;
	brush.instantiate();
	brush->set_size(p_size);
	return brush;
}

static PackedVector2Array _make_points(const Vector2 &p_from, const Vector2 &p_to) {
	PackedVector2Array points;
	points.push_back(p_from);
	points.push_back(p_to);
	return points;
}

static String _get_names(const Ref<PaintPicture> &p_picture) {
	PackedStringArray names;
	for (const Ref<PaintLayer> &layer : p_picture->get_layers()) {
		names.push_back(layer->get_name());
	}
	return String(",").join(names);
}

// Shield at the bottom, Star on top.
static Ref<PaintPicture> _make_shield() {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(8, 8), Color(0, 0, 1));
	picture->get_layer(0)->set_name("Shield");
	picture->add_layer()->set_name("Star");
	picture->get_layer(1)->fill_rectangle(Rect2i(2, 2, 4, 4), Color(1, 1, 0));
	return picture;
}

TEST_CASE("[PaintStep] REQ-14: an empty step does nothing") {
	Ref<PaintStep> step;
	step.instantiate();
	step->apply();
	step->revert();
	CHECK(step->get_action_name() == String());
	CHECK_MESSAGE(step->get_memory_usage() == int64_t(sizeof(PaintStep)), "Without pixels and layers, only the step itself counts.");
}

TEST_CASE("[PaintStep] REQ-15: a step takes about as much memory as it says") {
	// Noise can hardly be compressed, so the blocks are large.
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(256, 128), Color(0, 0, 1));
	const Ref<PaintLayer> layer = picture->get_layer(0);
	const Ref<Image> before = layer->get_image();
	const Ref<Image> noise = layer->get_image();
	uint32_t seed = 1;
	for (int y = 0; y < noise->get_height(); y++) {
		for (int x = 0; x < noise->get_width(); x++) {
			seed = seed * 1664525 + 1013904223;
			noise->set_pixel(x, y, Color::hex(seed | 0xFF));
		}
	}
	layer->set_image(noise);

	const uint64_t old_usage = Memory::get_mem_usage();
	const Ref<PaintStep> step = PaintStep::create_from_pixels(picture, layer, "Brush Stroke", before, Rect2i(0, 0, 256, 128));
	const int64_t real_usage = int64_t(Memory::get_mem_usage()) - int64_t(old_usage); // Always 0 in a build without debug.
	REQUIRE(step.is_valid());
	CHECK(step->get_memory_usage() > 64 * 1024);
	CHECK(real_usage < step->get_memory_usage() * 5 / 4);
}

TEST_CASE("[PaintStep] REQ-14: a stroke is taken back and done again, pixel by pixel") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(200, 150), Color(0.2, 0.4, 0.6, 0.5));
	Ref<PaintLayer> layer = picture->get_layer(0);
	const Ref<Image> before = layer->get_image();
	const Vector<uint8_t> old_pixels = before->get_data();
	// Over the edge of the last, smaller blocks.
	layer->draw_stroke(_make_points(Vector2(10, 10), Vector2(210, 145)), Color(1, 0, 0, 0.5), _make_brush(9));
	const Vector<uint8_t> new_pixels = _get_pixels(layer);
	REQUIRE(old_pixels != new_pixels);

	Ref<PaintStep> step = PaintStep::create_from_pixels(picture, layer, "Brush Stroke", before, Rect2i(0, 0, 200, 150));
	REQUIRE(step.is_valid());
	CHECK(step->get_action_name() == "Brush Stroke");
	CHECK(_get_pixels(layer) == new_pixels);
	step->revert();
	CHECK(_get_pixels(layer) == old_pixels);
	step->revert();
	CHECK_MESSAGE(_get_pixels(layer) == old_pixels, "Called twice, the result is the same.");
	step->apply();
	CHECK(_get_pixels(layer) == new_pixels);
	step->apply();
	CHECK(_get_pixels(layer) == new_pixels);
}

TEST_CASE("[PaintStep] REQ-14: steps taken back in reverse order give the first picture") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(70, 70), Color(1, 1, 1));
	Ref<PaintLayer> layer = picture->get_layer(0);
	const Vector<uint8_t> first_pixels = _get_pixels(layer);
	Vector<Ref<PaintStep>> steps;
	for (int i = 0; i < 5; i++) {
		const Ref<Image> before = layer->get_image();
		layer->fill_ellipse(Rect2i(i * 10, i * 8, 30, 30), Color(i * 0.2, 0, 1, 0.7));
		steps.push_back(PaintStep::create_from_pixels(picture, layer, "Ellipse", before, Rect2i(i * 10, i * 8, 30, 30)));
		REQUIRE(steps[i].is_valid());
	}
	const Vector<uint8_t> last_pixels = _get_pixels(layer);
	for (int i = 4; i >= 0; i--) {
		steps.write[i]->revert();
	}
	CHECK(_get_pixels(layer) == first_pixels);
	for (int i = 0; i < 5; i++) {
		steps.write[i]->apply();
	}
	CHECK(_get_pixels(layer) == last_pixels);
}

TEST_CASE("[PaintStep] REQ-14: without a difference there is no step") {
	Ref<PaintPicture> picture = _make_shield();
	Ref<PaintLayer> layer = picture->get_layer(0);
	const Ref<Image> before = layer->get_image();
	layer->fill_area(Vector2i(0, 0), Color(0, 0, 1));
	CHECK(PaintStep::create_from_pixels(picture, layer, "Fill", before, Rect2i(0, 0, 8, 8)).is_null());
	CHECK(PaintStep::create_from_layers(picture, "Move Layer", picture->get_layers()).is_null());
	CHECK(PaintStep::create_from_look(picture, layer, "Rename Layer", PaintStep::copy_look(layer)).is_null());
}

TEST_CASE("[SceneTree][PaintStep] REQ-14: only the changed blocks are reported as changed") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(256, 256), Color(1, 1, 1));
	Ref<PaintLayer> layer = picture->get_layer(0);
	const Ref<Image> before = layer->get_image();
	layer->fill_rectangle(Rect2i(70, 130, 5, 5), Color(1, 0, 0));
	Ref<PaintStep> step = PaintStep::create_from_pixels(picture, layer, "Rectangle", before, Rect2i(0, 0, 256, 256));
	REQUIRE(step.is_valid());

	SIGNAL_WATCH(picture.ptr(), SNAME("region_changed"));
	step->revert();
	Array arguments;
	arguments.push_back(Rect2i(64, 128, 64, 64));
	Array expected;
	expected.push_back(arguments);
	SIGNAL_CHECK(SNAME("region_changed"), expected);
	SIGNAL_UNWATCH(picture.ptr(), SNAME("region_changed"));
}

TEST_CASE("[PaintStep] REQ-15: a step keeps only the changed blocks, compressed") {
	Ref<PaintPicture> picture = PaintPicture::create(Vector2i(1024, 1024), Color(1, 1, 1));
	Ref<PaintLayer> layer = picture->get_layer(0);
	Ref<Image> before = layer->get_image();
	layer->draw_stroke(_make_points(Vector2(10, 10), Vector2(40, 40)), Color(1, 0, 0), _make_brush(8));
	Ref<PaintStep> dab = PaintStep::create_from_pixels(picture, layer, "Brush Stroke", before, Rect2i(0, 0, 1024, 1024));
	REQUIRE(dab.is_valid());
	CHECK_MESSAGE(dab->get_memory_usage() < 2 * 64 * 64 * 4, "One block, compressed, before and after.");

	before = layer->get_image();
	layer->fill_rectangle(Rect2i(0, 0, 1024, 1024), Color(0, 1, 0));
	Ref<PaintStep> fill = PaintStep::create_from_pixels(picture, layer, "Rectangle", before, Rect2i(0, 0, 1024, 1024));
	REQUIRE(fill.is_valid());
	CHECK(fill->get_memory_usage() > dab->get_memory_usage());
	CHECK_MESSAGE(fill->get_memory_usage() < 1024 * 1024 * 4 / 10, "One color compresses well.");
}

TEST_CASE("[PaintStep] REQ-15: a removed layer counts, a layer in the picture does not") {
	Ref<PaintPicture> picture = _make_shield();
	const int64_t layer_bytes = 8 * 8 * 4;
	Vector<Ref<PaintLayer>> before = picture->get_layers();
	picture->add_layer();
	Ref<PaintStep> added = PaintStep::create_from_layers(picture, "Add Layer", before);
	REQUIRE(added.is_valid());
	const int64_t bytes_in_picture = added->get_memory_usage();
	added->revert();
	CHECK(added->get_memory_usage() == bytes_in_picture + layer_bytes);

	before = picture->get_layers();
	picture->remove_layer(1);
	Ref<PaintStep> removed = PaintStep::create_from_layers(picture, "Remove Layer", before);
	REQUIRE(removed.is_valid());
	CHECK(removed->get_memory_usage() == bytes_in_picture + layer_bytes);
	removed->revert();
	CHECK(removed->get_memory_usage() == bytes_in_picture);
}

TEST_CASE("[PaintStep] REQ-14: added, removed, moved and merged layers come back in the same order") {
	Ref<PaintPicture> picture = _make_shield();
	const Vector<uint8_t> old_pixels = picture->get_image()->get_data();
	const Vector<Ref<PaintLayer>> old_layers = picture->get_layers();

	String action_name;
	String names_after;
	SUBCASE("Add") {
		picture->add_layer()->set_name("Scratches");
		action_name = "Add Layer";
		names_after = "Shield,Star,Scratches";
	}
	SUBCASE("Remove") {
		picture->remove_layer(0);
		action_name = "Remove Layer";
		names_after = "Star";
	}
	SUBCASE("Move") {
		picture->move_layer(0, 1);
		action_name = "Move Layer";
		names_after = "Star,Shield";
	}
	SUBCASE("Merge") {
		picture->merge_layer_down(1);
		action_name = "Merge Down";
		names_after = "Shield";
	}
	const Vector<uint8_t> new_pixels = picture->get_image()->get_data();
	Ref<PaintStep> step = PaintStep::create_from_layers(picture, action_name, old_layers);
	REQUIRE(step.is_valid());
	CHECK(step->get_action_name() == action_name);
	for (int i = 0; i < 2; i++) {
		step->revert();
		CHECK(picture->get_layers() == old_layers);
		CHECK(picture->get_image()->get_data() == old_pixels);
		step->apply();
		CHECK(_get_names(picture) == names_after);
		CHECK(picture->get_image()->get_data() == new_pixels);
	}

	// The layers that came back are connected again.
	step->revert();
	picture->get_layer(1)->set_visible(false);
	CHECK(picture->get_image()->get_pixel(3, 3) == Color(0, 0, 1));
}

TEST_CASE("[PaintStep] REQ-14: name, visibility and opacity come back, pixels painted since then stay") {
	Ref<PaintPicture> picture = _make_shield();
	Ref<PaintLayer> star = picture->get_layer(1);
	const Ref<PaintLayer> look_before = PaintStep::copy_look(star);
	star->set_name("Sun");
	star->set_visible(false);
	star->set_opacity(0.25);
	Ref<PaintStep> step = PaintStep::create_from_look(picture, star, "Rename Layer", look_before);
	REQUIRE(step.is_valid());

	step->revert();
	CHECK(star->get_name() == "Star");
	CHECK(star->is_visible());
	CHECK(star->get_opacity() == doctest::Approx(1.0));
	CHECK_MESSAGE(star->get_image()->get_pixel(3, 3) == Color(1, 1, 0), "The pixels do not belong to this step.");
	step->apply();
	CHECK(star->get_name() == "Sun");
	CHECK_FALSE(star->is_visible());
	CHECK(star->get_opacity() == doctest::Approx(0.25));
	CHECK(picture->get_layer(1) == star);
}

} // namespace TestPaintStep
