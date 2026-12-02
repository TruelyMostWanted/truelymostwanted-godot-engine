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

#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/renderer_canvas_render.h"

// Friend of RendererCanvasCull (TESTS_ENABLED): runs the cull without a RenderingServer and returns the draw list.
struct RendererCanvasCullTestAccess {
	LocalVector<RID> rids;

	RID create_item(RendererCanvasCull &p_cull, RID p_parent, const Transform2D &p_xform, const Rect2 &p_rect = Rect2(0, 0, 10, 10)) {
		RID item = p_cull.canvas_item_allocate();
		p_cull.canvas_item_initialize(item);
		rids.push_back(item);
		p_cull.canvas_item_set_parent(item, p_parent);
		// Items are interpolated by default; at fraction 0 an interpolated item sits at its previous transform.
		p_cull.canvas_item_set_interpolated(item, false);
		p_cull.canvas_item_set_transform(item, p_xform);
		p_cull.canvas_item_add_rect(item, p_rect, Color(1, 0, 0), false);
		return item;
	}

	// Items in draw order of the z = 0 list.
	Vector<RID> cull(RendererCanvasCull &p_cull, RID p_root, const Transform2D &p_xform, const Rect2 &p_clip) {
		memset(p_cull.z_list, 0, RendererCanvasCull::z_range * sizeof(RendererCanvasRender::Item *));
		memset(p_cull.z_last_list, 0, RendererCanvasCull::z_range * sizeof(RendererCanvasRender::Item *));
		RendererCanvasCull::Item *root = p_cull.canvas_item_owner.get_or_null(p_root);
		p_cull._cull_canvas_item(root, p_xform, p_clip, Color(1, 1, 1, 1), 0, p_cull.z_list, p_cull.z_last_list, nullptr, nullptr, false, 0xFFFFFFFF, Point2(), 1, nullptr);
		Vector<RID> drawn;
		for (RendererCanvasRender::Item *item = p_cull.z_list[-RSE::CANVAS_ITEM_Z_MIN]; item; item = item->next) {
			drawn.push_back(static_cast<RendererCanvasCull::Item *>(item)->self);
		}
		return drawn;
	}

	void free_items(RendererCanvasCull &p_cull) {
		for (const RID &rid : rids) {
			p_cull.canvas_item_owner.free(rid);
		}
		rids.clear();
	}
};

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

static bool _is_drawn(const Vector<RID> &p_drawn, RID p_item) {
	return p_drawn.has(p_item);
}

TEST_CASE("[RendererCanvasCull] Canvas cull drops off-screen items before the Y-sort") {
	RendererCanvasCull cull;
	RendererCanvasCullTestAccess access;
	const Rect2 clip = Rect2(0, 0, 200, 200);

	RID parent = access.create_item(cull, RID(), Transform2D());
	cull.canvas_item_set_sort_children_by_y(parent, true);
	RID on_low = access.create_item(cull, parent, Transform2D(0, Vector2(50, 150)));
	RID on_high = access.create_item(cull, parent, Transform2D(0, Vector2(80, 20)));
	RID off_right = access.create_item(cull, parent, Transform2D(0, Vector2(5000, 50)));
	RID off_above = access.create_item(cull, parent, Transform2D(0, Vector2(50, -3000)));
	RID off_below = access.create_item(cull, parent, Transform2D(0, Vector2(50, 3000)));

	Vector<RID> drawn = access.cull(cull, parent, Transform2D(), clip);
	CHECK(drawn.size() == 3);
	CHECK(drawn.find(parent) == 0);
	CHECK(drawn.find(on_high) == 1);
	CHECK(drawn.find(on_low) == 2);
	CHECK_FALSE(_is_drawn(drawn, off_right));
	CHECK_FALSE(_is_drawn(drawn, off_above));
	CHECK_FALSE(_is_drawn(drawn, off_below));

	// An item that moves on screen is drawn again, in Y order.
	cull.canvas_item_set_transform(off_above, Transform2D(0, Vector2(50, 100)));
	drawn = access.cull(cull, parent, Transform2D(), clip);
	CHECK(drawn.size() == 4);
	CHECK(drawn.find(on_high) == 1);
	CHECK(drawn.find(off_above) == 2);
	CHECK(drawn.find(on_low) == 3);

	// A hidden item is not drawn.
	cull.canvas_item_set_visible(off_above, false);
	drawn = access.cull(cull, parent, Transform2D(), clip);
	CHECK_FALSE(_is_drawn(drawn, off_above));

	access.free_items(cull);
}

TEST_CASE("[RendererCanvasCull] Canvas cull with a rotated Y-sort parent") {
	RendererCanvasCull cull;
	RendererCanvasCullTestAccess access;
	const Rect2 clip = Rect2(0, 0, 200, 200);

	// Rotated by 90 degrees: local (x, y) is at (100 - y, 100 + x) on screen.
	const Transform2D parent_xform = Transform2D(Math::PI / 2, Vector2(100, 100));
	RID parent = access.create_item(cull, RID(), parent_xform);
	cull.canvas_item_set_sort_children_by_y(parent, true);
	RID on_a = access.create_item(cull, parent, Transform2D(0, Vector2(50, 0)));
	RID off_b = access.create_item(cull, parent, Transform2D(0, Vector2(0, 150)));
	RID on_c = access.create_item(cull, parent, Transform2D(0, Vector2(0, -50)));
	RID off_d = access.create_item(cull, parent, Transform2D(0, Vector2(-1000, 0)));
	RID off_e = access.create_item(cull, parent, Transform2D(0, Vector2(500, 0)));

	const Vector<RID> drawn = access.cull(cull, parent, Transform2D(), clip);
	CHECK(drawn.size() == 3);
	CHECK(drawn.find(on_c) == 0);
	CHECK(drawn.find(parent) == 1);
	CHECK(drawn.find(on_a) == 2);
	CHECK_FALSE(_is_drawn(drawn, off_b));
	CHECK_FALSE(_is_drawn(drawn, off_d));
	CHECK_FALSE(_is_drawn(drawn, off_e));

	access.free_items(cull);
}

