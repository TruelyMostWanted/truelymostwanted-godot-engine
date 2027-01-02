/**************************************************************************/
/*  vehicle_body_3d.cpp                                                   */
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

#include "vehicle_body_3d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

#define ROLLING_INFLUENCE_FIX

class btVehicleJacobianEntry {
public:
	Vector3 m_linearJointAxis;
	Vector3 m_aJ;
	Vector3 m_bJ;
	Vector3 m_0MinvJt;
	Vector3 m_1MinvJt;
	//Optimization: can be stored in the w/last component of one of the vectors
	real_t m_Adiag = 0.0;

	real_t getDiagonal() const { return m_Adiag; }

	btVehicleJacobianEntry() {}
	//constraint between two different rigidbodies
	btVehicleJacobianEntry(
			const Basis &world2A,
			const Basis &world2B,
			const Vector3 &rel_pos1,
			const Vector3 &rel_pos2,
			const Vector3 &jointAxis,
			const Vector3 &inertiaInvA,
			const real_t massInvA,
			const Vector3 &inertiaInvB,
			const real_t massInvB) :
			m_linearJointAxis(jointAxis) {
		m_aJ = world2A.xform(rel_pos1.cross(m_linearJointAxis));
		m_bJ = world2B.xform(rel_pos2.cross(-m_linearJointAxis));
		m_0MinvJt = inertiaInvA * m_aJ;
		m_1MinvJt = inertiaInvB * m_bJ;
		m_Adiag = massInvA + m_0MinvJt.dot(m_aJ) + massInvB + m_1MinvJt.dot(m_bJ);

		//btAssert(m_Adiag > real_t(0.0));
	}

	real_t getRelativeVelocity(const Vector3 &linvelA, const Vector3 &angvelA, const Vector3 &linvelB, const Vector3 &angvelB) {
		Vector3 linrel = linvelA - linvelB;
		Vector3 angvela = angvelA * m_aJ;
		Vector3 angvelb = angvelB * m_bJ;
		linrel *= m_linearJointAxis;
		angvela += angvelb;
		angvela += linrel;
		real_t rel_vel2 = angvela[0] + angvela[1] + angvela[2];
		return rel_vel2 + CMP_EPSILON;
	}
};

void VehicleWheel3D::FTIData::update_world_xform(Transform3D &r_xform, real_t p_interpolation_fraction) {
	// Note that when unset (during the first few frames before a physics tick)
	// the xform will be whatever it was loaded as.
	if (!unset) {
		real_t f = p_interpolation_fraction;

		WheelXform i;
		i.up = prev.up.lerp(curr.up, f);
		i.up.normalize();
		i.right = prev.right.lerp(curr.right, f);
		i.right.normalize();

		Vector3 fwd = i.up.cross(i.right);
		fwd.normalize();

		i.origin = prev.origin.lerp(curr.origin, f);
		i.steering = Math::lerp(prev.steering, curr.steering, f);

		real_t rotation = Math::lerp(curr_rotation - curr_rotation_delta, curr_rotation, f);

		Basis steeringMat(i.up, i.steering);

		Basis rotatingMat(i.right, rotation);

		Basis basis2(
				i.right[0], i.up[0], fwd[0],
				i.right[1], i.up[1], fwd[1],
				i.right[2], i.up[2], fwd[2]);

		r_xform.set_basis(steeringMat * rotatingMat * basis2);
		r_xform.set_origin(i.origin);
	}
}

void VehicleWheel3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PARENTED: {
			const VehicleBody3D *new_body = Object::cast_to<VehicleBody3D>(get_parent());
			_take_engine_force(new_body);
			_take_brake(new_body);
			_take_steering(new_body);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			VehicleBody3D *cb = Object::cast_to<VehicleBody3D>(get_parent());
			if (!cb) {
				return;
			}
			body = cb;
			local_xform = get_transform();
			cb->wheels.push_back(this);

			m_chassisConnectionPointCS = get_transform().origin;
			m_wheelDirectionCS = -get_transform().basis.get_column(Vector3::AXIS_Y).normalized();
			m_wheelAxleCS = get_transform().basis.get_column(Vector3::AXIS_X).normalized();

			if (is_place_known) { // The car comes back, no wheel was added.
				cb->_update_used_wheel_data();
			} else {
				cb->_update_places(cb->_get_child_wheels());
			}
#ifdef TOOLS_ENABLED
			if (Engine::get_singleton()->is_editor_hint()) {
				set_notify_local_transform(true); // A wheel the user moves may change its axle.
			}
#endif // TOOLS_ENABLED
		} break;

		case NOTIFICATION_EXIT_TREE: {
			VehicleBody3D *cb = Object::cast_to<VehicleBody3D>(get_parent());
			if (!cb) {
				return;
			}
			cb->wheels.erase(this);
			body = nullptr;
#ifdef TOOLS_ENABLED
			// A lost wheel changes no other one in the game. The editor shows what the saved scene will do.
			if (Engine::get_singleton()->is_editor_hint()) {
				cb->_update_places(cb->wheels);
			}
#endif // TOOLS_ENABLED
		} break;

		case NOTIFICATION_UNPARENTED: { // Not sent when the whole car leaves.
			is_place_known = false;
			used_wheel_data.unref();
		} break;

#ifdef TOOLS_ENABLED
		case NOTIFICATION_LOCAL_TRANSFORM_CHANGED: {
			if (body && Engine::get_singleton()->is_editor_hint()) {
				m_chassisConnectionPointCS = get_transform().origin;
				body->_update_places(body->wheels);
			}
		} break;
#endif // TOOLS_ENABLED
	}
}

PackedStringArray VehicleWheel3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();

	if (!Object::cast_to<VehicleBody3D>(get_parent())) {
		warnings.push_back(RTR("VehicleWheel3D serves to provide a wheel system to a VehicleBody3D. Please use it as a child of a VehicleBody3D."));
	}

	return warnings;
}

VehicleWheelData::Values VehicleWheel3D::_get_driven_values() const {
	VehicleWheelData::Values driven;
	driven.roll_influence = m_rollInfluence;
	driven.rest_length = m_suspensionRestLength;
	driven.friction_slip = m_frictionSlip;
	driven.suspension_travel = m_maxSuspensionTravel;
	driven.suspension_stiffness = m_suspensionStiffness;
	driven.suspension_max_force = m_maxSuspensionForce;
	driven.damping_compression = m_wheelsDampingCompression;
	driven.damping_relaxation = m_wheelsDampingRelaxation;
	return driven;
}

bool VehicleWheel3D::_is_at_front() const {
	if (wheel_axle != AXLE_AUTO) {
		return wheel_axle == AXLE_FRONT;
	}
	const VehicleBody3D *vehicle = Object::cast_to<VehicleBody3D>(get_parent());
	if (body || !vehicle) {
		return is_place_in_front;
	}
	// Out of the tree: what will count in it. One new wheel decides the sides of all anew.
	const Vector<VehicleWheel3D *> child_wheels = vehicle->_get_child_wheels();
	for (const VehicleWheel3D *wheel : child_wheels) {
		if (!wheel->is_place_known) {
			return VehicleBody3D::_is_place_in_front(child_wheels, this);
		}
	}
	return is_place_in_front;
}

