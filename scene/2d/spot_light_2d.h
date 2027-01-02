/**************************************************************************/
/*  spot_light_2d.h                                                       */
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

#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "scene/2d/light_2d.h"
#include "scene/resources/image_texture.h"

// A lamp that shines as a cone along +X. The cone is a picture, squeezed to range and angle by the matrix of the light.
class SpotLight2D : public Light2D {
	GDCLASS(SpotLight2D, Light2D);

	// Shared by all lamps with the same two attenuation values.
	struct Cone {
		Ref<ImageTexture> picture;
		int users = 0;
	};
	static inline HashMap<Vector2, Cone> cones;
	static inline Mutex cones_mutex; // A lamp can be freed on another thread.

	float spot_range = 300.0;
	float spot_angle = 30.0;
	float spot_attenuation = 1.0;
	float spot_angle_attenuation = 1.0;

	Vector2 cone_key;
	RID cone_picture;
	bool picture_queued = false;

	static Ref<ImageTexture> _paint_cone(const Vector2 &p_attenuation);
	static void _release_cone(const Vector2 &p_key);

	void _queue_picture();
	void _update_picture();
	void _shape_changed();

protected:
	void _notification(int p_what);
	static void _bind_methods();
	virtual Transform2D _get_light_shape() const override;

public:
#ifdef DEBUG_ENABLED
	virtual Rect2 _edit_get_rect() const override;
	virtual bool _edit_use_rect() const override;
#endif // DEBUG_ENABLED

	virtual Rect2 get_anchorable_rect() const override;

	// The numbers inside their limits, for drawing.
	float get_drawn_range() const;
	float get_drawn_angle() const;
	Vector2 get_drawn_attenuation() const; // Along the cone, and to its side.

	void set_spot_range(float p_range);
	float get_spot_range() const;

	void set_spot_angle(float p_angle);
	float get_spot_angle() const;

	void set_spot_attenuation(float p_attenuation);
	float get_spot_attenuation() const;

	void set_spot_angle_attenuation(float p_attenuation);
	float get_spot_angle_attenuation() const;

	SpotLight2D();
	~SpotLight2D();
};
