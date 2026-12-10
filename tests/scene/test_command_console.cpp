/**************************************************************************/
/*  test_command_console.cpp                                              */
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

TEST_FORCE_LINK(test_command_console)

// CommandConsole and CommandLine are registered only with the advanced GUI.
#ifndef ADVANCED_GUI_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/io/data_layout.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/command_server.h"
#include "core/os/os.h"
#include "core/string/text_insertion_server.h"
#include "scene/gui/command_console.h"
#include "scene/gui/command_line.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

namespace TestCommandConsole {

static int opened_count = 0;
static int closed_count = 0;
static int executed_count = 0;
static Ref<CommandResult> last_result;
static Vector<String> plain_texts;

static void _on_opened() {
	opened_count++;
}

static void _on_closed() {
	closed_count++;
}

static void _on_executed(const Ref<CommandResult> &p_result) {
	executed_count++;
	last_result = p_result;
}

static void _on_plain(const String &p_text) {
	plain_texts.push_back(p_text);
}

static String _say(const Dictionary &p_arguments) {
	return "said " + String(p_arguments["Text"]);
}

static Ref<DataLayoutColumn> _column(const String &p_name, Variant::Type p_type, const PackedStringArray &p_enum_names = PackedStringArray()) {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	column->set_name(p_name);
	column->set_value_type(p_type);
	if (!p_enum_names.is_empty()) {
		column->set_kind(DataLayoutColumn::KIND_ENUM);
		column->set_enum_names(p_enum_names);
	}
	return column;
}

static Ref<Command> _command(const String &p_domain, const Vector<Ref<DataLayoutColumn>> &p_columns) {
	Ref<Command> command;
	command.instantiate();
	command->set_domain(p_domain);
	command->set_call_name("test/say");
	Ref<DataLayout> layout;
	layout.instantiate();
	TypedArray<DataLayoutColumn> columns;
	for (const Ref<DataLayoutColumn> &column : p_columns) {
		columns.push_back(column);
	}
	layout->set_columns(columns);
	command->set_parameters(layout);
	return command;
}

// A release build keeps the console closed unless the project enables it.
// I enable it for the lifetime of this object so the console checks run in every build.
struct ConsoleAvailable {
	Variant previous;

	ConsoleAvailable() {
#ifndef DEBUG_ENABLED
		previous = GLOBAL_GET(CommandServer::SETTING_CONSOLE);
		ProjectSettings::get_singleton()->set_setting(CommandServer::SETTING_CONSOLE, true);
#endif // DEBUG_ENABLED
	}

	~ConsoleAvailable() {
#ifndef DEBUG_ENABLED
		ProjectSettings::get_singleton()->set_setting(CommandServer::SETTING_CONSOLE, previous);
#endif // DEBUG_ENABLED
	}
};

// /say <Text>, /teleport Home|Work, /tele_b, /other and p_extra generated ones.
struct Fixture {
	ConsoleAvailable console_available;
	Ref<Commands> commands;
	int callable_id = 0;

	Fixture(int p_extra = 0) {
		CommandServer *server = CommandServer::get_singleton();
		server->set_history_path(String());
		server->clear_history();
		callable_id = CallableServer::get_singleton()->register_callable("test/say", callable_mp_static(&_say));
		TypedArray<Command> list;
		list.push_back(_command("say", { _column("Text", Variant::STRING) }));
		list.push_back(_command("teleport", { _column("Place", Variant::INT, PackedStringArray({ "Home", "Work" })) }));
		list.push_back(_command("tele_b", {}));
		list.push_back(_command("other", {}));
		for (int i = 0; i < p_extra; i++) {
			list.push_back(_command(vformat("generated%d", i), {}));
		}
		commands.instantiate();
		commands->set_entries(list);
		server->add_commands(commands);
	}

