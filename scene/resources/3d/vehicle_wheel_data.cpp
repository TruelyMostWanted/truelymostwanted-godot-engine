/**************************************************************************/
/*  vehicle_wheel_data.cpp                                                */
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

#include "vehicle_wheel_data.h"

#include "core/object/class_db.h"

bool VehicleWheelData::Values::operator==(const Values &p_other) const {
	return roll_influence == p_other.roll_influence &&
			rest_length == p_other.rest_length &&
			friction_slip == p_other.friction_slip &&
			suspension_travel == p_other.suspension_travel &&
			suspension_stiffness == p_other.suspension_stiffness &&
			suspension_max_force == p_other.suspension_max_force &&
			damping_compression == p_other.damping_compression &&
			damping_relaxation == p_other.damping_relaxation;
}

void VehicleWheelData::_set_value(real_t Values::*p_member, real_t p_value) {
	if (values.*p_member != p_value) {
		values.*p_member = p_value;
		emit_changed();
	}
}

void VehicleWheelData::set_wheel_roll_influence(real_t p_influence) {
	_set_value(&Values::roll_influence, p_influence);
}

void VehicleWheelData::set_wheel_rest_length(real_t p_length) {
	_set_value(&Values::rest_length, p_length);
}

void VehicleWheelData::set_wheel_friction_slip(real_t p_grip) {
	_set_value(&Values::friction_slip, p_grip);
}

void VehicleWheelData::set_suspension_travel(real_t p_travel) {
	_set_value(&Values::suspension_travel, p_travel);
}

void VehicleWheelData::set_suspension_stiffness(real_t p_stiffness) {
	_set_value(&Values::suspension_stiffness, p_stiffness);
}

void VehicleWheelData::set_suspension_max_force(real_t p_force) {
	_set_value(&Values::suspension_max_force, p_force);
}

void VehicleWheelData::set_damping_compression(real_t p_damping) {
	_set_value(&Values::damping_compression, p_damping);
}

void VehicleWheelData::set_damping_relaxation(real_t p_damping) {
	_set_value(&Values::damping_relaxation, p_damping);
}

void VehicleWheelData::set_values(const Values &p_values) {
	if (values != p_values) {
		values = p_values;
		emit_changed();
	}
}

void VehicleWheelData::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_wheel_roll_influence", "influence"), &VehicleWheelData::set_wheel_roll_influence);
	ClassDB::bind_method(D_METHOD("get_wheel_roll_influence"), &VehicleWheelData::get_wheel_roll_influence);
	ClassDB::bind_method(D_METHOD("set_wheel_rest_length", "length"), &VehicleWheelData::set_wheel_rest_length);
	ClassDB::bind_method(D_METHOD("get_wheel_rest_length"), &VehicleWheelData::get_wheel_rest_length);
	ClassDB::bind_method(D_METHOD("set_wheel_friction_slip", "grip"), &VehicleWheelData::set_wheel_friction_slip);
	ClassDB::bind_method(D_METHOD("get_wheel_friction_slip"), &VehicleWheelData::get_wheel_friction_slip);
	ClassDB::bind_method(D_METHOD("set_suspension_travel", "travel"), &VehicleWheelData::set_suspension_travel);
	ClassDB::bind_method(D_METHOD("get_suspension_travel"), &VehicleWheelData::get_suspension_travel);
	ClassDB::bind_method(D_METHOD("set_suspension_stiffness", "stiffness"), &VehicleWheelData::set_suspension_stiffness);
	ClassDB::bind_method(D_METHOD("get_suspension_stiffness"), &VehicleWheelData::get_suspension_stiffness);
	ClassDB::bind_method(D_METHOD("set_suspension_max_force", "force"), &VehicleWheelData::set_suspension_max_force);
	ClassDB::bind_method(D_METHOD("get_suspension_max_force"), &VehicleWheelData::get_suspension_max_force);
	ClassDB::bind_method(D_METHOD("set_damping_compression", "damping"), &VehicleWheelData::set_damping_compression);
	ClassDB::bind_method(D_METHOD("get_damping_compression"), &VehicleWheelData::get_damping_compression);
	ClassDB::bind_method(D_METHOD("set_damping_relaxation", "damping"), &VehicleWheelData::set_damping_relaxation);
	ClassDB::bind_method(D_METHOD("get_damping_relaxation"), &VehicleWheelData::get_damping_relaxation);

	ADD_GROUP("Wheel", "wheel_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_roll_influence", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_wheel_roll_influence", "get_wheel_roll_influence");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_rest_length", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_wheel_rest_length", "get_wheel_rest_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_friction_slip", PROPERTY_HINT_RANGE, "0,20,0.01,or_greater"), "set_wheel_friction_slip", "get_wheel_friction_slip");
	ADD_GROUP("Suspension", "suspension_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_travel", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_suspension_travel", "get_suspension_travel");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_stiffness", PROPERTY_HINT_RANGE, U"0,200,0.01,or_greater,suffix:N/(m\u22C5kg)"), "set_suspension_stiffness", "get_suspension_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_max_force", PROPERTY_HINT_RANGE, "0,50000,1,or_greater,suffix:N"), "set_suspension_max_force", "get_suspension_max_force");
	ADD_GROUP("Damping", "damping_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping_compression", PROPERTY_HINT_RANGE, U"0,10,0.01,or_greater,suffix:N\u22C5s/(m\u22C5kg)"), "set_damping_compression", "get_damping_compression");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping_relaxation", PROPERTY_HINT_RANGE, U"0,10,0.01,or_greater,suffix:N\u22C5s/(m\u22C5kg)"), "set_damping_relaxation", "get_damping_relaxation");
}
