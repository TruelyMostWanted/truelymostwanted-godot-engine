/**************************************************************************/
/*  toast_message.cpp                                                     */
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

#include "toast_message.h"

#include "core/object/class_db.h"
#include "scene/main/toast_server.h"

// Writes under the lock of the server: push_toast() of another thread compares with the toasts of the queue. The getters need
// no lock, because only the main thread changes a toast of the queue. False if nothing changed.
template <typename T>
static bool _set_value(T &r_member, const T &p_value) {
	T old_value = p_value; // Freed after the lock: an own icon can have a script.
	MutexLock lock(ToastServer::get_mutex());
	if (r_member == p_value) {
		return false;
	}
	SWAP(r_member, old_value);
	return true;
}

void ToastMessage::_part_changed(Part p_part) {
	if (part_changed_callback) {
		part_changed_callback(this, p_part);
	}
	emit_changed();
}

void ToastMessage::set_title(const String &p_title) {
	if (_set_value(title, p_title)) {
		_part_changed(PART_LOOK);
	}
}

void ToastMessage::set_text(const String &p_text) {
	if (_set_value(text, p_text)) {
		_part_changed(PART_LOOK);
	}
}

void ToastMessage::set_kind(Kind p_kind) {
	ERR_FAIL_INDEX_MSG(p_kind, KIND_MAX, vformat("Unknown kind of a toast: %d. Nothing changed.", int(p_kind)));
	if (_set_value(kind, p_kind)) {
		_part_changed(PART_LOOK);
	}
}

void ToastMessage::set_icon(const Ref<Texture2D> &p_icon) {
	if (_set_value(icon, p_icon)) {
		_part_changed(PART_LOOK);
	}
}

void ToastMessage::set_color(const Color &p_color) {
	if (_set_value(color, p_color)) {
		_part_changed(PART_LOOK);
	}
}

void ToastMessage::set_priority(Priority p_priority) {
	ERR_FAIL_INDEX_MSG(p_priority, PRIORITY_MAX, vformat("Unknown priority of a toast: %d. Nothing changed.", int(p_priority)));
	if (_set_value(priority, p_priority)) {
		_part_changed(PART_PRIORITY);
	}
}

void ToastMessage::set_duration(const TimeSpan &p_duration) {
	ERR_FAIL_COND_MSG(p_duration < TimeSpan(), vformat("The duration of a toast cannot be negative: %s s. Nothing changed.", String::num(p_duration.get_total_seconds())));
	if (_set_value(duration, p_duration)) {
		_part_changed(PART_TIME);
	}
}

void ToastMessage::set_persistent(bool p_persistent) {
	if (_set_value(persistent, p_persistent)) {
		_part_changed(PART_TIME);
	}
}

bool ToastMessage::looks_equal(const ToastMessage &p_other) const {
	return title == p_other.title && text == p_other.text && kind == p_other.kind && icon == p_other.icon && color == p_other.color;
}

void ToastMessage::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_title", "value"), &ToastMessage::set_title);
	ClassDB::bind_method(D_METHOD("get_title"), &ToastMessage::get_title);
	ClassDB::bind_method(D_METHOD("set_text", "value"), &ToastMessage::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &ToastMessage::get_text);
	ClassDB::bind_method(D_METHOD("set_kind", "value"), &ToastMessage::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &ToastMessage::get_kind);
	ClassDB::bind_method(D_METHOD("set_icon", "value"), &ToastMessage::set_icon);
	ClassDB::bind_method(D_METHOD("get_icon"), &ToastMessage::get_icon);
	ClassDB::bind_method(D_METHOD("set_color", "value"), &ToastMessage::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &ToastMessage::get_color);
	ClassDB::bind_method(D_METHOD("set_priority", "value"), &ToastMessage::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &ToastMessage::get_priority);
	ClassDB::bind_method(D_METHOD("set_duration", "value"), &ToastMessage::set_duration);
	ClassDB::bind_method(D_METHOD("get_duration"), &ToastMessage::get_duration);
	ClassDB::bind_method(D_METHOD("set_persistent", "value"), &ToastMessage::set_persistent);
	ClassDB::bind_method(D_METHOD("is_persistent"), &ToastMessage::is_persistent);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text"), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Info,Success,Warning,Error"), "set_kind", "get_kind");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "icon", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_icon", "get_icon");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority", PROPERTY_HINT_ENUM, "Low,Normal,High"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "duration"), "set_duration", "get_duration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "persistent"), "set_persistent", "is_persistent");

	BIND_ENUM_CONSTANT(KIND_INFO);
	BIND_ENUM_CONSTANT(KIND_SUCCESS);
	BIND_ENUM_CONSTANT(KIND_WARNING);
	BIND_ENUM_CONSTANT(KIND_ERROR);
	BIND_ENUM_CONSTANT(KIND_MAX);

	BIND_ENUM_CONSTANT(PRIORITY_LOW);
	BIND_ENUM_CONSTANT(PRIORITY_NORMAL);
	BIND_ENUM_CONSTANT(PRIORITY_HIGH);
	BIND_ENUM_CONSTANT(PRIORITY_MAX);
}
