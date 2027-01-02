/**************************************************************************/
/*  texture_path_3d.h                                                     */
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

#pragma once

#include "scene/3d/line_base_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/resources/curve.h"
#include "scene/resources/gradient.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class Path3D;
class TriangleMesh;

// A texture band along the Path3D above it, with a mesh of its own from the baked points of the curve.
class TexturePath3D : public GeometryInstance3D {
	GDCLASS(TexturePath3D, GeometryInstance3D);

	// The band at one point of the path.
	struct Section {
		Vector3 position;
		Vector3 tangent;
		Vector3 left;
		Vector3 normal;
		double distance = 0.0;
		real_t corner = 1.0; // The outside of a corner is longer by this factor.
	};

	static inline Ref<Shader> shaders[2][2]; // Index: faces the camera, shaded.

	double scroll_offset = 0.0;
	double autoscroll = 0.0;
	Ref<Texture2D> texture;
	Ref<Material> material;
	Ref<Curve> width_curve;
	Ref<Gradient> color_gradient;
	Path3D *path = nullptr;
	Ref<ArrayMesh> mesh;
	Ref<ShaderMaterial> default_material;
	// The mesh as it was built last. Its UVs hold the scroll up to then, the built-in material holds what came after.
	double built_scroll = 0.0;
	double built_length = 0.0;
	double built_tile = 0.0;
	Color color = Color(1, 1, 1);
	float width = 1.0;
	float tile_length = 0.0;
	LineBase3D::TilingMode tiling_mode = LineBase3D::TILING_MODE_STRETCH;
	LineBase3D::MeshAlignment mesh_alignment = LineBase3D::MESH_ALIGNMENT_LOCAL;
	bool shaded = true;
	bool dirty = false;
	bool built_closed = false;

	String _get_error_name() const;
	void _path_changed();
	void _queue_update();
	void _update_mesh();
	void _scrolled();
	bool _has_new_tiles() const;
	void _texture_changed();
	void _update_processing();
	Ref<Material> _get_default_material();

	bool _build_sections(LocalVector<Section> &r_sections) const;
	double _get_tile_length(double p_total, bool p_closed) const;
	Array _build_arrays(double &r_length, bool &r_closed) const;

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	static void init_shaders();
	static void finish_shaders();

	// The mesh arrays of the band, empty if there is nothing to draw.
	Array build_arrays() const;
	Ref<ArrayMesh> get_band_mesh() const;
	// The faces that a click hits. A band that faces the camera is as wide as a tube around the path, from every side.
	virtual Ref<TriangleMesh> generate_triangle_mesh() const override;

	void set_width(float p_width);
	float get_width() const;

	void set_width_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_width_curve() const;

	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const;

	void set_tiling_mode(LineBase3D::TilingMode p_mode);
	LineBase3D::TilingMode get_tiling_mode() const;

	void set_tile_length(float p_length);
	float get_tile_length() const;

	void set_scroll_offset(double p_offset);
	double get_scroll_offset() const;

	void set_autoscroll(double p_speed);
	double get_autoscroll() const;

	void set_color(const Color &p_color);
	Color get_color() const;

	void set_color_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_color_gradient() const;

	void set_mesh_alignment(LineBase3D::MeshAlignment p_alignment);
	LineBase3D::MeshAlignment get_mesh_alignment() const;

	void set_shaded(bool p_shaded);
	bool is_shaded() const;

	void set_material(const Ref<Material> &p_material);
	Ref<Material> get_material() const;

	virtual void set_material_override(const Ref<Material> &p_material) override;
	virtual void set_material_overlay(const Ref<Material> &p_material) override;

	virtual AABB get_aabb() const override;
	PackedStringArray get_configuration_warnings() const override;

	TexturePath3D();
};