// The first one there counts, always as a whole.
VehicleWheel3D::DataSource VehicleWheel3D::get_data_source() const {
	if (wheel_data.is_valid()) {
		return DATA_SOURCE_WHEEL;
	}
	const VehicleBody3D *vehicle = Object::cast_to<VehicleBody3D>(get_parent());
	if (!vehicle || vehicle->vehicle_data.is_null()) {
		return DATA_SOURCE_NONE;
	}
	if (vehicle->vehicle_data->get_rear_wheels().is_valid() && !_is_at_front()) {
		return DATA_SOURCE_VEHICLE_REAR;
	}
	return vehicle->vehicle_data->get_wheels().is_valid() ? DATA_SOURCE_VEHICLE : DATA_SOURCE_NONE;
}

Ref<VehicleWheelData> VehicleWheel3D::_get_data_of(DataSource p_source) const {
	switch (p_source) {
		case DATA_SOURCE_WHEEL:
			return wheel_data;
		case DATA_SOURCE_VEHICLE_REAR:
			return Object::cast_to<VehicleBody3D>(get_parent())->vehicle_data->get_rear_wheels();
		case DATA_SOURCE_VEHICLE:
			return Object::cast_to<VehicleBody3D>(get_parent())->vehicle_data->get_wheels();
		case DATA_SOURCE_NONE:
			break;
	}
	return Ref<VehicleWheelData>();
}

// Returns whether the wheel drives with other values now.
bool VehicleWheel3D::_update_used_wheel_data() {
	const DataSource new_source = get_data_source();
	const Ref<VehicleWheelData> new_data = _get_data_of(new_source);
	if (new_data != used_wheel_data || new_source != used_source) {
		used_wheel_data = new_data;
		used_source = new_source;
#ifdef TOOLS_ENABLED
		if (Engine::get_singleton()->is_editor_hint()) {
			notify_property_list_changed(); // The Inspector shows the set that counts, and where it comes from.
		}
#endif // TOOLS_ENABLED
	}
	return _update_values();
}

bool VehicleWheel3D::_update_values() {
	const VehicleWheelData::Values old_values = _get_driven_values();
	const VehicleWheelData::Values new_values = used_wheel_data.is_valid() ? used_wheel_data->get_values() : own_values;
	if (new_values == old_values) {
		return false;
	}
	m_rollInfluence = new_values.roll_influence;
	m_suspensionRestLength = new_values.rest_length;
	m_frictionSlip = new_values.friction_slip;
	m_maxSuspensionTravel = new_values.suspension_travel;
	m_suspensionStiffness = new_values.suspension_stiffness;
	m_maxSuspensionForce = new_values.suspension_max_force;
	m_wheelsDampingCompression = new_values.damping_compression;
	m_wheelsDampingRelaxation = new_values.damping_relaxation;
	if (new_values.rest_length != old_values.rest_length) {
		update_gizmos();
	}
	return true;
}

void VehicleWheel3D::_update_parent_wheels() {
	if (body) {
		body->_update_used_wheel_data();
	}
}

void VehicleWheel3D::set_wheel_axle(Axle p_axle) {
	ERR_FAIL_INDEX(int(p_axle), 3);
	if (wheel_axle != p_axle) {
		wheel_axle = p_axle;
		_update_parent_wheels();
	}
}

VehicleWheel3D::Axle VehicleWheel3D::get_wheel_axle() const {
	return wheel_axle;
}

void VehicleWheel3D::set_wheel_data(const Ref<VehicleWheelData> &p_wheel_data) {
	if (wheel_data == p_wheel_data) {
		return;
	}
	const Callable on_changed = callable_mp(this, &VehicleWheel3D::_update_parent_wheels);
	if (wheel_data.is_valid()) {
		wheel_data->disconnect_changed(on_changed);
	}
	wheel_data = p_wheel_data;
	if (wheel_data.is_valid()) {
		wheel_data->connect_changed(on_changed);
	}
	_update_parent_wheels();
}

Ref<VehicleWheelData> VehicleWheel3D::get_wheel_data() const {
	return wheel_data;
}

Ref<VehicleWheelData> VehicleWheel3D::get_used_wheel_data() const {
	return body ? used_wheel_data : _get_data_of(get_data_source());
}

VehicleWheelData::Values VehicleWheel3D::get_used_values() const {
	const Ref<VehicleWheelData> used = get_used_wheel_data();
	return used.is_valid() ? used->get_values() : own_values;
}

void VehicleWheel3D::_update(PhysicsDirectBodyState3D *s) {
	if (m_raycastInfo.m_isInContact) {
		real_t project = m_raycastInfo.m_contactNormalWS.dot(m_raycastInfo.m_wheelDirectionWS);
		Vector3 chassis_velocity_at_contactPoint;
		Vector3 relpos = m_raycastInfo.m_contactPointWS - s->get_transform().origin;

		chassis_velocity_at_contactPoint = s->get_linear_velocity() +
				(s->get_angular_velocity()).cross(relpos); // * mPos);

		real_t projVel = m_raycastInfo.m_contactNormalWS.dot(chassis_velocity_at_contactPoint);
		if (project >= real_t(-0.1)) {
			m_suspensionRelativeVelocity = real_t(0.0);
			m_clippedInvContactDotSuspension = real_t(1.0) / real_t(0.1);
		} else {
			real_t inv = real_t(-1.) / project;
			m_suspensionRelativeVelocity = projVel * inv;
			m_clippedInvContactDotSuspension = inv;
		}
	} else { // Not in contact : position wheel in a nice (rest length) position
		m_raycastInfo.m_suspensionLength = m_suspensionRestLength;
		m_suspensionRelativeVelocity = real_t(0.0);
		m_raycastInfo.m_contactNormalWS = -m_raycastInfo.m_wheelDirectionWS;
		m_clippedInvContactDotSuspension = real_t(1.0);
	}
}

void VehicleWheel3D::set_radius(real_t p_radius) {
	m_wheelRadius = p_radius;
	update_gizmos();
}

real_t VehicleWheel3D::get_radius() const {
	return m_wheelRadius;
}

void VehicleWheel3D::set_suspension_rest_length(real_t p_length) {
	own_values.rest_length = p_length;
	_update_values();
}

real_t VehicleWheel3D::get_suspension_rest_length() const {
	return own_values.rest_length;
}

void VehicleWheel3D::set_suspension_travel(real_t p_length) {
	own_values.suspension_travel = p_length;
	_update_values();
}

real_t VehicleWheel3D::get_suspension_travel() const {
	return own_values.suspension_travel;
}

