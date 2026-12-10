/**************************************************************************/
/*  test_command_server.cpp                                               */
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

TEST_FORCE_LINK(test_command_server)

#include "core/config/engine.h"
#include "core/io/data_layout.h"
#include "core/io/dir_access.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/command_server.h"
#include "core/os/os.h"
#include "core/string/text_insertion_server.h"
#include "tests/test_utils.h"

namespace TestCommandServer {

static Array calls;
static Array outputs;

// The callable of every test command: records the arguments and returns the number of keys.
static int _record(const Dictionary &p_arguments) {
	calls.push_back(p_arguments);
	return p_arguments.size();
}

static int _print_hello(const Dictionary &p_arguments) {
	print_line("hello from the command");
	return 7;
}

static void _record_output(const String &p_text, int p_level) {
	outputs.push_back(Array({ p_text, p_level }));
}

// A listener that prints: its line must not come back through the logger.
static void _record_and_print(const String &p_text, int p_level) {
	outputs.push_back(Array({ p_text, p_level }));
	print_line("listener echo");
}

// One parameter of a test command: the layout column, and whether a value is required (else `default_value` is its default).
struct Param {
	Ref<DataLayoutColumn> column;
	bool required = true;
	Variant default_value;
};

static Param _column(const String &p_name, Variant::Type p_type, bool p_required, const Variant &p_default = Variant(), const PackedStringArray &p_enum_names = PackedStringArray()) {
	Param param;
	param.column.instantiate();
	param.column->set_name(p_name);
	param.column->set_value_type(p_type);
	if (!p_enum_names.is_empty()) {
		param.column->set_kind(DataLayoutColumn::KIND_ENUM);
		param.column->set_enum_names(p_enum_names);
	}
	param.required = p_required;
	param.default_value = p_default;
	return param;
}

static Ref<Command> _command(const String &p_domain, const String &p_name, const String &p_subcommand, const Vector<Param> &p_params = Vector<Param>(), Command::CommandKind p_kind = Command::KIND_GAMEPLAY, int p_flags = 0, const StringName &p_call_name = "test/record") {
	Ref<Command> command;
	command.instantiate();
	command->set_domain(p_domain);
	command->set_command_name(p_name);
	command->set_subcommand(p_subcommand);
	command->set_kind(p_kind);
	command->set_flags(p_flags);
	command->set_call_name(p_call_name);
	Ref<DataLayout> layout;
	layout.instantiate();
	TypedArray<DataLayoutColumn> columns;
	Array defaults;
	for (const Param &param : p_params) {
		columns.push_back(param.column);
		if (!param.required) {
			defaults.push_back(param.default_value); // Optional parameters come last.
		}
	}
	layout->set_columns(columns);
	command->set_parameters(layout);
	command->set_default_values(defaults);
	return command;
}

// The commands of the examples: /reload, /emote dance, /dance, /item add torch 20 {self}, /item slot set 1 torch 20 {self}.
struct Fixture {
	Ref<Commands> commands;
	int callable_id = 0;
	BitField<Command::CommandKind> kinds;

	Fixture() {
		CommandServer *server = CommandServer::get_singleton();
		kinds = server->get_enabled_kinds();
		server->set_history_path(String());
		server->clear_history();
		calls.clear();
		callable_id = CallableServer::get_singleton()->register_callable("test/record", callable_mp_static(&_record));
		TextInsertionServer::get_singleton()->set_value("self", 17);

		const Param item_name = _column("ItemName", Variant::STRING, true);
		const Param item_amount = _column("ItemAmount", Variant::INT, false, 1);
		const Param target = _column("TargetInventory", Variant::INT, false);
		const Param slot = _column("Slot", Variant::INT, true);

		TypedArray<Command> list;
		list.push_back(_command("reload", "", ""));
		list.push_back(_command("emote", "", "", { _column("Emote", Variant::INT, true, Variant(), PackedStringArray({ "Dance", "Laugh", "Wave" })), _column("Target", Variant::INT, false) }, Command::KIND_CHAT, Command::FLAG_SHORT_VALUES));
		list.push_back(_command("item", "", "", { _column("Query", Variant::STRING, false, "all") }));
		list.push_back(_command("item", "add", "", { item_name, item_amount, target }));
		list.push_back(_command("item", "add all", "", { target }));
		list.push_back(_command("item", "slot", "set", { slot, item_name, item_amount, target }));
		list.push_back(_command("item", "slot", "clear", { slot }));
		list.push_back(_command("god", "", "", {}, Command::KIND_CHEAT));
		list.push_back(_command("noclip", "", "", {}, Command::KIND_DEBUG));
		list.push_back(_command("cheats", "", "enable", {}, Command::KIND_API));
		list.push_back(_command("secret", "", "", {}, Command::KIND_GAMEPLAY, Command::FLAG_HIDDEN));
		list.push_back(_command("broken", "", "", {}, Command::KIND_GAMEPLAY, 0, "test/not_registered"));
		commands.instantiate();
		commands->set_entries(list);
		server->add_commands(commands);
	}