TEST_CASE("[RendererCanvasCull] Canvas cull keeps update_when_visible and interpolated items exact in a Y-sort parent") {
	RendererCanvasCull cull;
	RendererCanvasCullTestAccess access;
	cull.set_physics_interpolation_enabled(true);
	const Rect2 clip = Rect2(0, 0, 200, 200);

	RID parent = access.create_item(cull, RID(), Transform2D());
	cull.canvas_item_set_sort_children_by_y(parent, true);
	RID update_on = access.create_item(cull, parent, Transform2D(0, Vector2(50, 50)));
	RID update_off = access.create_item(cull, parent, Transform2D(0, Vector2(5000, 50)));
	cull.canvas_item_set_update_when_visible(update_on, true);
	cull.canvas_item_set_update_when_visible(update_off, true);

	// The previous transform is on screen and the current one is off screen: the fraction 0 uses the previous one.
	RID moving = access.create_item(cull, parent, Transform2D(0, Vector2(60, 60)));
	cull.canvas_item_set_interpolated(moving, true);
	cull.canvas_item_set_transform(moving, Transform2D(0, Vector2(60, 60)));
	cull.canvas_item_reset_physics_interpolation(moving);
	cull.canvas_item_set_transform(moving, Transform2D(0, Vector2(5000, 60)));
	RID interpolated_off = access.create_item(cull, parent, Transform2D(0, Vector2(5000, 70)));
	cull.canvas_item_set_interpolated(interpolated_off, true);
	cull.canvas_item_set_transform(interpolated_off, Transform2D(0, Vector2(5000, 70)));
	cull.canvas_item_reset_physics_interpolation(interpolated_off);

	const Vector<RID> drawn = access.cull(cull, parent, Transform2D(), clip);
	CHECK(_is_drawn(drawn, update_on));
	CHECK_FALSE(_is_drawn(drawn, update_off));
	CHECK(_is_drawn(drawn, moving));
	CHECK_FALSE(_is_drawn(drawn, interpolated_off));

	access.free_items(cull);
}

TEST_CASE("[RendererCanvasCull] Canvas cull skips off-screen leaves of a parent with 8 or more children") {
	RendererCanvasCull cull;
	RendererCanvasCullTestAccess access;
	cull.set_physics_interpolation_enabled(true);
	const Rect2 clip = Rect2(0, 0, 200, 200);

	for (const bool rotated : { false, true }) {
		for (const int child_count : { 3, 8, 12 }) {
			const Transform2D parent_xform = rotated ? Transform2D(Math::PI / 2, Vector2(100, 100)) : Transform2D(0, Vector2(20, 20));
			RID parent = access.create_item(cull, RID(), parent_xform);
			Vector<RID> children;
			Vector<RID> expected;
			expected.push_back(parent);
			for (int i = 0; i < child_count; i++) {
				// Every second child is far away, the others spread over the view.
				const Vector2 pos = i % 2 == 0 ? Vector2(i * 8, i * 6) : Vector2(3000 + i * 10, -2000 - i * 10);
				RID child = access.create_item(cull, parent, Transform2D(0, pos));
				if (i % 3 == 0) {
					cull.canvas_item_set_update_when_visible(child, true);
				}
				if (i % 5 == 0) {
					// Interpolated with the previous transform equal to the current one.
					cull.canvas_item_set_interpolated(child, true);
					cull.canvas_item_set_transform(child, Transform2D(0, pos));
					cull.canvas_item_reset_physics_interpolation(child);
				}
				children.push_back(child);
				if (i % 2 == 0) {
					expected.push_back(child);
				}
			}

			// Twice: the second pass uses the cached rects of the leaves.
			for (int pass = 0; pass < 2; pass++) {
				const Vector<RID> drawn = access.cull(cull, parent, Transform2D(), clip);
				CHECK_MESSAGE(drawn.size() == expected.size(), "rotated=", rotated, " children=", child_count, " pass=", pass);
				for (const RID &rid : expected) {
					CHECK(_is_drawn(drawn, rid));
				}
			}

			// A leaf that moves on screen after the first pass is drawn.
			cull.canvas_item_set_transform(children[1], Transform2D(0, Vector2(30, 30)));
			Vector<RID> drawn = access.cull(cull, parent, Transform2D(), clip);
			CHECK(_is_drawn(drawn, children[1]));
			CHECK(drawn.size() == expected.size() + 1);

			// A leaf whose rect grows over the view is drawn.
			if (child_count > 5) {
				cull.canvas_item_clear(children[5]);
				cull.canvas_item_add_rect(children[5], Rect2(-3000, -2000, 10000, 10000), Color(0, 1, 0), false);
				drawn = access.cull(cull, parent, Transform2D(), clip);
				CHECK(_is_drawn(drawn, children[5]));
			}

			// Hidden leaves are not drawn.
			cull.canvas_item_set_visible(children[0], false);
			drawn = access.cull(cull, parent, Transform2D(), clip);
			CHECK_FALSE(_is_drawn(drawn, children[0]));

			access.free_items(cull);
		}
	}
}

} // namespace TestCanvasCommandCull
