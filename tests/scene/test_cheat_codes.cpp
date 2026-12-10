/**************************************************************************/
/*  test_cheat_codes.cpp                                                  */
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

TEST_FORCE_LINK(test_cheat_codes)

#include "core/config/project_settings.h"
#include "core/input/cheat_code.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/command_server.h"
#include "core/os/os.h"
#include "scene/gui/command_console.h"
#include "scene/gui/command_line.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"

namespace TestCheatCodes {

static constexpr uint64_t SECOND = 1000000;

static int hit_count = 0;
static int matched_count = 0;
static Ref<CheatCode> last_code;
static Ref<CommandResult> last_result;

static String _hit(const Dictionary &p_arguments) {
	hit_count++;
	return "hit";
}

static void _on_matched(const Ref<CheatCode> &p_code, const Ref<CommandResult> &p_result) {
	matched_count++;
	last_code = p_code;
	last_result = p_result;
}

static Ref<InputEventKey> _key(Key p_key, bool p_pressed = true, bool p_ctrl = false) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode(p_key);
	event->set_pressed(p_pressed);
	event->set_ctrl_pressed(p_ctrl);
	return event;
}

static Ref<InputEventJoypadButton> _joy_button(JoyButton p_button, bool p_pressed = true) {
	Ref<InputEventJoypadButton> event;
	event.instantiate();
	event->set_button_index(p_button);
	event->set_pressed(p_pressed);
	return event;
}

static Ref<InputEventJoypadMotion> _joy_motion(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> event;
	event.instantiate();
	event->set_axis(p_axis);
	event->set_axis_value(p_value);
	return event;
}

static Ref<InputEventMouseButton> _mouse(MouseButton p_button, bool p_pressed = true) {
	Ref<InputEventMouseButton> event;
	event.instantiate();
	event->set_button_index(p_button);
	event->set_pressed(p_pressed);
	return event;
}

static Ref<CheatStep> _step(const Ref<InputEventKey> &p_key, const Ref<InputEventJoypadButton> &p_joypad_button = Ref<InputEventJoypadButton>()) {
	Ref<CheatStep> step;
	step.instantiate();
	step->set_key(p_key);
	step->set_joypad_button(p_joypad_button);
	return step;
}

static Ref<CheatCode> _code(const String &p_name, const Vector<Key> &p_keys, const String &p_line = "/hit") {
	Ref<CheatCode> code;
	code.instantiate();
	code->set_code_name(p_name);
	TypedArray<CheatStep> steps;
	for (Key key : p_keys) {
		steps.push_back(_step(_key(key)));
	}
	code->set_steps(steps);
	code->set_command_line(p_line);
	return code;
}

// Feeds a press (and its release) to the matcher at p_usec.
static bool _tap(const Ref<InputEvent> &p_event, uint64_t p_usec) {
	CommandServer *server = CommandServer::get_singleton();
	bool matched = server->process_cheat_input(p_event, p_usec);
	Ref<InputEvent> release = p_event->duplicate();
	if (Object::cast_to<InputEventJoypadMotion>(release.ptr())) {
		Object::cast_to<InputEventJoypadMotion>(release.ptr())->set_axis_value(0);
	} else if (Object::cast_to<InputEventKey>(release.ptr())) {
		Object::cast_to<InputEventKey>(release.ptr())->set_pressed(false);
	} else if (Object::cast_to<InputEventMouseButton>(release.ptr())) {
		Object::cast_to<InputEventMouseButton>(release.ptr())->set_pressed(false);
	} else if (Object::cast_to<InputEventJoypadButton>(release.ptr())) {
		Object::cast_to<InputEventJoypadButton>(release.ptr())->set_pressed(false);
	}
	matched = server->process_cheat_input(release, p_usec) || matched;
	return matched;
}

static int _type(const Vector<Key> &p_keys, uint64_t p_start = SECOND, uint64_t p_gap = SECOND / 10) {
	int matches = 0;
	uint64_t usec = p_start;
	for (Key key : p_keys) {
		matches += _tap(_key(key), usec) ? 1 : 0;
		usec += p_gap;
	}
	return matches;
}

// /hit (API) and /secret (CHEAT), both call test/cheat_hit.
struct Fixture {
	Ref<Commands> commands;
	LocalVector<Ref<CheatCode>> codes;
	int callable_id = 0;
	BitField<Command::CommandKind> kinds;

