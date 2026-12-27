/**************************************************************************/
/*  collision_chunk_2d.cpp                                                */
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

#include "collision_chunk_2d.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/variant/typed_array.h"
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/2d/concave_polygon_shape_2d.h"
#include "scene/resources/2d/convex_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/2d/segment_shape_2d.h"
#include "scene/resources/2d/separation_ray_shape_2d.h"
#include "scene/resources/2d/world_boundary_shape_2d.h"
#include "scene/resources/physics_material.h"
#include "scene/resources/world_2d.h"
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/rendering/rendering_server.h"

// All chunks of a scene tree. `SceneTree` keeps them in the order of the tree.
static const char *COLLISION_CHUNKS_GROUP = "_collision_chunks_2d";

// `Geometry2D::merge_many_polygons()` rounds to 0.01. The outlines are bigger during the merge, so the result is at most
// 0.03 px off.
static const real_t MERGE_SCALE = 4.0;
static const real_t MERGE_GRID = 0.01;
static const real_t MERGE_GROW = 0.02;
static const real_t MERGE_SIMPLIFY = 0.03;

// The look of the merged outlines, in pixels.
static const real_t OUTLINE_WIDTH = 3.0;
static const real_t CUT_WIDTH = 1.0;
static const real_t CUT_DASH = 4.0;
static const float FILL_ALPHA = 0.35;
static const float CUT_ALPHA = 0.7;

static real_t _get_area(const Vector<Vector2> &p_polygon) {
	real_t area = 0;
	for (int i = 0; i < p_polygon.size(); i++) {
		// Relative to the first point, so that a place far away does not cost precision.
		area += (p_polygon[i] - p_polygon[0]).cross(p_polygon[(i + 1) % p_polygon.size()] - p_polygon[0]);
	}
	return Math::abs(area * real_t(0.5));
}

static bool _is_crossing_itself(const Vector<Vector2> &p_polygon) {
	const int size = p_polygon.size();
	const Vector2 *points = p_polygon.ptr();
	for (int i = 0; i < size; i++) {
		const Vector2 &a = points[i];
		const Vector2 &b = points[(i + 1) % size];
		for (int j = i + 2; j < size; j++) {
			if (i == 0 && j == size - 1) {
				continue; // The last edge is a neighbor of the first one.
			}
			const Vector2 &c = points[j];
			const Vector2 &d = points[(j + 1) % size];
			if ((b - a).cross(c - a) * (b - a).cross(d - a) < 0 && (d - c).cross(a - c) * (d - c).cross(b - c) < 0) {
				return true;
			}
		}
	}
	return false;
}

static bool _is_convex(const Vector<Vector2> &p_polygon) {
	const int size = p_polygon.size();
	real_t side = 0;
	for (int i = 0; i < size; i++) {
		const Vector2 &corner = p_polygon[(i + 1) % size];
		const real_t cross = (corner - p_polygon[i]).cross(p_polygon[(i + 2) % size] - corner);
		if (Math::is_zero_approx(cross)) {
			continue;
		}
		if (side * cross < 0) {
			return false;
		}
		side = cross;
	}
	return side != 0 && !_is_crossing_itself(p_polygon);
}

// Adds an outline without double points, wound in the same way as all others.
static void _add_outline(const Vector<Vector2> &p_polygon, const Transform2D &p_transform, Vector<Vector<Vector2>> &r_outlines) {
	Vector<Vector2> outline;
	for (const Vector2 &point : p_polygon) {
		const Vector2 moved = p_transform.xform(point);
		if (outline.is_empty() || !outline[outline.size() - 1].is_equal_approx(moved)) {
			outline.push_back(moved);
		}
	}
	while (outline.size() > 1 && outline[0].is_equal_approx(outline[outline.size() - 1])) {
		outline.resize(outline.size() - 1);
	}
	if (outline.size() < 3) {
		return;
	}
	if (Geometry2D::is_polygon_clockwise(outline)) {
		outline.reverse();
	}
	r_outlines.push_back(outline);
}

// The visible painted polygons directly below a body.
static void _get_painted_polygons(const Node *p_body, Vector<const Polygon2D *> &r_painted) {
	for (int i = 0; i < p_body->get_child_count(); i++) {
		const Polygon2D *painted = Object::cast_to<Polygon2D>(p_body->get_child(i));
		// While it is taken out of the body, it is still a child, but no longer in the tree.
		if (painted && painted->is_inside_tree() && painted->is_visible() && !painted->get_invert()) {
			r_painted.push_back(painted);
		}
	}
}

// The outlines of a painted polygon, in its own space. Fewer than three points are no outline.
static Vector<Vector<Vector2>> _get_painted_outlines(const Polygon2D *p_painted) {
	Vector<Vector2> points = p_painted->get_polygon();
	for (Vector2 &point : points) {
		point += p_painted->get_offset();
	}

	Vector<Vector<Vector2>> outlines;
	const Array parts = p_painted->get_polygons();
	if (parts.is_empty()) {
		points.resize(MAX(0, points.size() - p_painted->get_internal_vertex_count()));
		if (points.size() >= 3) {
			outlines.push_back(points);
		}
		return outlines;
	}
	for (const Variant &part : parts) {
		Vector<Vector2> outline;
		for (const int index : PackedInt32Array(part)) {
			if (index >= 0 && index < points.size()) {
				outline.push_back(points[index]);
			}
		}
		if (outline.size() >= 3) {
			outlines.push_back(outline);
		}
	}
	return outlines;
}

static uint32_t _hash_painted(const Node *p_body) {
	Vector<const Polygon2D *> painted;
	_get_painted_polygons(p_body, painted);
	uint32_t h = 0;
	for (const Polygon2D *polygon : painted) {
		for (const Vector<Vector2> &outline : _get_painted_outlines(polygon)) {
			for (const Vector2 &point : outline) {
				const Vector2 moved = polygon->get_transform().xform(point);
				h = hash_murmur3_one_real(moved.x, h);
				h = hash_murmur3_one_real(moved.y, h);
			}
			h = hash_fmix32(h);
		}
	}
	return h;
}

// The shapes of the painted outlines, in the space of the body.
static Vector<Ref<Shape2D>> _make_painted_shapes(const Node *p_body) {
	Vector<const Polygon2D *> painted;
	_get_painted_polygons(p_body, painted);
	Vector<Vector<Vector2>> outlines;
	for (const Polygon2D *polygon : painted) {
		for (const Vector<Vector2> &outline : _get_painted_outlines(polygon)) {
			_add_outline(outline, polygon->get_transform(), outlines);
		}
	}

	Vector<Ref<Shape2D>> shapes;
	for (const Vector<Vector2> &outline : outlines) {
		if (Math::is_zero_approx(_get_area(outline)) || _is_crossing_itself(outline)) {
			continue; // As in `_check_body()`.
		}
		for (const Vector<Vector2> &points : Geometry2D::decompose_polygon_in_convex(outline)) {
			Ref<ConvexPolygonShape2D> convex;
			convex.instantiate();
			convex->set_points(points);
			shapes.push_back(convex);
		}
	}
	return shapes;
}

static bool _is_on_grid(const Vector<Vector2> &p_outline) {
	for (const Vector2 &point : p_outline) {
		const Vector2 cell = point / MERGE_GRID;
		const Vector2 distance = (cell - cell.round()).abs();
		if (distance.x > real_t(0.1) || distance.y > real_t(0.1)) {
			return false;
		}
	}
	return true;
}

// Moves every edge out a little, so that walls side by side still touch after the points are rounded.
static Vector<Vector2> _grow_outline(const Vector<Vector2> &p_outline) {
	const int size = p_outline.size();
	Vector<Vector2> grown;
	grown.resize(size);
	Vector2 *grown_ptr = grown.ptrw();
	for (int i = 0; i < size; i++) {
		const Vector2 &point = p_outline[i];
		const Vector2 before = (point - p_outline[(i + size - 1) % size]).normalized();
		const Vector2 after = (p_outline[(i + 1) % size] - point).normalized();
		// The inside is left of each edge, in the sense of `Geometry2D::is_polygon_clockwise()`.
		const Vector2 normal_before = Vector2(before.y, -before.x);
		const Vector2 normal_after = Vector2(after.y, -after.x);
		const real_t factor = MAX(real_t(1.0) + normal_before.dot(normal_after), real_t(CMP_EPSILON));
		grown_ptr[i] = point + ((normal_before + normal_after) / factor).limit_length(3.0) * MERGE_GROW;
	}
	return grown;
}

