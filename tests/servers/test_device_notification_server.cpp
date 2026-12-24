/**************************************************************************/
/*  test_device_notification_server.cpp                                   */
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

TEST_FORCE_LINK(test_device_notification_server)

#include "core/config/engine.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "servers/device_notification/device_notification_server.h"
#include "servers/rendering/rendering_server.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"

namespace TestDeviceNotificationServer {

// A fresh server in front of the mocked device, and the lines it prints.
struct Device {
	DisplayServerMock *screen = nullptr;
	DeviceNotificationServer *server = nullptr;
	PackedStringArray output;
	PrintHandlerList print_handler;

	static void _print(void *p_self, const String &p_string, bool p_error, bool p_rich) {
		if (!p_error) {
			static_cast<Device *>(p_self)->output.push_back(p_string);
		}
	}

	// An exported game, unless `p_run_from_editor`.
	Device(DisplayServerMock::NotificationDevice p_device, bool p_run_from_editor = false) {
		screen = static_cast<DisplayServerMock *>(DisplayServer::get_singleton());
		screen->reset_notification_device(p_device);
		server = memnew(DeviceNotificationServer);
		server->set_run_from_editor(p_run_from_editor);
		SIGNAL_WATCH(server, "permission_answered");
		SIGNAL_WATCH(server, "notification_opened");
		print_handler.printfunc = _print;
		print_handler.userdata = this;
		add_print_handler(&print_handler);
	}

	~Device() {
		remove_print_handler(&print_handler);
		SIGNAL_UNWATCH(server, "permission_answered");
		SIGNAL_UNWATCH(server, "notification_opened");
		memdelete(server);
		screen->reset_notification_device(DisplayServerMock::NOTIFICATION_DEVICE_NONE);
	}

	void allow() {
		screen->notification_permission = DeviceNotificationServer::PERMISSION_STATE_GRANTED;
	}