void VehicleWheel3D::set_suspension_stiffness(real_t p_value) {
	own_values.suspension_stiffness = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_suspension_stiffness() const {
	return own_values.suspension_stiffness;
}

void VehicleWheel3D::set_suspension_max_force(real_t p_value) {
	own_values.suspension_max_force = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_suspension_max_force() const {
	return own_values.suspension_max_force;
}

void VehicleWheel3D::set_damping_compression(real_t p_value) {
	own_values.damping_compression = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_damping_compression() const {
	return own_values.damping_compression;
}

void VehicleWheel3D::set_damping_relaxation(real_t p_value) {
	own_values.damping_relaxation = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_damping_relaxation() const {
	return own_values.damping_relaxation;
}

void VehicleWheel3D::set_friction_slip(real_t p_value) {
	own_values.friction_slip = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_friction_slip() const {
	return own_values.friction_slip;
}

void VehicleWheel3D::set_roll_influence(real_t p_value) {
	own_values.roll_influence = p_value;
	_update_values();
}

real_t VehicleWheel3D::get_roll_influence() const {
	return own_values.roll_influence;
}

bool VehicleWheel3D::is_in_contact() const {
	return m_raycastInfo.m_isInContact;
}

Vector3 VehicleWheel3D::get_contact_point() const {
	return m_raycastInfo.m_contactPointWS;
}

Vector3 VehicleWheel3D::get_contact_normal() const {
	return m_raycastInfo.m_contactNormalWS;
}

Node3D *VehicleWheel3D::get_contact_body() const {
	return m_raycastInfo.m_groundObject;
}

void VehicleWheel3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_radius", "length"), &VehicleWheel3D::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &VehicleWheel3D::get_radius);

	ClassDB::bind_method(D_METHOD("set_suspension_rest_length", "length"), &VehicleWheel3D::set_suspension_rest_length);
	ClassDB::bind_method(D_METHOD("get_suspension_rest_length"), &VehicleWheel3D::get_suspension_rest_length);

	ClassDB::bind_method(D_METHOD("set_suspension_travel", "length"), &VehicleWheel3D::set_suspension_travel);
	ClassDB::bind_method(D_METHOD("get_suspension_travel"), &VehicleWheel3D::get_suspension_travel);

	ClassDB::bind_method(D_METHOD("set_suspension_stiffness", "length"), &VehicleWheel3D::set_suspension_stiffness);
	ClassDB::bind_method(D_METHOD("get_suspension_stiffness"), &VehicleWheel3D::get_suspension_stiffness);

	ClassDB::bind_method(D_METHOD("set_suspension_max_force", "length"), &VehicleWheel3D::set_suspension_max_force);
	ClassDB::bind_method(D_METHOD("get_suspension_max_force"), &VehicleWheel3D::get_suspension_max_force);

	ClassDB::bind_method(D_METHOD("set_damping_compression", "length"), &VehicleWheel3D::set_damping_compression);
	ClassDB::bind_method(D_METHOD("get_damping_compression"), &VehicleWheel3D::get_damping_compression);

	ClassDB::bind_method(D_METHOD("set_damping_relaxation", "length"), &VehicleWheel3D::set_damping_relaxation);
	ClassDB::bind_method(D_METHOD("get_damping_relaxation"), &VehicleWheel3D::get_damping_relaxation);

	ClassDB::bind_method(D_METHOD("set_use_as_traction", "enable"), &VehicleWheel3D::set_use_as_traction);
	ClassDB::bind_method(D_METHOD("is_used_as_traction"), &VehicleWheel3D::is_used_as_traction);

	ClassDB::bind_method(D_METHOD("set_use_as_steering", "enable"), &VehicleWheel3D::set_use_as_steering);
	ClassDB::bind_method(D_METHOD("is_used_as_steering"), &VehicleWheel3D::is_used_as_steering);

	ClassDB::bind_method(D_METHOD("set_friction_slip", "length"), &VehicleWheel3D::set_friction_slip);
	ClassDB::bind_method(D_METHOD("get_friction_slip"), &VehicleWheel3D::get_friction_slip);

	ClassDB::bind_method(D_METHOD("is_in_contact"), &VehicleWheel3D::is_in_contact);
	ClassDB::bind_method(D_METHOD("get_contact_body"), &VehicleWheel3D::get_contact_body);
	ClassDB::bind_method(D_METHOD("get_contact_point"), &VehicleWheel3D::get_contact_point);
	ClassDB::bind_method(D_METHOD("get_contact_normal"), &VehicleWheel3D::get_contact_normal);

	ClassDB::bind_method(D_METHOD("set_roll_influence", "roll_influence"), &VehicleWheel3D::set_roll_influence);
	ClassDB::bind_method(D_METHOD("get_roll_influence"), &VehicleWheel3D::get_roll_influence);

	ClassDB::bind_method(D_METHOD("get_skidinfo"), &VehicleWheel3D::get_skidinfo);

	ClassDB::bind_method(D_METHOD("get_rpm"), &VehicleWheel3D::get_rpm);

	ClassDB::bind_method(D_METHOD("set_engine_force", "engine_force"), &VehicleWheel3D::set_engine_force);
	ClassDB::bind_method(D_METHOD("get_engine_force"), &VehicleWheel3D::get_engine_force);

	ClassDB::bind_method(D_METHOD("set_brake", "brake"), &VehicleWheel3D::set_brake);
	ClassDB::bind_method(D_METHOD("get_brake"), &VehicleWheel3D::get_brake);

	ClassDB::bind_method(D_METHOD("set_steering", "steering"), &VehicleWheel3D::set_steering);
	ClassDB::bind_method(D_METHOD("get_steering"), &VehicleWheel3D::get_steering);

	ClassDB::bind_method(D_METHOD("set_wheel_axle", "axle"), &VehicleWheel3D::set_wheel_axle);
	ClassDB::bind_method(D_METHOD("get_wheel_axle"), &VehicleWheel3D::get_wheel_axle);

	ClassDB::bind_method(D_METHOD("set_wheel_data", "wheel_data"), &VehicleWheel3D::set_wheel_data);
	ClassDB::bind_method(D_METHOD("get_wheel_data"), &VehicleWheel3D::get_wheel_data);

	ClassDB::bind_method(D_METHOD("get_used_wheel_data"), &VehicleWheel3D::get_used_wheel_data);

	ADD_GROUP("Per-Wheel Motion", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "engine_force", PROPERTY_HINT_RANGE, U"-1024,1024,0.01,or_less,or_greater,suffix:kg\u22C5m/s\u00B2 (N)"), "set_engine_force", "get_engine_force");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "brake", PROPERTY_HINT_RANGE, U"-128,128,0.01,or_less,or_greater,suffix:N\u22C5s"), "set_brake", "get_brake");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "steering", PROPERTY_HINT_RANGE, "-180,180,0.01,radians_as_degrees"), "set_steering", "get_steering");
	ADD_GROUP("VehicleBody3D Motion", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_as_traction"), "set_use_as_traction", "is_used_as_traction");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_as_steering"), "set_use_as_steering", "is_used_as_steering");
	ADD_GROUP("Wheel", "wheel_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "wheel_axle", PROPERTY_HINT_ENUM, "Auto,Front,Rear"), "set_wheel_axle", "get_wheel_axle");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "wheel_data", PROPERTY_HINT_RESOURCE_TYPE, VehicleWheelData::get_class_static()), "set_wheel_data", "get_wheel_data");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_roll_influence"), "set_roll_influence", "get_roll_influence");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_radius", PROPERTY_HINT_NONE, "suffix:m"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_rest_length", PROPERTY_HINT_NONE, "suffix:m"), "set_suspension_rest_length", "get_suspension_rest_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wheel_friction_slip"), "set_friction_slip", "get_friction_slip");
	ADD_GROUP("Suspension", "suspension_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_travel", PROPERTY_HINT_NONE, "suffix:m"), "set_suspension_travel", "get_suspension_travel");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_stiffness", PROPERTY_HINT_NONE, U"suffix:N/(m\u22C5kg)"), "set_suspension_stiffness", "get_suspension_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "suspension_max_force", PROPERTY_HINT_NONE, U"suffix:kg\u22C5m/s\u00B2 (N)"), "set_suspension_max_force", "get_suspension_max_force");
	ADD_GROUP("Damping", "damping_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping_compression", PROPERTY_HINT_NONE, U"suffix:N\u22C5s/(m\u22C5kg)"), "set_damping_compression", "get_damping_compression");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping_relaxation", PROPERTY_HINT_NONE, U"suffix:N\u22C5s/(m\u22C5kg)"), "set_damping_relaxation", "get_damping_relaxation");

	BIND_ENUM_CONSTANT(AXLE_AUTO);
	BIND_ENUM_CONSTANT(AXLE_FRONT);
	BIND_ENUM_CONSTANT(AXLE_REAR);
}