// Joins rectangles side by side in a row: the same area from fewer outlines, and their number costs most of the merge.
// Only for outlines on the grid.
static void _join_rows(Vector<Vector<Vector2>> &r_outlines) {
	struct Rectangle {
		Vector2 from;
		Vector2 to;
		// In cells of the grid, rounded as the merge does it.
		double left = 0;
		double top = 0;
		double right = 0;
		double bottom = 0;

		bool operator<(const Rectangle &p_other) const {
			if (top != p_other.top) {
				return top < p_other.top;
			}
			return bottom != p_other.bottom ? bottom < p_other.bottom : left < p_other.left;
		}
	};
	const auto to_cell = [](real_t p_value) { return Math::round(double(p_value) * 100.0); };
	const auto is_corner = [&](const Vector2 &p_point, const Vector2 &p_x, const Vector2 &p_y) {
		return to_cell(p_point.x) == to_cell(p_x.x) && to_cell(p_point.y) == to_cell(p_y.y);
	};

	LocalVector<Rectangle> rectangles;
	Vector<Vector<Vector2>> joined;
	for (const Vector<Vector2> &outline : r_outlines) {
		if (outline.size() == 4) {
			const Vector2 &a = outline[0];
			const Vector2 &b = outline[2]; // Across from `a`.
			Rectangle rectangle;
			rectangle.from = a.min(b);
			rectangle.to = a.max(b);
			rectangle.left = to_cell(rectangle.from.x);
			rectangle.top = to_cell(rectangle.from.y);
			rectangle.right = to_cell(rectangle.to.x);
			rectangle.bottom = to_cell(rectangle.to.y);
			const bool is_straight = (is_corner(outline[1], a, b) && is_corner(outline[3], b, a)) || (is_corner(outline[1], b, a) && is_corner(outline[3], a, b));
			if (is_straight && rectangle.left < rectangle.right && rectangle.top < rectangle.bottom) {
				rectangles.push_back(rectangle);
				continue;
			}
		}
		joined.push_back(outline);
	}
	if (rectangles.size() < 2) {
		return;
	}

	rectangles.sort();
	uint32_t last = 0;
	for (uint32_t i = 1; i < rectangles.size(); i++) {
		Rectangle &row = rectangles[last];
		const Rectangle &next = rectangles[i];
		if (next.top != row.top || next.bottom != row.bottom || next.left > row.right) {
			last++;
			rectangles[last] = next;
		} else if (next.right > row.right) {
			row.right = next.right;
			row.to.x = next.to.x;
		}
	}
	if (last + 1 == rectangles.size()) {
		return; // Nothing to join.
	}
	for (uint32_t i = 0; i <= last; i++) {
		const Rectangle &row = rectangles[i];
		// Wound as `_add_outline()` does it.
		joined.push_back({ row.from, Vector2(row.to.x, row.from.y), row.to, Vector2(row.from.x, row.to.y) });
	}
	r_outlines = joined;
}

// Takes out the points that rounding leaves on a straight edge. Every one of them would cost a shape.
static Vector<Vector2> _simplify_outline(const Vector<Vector2> &p_outline) {
	const int size = p_outline.size();
	if (size < 4) {
		return p_outline;
	}
	// The point that is farthest away from another one is a real corner.
	int start = 0;
	for (int i = 1; i < size; i++) {
		if (p_outline[i].distance_squared_to(p_outline[0]) > p_outline[start].distance_squared_to(p_outline[0])) {
			start = i;
		}
	}

	Vector<Vector2> simplified;
	simplified.push_back(p_outline[start]);
	int kept = 0; // Counted from `start`, as `next`.
	for (int next = 2; next <= size; next++) {
		const Vector2 &from = p_outline[(start + kept) % size];
		const Vector2 &to = p_outline[(start + next) % size];
		for (int i = kept + 1; i < next; i++) {
			const Vector2 &point = p_outline[(start + i) % size];
			if (Geometry2D::get_distance_to_segment(point, from, to) > MERGE_SIMPLIFY) {
				kept = next - 1;
				simplified.push_back(p_outline[(start + kept) % size]);
				break;
			}
		}
	}
	return simplified;
}

static Rect2 _get_rect(const Vector<Vector2> &p_polygon) {
	Rect2 rect(p_polygon[0], Vector2());
	for (const Vector2 &point : p_polygon) {
		rect.expand_to(point);
	}
	return rect;
}

// A hole may touch its outline, so most of its points decide.
static bool _is_hole_of(const Vector<Vector2> &p_hole, const Vector<Vector2> &p_outline) {
	int inside = 0;
	for (const Vector2 &point : p_hole) {
		if (Geometry2D::is_point_in_polygon(point, p_outline)) {
			inside++;
		}
	}
	return inside * 2 > p_hole.size();
}

// Points on a straight edge are no corners.
static Vector<Vector2> _get_corners(const Vector<Vector2> &p_polygon) {
	const int size = p_polygon.size();
	Vector<Vector2> corners;
	for (int i = 0; i < size; i++) {
		const Vector2 before = (p_polygon[i] - p_polygon[(i + size - 1) % size]).normalized();
		const Vector2 after = (p_polygon[(i + 1) % size] - p_polygon[i]).normalized();
		if (Math::abs(before.cross(after)) > real_t(CMP_EPSILON)) {
			corners.push_back(p_polygon[i]);
		}
	}
	return corners;
}

// Adds the points of a dashed line. The shapes at both sides of a cut have the same edge there. The dashes are counted from
// a fixed place, so they lie on each other.
static void _add_dashes(const Vector2 &p_from, const Vector2 &p_to, real_t p_dash, Vector<Vector2> &r_points) {
	const bool is_turned = p_to < p_from;
	const Vector2 &from = is_turned ? p_to : p_from;
	const Vector2 &to = is_turned ? p_from : p_to;
	const Vector2 direction = (to - from).normalized();
	const real_t begin = direction.dot(from);
	const real_t length = from.distance_to(to);
	// A very long cut has longer dashes, not more of them.
	const real_t period = MAX(p_dash * 2, length / 500);
	const real_t start = Math::floor(begin / period) * period - begin;
	const int count = int(Math::ceil(length / period)) + 1;
	for (int i = 0; i < count; i++) {
		const real_t dash_from = MAX(start + i * period, real_t(0));
		const real_t dash_to = MIN(start + (i + real_t(0.5)) * period, length);
		if (dash_from < dash_to) {
			r_points.push_back(from + direction * dash_from);
			r_points.push_back(from + direction * dash_to);
		}
	}
}

// The engine itself connects signals with `callable_mp()`, for example for a joint or the Scene dock.
static bool _is_engine_callable(const Callable &p_callable) {
	const Callable *callable = &p_callable;
	while (callable && callable->is_custom()) {
		const CallableCustom *custom = callable->get_custom();
		if (dynamic_cast<const CallableCustomMethodPointerBase *>(custom)) {
			return true;
		}
		callable = custom->get_base_comparator(); // The callable inside `bind()` and `unbind()`.
	}
	return false;
}

// The server stores an exception only at the body that asked for it, but it counts for both.
static void _find_exceptions(const Node *p_node, HashSet<RID> &r_exceptions) {
	const PhysicsBody2D *body = Object::cast_to<PhysicsBody2D>(p_node);
	if (body) {
		List<RID> others;
		PhysicsServer2D::get_singleton()->body_get_collision_exceptions(body->get_rid(), &others);
		if (!others.is_empty()) {
			r_exceptions.insert(body->get_rid());
		}
		for (const RID &other : others) {
			r_exceptions.insert(other);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_find_exceptions(p_node->get_child(i), r_exceptions);
	}
}

// The physics server puts changed shapes into the space with the next step, and until then a ray finds no wall there.
// Freeing any RID does it at once, for all waiting shapes.
static void _apply_waiting_shapes() {
	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();
	const RID shape = ps->rectangle_shape_create();
	if (shape.is_valid()) {
		ps->free_rid(shape);
	}
}

uint32_t CollisionChunk2D::ChunkBodyKey::hash(const ChunkBodyKey &p_key) {
	uint32_t h = hash_murmur3_one_32(p_key.collision_layer);
	h = hash_murmur3_one_32(p_key.collision_mask, h);
	h = hash_murmur3_one_real(p_key.collision_priority, h);
	h = hash_murmur3_one_real(p_key.friction, h);
	h = hash_murmur3_one_real(p_key.bounce, h);
	h = hash_murmur3_one_32(p_key.group.hash(), h);
	return hash_fmix32(h);
}

bool CollisionChunk2D::ChunkBodyKey::operator==(const ChunkBodyKey &p_key) const {
	return collision_layer == p_key.collision_layer && collision_mask == p_key.collision_mask && collision_priority == p_key.collision_priority && friction == p_key.friction && bounce == p_key.bounce && group == p_key.group;
}

Vector2 CollisionChunk2D::_get_body_center(StaticBody2D *p_body, bool p_with_painted) {
	Rect2 rect;
	bool is_first = true;
	const auto expand = [&](const Vector2 &p_point) {
		if (is_first) {
			rect.position = p_point;
			is_first = false;
		} else {
			rect.expand_to(p_point);
		}
	};

	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Transform2D shape_transform = p_body->shape_owner_get_transform(owner);

		// A broken polygon has no shapes, but still a place.
		const CollisionPolygon2D *polygon = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(owner));
		if (polygon) {
			for (const Vector2 &point : polygon->get_polygon()) {
				expand(shape_transform.xform(point));
			}
			continue;
		}

		for (int i = 0; i < p_body->shape_owner_get_shape_count(owner); i++) {
			const Rect2 shape_rect = p_body->shape_owner_get_shape(owner, i)->get_rect();
			expand(shape_transform.xform(shape_rect.position));
			expand(shape_transform.xform(shape_rect.get_end()));
			expand(shape_transform.xform(Vector2(shape_rect.position.x, shape_rect.get_end().y)));
			expand(shape_transform.xform(Vector2(shape_rect.get_end().x, shape_rect.position.y)));
		}
	}

	if (p_with_painted) {
		Vector<const Polygon2D *> painted;
		_get_painted_polygons(p_body, painted);
		for (const Polygon2D *polygon : painted) {
			for (const Vector<Vector2> &outline : _get_painted_outlines(polygon)) {
				for (const Vector2 &point : outline) {
					expand(polygon->get_transform().xform(point));
				}
			}
		}
	}

	return p_body->get_global_transform().xform(rect.get_center());
}