	Error plan(const String &p_id, double p_hours = 4.0) {
		return server->schedule_notification(p_id, "Your carrots are ripe", "12 plants are waiting.", TimeSpan::from_hours(p_hours));
	}
};

static void flush() {
	MessageQueue::get_singleton()->flush();
}

static PackedStringArray ids(const String &p_first = String(), const String &p_second = String()) {
	PackedStringArray list;
	if (!p_first.is_empty()) {
		list.push_back(p_first);
	}
	if (!p_second.is_empty()) {
		list.push_back(p_second);
	}
	return list;
}

TEST_CASE("[DeviceNotificationServer] The singleton is registered") {
	REQUIRE(DeviceNotificationServer::get_singleton() != nullptr);
	CHECK(Engine::get_singleton()->get_singleton_object("DeviceNotificationServer") == DeviceNotificationServer::get_singleton());
	CHECK(DeviceNotificationServer::MAX_SCHEDULED_NOTIFICATIONS == 64);
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-1 A message shows now, on a phone and on the desktop") {
	SUBCASE("Phone") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		device.allow();
		CHECK(device.server->show_notification("farm/market", "The market opens", "Sell your carrots.") == OK);
		REQUIRE(device.screen->phone_shown.size() == 1);
		CHECK(device.screen->phone_shown[0].id == "farm/market");
		CHECK(device.screen->phone_shown[0].title == "The market opens");
		CHECK(device.screen->phone_shown[0].text == "Sell your carrots.");
	}
	SUBCASE("Desktop") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		device.allow();
		CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
		REQUIRE(device.screen->desktop_toasts.size() == 1);
		CHECK(device.screen->desktop_toasts[0].title == "The market opens");
		CHECK(device.screen->desktop_toasts[0].text.is_empty());
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-2 A message is planned for later") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();
	const double before = OS::get_singleton()->get_unix_time();
	CHECK(device.plan("farm/carrots", 4.0) == OK);
	const double after = OS::get_singleton()->get_unix_time();
	REQUIRE(device.screen->phone_scheduled.size() == 1);
	const DeviceNotification &planned = device.screen->phone_scheduled[0];
	CHECK(planned.id == "farm/carrots");
	CHECK(planned.title == "Your carrots are ripe");
	CHECK(planned.text == "12 plants are waiting.");
	CHECK_MESSAGE(double(planned.unix_time) >= before + 4 * 3600, "It is never early.");
	CHECK(double(planned.unix_time) < after + 4 * 3600 + 1);
	CHECK(device.screen->phone_shown.is_empty());
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-5 The same name replaces the message") {
	SUBCASE("Planned") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		device.allow();
		CHECK(device.plan("farm/carrots", 4.0) == OK);
		CHECK(device.server->schedule_notification("farm/carrots", "New", "", TimeSpan::from_hours(1)) == OK);
		REQUIRE(device.screen->phone_scheduled.size() == 1);
		CHECK(device.screen->phone_scheduled[0].title == "New");
		CHECK(device.server->get_scheduled_ids() == ids("farm/carrots"));
	}
	SUBCASE("Shown on the desktop") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		device.allow();
		CHECK(device.server->show_notification("farm/market", "Old", "") == OK);
		CHECK(device.server->show_notification("farm/market", "New", "") == OK);
		REQUIRE(device.screen->desktop_toasts.size() == 1);
		CHECK(device.screen->desktop_toasts[0].title == "New");
	}
	SUBCASE("Planned in a run from the editor, then shown now") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_NONE, true);
		device.server->request_permission();
		flush();
		CHECK(device.plan("farm/carrots") == OK);
		CHECK(device.plan("farm/carrots", 1.0) == OK);
		CHECK(device.server->get_scheduled_ids() == ids("farm/carrots"));
		CHECK(device.server->show_notification("farm/carrots", "Now", "") == OK);
		CHECK(device.server->get_scheduled_ids().is_empty());
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-6 Messages are taken back") {
	SUBCASE("Phone, also what another run of the game has planned") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		device.allow();
		DeviceNotification earlier;
		earlier.id = "farm/cow";
		earlier.title = "The cow is hungry";
		earlier.unix_time = int64_t(OS::get_singleton()->get_unix_time()) + 7200;
		device.screen->phone_scheduled.push_back(earlier);
		CHECK(device.plan("farm/carrots") == OK);

		CHECK(device.server->cancel_notification("farm/cow"));
		CHECK_FALSE(device.server->cancel_notification("farm/cow"));
		CHECK_FALSE(device.server->cancel_notification("farm/unknown"));
		CHECK_FALSE(device.server->cancel_notification(""));
		CHECK(device.server->get_scheduled_ids() == ids("farm/carrots"));

		CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
		device.server->cancel_all_notifications();
		CHECK(device.screen->phone_scheduled.is_empty());
		CHECK(device.screen->phone_shown.is_empty());
	}
	SUBCASE("Desktop: a shown one is removed, it was not planned") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		device.allow();
		CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
		CHECK(device.server->show_notification("farm/cow", "The cow is hungry", "") == OK);
		CHECK_FALSE(device.server->cancel_notification("farm/market"));
		REQUIRE(device.screen->desktop_toasts.size() == 1);
		CHECK(device.screen->desktop_toasts[0].title == "The cow is hungry");
		device.server->cancel_all_notifications();
		CHECK(device.screen->desktop_toasts.is_empty());
	}
	SUBCASE("Run from the editor") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP, true);
		device.server->request_permission();
		flush();
		CHECK(device.plan("farm/carrots") == OK);
		CHECK(device.server->cancel_notification("farm/carrots"));
		CHECK_FALSE(device.server->cancel_notification("farm/carrots"));
		CHECK(device.screen->desktop_toasts.is_empty());
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-7 The planned messages are listed, the next one first") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();
	CHECK(device.server->get_scheduled_ids().is_empty());
	CHECK(device.plan("farm/cow", 6.0) == OK);
	CHECK(device.plan("farm/carrots", 4.0) == OK);
	CHECK(device.server->get_scheduled_ids() == ids("farm/carrots", "farm/cow"));

	// A message leaves the list when its time is over. If the phone is late with it, it can still be taken back.
	device.screen->phone_scheduled[1].unix_time = int64_t(OS::get_singleton()->get_unix_time()) - 60;
	CHECK(device.server->get_scheduled_ids() == ids("farm/cow"));
	CHECK(device.server->cancel_notification("farm/carrots"));
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-8 The player is asked once, the answer comes once") {
	SUBCASE("Phone") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		CHECK_MESSAGE(device.screen->notification_questions == 0, "Never by itself.");
		device.server->request_permission();
		device.server->request_permission();
		CHECK(device.screen->notification_questions == 1);
		flush();
		SIGNAL_CHECK_FALSE("permission_answered");

		device.server->post_permission_answer(false);
		device.server->post_permission_answer(false);
		SIGNAL_CHECK_FALSE("permission_answered");
		flush();
		SIGNAL_CHECK("permission_answered", { { false } });

		device.server->request_permission();
		CHECK(device.screen->notification_questions == 2);
		device.server->post_permission_answer(true);
		flush();
		SIGNAL_CHECK("permission_answered", { { true } });
	}
	SUBCASE("Desktop: nobody has to be asked") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		device.allow();
		device.server->request_permission();
		SIGNAL_CHECK_FALSE("permission_answered");
		flush();
		SIGNAL_CHECK("permission_answered", { { true } });
		CHECK(device.screen->notification_questions == 0);
	}
	SUBCASE("Not supported: the answer is no") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_NONE);
		device.server->request_permission();
		SIGNAL_CHECK_FALSE("permission_answered");
		flush();
		SIGNAL_CHECK("permission_answered", { { false } });
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-9 The permission is read without asking") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED);
	device.allow();
	CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_GRANTED);
	device.screen->notification_permission = DeviceNotificationServer::PERMISSION_STATE_DENIED;
	CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_DENIED);
	CHECK(device.screen->notification_questions == 0);

	device.allow();
	device.screen->notification_device = DisplayServerMock::NOTIFICATION_DEVICE_NONE;
	CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_DENIED);
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-10 Without the permission nothing breaks, the first reason counts") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	CHECK(device.plan("farm/carrots") == ERR_UNAUTHORIZED);
	CHECK(device.server->show_notification("farm/market", "The market opens", "") == ERR_UNAUTHORIZED);
	device.screen->notification_permission = DeviceNotificationServer::PERMISSION_STATE_DENIED;
	CHECK(device.plan("farm/carrots") == ERR_UNAUTHORIZED);
	CHECK(device.screen->phone_scheduled.is_empty());
	CHECK(device.screen->phone_shown.is_empty());

	device.screen->notification_device = DisplayServerMock::NOTIFICATION_DEVICE_NONE;
	CHECK(device.plan("farm/carrots") == ERR_UNAVAILABLE);
	ERR_PRINT_OFF;
	CHECK(device.plan("") == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-11 The script hears which message was tapped") {
	SUBCASE("Before the end of the first frame the tap waits") {
		REQUIRE(Engine::get_singleton()->get_process_frames() == 0);
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		CHECK(device.server->get_last_opened_id().is_empty());
		device.server->post_notification_opened("farm/carrots");
		flush();
		SIGNAL_CHECK_FALSE("notification_opened");
		CHECK(device.server->get_last_opened_id() == "farm/carrots");

		RenderingServer::get_singleton()->emit_signal("frame_post_draw");
		SIGNAL_CHECK("notification_opened", { { "farm/carrots" } });
		RenderingServer::get_singleton()->emit_signal("frame_post_draw");
		SIGNAL_CHECK_FALSE("notification_opened");
	}
	SUBCASE("In a running game it comes at once") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		device.server->set_first_frame_done(true);
		device.server->post_notification_opened("farm/carrots");
		SIGNAL_CHECK_FALSE("notification_opened");
		flush();
		SIGNAL_CHECK("notification_opened", { { "farm/carrots" } });
		CHECK(device.server->get_last_opened_id() == "farm/carrots");
		RenderingServer::get_singleton()->emit_signal("frame_post_draw");
		SIGNAL_CHECK_FALSE("notification_opened");
	}
	SUBCASE("Desktop: the number leads back to the name") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		device.allow();
		CHECK(device.server->show_notification("farm/cow", "The cow is hungry", "") == OK);
		CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
		REQUIRE(device.screen->desktop_toasts.size() == 2);
		device.screen->desktop_toasts[0].callback.call(device.screen->desktop_toasts[0].number, DisplayServerEnums::NOTIFICATION_DISMISSED);
		CHECK(device.server->get_last_opened_id().is_empty());
		device.screen->desktop_toasts[1].callback.call(device.screen->desktop_toasts[1].number, DisplayServerEnums::NOTIFICATION_ACTIVATED);
		RenderingServer::get_singleton()->emit_signal("frame_post_draw");
		SIGNAL_CHECK("notification_opened", { { "farm/market" } });
		CHECK(device.server->get_last_opened_id() == "farm/market");
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] A message in the notification center of the desktop is not forgotten") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
	device.allow();
	device.server->set_first_frame_done(true);
	CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
	REQUIRE(device.screen->desktop_toasts.size() == 1);
	// Its time on the screen is over.
	const DisplayServerMock::DesktopToast toast = device.screen->desktop_toasts[0];
	toast.callback.call(toast.number, DisplayServerEnums::NOTIFICATION_DISMISSED);
	SIGNAL_CHECK_FALSE("notification_opened");

	SUBCASE("REQ-11 The tap is heard, once") {
		toast.callback.call(toast.number, DisplayServerEnums::NOTIFICATION_ACTIVATED);
		SIGNAL_CHECK("notification_opened", { { "farm/market" } });
		toast.callback.call(toast.number, DisplayServerEnums::NOTIFICATION_ACTIVATED);
		SIGNAL_CHECK_FALSE("notification_opened");
	}
	SUBCASE("REQ-5 The same name replaces it") {
		CHECK(device.server->show_notification("farm/market", "The market closes", "") == OK);
		REQUIRE(device.screen->desktop_toasts.size() == 1);
		CHECK(device.screen->desktop_toasts[0].title == "The market closes");
	}
	SUBCASE("REQ-6 It is taken back by its name") {
		device.server->cancel_notification("farm/market");
		CHECK(device.screen->desktop_toasts.is_empty());
	}
	SUBCASE("REQ-6 It is taken back with all") {
		device.server->cancel_all_notifications();
		CHECK(device.screen->desktop_toasts.is_empty());
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-13 The script asks what the device can do") {
	SUBCASE("Phone") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
		CHECK(device.server->is_supported());
		CHECK(device.server->is_scheduling_supported());
	}
	SUBCASE("Desktop") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
		CHECK(device.server->is_supported());
		CHECK_FALSE(device.server->is_scheduling_supported());
	}
	SUBCASE("Nothing") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_NONE);
		CHECK_FALSE(device.server->is_supported());
		CHECK_FALSE(device.server->is_scheduling_supported());
	}
	SUBCASE("Run from the editor") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_NONE, true);
		CHECK(device.server->is_supported());
		CHECK(device.server->is_scheduling_supported());
	}
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-14 An exported game on the desktop cannot plan") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP);
	device.allow();
	CHECK(device.plan("farm/carrots") == ERR_UNAVAILABLE);
	CHECK(device.server->get_scheduled_ids().is_empty());
	CHECK(device.screen->desktop_toasts.is_empty());
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-15 Wrong input is an error and changes nothing") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();
	CHECK(device.plan("farm/carrots") == OK);
	ERR_PRINT_OFF;
	CHECK(device.server->schedule_notification("", "Title", "", TimeSpan::from_hours(1)) == ERR_INVALID_PARAMETER);
	CHECK(device.server->schedule_notification("farm/carrots", "", "", TimeSpan::from_hours(1)) == ERR_INVALID_PARAMETER);
	CHECK(device.server->schedule_notification("farm/carrots", "Title", "", TimeSpan()) == ERR_INVALID_PARAMETER);
	CHECK(device.server->schedule_notification("farm/carrots", "Title", "", TimeSpan::from_minutes(-10)) == ERR_INVALID_PARAMETER);
	CHECK(device.server->show_notification("", "Title", "") == ERR_INVALID_PARAMETER);
	CHECK(device.server->show_notification("farm/carrots", "", "") == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	REQUIRE(device.screen->phone_scheduled.size() == 1);
	CHECK(device.screen->phone_scheduled[0].title == "Your carrots are ripe");
	CHECK(device.screen->phone_shown.is_empty());
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-16 Up to 64 messages are planned") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();
	for (int i = 1; i <= 64; i++) {
		CHECK(device.plan(vformat("farm/plant_%d", i), i) == OK);
	}
	ERR_PRINT_OFF;
	CHECK(device.plan("farm/plant_65") == ERR_LIMIT_REACHED);
	ERR_PRINT_ON;
	CHECK(device.server->get_scheduled_ids().size() == 64);
	CHECK_FALSE(device.server->get_scheduled_ids().has("farm/plant_65"));

	// Replacing one, or a free place, works.
	CHECK(device.plan("farm/plant_64") == OK);
	CHECK(device.server->cancel_notification("farm/plant_1"));
	CHECK(device.plan("farm/plant_65") == OK);
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-17 A game started from the editor plays a phone") {
	SUBCASE("Where the system shows messages") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_DESKTOP, true);
		CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_NOT_ASKED);
		CHECK(device.plan("farm/carrots") == ERR_UNAUTHORIZED);
		device.server->request_permission();
		flush();
		SIGNAL_CHECK("permission_answered", { { true } });
		CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_GRANTED);

		CHECK(device.plan("farm/carrots") == OK);
		REQUIRE(device.screen->desktop_toasts.size() == 1);
		CHECK(device.screen->desktop_toasts[0].title == "Your carrots are ripe");
		CHECK(device.output.has("Device notification \"farm/carrots\" would come in 04:00:00. It shows at once, because the game runs from the editor."));
		CHECK(device.server->get_scheduled_ids() == ids("farm/carrots"));
	}
	SUBCASE("Where it does not") {
		Device device(DisplayServerMock::NOTIFICATION_DEVICE_NONE, true);
		device.server->request_permission();
		flush();
		CHECK(device.plan("farm/carrots") == OK);
		CHECK(device.output.has("Device notification \"farm/carrots\" would come in 04:00:00."));
		CHECK(device.server->show_notification("farm/market", "The market opens", "") == OK);
		CHECK(device.output.has("Device notification \"farm/market\" would come now."));
	}
}

