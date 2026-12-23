/**************************************************************************/
/*  test_application_parameter_server.cpp                                 */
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

TEST_FORCE_LINK(test_application_parameter_server)

#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "core/os/application_parameter_server.h"
#include "core/os/os.h"

#include <initializer_list>

#ifdef WINDOWS_ENABLED
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <shellapi.h>
#endif

namespace TestApplicationParameterServer {

typedef ApplicationParameter Parameter;

// A start of a game with these words, on a server of its own: the one of the engine stays as it is.
struct Start {
	ApplicationParameterServer *server = nullptr;

	Start(std::initializer_list<const char *> p_words) {
		List<String> words;
		for (const char *word : p_words) {
			words.push_back(word);
		}
		server = memnew(ApplicationParameterServer);
		server->set_start(words, "/games");
	}
	// The next start, with the words that this one got.
	explicit Start(const PackedStringArray &p_words) {
		List<String> words;
		for (const String &word : p_words) {
			words.push_back(word);
		}
		server = memnew(ApplicationParameterServer);
		server->set_start(words, "/other");
	}
	~Start() { memdelete(server); }
	ApplicationParameterServer *operator->() const { return server; }

	// All parameters as one text, `name=value:kind` each. Without `=`, there is no value.
	String describe(BitField<Parameter::ParameterKind> p_kinds = Parameter::KIND_ALL) const {
		PackedStringArray texts;
		const TypedArray<ApplicationParameter> parameters = server->get_parameters(p_kinds);
		for (int i = 0; i < parameters.size(); i++) {
			const Ref<ApplicationParameter> parameter = parameters[i];
			texts.push_back(parameter->get_name() + (parameter->has_value() ? "=" + parameter->get_value() : String()) + ":" + itos(parameter->get_kind()));
		}
		return String(", ").join(texts);
	}
};

// Collects the texts of all errors and warnings, and keeps them out of the console.
struct MessageRecorder {
	ErrorHandlerList handler;
	PackedStringArray messages;

	static void _record(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<MessageRecorder *>(p_self)->messages.push_back(String::utf8(p_error) + " " + String::utf8(p_message));
	}

	MessageRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~MessageRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// Splits a line into words, as the system does it before a program starts.
PackedStringArray split_line(const String &p_line) {
	PackedStringArray words;
#ifdef WINDOWS_ENABLED
	int count = 0;
	// The first word is the program, it has other rules.
	LPWSTR *system_words = CommandLineToArgvW((LPCWSTR)("game " + p_line).utf16().get_data(), &count);
	REQUIRE(system_words);
	for (int i = 1; i < count; i++) {
		words.push_back(String::utf16((const char16_t *)system_words[i]));
	}
	LocalFree(system_words);
#else
	String word;
	bool is_word = false;
	bool is_quoted = false;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t character = p_line[i];
		if (character == '\'') {
			is_quoted = !is_quoted;
			is_word = true;
		} else if (is_quoted) {
			word += character;
		} else if (character == ' ') {
			if (is_word) {
				words.push_back(word);
			}
			word = String();
			is_word = false;
		} else {
			if (character == '\\') {
				i++;
			}
			word += p_line[i];
			is_word = true;
		}
	}
	if (is_word) {
		words.push_back(word);
	}
#endif
	return words;
}

TEST_CASE("[ApplicationParameterServer] REQ-1: Every parameter is there in its order") {
	const Start start = { "--verbose", "--max-fps", "30", "--", "--level=2", "--name", "Red Fox", "hero.png" };
	CHECK(start.describe() == "verbose:2, max-fps=30:2, level=2:1, name=Red Fox:1, =hero.png:1");

	const Start plus = { "--headless", "++", "--headless" };
	CHECK(plus.describe() == "headless:2, headless:1");

	const Start empty = {};
	CHECK(empty.describe() == "");
}

TEST_CASE("[ApplicationParameterServer] REQ-2: A parameter is found with and without its dashes") {
	const Start start = { "--headless", "--", "--level=2", "-fast" };
	CHECK(start->has_parameter("level"));
	CHECK(start->has_parameter("-level"));
	CHECK(start->has_parameter("--level"));
	CHECK(start->has_parameter("fast"));
	CHECK(start->has_parameter("--fast"));
	CHECK(start->has_parameter("headless"));

	CHECK_FALSE(start->has_parameter("Level"));
	CHECK_FALSE(start->has_parameter("lev"));
	CHECK_FALSE(start->has_parameter("level=2"));
	CHECK_FALSE_MESSAGE(start->has_parameter("fullscreen"), "The engine knows it, but it was not passed.");
	CHECK_FALSE_MESSAGE(start->has_parameter(""), "There is no word without a name.");
	CHECK_FALSE(start->has_parameter("--"));
}

TEST_CASE("[ApplicationParameterServer] REQ-3: A missing parameter gives the default") {
	const Start start = { "--", "--name=Fox", "--level" };
	CHECK(start->get_value("name") == Variant("Fox"));
	CHECK(start->get_value("name", "Player") == Variant("Fox"));

	CHECK(start->get_value("color", "red") == Variant("red"));
	CHECK(start->get_value("color", 7) == Variant(7));
	CHECK(start->get_value("color", true) == Variant(true));
	CHECK(start->get_value("color") == Variant(""));
	CHECK(start->get_parameter("color").is_null());
	CHECK(start->get_values("color").is_empty());

	// Passed, but without a value.
	CHECK(start->get_value("level", "1") == Variant("1"));
	CHECK(start->get_value("level", 1) == Variant(1));
	CHECK(start->get_value("level") == Variant(""));
}

TEST_CASE("[ApplicationParameterServer] REQ-4: Both forms give the same value") {
	const Start equals = { "--", "--level=2", "--offset=-5" };
	const Start next_word = { "--", "--level", "2", "--offset", "-5" };
	CHECK(equals.describe() == "level=2:1, offset=-5:1");
	CHECK(next_word.describe() == equals.describe());

	const Start before_separator = { "--level", "2", "--offset", "-5" };
	CHECK(before_separator.describe() == equals.describe());

	const Start switches = { "--", "--hardcore", "--level", "2" };
	CHECK(switches.describe() == "hardcore:1, level=2:1");
}

TEST_CASE("[ApplicationParameterServer] REQ-5: Special characters stay, an empty value is a value") {
	const Start start = { "--", "--a=x = \"y\" 'z'", "--b", " two  words ", "--c=", "--d", "", "--e=1%202", "--f" };
	CHECK(start->get_value("a") == Variant("x = \"y\" 'z'"));
	CHECK(start->get_value("b") == Variant(" two  words "));
	CHECK(start->get_value("e") == Variant("1 2"));

	CHECK(start->get_parameter("c")->has_value());
	CHECK(start->get_value("c", "default") == Variant(""));
	CHECK(start->get_parameter("d")->has_value());
	CHECK(start->get_value("d", "default") == Variant(""));
	CHECK_FALSE(start->get_parameter("f")->has_value());
	CHECK(start->get_value("f", "default") == Variant("default"));

	const Start before_separator = { "--a= x ", "--b", " y " };
	CHECK(before_separator->get_value("a") == Variant(" x "));
	CHECK(before_separator->get_value("b") == Variant(" y "));
}

TEST_CASE("[ApplicationParameterServer] REQ-6: The default decides the type") {
	const Start start = { "--", "--int=42", "--negative", "-5", "--float=1.5", "--yes=true", "--one=1", "--no=false", "--zero=0", "--switch",
		"--text=abc", "--empty=", "--big=99999999999999999999", "--huge=1e999" };

	SUBCASE("Texts that fit") {
		MessageRecorder recorder;
		CHECK(start->get_value("int", 1) == Variant(42));
		CHECK(start->get_value("int", 1.0) == Variant(42.0));
		CHECK(start->get_value("int", "") == Variant("42"));
		CHECK(start->get_value("negative", 1) == Variant(-5));
		CHECK(start->get_value("float", 1.0) == Variant(1.5));
		CHECK(start->get_value("yes", false) == Variant(true));
		CHECK(start->get_value("one", false) == Variant(true));
		CHECK(start->get_value("no", true) == Variant(false));
		CHECK(start->get_value("zero", true) == Variant(false));
		CHECK(start->get_value("switch", false) == Variant(true));
		CHECK(recorder.messages.is_empty());
	}

	SUBCASE("Texts that do not fit give the default and one warning each") {
		MessageRecorder recorder;
		CHECK(start->get_value("text", 7) == Variant(7));
		CHECK(start->get_value("text", 7.5) == Variant(7.5));
		CHECK(start->get_value("text", true) == Variant(true));
		CHECK(start->get_value("float", 7) == Variant(7));
		CHECK(start->get_value("empty", 7) == Variant(7));
		CHECK(start->get_value("empty", false) == Variant(false));
		CHECK(start->get_value("big", 7) == Variant(7));
		CHECK(start->get_value("huge", 7.5) == Variant(7.5));
		CHECK(recorder.messages.size() == 8);
	}

	SUBCASE("A default of another type is an error") {
		MessageRecorder recorder;
		CHECK(start->get_value("int", Vector2(1, 2)) == Variant(Vector2(1, 2)));
		CHECK(start->get_value("missing", Vector2(1, 2)) == Variant(Vector2(1, 2)));
		CHECK(recorder.messages.size() == 2);
	}
}

TEST_CASE("[ApplicationParameterServer] REQ-7: The last value counts, all can be read") {
	const Start start = { "--", "--level=1", "--mod", "a", "--level", "2", "--mod", "--mod=b" };
	CHECK(start->get_value("level", 0) == Variant(2));
	CHECK(start->get_values("level") == PackedStringArray({ "1", "2" }));
	CHECK_MESSAGE(start->get_values("mod") == PackedStringArray({ "a", "b" }), "The one without a value is left out.");
}

TEST_CASE("[ApplicationParameterServer] REQ-8: The short and the long name are the same") {
	const Start short_names = { "-v", "-l", "de" };
	CHECK(short_names.describe() == "verbose:2, language=de:2");
	CHECK(short_names->has_parameter("v"));
	CHECK(short_names->has_parameter("--verbose"));
	CHECK(short_names->get_value("language") == Variant("de"));

	const Start long_names = { "--verbose", "--language", "de" };
	CHECK(long_names.describe() == short_names.describe());
	CHECK(long_names->has_parameter("-v"));
	CHECK(long_names->get_value("l") == Variant("de"));

	const Start other_dashes = { "--v", "-verbose" };
	CHECK_MESSAGE(other_dashes.describe() == "v:1, verbose:1", "The engine does not know these.");

	const Start of_game = { "--", "-v" };
	CHECK(of_game->has_parameter("v"));
	CHECK_FALSE_MESSAGE(of_game->has_parameter("verbose"), "Only the engine has short names.");
}

TEST_CASE("[ApplicationParameterServer] REQ-9: Words without a name can be read in their order") {
	const Start start = { "--", "a.png", "--level=2", "b.png", "-5", "--" };
	CHECK(start->get_values("") == PackedStringArray({ "a.png", "b.png", "-5", "--" }));
	CHECK(start->get_value("") == Variant("--"));
	CHECK(start->has_parameter(""));
	CHECK(start->get_parameter("")->get_name() == "");
}

TEST_CASE("[ApplicationParameterServer] REQ-10: What the engine uses is never a value of the game") {
	const Start scene = { "--custom", "foo.tscn" };
	CHECK(scene.describe() == "custom:1, =foo.tscn:2");
	const Start project = { "--custom", "project.godot" };
	CHECK(project.describe() == "custom:1, =project.godot:2");
	const Start engine_name = { "--custom", "--max-fps", "30" };
	CHECK(engine_name.describe() == "custom:1, max-fps=30:2");
	const Start separator = { "--custom", "--", "foo" };
	CHECK(separator.describe() == "custom:1, =foo:1");

	const Start second_file = { "--scene", "main.tscn", "--custom", "foo.tscn" };
	CHECK_MESSAGE(second_file.describe() == "scene=main.tscn:2, custom=foo.tscn:1", "The engine has its scene already.");
	const Start after_separator = { "--", "--custom", "foo.tscn" };
	CHECK(after_separator.describe() == "custom=foo.tscn:1");

	const Start dash = { "--scene", "--level", "--log-file", "--odd" };
	CHECK_MESSAGE(dash.describe() == "scene:2, level:1, log-file=--odd:2", "As the engine reads them.");
	const Start equals = { "--max-fps=30" };
	CHECK_MESSAGE(equals.describe() == "max-fps=30:1", "The engine does not use this form.");

	const Start both = { "--path", "game", "--", "--path", "own" };
	CHECK(both->get_value("path") == Variant("own"));
	CHECK(both->get_value("path", Variant(), Parameter::KIND_GAME) == Variant("own"));
	CHECK(both->get_value("path", Variant(), Parameter::KIND_ENGINE) == Variant("game"));

#ifdef TOOLS_ENABLED
	const Start exported = { "--export-release", "Web", "out/index.html" };
	CHECK(exported.describe() == "export-release=Web:2, =out/index.html:2");
#endif
}

TEST_CASE("[ApplicationParameterServer] REQ-11: The filter gives game, engine and editor") {
	const Start start = { "--remote-debug", "tcp://127.0.0.1:6007", "--editor-pid", "12", "--wid", "34", "--embedded", "--headless", "--", "--level=2" };
	CHECK(start.describe(Parameter::KIND_EDITOR) == "remote-debug=tcp://127.0.0.1:6007:4, editor-pid=12:4, wid=34:4, embedded:4");
	CHECK(start.describe(Parameter::KIND_ENGINE) == "headless:2");
	CHECK(start.describe(Parameter::KIND_GAME) == "level=2:1");
	CHECK(start.describe(Parameter::ParameterKind(Parameter::KIND_GAME | Parameter::KIND_ENGINE)) == "headless:2, level=2:1");
	CHECK(start.describe(Parameter::ParameterKind(0)) == "");

	CHECK(start->has_parameter("wid", Parameter::KIND_EDITOR));
	CHECK_FALSE(start->has_parameter("wid", Parameter::KIND_GAME));
	CHECK(start->get_parameter("level", Parameter::KIND_ENGINE).is_null());
	CHECK(start->get_values("level", Parameter::KIND_ENGINE).is_empty());
}

TEST_CASE("[ApplicationParameterServer] REQ-5, REQ-12: The formatted list gives the same parameters") {
	const Start start = { "-v", "--max-fps", "30", "--custom", "main.tscn", "--early= x ", "++", "--level=2", "--name", "Red Fox", "--a=x = \"y\" 'z'",
		"--empty=", "--next", "", "--folder=C:\\my games\\", "--quote", "\\\"", "--offset", "-5", "--hardcore", "--", "hero.png" };
	const PackedStringArray arguments = start->to_arguments();
	CHECK(arguments == PackedStringArray({ "-v", "--max-fps", "30", "--custom", "main.tscn", "--early= x ", "--", "--level=2", "--name", "Red Fox", "--a=x = \"y\" 'z'", "--empty=", "--next", "", "--folder=C:\\my games\\", "--quote", "\\\"", "--offset", "-5", "--hardcore", "--", "hero.png" }));

	const Start again(arguments);
	CHECK(again.describe() == start.describe());
	CHECK(again->to_arguments() == arguments);

	const Start empty = {};
	CHECK(empty->to_arguments().is_empty());
	CHECK(start->to_arguments(Parameter::ParameterKind(0)).is_empty());
	CHECK(start->to_arguments(Parameter::KIND_ENGINE) == PackedStringArray({ "-v", "--max-fps", "30", "main.tscn" }));
}

TEST_CASE("[ApplicationParameterServer] REQ-12: A relative path becomes a full one") {
	const Start relative = { "--path", "../dungeon", "--", "--path", "own" };
	CHECK(relative->to_arguments() == PackedStringArray({ "--path", "/dungeon", "--", "--path", "own" }));
	const Start full = { "--path", "/home/me/dungeon" };
	CHECK(full->to_arguments() == PackedStringArray({ "--path", "/home/me/dungeon" }));
	const Start twice = { "--path", "a", "--path", "b" };
	CHECK(twice->to_arguments() == PackedStringArray({ "--path", "/games/a", "--path", "/games/a/b" }));
}

TEST_CASE("[ApplicationParameterServer] REQ-13: The line gives the same words") {
	const Start start = { "--max-fps", "30", "--", "--level=2", "--name", "Red Fox", "--hardcore" };
#ifdef WINDOWS_ENABLED
	CHECK(start->to_command_line() == "--max-fps 30 -- --level=2 --name \"Red Fox\" --hardcore");
	CHECK(ApplicationParameterServer::quote_word("a\"b") == "\"a\\\"b\"");
	CHECK(ApplicationParameterServer::quote_word("C:\\my games\\") == "\"C:\\my games\\\\\"");
	CHECK(ApplicationParameterServer::quote_word("C:\\games\\") == "C:\\games\\");
	CHECK(ApplicationParameterServer::quote_word("") == "\"\"");
#else
	CHECK(start->to_command_line() == "--max-fps 30 -- --level=2 --name 'Red Fox' --hardcore");
	CHECK(ApplicationParameterServer::quote_word("it's") == "'it'\\''s'");
	CHECK(ApplicationParameterServer::quote_word("a\\b") == "'a\\b'");
	CHECK(ApplicationParameterServer::quote_word("") == "''");
#endif
	CHECK(split_line(start->to_command_line()) == start->to_arguments());

	const Start special = { "--log-file", "a b.txt", "--", "--a=x = \"y\" 'z'", "--b", "", "--c=", "--d=C:\\my games\\", "--e", "\\\"", "--f", "\\\\\" \\\\",
		"--g=$HOME & | < > * ? ; ! ( ) ` ~ #", "--h", "tab\there", "=i", "\"" };
	CHECK(split_line(special->to_command_line()) == special->to_arguments());

	const Start empty = {};
	CHECK(empty->to_command_line() == "");
}

TEST_CASE("[ApplicationParameterServer] REQ-14: The connection to the editor is left out") {
	const Start start = { "--remote-debug", "tcp://127.0.0.1:6007", "--headless", "--wid", "34", "--embedded", "--", "--level=2" };
	CHECK(start->to_arguments() == PackedStringArray({ "--headless", "--", "--level=2" }));
	CHECK(start->to_command_line() == "--headless -- --level=2");
	CHECK(start->to_arguments(Parameter::KIND_ALL) == PackedStringArray({ "--remote-debug", "tcp://127.0.0.1:6007", "--headless", "--wid", "34", "--embedded", "--", "--level=2" }));
	CHECK(start->to_command_line(Parameter::KIND_ALL) == "--remote-debug tcp://127.0.0.1:6007 --headless --wid 34 --embedded -- --level=2");
	CHECK(start->to_command_line(Parameter::KIND_EDITOR) == "--remote-debug tcp://127.0.0.1:6007 --wid 34 --embedded");

	// Without the words in between, a file must not become the value of the switch.
	const Start between = { "--hardcore", "--wid", "34", "a.png", "b.png" };
	const Start again(between->to_arguments());
	CHECK(again->to_arguments() == PackedStringArray({ "a.png", "b.png", "--hardcore" }));
	CHECK(again->get_values("") == between->get_values(""));
	CHECK_FALSE(again->get_parameter("hardcore")->has_value());
}

TEST_CASE("[ApplicationParameterServer] REQ-15: A script cannot change anything") {
	const Start start = { "--", "--level=2", "--name=Fox" };
	const String before = start.describe();

	TypedArray<ApplicationParameter> parameters = start->get_parameters();
	parameters.clear();
	CHECK(start.describe() == before);

	Ref<ApplicationParameter> level = start->get_parameter("level");
	REQUIRE(level.is_valid());
	level->set("name", "other");
	level->set("value", "3");
	level->set("kind", Parameter::KIND_ENGINE);
	CHECK(start.describe() == before);

	for (const char *method : { "set_name", "set_value", "set_kind" }) {
		CHECK_FALSE(ClassDB::has_method("ApplicationParameter", method));
	}
	for (const char *method : { "set_start", "parse" }) {
		CHECK_FALSE(ClassDB::has_method("ApplicationParameterServer", method));
	}

	Ref<ApplicationParameter> own;
	own.instantiate();
	CHECK(own->get_name() == "");
	CHECK(own->get_value() == "");
	CHECK(own->get_kind() == Parameter::KIND_GAME);
	CHECK_FALSE(own->has_value());
}

TEST_CASE("[ApplicationParameterServer] REQ-16: No message shows a value") {
	const Start start = { "--", "--token=secret" };
	CHECK(start->get_parameter("token")->to_string() == "<ApplicationParameter --token>");

	MessageRecorder recorder;
	start->get_value("token", 1);
	start->get_value("token", 1.0);
	start->get_value("token", false);
	start->get_value("token", Vector2());
	REQUIRE(recorder.messages.size() == 4);
	for (const String &message : recorder.messages) {
		CHECK(message.contains("token"));
		CHECK_FALSE(message.contains("secret"));
	}
}

TEST_CASE("[ApplicationParameterServer] REQ-16: Values can be hidden in the line") {
	const Start start = { "-l", "de", "--", "--name", "Red Fox", "--token=secret", "--name=Wolf", "--hardcore", "hero.png" };
	CHECK(start->to_command_line(Parameter::KIND_ALL, { "name", "--token", "hardcore", "missing" }) == "-l de -- --name *** --token=*** --name=*** --hardcore hero.png");
	CHECK(start->to_command_line(Parameter::KIND_ENGINE, { "language" }) == "-l ***");
	CHECK(start->to_command_line(Parameter::KIND_ENGINE, { "name" }) == "-l de");

	const Start password = { "--remote-fs-password", "secret", "--remote-fs-password=secret", "--", "--remote-fs-password", "secret" };
	CHECK(password->to_command_line() == "--remote-fs-password *** --remote-fs-password=*** -- --remote-fs-password ***");
	CHECK_MESSAGE(password->to_arguments().has("secret"), "The next start needs the real value.");
}

TEST_CASE("[ApplicationParameterServer] REQ-24: The two lists of OS stay the same") {
	const List<String> arguments = OS::get_singleton()->get_cmdline_args();
	const List<String> user_arguments = OS::get_singleton()->get_cmdline_user_args();

	const Start start = { "--verbose", "--", "--level=2" };
	CHECK(start.describe() == "verbose:2, level=2:1");

	const List<String> arguments_after = OS::get_singleton()->get_cmdline_args();
	const List<String> user_arguments_after = OS::get_singleton()->get_cmdline_user_args();
	REQUIRE(arguments_after.size() == arguments.size());
	REQUIRE(user_arguments_after.size() == user_arguments.size());
	const List<String>::Element *E = arguments.front();
	for (const String &argument : arguments_after) {
		CHECK(argument == E->get());
		E = E->next();
	}
	E = user_arguments.front();
	for (const String &argument : user_arguments_after) {
		CHECK(argument == E->get());
		E = E->next();
	}
}

} // namespace TestApplicationParameterServer