	~Fixture() {
		CommandServer *server = CommandServer::get_singleton();
		server->remove_commands(commands);
		server->set_enabled_kinds(kinds);
		server->clear_history();
		CallableServer::get_singleton()->unregister_callable("test/record", callable_id);
		TextInsertionServer::get_singleton()->remove_value("self");
		calls.clear();
	}

	Dictionary last_call() const {
		return calls.is_empty() ? Dictionary() : Dictionary(calls[calls.size() - 1]);
	}
};

static Error _run(const String &p_line, bool p_typed = false) {
	ERR_PRINT_OFF;
	const Ref<CommandResult> result = CommandServer::get_singleton()->run(p_line, p_typed);
	ERR_PRINT_ON;
	return result->get_error();
}

TEST_CASE("[CommandServer] Tokenizer splits on spaces, keeps quoted words and marks them") {
	LocalVector<CommandServer::Token> tokens;
	String error;
	CHECK(CommandServer::tokenize("give  \"red potion\"\t5", tokens, error) == OK);
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[0].text == "give");
	CHECK_FALSE(tokens[0].quoted);
	CHECK(tokens[1].text == "red potion");
	CHECK(tokens[1].quoted);
	CHECK(tokens[2].text == "5");

	CHECK(CommandServer::tokenize("say \"a \\\"b\\\" \\\\c\" \"\"", tokens, error) == OK);
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[1].text == "a \"b\" \\c");
	CHECK(tokens[2].text.is_empty());
	CHECK(tokens[2].quoted);

	CHECK(CommandServer::tokenize("say \"open", tokens, error) == ERR_PARSE_ERROR);
}

TEST_CASE("[CommandServer] Resolution: domain only, longest name, subcommand, default variant, none") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	CHECK(server->resolve("/reload")->get_full_name() == "reload");
	CHECK(server->resolve("item add torch")->get_full_name() == "item add");
	CHECK(server->resolve("/item add all 3")->get_full_name() == "item add all");
	CHECK(server->resolve("/item slot set 1 torch")->get_full_name() == "item slot set");
	CHECK(server->resolve("/item slot clear 1")->get_full_name() == "item slot clear");
	CHECK(server->resolve("/item")->get_full_name() == "item");
	CHECK(server->resolve("/item sword")->get_full_name() == "item");
	CHECK(server->resolve("/dance")->get_full_name() == "emote");
	CHECK(server->resolve("/cheats enable")->get_full_name() == "cheats enable");
	CHECK(server->resolve("/unknown").is_null());
	CHECK(server->resolve("/item slot").is_null());
	CHECK(server->resolve("/cheats").is_null());

	ERR_PRINT_OFF;
	Ref<CommandResult> result = server->run("/item slot 1");
	ERR_PRINT_ON;
	CHECK(result->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(result->get_message() == "\"/item slot\" needs a subcommand: set, clear.");
}

