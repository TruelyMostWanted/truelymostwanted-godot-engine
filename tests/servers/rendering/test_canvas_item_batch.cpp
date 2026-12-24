/**************************************************************************/
/*  test_canvas_item_batch.cpp                                            */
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

TEST_FORCE_LINK(test_canvas_item_batch)

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/rendering/dummy/rasterizer_canvas_dummy.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"

namespace TestCanvasItemBatch {

using Item = RendererCanvasCull::Item;
using Command = RendererCanvasRender::Item::Command;

// Keeps every polygon that would go to the GPU.
class RecordingCanvas : public RasterizerCanvasDummy {
public:
	struct RecordedPolygon {
		Vector<int> indices;
		Vector<Vector2> points;
		Vector<Color> colors;
		Vector<Vector2> uvs;
		Vector<float> multiply_first; // Only of a draw batch.
	};
	LocalVector<RecordedPolygon> polygons;

	PolygonID request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Vector<int> &p_bones = Vector<int>(), const Vector<float> &p_weights = Vector<float>(), int p_count = -1) override {
		RecordedPolygon polygon;
		polygon.indices = p_indices;
		if (p_count >= 0 && !p_indices.is_empty()) {
			polygon.indices.resize(p_count);
		}
		polygon.points = p_points;
		polygon.colors = p_colors;
		polygon.uvs = p_uvs;
		polygons.push_back(polygon);
		return polygons.size(); // 0 means no polygon.
	}

	PolygonID request_batch_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Vector<float> &p_multiply_first) override {
		const PolygonID id = RasterizerCanvasDummy::request_batch_polygon(p_indices, p_points, p_colors, p_uvs, p_multiply_first);
		polygons[polygons.size() - 1].multiply_first = p_multiply_first;
		return id;
	}
};

// One corner of a triangle or one end of a thin line, as it lands on the canvas item.
struct Corner {
	Vector2 point;
	Color color;
	Vector2 uv;
	bool is_line = false;
};

// The order in which the GPU uses `p_count` points: 3 per triangle or 2 per line.
static Vector<int> get_corner_order(RSE::PrimitiveType p_primitive, int p_count) {
	Vector<int> order;
	switch (p_primitive) {
		case RSE::PRIMITIVE_LINE_STRIP: {
			for (int i = 0; i + 1 < p_count; i++) {
				order.append_array({ i, i + 1 });
			}
		} break;
		case RSE::PRIMITIVE_TRIANGLE_STRIP: {
			for (int i = 0; i + 2 < p_count; i++) {
				if (i % 2 == 0) {
					order.append_array({ i, i + 1, i + 2 });
				} else {
					order.append_array({ i + 1, i, i + 2 });
				}
			}
		} break;
		default: {
			for (int i = 0; i < p_count; i++) {
				order.push_back(i);
			}
		} break;
	}
	return order;
}

// Takes the canvas renderer of the test program away and puts it back at the end.
struct CanvasRendererSwap {
	RendererCanvasRender *previous = RendererCanvasRender::singleton;

	CanvasRendererSwap() { RendererCanvasRender::singleton = nullptr; }
	~CanvasRendererSwap() { RendererCanvasRender::singleton = previous; }
};

// The canvas items of the rendering server, with a canvas renderer that records. Only one may exist at a time.
struct BatchCanvas {
	CanvasRendererSwap swap; // Before `renderer`, which registers itself and leaves no renderer behind.
	RecordingCanvas renderer;
	RendererCanvasCull &cull = *RSG::canvas; // A second one would take the place of this one.
	RID item;

	RID create_item() {
		RID rid = cull.canvas_item_allocate();
		cull.canvas_item_initialize(rid);
		return rid;
	}

	const Command *get_commands(RID p_item) {
		return cull.canvas_item_owner.get_or_null(p_item)->commands;
	}

	Vector<int> get_types(RID p_item) {
		Vector<int> types;
		for (const Command *c = get_commands(p_item); c; c = c->next) {
			types.push_back(c->type);
		}
		return types;
	}
	Vector<int> get_types() { return get_types(item); }

	// Commands that draw something.
	int count_draws() {
		int count = 0;
		for (int type : get_types()) {
			if (type != Command::TYPE_TRANSFORM && type != Command::TYPE_CLIP_IGNORE && type != Command::TYPE_ANIMATION_SLICE) {
				count++;
			}
		}
		return count;
	}

	// The transform that the renderer has after all commands.
	Transform2D get_last_transform() {
		Transform2D xform;
		for (const Command *c = get_commands(item); c; c = c->next) {
			if (c->type == Command::TYPE_TRANSFORM) {
				xform = static_cast<const Item::CommandTransform *>(c)->xform;
			}
		}
		return xform;
	}

	// The primitive types of all polygon commands.
	Vector<int> get_primitives() {
		Vector<int> primitives;
		for (const Command *c = get_commands(item); c; c = c->next) {
			if (c->type == Command::TYPE_POLYGON) {
				primitives.push_back(static_cast<const Item::CommandPolygon *>(c)->primitive);
			}
		}
		return primitives;
	}

	// All triangles and thin lines in draw order. `p_visible_slice` is the animation slice that is shown, all commands of the
	// others are skipped like in the renderers.
	Vector<Corner> get_picture(int p_visible_slice = -1) {
		static const int quad[6] = { 0, 1, 2, 0, 2, 3 };
		Vector<Corner> picture;
		Transform2D xform;
		int slice = -1;
		for (const Command *c = get_commands(item); c; c = c->next) {
			if (c->type == Command::TYPE_ANIMATION_SLICE) {
				slice++;
				continue;
			}
			if (slice >= 0 && slice != p_visible_slice) {
				continue;
			}
			switch (c->type) {
				case Command::TYPE_TRANSFORM: {
					xform = static_cast<const Item::CommandTransform *>(c)->xform;
				} break;
				case Command::TYPE_RECT: {
					const Item::CommandRect *rect = static_cast<const Item::CommandRect *>(c);
					const Rect2 r = rect->rect.abs();
					const Vector2 uvs[4] = { Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1) };
					for (int i : quad) {
						picture.push_back({ xform.xform(r.position + r.size * uvs[i]), rect->modulate, uvs[i] });
					}
				} break;
				case Command::TYPE_PRIMITIVE: {
					const Item::CommandPrimitive *primitive = static_cast<const Item::CommandPrimitive *>(c);
					const int count = primitive->point_count == 4 ? 6 : primitive->point_count;
					for (int i = 0; i < count; i++) {
						picture.push_back({ xform.xform(primitive->points[quad[i]]), primitive->colors[quad[i]], primitive->uvs[quad[i]], count == 2 });
					}
				} break;
				case Command::TYPE_POLYGON: {
					const Item::CommandPolygon *polygon = static_cast<const Item::CommandPolygon *>(c);
					REQUIRE(polygon->polygon.polygon_id != 0);
					const RecordingCanvas::RecordedPolygon &recorded = renderer.polygons[polygon->polygon.polygon_id - 1];
					const int count = recorded.indices.is_empty() ? recorded.points.size() : recorded.indices.size();
					for (int i : get_corner_order(polygon->primitive, count)) {
						const int index = recorded.indices.is_empty() ? i : recorded.indices[i];
						Corner corner;
						corner.is_line = polygon->primitive == RSE::PRIMITIVE_LINES || polygon->primitive == RSE::PRIMITIVE_LINE_STRIP;
						corner.point = xform.xform(recorded.points[index]);
						corner.color = Color(1, 1, 1, 1);
						if (recorded.colors.size() == 1) {
							corner.color = recorded.colors[0];
						} else if (!recorded.colors.is_empty()) {
							corner.color = recorded.colors[index];
						}
						if (!recorded.uvs.is_empty()) {
							corner.uv = recorded.uvs[index];
						}
						picture.push_back(corner);
					}
				} break;
				default: {
				} break;
			}
		}
		return picture;
	}

	BatchCanvas() {
		item = create_item();
	}
	~BatchCanvas() {
		if (item.is_valid()) {
			cull.canvas_item_owner.free(item);
		}
	}
};

// Counts the errors and keeps the texts of the last one.
struct ErrorRecorder {
	ErrorHandlerList handler;
	int count = 0;
	String error;
	String message;

	static void _record(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorRecorder *self = static_cast<ErrorRecorder *>(p_self);
		self->count++;
		self->error = String::utf8(p_error);
		self->message = String::utf8(p_message);
	}

	ErrorRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static void check_same_picture(const Vector<Corner> &p_measured, const Vector<Corner> &p_expected) {
	REQUIRE(p_measured.size() == p_expected.size());
	bool same_points = true;
	bool same_colors = true;
	bool same_uvs = true;
	bool same_kinds = true;
	for (int i = 0; i < p_measured.size(); i++) {
		same_points = same_points && p_measured[i].point.is_equal_approx(p_expected[i].point);
		same_colors = same_colors && p_measured[i].color.is_equal_approx(p_expected[i].color);
		same_uvs = same_uvs && p_measured[i].uv.is_equal_approx(p_expected[i].uv);
		same_kinds = same_kinds && p_measured[i].is_line == p_expected[i].is_line;
	}
	CHECK(same_points);
	CHECK(same_colors);
	CHECK(same_uvs);
	CHECK(same_kinds);
}

static const RID fake_texture = RID::from_uint64(1);
static const Rect2 unit_rect = Rect2(0, 0, 10, 10);

static void add_filled_shapes(RendererCanvasCull &p_cull, RID p_item) {
	const Vector<Vector2> triangle = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8) };
	const Vector<Vector2> quad = { Vector2(0, 0), Vector2(8, 0), Vector2(8, 8), Vector2(0, 8) };
	const Vector<Vector2> quad_uvs = { Vector2(0, 0), Vector2(0.5, 0), Vector2(0.5, 0.5), Vector2(0, 0.5) };
	const Vector<Color> quad_colors = { Color(1, 0, 0), Color(0, 1, 0), Color(0, 0, 1), Color(1, 1, 0, 0.5) };

	// Without UVs first: the UVs of the row begin later.
	p_cull.canvas_item_add_circle(p_item, Vector2(5, 5), 6, Color(1, 1, 0, 0.5), false);
	p_cull.canvas_item_add_rect(p_item, Rect2(90, 112, 20, 4), Color(0.2, 0.8, 0.2), false);
	p_cull.canvas_item_add_rect(p_item, Rect2(20, 20, -10, -5), Color(1, 0, 1), false);
	p_cull.canvas_item_add_ellipse(p_item, Vector2(-5, 5), 6, 3, Color(0, 1, 1), false);
	p_cull.canvas_item_add_polygon(p_item, quad, quad_colors, quad_uvs);
	p_cull.canvas_item_add_polygon(p_item, triangle, { Color(0.5, 0.5, 0.5) });
	p_cull.canvas_item_add_polygon(p_item, triangle, Vector<Color>());
	p_cull.canvas_item_add_triangle_array(p_item, { 0, 1, 2, 0, 2, 3 }, quad, quad_colors);
	p_cull.canvas_item_add_triangle_array(p_item, { 0, 1, 2, 0, 2, 3 }, quad, quad_colors, quad_uvs, Vector<int>(), Vector<float>(), RID(), 1);
	p_cull.canvas_item_add_triangle_array(p_item, Vector<int>(), triangle, { Color(0, 0, 1) });
	p_cull.canvas_item_add_primitive(p_item, triangle, { Color(1, 0, 0) }, Vector<Vector2>(), RID());
	p_cull.canvas_item_add_primitive(p_item, quad, quad_colors, quad_uvs, RID());
	p_cull.canvas_item_add_primitive(p_item, quad, Vector<Color>(), Vector<Vector2>(), RID());
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] The recorder gets the polygons and leaves the test program as it was") {
	RendererCanvasRender *renderer = RendererCanvasRender::singleton;
	REQUIRE(renderer != nullptr);
	{
		BatchCanvas canvas;
		CHECK(RendererCanvasRender::singleton == &canvas.renderer);
		canvas.cull.canvas_item_add_circle(canvas.item, Vector2(5, 5), 6, Color(1, 1, 0), false);
		CHECK(canvas.renderer.polygons.size() == 1);
	}
	CHECK(RendererCanvasRender::singleton == renderer);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] An item keeps data for batches only if it uses one") {
	BatchCanvas canvas;
	const Item *item = canvas.cull.canvas_item_owner.get_or_null(canvas.item);
	canvas.cull.canvas_item_add_set_transform(canvas.item, Transform2D(0, Vector2(5, 5)));
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_add_animation_slice(canvas.item, 1, 0, 0.5, 0);
	CHECK(item->batch == nullptr);
	CHECK(item->transform_state == nullptr);

	canvas.cull.canvas_item_batch_start(canvas.item);
	CHECK(item->batch != nullptr);
	CHECK(item->transform_state != nullptr);
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK(item->batch == nullptr);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] One filled rectangle is sent as in the data model") {
	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, Rect2(90, 112, 20, 4), Color(0.2, 0.8, 0.2), false);
	CHECK_MESSAGE(canvas.get_types().is_empty(), "Shapes are not visible before the end.");
	canvas.cull.canvas_item_batch_end(canvas.item);

	REQUIRE((canvas.get_types() == Vector<int>({ Command::TYPE_POLYGON })));
	const Item::CommandPolygon *command = static_cast<const Item::CommandPolygon *>(canvas.get_commands(canvas.item));
	CHECK(command->primitive == RSE::PRIMITIVE_TRIANGLES);
	CHECK(command->texture.is_null());

	REQUIRE(canvas.renderer.polygons.size() == 1);
	const RecordingCanvas::RecordedPolygon &polygon = canvas.renderer.polygons[0];
	const Color green = Color(0.2, 0.8, 0.2);
	CHECK((polygon.points == Vector<Vector2>({ Vector2(90, 112), Vector2(110, 112), Vector2(110, 116), Vector2(90, 116) })));
	CHECK((polygon.colors == Vector<Color>({ green, green, green, green })));
	CHECK((polygon.uvs == Vector<Vector2>({ Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1) })));
	CHECK((polygon.indices == Vector<int>({ 0, 1, 2, 0, 2, 3 })));
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-3: Filled shapes join and give the same picture in the same order") {
	Vector<Corner> expected;
	{
		BatchCanvas canvas;
		add_filled_shapes(canvas.cull, canvas.item);
		CHECK(canvas.count_draws() == 13);
		expected = canvas.get_picture();
	}

	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	add_filled_shapes(canvas.cull, canvas.item);
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK((canvas.get_types() == Vector<int>({ Command::TYPE_POLYGON })));
	check_same_picture(canvas.get_picture(), expected);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-3: 2000 circles are one polygon") {
	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	for (int i = 0; i < 2000; i++) {
		canvas.cull.canvas_item_add_circle(canvas.item, Vector2(i % 50, i / 50) * 24.0, 6, Color(1, 1, 0), false);
	}
	canvas.cull.canvas_item_batch_end(canvas.item);

	REQUIRE(canvas.renderer.polygons.size() == 1);
	CHECK(canvas.count_draws() == 1);
	// A circle has 66 points and 192 indices.
	CHECK(canvas.renderer.polygons[0].points.size() == 2000 * 66);
	CHECK(canvas.renderer.polygons[0].indices.size() == 2000 * 192);
	CHECK_MESSAGE(canvas.renderer.polygons[0].uvs.is_empty(), "No shape has UVs.");
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-4: Each shape has its own transform") {
	const Transform2D before = Transform2D(0.5, Vector2(100, 50));
	const Transform2D turned = Transform2D(1.0, Size2(1, 0.5), 0, Vector2(30, 40));
	const Transform2D last = Transform2D(-0.25, Size2(2, 3), 0, Vector2(-7, 9));

	Vector<Corner> expected;
	for (const bool batched : { false, true }) {
		BatchCanvas canvas;
		RendererCanvasCull &cull = canvas.cull;
		const RID item = canvas.item;
		cull.canvas_item_add_set_transform(item, before);
		if (batched) {
			cull.canvas_item_batch_start(item);
		}
		cull.canvas_item_add_rect(item, unit_rect, Color(1, 0, 0), false);
		cull.canvas_item_add_set_transform(item, turned);
		cull.canvas_item_add_circle(item, Vector2(), 6, Color(0, 1, 0), false);
		cull.canvas_item_add_set_transform(item, last);
		cull.canvas_item_add_rect(item, unit_rect, Color(0, 0, 1), false);
		if (batched) {
			cull.canvas_item_batch_end(item);
		}
		// Drawn after the batch, with the last transform.
		cull.canvas_item_add_rect(item, unit_rect, Color(1, 1, 1), false);

		CHECK(canvas.get_last_transform() == last);
		if (batched) {
			CHECK(canvas.count_draws() == 2);
			check_same_picture(canvas.get_picture(), expected);
		} else {
			CHECK(canvas.count_draws() == 4);
			expected = canvas.get_picture();
		}
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-7: Everything that cannot join ends the row and stays in order") {
	const Vector<Vector2> triangle = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8) };
	const Vector<Color> white = { Color(1, 1, 1) };
	const Transform2D moved = Transform2D(0, Vector2(50, 60));

	// Particles need a particles storage, they are checked in the test project.
	for (int kind = 0; kind < 14; kind++) {
		CAPTURE(kind);
		BatchCanvas canvas;
		RendererCanvasCull &cull = canvas.cull;
		const RID item = canvas.item;
		int expected = Command::TYPE_RECT;

		cull.canvas_item_batch_start(item);
		cull.canvas_item_add_set_transform(item, moved);
		cull.canvas_item_add_rect(item, unit_rect, Color(1, 0, 0), false);
		switch (kind) {
			case 0: {
				cull.canvas_item_add_texture_rect(item, unit_rect, fake_texture);
			} break;
			case 1: {
				cull.canvas_item_add_texture_rect_region(item, unit_rect, fake_texture, unit_rect);
			} break;
			case 2: {
				cull.canvas_item_add_msdf_texture_rect_region(item, unit_rect, fake_texture, unit_rect);
			} break;
			case 3: {
				cull.canvas_item_add_lcd_texture_rect_region(item, unit_rect, fake_texture, unit_rect);
			} break;
			case 4: {
				cull.canvas_item_add_nine_patch(item, unit_rect, unit_rect, fake_texture, Vector2(1, 1), Vector2(1, 1));
				expected = Command::TYPE_NINEPATCH;
			} break;
			case 5: {
				cull.canvas_item_add_mesh(item, RID::from_uint64(2));
				expected = Command::TYPE_MESH;
			} break;
			case 6: {
				cull.canvas_item_add_multimesh(item, RID::from_uint64(2));
				expected = Command::TYPE_MULTIMESH;
			} break;
			case 7: {
				cull.canvas_item_add_clip_ignore(item, true);
				expected = Command::TYPE_CLIP_IGNORE;
			} break;
			case 8: {
				cull.canvas_item_add_animation_slice(item, 1, 0, 0.5, 0);
				expected = Command::TYPE_ANIMATION_SLICE;
			} break;
			case 9: {
				cull.canvas_item_add_polygon(item, triangle, white, triangle, fake_texture);
				expected = Command::TYPE_POLYGON;
			} break;
			case 10: {
				cull.canvas_item_add_primitive(item, triangle, white, triangle, fake_texture);
				expected = Command::TYPE_PRIMITIVE;
			} break;
			case 11: {
				cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, triangle, white, triangle, Vector<int>(), Vector<float>(), fake_texture);
				expected = Command::TYPE_POLYGON;
			} break;
			case 12: {
				Vector<int> bones;
				bones.resize_initialized(12);
				Vector<float> weights;
				weights.resize_initialized(12);
				cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, triangle, white, Vector<Vector2>(), bones, weights);
				expected = Command::TYPE_POLYGON;
			} break;
			case 13: {
				cull.canvas_item_add_primitive(item, { Vector2(1, 1) }, white, Vector<Vector2>(), RID());
				expected = Command::TYPE_PRIMITIVE;
			} break;
		}
		cull.canvas_item_add_rect(item, unit_rect, Color(0, 0, 1), false);
		cull.canvas_item_batch_end(item);

		// The row has its transform in the points, everything else needs the transform command.
		CHECK((canvas.get_types() == Vector<int>({ Command::TYPE_POLYGON, Command::TYPE_TRANSFORM, expected, Command::TYPE_TRANSFORM, Command::TYPE_POLYGON, Command::TYPE_TRANSFORM })));
		CHECK(canvas.get_last_transform() == moved);
		REQUIRE(canvas.renderer.polygons.size() >= 2);
		const RecordingCanvas::RecordedPolygon &last_row = canvas.renderer.polygons[canvas.renderer.polygons.size() - 1];
		REQUIRE(last_row.points.size() == 4);
		CHECK(last_row.points[0] == Vector2(50, 60));
		CHECK(last_row.colors[0] == Color(0, 0, 1));
	}
}

