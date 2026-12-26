/**************************************************************************/
/*  collision_chunk_3d_gizmo_plugin.cpp                                   */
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

#include "collision_chunk_3d_gizmo_plugin.h"

#include "editor/scene/3d/gizmos/gizmo_3d_helper.h"
#include "scene/3d/physics/collision_chunk_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

static const Color AREA_COLOR = Color::hex(0x70bafaff);
static const Color DISABLED_AREA_COLOR = Color::hex(0x8f8f8fff);
static const Color SINGLE_WALL_COLOR = Color::hex(0xff9f43ff);

// The longest edge of the area has so many dashes.
static const int AREA_DASHES = 32;
// The boxes are drawn a little larger, in meters. Otherwise they flicker with the meshes of the walls.
static const real_t BOX_GROW = 0.005;

static const int BOX_TRIANGLES[6][6] = {
	{ 0, 1, 3, 0, 3, 2 }, // -X
	{ 4, 6, 7, 4, 7, 5 }, // +X
	{ 0, 4, 5, 0, 5, 1 }, // -Y
	{ 2, 3, 7, 2, 7, 6 }, // +Y
	{ 0, 2, 6, 0, 6, 4 }, // -Z
	{ 1, 5, 7, 1, 7, 3 }, // +Z
};

static void _add_surface(const Ref<ArrayMesh> &p_mesh, Mesh::PrimitiveType p_type, const Vector<Vector3> &p_points, const Color &p_color) {
	if (p_points.is_empty()) {
		return;
	}
	Vector<Color> colors;
	colors.resize(p_points.size());
	colors.fill(p_color);
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = p_points;
	arrays[Mesh::ARRAY_COLOR] = colors;
	p_mesh->add_surface_from_arrays(p_type, arrays);
}

