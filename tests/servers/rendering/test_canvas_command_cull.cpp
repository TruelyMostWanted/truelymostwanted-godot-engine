/**************************************************************************/
/*  test_canvas_command_cull.cpp                                          */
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

TEST_FORCE_LINK(test_canvas_command_cull)

#include "servers/rendering/renderer_canvas_render.h"

namespace TestCanvasCommandCull {

TEST_CASE("[RendererCanvasRender] Command cull rect with an identity transform") {
	const Rect2 screen = Rect2(0, 0, 100, 50);
	Rect2 local;
	REQUIRE(RendererCanvasRender::get_command_cull_rect(screen, Transform2D(), local));
	CHECK(local.is_equal_approx(screen));
	CHECK(local.intersects(Rect2(90, 40, 20, 20)));
	CHECK_FALSE(local.intersects(Rect2(100, 0, 10, 10)));
	CHECK_FALSE(local.intersects(Rect2(-10, -10, 10, 10)));
}

TEST_CASE("[RendererCanvasRender] Command cull rect with a scaled and moved transform") {
	const Rect2 screen = Rect2(0, 0, 100, 100);
	// Local unit = 4 pixels, local origin at pixel (-200, 0), like a TileMapLayer row that starts left of the screen.
	Transform2D xform = Transform2D(0, Size2(4, 4), 0, Vector2(-200, 0));
	Rect2 local;
	REQUIRE(RendererCanvasRender::get_command_cull_rect(screen, xform, local));
	CHECK(local.is_equal_approx(Rect2(50, 0, 25, 25)));
	CHECK(local.intersects(Rect2(60, 10, 1, 1)));
	CHECK_FALSE(local.intersects(Rect2(0, 0, 50, 10)));
	CHECK_FALSE(local.intersects(Rect2(75, 0, 10, 10)));
}

TEST_CASE("[RendererCanvasRender] Command cull rect keeps every point of a rotated transform") {
	const Rect2 screen = Rect2(0, 0, 100, 100);
	Transform2D xform = Transform2D(Math::PI / 4, Vector2(50, 50));
	Rect2 local;
	REQUIRE(RendererCanvasRender::get_command_cull_rect(screen, xform, local));
	// Every screen corner maps into the local rect, so no visible command is culled.
	const Transform2D inverse = xform.affine_inverse();
	CHECK(local.grow(CMP_EPSILON).has_point(inverse.xform(Vector2(0, 0))));
	CHECK(local.grow(CMP_EPSILON).has_point(inverse.xform(Vector2(100, 0))));
	CHECK(local.grow(CMP_EPSILON).has_point(inverse.xform(Vector2(0, 100))));
	CHECK(local.grow(CMP_EPSILON).has_point(inverse.xform(Vector2(100, 100))));
	CHECK_FALSE(local.intersects(Rect2(200, 200, 10, 10)));
}

TEST_CASE("[RendererCanvasRender] Command cull rect is off for a degenerate transform") {
	const Rect2 screen = Rect2(0, 0, 100, 100);
	Rect2 local;
	CHECK_FALSE(RendererCanvasRender::get_command_cull_rect(screen, Transform2D(0, Size2(0, 1), 0, Vector2()), local));
	CHECK_FALSE(RendererCanvasRender::get_command_cull_rect(screen, Transform2D(0, Size2(Math::NaN, 1), 0, Vector2()), local));
}

} // namespace TestCanvasCommandCull