	Fixture() {
		CommandServer *server = CommandServer::get_singleton();
		kinds = server->get_enabled_kinds();
		callable_id = CallableServer::get_singleton()->register_callable("test/cheat_hit", callable_mp_static(&_hit));
		TypedArray<Command> list;
		for (const String &domain : { String("hit"), String("secret") }) {
			Ref<Command> command;
			command.instantiate();
			command->set_domain(domain);
			command->set_call_name("test/cheat_hit");
			command->set_kind(domain == "hit" ? Command::KIND_API : Command::KIND_CHEAT);
			list.push_back(command);
		}
		commands.instantiate();
		commands->set_entries(list);
		server->add_commands(commands);
		server->connect("cheat_code_matched", callable_mp_static(&_on_matched));
		hit_count = 0;
		matched_count = 0;
		last_code.unref();
		last_result.unref();
	}

	void add(const Ref<CheatCode> &p_code) {
		codes.push_back(p_code);
		CommandServer::get_singleton()->add_cheat_code(p_code);
	}

	~Fixture() {
		CommandServer *server = CommandServer::get_singleton();
		for (const Ref<CheatCode> &code : codes) {
			server->remove_cheat_code(code);
		}
		server->disconnect("cheat_code_matched", callable_mp_static(&_on_matched));
		server->remove_commands(commands);
		server->set_enabled_kinds(kinds);
		CallableServer::get_singleton()->unregister_callable("test/cheat_hit", callable_id);
		last_code.unref();
		last_result.unref();
	}
};

TEST_CASE("[CheatCode] Fills keys from the name and round-trips the setting dictionary") {
	Ref<CheatCode> code;
	code.instantiate();
	code->set_code_name("Ab1 x");
	TypedArray<CheatStep> steps;
	steps.push_back(_step(Ref<InputEventKey>(), _joy_button(JoyButton::A)));
	code->set_steps(steps);
	code->fill_keys_from_name();
	REQUIRE(code->get_steps().size() == 5);
	const Ref<CheatStep> first = code->get_steps()[0];
	CHECK(first->get_key()->get_keycode() == Key::A);
	CHECK(first->get_joypad_button().is_valid());
	CHECK(Ref<CheatStep>(code->get_steps()[1])->get_key()->get_keycode() == Key::B);
	CHECK(Ref<CheatStep>(code->get_steps()[2])->get_key()->get_keycode() == Key::KEY_1);
	CHECK(Ref<CheatStep>(code->get_steps()[3])->get_key()->get_keycode() == Key::SPACE);
	CHECK(CheatCode::get_key_for_char(U'ä') == Key::NONE);

	code->set_hold(_step(_key(Key::CTRL)));
	code->set_step_time(0.5);
	code->set_command_line("/hit");
	code->set_once(true);
	const Ref<CheatCode> copy = CheatCode::from_dictionary("copy", code->to_dictionary());
	CHECK(copy->get_code_name() == "copy");
	CHECK(copy->get_steps().size() == 5);
	CHECK(copy->get_hold()->get_key()->get_keycode() == Key::CTRL);
	CHECK(copy->get_step_time() == doctest::Approx(0.5));
	CHECK(copy->get_command_line() == "/hit");
	CHECK(copy->is_once());
	CHECK(Ref<CheatStep>(copy->get_steps()[0])->get_joypad_button()->get_button_index() == JoyButton::A);
}

TEST_CASE("[CheatCode] A step matches its kind; modifiers count") {
	const Ref<CheatStep> step = _step(_key(Key::A), _joy_button(JoyButton::B));
	CHECK(step->matches_event(_key(Key::A)));
	CHECK_FALSE(step->matches_event(_key(Key::A, true, true)));
	CHECK(step->matches_event(_joy_button(JoyButton::B)));
	CHECK_FALSE(step->matches_event(_joy_button(JoyButton::A)));
	CHECK_FALSE(step->matches_event(_mouse(MouseButton::LEFT)));
	CHECK(step->get_kind_mask() == (CheatStep::KIND_BIT_KEY | CheatStep::KIND_BIT_JOYPAD_BUTTON));
}