CollisionChunk3DGizmoPlugin::CollisionChunk3DGizmoPlugin() {
	helper.instantiate();

	// The colors tell the groups apart, so they are the same in an instantiated scene.
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(StandardMaterial3D::SHADING_MODE_UNSHADED);
	material->set_transparency(StandardMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(StandardMaterial3D::CULL_DISABLED);
	material->set_flag(StandardMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(StandardMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	material->set_flag(StandardMaterial3D::FLAG_DISABLE_FOG, true);
	// Above the lines of the shapes themselves.
	material->set_render_priority(StandardMaterial3D::RENDER_PRIORITY_MIN + 2);
	add_material("chunk", material);
	create_handle_material("handles");
}

bool CollisionChunk3DGizmoPlugin::has_gizmo(Node3D *p_spatial) {
	return Object::cast_to<CollisionChunk3D>(p_spatial) != nullptr;
}

String CollisionChunk3DGizmoPlugin::get_gizmo_name() const {
	return "CollisionChunk3D";
}

int CollisionChunk3DGizmoPlugin::get_priority() const {
	return -1;
}

String CollisionChunk3DGizmoPlugin::get_handle_name(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	return helper->box_get_handle_name(p_id);
}

Variant CollisionChunk3DGizmoPlugin::get_handle_value(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	return Object::cast_to<CollisionChunk3D>(p_gizmo->get_node_3d())->get_size();
}

void CollisionChunk3DGizmoPlugin::begin_handle_action(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) {
	helper->initialize_handle_action(get_handle_value(p_gizmo, p_id, p_secondary), p_gizmo->get_node_3d()->get_global_transform());
}

void CollisionChunk3DGizmoPlugin::set_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, Camera3D *p_camera, const Point2 &p_point) {
	CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(p_gizmo->get_node_3d());

	Vector3 segment[2];
	helper->get_segment(p_camera, p_point, segment);

	Vector3 size = chunk->get_size();
	Vector3 position;
	helper->box_set_handle(segment, p_id, size, position);
	chunk->set_size(size);
	chunk->set_global_position(position);
	CollisionChunk3D::bake_all(chunk->get_tree()); // Another chunk may get a wall now.
}

void CollisionChunk3DGizmoPlugin::commit_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, const Variant &p_restore, bool p_cancel) {
	Node3D *chunk = p_gizmo->get_node_3d();
	helper->box_commit_handle(TTR("Resize Collision Chunk"), p_cancel, chunk);
	CollisionChunk3D::bake_all(chunk->get_tree());
}

void CollisionChunk3DGizmoPlugin::_add_lines(EditorNode3DGizmo *p_gizmo, const Vector<Vector3> &p_points, const Color &p_color) {
	if (p_points.is_empty()) {
		return;
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	_add_surface(mesh, Mesh::PRIMITIVE_LINES, p_points, p_color);
	p_gizmo->add_mesh(mesh, get_material("chunk"));
}

void CollisionChunk3DGizmoPlugin::_add_group(EditorNode3DGizmo *p_gizmo, const CollisionChunk3D *p_chunk, const StringName &p_group, const Color &p_color) {
	const Transform3D to_chunk = p_chunk->get_global_transform().affine_inverse();
	Vector<Vector3> lines;
	Vector<Vector3> triangles;
	for (const BoxJoiner3D::Box &box : p_chunk->get_group_boxes(p_group)) {
		const Transform3D transform = to_chunk * box.transform;
		const AABB bounds = AABB(box.size * real_t(-0.5), box.size).grow(BOX_GROW);
		Vector3 corners[8]; // Bit 2 is X, bit 1 is Y, bit 0 is Z.
		for (int i = 0; i < 8; i++) {
			corners[i] = transform.xform(bounds.position + bounds.size * Vector3((i >> 2) & 1, (i >> 1) & 1, i & 1));
		}
		for (int i = 0; i < 8; i++) {
			for (int bit = 1; bit < 8; bit <<= 1) {
				if (!(i & bit)) {
					lines.push_back(corners[i]);
					lines.push_back(corners[i | bit]);
				}
			}
		}
		for (const int (&side)[6] : BOX_TRIANGLES) {
			for (const int corner : side) {
				triangles.push_back(corners[corner]);
			}
		}
	}
	if (lines.is_empty()) {
		return;
	}
	const bool is_selected = p_gizmo->is_selected();
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	_add_surface(mesh, Mesh::PRIMITIVE_TRIANGLES, triangles, Color(p_color, is_selected ? 0.3 : 0.1));
	_add_surface(mesh, Mesh::PRIMITIVE_LINES, lines, Color(p_color, is_selected ? 1.0 : 0.6));
	p_gizmo->add_mesh(mesh, get_material("chunk"));
}

void CollisionChunk3DGizmoPlugin::_add_single_walls(EditorNode3DGizmo *p_gizmo, const CollisionChunk3D *p_chunk) {
	const Transform3D to_chunk = p_chunk->get_global_transform().affine_inverse();
	Vector<Vector3> lines;
	for (const Variant &single : p_chunk->get_skipped_bodies()) {
		StaticBody3D *body = Object::cast_to<StaticBody3D>(single);
		// An undone wall may wait for the next build.
		if (!body || !body->is_inside_tree() || !body->is_visible_in_tree()) {
			continue;
		}
		const Transform3D body_transform = to_chunk * body->get_global_transform();
		List<uint32_t> owners;
		body->get_shape_owners(&owners);
		for (const uint32_t owner : owners) {
			const Transform3D shape_transform = body_transform * body->shape_owner_get_transform(owner);
			for (int i = 0; i < body->shape_owner_get_shape_count(owner); i++) {
				for (const Vector3 &point : body->shape_owner_get_shape(owner, i)->get_debug_mesh_lines()) {
					lines.push_back(shape_transform.xform(point));
				}
			}
		}
	}
	_add_lines(p_gizmo, lines, SINGLE_WALL_COLOR);
}

void CollisionChunk3DGizmoPlugin::_add_area(EditorNode3DGizmo *p_gizmo, const CollisionChunk3D *p_chunk) {
	const AABB area(p_chunk->get_size() * real_t(-0.5), p_chunk->get_size());
	const real_t longest = area.get_longest_axis_size();
	Vector<Vector3> lines;
	for (int i = 0; i < 12 && longest > 0; i++) {
		Vector3 from;
		Vector3 to;
		area.get_edge(i, from, to);
		const int dash_count = MAX(1, int(Math::round(from.distance_to(to) / longest * AREA_DASHES)));
		// Every edge starts and ends with a dash, so the corners are closed.
		const real_t step = real_t(1.0) / (dash_count * 2 - 1);
		for (int j = 0; j < dash_count; j++) {
			lines.push_back(from.lerp(to, j * 2 * step));
			lines.push_back(from.lerp(to, (j * 2 + 1) * step));
		}
	}
	_add_lines(p_gizmo, lines, p_chunk->is_enabled() ? AREA_COLOR : DISABLED_AREA_COLOR);
	p_gizmo->add_handles(helper->box_get_handles(p_chunk->get_size()), get_material("handles"));
}

void CollisionChunk3DGizmoPlugin::redraw(EditorNode3DGizmo *p_gizmo) {
	p_gizmo->clear();

	const CollisionChunk3D *chunk = Object::cast_to<CollisionChunk3D>(p_gizmo->get_node_3d());
	// Scaled to 0, the chunk has no space to draw in.
	if (!chunk->is_inside_tree() || Math::is_zero_approx(chunk->get_global_transform().basis.determinant())) {
		return;
	}

	_add_group(p_gizmo, chunk, StringName(), CollisionChunk3D::get_group_color(-1));
	const TypedArray<StringName> groups = chunk->get_collider_groups();
	for (int i = 0; i < groups.size(); i++) {
		const StringName group = groups[i];
		if (!group.is_empty() && groups.find(group) == i) {
			_add_group(p_gizmo, chunk, group, CollisionChunk3D::get_group_color(i));
		}
	}

	if (p_gizmo->is_selected()) {
		_add_single_walls(p_gizmo, chunk);
		_add_area(p_gizmo, chunk);
	}
}
