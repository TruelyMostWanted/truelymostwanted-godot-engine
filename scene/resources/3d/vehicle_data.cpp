/**************************************************************************/
/*  vehicle_data.cpp                                                      */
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

#include "vehicle_data.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void VehicleData::_set_part(Ref<VehicleWheelData> &r_part, const Ref<VehicleWheelData> &p_new) {
	if (r_part == p_new) {
		return;
	}
	const Callable on_changed = callable_mp((Resource *)this, &Resource::emit_changed);
	const Ref<VehicleWheelData> old = r_part;
	r_part = p_new;
	// Both properties may hold the same set: it has one connection, until neither of them holds it.
	if (old.is_valid() && old != wheels && old != rear_wheels) {
		old->disconnect_changed(on_changed);
	}
	if (r_part.is_valid()) {
		r_part->connect_changed(on_changed);
	}
	emit_changed();
}

void VehicleData::set_wheels(const Ref<VehicleWheelData> &p_wheels) {
	_set_part(wheels, p_wheels);
}

Ref<VehicleWheelData> VehicleData::get_wheels() const {
	return wheels;
}

void VehicleData::set_rear_wheels(const Ref<VehicleWheelData> &p_rear_wheels) {
	_set_part(rear_wheels, p_rear_wheels);
}

Ref<VehicleWheelData> VehicleData::get_rear_wheels() const {
	return rear_wheels;
}

void VehicleData::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_wheels", "wheels"), &VehicleData::set_wheels);
	ClassDB::bind_method(D_METHOD("get_wheels"), &VehicleData::get_wheels);
	ClassDB::bind_method(D_METHOD("set_rear_wheels", "rear_wheels"), &VehicleData::set_rear_wheels);
	ClassDB::bind_method(D_METHOD("get_rear_wheels"), &VehicleData::get_rear_wheels);

	// The flag separates the sets also in a plain `duplicate()`, even those with a file of their own.
	// Each later part of the tuning needs it too.
	const uint32_t usage = PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_ALWAYS_DUPLICATE;
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "wheels", PROPERTY_HINT_RESOURCE_TYPE, VehicleWheelData::get_class_static(), usage), "set_wheels", "get_wheels");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "rear_wheels", PROPERTY_HINT_RESOURCE_TYPE, VehicleWheelData::get_class_static(), usage), "set_rear_wheels", "get_rear_wheels");
}