TEST_CASE("[CommandServer] The examples run with typed arguments") {
	Fixture fixture;
	CHECK(_run("/reload") == OK);
	CHECK(fixture.last_call().is_empty());

	CHECK(_run("/item add torch 20 {self}") == OK);
	CHECK(fixture.last_call() == Dictionary({ { "ItemName", "torch" }, { "ItemAmount", 20 }, { "TargetInventory", 17 } }));
	CHECK(fixture.last_call()["TargetInventory"].get_type() == Variant::INT);

	CHECK(_run("/item slot set 1 torch 20 {self}") == OK);
	CHECK(fixture.last_call() == Dictionary({ { "Slot", 1 }, { "ItemName", "torch" }, { "ItemAmount", 20 }, { "TargetInventory", 17 } }));

	// Defaults: the column default, else the zero value of the type.
	CHECK(_run("/item add torch") == OK);
	CHECK(fixture.last_call() == Dictionary({ { "ItemName", "torch" }, { "ItemAmount", 1 }, { "TargetInventory", 0 } }));

	CHECK(_run("/emote dance") == OK);
	const Dictionary long_form = fixture.last_call();
	CHECK(long_form == Dictionary({ { "Emote", 0 }, { "Target", 0 } }));
	CHECK(_run("/dance") == OK);
	CHECK(fixture.last_call() == long_form);
	CHECK(_run("/Laugh 5") == OK);
	CHECK(fixture.last_call() == Dictionary({ { "Emote", 1 }, { "Target", 5 } }));

	const Ref<CommandResult> result = CommandServer::get_singleton()->run("/item add torch 2");
	CHECK(result->is_ok());
	CHECK(int(result->get_value()) == 3);
}

TEST_CASE("[CommandServer] Quoted words never match a name or subcommand") {
	Fixture fixture;
	CHECK(_run("/item \"add\"") == OK);
	CHECK(fixture.last_call() == Dictionary({ { "Query", "add" } }));
	CHECK(_run("/item add \"all\"") == OK);
	CHECK(fixture.last_call()["ItemName"] == Variant("all"));
	CHECK(_run("\"reload\"") == ERR_DOES_NOT_EXIST);
	CHECK(_run("/item add \"torch with spaces\" 2") == OK);
	CHECK(fixture.last_call()["ItemName"] == Variant("torch with spaces"));
}

TEST_CASE("[CommandServer] Placeholders keep their type, mixed text converts, unknown ones fail") {
	Fixture fixture;
	CHECK(_run("/item add {self} 2") == OK);
	CHECK(fixture.last_call()["ItemName"] == Variant("17"));
	// A quoted word that is exactly a placeholder stays literal text.
	CHECK(_run("/item add \"{self}\"") == OK);
	CHECK(fixture.last_call()["ItemName"] == Variant("{self}"));
	CHECK(_run("/item add torch \"{self}\"") == ERR_INVALID_DATA);
	CHECK(_run("/item add torch 2 \"{self}0\"") == OK);
	CHECK(fixture.last_call()["TargetInventory"] == Variant(170));
	CHECK(_run("/item add torch 2 {nobody}") == ERR_CANT_RESOLVE);
}

TEST_CASE("[CommandServer] Each error has its code and names the column") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	struct Case {
		const char *line;
		Error error;
		const char *message;
	};
	const Case cases[] = {
		{ "/unknown", ERR_DOES_NOT_EXIST, "Unknown command \"/unknown\"." },
		{ "/item add \"torch", ERR_PARSE_ERROR, "Missing closing quote." },
		{ "/item add", ERR_INVALID_PARAMETER, "Missing ItemName (String). Usage: /item add <ItemName: String> [ItemAmount: int = 1] [TargetInventory: int]" },
		{ "/item add torch 1 2 3", ERR_INVALID_PARAMETER, "Too many parameters. Usage: /item add <ItemName: String> [ItemAmount: int = 1] [TargetInventory: int]" },
		{ "/item add torch many", ERR_INVALID_DATA, "ItemAmount expects int, got \"many\"." },
		{ "/emote fly", ERR_INVALID_DATA, "Emote expects int, got \"fly\"." },
		{ "/god", ERR_UNAUTHORIZED, "\"/god\" is a CHEAT command and CHEAT commands are not enabled." },
		{ "/broken", ERR_UNCONFIGURED, "\"/broken\": no callable is registered under \"test/not_registered\"." },
	};
	for (const Case &test_case : cases) {
		ERR_PRINT_OFF;
		const Ref<CommandResult> result = server->run(test_case.line);
		ERR_PRINT_ON;
		INFO(test_case.line);
		CHECK(result->get_error() == test_case.error);
		CHECK(result->get_message() == test_case.message);
	}
	CHECK(calls.is_empty());
}

