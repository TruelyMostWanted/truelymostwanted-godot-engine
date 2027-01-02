/**************************************************************************/
/*  light_beam_2d.h                                                       */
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

#include "scene/2d/node_2d.h"
#include "scene/resources/curve.h"
#include "scene/resources/gradient.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

class Light2D;

// A visible beam of light along +X. It only draws: below a lamp, the lamp gives color, shape and shadow.
class LightBeam2D : public Node2D {
	GDCLASS(LightBeam2D, Node2D);

	// Every shader gets these, an own one too.
	enum Uniform {
		UNIFORM_DENSITY,
		UNIFORM_LENGTH,
		UNIFORM_ANGLE,
		UNIFORM_START_WIDTH,
		UNIFORM_COLOR,
		UNIFORM_LENGTH_FALLOFF,
		UNIFORM_RADIAL_FALLOFF,
		UNIFORM_DUST_AMOUNT,
		UNIFORM_DUST_SCALE,
		UNIFORM_DUST_VELOCITY,
		UNIFORM_MAX,
	};

	static const char *const uniform_names[UNIFORM_MAX];
	// Index: below a lamp, with dust, with ramps. Only dust uses TIME, so clear air needs no new frame.
	static inline Ref<ShaderMaterial> looks[2][2][2];

	float density = 0.3;
	Ref<Texture2D> texture;
	float length = 300.0;
	float angle = 0.0;
	float start_width = 20.0;
	Color color = Color(1, 1, 1, 1);
	float length_falloff = 1.0;
	Ref<Curve> length_falloff_curve;
	Ref<Gradient> length_color_gradient;
	float radial_falloff = 0.5;
	Ref<Curve> radial_falloff_curve;
	Ref<Gradient> radial_color_gradient;
	float dust_amount = 0.0;
	float dust_scale = 64.0;
	Vector2 dust_velocity = Vector2(0, -4);

	Light2D *light = nullptr; // Only in the canvas.

	// The ramps hold the curves and gradients, one row along the beam and one from its middle to the side.
	// Godot allows no picture as an instance uniform, so a beam with ramps has a material of its own.
	Ref<ShaderMaterial> ramp_look;
	Ref<ImageTexture> ramps;
	bool ramps_dirty = true;
	bool was_canvas_linear = false; // While it was drawn.
	bool is_length_curve_shown = false; // What the Inspector knows.
	bool is_radial_curve_shown = false;

	static const Ref<ShaderMaterial> &_get_look(bool p_below_lamp, bool p_with_dust, bool p_with_ramps);
	template <typename T>
	void _set_ramp(Ref<T> &r_ramp, const Ref<T> &p_ramp);
	void _ramp_changed();
	bool _has_ramps() const;
	void _update_ramps();
	bool _is_canvas_linear() const;
	bool _update_color_space();
	void _frame_pre_draw();

	Light2D *_find_light() const;
	void _set_light(Light2D *p_light);
	void _update_item();
	void _draw_beam();
	Variant _get_uniform(Uniform p_uniform) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual bool _is_instance_shader_parameter_hidden(const StringName &p_name) const override;

public:
#ifdef DEBUG_ENABLED
	virtual Rect2 _edit_get_rect() const override;
	virtual bool _edit_use_rect() const override;
#endif // DEBUG_ENABLED

	static void finish_shaders();

	// Called by the lamp above it.
	void light_changed();

	bool is_drawn() const;
	Rect2 get_beam_rect() const;
	// What a shader gets: the numbers inside their limits. Null if there is no such uniform.
	Variant get_uniform(const StringName &p_name) const;

	virtual void set_light_mask(int p_light_mask) override;
	virtual void set_material(const Ref<Material> &p_material) override;

	void set_density(float p_density);
	float get_density() const;

	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const;

	void set_length(float p_length);
	float get_length() const;

	void set_angle(float p_angle);
	float get_angle() const;

	void set_start_width(float p_width);
	float get_start_width() const;

	void set_color(const Color &p_color);
	Color get_color() const;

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

	void set_dust_velocity(const Vector2 &p_velocity);
	Vector2 get_dust_velocity() const;

	LightBeam2D();
};