	~Fixture() {
		CommandServer::get_singleton()->remove_commands(commands);
		CommandServer::get_singleton()->clear_history();
		CallableServer::get_singleton()->unregister_callable("test/say", callable_id);
	}
};

static void _press_key(CommandLine *p_line, Key p_key) {
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(p_key);
	key->set_pressed(true);
	// Like the viewport: the gui_input signal first, then the virtual.
	p_line->emit_signal(SceneStringName(gui_input), key);
	p_line->gui_input(key);
}

static void _press_key(CommandConsole *p_console, Key p_key) {
	_press_key(p_console->get_command_line(), p_key);
}

static void _touch(Window *p_root, int p_index, bool p_pressed) {
	Ref<InputEventScreenTouch> touch;
	touch.instantiate();
	touch->set_index(p_index);
	touch->set_pressed(p_pressed);
	p_root->push_input(touch);
}

static CommandConsole *_make_console() {
	CommandConsole *console = memnew(CommandConsole);
	console->set_size(Size2(400, 300));
	SceneTree::get_singleton()->get_root()->add_child(console);
	return console;
}

TEST_CASE("[SceneTree][CommandConsole] Starts closed, opens and closes with signals and focus") {
	ConsoleAvailable console_available;
	CommandConsole *console = _make_console();
	CHECK_FALSE(console->is_open());
	CHECK_FALSE(console->is_visible());

	opened_count = 0;
	closed_count = 0;
	console->connect("opened", callable_mp_static(&_on_opened));
	console->connect("closed", callable_mp_static(&_on_closed));

	console->open();
	CHECK(console->is_open());
	CHECK(console->get_command_line()->has_focus());
	CHECK(opened_count == 1);

	console->toggle();
	CHECK_FALSE(console->is_open());
	CHECK_FALSE(console->get_command_line()->has_focus());
	CHECK(closed_count == 1);

	console->toggle();
	CHECK(console->is_open());
	_press_key(console, Key::ESCAPE);
	CHECK_FALSE(console->is_open());
	CHECK(closed_count == 2);
	memdelete(console);
}

TEST_CASE("[SceneTree][CommandConsole] Runs a command line and shows the command and the result") {
	Fixture fixture;
	CommandConsole *console = _make_console();
	console->open();
	console->get_command_line()->set_text("/say hi");
	console->get_command_line()->emit_signal("text_submitted", "/say hi");
	const String text = console->get_log()->get_parsed_text();
	CHECK(text.contains("> /say hi"));
	CHECK(text.contains("said hi"));
	CHECK(console->get_command_line()->get_text().is_empty());
	CHECK(console->get_command_line()->has_focus());

	ERR_PRINT_OFF;
	CHECK(console->submit("/nope")->get_error() != OK);
	ERR_PRINT_ON;
	CHECK(console->get_log()->get_parsed_text().contains("> /nope"));

	console->clear();
	CHECK(console->get_log()->get_parsed_text().is_empty());
	memdelete(console);
	CHECK(CommandServer::get_singleton()->get_history().size() == 2);
}

TEST_CASE("[SceneTree][CommandConsole] max_lines drops the oldest lines") {
	Fixture fixture;
	CommandConsole *console = _make_console();
	CHECK(console->get_max_lines() == 500);
	console->set_max_lines(5);
	console->open();
	ERR_PRINT_OFF;
	for (int i = 0; i < 20; i++) {
		console->submit(vformat("/unknown%d", i));
	}
	ERR_PRINT_ON;
	CHECK(console->get_log()->get_paragraph_count() <= 5);
	CHECK(console->get_log()->get_parsed_text().contains("unknown19"));
	CHECK(console->get_max_lines() == 5);
	memdelete(console);
}

TEST_CASE("[SceneTree][CommandConsole] The open action and the three-finger tap toggle the console") {
	ConsoleAvailable console_available;
	InputMap *map = InputMap::get_singleton();
	map->add_action("test_command_console_toggle");
	Ref<InputEventKey> shortcut;
	shortcut.instantiate();
	shortcut->set_keycode(Key::QUOTELEFT);
	map->action_add_event("test_command_console_toggle", shortcut);

	CommandConsole *console = _make_console();
	console->set_open_action("test_command_console_toggle");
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
	memdelete(console);
	map->erase_action("test_command_console_toggle");
}

TEST_CASE("[SceneTree][CommandLine] Prefixed lines run, other lines are plain text") {
	Fixture fixture;
	CommandLine *line = memnew(CommandLine);
	SceneTree::get_singleton()->get_root()->add_child(line);
	CHECK(line->get_command_prefix() == "/");
	executed_count = 0;
	plain_texts.clear();
	line->connect("executed", callable_mp_static(&_on_executed));
	line->connect("text_submitted_plain", callable_mp_static(&_on_plain));

	line->set_text("/say hi");
	line->emit_signal("text_submitted", "/say hi");
	CHECK(executed_count == 1);
	REQUIRE(last_result.is_valid());
	CHECK(last_result->get_value() == Variant("said hi"));
	CHECK(line->get_text().is_empty());

	line->set_text("hello everyone");
	line->emit_signal("text_submitted", "hello everyone");
	CHECK(executed_count == 1);
	REQUIRE(plain_texts.size() == 1);
	CHECK(plain_texts[0] == "hello everyone");

	// Empty lines emit nothing; only command lines enter the history.
	line->submit("");
	CHECK(plain_texts.size() == 1);
	CHECK(CommandServer::get_singleton()->get_history() == PackedStringArray({ "/say hi" }));

	// A custom prefix.
	line->set_command_prefix("!");
	line->submit("!say yo");
	CHECK(executed_count == 2);
	CHECK(last_result->get_value() == Variant("said yo"));
	line->submit("/say no");
	CHECK(executed_count == 2);
	CHECK(plain_texts.size() == 2);

	// The history recalls the entry with the custom prefix.
	line->set_text("");
	_press_key(line, Key::UP);
	CHECK(line->get_text() == "!say yo");

	// An empty prefix: every line is a command.
	line->set_command_prefix("");
	line->submit("say all");
	CHECK(executed_count == 3);

	last_result.unref();
	memdelete(line);
}

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][CommandLine] Submit does nothing in the editor") {
	Fixture fixture;
	CommandLine *line = memnew(CommandLine);
	SceneTree::get_singleton()->get_root()->add_child(line);
	Engine::get_singleton()->set_editor_hint(true);
	Ref<CommandResult> result = line->submit("/say hi");
	Engine::get_singleton()->set_editor_hint(false);
	REQUIRE(result.is_valid());
	CHECK(result->get_error() == ERR_UNAVAILABLE);
	CHECK(CommandServer::get_singleton()->get_history().is_empty());
	memdelete(line);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][CommandLine] Up and Down walk the history and keep the draft") {
	Fixture fixture;
	CommandLine *line = memnew(CommandLine);
	SceneTree::get_singleton()->get_root()->add_child(line);
	line->submit("/say one");
	line->submit("/say two");
	line->set_text("dra");

	_press_key(line, Key::UP);
	CHECK(line->get_text() == "/say two");
	_press_key(line, Key::UP);
	CHECK(line->get_text() == "/say one");
	_press_key(line, Key::UP);
	CHECK(line->get_text() == "/say one");
	_press_key(line, Key::DOWN);
	CHECK(line->get_text() == "/say two");
	_press_key(line, Key::DOWN);
	CHECK(line->get_text() == "dra");
	_press_key(line, Key::DOWN);
	CHECK(line->get_text() == "dra");
	memdelete(line);
}