TEST_CASE("[CommandServer] Kinds: enabled_kinds, API typed only with its bit, DEBUG only in debug builds") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	const BitField<Command::CommandKind> defaults = server->get_enabled_kinds();
	CHECK(defaults.has_flag(Command::KIND_CHAT));
	CHECK(defaults.has_flag(Command::KIND_GAMEPLAY));
	CHECK_FALSE(defaults.has_flag(Command::KIND_API));
	CHECK_FALSE(defaults.has_flag(Command::KIND_CHEAT));

	// API: always from code, typed only with the bit.
	CHECK(_run("/cheats enable") == OK);
	CHECK(_run("/cheats enable", true) == ERR_UNAUTHORIZED);
	server->set_enabled_kinds(int64_t(defaults) | Command::KIND_API | Command::KIND_CHEAT);
	CHECK(_run("/cheats enable", true) == OK);
	CHECK(_run("/god", true) == OK);

	server->set_enabled_kinds(Command::KIND_DEBUG);
#ifdef DEBUG_ENABLED
	CHECK(server->get_enabled_kinds().has_flag(Command::KIND_DEBUG));
	CHECK(_run("/noclip") == OK);
#else
	CHECK_FALSE(server->get_enabled_kinds().has_flag(Command::KIND_DEBUG));
	CHECK(_run("/noclip") == ERR_UNAUTHORIZED);
#endif
	CHECK(_run("/reload") == ERR_UNAUTHORIZED);
	CHECK(_run("/dance") == ERR_UNAUTHORIZED);
}

TEST_CASE("[CommandServer] SHORT_VALUES: a domain wins, the first command wins, help is never shadowed") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	TypedArray<Command> list;
	list.push_back(_command("gesture", "", "", { _column("Gesture", Variant::INT, true, Variant(), PackedStringArray({ "Dance", "Reload", "Help", "Bow" })) }, Command::KIND_CHAT, Command::FLAG_SHORT_VALUES));
	Ref<Commands> more;
	more.instantiate();
	more->set_entries(list);
	ERR_PRINT_OFF;
	server->add_commands(more);
	ERR_PRINT_ON;

	CHECK(server->resolve("/dance")->get_full_name() == "emote");
	CHECK(server->resolve("/reload")->get_full_name() == "reload");
	CHECK(server->resolve("/bow")->get_full_name() == "gesture");
	CHECK(server->resolve("/gesture dance")->get_full_name() == "gesture");
	CHECK(_run("/help") == OK);
	CHECK(calls.is_empty());
	server->remove_commands(more);
	CHECK(server->resolve("/bow").is_null());
}

TEST_CASE("[CommandServer] The index follows changes of a registered Command") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	const Ref<Command> reload = server->resolve("/reload");
	REQUIRE(reload.is_valid());
	reload->set_domain("refresh");
	CHECK(server->resolve("/reload").is_null());
	CHECK(server->resolve("/refresh") == reload);
}

TEST_CASE("[CommandServer] Help lists the visible commands, completion follows the line") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	Ref<CommandResult> result = server->run("/help");
	const String help = result->get_value();
	CHECK(help.contains("/item add <ItemName: String> [ItemAmount: int = 1] [TargetInventory: int]"));
	CHECK(help.contains("/emote <Emote: Dance|Laugh|Wave> [Target: int]"));
	CHECK_FALSE(help.contains("/secret"));
	CHECK_FALSE(help.contains("/god"));
	result = server->run("/help item");
	CHECK(String(result->get_value()).begins_with("/item"));
	CHECK_FALSE(String(result->get_value()).contains("/emote"));
	CHECK(_run("/help nothing") == ERR_DOES_NOT_EXIST);

	PackedStringArray all_names = { "broken", "dance", "emote", "help", "item", "laugh", "noclip", "reload", "wave" };
	PackedStringArray help_names = { "broken", "emote", "item", "noclip", "reload" };
#ifndef DEBUG_ENABLED
	// A release build never enables debug commands, so they are not completed.
	all_names.erase("noclip");
	help_names.erase("noclip");