TEST_CASE("[CommandServer] Cheat codes: kinds may mix in one run and the match runs the command line") {
	Fixture fixture;
	Ref<CheatCode> code;
	code.instantiate();
	code->set_code_name("mixed");
	TypedArray<CheatStep> steps;
	steps.push_back(_step(_key(Key::UP)));
	Ref<CheatStep> mouse_step;
	mouse_step.instantiate();
	mouse_step->set_mouse_button(_mouse(MouseButton::LEFT));
	steps.push_back(mouse_step);
	Ref<CheatStep> motion_step;
	motion_step.instantiate();
	motion_step->set_joypad_motion(_joy_motion(JoyAxis::LEFT_Y, 1.0));
	steps.push_back(motion_step);
	// Key or gamepad button: either one counts.
	steps.push_back(_step(_key(Key::B), _joy_button(JoyButton::B)));
	code->set_steps(steps);
	code->set_command_line("/hit");
	fixture.add(code);

	CHECK_FALSE(_tap(_key(Key::UP), SECOND));
	CHECK_FALSE(_tap(_mouse(MouseButton::LEFT), SECOND + 1000));
	CHECK_FALSE(_tap(_joy_motion(JoyAxis::LEFT_Y, 0.9), SECOND + 2000));
	CHECK(_tap(_joy_button(JoyButton::B), SECOND + 3000));
	CHECK(hit_count == 1);
	CHECK(matched_count == 1);
	CHECK(last_code == code);
	REQUIRE(last_result.is_valid());
	CHECK(last_result->is_ok());

	// The same with the keyboard key in the last step.
	_tap(_key(Key::UP), 2 * SECOND);
	_tap(_mouse(MouseButton::LEFT), 2 * SECOND + 1000);
	_tap(_joy_motion(JoyAxis::LEFT_Y, 0.9), 2 * SECOND + 2000);
	CHECK(_tap(_key(Key::B), 2 * SECOND + 3000));
	CHECK(hit_count == 2);
}

TEST_CASE("[CommandServer] Cheat codes: a stick held in one direction counts once") {
	Fixture fixture;
	Ref<CheatCode> code;
	code.instantiate();
	TypedArray<CheatStep> steps;
	for (int i = 0; i < 2; i++) {
		Ref<CheatStep> step;
		step.instantiate();
		step->set_joypad_motion(_joy_motion(JoyAxis::LEFT_X, -1.0));
		steps.push_back(step);
	}
	code->set_steps(steps);
	code->set_command_line("/hit");
	fixture.add(code);

	CommandServer *server = CommandServer::get_singleton();
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, -0.6), SECOND));
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, -0.9), SECOND + 1000));
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.1), SECOND + 2000));
	CHECK(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, -0.7), SECOND + 3000));
	CHECK(hit_count == 1);
	server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0), SECOND + 4000);
}

TEST_CASE("[CommandServer] Cheat codes: a wrong press resets, unused keys while idle do nothing") {
	Fixture fixture;
	fixture.add(_code("iddqd", { Key::I, Key::D, Key::D, Key::Q, Key::D }));

	CHECK(_type({ Key::X, Key::I, Key::D, Key::D, Key::Q, Key::D }) == 1);
	CHECK(_type({ Key::I, Key::D, Key::X, Key::D, Key::Q, Key::D }) == 0);
	// A wrong press that is the first step starts again.
	CHECK(_type({ Key::I, Key::D, Key::I, Key::D, Key::D, Key::Q, Key::D }) == 1);
	// A modifier key alone is not a wrong press.
	CHECK(_type({ Key::I, Key::D, Key::SHIFT, Key::D, Key::Q, Key::D }) == 1);
	CHECK(hit_count == 3);
	// Echoes and mouse motion are ignored.
	Ref<InputEventMouseMotion> motion;
	motion.instantiate();
	CHECK_FALSE(CommandServer::get_singleton()->process_cheat_input(motion, SECOND));
}

TEST_CASE("[CommandServer] Cheat codes: a pause longer than step_time resets") {
	Fixture fixture;
	Ref<CheatCode> code = _code("abc", { Key::A, Key::B, Key::C });
	code->set_step_time(1.0);
	fixture.add(code);

	CHECK(_type({ Key::A, Key::B, Key::C }, SECOND, SECOND / 2) == 1);
	CHECK(_type({ Key::A, Key::B, Key::C }, 10 * SECOND, SECOND * 3 / 2) == 0);
	code->set_step_time(0); // No limit.
	CHECK(_type({ Key::A, Key::B, Key::C }, 20 * SECOND, 10 * SECOND) == 1);
	CHECK(hit_count == 2);
}