// truely-godot-engine (#3388): a wheel takes the value of its car, unless it has one of its own.
// A value equal to the old one of the car was given by the car, also in a saved scene.
void VehicleWheel3D::_take_engine_force(const VehicleBody3D *p_body, real_t p_old_engine_force) {
	if (p_body && engine_traction && (m_engineForce == 0 || m_engineForce == p_old_engine_force)) {
		m_engineForce = p_body->get_engine_force();
		is_engine_force_taken = true;
	}
}

void VehicleWheel3D::_take_brake(const VehicleBody3D *p_body, real_t p_old_brake) {
	if (p_body && (m_brake == 0 || m_brake == p_old_brake)) {
		m_brake = p_body->get_brake();
	}
}

void VehicleWheel3D::_take_steering(const VehicleBody3D *p_body, real_t p_old_steering) {
	if (p_body && steers && (m_steering == 0 || m_steering == p_old_steering)) {
		m_steering = p_body->get_steering();
		is_steering_taken = true;
	}
}

void VehicleWheel3D::set_engine_force(real_t p_engine_force) {
	m_engineForce = p_engine_force;
	is_engine_force_taken = false;
}

real_t VehicleWheel3D::get_engine_force() const {
	return m_engineForce;
}

void VehicleWheel3D::set_brake(real_t p_brake) {
	m_brake = p_brake;
}

real_t VehicleWheel3D::get_brake() const {
	return m_brake;
}

void VehicleWheel3D::set_steering(real_t p_steering) {
	m_steering = p_steering;
	is_steering_taken = false;
}

real_t VehicleWheel3D::get_steering() const {
	return m_steering;
}

void VehicleWheel3D::set_use_as_traction(bool p_enable) {
	if (engine_traction == p_enable) {
		return;
	}
	engine_traction = p_enable;
	if (p_enable) {
		_take_engine_force(Object::cast_to<VehicleBody3D>(get_parent()));
	} else if (is_engine_force_taken) {
		set_engine_force(0);
	}
}

bool VehicleWheel3D::is_used_as_traction() const {
	return engine_traction;
}

void VehicleWheel3D::set_use_as_steering(bool p_enabled) {
	if (steers == p_enabled) {
		return;
	}
	steers = p_enabled;
	if (p_enabled) {
		_take_steering(Object::cast_to<VehicleBody3D>(get_parent()));
	} else if (is_steering_taken) {
		set_steering(0);
	}
}

bool VehicleWheel3D::is_used_as_steering() const {
	return steers;
}

real_t VehicleWheel3D::get_skidinfo() const {
	return m_skidInfo;
}

real_t VehicleWheel3D::get_rpm() const {
	return m_rpm;
}

VehicleWheel3D::VehicleWheel3D() {
	set_physics_interpolation_mode(PHYSICS_INTERPOLATION_MODE_OFF);
	own_values = _get_driven_values(); // The defaults of the fields, not those of `VehicleWheelData`.
}

Vector<VehicleWheel3D *> VehicleBody3D::_get_child_wheels() const {
	Vector<VehicleWheel3D *> child_wheels;
	for (int i = 0; i < get_child_count(); i++) {
		VehicleWheel3D *wheel = Object::cast_to<VehicleWheel3D>(get_child(i));
		if (wheel) {
			child_wheels.push_back(wheel);
		}
	}
	return child_wheels;
}

// Front is 10 % of the wheelbase or more in front of the middle between the first and the last wheel.
bool VehicleBody3D::_is_place_in_front(const Vector<VehicleWheel3D *> &p_wheels, const VehicleWheel3D *p_wheel) {
	// The simulation moves the node, so a wheel that drives counts with the place it started from.
	const auto get_place = [](const VehicleWheel3D *p_from) { return p_from->body ? p_from->m_chassisConnectionPointCS : p_from->get_position(); };
	Vector3 from = get_place(p_wheel);
	Vector3 to = from;
	for (const VehicleWheel3D *wheel : p_wheels) {
		const Vector3 place = get_place(wheel);
		from = from.min(place);
		to = to.max(place);
	}
	const real_t wheelbase = to.z - from.z;
	// A 3D program rarely puts left and right on exactly the same place: this is one axle alone.
	if (wheelbase <= (to.x - from.x) * real_t(0.1)) {
		return true;
	}
	return get_place(p_wheel).z - (from.z + to.z) * real_t(0.5) >= wheelbase * real_t(0.1);
}

void VehicleBody3D::_update_places(const Vector<VehicleWheel3D *> &p_wheels) {
	for (VehicleWheel3D *wheel : p_wheels) {
		wheel->is_place_in_front = _is_place_in_front(p_wheels, wheel);
		// The editor always decides anew, as the saved scene will.
		wheel->is_place_known = !Engine::get_singleton()->is_editor_hint();
	}
	_update_used_wheel_data();
}

void VehicleBody3D::_update_used_wheel_data() {
	bool has_changed = false;
	for (VehicleWheel3D *wheel : wheels) {
		has_changed = wheel->_update_used_wheel_data() || has_changed;
	}
	// A parked car gets no physics step. A scene that is still loading keeps its `sleeping`.
	if (has_changed && is_ready() && !Engine::get_singleton()->is_editor_hint()) {
		set_sleeping(false);
	}
}

void VehicleBody3D::_vehicle_data_changed() {
	_update_used_wheel_data();
#ifdef TOOLS_ENABLED
	_update_filled_parts();
#endif // TOOLS_ENABLED
}

#ifdef TOOLS_ENABLED
void VehicleBody3D::_update_filled_parts() {
	int parts = 0;
	if (vehicle_data.is_valid()) {
		parts = 1 | (vehicle_data->get_wheels().is_valid() ? 2 : 0) | (vehicle_data->get_rear_wheels().is_valid() ? 4 : 0);
	}
	if (filled_parts != parts) {
		filled_parts = parts;
		if (Engine::get_singleton()->is_editor_hint()) {
			notify_property_list_changed();
		}
	}
}
#endif // TOOLS_ENABLED

void VehicleBody3D::set_vehicle_data(const Ref<VehicleData> &p_vehicle_data) {
	if (vehicle_data == p_vehicle_data) {
		return;
	}
	const Callable on_changed = callable_mp(this, &VehicleBody3D::_vehicle_data_changed);
	if (vehicle_data.is_valid()) {
		vehicle_data->disconnect_changed(on_changed);
	}
	vehicle_data = p_vehicle_data;
	if (vehicle_data.is_valid()) {
		vehicle_data->connect_changed(on_changed);
	}
	_vehicle_data_changed();
}

Ref<VehicleData> VehicleBody3D::get_vehicle_data() const {
	return vehicle_data;
}

// The first wheel of this side counts. One with a set of its own only when there is no other: a flat is no tuning.
Ref<VehicleWheelData> VehicleBody3D::create_wheel_data(bool p_front) const {
	const Vector<VehicleWheel3D *> child_wheels = _get_child_wheels();
	const VehicleWheel3D *first = nullptr;
	for (const VehicleWheel3D *wheel : child_wheels) {
		if (wheel->_is_at_front() == p_front && (!first || (first->wheel_data.is_valid() && wheel->wheel_data.is_null()))) {
			first = wheel;
		}
	}
	Ref<VehicleWheelData> new_data;
	if (first) {
		new_data.instantiate();
		new_data->set_values(first->get_used_values());
	}
	return new_data;
}

