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
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/command_server.h"

namespace TestCommandServer {

static Array calls_log;
static Array outputs;

static String _join(const String &p_a, const String &p_b) {
	return p_a + p_b;
}

static void _move(const Vector3 &p_to, double p_speed, bool p_run) {
	calls_log.push_back(Array({ p_to, p_speed, p_run }));
}

static int _print_hello() {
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

static PackedStringArray _names(const TypedArray<Command> &p_commands) {
	PackedStringArray names;
	for (int i = 0; i < p_commands.size(); i++) {
		names.push_back(Ref<Command>(p_commands[i])->get_name());
	}
	return names;
}

static void _set_availability(CommandServer::Availability p_availability) {
	ProjectSettings::get_singleton()->set_setting(CommandServer::SETTING_AVAILABILITY, p_availability);
}

TEST_CASE("[CommandServer] Tokenizer splits on spaces and keeps quoted words") {
	Vector<String> tokens;
	String error;
	CHECK(CommandServer::tokenize("give  \"red potion\"\t5", tokens, error) == OK);
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[0] == "give");
	CHECK(tokens[1] == "red potion");
	CHECK(tokens[2] == "5");

	CHECK(CommandServer::tokenize("say \"a \\\"b\\\" \\\\c\" \"\"", tokens, error) == OK);
	REQUIRE(tokens.size() == 3);
	CHECK(tokens[1] == "a \"b\" \\c");
	CHECK(tokens[2] == "");

	CHECK(CommandServer::tokenize("   ", tokens, error) == OK);
	CHECK(tokens.is_empty());

	CHECK(CommandServer::tokenize("say \"open", tokens, error) == ERR_PARSE_ERROR);
	CHECK(!error.is_empty());
}

TEST_CASE("[CommandServer] Token conversion by parameter type") {
	Variant value;
	CHECK(CommandServer::convert_token("42", Variant::INT, value));
	CHECK(value == Variant(42));
	CHECK_FALSE(CommandServer::convert_token("4x", Variant::INT, value));
	CHECK(CommandServer::convert_token("2.5", Variant::FLOAT, value));
	CHECK(value == Variant(2.5));
	CHECK_FALSE(CommandServer::convert_token("abc", Variant::FLOAT, value));
	CHECK(CommandServer::convert_token("on", Variant::BOOL, value));
	CHECK(value == Variant(true));
	CHECK(CommandServer::convert_token("0", Variant::BOOL, value));
	CHECK(value == Variant(false));
	CHECK_FALSE(CommandServer::convert_token("maybe", Variant::BOOL, value));
	CHECK(CommandServer::convert_token("1, 2,3", Variant::VECTOR3, value));
	CHECK(value == Variant(Vector3(1, 2, 3)));
	CHECK(CommandServer::convert_token("4,5", Variant::VECTOR2I, value));
	CHECK(value == Variant(Vector2i(4, 5)));
	CHECK_FALSE(CommandServer::convert_token("1,2.5", Variant::VECTOR2I, value));
	CHECK_FALSE(CommandServer::convert_token("1,2", Variant::VECTOR3, value));
	CHECK(CommandServer::convert_token("-2147483648,2147483647", Variant::VECTOR2I, value));
	CHECK(value == Variant(Vector2i(INT32_MIN, INT32_MAX)));
	CHECK_FALSE(CommandServer::convert_token("2147483648,0", Variant::VECTOR2I, value));
	CHECK(CommandServer::convert_token("9223372036854775807", Variant::INT, value));
	CHECK(value == Variant(INT64_MAX));
	CHECK(CommandServer::convert_token("-0009223372036854775808", Variant::INT, value));
	CHECK(value == Variant(INT64_MIN));
	CHECK_FALSE(CommandServer::convert_token("9223372036854775808", Variant::INT, value));
	CHECK_FALSE(CommandServer::convert_token("99999999999999999999", Variant::INT, value));
	CHECK(CommandServer::convert_token("hero", Variant::STRING_NAME, value));
	CHECK(value.get_type() == Variant::STRING_NAME);
	CHECK_FALSE(CommandServer::convert_token("#fff", Variant::COLOR, value));
}

TEST_CASE("[CommandServer] Parameters and defaults come from the method info") {
	CommandServer *server = CommandServer::get_singleton();
	Object *object = memnew(Object);
	CHECK(server->add_command("plural", Callable(object, "tr_n"), "Plural form").is_valid());

	const Ref<Command> command = server->get_command("plural");
	REQUIRE(command.is_valid());
	const Array parameters = command->get_parameters();
	REQUIRE(parameters.size() == 4);
	CHECK(Dictionary(parameters[2])["type"] == Variant(Variant::INT));
	CHECK(Dictionary(parameters[2])["name"] == Variant("n"));
	CHECK_FALSE(Dictionary(parameters[2]).has("default"));
	CHECK(Dictionary(parameters[3]).has("default"));
	CHECK(command->get_usage().begins_with("plural <message: StringName>"));
	CHECK(command->get_description() == "Plural form");
	CHECK(command->get_name() == "plural");

	Ref<CommandResult> result = server->execute("plural apple apples 2");
	CHECK(result->is_ok());
	CHECK(result->get_value() == Variant("apples"));

	result = server->execute("plural apple apples two");
	CHECK(result->get_error() == ERR_INVALID_PARAMETER);
	CHECK(result->get_message().contains("\"n\""));
	CHECK(server->execute("plural apple")->get_error() == ERR_INVALID_PARAMETER);
	CHECK(server->execute("plural a b 1 c d")->get_error() == ERR_INVALID_PARAMETER);

	// Bound arguments fill the last parameters.
	CHECK(server->add_command("plural_one", Callable(object, "tr_n").bind(1, StringName())).is_valid());
	CHECK(server->get_command("plural_one")->get_parameters().size() == 2);
	CHECK(server->execute("plural_one apple apples")->get_value() == Variant("apple"));

	CHECK(server->remove_command("plural"));
	CHECK(server->remove_command("plural_one"));
	memdelete(object);
}

TEST_CASE("[CommandServer] The parameters override and untyped callables") {
	CommandServer *server = CommandServer::get_singleton();
	calls_log.clear();
	Array parameters;
	parameters.push_back(Dictionary({ { "name", "to" }, { "type", Variant::VECTOR3 } }));
	parameters.push_back(Dictionary({ { "name", "speed" }, { "type", Variant::FLOAT }, { "default", 1.5 } }));
	parameters.push_back(Dictionary({ { "name", "run" }, { "type", Variant::BOOL }, { "default", false }, { "hint", "Run instead of walk" } }));
	CHECK(server->add_command("move", callable_mp_static(&_move), "", 0, parameters).is_valid());
	CHECK(server->execute("move 1,2,3 2 on")->is_ok());
	CHECK(server->execute("move 4,5,6")->is_ok());
	REQUIRE(calls_log.size() == 2);
	CHECK(Array(calls_log[0]) == Array({ Vector3(1, 2, 3), 2.0, true }));
	CHECK(Array(calls_log[1]) == Array({ Vector3(4, 5, 6), 1.5, false }));
	CHECK(server->execute("move 1,2")->get_error() == ERR_INVALID_PARAMETER);

	ERR_PRINT_OFF;
	Array broken;
	broken.push_back(5);
	CHECK(server->add_command("broken", callable_mp_static(&_move), "", 0, broken).is_null());
	ERR_PRINT_ON;
	CHECK_FALSE(server->has_command("broken"));

	// callable_mp has no method info: every token is a String.
	CHECK(server->add_command("join", callable_mp_static(&_join)).is_valid());
	CHECK(server->execute("join a \"b c\"")->get_value() == Variant("ab c"));
	CHECK(server->execute("join a")->get_error() == ERR_INVALID_PARAMETER);
	CHECK(server->get_command("join")->get_usage() == "join <arg1: String> <arg2: String>");

	server->remove_command("move");
	server->remove_command("join");
	calls_log.clear();
}

TEST_CASE("[CommandServer] Availability gate and cheats") {
	CommandServer *server = CommandServer::get_singleton();
	CHECK(server->add_command("god", callable_mp_static(&_print_hello), "God mode", Command::COMMAND_CHEAT).is_valid());
	CHECK_FALSE(server->is_cheats_enabled());
	CHECK(server->execute("god")->get_error() == ERR_UNAUTHORIZED);
	CHECK(server->complete("go").is_empty());
	server->set_cheats_enabled(true);
	CHECK(server->execute("god")->get_value() == Variant(7));
	CHECK(server->complete("go") == PackedStringArray({ "god" }));

	_set_availability(CommandServer::AVAILABILITY_NEVER);
	CHECK_FALSE(server->is_available());
	CHECK(server->execute("god")->get_error() == ERR_UNAVAILABLE);
	_set_availability(CommandServer::AVAILABILITY_ALWAYS);
	CHECK(server->is_available());
	CHECK(server->execute("god")->is_ok());
	_set_availability(CommandServer::AVAILABILITY_DEBUG_ONLY);
#ifdef DEBUG_ENABLED
	CHECK(server->is_available());
#endif

	server->set_cheats_enabled(false);
	server->remove_command("god");
}

TEST_CASE("[CommandServer] Name collisions, freed objects, hidden commands and unknown names") {
	CommandServer *server = CommandServer::get_singleton();
	Object *object = memnew(Object);
	CHECK(server->add_command("plural", Callable(object, "tr_n")).is_valid());
	ERR_PRINT_OFF;
	CHECK(server->add_command("plural", callable_mp_static(&_join)).is_null());
	CHECK(server->add_command("two words", callable_mp_static(&_join)).is_null());
	CHECK(server->add_command("empty", Callable()).is_null());
	ERR_PRINT_ON;

	memdelete(object);
	CHECK_FALSE(server->has_command("plural"));
	CHECK(server->execute("plural a b 2")->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(server->add_command("plural", callable_mp_static(&_join)).is_valid());

	CHECK(server->add_command("secret", callable_mp_static(&_join), "", Command::COMMAND_HIDDEN).is_valid());
	CHECK(server->add_command("print", callable_mp_static(&_print_hello)).is_valid());
	CHECK(_names(server->get_commands()) == PackedStringArray({ "plural", "print" }));
	CHECK(_names(server->get_commands(true)) == PackedStringArray({ "plural", "print", "secret" }));
	CHECK(server->complete("p") == PackedStringArray({ "plural", "print" }));
	CHECK(server->complete("s").is_empty());
	CHECK(server->complete("print x").is_empty());
	CHECK(server->execute("secret a b")->is_ok());
	CHECK(server->get_command("missing").is_null());

	Ref<CommandResult> result = server->execute("nothing here");
	CHECK(result->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(result->get_message() == "Unknown command \"nothing\".");
	result = server->execute("say \"open");
	CHECK(result->get_error() == ERR_PARSE_ERROR);
	CHECK(result->get_message() == "Missing closing quote.");

	// No method info and no argument count: a call error is reported, not printed.
	Object *target = memnew(Object);
	CHECK(server->add_command("missing_method", Callable(target, "no_such_method")).is_valid());
	ERR_PRINT_OFF;
	result = server->execute("missing_method");
	CHECK(result->get_error() == ERR_SCRIPT_FAILED);
	CHECK(result->get_message().contains("no_such_method"));
	ERR_PRINT_ON;
	memdelete(target);

	server->remove_command("plural");
	server->remove_command("secret");
	server->remove_command("print");
}

TEST_CASE("[CommandServer] History is bounded and skips repeated lines") {
	CommandServer *server = CommandServer::get_singleton();
	server->clear_history();
	CHECK(server->get_history_size() == 100);
	server->set_history_size(2);
	server->execute("first");
	server->execute("second");
	server->execute("second");
	server->execute("third");
	server->execute("   ");
	CHECK(server->get_history() == PackedStringArray({ "second", "third" }));
	server->set_history_size(1);
	CHECK(server->get_history() == PackedStringArray({ "third" }));
	server->set_history_size(100);
	server->clear_history();
	CHECK(server->get_history().is_empty());
}

TEST_CASE("[CommandServer] output_added reports the line, prints of the command and the result in order") {
	CommandServer *server = CommandServer::get_singleton();
	outputs.clear();
	const Callable recorder = callable_mp_static(&_record_output);
	server->connect("output_added", recorder);
	CHECK(server->add_command("print", callable_mp_static(&_print_hello)).is_valid());

	server->execute("print");
	REQUIRE(outputs.size() == 3);
	CHECK(Array(outputs[0]) == Array({ "print", int(CommandServer::OUTPUT_COMMAND) }));
	CHECK(Array(outputs[1]) == Array({ "hello from the command", int(CommandServer::OUTPUT_INFO) }));
	CHECK(Array(outputs[2]) == Array({ "7", int(CommandServer::OUTPUT_INFO) }));

	outputs.clear();
	server->execute("unknown");
	REQUIRE(outputs.size() == 2);
	CHECK(Array(outputs[1]) == Array({ "Unknown command \"unknown\".", int(CommandServer::OUTPUT_ERROR) }));

	server->disconnect("output_added", recorder);
	server->flush_output();
	outputs.clear();
	print_line("not queued without a listener");
	server->flush_output();
	CHECK(outputs.is_empty());

	server->remove_command("print");
	server->clear_history();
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

	// Not queued in the editor.
	outputs.clear();
	Engine::get_singleton()->set_editor_hint(true);
	server->flush_output();
	print_line("editor line");
	Engine::get_singleton()->set_editor_hint(false);
	server->flush_output();
	server->flush_output();
	CHECK(outputs.is_empty());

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

} // namespace TestCommandServer