// Draws the same shapes without and with a batch. Both must give the same picture, the batch as `p_rows`.
static void check_rows(void (*p_add_shapes)(RendererCanvasCull &, RID), int p_single_draws, const Vector<int> &p_rows) {
	Vector<Corner> expected;
	{
		BatchCanvas canvas;
		p_add_shapes(canvas.cull, canvas.item);
		CHECK(canvas.count_draws() == p_single_draws);
		expected = canvas.get_picture();
		CHECK_FALSE(expected.is_empty());
	}

	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	p_add_shapes(canvas.cull, canvas.item);
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK(canvas.count_draws() == p_rows.size());
	CHECK((canvas.get_primitives() == p_rows));
	check_same_picture(canvas.get_picture(), expected);
}

static const Vector<Vector2> &get_open_path() {
	static const Vector<Vector2> path = { Vector2(0, 0), Vector2(20, 0), Vector2(20, 15) };
	return path;
}

static const Vector<Vector2> &get_closed_path() {
	static const Vector<Vector2> path = { Vector2(0, 0), Vector2(20, 0), Vector2(20, 15), Vector2(0, 0) };
	return path;
}

static void add_wide_lines(RendererCanvasCull &p_cull, RID p_item) {
	const Vector<Color> three_colors = { Color(1, 0, 0), Color(0, 1, 0, 0.5), Color(0, 0, 1) };
	p_cull.canvas_item_add_circle(p_item, Vector2(5, 5), 6, Color(1, 1, 0, 0.5), false);
	p_cull.canvas_item_add_line(p_item, Vector2(1, 2), Vector2(9, 7), Color(1, 0, 0, 0.5), 2);
	p_cull.canvas_item_add_line(p_item, Vector2(1, 2), Vector2(9, 7), Color(0, 0, 1), 0);
	p_cull.canvas_item_add_multiline(p_item, { Vector2(0, 0), Vector2(5, 5), Vector2(9, 0), Vector2(9, 9) }, { Color(0, 1, 1) }, 3);
	p_cull.canvas_item_add_multiline(p_item, { Vector2(0, 0), Vector2(5, 5), Vector2(9, 0), Vector2(9, 9) }, { Color(0, 1, 1), Color(1, 0, 1) }, 3);
	p_cull.canvas_item_add_set_transform(p_item, Transform2D(0.5, Size2(2, 1), 0, Vector2(30, 40)));
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), three_colors, 2);
	p_cull.canvas_item_add_polyline(p_item, get_closed_path(), { Color(1, 1, 1) }, 2);
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), Vector<Color>(), 2);
	p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0.2, 0.8, 0.2), false);
}

static void add_smooth_shapes(RendererCanvasCull &p_cull, RID p_item) {
	p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 0, 0), false);
	p_cull.canvas_item_add_rect(p_item, Rect2(5, 5, 10, 10), Color(0, 1, 0, 0.5), true);
	p_cull.canvas_item_add_rect(p_item, Rect2(5, 5, 0.5, 8), Color(0, 1, 0), true);
	p_cull.canvas_item_add_circle(p_item, Vector2(5, 5), 6, Color(1, 1, 0), true);
	p_cull.canvas_item_add_set_transform(p_item, Transform2D(0.5, Size2(2, 1), 0, Vector2(30, 40)));
	p_cull.canvas_item_add_ellipse(p_item, Vector2(5, 5), 6, 3, Color(1, 0, 1), true);
	p_cull.canvas_item_add_line(p_item, Vector2(1, 2), Vector2(9, 7), Color(1, 0, 0), 4, true);
	p_cull.canvas_item_add_line(p_item, Vector2(1, 2), Vector2(9, 7), Color(1, 0, 0), 0.5, true);
	p_cull.canvas_item_add_multiline(p_item, { Vector2(0, 0), Vector2(5, 5), Vector2(9, 0), Vector2(9, 9) }, { Color(0, 1, 1) }, 3, true);
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), { Color(1, 0, 0), Color(0, 1, 0), Color(0, 0, 1) }, 2, true);
	p_cull.canvas_item_add_polyline(p_item, get_closed_path(), { Color(1, 1, 1) }, 2, true);
	p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0, 0, 1), false);
}

