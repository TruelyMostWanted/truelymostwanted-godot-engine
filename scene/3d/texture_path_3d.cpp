/**************************************************************************/
/*  texture_path_3d.cpp                                                   */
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

#include "texture_path_3d.h"

#include "core/config/engine.h"
#include "core/math/triangle_mesh.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/path_3d.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

void TexturePath3D::init_shaders() {
	for (int i = 0; i < 4; i++) {
		const bool faces_camera = i / 2;
		const bool is_lit = i % 2;
		String code = "shader_type spatial;\nrender_mode blend_mix, depth_prepass_alpha, cull_disabled";
		if (!is_lit) {
			code += ", unshaded";
		}
		code += R"(;

uniform sampler2D texture_albedo : source_color, hint_default_white, filter_linear_mipmap, repeat_enable;
uniform float scroll = 0.0; // In tiles, since the mesh was built.

void vertex() {
	UV.x -= scroll;
	// The colors of the mesh are sRGB, as in StandardMaterial3D with "Is sRGB".
	if (!OUTPUT_IS_SRGB) {
		COLOR.rgb = mix(
				pow((COLOR.rgb + vec3(0.055)) * (1.0 / (1.0 + 0.055)), vec3(2.4)),
				COLOR.rgb * (1.0 / 12.92),
				lessThan(COLOR.rgb, vec3(0.04045)));
	}
)";
		if (faces_camera) {
			code += R"(
	// CUSTOM0: direction of the path, distance to the side.
	mat4 view_to_model = inverse(MODELVIEW_MATRIX);
	vec3 view_direction = VERTEX - view_to_model[3].xyz;
	if (PROJECTION_MATRIX[3][3] != 0.0) {
		view_direction = -view_to_model[2].xyz; // Orthogonal: the same for the whole band.
	}
	vec3 side = normalize(cross(view_direction, CUSTOM0.xyz));
	VERTEX += CUSTOM0.w * side;
	NORMAL = normalize(cross(side, CUSTOM0.xyz));
)";
		}
		code += R"(}

void fragment() {
	vec4 albedo = texture(texture_albedo, UV) * COLOR;
	ALBEDO = albedo.rgb;
	ALPHA = albedo.a;
}
)";
		Ref<Shader> &shader = shaders[faces_camera][is_lit];
		shader.instantiate();
		shader->set_code(code);
	}
}

void TexturePath3D::finish_shaders() {
	for (int i = 0; i < 4; i++) {
		shaders[i / 2][i % 2].unref();
	}
}

String TexturePath3D::_get_error_name() const {
	return is_inside_tree() ? String(get_path()) : String(get_name());
}

void TexturePath3D::_path_changed() {
	_queue_update();
	update_configuration_warnings();
}

void TexturePath3D::_queue_update() {
	if (dirty) {
		return;
	}
	dirty = true;
	if (is_inside_tree()) {
		callable_mp(this, &TexturePath3D::_update_mesh).call_deferred();
	}
}

void TexturePath3D::_update_mesh() {
	// A hidden band stays dirty and is built when it is shown.
	if (!dirty || !is_inside_tree() || !is_visible_in_tree()) {
		return;
	}
	dirty = false;

	AABB grown_aabb; // Empty: the mesh knows its size.
	mesh->clear_surfaces();
	const Array arrays = _build_arrays(built_length, built_closed);
	built_scroll = scroll_offset;
	built_tile = _get_tile_length(built_length, built_closed);
	if (default_material.is_valid()) {
		default_material->set_shader_parameter(SNAME("scroll"), 0.0);
	}
	if (!arrays.is_empty()) {
		const PackedFloat32Array direction_and_side = arrays[Mesh::ARRAY_CUSTOM0]; // Empty for a flat band.
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(), direction_and_side.is_empty() ? 0 : (Mesh::ARRAY_CUSTOM_RGBA_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT));
		mesh->surface_set_material(0, material.is_valid() ? material : _get_default_material());

		// The shader moves the corners away from the path, so the mesh does not know its size.
		float widest = 0.0;
		for (int i = 3; i < direction_and_side.size(); i += 4) {
			widest = MAX(widest, direction_and_side[i]);
		}
		if (widest > 0.0) {
			grown_aabb = mesh->get_aabb().grow(widest);
		}
	}
	if (grown_aabb != mesh->get_custom_aabb()) {
		mesh->set_custom_aabb(grown_aabb);
	}
	update_gizmos();
}