TEST_CASE("[SceneTree][CommandConsole] Tab completes names, enum values and placeholders, lists candidates and cycles") {
	Fixture fixture;
	CommandConsole *console = _make_console();
	console->open();
	CommandLine *input = console->get_command_line();

	input->set_text("/ot");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/other ");

	input->set_text("/te");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/tele");
	CHECK(console->get_log()->get_parsed_text().contains("tele_b  teleport"));
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/tele_b");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/teleport");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/tele_b");

	// The enum values of the next parameter.
	input->set_text("/teleport W");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/teleport Work ");

	// `/help <domain>`.
	input->set_text("/help sa");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/help say ");

	// `{` placeholders.
	TextInsertionServer::get_singleton()->set_value("player_name", "Ada");
	input->set_text("/say {pla");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/say {player_name} ");
	TextInsertionServer::get_singleton()->remove_value("player_name");

	// Chat text and unknown words are left alone.
	input->set_text("hello te");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "hello te");
	input->set_text("/zzz");
	_press_key(console, Key::TAB);
	CHECK(input->get_text() == "/zzz");
	memdelete(console);
}

TEST_CASE("[SceneTree][CommandLine][Measurement] Completion with 1000 commands") {
	Fixture fixture(1000);
	CommandLine *line = memnew(CommandLine);
	SceneTree::get_singleton()->get_root()->add_child(line);
	line->set_text("/generated99");
	const int runs = 20;
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < runs; i++) {
		_press_key(line, Key::TAB);
		line->set_text("/generated99");
	}
	const double per_run = double(OS::get_singleton()->get_ticks_usec() - start) / runs;
	print_line(vformat("CommandLine: Tab completion with 1004 commands %.0f us per Tab (expected 2000 us)", per_run));
	CHECK_DURATION_BELOW(per_run, 2000.0);
	memdelete(line);
}

} // namespace TestCommandConsole

#endif // ADVANCED_GUI_DISABLED
