/**************************************************************************/
/*  test_vehicle_data.cpp                                                 */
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

TEST_FORCE_LINK(test_vehicle_data)

#ifndef PHYSICS_3D_DISABLED

#include "core/object/callable_mp.h"
#include "scene/3d/physics/vehicle_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestVehicleData {

static int changed_calls = 0;

static void _on_changed() {
	changed_calls++;
}

TEST_CASE("[VehicleData] Tells once of each change of its sets") {
	Ref<VehicleWheelData> wheels;
	wheels.instantiate();
	Ref<VehicleData> vehicle_data;
	vehicle_data.instantiate();
	vehicle_data->set_wheels(wheels);
	vehicle_data->set_rear_wheels(wheels);
	vehicle_data->connect_changed(callable_mp_static(&_on_changed));

	changed_calls = 0;
	wheels->set_wheel_friction_slip(2.0);
	CHECK_MESSAGE(changed_calls == 1, "The same set in both properties is one change.");
	wheels->set_wheel_friction_slip(2.0);
	CHECK_MESSAGE(changed_calls == 1, "The same value again is no change.");

	vehicle_data->set_rear_wheels(Ref<VehicleWheelData>());
	changed_calls = 0;
	wheels->set_wheel_friction_slip(3.0);
	CHECK_MESSAGE(changed_calls == 1, "It still listens to the set in the other property.");

	vehicle_data->set_wheels(Ref<VehicleWheelData>());
	changed_calls = 0;
	wheels->set_wheel_friction_slip(4.0);
	CHECK_MESSAGE(changed_calls == 0, "It does not listen to a set that was taken away.");
}

TEST_CASE("[SceneTree][VehicleBody3D] Left and right of an axle that is not quite straight take the same set") {
	Ref<VehicleWheelData> front;
	front.instantiate();
	Ref<VehicleWheelData> rear;
	rear.instantiate();
	Ref<VehicleData> vehicle_data;
	vehicle_data.instantiate();
	vehicle_data->set_wheels(front);
	vehicle_data->set_rear_wheels(rear);

	VehicleBody3D *vehicle = memnew(VehicleBody3D);
	vehicle->set_vehicle_data(vehicle_data);
	const auto add_wheel = [&](real_t p_x, real_t p_z) {
		VehicleWheel3D *wheel = memnew(VehicleWheel3D);
		wheel->set_position(Vector3(p_x, 0, p_z));
		vehicle->add_child(wheel);
		return wheel;
	};

	SUBCASE("The middle axle of a truck is at the rear") {
		const VehicleWheel3D *first = add_wheel(1, 4);
		const VehicleWheel3D *left = add_wheel(1, 0.001);
		const VehicleWheel3D *right = add_wheel(-1, -0.001);
		const VehicleWheel3D *last = add_wheel(1, -4);
		for (int i = 0; i < 2; i++) { // Before it is in the tree, and in it.
			CHECK(first->get_used_wheel_data() == front);
			CHECK(left->get_used_wheel_data() == rear);
			CHECK(right->get_used_wheel_data() == rear);
			CHECK(last->get_used_wheel_data() == rear);
			if (i == 0) {
				SceneTree::get_singleton()->get_root()->add_child(vehicle);
			}
		}
	}

	SUBCASE("One axle alone is in front") {
		const VehicleWheel3D *left = add_wheel(1, 0.001);
		const VehicleWheel3D *right = add_wheel(-1, -0.001);
		SceneTree::get_singleton()->get_root()->add_child(vehicle);
		CHECK(left->get_used_wheel_data() == front);
		CHECK(right->get_used_wheel_data() == front);
	}

	memdelete(vehicle);
}

} // namespace TestVehicleData

#endif // PHYSICS_3D_DISABLED