TEST_CASE("[CommandServer] Cheat codes: the hold step must stay pressed") {
	Fixture fixture;
	Ref<CheatCode> code = _code("held", { Key::T, Key::R, Key::I });
	code->set_hold(_step(_key(Key::CTRL)));
	fixture.add(code);
	CommandServer *server = CommandServer::get_singleton();

	// Without Ctrl nothing counts.
	CHECK(_type({ Key::T, Key::R, Key::I }) == 0);

	// Ctrl held for the whole code: the keys arrive with ctrl_pressed and still match.
	server->process_cheat_input(_key(Key::CTRL, true, true), SECOND);
	CHECK_FALSE(_tap(_key(Key::T, true, true), SECOND + 1000));
	CHECK_FALSE(_tap(_key(Key::R, true, true), SECOND + 2000));
	CHECK(_tap(_key(Key::I, true, true), SECOND + 3000));
	server->process_cheat_input(_key(Key::CTRL, false), SECOND + 4000);
	CHECK(hit_count == 1);

	// Released in the middle: reset.
	server->process_cheat_input(_key(Key::CTRL, true, true), 2 * SECOND);
	_tap(_key(Key::T, true, true), 2 * SECOND + 1000);
	server->process_cheat_input(_key(Key::CTRL, false), 2 * SECOND + 2000);
	server->process_cheat_input(_key(Key::CTRL, true, true), 2 * SECOND + 3000);
	CHECK_FALSE(_tap(_key(Key::R, true, true), 2 * SECOND + 4000));
	CHECK_FALSE(_tap(_key(Key::I, true, true), 2 * SECOND + 5000));
	server->process_cheat_input(_key(Key::CTRL, false), 2 * SECOND + 6000);
	CHECK(hit_count == 1);
}

TEST_CASE("[CommandServer] Cheat codes: once matches one time; kinds of the command line apply") {
	Fixture fixture;
	Ref<CheatCode> once = _code("once", { Key::O, Key::N });
	once->set_once(true);
	fixture.add(once);
	CHECK(_type({ Key::O, Key::N }) == 1);
	CHECK(_type({ Key::O, Key::N }) == 0);
	CHECK(hit_count == 1);

	// A CHEAT command only runs while CHEAT is enabled; the signal reports the refusal.
	fixture.add(_code("secret", { Key::S, Key::E }, "/secret"));
	CommandServer *server = CommandServer::get_singleton();
	BitField<Command::CommandKind> kinds = server->get_enabled_kinds();
	kinds.clear_flag(Command::KIND_CHEAT);
	server->set_enabled_kinds(kinds);
	CHECK(_type({ Key::S, Key::E }) == 1);
	REQUIRE(last_result.is_valid());
	CHECK(last_result->get_error() == ERR_UNAUTHORIZED);
	CHECK(hit_count == 1);
	kinds.set_flag(Command::KIND_CHEAT);
	server->set_enabled_kinds(kinds);
	CHECK(_type({ Key::S, Key::E }) == 1);
	CHECK(last_result->is_ok());
	CHECK(hit_count == 2);

	// A code with the name of a registered one replaces it.
	fixture.add(_code("secret", { Key::Z }, "/hit"));
	int secret_codes = 0;
	for (const Variant &value : server->get_cheat_codes()) {
		secret_codes += Ref<CheatCode>(value)->get_code_name() == "secret" ? 1 : 0;
	}
	CHECK(secret_codes == 1);
	CHECK(_type({ Key::Z }) == 1);
	CHECK(hit_count == 3);
}

