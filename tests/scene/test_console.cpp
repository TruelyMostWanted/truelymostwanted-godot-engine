/**************************************************************************/
/*  test_console.cpp                                                      */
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

TEST_FORCE_LINK(test_console)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/console_server.h"
#include "scene/gui/console.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

namespace TestConsole {

static String _say(const String &p_text) {
	return "said " + p_text;
}

static void _noop() {}

static int opened_count = 0;
static int closed_count = 0;

static void _on_opened() {
	opened_count++;
}

static void _on_closed() {
	closed_count++;
}

static void _set_availability(ConsoleServer::Availability p_availability) {
	ProjectSettings::get_singleton()->set_setting(ConsoleServer::SETTING_AVAILABILITY, p_availability);
}

static void _press_key(Console *p_console, Key p_key) {
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(p_key);
	key->set_pressed(true);
	p_console->get_input_edit()->emit_signal(SceneStringName(gui_input), key);
}

static void _touch(Window *p_root, int p_index, bool p_pressed) {
	Ref<InputEventScreenTouch> touch;
	touch.instantiate();
	touch->set_index(p_index);
	touch->set_pressed(p_pressed);
	p_root->push_input(touch);
}

static Console *_make_console() {
	_set_availability(ConsoleServer::AVAILABILITY_ALWAYS);
	Console *console = memnew(Console);
	console->set_size(Size2(400, 300));
	SceneTree::get_singleton()->get_root()->add_child(console);
	return console;
}

static void _free_console(Console *p_console) {
	memdelete(p_console);
	_set_availability(ConsoleServer::AVAILABILITY_DEBUG_ONLY);
}

TEST_CASE("[SceneTree][Console] Starts closed, opens and closes with signals and focus") {
	Console *console = _make_console();
	CHECK_FALSE(console->is_open());
	CHECK_FALSE(console->is_visible());

	opened_count = 0;
	closed_count = 0;
	console->connect("opened", callable_mp_static(&_on_opened));
	console->connect("closed", callable_mp_static(&_on_closed));

	console->open();
	CHECK(console->is_open());
	CHECK(console->get_input_edit()->has_focus());
	CHECK(opened_count == 1);

	console->toggle();
	CHECK_FALSE(console->is_open());
	CHECK_FALSE(console->get_input_edit()->has_focus());
	CHECK(closed_count == 1);

	console->toggle();
	CHECK(console->is_open());
	_press_key(console, Key::ESCAPE);
	CHECK_FALSE(console->is_open());
	CHECK(closed_count == 2);
	_free_console(console);
}

TEST_CASE("[SceneTree][Console] Runs a line and shows the command and the result") {
	ConsoleServer *server = ConsoleServer::get_singleton();
	CHECK(server->add_command("say", callable_mp_static(&_say), "Say something") == OK);
	Console *console = _make_console();
	console->open();

	console->get_input_edit()->set_text("say hi");
	console->get_input_edit()->emit_signal("text_submitted", "say hi");
	const String text = console->get_log()->get_parsed_text();
	CHECK(text.contains("> say hi"));
	CHECK(text.contains("said hi"));
	CHECK(console->get_input_edit()->get_text().is_empty());
	CHECK(console->get_input_edit()->has_focus());

	CHECK(console->submit("nope")->get_error() == ERR_DOES_NOT_EXIST);
	const String after = console->get_log()->get_parsed_text();
	CHECK(after.contains("> nope"));
	CHECK(after.length() > text.length() + 6);

	console->clear();
	CHECK(console->get_log()->get_parsed_text().is_empty());
	_free_console(console);
	server->remove_command("say");
}

TEST_CASE("[SceneTree][Console] Up and Down walk the history and keep the draft") {
	ConsoleServer *server = ConsoleServer::get_singleton();
	server->clear_history();
	CHECK(server->add_command("say", callable_mp_static(&_say)) == OK);
	Console *console = _make_console();
	console->open();
	LineEdit *input = console->get_input_edit();

	console->submit("say one");
	console->submit("say two");
	input->set_text("dra");

	_press_key(console, Key::UP);
	CHECK(input->get_text() == "say two");
	_press_key(console, Key::UP);
	CHECK(input->get_text() == "say one");
	_press_key(console, Key::UP);
	CHECK(input->get_text() == "say one");
	_press_key(console, Key::DOWN);
	CHECK(input->get_text() == "say two");
	_press_key(console, Key::DOWN);
	CHECK(input->get_text() == "dra");
	_press_key(console, Key::DOWN);
	CHECK(input->get_text() == "dra");
	_free_console(console);
	server->remove_command("say");
	server->clear_history();
}

TEST_CASE("[SceneTree][Console] Tab completes, lists candidates and cycles on repeat") {
	ConsoleServer *server = ConsoleServer::get_singleton();
	CHECK(server->add_command("tele_a", callable_mp_static(&_noop)) == OK);
	CHECK(server->add_command("tele_b", callable_mp_static(&_noop)) == OK);
	CHECK(server->add_command("other", callable_mp_static(&_noop)) == OK);
	Console *console = _make_console();
	console->open();
	LineEdit *input = console->get_input_edit();

	input->set_text("ot");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "other ");