bool CollisionChunk2D::_is_area_empty() const {
	return size.x <= 0 || size.y <= 0 || Math::is_zero_approx(get_global_transform().determinant());
}

bool CollisionChunk2D::_has_ignored_group() const {
	for (int i = 0; i < collider_groups.size(); i++) {
		const StringName group = collider_groups[i];
		if (group.is_empty() || String(group).begins_with("_") || collider_groups.find(group) != i) {
			return true;
		}
	}
	return false;
}

// `p_centers`: the center without and with painted polygons.
bool CollisionChunk2D::_has_body(const StaticBody2D *p_body, const Vector2 *p_centers) const {
	if (!enabled || !is_inside_tree() || _is_area_empty()) {
		return false;
	}
	const Node *parent = get_parent();
	if (!parent || !parent->is_ancestor_of(p_body)) {
		return false;
	}
	// In another world or canvas, the same position is another place.
	if (p_body->get_world_2d() != get_world_2d() || p_body->get_canvas_layer_instance_id() != get_canvas_layer_instance_id()) {
		return false;
	}
	return Rect2(size * -0.5, size).has_point(get_global_transform().affine_inverse().xform(p_centers[bake_polygons ? 1 : 0]));
}

bool CollisionChunk2D::_is_taken_before(const StaticBody2D *p_body, const Vector2 *p_centers, const Vector<Node *> &p_chunks) const {
	for (const Node *node : p_chunks) {
		if (node == this) {
			return false;
		}
		const CollisionChunk2D *chunk = Object::cast_to<CollisionChunk2D>(node);
		if (chunk && chunk->_has_body(p_body, p_centers)) {
			return true;
		}
	}
	return false;
}

Node *CollisionChunk2D::_get_scene_root() const {
#ifdef TOOLS_ENABLED
	// Not the nodes of the editor itself.
	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root()) {
		return get_tree()->get_edited_scene_root();
	}
#endif // TOOLS_ENABLED
	return get_tree()->get_root();
}

Transform2D CollisionChunk2D::_get_parent_transform() const {
	const CanvasItem *parent = Object::cast_to<CanvasItem>(get_parent());
	return parent ? parent->get_global_transform() : Transform2D();
}

CollisionChunk2D::SkipDetail CollisionChunk2D::_find_tag(const Node *p_node, bool p_with_groups) {
	if (!p_node->get_script().is_null()) {
		return SKIP_DETAIL_SCRIPT;
	}

	List<StringName> metadata;
	p_node->get_meta_list(&metadata);
	for (const StringName &name : metadata) {
		if (!String(name).begins_with("_")) {
			return SKIP_DETAIL_METADATA;
		}
	}

	if (p_node->get_node_tags() != 0) {
		return SKIP_DETAIL_NODE_TAG;
	}

	List<Connection> connections;
	p_node->get_all_signal_connections(&connections);
	for (const Connection &connection : connections) {
		if (!_is_engine_callable(connection.callable)) {
			return SKIP_DETAIL_SIGNAL;
		}
	}

	if (p_with_groups) {
		List<Node::GroupInfo> groups;
		p_node->get_groups(&groups);
		for (const Node::GroupInfo &group : groups) {
			if (!String(group.name).begins_with("_")) {
				return SKIP_DETAIL_SHAPE_IN_GROUP;
			}
		}
	}

	return SKIP_DETAIL_NONE;
}

CollisionChunk2D::SkipDetail CollisionChunk2D::_check_shapes(StaticBody2D *p_body, uint32_t p_owner, int &r_shape_count) {
	const int count = p_body->shape_owner_get_shape_count(p_owner);
	const bool is_flat = Math::is_zero_approx((p_body->get_global_transform() * p_body->shape_owner_get_transform(p_owner)).determinant());

	const CollisionPolygon2D *polygon_node = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(p_owner));
	if (polygon_node) {
		if (polygon_node->get_build_mode() == CollisionPolygon2D::BUILD_SEGMENTS) {
			return SKIP_DETAIL_LINE;
		}
		const Vector<Vector2> polygon = polygon_node->get_polygon();
		if (polygon.size() < 3) {
			return SKIP_DETAIL_NONE; // It never had a shape.
		}
		real_t shapes_area = 0;
		for (int i = 0; i < count; i++) {
			const Ref<ConvexPolygonShape2D> convex = p_body->shape_owner_get_shape(p_owner, i);
			if (convex.is_valid()) {
				shapes_area += _get_area(convex->get_points());
			}
		}
		// The shapes have to cover the outline, else merging would change the wall.
		const real_t area = _get_area(polygon);
		if (is_flat || Math::is_zero_approx(area) || Math::abs(shapes_area - area) > area * real_t(0.001) || _is_crossing_itself(polygon)) {
			return SKIP_DETAIL_BROKEN;
		}
		r_shape_count += count;
		return SKIP_DETAIL_NONE;
	}

	for (int i = 0; i < count; i++) {
		const Ref<Shape2D> shape = p_body->shape_owner_get_shape(p_owner, i);
		const RectangleShape2D *rectangle = Object::cast_to<RectangleShape2D>(shape.ptr());
		const ConvexPolygonShape2D *convex = Object::cast_to<ConvexPolygonShape2D>(shape.ptr());
		if (rectangle) {
			if (is_flat || rectangle->get_size().x <= 0 || rectangle->get_size().y <= 0) {
				return SKIP_DETAIL_BROKEN;
			}
		} else if (convex) {
			if (convex->get_points().size() < 3) {
				continue;
			}
			if (is_flat || !_is_convex(convex->get_points())) {
				return SKIP_DETAIL_BROKEN;
			}
		} else if (Object::cast_to<ConcavePolygonShape2D>(shape.ptr()) || Object::cast_to<SegmentShape2D>(shape.ptr()) || Object::cast_to<SeparationRayShape2D>(shape.ptr()) || Object::cast_to<WorldBoundaryShape2D>(shape.ptr())) {
			return SKIP_DETAIL_LINE;
		} else {
			return SKIP_DETAIL_ROUND;
		}
		r_shape_count++;
	}
	return SKIP_DETAIL_NONE;
}

// Empty, double and reserved names in the list never match, because reserved groups of the body do not count.
CollisionChunk2D::Skip CollisionChunk2D::_check_groups(const StaticBody2D *p_body, StringName &r_group) const {
	List<Node::GroupInfo> groups;
	p_body->get_groups(&groups);
	int listed_count = 0;
	bool has_other = false;
	for (const Node::GroupInfo &group : groups) {
		if (String(group.name).begins_with("_")) {
			continue;
		}
		if (collider_groups.has(group.name)) {
			listed_count++;
			r_group = group.name;
		} else {
			has_other = true;
		}
	}
	if (listed_count > 1) {
		return { SKIP_REASON_GROUP, SKIP_DETAIL_TWO_GROUPS };
	}
	if (has_other) {
		return { SKIP_REASON_GROUP, SKIP_DETAIL_GROUP_NOT_LISTED };
	}
	return Skip();
}

