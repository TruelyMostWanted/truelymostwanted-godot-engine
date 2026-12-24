/**************************************************************************/
/*  device_notification_server.cpp                                        */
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

#include "device_notification_server.h"

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/resources/texture.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

#define MAIN_THREAD_ERROR "DeviceNotificationServer can only be used on the main thread."

DeviceNotificationServer *DeviceNotificationServer::singleton = nullptr;

DeviceNotificationServer *DeviceNotificationServer::get_singleton() {
	return singleton;
}

DeviceNotificationServer::Way DeviceNotificationServer::_get_way() const {
	const DisplayServer *display_server = DisplayServer::get_singleton();
	if (display_server == nullptr || Engine::get_singleton()->is_editor_hint() || Engine::get_singleton()->is_project_manager_hint()) {
		return WAY_NONE;
	}
	if (display_server->get_name() == "headless") {
		return WAY_NONE; // A game without a window.
	}
	if (display_server->device_notification_is_scheduling_supported()) {
		return WAY_PHONE;
	}
	if (run_from_editor) {
		return WAY_EDITOR;
	}
	return display_server->device_notification_is_supported() ? WAY_DESKTOP : WAY_NONE;
}

DeviceNotificationServer::PermissionState DeviceNotificationServer::_get_permission_state(Way p_way) const {
	switch (p_way) {
		case WAY_PHONE:
		case WAY_DESKTOP:
			return DisplayServer::get_singleton()->device_notification_get_permission_state();
		case WAY_EDITOR:
			return editor_permission;
		case WAY_NONE:
			break;
	}
	return PERMISSION_STATE_DENIED;
}

// Brings the list up to date: the system may have shown a message since the last call.
void DeviceNotificationServer::_update_scheduled(Way p_way) const {
	if (p_way == WAY_PHONE) {
		scheduled = DisplayServer::get_singleton()->device_notification_get_scheduled();
	}
	const double now = OS::get_singleton()->get_unix_time();
	for (uint32_t i = scheduled.size(); i > 0; i--) {
		if (double(scheduled[i - 1].unix_time) <= now) {
			scheduled.remove_at(i - 1);
		}
	}

	struct NextFirst {
		bool operator()(const DeviceNotification &p_left, const DeviceNotification &p_right) const {
			return p_left.unix_time == p_right.unix_time ? p_left.id < p_right.id : p_left.unix_time < p_right.unix_time;
		}
	};
	scheduled.sort_custom<NextFirst>();
}

bool DeviceNotificationServer::_erase_scheduled(const String &p_id) {
	for (uint32_t i = 0; i < scheduled.size(); i++) {
		if (scheduled[i].id == p_id) {
			scheduled.remove_at(i);
			return true;
		}
	}
	return false;
}

Error DeviceNotificationServer::_show_on_desktop(const DeviceNotification &p_notification) {
	const DisplayServerEnums::NotificationID number = DisplayServer::get_singleton()->send_toast_notification(p_notification.title, p_notification.text, Ref<Texture2D>(), callable_mp(this, &DeviceNotificationServer::_desktop_event));
	if (number == DisplayServerEnums::INVALID_NOTIFICATION_ID) {
		return ERR_UNAVAILABLE;
	}
	_hide_on_desktop(p_notification.id);
	DesktopNotification notification;
	notification.id = p_notification.id;
	notification.number = number;
	shown.push_back(notification);
	return OK;
}

void DeviceNotificationServer::_hide_on_desktop(const String &p_id) {
	for (uint32_t i = 0; i < shown.size(); i++) {
		if (shown[i].id == p_id) {
			DisplayServer::get_singleton()->hide_toast_notification(shown[i].number);
			shown.remove_at(i);
			return;
		}
	}
}

// Something happened to a message on the desktop: tapped, gone from the screen or failed.
void DeviceNotificationServer::_desktop_event(int p_number, int p_status) {
	if (p_status == DisplayServerEnums::NOTIFICATION_DISMISSED) {
		return; // It may wait in the notification center: it can still be tapped, replaced and taken back.
	}
	for (uint32_t i = 0; i < shown.size(); i++) {
		if (shown[i].number == p_number) {
			const String id = shown[i].id;
			shown.remove_at(i);
			if (p_status == DisplayServerEnums::NOTIFICATION_ACTIVATED) {
				_open_notification(id);
			}
			return;
		}
	}
}

bool DeviceNotificationServer::is_supported() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, MAIN_THREAD_ERROR);
	return _get_way() != WAY_NONE;
}

bool DeviceNotificationServer::is_scheduling_supported() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, MAIN_THREAD_ERROR);
	const Way way = _get_way();
	return way == WAY_PHONE || way == WAY_EDITOR;
}

DeviceNotificationServer::PermissionState DeviceNotificationServer::get_permission_state() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), PERMISSION_STATE_DENIED, MAIN_THREAD_ERROR);
	return _get_permission_state(_get_way());
}