// Asks for the format, because Texture2D::has_alpha() is always false for an imported picture.
static bool _can_be_see_through(const Ref<Texture2D> &p_texture) {
	if (p_texture.is_null()) {
		return false;
	}
	switch (p_texture->get_format()) {
		case Image::FORMAT_L8:
		case Image::FORMAT_RGB8:
		case Image::FORMAT_DXT1:
		case Image::FORMAT_ETC:
		case Image::FORMAT_ETC2_RGB8:
			return false;
		default:
			return true; // Also a texture that does not know its format.
	}
}

// Only the texture has moved. The built-in material moves it with one number, everything else reads the UVs of the mesh.
void TexturePath3D::_scrolled() {
	if (dirty) {
		return; // The mesh that is built next has the new scroll.
	}
	if (material.is_valid() || get_material_override().is_valid() || get_material_overlay().is_valid() || mesh->get_surface_count() == 0 || _has_new_tiles()) {
		_queue_update();
		return;
	}
	default_material->set_shader_parameter(SNAME("scroll"), Math::fposmod((scroll_offset - built_scroll) / built_tile, 1.0));
	if (_can_be_see_through(texture)) {
		// The holes in the shadow move too, but a lamp draws its shadow again only when a mesh near it reports a change.
		// The same size once more is such a report. Past the ArrayMesh, which would tell everybody that it has changed.
		RS::get_singleton()->mesh_set_custom_aabb(mesh->get_rid(), mesh->get_custom_aabb());
	}
}

// The picture inside the texture can change its size.
bool TexturePath3D::_has_new_tiles() const {
	return _get_tile_length(built_length, built_closed) != built_tile;
}

void TexturePath3D::_texture_changed() {
	// Most changes are only new pixels, in every frame for a film.
	if (_has_new_tiles()) {
		_queue_update();
	}
}

void TexturePath3D::_update_processing() {
	set_process_internal(autoscroll != 0.0 && !Engine::get_singleton()->is_editor_hint());
}

Ref<Material> TexturePath3D::_get_default_material() {
	if (default_material.is_null()) {
		Ref<ShaderMaterial> built_in;
		built_in.instantiate();
		built_in->set_shader(shaders[mesh_alignment == LineBase3D::MESH_ALIGNMENT_BILLBOARD][shaded]);
		if (texture.is_valid()) {
			built_in->set_shader_parameter("texture_albedo", texture);
		}
		default_material = built_in;
	}
	return default_material;
}

// A curve with all its points at one place has no line: Godot bakes a segment whose ends meet as one piece, whatever its
// handles are. Asked before anything is baked, because baking such a curve can print an error.
static bool _has_line(const Ref<Curve3D> &p_curve) {
	if (p_curve.is_valid()) {
		for (int i = 1; i < p_curve->get_point_count(); i++) {
			if (p_curve->get_point_position(i).distance_squared_to(p_curve->get_point_position(0)) > CMP_EPSILON2) {
				return true;
			}
		}
	}
	return false;
}

