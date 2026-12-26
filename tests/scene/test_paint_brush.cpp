/**************************************************************************/
/*  test_paint_brush.cpp                                                  */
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

TEST_FORCE_LINK(test_paint_brush)

#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_defs.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/paint_brush.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestPaintBrush {

// What SIGNAL_CHECK expects for one emission without arguments.
static Array _one_emission() {
	Array result;
	result.push_back(Array());
	return result;
}

TEST_CASE("[PaintBrush] REQ-7: a new brush has the values of the class page") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	CHECK(brush->get_size() == 8);
	CHECK(brush->get_hardness() == doctest::Approx(1.0));
	CHECK(brush->get_opacity() == doctest::Approx(1.0));
	CHECK(brush->get_spacing() == doctest::Approx(0.25));
	CHECK(brush->get_tip().is_null());
}

TEST_CASE("[SceneTree][PaintBrush] REQ-7: size, hardness, opacity and spacing are kept and emit changed") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	SIGNAL_WATCH(brush.ptr(), "changed");

	brush->set_size(12);
	CHECK(brush->get_size() == 12);
	SIGNAL_CHECK("changed", _one_emission());
	brush->set_hardness(0.8);
	CHECK(brush->get_hardness() == doctest::Approx(0.8));
	SIGNAL_CHECK("changed", _one_emission());
	brush->set_opacity(0.75);
	CHECK(brush->get_opacity() == doctest::Approx(0.75));
	SIGNAL_CHECK("changed", _one_emission());
	brush->set_spacing(0.8);
	CHECK(brush->get_spacing() == doctest::Approx(0.8));
	SIGNAL_CHECK("changed", _one_emission());

	SIGNAL_UNWATCH(brush.ptr(), "changed");
}

TEST_CASE("[PaintBrush] REQ-7: the limits themselves are allowed") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	brush->set_size(1);
	CHECK(brush->get_size() == 1);
	brush->set_size(512);
	CHECK(brush->get_size() == 512);
	brush->set_hardness(0.0);
	CHECK(brush->get_hardness() == 0.0f);
	brush->set_hardness(1.0);
	CHECK(brush->get_hardness() == 1.0f);
	brush->set_opacity(0.0);
	CHECK(brush->get_opacity() == 0.0f);
	brush->set_opacity(1.0);
	CHECK(brush->get_opacity() == 1.0f);
	brush->set_spacing(0.05);
	CHECK(brush->get_spacing() == doctest::Approx(0.05));
	brush->set_spacing(10.0);
	CHECK(brush->get_spacing() == 10.0f);
}

TEST_CASE("[SceneTree][PaintBrush] REQ-24: wrong numbers change nothing") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	brush->set_size(12);
	brush->set_hardness(0.5);
	brush->set_opacity(0.5);
	brush->set_spacing(0.5);
	SIGNAL_WATCH(brush.ptr(), "changed");

	ERR_PRINT_OFF;
	brush->set_size(0);
	brush->set_size(-1);
	brush->set_size(513);
	const float wrong_parts[] = { -0.01f, 1.01f, float(Math::NaN), float(Math::INF) };
	for (float wrong : wrong_parts) {
		brush->set_hardness(wrong);
		brush->set_opacity(wrong);
	}
	const float wrong_spacings[] = { 0.0f, 0.04f, 10.1f, -1.0f, float(Math::NaN), float(Math::INF) };
	for (float wrong : wrong_spacings) {
		brush->set_spacing(wrong);
	}
	ERR_PRINT_ON;

	CHECK(brush->get_size() == 12);
	CHECK(brush->get_hardness() == 0.5f);
	CHECK(brush->get_opacity() == 0.5f);
	CHECK(brush->get_spacing() == 0.5f);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(brush.ptr(), "changed");
}

TEST_CASE("[SceneTree][PaintBrush] REQ-7, REQ-24: a tip needs readable pixels") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	Ref<ImageTexture> grass = ImageTexture::create_from_image(Image::create_empty(4, 2, false, Image::FORMAT_RGBA8));

	brush->set_tip(grass);
	CHECK(brush->get_tip() == grass);

	Ref<ImageTexture> empty_texture;
	empty_texture.instantiate();
	Ref<PlaceholderTexture2D> placeholder;
	placeholder.instantiate();
	SIGNAL_WATCH(brush.ptr(), "changed");
	ERR_PRINT_OFF;
	brush->set_tip(empty_texture);
	brush->set_tip(placeholder);
	ERR_PRINT_ON;
	CHECK(brush->get_tip() == grass);
	SIGNAL_CHECK_FALSE("changed");

	brush->set_tip(Ref<Texture2D>());
	CHECK_MESSAGE(brush->get_tip().is_null(), "Without a tip, the brush is round again.");
	SIGNAL_CHECK("changed", _one_emission());
	SIGNAL_UNWATCH(brush.ptr(), "changed");
}

TEST_CASE("[SceneTree][PaintBrush] REQ-7: a brush is saved as a resource") {
	Ref<PaintBrush> brush;
	brush.instantiate();
	brush->set_size(48);
	brush->set_hardness(0.5);
	brush->set_opacity(0.75);
	brush->set_spacing(0.8);

	const String path = TestUtils::get_temp_path("paint_brush.tres");
	REQUIRE(ResourceSaver::save(brush, path) == OK);
	Ref<PaintBrush> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_size() == 48);
	CHECK(loaded->get_hardness() == doctest::Approx(0.5));
	CHECK(loaded->get_opacity() == doctest::Approx(0.75));
	CHECK(loaded->get_spacing() == doctest::Approx(0.8));
	CHECK(loaded->get_tip().is_null());
}

} // namespace TestPaintBrush