// The first reason in the order of `SkipReason` counts. `r_group` is only valid without a reason.
CollisionChunk2D::Skip CollisionChunk2D::_check_body(StaticBody2D *p_body, const HashSet<RID> &p_exceptions, StringName &r_group) const {
	SkipDetail detail = _find_tag(p_body, false);
	if (detail != SKIP_DETAIL_NONE) {
		return { SKIP_REASON_TAGGED, detail };
	}
	if (p_exceptions.has(p_body->get_rid())) {
		return { SKIP_REASON_TAGGED, SKIP_DETAIL_EXCEPTION };
	}
	if (p_body->is_pickable()) {
		return { SKIP_REASON_TAGGED, SKIP_DETAIL_PICKABLE };
	}

	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Node *node = Object::cast_to<Node>(p_body->shape_owner_get_owner(owner));
		// A script can also add shapes to the body itself.
		if (!node || node == p_body) {
			continue;
		}
		detail = _find_tag(node, true);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_TAGGED, detail };
		}
	}

	Vector<const Polygon2D *> painted;
	if (bake_polygons) {
		_get_painted_polygons(p_body, painted);
	}
	for (const Polygon2D *polygon : painted) {
		detail = _find_tag(polygon, true);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_TAGGED, detail };
		}
	}

	int shape_count = 0;
	bool is_one_way = false;
	bool is_disabled = !p_body->is_enabled() && p_body->get_disable_mode() == CollisionObject2D::DISABLE_MODE_REMOVE;
	for (const uint32_t owner : owners) {
		detail = _check_shapes(p_body, owner, shape_count);
		if (detail != SKIP_DETAIL_NONE) {
			return { SKIP_REASON_SHAPE, detail };
		}
		is_one_way = is_one_way || p_body->is_shape_owner_one_way_collision_enabled(owner);
		is_disabled = is_disabled || p_body->is_shape_owner_disabled(owner);
	}
	for (const Polygon2D *polygon : painted) {
		const bool is_flat = Math::is_zero_approx(polygon->get_global_transform().determinant());
		for (const Vector<Vector2> &outline : _get_painted_outlines(polygon)) {
			if (is_flat || Math::is_zero_approx(_get_area(outline)) || _is_crossing_itself(outline)) {
				return { SKIP_REASON_SHAPE, SKIP_DETAIL_BROKEN };
			}
			shape_count++;
		}
	}
	if (shape_count == 0) {
		return { SKIP_REASON_SHAPE, SKIP_DETAIL_NO_SHAPE };
	}
	if (is_one_way) {
		return { SKIP_REASON_ONE_WAY, SKIP_DETAIL_NONE };
	}
	if (is_disabled) {
		return { SKIP_REASON_DISABLED, SKIP_DETAIL_NONE };
	}
	if (p_body->get_constant_linear_velocity() != Vector2() || p_body->get_constant_angular_velocity() != 0) {
		return { SKIP_REASON_SURFACE_VELOCITY, SKIP_DETAIL_NONE };
	}
	return _check_groups(p_body, r_group);
}

void CollisionChunk2D::_find_bodies(Node *p_parent, const Vector<Node *> &p_chunks, const HashSet<RID> &p_exceptions, WallKinds &r_kinds) {
	for (int i = 0; i < p_parent->get_child_count(); i++) {
		Node *child = p_parent->get_child(i);
		_find_bodies(child, p_chunks, p_exceptions, r_kinds);

		StaticBody2D *body = Object::cast_to<StaticBody2D>(child);
		if (!body || Object::cast_to<AnimatableBody2D>(body)) {
			continue;
		}
		if (body->get_internal_mode() != INTERNAL_MODE_DISABLED && Object::cast_to<CollisionChunk2D>(p_parent)) {
			continue; // The collider of a group.
		}
		const Vector2 centers[2] = { _get_body_center(body, false), _get_body_center(body, true) };
		if (!_has_body(body, centers)) {
			continue;
		}
		if (_is_taken_before(body, centers, p_chunks)) {
			skipped.insert(body->get_instance_id(), { SKIP_REASON_OTHER_CHUNK, SKIP_DETAIL_NONE });
			continue;
		}
		ChunkBodyKey key;
		const Skip skip = _check_body(body, p_exceptions, key.group);
		if (skip.reason != SKIP_REASON_NONE) {
			skipped.insert(body->get_instance_id(), skip);
			continue;
		}
		if (Math::is_zero_approx(parent_transform.determinant())) {
			skipped.insert(body->get_instance_id(), { SKIP_REASON_SHAPE, SKIP_DETAIL_BROKEN });
			continue;
		}

		key.collision_layer = body->get_collision_layer();
		key.collision_mask = body->get_collision_mask();
		key.collision_priority = body->get_collision_priority();
		const Ref<PhysicsMaterial> physics_material = body->get_physics_material_override();
		key.friction = physics_material.is_valid() ? physics_material->computed_friction() : real_t(1.0);
		key.bounce = physics_material.is_valid() ? physics_material->computed_bounce() : real_t(0.0);
		r_kinds[key].push_back(_get_wall(body));
	}
}

// The error of the merge must stay small on the screen, also in a big parent.
real_t CollisionChunk2D::_get_merge_scale() const {
	const Vector2 parent_scale = parent_transform.get_scale().abs();
	return MERGE_SCALE * MAX(real_t(1.0), MAX(parent_scale.x, parent_scale.y));
}

CollisionChunk2D::Wall CollisionChunk2D::_get_wall(StaticBody2D *p_body) const {
	const real_t merge_scale = _get_merge_scale();
	const Transform2D to_merge = Transform2D().scaled(Vector2(merge_scale, merge_scale)) * parent_transform.affine_inverse() * p_body->get_global_transform();

	Wall wall;
	wall.body = p_body;

	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Transform2D shape_transform = to_merge * p_body->shape_owner_get_transform(owner);
		const int count = p_body->shape_owner_get_shape_count(owner);

		const CollisionPolygon2D *polygon = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(owner));
		if (polygon) {
			_add_outline(polygon->get_polygon(), shape_transform, wall.outlines);
			wall.shape_count += count;
			continue;
		}

		for (int i = 0; i < count; i++) {
			const Ref<Shape2D> shape = p_body->shape_owner_get_shape(owner, i);
			const RectangleShape2D *rectangle = Object::cast_to<RectangleShape2D>(shape.ptr());
			const ConvexPolygonShape2D *convex = Object::cast_to<ConvexPolygonShape2D>(shape.ptr());
			if (rectangle) {
				const Vector2 half = rectangle->get_size() * real_t(0.5);
				_add_outline({ -half, Vector2(half.x, -half.y), half, Vector2(-half.x, half.y) }, shape_transform, wall.outlines);
				wall.shape_count++;
			} else if (convex && convex->get_points().size() >= 3) {
				_add_outline(convex->get_points(), shape_transform, wall.outlines);
				wall.shape_count++;
			}
		}
	}

	if (painted_baked) {
		Vector<const Polygon2D *> painted;
		_get_painted_polygons(p_body, painted);
		for (const Polygon2D *polygon : painted) {
			for (const Vector<Vector2> &outline : _get_painted_outlines(polygon)) {
				_add_outline(outline, to_merge * polygon->get_transform(), wall.outlines);
				wall.is_painted = true;
			}
		}
	}
	return wall;
}

// Returns `false` if the shapes do not cover the merged outlines.
bool CollisionChunk2D::_merge_outlines(const LocalVector<Wall> &p_walls, Vector<Vector<Vector2>> &r_shapes, Vector<Vector<Vector2>> &r_outlines) {
	bool is_on_grid = true;
	for (const Wall &wall : p_walls) {
		for (const Vector<Vector2> &outline : wall.outlines) {
			is_on_grid = is_on_grid && _is_on_grid(outline);
		}
	}

	Vector<Vector<Vector2>> outlines;
	for (const Wall &wall : p_walls) {
		for (const Vector<Vector2> &outline : wall.outlines) {
			outlines.push_back(is_on_grid ? outline : _grow_outline(outline));
		}
	}

	if (is_on_grid) {
		_join_rows(outlines);
	}

	Vector<Vector<Vector2>> outer;
	Vector<Vector<Vector2>> holes;
	Geometry2D::merge_many_polygons(outlines, outer, holes);

	// Each outline is cut into shapes on its own, with its own holes.
	struct Part {
		Vector<Vector2> outline;
		Vector<Vector<Vector2>> holes;
		Rect2 rect;
		real_t area = 0;
	};
	LocalVector<Part> parts;
	for (const Vector<Vector2> &polygon : outer) {
		Part part;
		part.outline = _simplify_outline(polygon);
		part.area = _get_area(part.outline);
		if (part.outline.size() < 3 || Math::is_zero_approx(part.area)) {
			continue;
		}
		part.rect = _get_rect(part.outline);
		parts.push_back(part);
	}
	for (const Vector<Vector2> &polygon : holes) {
		const Vector<Vector2> hole = _simplify_outline(polygon);
		if (hole.size() < 3 || Math::is_zero_approx(_get_area(hole))) {
			continue;
		}
		// An island in a hole can have holes too, so the smallest outline around it counts.
		const Rect2 rect = _get_rect(hole).grow(-MERGE_SIMPLIFY);
		Part *owner = nullptr;
		for (Part &part : parts) {
			if ((!owner || part.area < owner->area) && part.rect.encloses(rect) && _is_hole_of(hole, part.outline)) {
				owner = &part;
			}
		}
		if (!owner) {
			return false;
		}
		owner->holes.push_back(hole);
	}

	r_shapes.clear();
	r_outlines.clear();
	for (const Part &part : parts) {
		r_outlines.push_back(part.outline);
		r_outlines.append_array(part.holes);
		real_t area = part.area;
		for (const Vector<Vector2> &hole : part.holes) {
			area -= _get_area(hole);
		}
		for (const Vector<Vector2> &convex : Geometry2D::decompose_many_polygons_in_convex({ part.outline }, part.holes)) {
			area -= _get_area(convex);
			const Vector<Vector2> corners = _get_corners(convex);
			if (corners.size() >= 3) {
				r_shapes.push_back(corners);
			}
		}
		if (Math::abs(area) > MAX(part.area * real_t(0.001), real_t(0.01))) {
			return false;
		}
	}
	return !r_shapes.is_empty();
}

