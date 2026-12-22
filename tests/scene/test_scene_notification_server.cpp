/**************************************************************************/
/*  test_scene_notification_server.cpp                                    */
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

TEST_FORCE_LINK(test_scene_notification_server)

#include "core/object/class_db.h"
#include "core/os/thread.h"
#include "core/templates/hash_set.h"
#include "scene/main/scene_notification_server.h"
#include "tests/test_tools.h"

namespace TestSceneNotificationServer {

// Names stay registered for the whole test run, so every test uses names of its own.

TEST_CASE("[SceneNotificationServer] REQ-1: every name gets its own number") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	CHECK(SceneNotificationServer::FIRST_NOTIFICATION == 1000000000);

	const int night = server->register_notification("req1/village/night");
	const int rain = server->register_notification("req1/weather/rain");
	CHECK(night >= SceneNotificationServer::FIRST_NOTIFICATION);
	CHECK(rain >= SceneNotificationServer::FIRST_NOTIFICATION);
	CHECK(night != rain);
}

struct ErrorTexts {
	int count = 0;
	String last;
};

static void record_error_text(void *p_userdata, const char *, const char *, int, const char *, const char *p_message, bool, ErrorHandlerType) {
	ErrorTexts *texts = static_cast<ErrorTexts *>(p_userdata);
	texts->count++;
	texts->last = String::utf8(p_message);
}

TEST_CASE("[SceneNotificationServer] REQ-1: an empty name is an error") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	ErrorTexts errors;
	ErrorHandlerList handler;
	handler.errfunc = record_error_text;
	handler.userdata = &errors;
	add_error_handler(&handler);
	ERR_PRINT_OFF;
	const int number = server->register_notification(StringName());
	ERR_PRINT_ON;
	remove_error_handler(&handler);
	CHECK(number == -1);
	CHECK(errors.count == 1);
	CHECK(errors.last == "A notification needs a name, for example \"village/night\".");
	CHECK_FALSE(server->has_notification(StringName()));
}

TEST_CASE("[SceneNotificationServer] REQ-2: the same name gives the same number") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	const int lamp = server->register_notification("req2/village/night");
	server->register_notification("req2/other");
	const int shop = server->register_notification("req2/village/night");
	CHECK(lamp == shop);
}

#ifdef THREADS_ENABLED
static constexpr int SHARED_NAME_COUNT = 100;

struct Registration {
	StringName own_name;
	int shared_numbers[SHARED_NAME_COUNT] = {};
	int own_number = 0;
};

static void register_from_thread(void *p_userdata) {
	Registration *registration = static_cast<Registration *>(p_userdata);
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();
	for (int i = 0; i < SHARED_NAME_COUNT; i++) {
		registration->shared_numbers[i] = server->register_notification("req2/shared" + itos(i));
	}
	registration->own_number = server->register_notification(registration->own_name);
}

TEST_CASE("[SceneNotificationServer] REQ-2: threads get one number per name") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	Registration registrations[4];
	Thread threads[4];
	for (int i = 0; i < 4; i++) {
		registrations[i].own_name = "req2/own" + itos(i);
		threads[i].start(register_from_thread, &registrations[i]);
	}
	for (int i = 0; i < 4; i++) {
		threads[i].wait_to_finish();
	}

	HashSet<int> own_numbers;
	for (const Registration &registration : registrations) {
		CHECK(server->get_notification_name(registration.own_number) == registration.own_name);
		own_numbers.insert(registration.own_number);
	}
	CHECK(own_numbers.size() == 4);

	for (int i = 0; i < SHARED_NAME_COUNT; i++) {
		const StringName name = "req2/shared" + itos(i);
		const int number = server->register_notification(name);
		CHECK(server->get_notification_name(number) == name);
		for (const Registration &registration : registrations) {
			INFO(vformat("%s, %s", name, registration.own_name));
			CHECK(registration.shared_numbers[i] == number);
		}
	}
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneNotificationServer] REQ-3: no number is one of Godot's own") {
	LocalVector<StringName> classes;
	ClassDB::get_class_list(classes);

	int found = 0;
	for (const StringName &class_name : classes) {
		List<String> constants;
		ClassDB::get_integer_constant_list(class_name, &constants, true);
		for (const String &constant : constants) {
			if (constant.begins_with("NOTIFICATION_")) {
				found++;
				INFO(vformat("%s.%s", class_name, constant));
				CHECK(ClassDB::get_integer_constant(class_name, constant) < SceneNotificationServer::FIRST_NOTIFICATION);
			}
		}
	}
	CHECK(found > 0);
	CHECK(ClassDB::get_integer_constant("SceneNotificationServer", "FIRST_NOTIFICATION") == SceneNotificationServer::FIRST_NOTIFICATION);
}

TEST_CASE("[SceneNotificationServer] REQ-4: ask for a name and turn a number back") {
	SceneNotificationServer *server = SceneNotificationServer::get_singleton();

	ErrorDetector errors;
	CHECK_FALSE(server->has_notification("req4/village/night"));
	const int night = server->register_notification("req4/village/night");
	CHECK(server->has_notification("req4/village/night"));
	CHECK(server->get_notification_name(night) == StringName("req4/village/night"));

	CHECK_FALSE(server->has_notification("req4/unknown"));
	CHECK(server->get_notification_name(INT32_MIN) == StringName());
	CHECK(server->get_notification_name(-1) == StringName());
	CHECK(server->get_notification_name(41) == StringName());
	CHECK(server->get_notification_name(SceneNotificationServer::FIRST_NOTIFICATION - 1) == StringName());
	CHECK(server->get_notification_name(INT32_MAX) == StringName());
	CHECK_FALSE(errors.has_error);
}

} // namespace TestSceneNotificationServer