#endif // DEBUG_ENABLED
	CHECK(server->complete("") == all_names);
	CHECK(server->complete("/it") == PackedStringArray({ "item" }));
	CHECK(server->complete("/item ") == PackedStringArray({ "add", "slot" }));
	CHECK(server->complete("/item add ") == PackedStringArray({ "all" }));
	CHECK(server->complete("/item slot ") == PackedStringArray({ "clear", "set" }));
	CHECK(server->complete("/emote ") == PackedStringArray({ "Dance", "Laugh", "Wave" }));
	CHECK(server->complete("/emote L") == PackedStringArray({ "Laugh" }));
	CHECK(server->complete("/item add torch 2 {s").has("{self}"));
	CHECK(server->complete("/cheats ").is_empty());
	CHECK(server->complete("/help ") == help_names);
	CHECK(server->complete("/help i") == PackedStringArray({ "item" }));
}

TEST_CASE("[CommandServer] get_commands() is sorted by the full name") {
	Fixture fixture;
	const TypedArray<Command> list = CommandServer::get_singleton()->get_commands();
	REQUIRE(list.size() > 2);
	for (int i = 1; i < list.size(); i++) {
		CHECK(String(Ref<Command>(list[i - 1])->get_full_name()) <= String(Ref<Command>(list[i])->get_full_name()));
	}
}

static int warning_count = 0;
static void _count_warning(void *, const char *, const char *, int, const char *, const char *, bool, ErrorHandlerType p_type) {
	if (p_type == ERR_HANDLER_WARNING) {
		warning_count++;
	}
}

TEST_CASE("[CommandServer] An index warning is printed once, not on every rebuild") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	TypedArray<Command> list;
	list.push_back(_command("reload", "", ""));
	Ref<Commands> twin;
	twin.instantiate();
	twin->set_entries(list);

	ErrorHandlerList handler;
	handler.errfunc = _count_warning;
	add_error_handler(&handler);
	warning_count = 0;
	ERR_PRINT_OFF;
	server->add_commands(twin);
	CHECK(warning_count == 1);
	// Another edit rebuilds the index with the same duplicate.
	server->resolve("/reload")->set_description("changed");
	server->resolve("/reload");
	CHECK(warning_count == 1);
	server->remove_commands(twin);
	ERR_PRINT_ON;
	remove_error_handler(&handler);
}

TEST_CASE("[CommandServer] History keeps typed lines only, is bounded and saved") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	server->set_history_size(2);
	_run("/reload", true);
	_run("/reload");
	_run("/item", true);
	_run("/item", true);
	_run("/dance", true);
	_run("   ", true);
	CHECK(server->get_history() == PackedStringArray({ "/item", "/dance" }));
	server->set_history_size(1);
	CHECK(server->get_history() == PackedStringArray({ "/dance" }));
	server->set_history_size(100);

	const String path = TestUtils::get_temp_path("command_history.txt");
	server->set_history_path(path);
	server->clear_history();
	_run("/reload", true);
	_run("/item sword", true);
	server->set_history_path(String());
	CHECK(server->get_history().is_empty());
	server->set_history_path(path);
	CHECK(server->get_history() == PackedStringArray({ "/reload", "/item sword" }));
	server->set_history_path(String());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[CommandServer] output_added reports the line, prints of the command and the result in order") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	const int print_id = CallableServer::get_singleton()->register_callable("test/print", callable_mp_static(&_print_hello));
	TypedArray<Command> list;
	list.push_back(_command("print", "", "", {}, Command::KIND_GAMEPLAY, 0, "test/print"));
	Ref<Commands> more;
	more.instantiate();
	more->set_entries(list);
	server->add_commands(more);

	outputs.clear();
	const Callable recorder = callable_mp_static(&_record_output);
	server->connect("output_added", recorder);
	server->run("/print");
	REQUIRE(outputs.size() == 3);
	CHECK(Array(outputs[0]) == Array({ "/print", int(CommandServer::OUTPUT_COMMAND) }));
	CHECK(Array(outputs[1]) == Array({ "hello from the command", int(CommandServer::OUTPUT_INFO) }));
	CHECK(Array(outputs[2]) == Array({ "7", int(CommandServer::OUTPUT_INFO) }));

	outputs.clear();
	server->run("unknown");
	REQUIRE(outputs.size() == 2);
	CHECK(Array(outputs[1]) == Array({ "Unknown command \"/unknown\".", int(CommandServer::OUTPUT_ERROR) }));

	server->disconnect("output_added", recorder);
	server->flush_output();
	outputs.clear();
	print_line("not queued without a listener");
	server->flush_output();
	CHECK(outputs.is_empty());

	server->remove_commands(more);
	CallableServer::get_singleton()->unregister_callable("test/print", print_id);
}