void CollisionChunk2D::_add_merged(const Wall &p_wall, const ChunkBodyKey &p_key) {
	MergedWall wall;
	wall.key = p_key;
	wall.place = parent_transform.affine_inverse() * p_wall.body->get_global_transform();
	wall.painted_hash = painted_baked ? _hash_painted(p_wall.body) : 0;
	wall.shape_count = p_wall.shape_count;
	merged.insert(p_wall.body->get_instance_id(), wall);
}

void CollisionChunk2D::_build_kind(const ChunkBodyKey &p_key, const LocalVector<Wall> &p_walls) {
	int single_count = 0;
	for (const Wall &wall : p_walls) {
		single_count += wall.shape_count;
	}

	Vector<Vector<Vector2>> shapes;
	Vector<Vector<Vector2>> outlines;
	if (_merge_outlines(p_walls, shapes, outlines) && shapes.size() < single_count) {
		for (const Wall &wall : p_walls) {
			_add_merged(wall, p_key);
		}
		_build_body(p_key, shapes, outlines, p_walls[0].body);
		return;
	}

	// Without a gain, only the painted walls need a collider of the chunk.
	LocalVector<Wall> painted;
	for (const Wall &wall : p_walls) {
		if (wall.is_painted) {
			painted.push_back(wall);
		} else {
			skipped.insert(wall.body->get_instance_id(), { SKIP_REASON_NO_GAIN, SKIP_DETAIL_NONE });
		}
	}
	if (painted.is_empty()) {
		return;
	}
	const bool is_merged = _merge_outlines(painted, shapes, outlines);
	for (const Wall &wall : painted) {
		if (is_merged) {
			_add_merged(wall, p_key);
		} else {
			skipped.insert(wall.body->get_instance_id(), { SKIP_REASON_SHAPE, SKIP_DETAIL_BROKEN });
		}
	}
	if (is_merged) {
		_build_body(p_key, shapes, outlines, painted[0].body);
	}
}

void CollisionChunk2D::_create_body(ChunkBody &r_body) {
	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();
	r_body.body = ps->body_create();
	ps->body_set_mode(r_body.body, PS2DE::BODY_MODE_STATIC);
	ps->body_set_state(r_body.body, PS2DE::BODY_STATE_TRANSFORM, parent_transform);
	ps->body_attach_object_instance_id(r_body.body, get_instance_id());
	ps->body_attach_canvas_instance_id(r_body.body, get_canvas_layer_instance_id());
	ps->body_set_collision_layer(r_body.body, r_body.key.collision_layer);
	ps->body_set_collision_mask(r_body.body, r_body.key.collision_mask);
	ps->body_set_collision_priority(r_body.body, r_body.key.collision_priority);
	ps->body_set_param(r_body.body, PS2DE::BODY_PARAM_FRICTION, r_body.key.friction);
	ps->body_set_param(r_body.body, PS2DE::BODY_PARAM_BOUNCE, r_body.key.bounce);
	ps->body_set_pickable(r_body.body, false);
	ps->body_set_space(r_body.body, get_world_2d()->get_space());
}

// A hit returns this node, so a script can ask it for the group. Without an owner, it is neither saved nor duplicated.
void CollisionChunk2D::_create_collider(ChunkBody &r_body) {
	StaticBody2D *collider = memnew(StaticBody2D);
	collider->set_collision_layer(r_body.key.collision_layer);
	collider->set_collision_mask(r_body.key.collision_mask);
	collider->set_collision_priority(r_body.key.collision_priority);
	// The colliders without a group do not depend on the process mode either.
	collider->set_disable_mode(StaticBody2D::DISABLE_MODE_KEEP_ACTIVE);
	collider->add_to_group(r_body.key.group);
	// It follows the parent of the chunk, not the chunk.
	collider->set_as_top_level(true);
	collider->set_transform(parent_transform);
	r_body.collider = collider->get_instance_id();
	r_body.body = collider->get_rid();
	add_child(collider, false, INTERNAL_MODE_BACK);
	collider->connect(SceneStringName(tree_exiting), callable_mp(this, &CollisionChunk2D::_queue_build));
}

// `p_wall`: one of the merged walls. The hidden node of a group gets its material.
void CollisionChunk2D::_build_body(const ChunkBodyKey &p_key, const Vector<Vector<Vector2>> &p_shapes, const Vector<Vector<Vector2>> &p_outlines, const StaticBody2D *p_wall) {
	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();

	// The same body goes on, so an area does not report that it left and came back.
	ChunkBody *chunk_body = nullptr;
	for (ChunkBody &E : bodies) {
		if (E.key == p_key) {
			chunk_body = &E;
			break;
		}
	}
	if (!chunk_body) {
		bodies.push_back(ChunkBody());
		chunk_body = &bodies[bodies.size() - 1];
		chunk_body->key = p_key;
		// The editor needs no node, a hit is only asked for its group in the game.
		if (p_key.group.is_empty() || Engine::get_singleton()->is_editor_hint()) {
			_create_body(*chunk_body);
		} else {
			_create_collider(*chunk_body);
		}
	}
	chunk_body->is_used = true;
	// In the game, the group may be gone from a list that still waits for `bake()`. The color stays then.
	const int group_index = p_key.group.is_empty() ? -1 : collider_groups.find(p_key.group);
	if (group_index >= 0) {
		chunk_body->group_index = group_index;
	}

	StaticBody2D *collider = _get_collider(*chunk_body);
	uint32_t shape_owner = 0;
	if (collider) {
		collider->set_physics_material_override(p_wall->get_physics_material_override());
		List<uint32_t> owners;
		collider->get_shape_owners(&owners);
		for (const uint32_t owner : owners) {
			collider->remove_shape_owner(owner);
		}
		shape_owner = collider->create_shape_owner(collider);
	} else {
		ps->body_clear_shapes(chunk_body->body);
		for (const RID &shape : chunk_body->shapes) {
			ps->free_rid(shape);
		}
	}
	chunk_body->shapes.clear();

	const real_t merge_scale = _get_merge_scale();
	chunk_body->outlines = p_outlines;
	for (Vector<Vector2> &outline : chunk_body->outlines) {
		for (Vector2 &point : outline) {
			point /= merge_scale;
		}
	}
	for (const Vector<Vector2> &polygon : p_shapes) {
		Vector<Vector2> points = polygon;
		for (Vector2 &point : points) {
			point /= merge_scale;
		}
		if (collider) {
			Ref<ConvexPolygonShape2D> convex;
			convex.instantiate();
			convex->set_points(points);
			collider->shape_owner_add_shape(shape_owner, convex);
			chunk_body->shapes.push_back(convex->get_rid());
			continue;
		}
		// As `ConvexPolygonShape2D` does it.
		if (Geometry2D::is_polygon_clockwise(points)) {
			points.reverse();
		}
		const RID shape = ps->convex_polygon_shape_create();
		ps->shape_set_data(shape, points);
		ps->body_add_shape(chunk_body->body, shape);
		chunk_body->shapes.push_back(shape);
	}
}

void CollisionChunk2D::_free_body(ChunkBody &p_body) {
	if (p_body.collider.is_valid()) {
		StaticBody2D *collider = ObjectDB::get_instance<StaticBody2D>(p_body.collider);
		if (collider) {
			const Callable on_exiting = callable_mp(this, &CollisionChunk2D::_queue_build);
			if (collider->is_connected(SceneStringName(tree_exiting), on_exiting)) {
				collider->disconnect(SceneStringName(tree_exiting), on_exiting);
			}
			// Out of the tree it is no longer solid.
			if (collider->get_parent() == this) {
				remove_child(collider);
			}
			collider->queue_free();
		}
		return;
	}
	PhysicsServer2D *ps = PhysicsServer2D::get_singleton();
	ps->free_rid(p_body.body);
	for (const RID &shape : p_body.shapes) {
		ps->free_rid(shape);
	}
}