Ref<VehicleData> VehicleBody3D::create_vehicle_data() const {
	Ref<VehicleWheelData> front = create_wheel_data(true);
	const Ref<VehicleWheelData> rear = create_wheel_data(false);
	const bool is_rear_different = front.is_valid() && rear.is_valid() && front->get_values() != rear->get_values();
	if (front.is_null()) {
		front = rear;
	}
	if (front.is_null()) {
		front.instantiate(); // A car without wheels.
	}
	Ref<VehicleData> new_data;
	new_data.instantiate();
	new_data->set_wheels(front);
	if (is_rear_different) {
		new_data->set_rear_wheels(rear);
	}
	return new_data;
}

void VehicleBody3D::_update_wheel_transform(VehicleWheel3D &wheel, PhysicsDirectBodyState3D *s) {
	wheel.m_raycastInfo.m_isInContact = false;

	Transform3D chassisTrans = s->get_transform();
	/*
	if (interpolatedTransform && (getRigidBody()->getMotionState())) {
		getRigidBody()->getMotionState()->getWorldTransform(chassisTrans);
	}
	*/

	wheel.m_raycastInfo.m_hardPointWS = chassisTrans.xform(wheel.m_chassisConnectionPointCS);
	//wheel.m_raycastInfo.m_hardPointWS+=s->get_linear_velocity()*s->get_step();
	wheel.m_raycastInfo.m_wheelDirectionWS = chassisTrans.get_basis().xform(wheel.m_wheelDirectionCS).normalized();
	wheel.m_raycastInfo.m_wheelAxleWS = chassisTrans.get_basis().xform(wheel.m_wheelAxleCS).normalized();
}

void VehicleBody3D::_update_wheel(int p_idx, PhysicsDirectBodyState3D *s) {
	VehicleWheel3D &wheel = *wheels[p_idx];
	_update_wheel_transform(wheel, s);

	Vector3 up = -wheel.m_raycastInfo.m_wheelDirectionWS;
	const Vector3 &right = wheel.m_raycastInfo.m_wheelAxleWS;
	Vector3 fwd = up.cross(right);
	fwd = fwd.normalized();

	VehicleWheel3D::FTIData &id = wheel.fti_data;

	Vector3 origin = wheel.m_raycastInfo.m_hardPointWS + wheel.m_raycastInfo.m_wheelDirectionWS * wheel.m_raycastInfo.m_suspensionLength;

	if (is_physics_interpolated_and_enabled()) {
		id.curr.up = up;
		id.curr.right = right;
		id.curr.steering = wheel.m_steering;
		id.curr.origin = origin;

		// Pump the xform the first update to the wheel,
		// otherwise the world xform prev will be NULL.
		if (id.unset || id.reset_queued) {
			id.unset = false;
			id.reset_queued = false;
			id.pump();
		}

		// The physics etc relies on the rest of this being correct, even with FTI,
		// so we can't pre-maturely return here.
	}

	Basis steeringMat(up, wheel.m_steering);

	Basis rotatingMat(right, wheel.m_rotation);

	Basis basis2(
			right[0], up[0], fwd[0],
			right[1], up[1], fwd[1],
			right[2], up[2], fwd[2]);

	wheel.m_worldTransform.set_basis(steeringMat * rotatingMat * basis2);
	//wheel.m_worldTransform.set_basis(basis2 * (steeringMat * rotatingMat));
	wheel.m_worldTransform.set_origin(origin);
}

real_t VehicleBody3D::_ray_cast(int p_idx, PhysicsDirectBodyState3D *s) {
	VehicleWheel3D &wheel = *wheels[p_idx];

	_update_wheel_transform(wheel, s);

	real_t depth = -1;

	real_t raylen = wheel.m_suspensionRestLength + wheel.m_wheelRadius;

	Vector3 rayvector = wheel.m_raycastInfo.m_wheelDirectionWS * (raylen);
	Vector3 source = wheel.m_raycastInfo.m_hardPointWS;
	wheel.m_raycastInfo.m_contactPointWS = source + rayvector;
	const Vector3 &target = wheel.m_raycastInfo.m_contactPointWS;
	source -= wheel.m_wheelRadius * wheel.m_raycastInfo.m_wheelDirectionWS;

	real_t param = real_t(0.);

	PS3DT::RayResult rr;

	PhysicsDirectSpaceState3D *ss = s->get_space_state();

	PS3DT::RayParameters ray_params;
	ray_params.from = source;
	ray_params.to = target;
	ray_params.exclude = exclude;
	ray_params.collision_mask = get_collision_mask();

	wheel.m_raycastInfo.m_groundObject = nullptr;
	bool col = ss->intersect_ray(ray_params, rr);

	if (col) {
		param = source.distance_to(rr.position) / source.distance_to(target);
		depth = raylen * param;
		wheel.m_raycastInfo.m_contactNormalWS = rr.normal;

		wheel.m_raycastInfo.m_isInContact = true;
		if (rr.collider_id.is_valid()) {
			wheel.m_raycastInfo.m_groundObject = ObjectDB::get_instance<PhysicsBody3D>(rr.collider_id);
		}

		real_t hitDistance = param * raylen;
		wheel.m_raycastInfo.m_suspensionLength = hitDistance - wheel.m_wheelRadius;
		//clamp on max suspension travel

		real_t minSuspensionLength = wheel.m_suspensionRestLength - wheel.m_maxSuspensionTravel;
		real_t maxSuspensionLength = wheel.m_suspensionRestLength + wheel.m_maxSuspensionTravel;
		if (wheel.m_raycastInfo.m_suspensionLength < minSuspensionLength) {
			wheel.m_raycastInfo.m_suspensionLength = minSuspensionLength;
		}
		if (wheel.m_raycastInfo.m_suspensionLength > maxSuspensionLength) {
			wheel.m_raycastInfo.m_suspensionLength = maxSuspensionLength;
		}

		wheel.m_raycastInfo.m_contactPointWS = rr.position;

		real_t denominator = wheel.m_raycastInfo.m_contactNormalWS.dot(wheel.m_raycastInfo.m_wheelDirectionWS);

		Vector3 chassis_velocity_at_contactPoint;
		//Vector3 relpos = wheel.m_raycastInfo.m_contactPointWS-getRigidBody()->getCenterOfMassPosition();

		//chassis_velocity_at_contactPoint = getRigidBody()->getVelocityInLocalPoint(relpos);

		chassis_velocity_at_contactPoint = s->get_linear_velocity() +
				(s->get_angular_velocity()).cross(wheel.m_raycastInfo.m_contactPointWS - s->get_transform().origin); // * mPos);

		real_t projVel = wheel.m_raycastInfo.m_contactNormalWS.dot(chassis_velocity_at_contactPoint);

		if (denominator >= real_t(-0.1)) {
			wheel.m_suspensionRelativeVelocity = real_t(0.0);
			wheel.m_clippedInvContactDotSuspension = real_t(1.0) / real_t(0.1);
		} else {
			real_t inv = real_t(-1.) / denominator;
			wheel.m_suspensionRelativeVelocity = projVel * inv;
			wheel.m_clippedInvContactDotSuspension = inv;
		}

	} else {
		wheel.m_raycastInfo.m_isInContact = false;
		//put wheel info as in rest position
		wheel.m_raycastInfo.m_suspensionLength = wheel.m_suspensionRestLength;
		wheel.m_suspensionRelativeVelocity = real_t(0.0);
		wheel.m_raycastInfo.m_contactNormalWS = -wheel.m_raycastInfo.m_wheelDirectionWS;
		wheel.m_clippedInvContactDotSuspension = real_t(1.0);
	}

	return depth;
}