TEST_CASE("[CommandServer] The logger queues engine output with levels, strips ANSI codes and caps the queue") {
	CommandServer *server = CommandServer::get_singleton();
	outputs.clear();
	const Callable recorder = callable_mp_static(&_record_output);
	server->connect("output_added", recorder);
	server->flush_output(); // A listener is connected: the logger is active from now on.

	print_line("\u001b[1mbold\u001b[0m text");
	WARN_PRINT("console warning");
	ERR_PRINT("console error");
	CHECK(outputs.is_empty()); // Queued until the next flush.
	server->flush_output();
	REQUIRE(outputs.size() == 3);
	CHECK(Array(outputs[0]) == Array({ "bold text", int(CommandServer::OUTPUT_INFO) }));
	CHECK(Array(outputs[1]) == Array({ "console warning", int(CommandServer::OUTPUT_WARNING) }));
	CHECK(Array(outputs[2]) == Array({ "console error", int(CommandServer::OUTPUT_ERROR) }));

	outputs.clear();
	for (int i = 0; i < CommandServer::MAX_QUEUED_LINES + 5; i++) {
		CommandServer::queue_output(itos(i), CommandServer::OUTPUT_INFO);
	}
	server->flush_output();
	REQUIRE(outputs.size() == CommandServer::MAX_QUEUED_LINES + 1);
	CHECK(Array(outputs[CommandServer::MAX_QUEUED_LINES - 1])[0] == Variant(itos(CommandServer::MAX_QUEUED_LINES - 1)));
	CHECK(Array(outputs[CommandServer::MAX_QUEUED_LINES]) == Array({ "5 output lines were dropped.", int(CommandServer::OUTPUT_WARNING) }));

#ifdef TOOLS_ENABLED
	// Not queued in the editor. An export template has no editor hint to set.
	outputs.clear();
	Engine::get_singleton()->set_editor_hint(true);
	server->flush_output();
	print_line("editor line");
	Engine::get_singleton()->set_editor_hint(false);
	server->flush_output();
	server->flush_output();
	CHECK(outputs.is_empty());
#endif // TOOLS_ENABLED

	server->disconnect("output_added", recorder);
	outputs.clear();
}

TEST_CASE("[CommandServer] Prints of a listener are not fed back") {
	CommandServer *server = CommandServer::get_singleton();
	outputs.clear();
	const Callable listener = callable_mp_static(&_record_and_print);
	server->connect("output_added", listener);
	server->flush_output();
	print_line("first line");
	server->flush_output();
	server->flush_output();
	server->flush_output();
	REQUIRE(outputs.size() == 1);
	CHECK(Array(outputs[0])[0] == Variant("first line"));
	server->disconnect("output_added", listener);
	outputs.clear();
}

TEST_CASE("[CommandServer] Measurements") {
	Fixture fixture;
	CommandServer *server = CommandServer::get_singleton();
	const int runs = 1000;
	uint64_t start = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < runs; i++) {
		server->run("/item add torch 20 {self}");
	}
	const double run_us = double(OS::get_singleton()->get_ticks_usec() - start) / runs;

	TypedArray<Command> list;
	for (int i = 0; i < 1000; i++) {
		list.push_back(_command("domain" + itos(i), "name", ""));
	}
	Ref<Commands> many;
	many.instantiate();
	many->set_entries(list);
	server->add_commands(many);
	start = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < runs; i++) {
		server->resolve("/domain500 name");
	}
	const double resolve_us = double(OS::get_singleton()->get_ticks_usec() - start) / runs;
	server->remove_commands(many);
	MESSAGE(vformat("Run /item add torch 20 {self}: %.2f us; resolve with 1000 more commands: %.2f us.", run_us, resolve_us));
	CHECK(run_us > 0);
}

} // namespace TestCommandServer
