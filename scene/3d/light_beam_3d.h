/**************************************************************************/
/*  light_beam_3d.h                                                       */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/resources/curve.h"
#include "scene/resources/gradient.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

class SpotLight3D;

// The visible beam of the SpotLight3D it is a child of. It only draws: the lamp lights the floor and the wall.
class LightBeam3D : public GeometryInstance3D {
	GDCLASS(LightBeam3D, GeometryInstance3D);

public:
	enum PatternQuality {
		PATTERN_QUALITY_LOW,
		PATTERN_QUALITY_MEDIUM,
		PATTERN_QUALITY_HIGH,
		PATTERN_QUALITY_MAX,
	};

private:
	enum Uniform {
		// Every shader gets these, an own one too.
		UNIFORM_LIGHT_COLOR,
		UNIFORM_SPOT_ANGLE,
		UNIFORM_SPOT_RANGE,
		UNIFORM_LIGHT_PROJECTOR,
		UNIFORM_DENSITY,
		UNIFORM_LENGTH,
		UNIFORM_START_RADIUS,
		UNIFORM_PATTERN_STRENGTH,
		UNIFORM_LENGTH_FALLOFF,
		UNIFORM_LENGTH_FALLOFF_CURVE,
		UNIFORM_LENGTH_COLOR_GRADIENT,
		UNIFORM_RADIAL_FALLOFF,
		UNIFORM_RADIAL_FALLOFF_CURVE,
		UNIFORM_RADIAL_COLOR_GRADIENT,
		UNIFORM_DUST_AMOUNT,
		UNIFORM_DUST_SCALE,
		UNIFORM_DUST_VELOCITY,
		UNIFORM_CAMERA_FADE_DISTANCE,
		UNIFORM_WALL_FADE_DISTANCE,
		UNIFORM_QUALITY,
		UNIFORM_PUBLIC_MAX,
		// Only for the shader of the node.
		UNIFORM_BEAM_LENGTH = UNIFORM_PUBLIC_MAX,
		UNIFORM_BEAM_SLOPE,
		UNIFORM_USE_PATTERN,
		UNIFORM_LIGHT_FADE,
		UNIFORM_DUST_NOISE,
		UNIFORM_LENGTH_SHAPE,
		UNIFORM_RADIAL_SHAPE,
		UNIFORM_RADIUS_OFFSET,
		UNIFORM_MAX,
	};

	// The closed shape around the beam, turned around -Z. All in meters.
	struct Shape {
		float length = 0.0;
		float start_radius = 0.0;
		float end_radius = 0.0;
		float shoulder = 0.0; // The cone ends here. The rest up to the length is a cylinder.
		float slope = 0.0; // How much the radius grows per meter.

		bool operator==(const Shape &p_other) const {
			return length == p_other.length && start_radius == p_other.start_radius && end_radius == p_other.end_radius && shoulder == p_other.shoulder && slope == p_other.slope;
		}
	};

	enum Direction {
		DIRECTION_LENGTH, // From the lamp to the end.
		DIRECTION_RADIAL, // From the middle to the side.
		DIRECTION_MAX,
	};

	// The shape of the light in one direction.
	struct Falloff {
		float value = 0.0;
		Ref<Curve> curve; // With points, it takes the place of the value.
		Ref<Gradient> gradient;
		bool is_value_replaced = false; // As the Inspector knows it.

		// For the shader of the node: strength and color in one.
		Ref<ImageTexture> shape;
		// For an own shader: each on its own.
		Ref<ImageTexture> curve_texture;
		Ref<ImageTexture> gradient_texture;

		// Without points, both count as empty.
		bool has_curve() const { return curve.is_valid() && curve->get_point_count() > 0; }
		bool has_gradient() const { return gradient.is_valid() && gradient->get_point_count() > 0; }
	};

	// What one own material looked like in the last frame. All beams with this material share it.
	struct OwnLook;

	static const char *const uniform_names[UNIFORM_MAX];
	static inline Ref<Shader> shaders[4]; // Index: 1 with dust, plus 2 with a curve or a gradient. Only dust uses TIME, so clear air needs no new frame.
	static inline Ref<ImageTexture3D> dust_noise;
	static inline HashMap<ShaderMaterial *, OwnLook *> own_looks;