TEST_CASE("[SceneTree][CommandServer] Cheat codes: window input matches, text focus and an open console skip") {
	Fixture fixture;
	fixture.add(_code("win", { Key::W, Key::I, Key::N }));
	Window *root = SceneTree::get_singleton()->get_root();

	SEND_GUI_KEY_EVENT(Key::W);
	SEND_GUI_KEY_EVENT(Key::I);
	SEND_GUI_KEY_EVENT(Key::N);
	CHECK(hit_count == 1);

	LineEdit *line_edit = memnew(LineEdit);
	root->add_child(line_edit);
	line_edit->grab_focus();
	SEND_GUI_KEY_EVENT(Key::W);
	SEND_GUI_KEY_EVENT(Key::I);
	SEND_GUI_KEY_EVENT(Key::N);
	CHECK(hit_count == 1);
	line_edit->release_focus();

	// CommandConsole is registered only with the advanced GUI.
#ifndef ADVANCED_GUI_DISABLED
#ifndef DEBUG_ENABLED
	// A release build keeps the console closed unless the project enables it.
	const Variant console_setting = GLOBAL_GET(CommandServer::SETTING_CONSOLE);
	ProjectSettings::get_singleton()->set_setting(CommandServer::SETTING_CONSOLE, true);
#endif // DEBUG_ENABLED
	CommandConsole *console = memnew(CommandConsole);
	root->add_child(console);
	console->open();
	CHECK(CommandConsole::get_open_count() == 1);
	console->get_command_line()->release_focus();
	SEND_GUI_KEY_EVENT(Key::W);
	SEND_GUI_KEY_EVENT(Key::I);
	SEND_GUI_KEY_EVENT(Key::N);
	CHECK(hit_count == 1);
	console->close();
	CHECK(CommandConsole::get_open_count() == 0);
#endif // ADVANCED_GUI_DISABLED

	SEND_GUI_KEY_EVENT(Key::W);
	SEND_GUI_KEY_EVENT(Key::I);
	SEND_GUI_KEY_EVENT(Key::N);
	CHECK(hit_count == 2);
	memdelete(line_edit);
#ifndef ADVANCED_GUI_DISABLED
	memdelete(console);
#ifndef DEBUG_ENABLED
	ProjectSettings::get_singleton()->set_setting(CommandServer::SETTING_CONSOLE, console_setting);
#endif // DEBUG_ENABLED
#endif // ADVANCED_GUI_DISABLED
}

TEST_CASE("[CommandServer] Cheat codes: no codes means no work, a wrong press restarts at step 0") {
	CommandServer *server = CommandServer::get_singleton();
	CHECK_FALSE(server->has_cheat_codes());
	CHECK_FALSE(server->process_cheat_input(_key(Key::A), SECOND));
	Fixture fixture;
	fixture.add(_code("abc", { Key::A, Key::B, Key::C }));
	fixture.add(_code("abe", { Key::A, Key::B, Key::D }));
	fixture.add(_code("aab", { Key::A, Key::A, Key::B }));
	CHECK(server->has_cheat_codes());

	// Two codes with a shared prefix: the last key decides.
	CHECK(_type({ Key::A, Key::B, Key::D }) == 1);
	CHECK(hit_count == 1);
	CHECK(_type({ Key::A, Key::B, Key::C }) == 1);
	CHECK(hit_count == 2);
	// A wrong press is the first step again, but there is no fallback to a partial match: the third A of "AAAB"
	// restarts "aab" at step 0 (progress 1), so B is wrong; "AAB" typed after it matches.
	CHECK(_type({ Key::A, Key::A, Key::A, Key::B }) == 0);
	CHECK(_type({ Key::A, Key::A, Key::B }) == 1);
	// ABAB then C: the second A restarts "abc" and ends the match of "abe".
	CHECK(_type({ Key::A, Key::B, Key::A, Key::B, Key::C }) == 1);
	for (const Ref<CheatCode> &code : fixture.codes) {
		server->remove_cheat_code(code);
	}
	fixture.codes.clear();
	CHECK_FALSE(server->has_cheat_codes());
}