#ifdef THREADS_ENABLED
struct ThreadResult {
	DeviceNotificationServer *server = nullptr;
	Error scheduled = OK;
	Error shown = OK;
};

static void call_from_thread(void *p_result) {
	ThreadResult *result = static_cast<ThreadResult *>(p_result);
	result->scheduled = result->server->schedule_notification("farm/carrots", "Title", "", TimeSpan::from_hours(1));
	result->shown = result->server->show_notification("farm/carrots", "Title", "");
	result->server->request_permission();
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-18 The editor and another thread send nothing") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();

#ifdef TOOLS_ENABLED
	SUBCASE("Editor") {
		const bool editor_hint = Engine::get_singleton()->is_editor_hint();
		Engine::get_singleton()->set_editor_hint(true);
		CHECK_FALSE(device.server->is_supported());
		CHECK(device.plan("farm/carrots") == ERR_UNAVAILABLE);
		CHECK(device.server->show_notification("farm/market", "The market opens", "") == ERR_UNAVAILABLE);
		device.server->request_permission();
		Engine::get_singleton()->set_editor_hint(editor_hint);
	}
#endif // TOOLS_ENABLED
#ifdef THREADS_ENABLED
	SUBCASE("Another thread") {
		ThreadResult result;
		result.server = device.server;
		ERR_PRINT_OFF;
		Thread thread;
		thread.start(call_from_thread, &result);
		thread.wait_to_finish();
		ERR_PRINT_ON;
		CHECK(result.scheduled == ERR_UNAVAILABLE);
		CHECK(result.shown == ERR_UNAVAILABLE);
	}
#endif // THREADS_ENABLED

	CHECK(device.screen->notification_questions == 0);
	CHECK(device.screen->phone_scheduled.is_empty());
	CHECK(device.screen->phone_shown.is_empty());
}