void CollisionChunk2D::_free_unused_bodies() {
	LocalVector<ChunkBody> unused;
	for (uint32_t i = bodies.size(); i > 0; i--) {
		if (!bodies[i - 1].is_used) {
			unused.push_back(bodies[i - 1]);
			bodies.remove_at(i - 1);
		}
	}
	// An area reports the end of a node at once, and a script may change the chunk then.
	for (ChunkBody &E : unused) {
		_free_body(E);
	}
}

// Returns `nullptr` without a group, and if a script freed the node or took it away.
StaticBody2D *CollisionChunk2D::_get_collider(const ChunkBody &p_body) const {
	StaticBody2D *collider = p_body.collider.is_valid() ? ObjectDB::get_instance<StaticBody2D>(p_body.collider) : nullptr;
	return collider && collider->get_parent() == this && collider->get_internal_mode() == INTERNAL_MODE_BACK ? collider : nullptr;
}

// The shapes of a wall no longer rest.
void CollisionChunk2D::_release_body(StaticBody2D *p_body) {
	if (PhysicsServer2D::get_singleton()->is_flushing_queries()) {
		// The physics server refuses it now. Static, because the chunk may be gone by then.
		callable_mp_static(&CollisionChunk2D::_release_late_body).call_deferred(p_body->get_instance_id());
	} else {
		p_body->set_chunk_shapes({});
		p_body->set_chunk_hook(Callable());
	}
}

void CollisionChunk2D::_release_late_body(ObjectID p_body) {
	StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(p_body);
	if (!body) {
		return;
	}
	if (body->is_inside_tree()) {
		// A chunk may have taken it in again since then, or follows its painted outline.
		for (const Node *node : body->get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP)) {
			const CollisionChunk2D *chunk = Object::cast_to<CollisionChunk2D>(node);
			if (chunk && (chunk->merged.has(p_body) || chunk->painted_walls.has(p_body))) {
				return;
			}
		}
	}
	body->set_chunk_shapes({});
	body->set_chunk_hook(Callable());
}

// It leaves the merge without `bake()`. What is only painted stays solid too.
void CollisionChunk2D::_release_changed_body(StaticBody2D *p_body) {
	_release_body(p_body);
	if (painted_baked && !Engine::get_singleton()->is_editor_hint()) {
		painted_walls.insert(p_body->get_instance_id(), PaintedWall());
		_queue_painted_update();
	}
}

// Of the area, after a full build looked at all walls. A chunk that does not merge painted walls has no outside for them.
bool CollisionChunk2D::_is_outside(const StaticBody2D *p_body) const {
	const ObjectID id = p_body->get_instance_id();
	return enabled && painted_baked && !_is_area_empty() && p_body->is_inside_tree() && get_parent() && get_parent()->is_ancestor_of(p_body) && !merged.has(id) && !skipped.has(id);
}

void CollisionChunk2D::_queue_painted_update() {
	if (!is_painted_update_queued) {
		is_painted_update_queued = true;
		// Before the next physics step, as a build. The physics server may refuse new shapes now.
		callable_mp(this, &CollisionChunk2D::_deferred_painted_update).call_deferred();
	}
}

void CollisionChunk2D::_deferred_painted_update() {
	is_painted_update_queued = false;
	_update_painted_walls();
	_apply_waiting_shapes();
}

// Only the shapes of the changed walls are made again, the chunk is not built.
void CollisionChunk2D::_update_painted_walls() {
	LocalVector<ObjectID> gone;
	for (KeyValue<ObjectID, PaintedWall> &E : painted_walls) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (!body) {
			gone.push_back(E.key);
			continue;
		}
		if (!E.value.is_changed) {
			continue;
		}
		body->set_chunk_hook(callable_mp(this, &CollisionChunk2D::_on_body_changed), false);
		if (!body->is_inside_tree()) {
			continue; // Its polygons report when they are back.
		}
		E.value.is_changed = false;
		const uint32_t painted_hash = _hash_painted(body);
		if (E.value.painted_hash != painted_hash) {
			E.value.painted_hash = painted_hash;
			body->set_chunk_shapes(_make_painted_shapes(body));
		}
	}
	for (const ObjectID &id : gone) {
		painted_walls.erase(id);
	}
}

// All walls with this key have their own collider again.
void CollisionChunk2D::_release_kind(const ChunkBodyKey &p_key, const Skip &p_skip) {
	LocalVector<ObjectID> walls;
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		if (E.value.key == p_key) {
			walls.push_back(E.key);
		}
	}
	for (const ObjectID &id : walls) {
		merged.erase(id);
		skipped.insert(id, p_skip);
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(id);
		if (body) {
			_release_changed_body(body);
		}
	}
}

// The walls of a group whose node is gone are solid again by themselves, until `bake()`.
void CollisionChunk2D::_release_lost_colliders() {
	for (ChunkBody &E : bodies) {
		E.is_used = E.collider.is_null() || _get_collider(E);
		if (!E.is_used) {
			_release_kind(E.key, { SKIP_REASON_CHANGED, SKIP_DETAIL_NONE });
		}
	}
	_free_unused_bodies();
}

void CollisionChunk2D::_follow_parent() {
	const Transform2D new_transform = _get_parent_transform();
	if (parent_transform == new_transform) {
		return;
	}
	parent_transform = new_transform;
	for (const ChunkBody &E : bodies) {
		StaticBody2D *collider = _get_collider(E);
		if (collider) {
			collider->set_transform(parent_transform);
		}
		// The node may tell the server only in the next frame, that is too late for the next step.
		if (collider || E.collider.is_null()) {
			PhysicsServer2D::get_singleton()->body_set_state(E.body, PS2DE::BODY_STATE_TRANSFORM, parent_transform);
		}
	}
}

// The shapes of a merged body rest. Another chunk that had it gives it up.
void CollisionChunk2D::_take_body(StaticBody2D *p_body, const Vector<Node *> &p_chunks) {
	for (Node *node : p_chunks) {
		CollisionChunk2D *chunk = Object::cast_to<CollisionChunk2D>(node);
		if (chunk && chunk != this) {
			chunk->_drop_body(p_body->get_instance_id(), SKIP_REASON_OTHER_CHUNK);
		}
	}
	p_body->set_chunk_shapes({});
	p_body->set_chunk_hook(callable_mp(this, &CollisionChunk2D::_on_body_changed));
}

// Its kind is built again without it. Only `bake()` takes it in again.
void CollisionChunk2D::_drop_body(ObjectID p_body, SkipReason p_reason) {
	if (p_reason == SKIP_REASON_OTHER_CHUNK && painted_walls.erase(p_body)) {
		skipped.insert(p_body, { p_reason, SKIP_DETAIL_NONE });
	}
	const MergedWall *wall = merged.getptr(p_body);
	if (wall) {
		changed_kinds.insert(wall->key);
		merged.erase(p_body);
		skipped.insert(p_body, { p_reason, SKIP_DETAIL_NONE });
		_queue_build();
	}
}

void CollisionChunk2D::_release_all() {
	for (ChunkBody &E : bodies) {
		_free_body(E);
	}
	bodies.clear();
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body) {
			_release_body(body);
		}
	}
	for (const KeyValue<ObjectID, PaintedWall> &E : painted_walls) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body) {
			_release_body(body);
		}
	}
	_apply_waiting_shapes();
	painted_walls.clear();
	merged.clear();
	skipped.clear();
	changed_kinds.clear();
	dirty = false;
	is_build_queued = false;
	is_built = false;
#ifdef TOOLS_ENABLED
	shown_warnings.clear();
#endif // TOOLS_ENABLED
}

// A level that moves as a whole does not move its walls against the parent of the chunk.
bool CollisionChunk2D::_is_in_place(const StaticBody2D *p_body, const Transform2D &p_place) const {
	const Transform2D expected = parent_transform * p_place;
	const Transform2D actual = p_body->get_global_transform();
	// Far away from the origin, the numbers are less exact.
	const real_t tolerance = real_t(0.01) + real_t(0.000004) * MAX(expected.get_origin().length(), parent_transform.get_origin().length());
	if (expected.get_origin().distance_to(actual.get_origin()) > tolerance) {
		return false;
	}
	for (int i = 0; i < 2; i++) {
		if (expected[i].distance_to(actual[i]) > real_t(0.00001) * MAX(real_t(1.0), expected[i].length())) {
			return false;
		}
	}
	return true;
}