TEST_CASE("[CommandServer] Cheat codes: a skipped press resets, a skipped hold release counts, focus loss resets") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	fixture.add(_code("abc", { Key::A, Key::B, Key::C }));
	server->process_cheat_input(_key(Key::A), SECOND);
	server->process_cheat_input(_key(Key::B), SECOND + 1000);
	// A key typed into a text field breaks the sequence and is not counted.
	CHECK_FALSE(server->process_cheat_input(_key(Key::X), SECOND + 2000, true));
	CHECK_FALSE(server->process_cheat_input(_key(Key::C), SECOND + 3000));
	CHECK(_type({ Key::A, Key::B, Key::C }, 2 * SECOND) == 1);
	// Skipped presses alone never count.
	CHECK_FALSE(server->process_cheat_input(_key(Key::A), 3 * SECOND, true));
	CHECK_FALSE(server->process_cheat_input(_key(Key::B), 3 * SECOND + 1000, true));
	CHECK_FALSE(server->process_cheat_input(_key(Key::C), 3 * SECOND + 2000, true));

	Ref<CheatCode> held = _code("held", { Key::T, Key::R, Key::I });
	held->set_hold(_step(_key(Key::CTRL)));
	fixture.add(held);
	// The hold is released while the console is open: the release still counts.
	server->process_cheat_input(_key(Key::CTRL, true, true), 4 * SECOND);
	server->process_cheat_input(_key(Key::CTRL, false), 4 * SECOND + 1000, true);
	CHECK(_type({ Key::T, Key::R, Key::I }, 4 * SECOND + 2000) == 0);
	// Focus loss drops the hold and the progress.
	server->process_cheat_input(_key(Key::CTRL, true, true), 5 * SECOND);
	server->process_cheat_input(_key(Key::A), 5 * SECOND + 1000);
	server->process_cheat_input(_key(Key::B), 5 * SECOND + 2000);
	server->reset_cheat_input();
	CHECK_FALSE(server->process_cheat_input(_key(Key::C), 5 * SECOND + 3000));
	CHECK(_type({ Key::T, Key::R, Key::I }, 6 * SECOND) == 0);
	CHECK(hit_count == 1);
}

TEST_CASE("[CommandServer] Cheat codes: a rebuild keeps holds and the progress of an unchanged code") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	Ref<CheatCode> held = _code("held", { Key::T, Key::R, Key::I });
	held->set_hold(_step(_key(Key::CTRL)));
	fixture.add(held);
	Ref<CheatCode> abc = _code("abc", { Key::A, Key::B, Key::C });
	fixture.add(abc);

	server->process_cheat_input(_key(Key::CTRL, true, true), SECOND);
	server->process_cheat_input(_key(Key::T, true, true), SECOND + 1000);
	// Another code changes the index while the hold is pressed and "held" is in progress.
	fixture.add(_code("other", { Key::Q, Key::W }));
	CHECK_FALSE(server->process_cheat_input(_key(Key::R, true, true), SECOND + 2000));
	CHECK(server->process_cheat_input(_key(Key::I, true, true), SECOND + 3000));
	CHECK(hit_count == 1);
	server->process_cheat_input(_key(Key::CTRL, false), SECOND + 4000);

	// An unchanged code keeps its progress.
	server->process_cheat_input(_key(Key::A), 3 * SECOND);
	server->process_cheat_input(_key(Key::B), 3 * SECOND + 1000);
	fixture.add(_code("another", { Key::E, Key::R }));
	CHECK(server->process_cheat_input(_key(Key::C), 3 * SECOND + 2000));
	CHECK(hit_count == 2);

	// A step changed at runtime: the progress is dropped and the new step counts.
	server->process_cheat_input(_key(Key::A), 5 * SECOND);
	server->process_cheat_input(_key(Key::B), 5 * SECOND + 1000);
	Ref<CheatStep> last = abc->get_steps()[2];
	last->set_key(_key(Key::D));
	CHECK_FALSE(server->process_cheat_input(_key(Key::D), 5 * SECOND + 2000));
	CHECK(_type({ Key::A, Key::B, Key::D }, 6 * SECOND) == 1);
	CHECK(_type({ Key::A, Key::B, Key::C }, 7 * SECOND) == 0);
	CHECK(hit_count == 3);
}

TEST_CASE("[CommandServer] Cheat codes: a stick presses at 0.5, releases below 0.3 and a flip releases first") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	Ref<CheatCode> twice;
	twice.instantiate();
	TypedArray<CheatStep> steps;
	for (int i = 0; i < 2; i++) {
		Ref<CheatStep> step;
		step.instantiate();
		step->set_joypad_motion(_joy_motion(JoyAxis::LEFT_X, 1.0));
		steps.push_back(step);
	}
	twice->set_steps(steps);
	twice->set_command_line("/hit");
	fixture.add(twice);

	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.4), SECOND)); // Below 0.5: not pressed.
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.6), SECOND + 1000)); // Press.
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.4), SECOND + 2000)); // Still held (hysteresis).
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.7), SECOND + 3000)); // Not a new press.
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.2), SECOND + 4000)); // Release.
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.4), SECOND + 5000)); // Below 0.5.
	CHECK(server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0.6), SECOND + 6000));
	server->process_cheat_input(_joy_motion(JoyAxis::LEFT_X, 0), SECOND + 7000);
	CHECK(hit_count == 1);

	// A flip from right to left releases right and presses left in one event.
	Ref<CheatCode> flip;
	flip.instantiate();
	steps = TypedArray<CheatStep>();
	for (float value : { 1.0f, -1.0f }) {
		Ref<CheatStep> step;
		step.instantiate();
		step->set_joypad_motion(_joy_motion(JoyAxis::RIGHT_X, value));
		steps.push_back(step);
	}
	flip->set_steps(steps);
	flip->set_command_line("/hit");
	fixture.add(flip);
	CHECK_FALSE(server->process_cheat_input(_joy_motion(JoyAxis::RIGHT_X, 0.9), 2 * SECOND));
	CHECK(server->process_cheat_input(_joy_motion(JoyAxis::RIGHT_X, -0.9), 2 * SECOND + 1000));
	CHECK(hit_count == 2);
	server->process_cheat_input(_joy_motion(JoyAxis::RIGHT_X, 0), 3 * SECOND);
}