void DeviceNotificationServer::request_permission() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), MAIN_THREAD_ERROR);
	if (waits_for_answer) {
		return; // The answer on its way is also the one of this call.
	}
	waits_for_answer = true;

	const Way way = _get_way();
	if (way == WAY_PHONE) {
		DisplayServer::get_singleton()->device_notification_request_permission();
	} else {
		post_permission_answer(way == WAY_EDITOR || _get_permission_state(way) == PERMISSION_STATE_GRANTED);
	}
}

void DeviceNotificationServer::post_permission_answer(bool p_granted) {
	callable_mp(this, &DeviceNotificationServer::_answer_permission).call_deferred(p_granted);
}

void DeviceNotificationServer::_answer_permission(bool p_granted) {
	if (!waits_for_answer) {
		return;
	}
	waits_for_answer = false;
	if (p_granted && _get_way() == WAY_EDITOR) {
		editor_permission = PERMISSION_STATE_GRANTED;
	}
	emit_signal(SNAME("permission_answered"), p_granted);
}

Error DeviceNotificationServer::show_notification(const String &p_id, const String &p_title, const String &p_text) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), ERR_UNAVAILABLE, MAIN_THREAD_ERROR);
	ERR_FAIL_COND_V_MSG(p_id.is_empty(), ERR_INVALID_PARAMETER, "The id of a device notification is empty. Nothing is shown.");
	ERR_FAIL_COND_V_MSG(p_title.is_empty(), ERR_INVALID_PARAMETER, "The title of a device notification is empty. Nothing is shown.");

	const Way way = _get_way();
	if (way == WAY_NONE) {
		return ERR_UNAVAILABLE;
	}
	if (_get_permission_state(way) != PERMISSION_STATE_GRANTED) {
		return ERR_UNAUTHORIZED;
	}

	DeviceNotification notification;
	notification.id = p_id;
	notification.title = p_title;
	notification.text = p_text;
	if (way == WAY_PHONE) {
		return DisplayServer::get_singleton()->device_notification_show(notification);
	}
	if (way == WAY_EDITOR && !DisplayServer::get_singleton()->device_notification_is_supported()) {
		print_line(vformat("Device notification \"%s\" would come now.", p_id));
	} else {
		const Error error = _show_on_desktop(notification);
		if (error != OK) {
			return error;
		}
	}
	_erase_scheduled(p_id);
	return OK;
}

Error DeviceNotificationServer::schedule_notification(const String &p_id, const String &p_title, const String &p_text, const TimeSpan &p_delay) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), ERR_UNAVAILABLE, MAIN_THREAD_ERROR);
	ERR_FAIL_COND_V_MSG(p_id.is_empty(), ERR_INVALID_PARAMETER, "The id of a device notification is empty. Nothing is planned.");
	ERR_FAIL_COND_V_MSG(p_title.is_empty(), ERR_INVALID_PARAMETER, "The title of a device notification is empty. Nothing is planned.");
	ERR_FAIL_COND_V_MSG(p_delay <= TimeSpan(), ERR_INVALID_PARAMETER, vformat("The delay of \"%s\" must be longer than zero: %s. Nothing is planned.", p_id, p_delay.to_text()));

	const Way way = _get_way();
	if (way != WAY_PHONE && way != WAY_EDITOR) {
		return ERR_UNAVAILABLE;
	}
	if (_get_permission_state(way) != PERMISSION_STATE_GRANTED) {
		return ERR_UNAUTHORIZED;
	}

	_update_scheduled(way);
	int others = 0;
	for (const DeviceNotification &other : scheduled) {
		others += other.id != p_id ? 1 : 0;
	}
	ERR_FAIL_COND_V_MSG(others >= MAX_SCHEDULED_NOTIFICATIONS, ERR_LIMIT_REACHED, vformat("%d device notifications are planned already. \"%s\" is not planned.", others, p_id));

	DeviceNotification notification;
	notification.id = p_id;
	notification.title = p_title;
	notification.text = p_text;
	// Rounded up to a full second: never early.
	notification.unix_time = int64_t(Math::ceil(OS::get_singleton()->get_unix_time() + p_delay.get_total_seconds()));
	if (way == WAY_PHONE) {
		return DisplayServer::get_singleton()->device_notification_schedule(notification);
	}

	_erase_scheduled(p_id);
	scheduled.push_back(notification);
	String line = vformat("Device notification \"%s\" would come in %s.", p_id, p_delay.to_text());
	if (DisplayServer::get_singleton()->device_notification_is_supported() && _show_on_desktop(notification) == OK) {
		line += " It shows at once, because the game runs from the editor.";
	}
	print_line(line);
	return OK;
}