// Fills one section per baked point of the curve. Returns true if the band is closed.
bool TexturePath3D::_build_sections(LocalVector<Section> &r_sections) const {
	const Ref<Curve3D> curve = path ? path->get_curve() : Ref<Curve3D>();
	if (!_has_line(curve)) {
		return false;
	}

	const PackedVector3Array points = curve->get_baked_points();
	const PackedVector3Array up_vectors = curve->get_baked_up_vectors(); // Empty without "Up Vector".
	const Vector<real_t> tilts = curve->get_baked_tilts();

	LocalVector<int> indices; // Without points that lie on each other: they have no direction.
	for (int i = 0; i < points.size(); i++) {
		if (indices.is_empty() || points[i].distance_squared_to(points[indices[indices.size() - 1]]) > CMP_EPSILON2) {
			indices.push_back(i);
		}
	}
	const int count = indices.size();
	if (count < 2) {
		return false;
	}
	const bool closed = count > 3 && points[indices[0]].is_equal_approx(points[indices[count - 1]]);

	r_sections.resize(count);
	for (int i = 0; i < count; i++) {
		Section &section = r_sections[i];
		section.position = points[indices[i]];
		if (i > 0) {
			section.distance = r_sections[i - 1].distance + section.position.distance_to(r_sections[i - 1].position);
		}
		if (closed && i == count - 1) {
			// The end is the start, so that there is no gap.
			section.tangent = r_sections[0].tangent;
			section.left = r_sections[0].left;
			section.normal = r_sections[0].normal;
			section.corner = r_sections[0].corner;
			break;
		}

		Vector3 before;
		Vector3 after;
		if (i > 0) {
			before = (section.position - points[indices[i - 1]]).normalized();
		} else if (closed) {
			before = (section.position - points[indices[count - 2]]).normalized();
		}
		if (i < count - 1) {
			after = (points[indices[i + 1]] - section.position).normalized();
		}
		section.tangent = before + after;
		if (section.tangent.length_squared() < CMP_EPSILON) {
			section.tangent = before; // The path turns back on itself.
		}
		section.tangent.normalize();

		const Vector3 up = up_vectors.is_empty() ? Vector3(0, 1, 0) : up_vectors[indices[i]];
		section.left = up.cross(section.tangent);
		if (section.left.length_squared() < CMP_EPSILON) {
			// The path runs along the up direction: keep the side of the point before.
			const Vector3 other = i > 0 ? r_sections[i - 1].left : Vector3(-1, 0, 0);
			section.left = other - section.tangent * other.dot(section.tangent);
			if (section.left.length_squared() < CMP_EPSILON) {
				section.left = section.tangent.get_any_perpendicular();
			}
		}
		section.left = section.left.normalized().rotated(section.tangent, tilts[indices[i]]);
		section.normal = section.tangent.cross(section.left);

		// Both neighbors keep their full width at a corner, up to twice the width.
		const Vector3 neighbor = before.is_zero_approx() ? after : before;
		real_t across = section.tangent.dot(neighbor); // Facing the camera: as if the bend is seen from above.
		if (mesh_alignment == LineBase3D::MESH_ALIGNMENT_LOCAL) {
			const real_t along = section.left.dot(neighbor);
			across = Math::sqrt(MAX(1.0 - along * along, 0.0));
		}
		section.corner = 1.0 / MAX(across, (real_t)0.5);
	}
	return closed;
}

double TexturePath3D::_get_tile_length(double p_total, bool p_closed) const {
	if (tiling_mode == LineBase3D::TILING_MODE_STRETCH) {
		return p_total;
	}
	double length = tile_length;
	if (length <= 0.0) {
		length = width;
		if (texture.is_valid() && texture->get_width() > 0 && texture->get_height() > 0) {
			length *= double(texture->get_width()) / texture->get_height();
		}
	}
	if (p_closed) {
		length = p_total / MAX(1.0, Math::round(p_total / length));
	}
	return length;
}

Array TexturePath3D::build_arrays() const {
	double length = 0.0;
	bool closed = false;
	return _build_arrays(length, closed);
}