void CollisionChunk2D::_on_body_changed(Object *p_body, int p_change) {
	StaticBody2D *body = Object::cast_to<StaticBody2D>(p_body);
	PaintedWall *painted_wall = body ? painted_walls.getptr(body->get_instance_id()) : nullptr;
	if (painted_wall) {
		// Every other change reaches its collider by itself.
		if (p_change == CollisionObject2D::CHUNK_CHANGE_PAINTED) {
			painted_wall->is_changed = true;
			_queue_painted_update();
		}
		return;
	}
	const MergedWall *wall = body ? merged.getptr(body->get_instance_id()) : nullptr;
	if (!wall) {
		return;
	}
	if (p_change == CollisionObject2D::CHUNK_CHANGE_PAINTED && (!painted_baked || wall->painted_hash == _hash_painted(body))) {
		return;
	}
	if (p_change == CollisionObject2D::CHUNK_CHANGE_TRANSFORM) {
		// The wall may hear of a moved parent before the chunk does.
		_follow_parent();
		if (_is_in_place(body, wall->place)) {
			return;
		}
	}

	// In the editor, no wall stays out.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
		return;
	}

	_release_changed_body(body);
	_drop_body(body->get_instance_id(), SKIP_REASON_CHANGED);
}

void CollisionChunk2D::_queue_build() {
	if (is_build_queued || !is_inside_tree()) {
		return;
	}
	is_build_queued = true;
	// The deferred calls run before the next physics step.
	callable_mp(this, &CollisionChunk2D::_deferred_build).call_deferred();
}

void CollisionChunk2D::_deferred_build() {
	if (!is_build_queued || !is_inside_tree()) {
		return;
	}
	is_build_queued = false;

	const bool is_full = dirty;
	dirty = false;
	_release_lost_colliders();
	_follow_parent();
	if (is_full) {
		_build_all();
	} else {
		_build_changed_kinds();
	}
	_update_painted_walls();
	_apply_waiting_shapes();
	is_built = true;
	queue_redraw();
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		const PackedStringArray warnings = get_configuration_warnings();
		if (warnings != shown_warnings) {
			shown_warnings = warnings;
			update_configuration_warnings();
		}
	}
#endif // TOOLS_ENABLED

	emit_signal(SNAME("baked"));
}

void CollisionChunk2D::_build_all() {
	const HashMap<ObjectID, MergedWall> old_merged(merged);
	const HashMap<ObjectID, PaintedWall> old_painted(painted_walls);
	painted_walls.clear();
	merged.clear();
	skipped.clear();
	changed_kinds.clear();
	for (ChunkBody &E : bodies) {
		E.is_used = false;
	}
	painted_baked = bake_polygons;

	const Vector<Node *> chunks = get_tree()->get_nodes_in_group(COLLISION_CHUNKS_GROUP);
	if (enabled && !_is_area_empty() && get_parent()) {
		HashSet<RID> exceptions;
		_find_exceptions(_get_scene_root(), exceptions);
		WallKinds kinds;
		_find_bodies(get_parent(), chunks, exceptions, kinds);
		for (const KeyValue<ChunkBodyKey, LocalVector<Wall>> &E : kinds) {
			_build_kind(E.key, E.value);
		}
	}

	// In the same step in which the chunk takes over, so no wall is ever missing.
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		if (!old_merged.has(E.key)) {
			_take_body(ObjectDB::get_instance<StaticBody2D>(E.key), chunks);
		}
	}
	for (const KeyValue<ObjectID, MergedWall> &E : old_merged) {
		StaticBody2D *body = merged.has(E.key) ? nullptr : ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body && _is_outside(body) && !_is_in_place(body, E.value.place)) {
			_release_changed_body(body); // It moved out right before this build.
		} else if (body) {
			_release_body(body);
		}
	}
	for (const KeyValue<ObjectID, PaintedWall> &E : old_painted) {
		StaticBody2D *body = merged.has(E.key) ? nullptr : ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body && _is_outside(body)) {
			painted_walls.insert(E.key, E.value); // It slid out of the area and keeps its own collider.
		} else if (body) {
			_release_body(body);
		}
	}
	_free_unused_bodies();
}

// Only the walls that are still merged count. New ones, a new size and new groups wait for `bake()`.
void CollisionChunk2D::_build_changed_kinds() {
	LocalVector<ObjectID> gone;
	for (const KeyValue<ObjectID, Skip> &E : skipped) {
		const StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (!body || !body->is_inside_tree()) {
			gone.push_back(E.key);
		}
	}
	for (const ObjectID &id : gone) {
		skipped.erase(id);
	}

	for (ChunkBody &E : bodies) {
		E.is_used = !changed_kinds.has(E.key);
	}
	const bool is_flat = Math::is_zero_approx(parent_transform.determinant());
	for (const ChunkBodyKey &key : changed_kinds) {
		if (is_flat) {
			// Scaled to 0, the outlines are lost. As in `_find_bodies()`.
			_release_kind(key, { SKIP_REASON_SHAPE, SKIP_DETAIL_BROKEN });
			continue;
		}
		LocalVector<Wall> walls;
		for (const KeyValue<ObjectID, MergedWall> &E : merged) {
			StaticBody2D *body = E.value.key == key ? ObjectDB::get_instance<StaticBody2D>(E.key) : nullptr;
			if (body) {
				walls.push_back(_get_wall(body));
			}
		}
		for (const Wall &wall : walls) {
			merged.erase(wall.body->get_instance_id());
		}
		if (!walls.is_empty()) {
			_build_kind(key, walls);
		}
		for (const Wall &wall : walls) {
			if (!merged.has(wall.body->get_instance_id())) {
				_release_changed_body(wall.body); // Without the lost wall, merging saves nothing.
			}
		}
	}
	changed_kinds.clear();
	_free_unused_bodies();
}

// The outlines follow the parent, not the chunk.
void CollisionChunk2D::_update_outline_transform() {
	const Transform2D transform_now = get_global_transform();
	if (outline_item.is_valid() && !Math::is_zero_approx(transform_now.determinant())) {
		RenderingServer::get_singleton()->canvas_item_set_transform(outline_item, transform_now.affine_inverse() * parent_transform);
	}
}

void CollisionChunk2D::_draw_outlines() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (outline_item.is_valid()) {
		rs->canvas_item_clear(outline_item);
	}
	if (bodies.is_empty() || (!Engine::get_singleton()->is_editor_hint() && !PhysicsServer2D::get_singleton()->debug_is_enabled())) {
		return;
	}
	if (outline_item.is_null()) {
		outline_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(outline_item, get_canvas_item());
		rs->canvas_item_set_z_index(outline_item, RSE::CANVAS_ITEM_Z_MAX - 1);
	}
	_update_outline_transform();

	// The lines are as thick in a scaled parent.
	const Vector2 parent_scale = parent_transform.get_scale().abs();
	const real_t pixel = real_t(1.0) / MAX(MAX(parent_scale.x, parent_scale.y), real_t(CMP_EPSILON));
	for (const ChunkBody &E : bodies) {
		const Color color = get_group_color(E.group_index);
		Vector<Vector2> dashes;
		for (const RID &shape : E.shapes) {
			const Vector<Vector2> points = PhysicsServer2D::get_singleton()->shape_get_data(shape);
			if (points.size() < 3) {
				continue;
			}
			rs->canvas_item_add_polygon(outline_item, points, { Color(color, FILL_ALPHA) });
			for (int i = 0; i < points.size(); i++) {
				_add_dashes(points[i], points[(i + 1) % points.size()], CUT_DASH * pixel, dashes);
			}
		}
		if (!dashes.is_empty()) {
			rs->canvas_item_add_multiline(outline_item, dashes, { Color(color, CUT_ALPHA) }, CUT_WIDTH * pixel);
		}
	}
	// On top, so the dashes are only visible at the cuts.
	for (const ChunkBody &E : bodies) {
		for (const Vector<Vector2> &outline : E.outlines) {
			Vector<Vector2> line = outline;
			line.push_back(outline[0]);
			rs->canvas_item_add_polyline(outline_item, line, { get_group_color(E.group_index) }, OUTLINE_WIDTH * pixel);
		}
	}
}

void CollisionChunk2D::_free_outline_item() {
	if (outline_item.is_valid()) {
		RenderingServer::get_singleton()->free_rid(outline_item);
		outline_item = RID();
	}
}

void CollisionChunk2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_to_group(COLLISION_CHUNKS_GROUP);
			bake();
		} break;

		case NOTIFICATION_DRAW: {
			_draw_outlines();
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			_follow_parent();
			_update_outline_transform();
			if (Engine::get_singleton()->is_editor_hint()) {
				bake();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_from_group(COLLISION_CHUNKS_GROUP);
			_release_all();
			_free_outline_item();
		} break;

		case NOTIFICATION_WORLD_2D_CHANGED: {
			const RID space = get_world_2d()->get_space();
			for (const ChunkBody &E : bodies) {
				if (E.collider.is_null()) {
					PhysicsServer2D::get_singleton()->body_set_space(E.body, space);
				}
			}
		} break;
	}
}

