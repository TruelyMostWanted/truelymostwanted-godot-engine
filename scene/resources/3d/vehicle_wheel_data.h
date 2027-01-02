/**************************************************************************/
/*  vehicle_wheel_data.h                                                  */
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

#include "core/io/resource.h"

// One set of values for a wheel, without the radius: it has to fit the model.
class VehicleWheelData : public Resource {
	GDCLASS(VehicleWheelData, Resource);

public:
	// The defaults carry a small car, those of `VehicleWheel3D` do not.
	struct Values {
		real_t roll_influence = 0.1;
		real_t rest_length = 0.15;
		real_t friction_slip = 1.0;
		real_t suspension_travel = 0.2;
		real_t suspension_stiffness = 40.0;
		real_t suspension_max_force = 8000.0;
		real_t damping_compression = 1.2;
		real_t damping_relaxation = 1.4;

		bool operator==(const Values &p_other) const;
		bool operator!=(const Values &p_other) const { return !(*this == p_other); }
	};

private:
	Values values;

	void _set_value(real_t Values::*p_member, real_t p_value);

protected:
	static void _bind_methods();

public:
	void set_wheel_roll_influence(real_t p_influence);
	real_t get_wheel_roll_influence() const { return values.roll_influence; }

	void set_wheel_rest_length(real_t p_length);
	real_t get_wheel_rest_length() const { return values.rest_length; }

	void set_wheel_friction_slip(real_t p_grip);
	real_t get_wheel_friction_slip() const { return values.friction_slip; }

	void set_suspension_travel(real_t p_travel);
	real_t get_suspension_travel() const { return values.suspension_travel; }

	void set_suspension_stiffness(real_t p_stiffness);
	real_t get_suspension_stiffness() const { return values.suspension_stiffness; }

	void set_suspension_max_force(real_t p_force);
	real_t get_suspension_max_force() const { return values.suspension_max_force; }

	void set_damping_compression(real_t p_damping);
	real_t get_damping_compression() const { return values.damping_compression; }

	void set_damping_relaxation(real_t p_damping);
	real_t get_damping_relaxation() const { return values.damping_relaxation; }

	// All of them at once, with one signal. C++ only.
	void set_values(const Values &p_values);
	const Values &get_values() const { return values; }
};