Array TexturePath3D::_build_arrays(double &r_length, bool &r_closed) const {
	r_length = 0.0;
	r_closed = false;
	LocalVector<Section> sections;
	if (width <= 0.0) {
		return Array();
	}
	const bool closed = _build_sections(sections);
	if (sections.is_empty()) {
		return Array();
	}

	const bool faces_camera = mesh_alignment == LineBase3D::MESH_ALIGNMENT_BILLBOARD;
	const int count = sections.size();
	const double total = sections[count - 1].distance;
	const double tile = _get_tile_length(total, closed);
	r_length = total;
	r_closed = closed;
	// Only the part of a tile counts. So U stays small and exact, however far the texture has moved.
	const double shift = Math::fposmod(scroll_offset / tile, 1.0);

	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedFloat32Array tangents;
	PackedFloat32Array direction_and_side;
	PackedColorArray colors;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	vertices.resize(count * 2);
	normals.resize(count * 2);
	tangents.resize(count * 8);
	direction_and_side.resize(faces_camera ? count * 8 : 0);
	colors.resize(count * 2);
	uvs.resize(count * 2);
	indices.resize((count - 1) * 6);
	Vector3 *vertices_ptrw = vertices.ptrw();
	Vector3 *normals_ptrw = normals.ptrw();
	float *tangents_ptrw = tangents.ptrw();
	float *direction_and_side_ptrw = direction_and_side.ptrw();
	Color *colors_ptrw = colors.ptrw();
	Vector2 *uvs_ptrw = uvs.ptrw();
	int32_t *indices_ptrw = indices.ptrw();

	for (int i = 0; i < count; i++) {
		const Section &section = sections[i];
		const real_t ratio = section.distance / total;
		real_t half_width = width * 0.5 * section.corner;
		if (width_curve.is_valid()) {
			half_width *= MAX(width_curve->sample_baked(ratio), (real_t)0.0);
		}
		const Color vertex_color = color_gradient.is_valid() ? color * color_gradient->get_color_at_offset(ratio) : color;
		const real_t u = section.distance / tile - shift;

		// The left corner first, seen along the path from above.
		for (int side = 0; side < 2; side++) {
			const int vertex = i * 2 + side;
			if (faces_camera) {
				// Both corners lie on the path. The shader moves them to the side.
				vertices_ptrw[vertex] = section.position;
				direction_and_side_ptrw[vertex * 4 + 0] = section.tangent.x;
				direction_and_side_ptrw[vertex * 4 + 1] = section.tangent.y;
				direction_and_side_ptrw[vertex * 4 + 2] = section.tangent.z;
				direction_and_side_ptrw[vertex * 4 + 3] = side == 0 ? -half_width : half_width;
			} else {
				vertices_ptrw[vertex] = section.position + section.left * (side == 0 ? half_width : -half_width);
			}
			normals_ptrw[vertex] = section.normal;
			tangents_ptrw[vertex * 4 + 0] = section.tangent.x;
			tangents_ptrw[vertex * 4 + 1] = section.tangent.y;
			tangents_ptrw[vertex * 4 + 2] = section.tangent.z;
			tangents_ptrw[vertex * 4 + 3] = 1.0;
			colors_ptrw[vertex] = vertex_color;
			uvs_ptrw[vertex] = Vector2(u, side);
		}

		if (i < count - 1) {
			const int vertex = i * 2;
			const int quad[6] = { vertex, vertex + 2, vertex + 1, vertex + 1, vertex + 2, vertex + 3 };
			for (int j = 0; j < 6; j++) {
				indices_ptrw[i * 6 + j] = quad[j];
			}
		}
	}

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TANGENT] = tangents;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	if (faces_camera) {
		arrays[Mesh::ARRAY_CUSTOM0] = direction_and_side;
	}
	return arrays;
}

Ref<ArrayMesh> TexturePath3D::get_band_mesh() const {
	return mesh;
}

Ref<TriangleMesh> TexturePath3D::generate_triangle_mesh() const {
	const Array arrays = build_arrays();
	if (arrays.is_empty()) {
		return Ref<TriangleMesh>();
	}
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];

	Vector<Vector3> faces;
	if (mesh_alignment == LineBase3D::MESH_ALIGNMENT_LOCAL) {
		faces.resize(indices.size());
		Vector3 *faces_ptrw = faces.ptrw();
		for (int i = 0; i < indices.size(); i++) {
			faces_ptrw[i] = vertices[indices[i]];
		}
	} else {
		constexpr int TUBE_SIDES = 6;
		const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		const PackedFloat32Array direction_and_side = arrays[Mesh::ARRAY_CUSTOM0];
		const auto get_tube_point = [&](int p_section, int p_side) {
			const int vertex = p_section * 2 + 1;
			const float *custom = direction_and_side.ptr() + vertex * 4;
			return vertices[vertex] + normals[vertex].rotated(Vector3(custom[0], custom[1], custom[2]), Math::TAU * p_side / TUBE_SIDES) * custom[3];
		};
		const int segment_count = vertices.size() / 2 - 1;
		faces.resize(segment_count * TUBE_SIDES * 6);
		Vector3 *faces_ptrw = faces.ptrw();
		for (int i = 0; i < segment_count; i++) {
			for (int side = 0; side < TUBE_SIDES; side++) {
				const Vector3 a = get_tube_point(i, side);
				const Vector3 b = get_tube_point(i + 1, side);
				const Vector3 c = get_tube_point(i, side + 1);
				const Vector3 d = get_tube_point(i + 1, side + 1);
				for (const Vector3 &corner : { a, b, c, c, b, d }) {
					*faces_ptrw++ = corner;
				}
			}
		}
	}

	Ref<TriangleMesh> triangle_mesh;
	triangle_mesh.instantiate();
	triangle_mesh->create(faces);
	return triangle_mesh;
}