#ifdef DEBUG_ENABLED
// Only the border of the area, so the walls inside stay easy to click.
bool CollisionChunk2D::_edit_is_selected_on_click(const Point2 &p_point, double p_tolerance) const {
	const Vector2 distance = p_point.abs() - size * 0.5;
	return Math::abs(MAX(distance.x, distance.y)) <= p_tolerance;
}
#endif // DEBUG_ENABLED

Color CollisionChunk2D::get_group_color(int p_index) {
	if (p_index < 0) {
		return Color::hex(0x4ade80ff);
	}
	static constexpr uint32_t colors[] = { 0xc084fcff, 0xfacc15ff, 0xf472b6ff, 0x818cf8ff, 0xf87171ff, 0xe5e7ebff };
	return Color::hex(colors[p_index % std_size(colors)]);
}

void CollisionChunk2D::set_enabled(bool p_enabled) {
	if (enabled == p_enabled) {
		return;
	}
	enabled = p_enabled;
	bake();
}

bool CollisionChunk2D::is_enabled() const {
	return enabled;
}

void CollisionChunk2D::set_bake_polygons(bool p_enabled) {
	if (bake_polygons == p_enabled) {
		return;
	}
	bake_polygons = p_enabled;
	// In the game, it waits for `bake()`, as a new size.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
}

bool CollisionChunk2D::is_baking_polygons() const {
	return bake_polygons;
}

void CollisionChunk2D::set_collider_groups(const TypedArray<StringName> &p_groups) {
	if (collider_groups == p_groups) {
		return;
	}
	collider_groups = TypedArray<StringName>(p_groups.duplicate());
	// In the game, new groups wait for `bake()`.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
}

TypedArray<StringName> CollisionChunk2D::get_collider_groups() const {
	return TypedArray<StringName>(collider_groups.duplicate());
}

void CollisionChunk2D::set_size(const Vector2 &p_size) {
	ERR_FAIL_COND_MSG(!p_size.is_finite() || p_size.x < 0 || p_size.y < 0, "The size of a CollisionChunk2D can't be negative.");
	if (size == p_size) {
		return;
	}
	size = p_size;
	// In the game, a new size waits for `bake()`.
	if (Engine::get_singleton()->is_editor_hint()) {
		bake();
	}
}

Vector2 CollisionChunk2D::get_size() const {
	return size;
}

void CollisionChunk2D::bake() {
	if (is_inside_tree()) {
		dirty = true;
		_queue_build();
	}
}

void CollisionChunk2D::bake_all(SceneTree *p_tree) {
	for (Node *node : p_tree->get_nodes_in_group(COLLISION_CHUNKS_GROUP)) {
		CollisionChunk2D *chunk = Object::cast_to<CollisionChunk2D>(node);
		if (chunk) {
			chunk->bake();
		}
	}
}

TypedArray<StaticBody2D> CollisionChunk2D::get_merged_bodies() const {
	TypedArray<StaticBody2D> merged_bodies;
	if (!enabled) {
		return merged_bodies; // The next build gives the walls back.
	}
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body) {
			merged_bodies.push_back(body);
		}
	}
	return merged_bodies;
}

int CollisionChunk2D::get_shape_count() const {
	int count = 0;
	for (const ChunkBody &E : bodies) {
		count += E.shapes.size();
	}
	return count;
}

int CollisionChunk2D::get_single_shape_count() const {
	int count = 0;
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		count += E.value.shape_count;
	}
	return count;
}

int CollisionChunk2D::get_group_wall_count(const StringName &p_group) const {
	int count = 0;
	for (const KeyValue<ObjectID, MergedWall> &E : merged) {
		count += E.value.key.group == p_group ? 1 : 0;
	}
	return count;
}

int CollisionChunk2D::get_group_shape_count(const StringName &p_group) const {
	int count = 0;
	for (const ChunkBody &E : bodies) {
		count += E.key.group == p_group ? E.shapes.size() : 0;
	}
	return count;
}

CollisionChunk2D::SkipReason CollisionChunk2D::get_skip_reason(const StaticBody2D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_REASON_OUTSIDE);
	if (merged.has(p_body->get_instance_id())) {
		return SKIP_REASON_NONE;
	}
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->reason : SKIP_REASON_OUTSIDE;
}

CollisionChunk2D::SkipDetail CollisionChunk2D::get_skip_detail(const StaticBody2D *p_body) const {
	ERR_FAIL_NULL_V(p_body, SKIP_DETAIL_NONE);
	const Skip *skip = skipped.getptr(p_body->get_instance_id());
	return skip ? skip->detail : SKIP_DETAIL_NONE;
}

TypedArray<StaticBody2D> CollisionChunk2D::get_skipped_bodies() const {
	TypedArray<StaticBody2D> skipped_bodies;
	for (const KeyValue<ObjectID, Skip> &E : skipped) {
		StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(E.key);
		if (body) {
			skipped_bodies.push_back(body);
		}
	}
	return skipped_bodies;
}

PackedStringArray CollisionChunk2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();
	if (enabled && is_built && merged.is_empty()) {
		warnings.push_back(RTR("No wall is merged. Move the area over static bodies that are below the parent of this node."));
	}
	if (_has_ignored_group()) {
		warnings.push_back(RTR("Collider Groups has an empty, double or reserved name. It is ignored."));
	}
	return warnings;
}

void CollisionChunk2D::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint() || p_property.name != "collider_groups") {
		return;
	}
	// The inspector suggests the global groups of the project.
	Vector<String> names;
	for (const KeyValue<StringName, String> &E : ProjectSettings::get_singleton()->get_global_groups_list()) {
		const String name = E.key;
		if (!name.is_empty() && !name.begins_with("_") && !name.contains_char(',')) {
			names.push_back(name);
		}
	}
	if (!names.is_empty()) {
		names.sort();
		p_property.hint_string = vformat("%d/%d:%s", Variant::STRING_NAME, PROPERTY_HINT_ENUM_SUGGESTION, String(",").join(names));
	}
}

void CollisionChunk2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &CollisionChunk2D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &CollisionChunk2D::is_enabled);
	ClassDB::bind_method(D_METHOD("set_bake_polygons", "enabled"), &CollisionChunk2D::set_bake_polygons);
	ClassDB::bind_method(D_METHOD("is_baking_polygons"), &CollisionChunk2D::is_baking_polygons);
	ClassDB::bind_method(D_METHOD("set_collider_groups", "groups"), &CollisionChunk2D::set_collider_groups);
	ClassDB::bind_method(D_METHOD("get_collider_groups"), &CollisionChunk2D::get_collider_groups);
	ClassDB::bind_method(D_METHOD("set_size", "size"), &CollisionChunk2D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &CollisionChunk2D::get_size);

	ClassDB::bind_method(D_METHOD("bake"), &CollisionChunk2D::bake);
	ClassDB::bind_method(D_METHOD("get_merged_bodies"), &CollisionChunk2D::get_merged_bodies);
	ClassDB::bind_method(D_METHOD("get_shape_count"), &CollisionChunk2D::get_shape_count);
	ClassDB::bind_method(D_METHOD("get_skip_reason", "body"), &CollisionChunk2D::get_skip_reason);
	ClassDB::bind_method(D_METHOD("get_skipped_bodies"), &CollisionChunk2D::get_skipped_bodies);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:px"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "collider_groups", PROPERTY_HINT_ARRAY_TYPE, "StringName"), "set_collider_groups", "get_collider_groups");
	// The editor adds the numbers below the last property.
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bake_polygons"), "set_bake_polygons", "is_baking_polygons");

	ADD_SIGNAL(MethodInfo("baked"));

	BIND_ENUM_CONSTANT(SKIP_REASON_NONE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OUTSIDE);
	BIND_ENUM_CONSTANT(SKIP_REASON_OTHER_CHUNK);
	BIND_ENUM_CONSTANT(SKIP_REASON_TAGGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SHAPE);
	BIND_ENUM_CONSTANT(SKIP_REASON_ONE_WAY);
	BIND_ENUM_CONSTANT(SKIP_REASON_DISABLED);
	BIND_ENUM_CONSTANT(SKIP_REASON_SURFACE_VELOCITY);
	BIND_ENUM_CONSTANT(SKIP_REASON_CHANGED);
	BIND_ENUM_CONSTANT(SKIP_REASON_NO_GAIN);
	BIND_ENUM_CONSTANT(SKIP_REASON_GROUP);
}

CollisionChunk2D::CollisionChunk2D() {
	set_notify_transform(true);
}