bool DeviceNotificationServer::cancel_notification(const String &p_id) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, MAIN_THREAD_ERROR);
	const Way way = _get_way();
	if (p_id.is_empty() || way == WAY_NONE) {
		return false;
	}
	if (way == WAY_PHONE) {
		return DisplayServer::get_singleton()->device_notification_cancel(p_id);
	}
	_hide_on_desktop(p_id);
	_update_scheduled(way);
	return _erase_scheduled(p_id);
}

void DeviceNotificationServer::cancel_all_notifications() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), MAIN_THREAD_ERROR);
	const Way way = _get_way();
	if (way == WAY_NONE) {
		return;
	}
	if (way == WAY_PHONE) {
		DisplayServer::get_singleton()->device_notification_cancel_all();
		return;
	}
	for (const DesktopNotification &notification : shown) {
		DisplayServer::get_singleton()->hide_toast_notification(notification.number);
	}
	shown.clear();
	scheduled.clear();
}

PackedStringArray DeviceNotificationServer::get_scheduled_ids() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), PackedStringArray(), MAIN_THREAD_ERROR);
	PackedStringArray ids;
	const Way way = _get_way();
	if (way == WAY_PHONE || way == WAY_EDITOR) {
		_update_scheduled(way);
		for (const DeviceNotification &notification : scheduled) {
			ids.push_back(notification.id);
		}
	}
	return ids;
}

String DeviceNotificationServer::get_last_opened_id() const {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), String(), MAIN_THREAD_ERROR);
	return last_opened_id;
}

void DeviceNotificationServer::post_notification_opened(const String &p_id) {
	if (Thread::is_main_thread() && !p_id.is_empty()) {
		last_opened_id = p_id; // The tap that started the game: `_ready()` of the main scene may ask for it.
	}
	callable_mp(this, &DeviceNotificationServer::_open_notification).call_deferred(p_id);
}

void DeviceNotificationServer::_open_notification(const String &p_id) {
	if (p_id.is_empty()) {
		return;
	}
	last_opened_id = p_id;

	RenderingServer *rendering_server = RenderingServer::get_singleton();
	if (first_frame_done || Engine::get_singleton()->get_process_frames() > 0 || rendering_server == nullptr) {
		emit_signal(SNAME("notification_opened"), p_id);
		return;
	}
	// The tap started the game: `_ready()` of the main scene comes first, so that it can connect.
	if (unreported_id.is_empty()) {
		rendering_server->connect(SNAME("frame_post_draw"), callable_mp(this, &DeviceNotificationServer::_report_first_opened), CONNECT_ONE_SHOT);
	}
	unreported_id = p_id;
}

void DeviceNotificationServer::_report_first_opened() {
	const String id = unreported_id;
	unreported_id = String();
	emit_signal(SNAME("notification_opened"), id);
}

void DeviceNotificationServer::set_run_from_editor(bool p_run_from_editor) {
	run_from_editor = p_run_from_editor;
}

void DeviceNotificationServer::set_first_frame_done(bool p_first_frame_done) {
	first_frame_done = p_first_frame_done;
}

void DeviceNotificationServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_supported"), &DeviceNotificationServer::is_supported);
	ClassDB::bind_method(D_METHOD("is_scheduling_supported"), &DeviceNotificationServer::is_scheduling_supported);
	ClassDB::bind_method(D_METHOD("get_permission_state"), &DeviceNotificationServer::get_permission_state);
	ClassDB::bind_method(D_METHOD("request_permission"), &DeviceNotificationServer::request_permission);
	ClassDB::bind_method(D_METHOD("show_notification", "id", "title", "text"), &DeviceNotificationServer::show_notification);
	ClassDB::bind_method(D_METHOD("schedule_notification", "id", "title", "text", "delay"), &DeviceNotificationServer::schedule_notification);
	ClassDB::bind_method(D_METHOD("cancel_notification", "id"), &DeviceNotificationServer::cancel_notification);
	ClassDB::bind_method(D_METHOD("cancel_all_notifications"), &DeviceNotificationServer::cancel_all_notifications);
	ClassDB::bind_method(D_METHOD("get_scheduled_ids"), &DeviceNotificationServer::get_scheduled_ids);
	ClassDB::bind_method(D_METHOD("get_last_opened_id"), &DeviceNotificationServer::get_last_opened_id);

	ADD_SIGNAL(MethodInfo("notification_opened", PropertyInfo(Variant::STRING, "id")));
	ADD_SIGNAL(MethodInfo("permission_answered", PropertyInfo(Variant::BOOL, "granted")));

	BIND_ENUM_CONSTANT(PERMISSION_STATE_NOT_ASKED);
	BIND_ENUM_CONSTANT(PERMISSION_STATE_GRANTED);
	BIND_ENUM_CONSTANT(PERMISSION_STATE_DENIED);

	BIND_CONSTANT(MAX_SCHEDULED_NOTIFICATIONS);
}

DeviceNotificationServer::DeviceNotificationServer() {
	if (singleton == nullptr) {
		singleton = this;
	}
}

DeviceNotificationServer::~DeviceNotificationServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
