/**************************************************************************/
/*  trail_2d.h                                                            */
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

#include "core/templates/list.h"
#include "scene/2d/line_2d.h"

class Trail2D : public Line2D {
	GDCLASS(Trail2D, Line2D);

public:
	enum LimitMode {
		LIMIT_MODE_LIFETIME,
		LIMIT_MODE_MAX_LENGTH,
		LIMIT_MODE_MAX,
	};

private:
	struct TrailPoint {
		Vector2 position;
		double time = 0.0;
	};

	bool emitting = true;
	LimitMode limit_mode = LIMIT_MODE_LIFETIME;
	real_t lifetime = 0.5;
	real_t max_length = 200.0;
	real_t min_section_length = 4.0;
	bool local_coords = false;

	double _time = 0.0;
	// Committed points, newest first, in global or parent space (see `local_coords`).
	List<TrailPoint> _trail;
	real_t _current_length = 0.0;

	Vector2 _get_record_position() const;
	Transform2D _get_record_transform() const;
	void _apply_points(const Vector2 &p_head, bool p_has_head);

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	void set_emitting(bool p_emitting);
	bool is_emitting() const;

	void set_limit_mode(LimitMode p_limit_mode);
	LimitMode get_limit_mode() const;

	void set_lifetime(real_t p_lifetime);
	real_t get_lifetime() const;

	void set_max_length(real_t p_max_length);
	real_t get_max_length() const;

	void set_min_section_length(real_t p_min_section_length);
	real_t get_min_section_length() const;

	void set_local_coords(bool p_local_coords);
	bool get_local_coords() const;

	real_t get_current_length() const;
	void clear();

	// Advances the trail by `p_delta` seconds. Called every frame; public so tests and scripts can step it.
	void advance(double p_delta);
};

VARIANT_ENUM_CAST(Trail2D::LimitMode)