void VehicleBody3D::_update_suspension(PhysicsDirectBodyState3D *s) {
	real_t chassisMass = get_mass();

	for (int w_it = 0; w_it < wheels.size(); w_it++) {
		VehicleWheel3D &wheel_info = *wheels[w_it];

		if (wheel_info.m_raycastInfo.m_isInContact) {
			real_t force;
			//Spring
			{
				real_t susp_length = wheel_info.m_suspensionRestLength;
				real_t current_length = wheel_info.m_raycastInfo.m_suspensionLength;

				real_t length_diff = (susp_length - current_length);

				force = wheel_info.m_suspensionStiffness * length_diff * wheel_info.m_clippedInvContactDotSuspension;
			}

			// Damper
			{
				real_t projected_rel_vel = wheel_info.m_suspensionRelativeVelocity;
				{
					real_t susp_damping;
					if (projected_rel_vel < real_t(0.0)) {
						susp_damping = wheel_info.m_wheelsDampingCompression;
					} else {
						susp_damping = wheel_info.m_wheelsDampingRelaxation;
					}
					force -= susp_damping * projected_rel_vel;
				}
			}

			// RESULT
			wheel_info.m_wheelsSuspensionForce = force * chassisMass;
			if (wheel_info.m_wheelsSuspensionForce < real_t(0.)) {
				wheel_info.m_wheelsSuspensionForce = real_t(0.);
			}
		} else {
			wheel_info.m_wheelsSuspensionForce = real_t(0.0);
		}
	}
}

//bilateral constraint between two dynamic objects
void VehicleBody3D::_resolve_single_bilateral(PhysicsDirectBodyState3D *s, const Vector3 &pos1,
		PhysicsBody3D *body2, const Vector3 &pos2, const Vector3 &normal, real_t &impulse, const real_t p_rollInfluence) {
	real_t normalLenSqr = normal.length_squared();
	//ERR_FAIL_COND( normalLenSqr < real_t(1.1));

	if (normalLenSqr > real_t(1.1)) {
		impulse = real_t(0.);
		return;
	}

	Vector3 rel_pos1 = pos1 - s->get_transform().origin;
	Vector3 rel_pos2;
	if (body2) {
		rel_pos2 = pos2 - body2->get_global_transform().origin;
	}
	// This Jacobian entry could be reused for all iterations.

	Vector3 vel1 = s->get_linear_velocity() + (s->get_angular_velocity()).cross(rel_pos1); // * mPos);
	Vector3 vel2;

	if (body2) {
		vel2 = body2->get_linear_velocity() + body2->get_angular_velocity().cross(rel_pos2);
	}

	Vector3 vel = vel1 - vel2;

	Basis b2trans;
	real_t b2invmass = 0;
	Vector3 b2lv;
	Vector3 b2av;
	Vector3 b2invinertia; //todo

	if (body2) {
		b2trans = body2->get_global_transform().basis.transposed();
		b2invmass = body2->get_inverse_mass();
		b2lv = body2->get_linear_velocity();
		b2av = body2->get_angular_velocity();
	}

	btVehicleJacobianEntry jac(s->get_transform().basis.transposed(),
			b2trans,
			rel_pos1,
			rel_pos2,
			normal,
			s->get_inverse_inertia_tensor().get_main_diagonal(),
			1.0 / get_mass(),
			b2invinertia,
			b2invmass);

	// FIXME: rel_vel assignment here is overwritten by the following assignment.
	// What seems to be intended in the next assignment is: rel_vel = normal.dot(rel_vel);
	// Investigate why.
	real_t rel_vel = jac.getRelativeVelocity(
			s->get_linear_velocity(),
			s->get_transform().basis.transposed().xform(s->get_angular_velocity()),
			b2lv,
			b2trans.xform(b2av));

	rel_vel = normal.dot(vel);

	// !BAS! We had this set to 0.4, in bullet its 0.2
	real_t contactDamping = real_t(0.2);

	if (p_rollInfluence > 0.0) {
		// !BAS! But seeing we apply this frame by frame, makes more sense to me to make this time based
		// keeping in mind our anti roll factor if it is set
		contactDamping = MIN(contactDamping, s->get_step() / p_rollInfluence);
	}

#define ONLY_USE_LINEAR_MASS
#ifdef ONLY_USE_LINEAR_MASS
	real_t massTerm = real_t(1.) / ((1.0 / get_mass()) + b2invmass);
	impulse = -contactDamping * rel_vel * massTerm;
#else
	real_t velocityImpulse = -contactDamping * rel_vel * jacDiagABInv;
	impulse = velocityImpulse;
#endif
}

VehicleBody3D::btVehicleWheelContactPoint::btVehicleWheelContactPoint(PhysicsDirectBodyState3D *s, PhysicsBody3D *body1, const Vector3 &frictionPosWorld, const Vector3 &frictionDirectionWorld, real_t maxImpulse) :
		m_s(s),
		m_body1(body1),
		m_frictionPositionWorld(frictionPosWorld),
		m_frictionDirectionWorld(frictionDirectionWorld),
		m_maxImpulse(maxImpulse) {
	real_t denom0 = 0;
	real_t denom1 = 0;

	{
		Vector3 r0 = frictionPosWorld - s->get_transform().origin;
		Vector3 c0 = (r0).cross(frictionDirectionWorld);
		Vector3 vec = s->get_inverse_inertia_tensor().xform_inv(c0).cross(r0);
		denom0 = s->get_inverse_mass() + frictionDirectionWorld.dot(vec);
	}

	/* TODO: Why is this code unused?
	if (body1) {
		Vector3 r0 = frictionPosWorld - body1->get_global_transform().origin;
		Vector3 c0 = (r0).cross(frictionDirectionWorld);
		Vector3 vec = s->get_inverse_inertia_tensor().xform_inv(c0).cross(r0);
		//denom1= body1->get_inverse_mass() + frictionDirectionWorld.dot(vec);

	}
	*/

	real_t relaxation = 1.f;
	m_jacDiagABInv = relaxation / (denom0 + denom1);
}

real_t VehicleBody3D::_calc_rolling_friction(btVehicleWheelContactPoint &contactPoint) {
	real_t j1 = 0.f;

	const Vector3 &contactPosWorld = contactPoint.m_frictionPositionWorld;

	Vector3 rel_pos1 = contactPosWorld - contactPoint.m_s->get_transform().origin;
	Vector3 rel_pos2;
	if (contactPoint.m_body1) {
		rel_pos2 = contactPosWorld - contactPoint.m_body1->get_global_transform().origin;
	}

	real_t maxImpulse = contactPoint.m_maxImpulse;

	Vector3 vel1 = contactPoint.m_s->get_linear_velocity() + (contactPoint.m_s->get_angular_velocity()).cross(rel_pos1); // * mPos);

	Vector3 vel2;
	if (contactPoint.m_body1) {
		vel2 = contactPoint.m_body1->get_linear_velocity() + contactPoint.m_body1->get_angular_velocity().cross(rel_pos2);
	}

	Vector3 vel = vel1 - vel2;

	real_t vrel = contactPoint.m_frictionDirectionWorld.dot(vel);

	// calculate j that moves us to zero relative velocity
	j1 = -vrel * contactPoint.m_jacDiagABInv;

	return CLAMP(j1, -maxImpulse, maxImpulse);
}