void TexturePath3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			path = Object::cast_to<Path3D>(get_parent());
			if (path) {
				path->connect(SNAME("curve_changed"), callable_mp(this, &TexturePath3D::_path_changed));
			}
			_update_processing();
			dirty = false;
			_queue_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			if (path) {
				path->disconnect(SNAME("curve_changed"), callable_mp(this, &TexturePath3D::_path_changed));
			}
			path = nullptr;
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (dirty && is_inside_tree() && is_visible_in_tree()) {
				callable_mp(this, &TexturePath3D::_update_mesh).call_deferred();
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			scroll_offset += autoscroll * get_process_delta_time();
			_scrolled();
		} break;
	}
}

void TexturePath3D::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	// Hidden while they do nothing. Their values stay saved.
	if ((p_property.name == "tile_length" && tiling_mode != LineBase3D::TILING_MODE_TILE) ||
			((p_property.name == "texture" || p_property.name == "shaded") && material.is_valid())) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void TexturePath3D::set_width(float p_width) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_width), vformat("The width must be a finite number. \"%s\" keeps the old one.", _get_error_name()));
	width = MAX(p_width, 0.0f);
	_queue_update();
}

float TexturePath3D::get_width() const {
	return width;
}

void TexturePath3D::set_width_curve(const Ref<Curve> &p_curve) {
	if (width_curve == p_curve) {
		return;
	}
	if (width_curve.is_valid()) {
		width_curve->disconnect_changed(callable_mp(this, &TexturePath3D::_queue_update));
	}
	width_curve = p_curve;
	if (width_curve.is_valid()) {
		width_curve->connect_changed(callable_mp(this, &TexturePath3D::_queue_update));
	}
	_queue_update();
}

Ref<Curve> TexturePath3D::get_width_curve() const {
	return width_curve;
}

void TexturePath3D::set_texture(const Ref<Texture2D> &p_texture) {
	if (texture == p_texture) {
		return;
	}
	if (texture.is_valid()) {
		texture->disconnect_changed(callable_mp(this, &TexturePath3D::_texture_changed));
	}
	texture = p_texture;
	if (texture.is_valid()) {
		texture->connect_changed(callable_mp(this, &TexturePath3D::_texture_changed));
	}
	default_material.unref();
	_queue_update();
	update_configuration_warnings();
}

Ref<Texture2D> TexturePath3D::get_texture() const {
	return texture;
}

void TexturePath3D::set_tiling_mode(LineBase3D::TilingMode p_mode) {
	ERR_FAIL_INDEX(int(p_mode), int(LineBase3D::TILING_MAX));
	if (tiling_mode == p_mode) {
		return;
	}
	tiling_mode = p_mode;
	_queue_update();
	notify_property_list_changed();
}

LineBase3D::TilingMode TexturePath3D::get_tiling_mode() const {
	return tiling_mode;
}

void TexturePath3D::set_tile_length(float p_length) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_length), vformat("The tile length must be a finite number. \"%s\" keeps the old one.", _get_error_name()));
	tile_length = MAX(p_length, 0.0f);
	_queue_update();
}

float TexturePath3D::get_tile_length() const {
	return tile_length;
}

void TexturePath3D::set_scroll_offset(double p_offset) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_offset), vformat("The scroll offset must be a finite number. \"%s\" keeps the old one.", _get_error_name()));
	if (scroll_offset == p_offset) {
		return;
	}
	scroll_offset = p_offset;
	_scrolled();
}