TEST_CASE("[SceneTree][DeviceNotificationServer] REQ-18 A headless game sends nothing") {
	Device device(DisplayServerMock::NOTIFICATION_DEVICE_PHONE);
	device.allow();
	CHECK(device.server->is_supported());
	device.screen->plays_headless = true;
	CHECK_FALSE(device.server->is_supported());
	CHECK_FALSE(device.server->is_scheduling_supported());
	CHECK(device.server->get_permission_state() == DeviceNotificationServer::PERMISSION_STATE_DENIED);
	CHECK(device.plan("farm/carrots") == ERR_UNAVAILABLE);
	CHECK(device.server->show_notification("farm/market", "The market opens", "") == ERR_UNAVAILABLE);
	device.server->request_permission();
	flush();
	SIGNAL_CHECK("permission_answered", { { false } });
	CHECK(device.screen->notification_questions == 0);
	CHECK(device.screen->phone_scheduled.is_empty());
	CHECK(device.screen->phone_shown.is_empty());
}

TEST_CASE("[DeviceNotificationServer] REQ-18 Without a window nothing is supported") {
	// No display server in this test, as good as no window.
	DeviceNotificationServer *server = DeviceNotificationServer::get_singleton();
	REQUIRE(server != nullptr);
	REQUIRE(DisplayServer::get_singleton() == nullptr);
	CHECK_FALSE(server->is_supported());
	CHECK(server->show_notification("farm/market", "The market opens", "") == ERR_UNAVAILABLE);
	CHECK_FALSE(server->cancel_notification("farm/market"));
	server->cancel_all_notifications();
}

} // namespace TestDeviceNotificationServer