static void add_thin_lines(RendererCanvasCull &p_cull, RID p_item) {
	const Vector<Color> two_colors = { Color(1, 0, 0), Color(0, 1, 0, 0.5) };
	p_cull.canvas_item_add_line(p_item, Vector2(1, 2), Vector2(9, 7), Color(1, 0, 0));
	p_cull.canvas_item_add_multiline(p_item, { Vector2(0, 0), Vector2(5, 5), Vector2(9, 0), Vector2(9, 9) }, { Color(0, 1, 1) });
	p_cull.canvas_item_add_multiline(p_item, { Vector2(0, 0), Vector2(5, 5), Vector2(9, 0), Vector2(9, 9) }, two_colors);
	p_cull.canvas_item_add_set_transform(p_item, Transform2D(0.5, Size2(2, 1), 0, Vector2(30, 40)));
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), { Color(1, 1, 0) });
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), { Color(1, 0, 0), Color(0, 1, 0), Color(0, 0, 1) });
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), two_colors); // The last color is used again.
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), Vector<Color>());
	p_cull.canvas_item_add_primitive(p_item, { Vector2(1, 1), Vector2(5, 5) }, two_colors, { Vector2(0, 0), Vector2(1, 1) }, RID());
	p_cull.canvas_item_add_primitive(p_item, { Vector2(1, 1), Vector2(5, 5) }, Vector<Color>(), Vector<Vector2>(), RID());
}

static void add_thin_and_filled(RendererCanvasCull &p_cull, RID p_item) {
	p_cull.canvas_item_add_line(p_item, Vector2(0, 0), Vector2(9, 9), Color(1, 0, 0));
	p_cull.canvas_item_add_line(p_item, Vector2(9, 0), Vector2(0, 9), Color(1, 0, 0));
	p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0, 1, 0), false);
	p_cull.canvas_item_add_line(p_item, Vector2(0, 0), Vector2(9, 9), Color(0, 1, 0), 2);
	p_cull.canvas_item_add_polyline(p_item, get_open_path(), { Color(0, 0, 1) });
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-2: Lines and outlines with a width join the filled shapes") {
	// Each line of a multiline is a command without a batch.
	check_rows(add_wide_lines, 11, { RSE::PRIMITIVE_TRIANGLES });
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-2: A line and an outline are sent as triangles") {
	BatchCanvas canvas;
	const Color red = Color(1, 0, 0);
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_line(canvas.item, Vector2(0, 0), Vector2(10, 0), red, 2);
	canvas.cull.canvas_item_add_polyline(canvas.item, { Vector2(0, 0), Vector2(10, 0) }, { red }, 2);
	canvas.cull.canvas_item_batch_end(canvas.item);

	REQUIRE(canvas.renderer.polygons.size() == 1);
	const RecordingCanvas::RecordedPolygon &polygon = canvas.renderer.polygons[0];
	CHECK((polygon.points == Vector<Vector2>({ Vector2(0, 1), Vector2(0, -1), Vector2(10, -1), Vector2(10, 1), Vector2(0, -1), Vector2(0, 1), Vector2(10, -1), Vector2(10, 1) })));
	CHECK((polygon.indices == Vector<int>({ 0, 1, 2, 0, 2, 3, 4, 5, 6, 6, 5, 7 })));
	CHECK((polygon.colors == Vector<Color>({ red, red, red, red, red, red, red, red })));
	CHECK(polygon.uvs.is_empty());
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-3, REQ-5: Shapes with smooth edges join and give the same picture") {
	// 2 filled rectangles, 2 smooth ones and 4 smooth lines with 9 parts, 2 ellipses with 2 parts, 2 polylines with 3 parts.
	check_rows(add_smooth_shapes, 2 + 6 * 9 + 2 * 2 + 2 * 3, { RSE::PRIMITIVE_TRIANGLES });
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-5: The smooth edge of a rectangle lies around it") {
	BatchCanvas canvas;
	const Color green = Color(0, 1, 0, 0.5);
	const Color clear = Color(0, 1, 0, 0);
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, green, true);
	canvas.cull.canvas_item_batch_end(canvas.item);

	// The edge is 1.25 px wide. The rectangle itself is smaller by a quarter of it on each side.
	const real_t f = 1.25;
	const real_t a = 0.3125;
	const real_t b = 10 - a;
	const Vector2 points[9][4] = {
		{ Vector2(a, a), Vector2(b, a), Vector2(b, b), Vector2(a, b) },
		{ Vector2(a, a), Vector2(a, a - f), Vector2(b, a - f), Vector2(b, a) },
		{ Vector2(a, b), Vector2(a, b + f), Vector2(b, b + f), Vector2(b, b) },
		{ Vector2(a, a), Vector2(a - f, a), Vector2(a - f, b), Vector2(a, b) },
		{ Vector2(b, a), Vector2(b + f, a), Vector2(b + f, b), Vector2(b, b) },
		{ Vector2(a, a), Vector2(a - f, a), Vector2(a - f, a - f), Vector2(a, a - f) },
		{ Vector2(a, b), Vector2(a - f, b), Vector2(a - f, b + f), Vector2(a, b + f) },
		{ Vector2(b, a), Vector2(b + f, a), Vector2(b + f, a - f), Vector2(b, a - f) },
		{ Vector2(b, b), Vector2(b + f, b), Vector2(b + f, b + f), Vector2(b, b + f) },
	};
	REQUIRE(canvas.renderer.polygons.size() == 1);
	const RecordingCanvas::RecordedPolygon &polygon = canvas.renderer.polygons[0];
	REQUIRE(polygon.points.size() == 36);
	REQUIRE(polygon.colors.size() == 36);
	for (int i = 0; i < 36; i++) {
		CAPTURE(i);
		const int part = i / 4;
		const int corner = i % 4;
		const bool visible = part == 0 || corner == 0 || (part < 5 && corner == 3);
		CHECK(polygon.points[i].is_equal_approx(points[part][corner]));
		CHECK(polygon.colors[i] == (visible ? green : clear));
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-6: Thin lines form one row of lines") {
	check_rows(add_thin_lines, 9, { RSE::PRIMITIVE_LINES });
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-6: A thin outline is sent as single lines") {
	BatchCanvas canvas;
	const Color red = Color(1, 0, 0);
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_line(canvas.item, Vector2(1, 2), Vector2(9, 7), red);
	canvas.cull.canvas_item_add_polyline(canvas.item, get_open_path(), { red });
	canvas.cull.canvas_item_batch_end(canvas.item);

	REQUIRE(canvas.renderer.polygons.size() == 1);
	const RecordingCanvas::RecordedPolygon &polygon = canvas.renderer.polygons[0];
	CHECK((polygon.points == Vector<Vector2>({ Vector2(1, 2), Vector2(9, 7), Vector2(0, 0), Vector2(20, 0), Vector2(20, 15) })));
	CHECK((polygon.indices == Vector<int>({ 0, 1, 2, 3, 3, 4 })));
	CHECK((polygon.colors == Vector<Color>({ red, red, red, red, red })));
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-6: A change between thin lines and other shapes ends the row") {
	check_rows(add_thin_and_filled, 5, { RSE::PRIMITIVE_LINES, RSE::PRIMITIVE_TRIANGLES, RSE::PRIMITIVE_LINES });
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-15: Lines and smooth edges without a batch keep their commands") {
	BatchCanvas canvas;
	Vector<int> expected;

	canvas.cull.canvas_item_add_line(canvas.item, Vector2(0, 0), Vector2(9, 9), Color(1, 0, 0), 2, true);
	for (int i = 0; i < 9; i++) {
		expected.push_back(Command::TYPE_PRIMITIVE);
	}
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), true);
	expected.push_back(Command::TYPE_RECT);
	for (int i = 0; i < 8; i++) {
		expected.push_back(Command::TYPE_PRIMITIVE);
	}
	canvas.cull.canvas_item_add_circle(canvas.item, Vector2(5, 5), 6, Color(1, 0, 0), true);
	canvas.cull.canvas_item_add_polyline(canvas.item, get_open_path(), { Color(1, 0, 0) }, 2, true);
	canvas.cull.canvas_item_add_polyline(canvas.item, get_open_path(), { Color(1, 0, 0) });
	for (int i = 0; i < 6; i++) {
		expected.push_back(Command::TYPE_POLYGON);
	}
	CHECK((canvas.get_types() == expected));
	CHECK((canvas.get_primitives() == Vector<int>({ RSE::PRIMITIVE_TRIANGLES, RSE::PRIMITIVE_TRIANGLE_STRIP, RSE::PRIMITIVE_TRIANGLE_STRIP, RSE::PRIMITIVE_TRIANGLE_STRIP, RSE::PRIMITIVE_TRIANGLE_STRIP, RSE::PRIMITIVE_LINE_STRIP })));

	// The middle of the polyline lies below its two smooth edges, which have one more point.
	REQUIRE(canvas.renderer.polygons.size() == 6);
	CHECK(canvas.renderer.polygons[2].points.size() == 10);
	CHECK(canvas.renderer.polygons[3].points.size() == 11);
	CHECK(canvas.renderer.polygons[4].points.size() == 11);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-7: Every animation slice has the right transform, also if the others are skipped") {
	const Transform2D before = Transform2D(0, Vector2(100, 0));

	SUBCASE("Slices inside a batch") {
		BatchCanvas canvas;
		canvas.cull.canvas_item_add_set_transform(canvas.item, before);
		canvas.cull.canvas_item_batch_start(canvas.item);
		canvas.cull.canvas_item_add_animation_slice(canvas.item, 1, 0, 0.5, 0);
		canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
		canvas.cull.canvas_item_add_animation_slice(canvas.item, 1, 0.5, 1, 0);
		canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 1, 0), false);
		canvas.cull.canvas_item_batch_end(canvas.item);

		for (int slice = 0; slice < 2; slice++) {
			const Vector<Corner> picture = canvas.get_picture(slice);
			REQUIRE(picture.size() == 6);
			CHECK(picture[0].point == Vector2(100, 0));
			CHECK(picture[0].color == (slice == 0 ? Color(1, 0, 0) : Color(0, 1, 0)));
		}
	}

	SUBCASE("A batch inside a slice") {
		BatchCanvas canvas;
		canvas.cull.canvas_item_add_set_transform(canvas.item, before);
		canvas.cull.canvas_item_add_animation_slice(canvas.item, 1, 0, 0.5, 0);
		canvas.cull.canvas_item_add_set_transform(canvas.item, Transform2D());
		canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
		canvas.cull.canvas_item_add_animation_slice(canvas.item, 1, 0.5, 1, 0);
		canvas.cull.canvas_item_batch_start(canvas.item);
		canvas.cull.canvas_item_add_set_transform(canvas.item, Transform2D(0, Vector2(0, 200)));
		canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 1, 0), false);
		canvas.cull.canvas_item_batch_end(canvas.item);

		const Vector<Corner> picture = canvas.get_picture(1);
		REQUIRE(picture.size() == 6);
		CHECK(picture[0].point == Vector2(0, 200));
	}
}