double TexturePath3D::get_scroll_offset() const {
	return scroll_offset;
}

void TexturePath3D::set_autoscroll(double p_speed) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_speed), vformat("The autoscroll must be a finite number. \"%s\" keeps the old one.", _get_error_name()));
	autoscroll = p_speed;
	_update_processing();
}

double TexturePath3D::get_autoscroll() const {
	return autoscroll;
}

void TexturePath3D::set_color(const Color &p_color) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_color.r) || !Math::is_finite(p_color.g) || !Math::is_finite(p_color.b) || !Math::is_finite(p_color.a), vformat("The color must have finite numbers. \"%s\" keeps the old one.", _get_error_name()));
	color = p_color;
	_queue_update();
}

Color TexturePath3D::get_color() const {
	return color;
}

void TexturePath3D::set_color_gradient(const Ref<Gradient> &p_gradient) {
	if (color_gradient == p_gradient) {
		return;
	}
	if (color_gradient.is_valid()) {
		color_gradient->disconnect_changed(callable_mp(this, &TexturePath3D::_queue_update));
	}
	color_gradient = p_gradient;
	if (color_gradient.is_valid()) {
		color_gradient->connect_changed(callable_mp(this, &TexturePath3D::_queue_update));
	}
	_queue_update();
}

Ref<Gradient> TexturePath3D::get_color_gradient() const {
	return color_gradient;
}

void TexturePath3D::set_mesh_alignment(LineBase3D::MeshAlignment p_alignment) {
	ERR_FAIL_INDEX(int(p_alignment), int(LineBase3D::MESH_ALIGNMENT_MAX));
	if (mesh_alignment == p_alignment) {
		return;
	}
	mesh_alignment = p_alignment;
	default_material.unref();
	_queue_update();
	update_configuration_warnings();
}

LineBase3D::MeshAlignment TexturePath3D::get_mesh_alignment() const {
	return mesh_alignment;
}

void TexturePath3D::set_shaded(bool p_shaded) {
	if (shaded == p_shaded) {
		return;
	}
	shaded = p_shaded;
	default_material.unref();
	_queue_update();
}

bool TexturePath3D::is_shaded() const {
	return shaded;
}

void TexturePath3D::set_material(const Ref<Material> &p_material) {
	if (material == p_material) {
		return;
	}
	material = p_material;
	_queue_update();
	notify_property_list_changed();
	update_configuration_warnings();
}

Ref<Material> TexturePath3D::get_material() const {
	return material;
}

void TexturePath3D::set_material_override(const Ref<Material> &p_material) {
	const bool changed = get_material_override() != p_material;
	GeometryInstance3D::set_material_override(p_material);
	if (changed) {
		_queue_update(); // It reads the UVs of the mesh, so they must hold the whole scroll.
	}
}

void TexturePath3D::set_material_overlay(const Ref<Material> &p_material) {
	const bool changed = get_material_overlay() != p_material;
	GeometryInstance3D::set_material_overlay(p_material);
	if (changed) {
		_queue_update();
	}
}

AABB TexturePath3D::get_aabb() const {
	const AABB custom = mesh->get_custom_aabb();
	return custom.has_surface() ? custom : mesh->get_aabb();
}

PackedStringArray TexturePath3D::get_configuration_warnings() const {
	PackedStringArray warnings = GeometryInstance3D::get_configuration_warnings();

	const Path3D *parent = Object::cast_to<Path3D>(get_parent());
	const Ref<Curve3D> curve = parent ? parent->get_curve() : Ref<Curve3D>();
	if (!parent) {
		warnings.push_back(RTR("TexturePath3D only works when set as a child of a Path3D node."));
	} else if (!_has_line(curve)) {
		warnings.push_back(RTR("The path has no line yet. Select the Path3D and draw at least two points."));
	} else if (!curve->is_up_vector_enabled() && mesh_alignment == LineBase3D::MESH_ALIGNMENT_LOCAL) {
		warnings.push_back(RTR("\"Up Vector\" is off in the curve of the path. The band uses the Y axis of the path instead."));
	}

	if (Object::cast_to<AtlasTexture>(texture.ptr())) {
		warnings.push_back(RTR("This texture is a part of an atlas, and the band would show the whole atlas. Use a texture of its own."));
	}

	if (mesh_alignment == LineBase3D::MESH_ALIGNMENT_BILLBOARD && material.is_valid() && !Object::cast_to<ShaderMaterial>(material.ptr())) {
		warnings.push_back(RTR("This material cannot face the camera. Use a ShaderMaterial with the code from the help, or set \"Mesh Alignment\" to Local."));
	}

	return warnings;
}