static const real_t sideFrictionStiffness2 = real_t(1.0);
void VehicleBody3D::_update_friction(PhysicsDirectBodyState3D *s) {
	//calculate the impulse, so that the wheels don't move sidewards
	int numWheel = wheels.size();
	if (!numWheel) {
		return;
	}

	m_forwardWS.resize(numWheel);
	m_axle.resize(numWheel);
	m_forwardImpulse.resize(numWheel);
	m_sideImpulse.resize(numWheel);

	//collapse all those loops into one!
	for (int i = 0; i < wheels.size(); i++) {
		m_sideImpulse.write[i] = real_t(0.);
		m_forwardImpulse.write[i] = real_t(0.);
	}

	{
		for (int i = 0; i < wheels.size(); i++) {
			VehicleWheel3D &wheelInfo = *wheels[i];

			if (wheelInfo.m_raycastInfo.m_isInContact) {
				//const btTransform& wheelTrans = getWheelTransformWS( i );

				Basis wheelBasis0 = wheelInfo.m_worldTransform.basis; //get_global_transform().basis;

				m_axle.write[i] = wheelBasis0.get_column(Vector3::AXIS_X);
				//m_axle[i] = wheelInfo.m_raycastInfo.m_wheelAxleWS;

				const Vector3 &surfNormalWS = wheelInfo.m_raycastInfo.m_contactNormalWS;
				real_t proj = m_axle[i].dot(surfNormalWS);
				m_axle.write[i] -= surfNormalWS * proj;
				m_axle.write[i] = m_axle[i].normalized();

				m_forwardWS.write[i] = surfNormalWS.cross(m_axle[i]);
				m_forwardWS.write[i].normalize();

				_resolve_single_bilateral(s, wheelInfo.m_raycastInfo.m_contactPointWS,
						wheelInfo.m_raycastInfo.m_groundObject, wheelInfo.m_raycastInfo.m_contactPointWS,
						m_axle[i], m_sideImpulse.write[i], wheelInfo.m_rollInfluence);

				m_sideImpulse.write[i] *= sideFrictionStiffness2;
			}
		}
	}

	real_t sideFactor = real_t(1.);
	real_t fwdFactor = 0.5;

	bool sliding = false;
	{
		for (int wheel = 0; wheel < wheels.size(); wheel++) {
			VehicleWheel3D &wheelInfo = *wheels[wheel];

			//class btRigidBody* groundObject = (class btRigidBody*) wheelInfo.m_raycastInfo.m_groundObject;

			real_t rollingFriction = 0.f;

			if (wheelInfo.m_raycastInfo.m_isInContact) {
				if (wheelInfo.m_engineForce != 0.f) {
					rollingFriction = -wheelInfo.m_engineForce * s->get_step();
				} else {
					real_t defaultRollingFrictionImpulse = 0.f;
					real_t maxImpulse = wheelInfo.m_brake ? wheelInfo.m_brake : defaultRollingFrictionImpulse;
					btVehicleWheelContactPoint contactPt(s, wheelInfo.m_raycastInfo.m_groundObject, wheelInfo.m_raycastInfo.m_contactPointWS, m_forwardWS[wheel], maxImpulse);
					rollingFriction = _calc_rolling_friction(contactPt);
				}
			}

			//switch between active rolling (throttle), braking and non-active rolling friction (no throttle/break)

			m_forwardImpulse.write[wheel] = real_t(0.);
			wheelInfo.m_skidInfo = real_t(1.);

			if (wheelInfo.m_raycastInfo.m_isInContact) {
				wheelInfo.m_skidInfo = real_t(1.);

				real_t maximp = wheelInfo.m_wheelsSuspensionForce * s->get_step() * wheelInfo.m_frictionSlip;
				real_t maximpSide = maximp;

				real_t maximpSquared = maximp * maximpSide;

				m_forwardImpulse.write[wheel] = rollingFriction; //wheelInfo.m_engineForce* timeStep;

				real_t x = (m_forwardImpulse[wheel]) * fwdFactor;
				real_t y = (m_sideImpulse[wheel]) * sideFactor;

				real_t impulseSquared = (x * x + y * y);

				if (impulseSquared > maximpSquared) {
					sliding = true;

					real_t factor = maximp / Math::sqrt(impulseSquared);

					wheelInfo.m_skidInfo *= factor;
				}
			}
		}
	}

	if (sliding) {
		for (int wheel = 0; wheel < wheels.size(); wheel++) {
			if (m_sideImpulse[wheel] != real_t(0.)) {
				if (wheels[wheel]->m_skidInfo < real_t(1.)) {
					m_forwardImpulse.write[wheel] *= wheels[wheel]->m_skidInfo;
					m_sideImpulse.write[wheel] *= wheels[wheel]->m_skidInfo;
				}
			}
		}
	}

	// apply the impulses
	{
		for (int wheel = 0; wheel < wheels.size(); wheel++) {
			VehicleWheel3D &wheelInfo = *wheels[wheel];

			Vector3 rel_pos = wheelInfo.m_raycastInfo.m_contactPointWS -
					s->get_transform().origin;

			if (m_forwardImpulse[wheel] != real_t(0.)) {
				s->apply_impulse(m_forwardWS[wheel] * (m_forwardImpulse[wheel]), rel_pos);
			}
			if (m_sideImpulse[wheel] != real_t(0.)) {
				PhysicsBody3D *groundObject = wheelInfo.m_raycastInfo.m_groundObject;

				Vector3 rel_pos2;
				if (groundObject) {
					rel_pos2 = wheelInfo.m_raycastInfo.m_contactPointWS - groundObject->get_global_transform().origin;
				}

				Vector3 sideImp = m_axle[wheel] * m_sideImpulse[wheel];

#if defined ROLLING_INFLUENCE_FIX // fix. It only worked if car's up was along Y - VT.
				Vector3 vChassisWorldUp = s->get_transform().basis.transposed()[1]; //getRigidBody()->getCenterOfMassTransform3D().getBasis().getColumn(m_indexUpAxis);
				rel_pos -= vChassisWorldUp * (vChassisWorldUp.dot(rel_pos) * (1.f - wheelInfo.m_rollInfluence));
#else
				rel_pos[1] *= wheelInfo.m_rollInfluence; //?
#endif
				s->apply_impulse(sideImp, rel_pos);

				//apply friction impulse on the ground
				//todo
				//groundObject->applyImpulse(-sideImp,rel_pos2);
			}
		}
	}
}

void VehicleBody3D::_physics_interpolated_changed() {
	_update_process_mode();
	RigidBody3D::_physics_interpolated_changed();
}

void VehicleBody3D::fti_pump_xform() {
	for (int i = 0; i < wheels.size(); i++) {
		VehicleWheel3D &w = *wheels[i];
		w.fti_data.pump();
	}

	RigidBody3D::fti_pump_xform();
}

void VehicleBody3D::_update_process_mode() {
	set_process_internal(is_physics_interpolated_and_enabled());
}

void VehicleBody3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_update_process_mode();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
#ifdef DEV_ENABLED
			if (!is_physics_interpolated_and_enabled()) {
				WARN_PRINT_ONCE("VehicleBody NOTIFICATION_INTERNAL_PROCESS with physics interpolation OFF. (benign)");
			}
#endif
			real_t f = Engine::get_singleton()->get_physics_interpolation_fraction();

			Transform3D xform;
			Transform3D inv_vehicle_xform = get_global_transform_interpolated().affine_inverse();

			for (int i = 0; i < wheels.size(); i++) {
				VehicleWheel3D &w = *wheels[i];
				w.fti_data.update_world_xform(xform, f);
				w.set_transform(inv_vehicle_xform * xform);
			}
		} break;
		case NOTIFICATION_RESET_PHYSICS_INTERPOLATION: {
			_update_process_mode();
			for (int i = 0; i < wheels.size(); i++) {
				VehicleWheel3D &w = *wheels[i];
				w.fti_data.reset_queued = true;
			}
		} break;
		default:
			break;
	}
}

