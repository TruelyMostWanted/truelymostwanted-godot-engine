/**************************************************************************/
/*  device_notification_server.h                                          */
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

#include "core/math/time_span.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

// One message for the system.
struct DeviceNotification {
	String id; // The name the game chose, not empty.
	String title;
	String text;
	int64_t unix_time = 0; // When it shows, seconds since 1970 in UTC. 0: now.
};

// Shows messages of the phone or the desktop, now or later, also while the game is closed.
// The work is done by DisplayServer::device_notification_*() on phones and by DisplayServer::send_toast_notification()
// on the desktop. A game started from the editor plays a phone.
class DeviceNotificationServer : public Object {
	GDCLASS(DeviceNotificationServer, Object);

public:
	enum PermissionState {
		PERMISSION_STATE_NOT_ASKED,
		PERMISSION_STATE_GRANTED,
		PERMISSION_STATE_DENIED,
	};

	static constexpr int MAX_SCHEDULED_NOTIFICATIONS = 64;

private:
	// Who shows the messages.
	enum Way {
		WAY_NONE,
		WAY_PHONE, // The system shows, plans and asks.
		WAY_DESKTOP, // The system only shows.
		WAY_EDITOR, // A game started from the editor: plays a phone, shows at once.
	};

	// A message on the desktop, on the screen or in the notification center.
	struct DesktopNotification {
		String id;
		int32_t number = 0; // The one of DisplayServer::send_toast_notification().
	};

	static DeviceNotificationServer *singleton;

	mutable LocalVector<DeviceNotification> scheduled; // A copy of what the system has planned, the next one first.
	LocalVector<DesktopNotification> shown;
	String last_opened_id;
	String unreported_id; // A tap that waits for the end of the first frame.
	PermissionState editor_permission = PERMISSION_STATE_NOT_ASKED;
	bool waits_for_answer = false;
	bool first_frame_done = false; // Only set by the unit tests, a game asks Engine.
#ifdef TOOLS_ENABLED
	bool run_from_editor = true;
#else
	bool run_from_editor = false;
#endif

	Way _get_way() const;
	PermissionState _get_permission_state(Way p_way) const;
	void _update_scheduled(Way p_way) const;
	bool _erase_scheduled(const String &p_id);
	Error _show_on_desktop(const DeviceNotification &p_notification);
	void _hide_on_desktop(const String &p_id);

	void _desktop_event(int p_number, int p_status);
	void _answer_permission(bool p_granted);
	void _open_notification(const String &p_id);
	void _report_first_opened();

protected:
	static void _bind_methods();

public:
	static DeviceNotificationServer *get_singleton();

	bool is_supported() const;
	bool is_scheduling_supported() const;

	PermissionState get_permission_state() const;
	void request_permission();

	Error show_notification(const String &p_id, const String &p_title, const String &p_text);
	Error schedule_notification(const String &p_id, const String &p_title, const String &p_text, const TimeSpan &p_delay);
	bool cancel_notification(const String &p_id);
	void cancel_all_notifications();
	PackedStringArray get_scheduled_ids() const;

	String get_last_opened_id() const;

	// Called by the platform, from any thread: the player tapped a message, the player answered the question.
	void post_notification_opened(const String &p_id);
	void post_permission_answer(bool p_granted);

	// For the unit tests: `false` behaves like an exported game.
	void set_run_from_editor(bool p_run_from_editor);
	// For the unit tests: `true` behaves like a game that already runs.
	void set_first_frame_done(bool p_first_frame_done);

	DeviceNotificationServer();
	~DeviceNotificationServer();
};

VARIANT_ENUM_CAST(DeviceNotificationServer::PermissionState);