// Draws the same slices without and with a batch. Whichever slice is shown, both must give the same picture.
static void check_slices(void (*p_draw)(RendererCanvasCull &, RID, bool), int p_slice_count) {
	for (int slice = 0; slice < p_slice_count; slice++) {
		CAPTURE(slice);
		Vector<Corner> expected;
		{
			BatchCanvas canvas;
			p_draw(canvas.cull, canvas.item, false);
			expected = canvas.get_picture(slice);
			CHECK_FALSE(expected.is_empty());
		}
		BatchCanvas canvas;
		p_draw(canvas.cull, canvas.item, true);
		check_same_picture(canvas.get_picture(slice), expected);
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-3, REQ-7: The transform of a hidden slice does not move the shapes after it") {
	SUBCASE("A batch after the slice") {
		check_slices([](RendererCanvasCull &p_cull, RID p_item, bool p_batched) {
			p_cull.canvas_item_add_set_transform(p_item, Transform2D(0, Vector2(100, 0)));
			p_cull.canvas_item_add_animation_slice(p_item, 1, 0, 0.5, 0);
			p_cull.canvas_item_add_set_transform(p_item, Transform2D(0, Vector2(0, 200)));
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 0, 0), false);
			p_cull.canvas_item_add_animation_slice(p_item, 1, 0.5, 1, 0);
			if (p_batched) {
				p_cull.canvas_item_batch_start(p_item);
			}
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0, 1, 0), false);
			p_cull.canvas_item_add_set_transform(p_item, Transform2D(0, Vector2(30, 40)));
			p_cull.canvas_item_add_circle(p_item, Vector2(5, 5), 6, Color(0, 0, 1), false);
			if (p_batched) {
				p_cull.canvas_item_batch_end(p_item);
			}
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 1, 1), false); }, 2);
	}

	SUBCASE("The transform stays the old one after the batch") {
		check_slices([](RendererCanvasCull &p_cull, RID p_item, bool p_batched) {
			p_cull.canvas_item_add_animation_slice(p_item, 1, 0, 0.5, 0);
			p_cull.canvas_item_add_set_transform(p_item, Transform2D(0, Vector2(0, 200)));
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 0, 0), false);
			p_cull.canvas_item_add_animation_slice(p_item, 1, 0.5, 1, 0);
			if (p_batched) {
				p_cull.canvas_item_batch_start(p_item);
			}
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0, 1, 0), false);
			if (p_batched) {
				p_cull.canvas_item_batch_end(p_item);
			}
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 1, 1), false); }, 2);
	}

	SUBCASE("All slices inside the batch") {
		check_slices([](RendererCanvasCull &p_cull, RID p_item, bool p_batched) {
			if (p_batched) {
				p_cull.canvas_item_batch_start(p_item);
			}
			p_cull.canvas_item_add_set_transform(p_item, Transform2D(0, Vector2(100, 0)));
			p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 1, 0), false);
			for (int i = 0; i < 3; i++) {
				p_cull.canvas_item_add_animation_slice(p_item, 3, i, i + 1, 0);
				p_cull.canvas_item_add_rect(p_item, unit_rect, Color(1, 0, 0), false);
				if (i == 1) {
					p_cull.canvas_item_add_set_transform(p_item, Transform2D(0.5, Vector2(0, 200)));
				}
				p_cull.canvas_item_add_rect(p_item, unit_rect, Color(0, 1, 0), false);
			}
			if (p_batched) {
				p_cull.canvas_item_batch_end(p_item);
			} }, 3);
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-10: A batch inside a batch joins the outer one") {
	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 1, 0), false);
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK_MESSAGE(canvas.get_types().is_empty(), "Only the last end sends the shapes.");
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 0, 1), false);
	canvas.cull.canvas_item_batch_end(canvas.item);

	CHECK(canvas.count_draws() == 1);
	REQUIRE(canvas.renderer.polygons.size() == 1);
	CHECK(canvas.renderer.polygons[0].points.size() == 12);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-11: An end without a batch prints an error and the picture stays") {
	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_batch_end(canvas.item);
	const Vector<int> types = canvas.get_types();
	{
		ErrorRecorder errors;
		canvas.cull.canvas_item_batch_end(canvas.item);
		CHECK(errors.count == 1);
		CHECK(errors.message == "There is no open batch. Call canvas_item_batch_start() first.");
	}
	CHECK((canvas.get_types() == types));
	{
		// Not a canvas item.
		ErrorRecorder errors;
		canvas.cull.canvas_item_batch_start(RID());
		CHECK(errors.count == 1);
		canvas.cull.canvas_item_batch_end(RID());
		CHECK(errors.count == 2);
	}
	CHECK((canvas.get_types() == types));
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-12: An empty batch draws nothing and gives no error") {
	BatchCanvas canvas;
	ErrorRecorder errors;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK(errors.count == 0);
	CHECK(canvas.get_types().is_empty());
	CHECK(canvas.renderer.polygons.is_empty());
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-13: A shape with wrong values is left out with the error of today") {
	const Vector<Vector2> triangle = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8) };
	const Vector<Vector2> two_points = { Vector2(0, 0), Vector2(8, 0) };
	const Vector<Color> white = { Color(1, 1, 1) };
	const Vector<Color> two_colors = { Color(1, 1, 1), Color(1, 1, 1) };

	for (int kind = 0; kind < 9; kind++) {
		CAPTURE(kind);
		String expected_error;
		String expected_message;
		for (const bool batched : { false, true }) {
			BatchCanvas canvas;
			RendererCanvasCull &cull = canvas.cull;
			const RID item = canvas.item;
			if (batched) {
				cull.canvas_item_batch_start(item);
			}
			cull.canvas_item_add_rect(item, unit_rect, Color(1, 0, 0), false);
			{
				ErrorRecorder errors;
				switch (kind) {
					case 0: {
						cull.canvas_item_add_polygon(item, two_points, white);
					} break;
					case 1: {
						cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, Vector<Vector2>(), white);
					} break;
					case 2: {
						cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, triangle, two_colors);
					} break;
					case 3: {
						cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, triangle, white, Vector<Vector2>(), Vector<int>(), Vector<float>(), RID(), 2);
					} break;
					case 4: {
						cull.canvas_item_add_primitive(item, Vector<Vector2>(), white, Vector<Vector2>(), RID());
					} break;
					case 5: {
						cull.canvas_item_add_primitive(item, { Vector2(), Vector2(), Vector2(), Vector2(), Vector2() }, white, Vector<Vector2>(), RID());
					} break;
					case 6: {
						cull.canvas_item_add_polyline(item, { Vector2() }, white, 2);
					} break;
					case 7: {
						cull.canvas_item_add_multiline(item, triangle, white, 2);
					} break;
					case 8: {
						cull.canvas_item_add_multiline(item, two_points, two_colors);
					} break;
				}
				CHECK(errors.count == 1);
				if (batched) {
					CHECK(errors.error == expected_error);
					CHECK(errors.message == expected_message);
				} else {
					expected_error = errors.error;
					expected_message = errors.message;
				}
			}
			cull.canvas_item_add_rect(item, unit_rect, Color(0, 0, 1), false);
			if (batched) {
				cull.canvas_item_batch_end(item);
				CHECK(canvas.count_draws() == 1);
				CHECK_MESSAGE(canvas.get_picture().size() == 12, "Both rectangles are drawn.");
			}
		}
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-13: Thin outlines with smooth edges give the warning of today and are drawn") {
	String expected_error;
	String expected_message;
	for (const bool batched : { false, true }) {
		BatchCanvas canvas;
		ErrorRecorder errors;
		if (batched) {
			canvas.cull.canvas_item_batch_start(canvas.item);
		}
		canvas.cull.canvas_item_add_polyline(canvas.item, get_open_path(), { Color(1, 0, 0) }, -1, true);
		if (batched) {
			canvas.cull.canvas_item_batch_end(canvas.item);
			CHECK(errors.error == expected_error);
			CHECK(errors.message == expected_message);
		} else {
			expected_error = errors.error;
			expected_message = errors.message;
		}
		CHECK(errors.count == 1);
		CHECK_MESSAGE(canvas.get_picture().size() == 4, "Two lines with two ends.");
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-13: A wrong index never uses the points of another shape") {
	const Vector<Vector2> triangle = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8) };
	BatchCanvas canvas;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_add_triangle_array(canvas.item, { 0, 1, 3 }, triangle, { Color(1, 1, 1) });
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 0, 1), false);
	canvas.cull.canvas_item_batch_end(canvas.item);

	// Sent on its own, so the renderer sees the same as without a batch.
	REQUIRE(canvas.renderer.polygons.size() == 3);
	CHECK(canvas.renderer.polygons[1].points.size() == 3);
	CHECK((canvas.renderer.polygons[1].indices == Vector<int>({ 0, 1, 3 })));
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-19: The server has the calls, each canvas item has its own batch") {
	CHECK(ClassDB::has_method("RenderingServer", "canvas_item_batch_start"));
	CHECK(ClassDB::has_method("RenderingServer", "canvas_item_batch_end"));

	BatchCanvas canvas;
	const RID other = canvas.create_item();
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_batch_start(other);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_add_rect(other, unit_rect, Color(0, 1, 0), false);
	canvas.cull.canvas_item_batch_end(other);
	CHECK(canvas.get_types().is_empty());
	CHECK((canvas.get_types(other) == Vector<int>({ Command::TYPE_POLYGON })));
	canvas.cull.canvas_item_batch_end(canvas.item);
	CHECK((canvas.get_types() == Vector<int>({ Command::TYPE_POLYGON })));
	REQUIRE(canvas.renderer.polygons.size() == 2);
	CHECK(canvas.renderer.polygons[0].colors[0] == Color(0, 1, 0));
	CHECK(canvas.renderer.polygons[1].colors[0] == Color(1, 0, 0));
	canvas.cull.canvas_item_owner.free(other);
}