	float density = 0.3;
	float length = 0.0;
	float start_radius = 0.05;
	float pattern_strength = 1.0;
	Falloff falloffs[DIRECTION_MAX];
	float dust_amount = 0.0;
	float dust_scale = 1.0;
	Vector3 dust_velocity = Vector3(0, 0.05, 0);
	float camera_fade_distance = 0.5;
	float wall_fade_distance = 0.5;
	PatternQuality quality = PATTERN_QUALITY_MEDIUM;
	Ref<ShaderMaterial> material;

	SpotLight3D *light = nullptr; // Only in the tree.
	OwnLook *own_look = nullptr; // Only in the tree.
	RID mesh;
	RID drawn_material;
	RID drawn_shader;
	Shape drawn_shape;
	Variant drawn_uniforms[UNIFORM_MAX];
	bool mesh_is_centered = false;
	bool has_light_range = false;
	bool are_falloffs_drawn = false;
	bool dirty = false;

	static Ref<ImageTexture3D> _get_dust_noise();
	static void _own_shader_changed();
	static void _check_own_looks();
	static void _check_own_look(ShaderMaterial *p_material, OwnLook &r_look);

	void _enter_own_look();
	void _leave_own_look();

	Shape _get_shape() const;
	Array _build_arrays(const Shape &p_shape) const;
	Variant _get_uniform(Uniform p_uniform, const Shape &p_shape) const;

	float _get_falloff_value(Direction p_direction) const;
	float _get_falloff_strength(Direction p_direction, float p_place) const;
	bool _has_shape() const;
	void _falloff_changed();
	template <typename T>
	void _set_falloff_field(Ref<T> &r_field, const Ref<T> &p_field);
	void _update_falloffs(bool p_is_own);

	void _queue_update();
	void _update();
	void _update_material(const Shape &p_shape);
	void _update_mesh(const Shape &p_shape);
	void _update_light_range();

protected:
	void _notification(int p_what);
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

	virtual void fti_update_servers_xform() override;

public:
	static void init_shaders();
	static void finish_shaders();

	// Called by the light above it.
	void light_changed();
	void light_moved();

	bool is_drawn() const;
	Array build_arrays() const;
	// What a shader gets: the numbers inside their limits. Null if there is no such uniform.
	Variant get_uniform(const StringName &p_name) const;

	void set_density(float p_density);
	float get_density() const;

	void set_length(float p_length);
	float get_length() const;

	void set_start_radius(float p_radius);
	float get_start_radius() const;

	void set_pattern_strength(float p_strength);
	float get_pattern_strength() const;

	void set_length_falloff(float p_falloff);
	float get_length_falloff() const;

	void set_length_falloff_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_length_falloff_curve() const;

	void set_length_color_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_length_color_gradient() const;

	void set_radial_falloff(float p_falloff);
	float get_radial_falloff() const;

	void set_radial_falloff_curve(const Ref<Curve> &p_curve);
	Ref<Curve> get_radial_falloff_curve() const;

	void set_radial_color_gradient(const Ref<Gradient> &p_gradient);
	Ref<Gradient> get_radial_color_gradient() const;

	void set_dust_amount(float p_amount);
	float get_dust_amount() const;

	void set_dust_scale(float p_scale);
	float get_dust_scale() const;

	void set_dust_velocity(const Vector3 &p_velocity);
	Vector3 get_dust_velocity() const;

	void set_camera_fade_distance(float p_distance);
	float get_camera_fade_distance() const;

	void set_wall_fade_distance(float p_distance);
	float get_wall_fade_distance() const;

	void set_quality(PatternQuality p_quality);
	PatternQuality get_quality() const;

	void set_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_material() const;

	virtual AABB get_aabb() const override;
	virtual PackedStringArray get_configuration_warnings() const override;

	LightBeam3D();
	~LightBeam3D();
};

VARIANT_ENUM_CAST(LightBeam3D::PatternQuality)