void VehicleBody3D::_body_state_changed(PhysicsDirectBodyState3D *p_state) {
	RigidBody3D::_body_state_changed(p_state);

	real_t step = p_state->get_step();

	for (int i = 0; i < wheels.size(); i++) {
		_update_wheel(i, p_state);
	}

	bool use_fti = is_physics_interpolated_and_enabled();

	for (int i = 0; i < wheels.size(); i++) {
		_ray_cast(i, p_state);
		if (!use_fti) {
			// TODO: can this path also just use world space directly instead of inverse parent space?
			wheels[i]->set_transform(p_state->get_transform().inverse() * wheels[i]->m_worldTransform);
		}
	}

	_update_suspension(p_state);

	for (int i = 0; i < wheels.size(); i++) {
		//apply suspension force
		VehicleWheel3D &wheel = *wheels[i];

		real_t suspensionForce = wheel.m_wheelsSuspensionForce;

		if (suspensionForce > wheel.m_maxSuspensionForce) {
			suspensionForce = wheel.m_maxSuspensionForce;
		}
		Vector3 impulse = wheel.m_raycastInfo.m_contactNormalWS * suspensionForce * step;
		Vector3 relative_position = wheel.m_raycastInfo.m_contactPointWS - p_state->get_transform().origin;

		p_state->apply_impulse(impulse, relative_position);
	}

	_update_friction(p_state);

	for (int i = 0; i < wheels.size(); i++) {
		VehicleWheel3D &wheel = *wheels[i];
		Vector3 relpos = wheel.m_raycastInfo.m_hardPointWS - p_state->get_transform().origin;
		Vector3 vel = p_state->get_linear_velocity() + (p_state->get_angular_velocity()).cross(relpos);

		if (wheel.m_raycastInfo.m_isInContact) {
			const Transform3D &chassisWorldTransform = p_state->get_transform();

			// Get forward vector.
			Vector3 fwd(
					chassisWorldTransform.basis[0][Vector3::AXIS_Z],
					chassisWorldTransform.basis[1][Vector3::AXIS_Z],
					chassisWorldTransform.basis[2][Vector3::AXIS_Z]);

			// Apply steering rotation to forward vector for steerable wheels.
			if (wheel.steers) {
				Basis steering_mat(Vector3(0, 1, 0), wheel.m_steering);
				fwd = steering_mat.xform(fwd);
			}

			real_t proj = fwd.dot(wheel.m_raycastInfo.m_contactNormalWS);
			fwd -= wheel.m_raycastInfo.m_contactNormalWS * proj;
			fwd.normalize();

			real_t proj2 = fwd.dot(vel);

			wheel.m_deltaRotation = (proj2 * step) / (wheel.m_wheelRadius);
		}

		wheel.m_rotation += wheel.m_deltaRotation;
		if (use_fti) {
			wheel.fti_data.rotate(wheel.m_deltaRotation);
		}
		wheel.m_rpm = ((wheel.m_deltaRotation / step) * 60) / Math::TAU;

		wheel.m_deltaRotation *= real_t(0.99); //damping of rotation when not in contact
	}
}

// truely-godot-engine (#3388): the wheels of a car that is not in the scene tree yet. A level sets the values of its car then.
Vector<VehicleWheel3D *> VehicleBody3D::_get_waiting_wheels() const {
	Vector<VehicleWheel3D *> waiting_wheels;
	if (wheels.is_empty()) {
		for (int i = 0; i < get_child_count(); i++) {
			VehicleWheel3D *wheel = Object::cast_to<VehicleWheel3D>(get_child(i));
			if (wheel) {
				waiting_wheels.push_back(wheel);
			}
		}
	}
	return waiting_wheels;
}

void VehicleBody3D::set_engine_force(real_t p_engine_force) {
	const real_t old_engine_force = engine_force;
	engine_force = p_engine_force;
	for (int i = 0; i < wheels.size(); i++) {
		VehicleWheel3D &wheelInfo = *wheels[i];
		if (wheelInfo.engine_traction) {
			wheelInfo.set_engine_force(p_engine_force);
		}
	}
	for (VehicleWheel3D *wheel : _get_waiting_wheels()) {
		wheel->_take_engine_force(this, old_engine_force);
	}
}

real_t VehicleBody3D::get_engine_force() const {
	return engine_force;
}

void VehicleBody3D::set_brake(real_t p_brake) {
	const real_t old_brake = brake;
	brake = p_brake;
	for (int i = 0; i < wheels.size(); i++) {
		VehicleWheel3D &wheelInfo = *wheels[i];
		wheelInfo.m_brake = p_brake;
	}
	for (VehicleWheel3D *wheel : _get_waiting_wheels()) {
		wheel->_take_brake(this, old_brake);
	}
}

real_t VehicleBody3D::get_brake() const {
	return brake;
}

void VehicleBody3D::set_steering(real_t p_steering) {
	const real_t old_steering = m_steeringValue;
	m_steeringValue = p_steering;
	for (int i = 0; i < wheels.size(); i++) {
		VehicleWheel3D &wheelInfo = *wheels[i];
		if (wheelInfo.steers) {
			wheelInfo.set_steering(p_steering);
		}
	}
	for (VehicleWheel3D *wheel : _get_waiting_wheels()) {
		wheel->_take_steering(this, old_steering);
	}
}

real_t VehicleBody3D::get_steering() const {
	return m_steeringValue;
}

void VehicleBody3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_engine_force", "engine_force"), &VehicleBody3D::set_engine_force);
	ClassDB::bind_method(D_METHOD("get_engine_force"), &VehicleBody3D::get_engine_force);

	ClassDB::bind_method(D_METHOD("set_brake", "brake"), &VehicleBody3D::set_brake);
	ClassDB::bind_method(D_METHOD("get_brake"), &VehicleBody3D::get_brake);

	ClassDB::bind_method(D_METHOD("set_steering", "steering"), &VehicleBody3D::set_steering);
	ClassDB::bind_method(D_METHOD("get_steering"), &VehicleBody3D::get_steering);

	ClassDB::bind_method(D_METHOD("set_vehicle_data", "vehicle_data"), &VehicleBody3D::set_vehicle_data);
	ClassDB::bind_method(D_METHOD("get_vehicle_data"), &VehicleBody3D::get_vehicle_data);

	ClassDB::bind_method(D_METHOD("create_vehicle_data"), &VehicleBody3D::create_vehicle_data);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "vehicle_data", PROPERTY_HINT_RESOURCE_TYPE, VehicleData::get_class_static()), "set_vehicle_data", "get_vehicle_data");
	ADD_GROUP("Motion", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "engine_force", PROPERTY_HINT_RANGE, U"-1024,1024,0.01,or_less,or_greater,suffix:kg\u22C5m/s\u00B2 (N)"), "set_engine_force", "get_engine_force");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "brake", PROPERTY_HINT_RANGE, U"-128,128,0.01,or_less,or_greater,suffix:N\u22C5s"), "set_brake", "get_brake");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "steering", PROPERTY_HINT_RANGE, "-180,180,0.01,radians_as_degrees"), "set_steering", "get_steering");
}

VehicleBody3D::VehicleBody3D() {
	exclude.insert(get_rid());
	set_mass(40);
}