TEST_CASE("[SceneTree][CanvasItemBatch] REQ-19: A batch without nodes joins the shapes and gives no error") {
	RenderingServer *server = RenderingServer::get_singleton();
	ErrorRecorder errors;
	RID rid = server->canvas_item_create();
	const Item *item = RSG::canvas->canvas_item_owner.get_or_null(rid);
	REQUIRE(item != nullptr);
	server->canvas_item_batch_start(rid);
	CHECK(item->batch != nullptr);
	server->canvas_item_add_circle(rid, Vector2(5, 5), 6, Color(1, 1, 0));
	server->canvas_item_add_circle(rid, Vector2(25, 5), 6, Color(1, 1, 0));
	CHECK_MESSAGE(item->commands == nullptr, "The shapes are collected.");
	server->canvas_item_batch_end(rid);
	CHECK(item->batch == nullptr);
	REQUIRE(item->commands != nullptr);
	CHECK(item->commands->type == Command::TYPE_POLYGON);
	CHECK_MESSAGE(item->commands->next == nullptr, "Both circles are one command.");

	server->canvas_item_batch_start(rid);
	server->canvas_item_add_circle(rid, Vector2(5, 5), 6, Color(1, 1, 0));
	server->free_rid(rid); // Throws the open batch away.
	CHECK_FALSE(RSG::canvas->canvas_item_owner.owns(rid));
	CHECK(errors.count == 0);
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-23: Size 0 and negative sizes give the same picture") {
	Vector<Corner> expected;
	for (const bool batched : { false, true }) {
		BatchCanvas canvas;
		RendererCanvasCull &cull = canvas.cull;
		const RID item = canvas.item;
		ErrorRecorder errors;
		if (batched) {
			cull.canvas_item_batch_start(item);
		}
		cull.canvas_item_add_rect(item, Rect2(5, 5, 0, 0), Color(1, 0, 0), false);
		cull.canvas_item_add_rect(item, Rect2(5, 5, -3, 4), Color(1, 0, 0), false);
		cull.canvas_item_add_circle(item, Vector2(5, 5), 0, Color(0, 1, 0), false);
		cull.canvas_item_add_circle(item, Vector2(5, 5), -6, Color(0, 1, 0), false);
		if (batched) {
			cull.canvas_item_batch_end(item);
			CHECK(canvas.count_draws() == 1);
			check_same_picture(canvas.get_picture(), expected);
		} else {
			expected = canvas.get_picture();
		}
		CHECK(errors.count == 0);
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-23: Shapes with NAN or infinite points are left out, without an error if there is none today") {
	const real_t values[3] = { (real_t)Math::NaN, (real_t)Math::INF, (real_t)-Math::INF };
	for (real_t value : values) {
		// Lines give a warning today: a direction that is not finite cannot be normalized. The batch gives the same ones.
		int expected_count = 0;
		String expected_message;
		for (const bool batched : { false, true }) {
			BatchCanvas canvas;
			RendererCanvasCull &cull = canvas.cull;
			const RID item = canvas.item;
			const Vector<Vector2> wrong = { Vector2(0, 0), Vector2(value, 0), Vector2(0, 8) };
			ErrorRecorder errors;

			if (batched) {
				cull.canvas_item_batch_start(item);
			}
			cull.canvas_item_add_rect(item, unit_rect, Color(1, 0, 0), false);
			cull.canvas_item_add_rect(item, Rect2(value, 0, 10, 10), Color(1, 1, 1), false);
			cull.canvas_item_add_rect(item, Rect2(0, 0, 10, value), Color(1, 1, 1), false);
			cull.canvas_item_add_rect(item, Rect2(value, 0, 10, 10), Color(1, 1, 1), true);
			cull.canvas_item_add_rect(item, Rect2(0, 0, 10, value), Color(1, 1, 1), true);
			cull.canvas_item_add_circle(item, Vector2(0, value), 6, Color(1, 1, 1), false);
			cull.canvas_item_add_circle(item, Vector2(), value, Color(1, 1, 1), false);
			cull.canvas_item_add_circle(item, Vector2(0, value), 6, Color(1, 1, 1), true);
			cull.canvas_item_add_polygon(item, wrong, { Color(1, 1, 1) });
			cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, wrong, { Color(1, 1, 1) });
			cull.canvas_item_add_primitive(item, wrong, { Color(1, 1, 1) }, Vector<Vector2>(), RID());
			CHECK_MESSAGE(errors.count == 0, "Shapes without a direction give no error, with and without a batch.");

			for (const bool antialiased : { false, true }) {
				cull.canvas_item_add_line(item, Vector2(), Vector2(value, 0), Color(1, 1, 1), 2, antialiased);
				cull.canvas_item_add_multiline(item, { Vector2(0, value), Vector2() }, { Color(1, 1, 1) }, 2, antialiased);
				cull.canvas_item_add_polyline(item, wrong, { Color(1, 1, 1) }, 2, antialiased);
			}
			// Thin lines that are left out do not end the row.
			cull.canvas_item_add_line(item, Vector2(), Vector2(value, 0), Color(1, 1, 1));
			const int line_count = errors.count;
			cull.canvas_item_add_multiline(item, { Vector2(0, value), Vector2() }, { Color(1, 1, 1) });
			cull.canvas_item_add_polyline(item, wrong, { Color(1, 1, 1) });
			cull.canvas_item_add_primitive(item, { Vector2(), Vector2(value, 0) }, { Color(1, 1, 1) }, Vector<Vector2>(), RID());
			cull.canvas_item_add_set_transform(item, Transform2D(0, Vector2(value, 0)));
			cull.canvas_item_add_rect(item, unit_rect, Color(1, 1, 1), false);
			cull.canvas_item_add_set_transform(item, Transform2D());
			cull.canvas_item_add_rect(item, unit_rect, Color(0, 0, 1), false);
			CHECK_MESSAGE(errors.count == line_count, "Thin strips and transforms give no error, with and without a batch.");
			if (!batched) {
				expected_count = errors.count;
				expected_message = errors.message;
				continue;
			}
			cull.canvas_item_batch_end(item);

			CHECK(errors.count == expected_count);
			CHECK(errors.message == expected_message);
			REQUIRE(canvas.renderer.polygons.size() == 1);
			REQUIRE(canvas.renderer.polygons[0].points.size() == 8);
			CHECK(canvas.renderer.polygons[0].colors[0] == Color(1, 0, 0));
			CHECK(canvas.renderer.polygons[0].colors[4] == Color(0, 0, 1));
		}
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-23: The smooth edge of a line with a wrong end is left out with the line") {
	const real_t values[3] = { (real_t)Math::NaN, (real_t)Math::INF, (real_t)-Math::INF };
	for (real_t value : values) {
		for (const float width : { 2.0f, -1.0f }) {
			BatchCanvas canvas;
			ErrorRecorder errors; // Keeps the warnings of the lines out of the console.
			canvas.cull.canvas_item_batch_start(canvas.item);
			canvas.cull.canvas_item_add_line(canvas.item, Vector2(), Vector2(value, 0), Color(1, 1, 1), width, true);
			canvas.cull.canvas_item_add_line(canvas.item, Vector2(value, 0), Vector2(), Color(1, 1, 1), width, true);
			canvas.cull.canvas_item_batch_end(canvas.item);
			CHECK(canvas.renderer.polygons.is_empty());
			CHECK(canvas.count_draws() == 0);
		}
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-3, REQ-18: Points know if their color is multiplied before the conversion to linear") {
	const Vector<Vector2> triangle = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8) };
	BatchCanvas canvas;
	RendererCanvasCull &cull = canvas.cull;
	const RID item = canvas.item;
	const LocalVector<RecordingCanvas::RecordedPolygon> &polygons = canvas.renderer.polygons;
	cull.canvas_item_batch_start(item);

	SUBCASE("Rectangles, lines and primitives are marked, polygons are not") {
		cull.canvas_item_add_polygon(item, triangle, { Color(1, 1, 1) });
		cull.canvas_item_add_rect(item, unit_rect, Color(1, 1, 1), false);
		cull.canvas_item_add_triangle_array(item, { 0, 1, 2 }, triangle, { Color(1, 1, 1) });
		cull.canvas_item_add_line(item, Vector2(), Vector2(8, 0), Color(1, 1, 1), 2, false);
		cull.canvas_item_add_polyline(item, triangle, { Color(1, 1, 1) }, 2, false);
		cull.canvas_item_add_primitive(item, triangle, { Color(1, 1, 1) }, Vector<Vector2>(), RID());
		cull.canvas_item_batch_end(item);

		const Vector<float> expected = { 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1 };
		REQUIRE(polygons.size() == 1);
		CHECK(polygons[0].points.size() == expected.size());
		CHECK(polygons[0].multiply_first == expected);
	}

	SUBCASE("Smooth edges are marked like without a batch") {
		cull.canvas_item_add_rect(item, unit_rect, Color(1, 1, 1), true);
		const int rect_points = 4 + 8 * 4; // The rectangle, 4 borders and 4 corners.
		cull.canvas_item_add_circle(item, Vector2(5, 5), 6, Color(1, 1, 1), true);
		cull.canvas_item_batch_end(item);

		REQUIRE(polygons.size() == 1);
		const Vector<float> &marks = polygons[0].multiply_first;
		REQUIRE(marks.size() == polygons[0].points.size());
		REQUIRE(marks.size() > rect_points);
		bool same = true;
		for (int i = 0; i < marks.size(); i++) {
			same = same && marks[i] == (i < rect_points ? 1.0f : 0.0f);
		}
		CHECK(same);
	}

	SUBCASE("A row without such shapes has no marks, also after a row with them") {
		cull.canvas_item_add_line(item, Vector2(), Vector2(8, 0), Color(1, 1, 1));
		cull.canvas_item_add_circle(item, Vector2(5, 5), 6, Color(1, 1, 1), false);
		cull.canvas_item_batch_end(item);

		REQUIRE(polygons.size() == 2);
		CHECK(polygons[0].multiply_first == Vector<float>({ 1, 1 }));
		CHECK(polygons[1].multiply_first.is_empty());
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-13: A polygon with NAN or infinite points gives the error of today") {
	const real_t values[3] = { (real_t)Math::NaN, (real_t)Math::INF, (real_t)-Math::INF };
	for (int i = 0; i < 3; i++) {
		CAPTURE(i);
		// Three points can be cut into triangles, also with NAN. The fourth one makes it fail for NAN.
		const Vector<Vector2> wrong = { Vector2(0, 0), Vector2(8, 0), Vector2(0, 8), Vector2(values[i], 0) };
		int expected_count = 0;
		String expected_message;
		for (const bool batched : { false, true }) {
			BatchCanvas canvas;
			ErrorRecorder errors;
			if (batched) {
				canvas.cull.canvas_item_batch_start(canvas.item);
			}
			canvas.cull.canvas_item_add_polygon(canvas.item, wrong, { Color(1, 1, 1) });
			if (batched) {
				canvas.cull.canvas_item_batch_end(canvas.item);
				CHECK(errors.count == expected_count);
				CHECK(errors.message == expected_message);
				CHECK_MESSAGE(canvas.count_draws() == 0, "Left out.");
			} else {
				expected_count = errors.count;
				expected_message = errors.message;
				if (i == 0) {
					CHECK(errors.count == 1);
					CHECK(errors.message == "Invalid polygon data, triangulation failed.");
				}
			}
		}
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] REQ-24: A full row is sent and a new one begins") {
	const int max_points = 1048576;
	// Every shape has one triangle, its other points are not used.
	const auto add_shape = [](BatchCanvas &r_canvas, int p_point_count) {
		Vector<Vector2> points;
		points.resize_initialized(p_point_count);
		r_canvas.cull.canvas_item_add_triangle_array(r_canvas.item, { 0, 1, 2 }, points, { Color(1, 1, 1) });
	};

	SUBCASE("Just below and at the limit: one row") {
		for (int last : { 3, 4 }) {
			BatchCanvas canvas;
			canvas.cull.canvas_item_batch_start(canvas.item);
			add_shape(canvas, max_points - 4);
			add_shape(canvas, last);
			canvas.cull.canvas_item_batch_end(canvas.item);
			REQUIRE(canvas.renderer.polygons.size() == 1);
			CHECK(canvas.renderer.polygons[0].points.size() == max_points - 4 + last);
		}
	}

	SUBCASE("Above the limit: two rows") {
		BatchCanvas canvas;
		canvas.cull.canvas_item_batch_start(canvas.item);
		add_shape(canvas, max_points - 4);
		add_shape(canvas, 5);
		canvas.cull.canvas_item_batch_end(canvas.item);
		REQUIRE(canvas.renderer.polygons.size() == 2);
		CHECK(canvas.renderer.polygons[0].points.size() == max_points - 4);
		CHECK(canvas.renderer.polygons[1].points.size() == 5);
		CHECK_MESSAGE((canvas.renderer.polygons[1].indices == Vector<int>({ 0, 1, 2 })), "The indices begin at 0 again.");
		CHECK(canvas.count_draws() == 2);
	}

	SUBCASE("A larger single shape goes alone") {
		BatchCanvas canvas;
		canvas.cull.canvas_item_batch_start(canvas.item);
		add_shape(canvas, 3);
		add_shape(canvas, max_points + 1);
		add_shape(canvas, 4);
		canvas.cull.canvas_item_batch_end(canvas.item);
		REQUIRE(canvas.renderer.polygons.size() == 3);
		CHECK(canvas.renderer.polygons[0].points.size() == 3);
		CHECK(canvas.renderer.polygons[1].points.size() == max_points + 1);
		CHECK(canvas.renderer.polygons[2].points.size() == 4);
	}

	SUBCASE("Thin lines above the limit: two rows") {
		Vector<Vector2> points;
		points.resize_initialized(max_points - 4);
		BatchCanvas canvas;
		canvas.cull.canvas_item_batch_start(canvas.item);
		canvas.cull.canvas_item_add_polyline(canvas.item, points, { Color(1, 1, 1) });
		points.resize(5);
		canvas.cull.canvas_item_add_polyline(canvas.item, points, { Color(1, 1, 1) });
		canvas.cull.canvas_item_batch_end(canvas.item);
		CHECK((canvas.get_primitives() == Vector<int>({ RSE::PRIMITIVE_LINES, RSE::PRIMITIVE_LINES })));
		REQUIRE(canvas.renderer.polygons.size() == 2);
		CHECK(canvas.renderer.polygons[0].points.size() == max_points - 4);
		CHECK((canvas.renderer.polygons[1].indices == Vector<int>({ 0, 1, 1, 2, 2, 3, 3, 4 })));
	}

	SUBCASE("A larger single outline goes alone, as without a batch") {
		Vector<Vector2> points;
		points.resize_initialized(max_points + 1);
		BatchCanvas canvas;
		canvas.cull.canvas_item_batch_start(canvas.item);
		canvas.cull.canvas_item_add_polyline(canvas.item, points, { Color(1, 1, 1) });
		points.resize(max_points / 2 + 1);
		canvas.cull.canvas_item_add_polyline(canvas.item, points, { Color(1, 1, 1) }, 2);
		canvas.cull.canvas_item_batch_end(canvas.item);
		CHECK((canvas.get_primitives() == Vector<int>({ RSE::PRIMITIVE_LINE_STRIP, RSE::PRIMITIVE_TRIANGLE_STRIP })));
	}
}

TEST_CASE("[RendererCanvasCull][CanvasItemBatch] Clear and free throw an open batch away") {
	BatchCanvas canvas;
	{
		ErrorRecorder errors;
		canvas.cull.canvas_item_batch_start(canvas.item);
		canvas.cull.canvas_item_add_set_transform(canvas.item, Transform2D(0, Vector2(5, 5)));
		canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
		canvas.cull.canvas_item_clear(canvas.item);
		CHECK(errors.count == 0);
		CHECK(canvas.get_types().is_empty());

		canvas.cull.canvas_item_batch_end(canvas.item);
		CHECK_MESSAGE(errors.count == 1, "The batch is gone.");
	}

	// A new batch begins without the old shapes and the old transform.
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(0, 1, 0), false);
	canvas.cull.canvas_item_batch_end(canvas.item);
	REQUIRE(canvas.renderer.polygons.size() == 1);
	REQUIRE(canvas.renderer.polygons[0].points.size() == 4);
	CHECK(canvas.renderer.polygons[0].points[0] == Vector2(0, 0));

	ErrorRecorder errors;
	canvas.cull.canvas_item_batch_start(canvas.item);
	canvas.cull.canvas_item_add_rect(canvas.item, unit_rect, Color(1, 0, 0), false);
	canvas.cull.canvas_item_owner.free(canvas.item);
	canvas.item = RID();
	CHECK(errors.count == 0);
	CHECK(canvas.renderer.polygons.size() == 1);
}