	input->set_text("te");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "tele_");
	CHECK(console->get_log()->get_parsed_text().contains("tele_a  tele_b"));
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "tele_a");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "tele_b");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "tele_a");

	input->set_text("zzz");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "zzz");
	_free_console(console);
	server->remove_command("tele_a");
	server->remove_command("tele_b");
	server->remove_command("other");
}

TEST_CASE("[SceneTree][Console] max_lines drops the oldest lines") {
	Console *console = _make_console();
	CHECK(console->get_max_lines() == 500);
	console->set_max_lines(5);
	console->open();
	for (int i = 0; i < 20; i++) {
		console->submit(vformat("unknown%d", i));
	}
	const String text = console->get_log()->get_parsed_text();
	CHECK(console->get_log()->get_paragraph_count() <= 5);
	CHECK(text.contains("unknown19"));
	CHECK_FALSE(text.contains("> unknown0\n"));
	CHECK(console->get_max_lines() == 5);
	_free_console(console);
}

TEST_CASE("[SceneTree][Console] Stays hidden when the console server is unavailable") {
	_set_availability(ConsoleServer::AVAILABILITY_NEVER);
	Console *console = memnew(Console);
	SceneTree::get_singleton()->get_root()->add_child(console);
	CHECK_FALSE(console->is_visible());
	console->open();
	CHECK_FALSE(console->is_open());
	CHECK_FALSE(console->is_visible());
	console->show();
	CHECK_FALSE(console->is_visible());
	CHECK(console->submit("anything")->get_error() == ERR_UNAVAILABLE);
	CHECK(console->get_log()->get_parsed_text().is_empty());
	_free_console(console);
}

TEST_CASE("[SceneTree][Console] The open action and the three-finger tap toggle the console") {
	InputMap *map = InputMap::get_singleton();
	map->add_action("test_console_toggle");
	Ref<InputEventKey> shortcut;
	shortcut.instantiate();
	shortcut->set_keycode(Key::QUOTELEFT);
	map->action_add_event("test_console_toggle", shortcut);

	Console *console = _make_console();
	console->set_open_action("test_console_toggle");
	Window *root = SceneTree::get_singleton()->get_root();

	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(Key::QUOTELEFT);
	key->set_pressed(true);
	root->push_input(key);
	CHECK(console->is_open());
	root->push_input(key);
	CHECK_FALSE(console->is_open());

	// Without a touchscreen a closed console ignores touches.
	CHECK_FALSE(DisplayServer::get_singleton()->is_touchscreen_available());
	for (int i = 0; i < 3; i++) {
		_touch(root, i, true);
	}
	for (int i = 0; i < 3; i++) {
		_touch(root, i, false);
	}
	CHECK_FALSE(console->is_open());

	Input::get_singleton()->set_emulate_touch_from_mouse(true);
	for (int i = 0; i < 3; i++) {
		_touch(root, i, true);
	}
	CHECK_FALSE(console->is_open());
	for (int i = 0; i < 3; i++) {
		_touch(root, i, false);
	}
	CHECK(console->is_open());

	console->close();
	console->set_touch_open_enabled(false);
	for (int i = 0; i < 3; i++) {
		_touch(root, i, true);
	}
	for (int i = 0; i < 3; i++) {
		_touch(root, i, false);
	}
	CHECK_FALSE(console->is_open());

	// Closed, no shortcut, no tap: the console receives no input events at all.
	console->set_open_action(StringName());
	CHECK_FALSE(console->is_processing_input());
	console->open();
	CHECK_FALSE(console->is_processing_input());
	console->close();

	Input::get_singleton()->set_emulate_touch_from_mouse(false);
	_free_console(console);
	map->erase_action("test_console_toggle");
}

} // namespace TestConsole