void TexturePath3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_width", "width"), &TexturePath3D::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &TexturePath3D::get_width);

	ClassDB::bind_method(D_METHOD("set_width_curve", "curve"), &TexturePath3D::set_width_curve);
	ClassDB::bind_method(D_METHOD("get_width_curve"), &TexturePath3D::get_width_curve);

	ClassDB::bind_method(D_METHOD("set_texture", "texture"), &TexturePath3D::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &TexturePath3D::get_texture);

	ClassDB::bind_method(D_METHOD("set_tiling_mode", "mode"), &TexturePath3D::set_tiling_mode);
	ClassDB::bind_method(D_METHOD("get_tiling_mode"), &TexturePath3D::get_tiling_mode);

	ClassDB::bind_method(D_METHOD("set_tile_length", "length"), &TexturePath3D::set_tile_length);
	ClassDB::bind_method(D_METHOD("get_tile_length"), &TexturePath3D::get_tile_length);

	ClassDB::bind_method(D_METHOD("set_scroll_offset", "value"), &TexturePath3D::set_scroll_offset);
	ClassDB::bind_method(D_METHOD("get_scroll_offset"), &TexturePath3D::get_scroll_offset);

	ClassDB::bind_method(D_METHOD("set_autoscroll", "value"), &TexturePath3D::set_autoscroll);
	ClassDB::bind_method(D_METHOD("get_autoscroll"), &TexturePath3D::get_autoscroll);

	ClassDB::bind_method(D_METHOD("set_color", "color"), &TexturePath3D::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &TexturePath3D::get_color);

	ClassDB::bind_method(D_METHOD("set_color_gradient", "gradient"), &TexturePath3D::set_color_gradient);
	ClassDB::bind_method(D_METHOD("get_color_gradient"), &TexturePath3D::get_color_gradient);

	ClassDB::bind_method(D_METHOD("set_mesh_alignment", "alignment"), &TexturePath3D::set_mesh_alignment);
	ClassDB::bind_method(D_METHOD("get_mesh_alignment"), &TexturePath3D::get_mesh_alignment);

	ClassDB::bind_method(D_METHOD("set_shaded", "shaded"), &TexturePath3D::set_shaded);
	ClassDB::bind_method(D_METHOD("is_shaded"), &TexturePath3D::is_shaded);

	ClassDB::bind_method(D_METHOD("set_material", "material"), &TexturePath3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &TexturePath3D::get_material);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater,suffix:m"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "width_curve", PROPERTY_HINT_RESOURCE_TYPE, Curve::get_class_static()), "set_width_curve", "get_width_curve");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tiling_mode", PROPERTY_HINT_ENUM, "Stretch,Tile"), "set_tiling_mode", "get_tiling_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_length", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater,suffix:m"), "set_tile_length", "get_tile_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scroll_offset", PROPERTY_HINT_NONE, "suffix:m"), "set_scroll_offset", "get_scroll_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "autoscroll", PROPERTY_HINT_NONE, "suffix:m/s"), "set_autoscroll", "get_autoscroll");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "color_gradient", PROPERTY_HINT_RESOURCE_TYPE, Gradient::get_class_static()), "set_color_gradient", "get_color_gradient");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mesh_alignment", PROPERTY_HINT_ENUM, "Local,Billboard"), "set_mesh_alignment", "get_mesh_alignment");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shaded"), "set_shaded", "is_shaded");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, vformat("%s,%s", BaseMaterial3D::get_class_static(), ShaderMaterial::get_class_static())), "set_material", "get_material");
}

TexturePath3D::TexturePath3D() {
	mesh.instantiate();
	set_base(mesh->get_rid());
}