// Puts a node into the tree that draws with `p_draw`.
template <typename T>
static T *add_drawing_node(void (*p_draw)()) {
	T *node = memnew(T);
	node->connect("draw", callable_mp_static(p_draw));
	SceneTree::get_singleton()->get_root()->add_child(node);
	MessageQueue::get_singleton()->flush();
	return node;
}

static Vector<int> get_node_types(const CanvasItem *p_node) {
	Vector<int> types;
	for (const Command *c = RSG::canvas->canvas_item_owner.get_or_null(p_node->get_canvas_item())->commands; c; c = c->next) {
		types.push_back(c->type);
	}
	return types;
}

static void draw_two_shapes() {
	CanvasItem *node = CanvasItem::get_current_item_drawn();
	node->draw_circle(Vector2(5, 5), 6, Color(1, 1, 0));
	node->draw_rect(unit_rect, Color(1, 0, 0));
}

static void draw_batch() {
	CanvasItem *node = CanvasItem::get_current_item_drawn();
	node->draw_batch_start();
	draw_two_shapes();
	node->draw_batch_end();
}

static void draw_forgotten_batches() {
	CanvasItem *node = CanvasItem::get_current_item_drawn();
	node->draw_batch_start();
	draw_two_shapes();
	node->draw_batch_start();
	draw_two_shapes();
}

