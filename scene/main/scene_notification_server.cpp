/**************************************************************************/
/*  scene_notification_server.cpp                                         */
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

#include "scene_notification_server.h"

#include "core/object/class_db.h"

SceneNotificationServer *SceneNotificationServer::singleton = nullptr;

SceneNotificationServer *SceneNotificationServer::get_singleton() {
	return singleton;
}

int SceneNotificationServer::register_notification(const StringName &p_name) {
	// Checked before the lock: error handlers may call back into this server.
	ERR_FAIL_COND_V_MSG(p_name.is_empty(), -1, "A notification needs a name, for example \"village/night\".");

	RWLockWrite write_lock(names_lock);
	const int32_t *known = notification_names.numbers.getptr(p_name);
	if (known) {
		return *known;
	}
	const int32_t number = FIRST_NOTIFICATION + (int32_t)notification_names.names.size();
	notification_names.names.push_back(p_name);
	notification_names.numbers.insert(p_name, number);
	return number;
}

bool SceneNotificationServer::has_notification(const StringName &p_name) const {
	RWLockRead read_lock(names_lock);
	return notification_names.numbers.has(p_name);
}

StringName SceneNotificationServer::get_notification_name(int p_notification) const {
	// Compared before subtracting: a very negative number would overflow.
	if (p_notification < FIRST_NOTIFICATION) {
		return StringName();
	}
	const uint32_t place = p_notification - FIRST_NOTIFICATION;
	RWLockRead read_lock(names_lock);
	return place < notification_names.names.size() ? notification_names.names[place] : StringName();
}

void SceneNotificationServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_notification", "name"), &SceneNotificationServer::register_notification);
	ClassDB::bind_method(D_METHOD("has_notification", "name"), &SceneNotificationServer::has_notification);
	ClassDB::bind_method(D_METHOD("get_notification_name", "notification"), &SceneNotificationServer::get_notification_name);

	BIND_CONSTANT(FIRST_NOTIFICATION);
}

SceneNotificationServer::SceneNotificationServer() {
	singleton = this;
}

SceneNotificationServer::~SceneNotificationServer() {
	singleton = nullptr;
}