TEST_CASE("[CommandServer] Cheat codes: physical keys, labels, a mouse hold and a clock that went back") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();

	Ref<CheatCode> code;
	code.instantiate();
	TypedArray<CheatStep> steps;
	Ref<InputEventKey> physical;
	physical.instantiate();
	physical->set_physical_keycode(Key::W);
	steps.push_back(_step(physical));
	Ref<InputEventKey> label;
	label.instantiate();
	label->set_key_label(Key::Z);
	steps.push_back(_step(label));
	code->set_steps(steps);
	code->set_command_line("/hit");
	Ref<CheatStep> hold;
	hold.instantiate();
	hold->set_mouse_button(_mouse(MouseButton::RIGHT));
	code->set_hold(hold);
	fixture.add(code);

	Ref<InputEventKey> physical_event;
	physical_event.instantiate();
	physical_event->set_keycode(Key::COMMA); // Another layout: the keycode differs, the physical key does not.
	physical_event->set_physical_keycode(Key::W);
	physical_event->set_pressed(true);
	Ref<InputEventKey> label_event;
	label_event.instantiate();
	label_event->set_keycode(Key::NONE);
	label_event->set_key_label(Key::Z);
	label_event->set_pressed(true);

	// Without the mouse hold nothing counts.
	server->process_cheat_input(physical_event, SECOND);
	CHECK_FALSE(server->process_cheat_input(label_event, SECOND + 1000));
	server->process_cheat_input(_mouse(MouseButton::RIGHT), 2 * SECOND);
	server->process_cheat_input(physical_event, 2 * SECOND + 1000);
	// The clock went back (the pause check must not wrap around): still counts.
	CHECK(server->process_cheat_input(label_event, SECOND));
	CHECK(hit_count == 1);
	server->process_cheat_input(_mouse(MouseButton::RIGHT, false), 3 * SECOND);
	server->process_cheat_input(physical_event, 4 * SECOND);
	CHECK_FALSE(server->process_cheat_input(label_event, 4 * SECOND + 1000));
	CHECK(hit_count == 1);
}

TEST_CASE("[CommandServer] Cheat codes: cost per input event") {
	Fixture fixture;
	const Ref<InputEventKey> unused = _key(Key::F12);
	const Ref<InputEventKey> first = _key(Key::A);
	const int rounds = 20000;
	for (int codes = 0; codes <= 50; codes += 50) {
		for (int i = 0; i < codes; i++) {
			fixture.add(_code(vformat("bench%d", i), { Key::A, Key::B, Key::C, Key::D }));
		}
		CommandServer *server = CommandServer::get_singleton();
		server->process_cheat_input(unused, SECOND);
		uint64_t start = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < rounds; i++) {
			server->process_cheat_input(unused, SECOND);
		}
		const double unused_us = double(OS::get_singleton()->get_ticks_usec() - start) / rounds;
		start = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < rounds; i++) {
			// A press of the first step: each code starts, the next press of A resets and starts again.
			server->process_cheat_input(first, SECOND);
		}
		const double advance_us = double(OS::get_singleton()->get_ticks_usec() - start) / rounds;
		MESSAGE(vformat("Cheat codes: %d codes, unused event %.3f us, advancing event %.3f us.", codes, unused_us, advance_us));
		CHECK_DURATION_BELOW(unused_us, 0.05);
	}
}

} // namespace TestCheatCodes