static void draw_and_clear_with_the_server() {
	CanvasItem *node = CanvasItem::get_current_item_drawn();
	node->draw_batch_start();
	node->draw_batch_start();
	draw_two_shapes();
	RenderingServer::get_singleton()->canvas_item_clear(node->get_canvas_item());
	node->draw_rect(unit_rect, Color(1, 0, 0));
}

static void draw_batch_in_batch() {
	CanvasItem *node = CanvasItem::get_current_item_drawn();
	node->draw_batch_start();
	draw_batch();
	draw_batch();
	node->draw_batch_end();
}

static void draw_one_end_too_many() {
	draw_batch();
	CanvasItem::get_current_item_drawn()->draw_batch_end();
}

TEST_CASE_TEMPLATE("[SceneTree][CanvasItem][CanvasItemBatch] Draw batches of a node (REQ-9, REQ-10, REQ-11, REQ-14)", T, Node2D, Control) {
	const Vector<int> one_polygon = { Command::TYPE_POLYGON };
	ErrorRecorder errors;
	T *node = nullptr;

	SUBCASE("REQ-14: Shapes join in a 2D node and in a Control") {
		node = add_drawing_node<T>(&draw_two_shapes);
		CHECK(get_node_types(node).size() == 2);
		memdelete(node);
		node = add_drawing_node<T>(&draw_batch);
		CHECK((get_node_types(node) == one_polygon));
		CHECK(errors.count == 0);
	}

	SUBCASE("REQ-9: Forgotten ends are made up for, without a message") {
		node = add_drawing_node<T>(&draw_forgotten_batches);
		CHECK((get_node_types(node) == one_polygon));
		CHECK(RSG::canvas->canvas_item_owner.get_or_null(node->get_canvas_item())->batch == nullptr);

		node->queue_redraw();
		MessageQueue::get_singleton()->flush();
		CHECK_MESSAGE((get_node_types(node) == one_polygon), "The next drawing starts without an open batch.");
		CHECK(errors.count == 0);
	}

	SUBCASE("REQ-9: A forgotten end gives no error if the server has thrown the batch away") {
		node = add_drawing_node<T>(&draw_and_clear_with_the_server);
		CHECK(errors.count == 0);
		CHECK((get_node_types(node) == Vector<int>({ Command::TYPE_RECT })));

		node->queue_redraw();
		MessageQueue::get_singleton()->flush();
		CHECK_MESSAGE(errors.count == 0, "The next drawing starts without an open batch.");
	}

	SUBCASE("REQ-10: A helper function may open its own batch") {
		node = add_drawing_node<T>(&draw_batch_in_batch);
		CHECK((get_node_types(node) == one_polygon));
		CHECK(errors.count == 0);
	}

	SUBCASE("REQ-11: An end without a batch prints an error and the picture stays") {
		node = add_drawing_node<T>(&draw_one_end_too_many);
		CHECK(errors.count == 1);
		CHECK(errors.message == "There is no open batch. Call draw_batch_start() first.");
		CHECK((get_node_types(node) == one_polygon));
	}

	SUBCASE("REQ-11: Calls outside of the drawing code print the error of every draw call") {
		node = add_drawing_node<T>(&draw_batch);
		node->draw_rect(unit_rect, Color(1, 0, 0));
		const String draw_error = errors.message;
		CHECK(draw_error.begins_with("Drawing is only allowed inside this node's `_draw()`"));
		errors.message = String();
		node->draw_batch_start();
		CHECK(errors.message == draw_error);
		errors.message = String();
		node->draw_batch_end();
		CHECK(errors.message == draw_error);
		CHECK(errors.count == 3);
		CHECK((get_node_types(node) == one_polygon));
		CHECK(RSG::canvas->canvas_item_owner.get_or_null(node->get_canvas_item())->batch == nullptr);
	}

	memdelete(node);
}

} // namespace TestCanvasItemBatch
