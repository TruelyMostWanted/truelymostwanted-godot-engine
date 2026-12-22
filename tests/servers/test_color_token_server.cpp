/**************************************************************************/
/*  test_color_token_server.cpp                                           */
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

TEST_FORCE_LINK(test_color_token_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "servers/color_tokens/color_token_server.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestColorTokenServer {

static const Color unknown_color = Color(1, 0, 1, 1);
static const Color ink_light = Color(0.25, 0.125, 0);
static const Color ink_dark = Color(0.75, 0.875, 1);
// The common name "text", from the class page of ColorTokens.
static const Color text_light = Color::html("1B1F24");
static const Color text_dark = Color::html("E8EAED");

// Collects the messages of errors and warnings, and keeps them out of the console.
struct MessageRecorder {
	ErrorHandlerList handler;
	Vector<String> errors;
	Vector<String> warnings;

	static void record(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		MessageRecorder *self = static_cast<MessageRecorder *>(p_self);
		const String message = String::utf8(p_message && p_message[0] ? p_message : p_error);
		(p_type == ERR_HANDLER_WARNING ? self->warnings : self->errors).push_back(message);
	}

	MessageRecorder() {
		handler.errfunc = record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~MessageRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// Sets a project setting and puts the old value back.
struct SettingOverride {
	String name;
	Variant before;

	SettingOverride(const String &p_name, const Variant &p_value) :
			name(p_name), before(GLOBAL_GET(p_name)) {
		ProjectSettings::get_singleton()->set_setting(name, p_value);
	}
	~SettingOverride() {
		ProjectSettings::get_singleton()->set_setting(name, before);
	}
};

// A server of its own, so the one of the engine keeps its state.
struct ServerScope {
	ColorTokenServer *server = memnew(ColorTokenServer);

	ColorTokenServer *operator->() const { return server; }
	~ServerScope() { memdelete(server); }
};

// A system that tells its look and has a window.
class SystemDisplayServer : public DisplayServerMock {
	GDSOFTCLASS(SystemDisplayServer, DisplayServerMock);

public:
	bool supported = true;
	bool dark = false;
	bool focused = true;
	Callable theme_callback;

	virtual bool is_dark_mode_supported() const override { return supported; }
	virtual bool is_dark_mode() const override { return dark; }
	virtual bool window_is_focused(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return focused; }
	virtual void set_system_theme_change_callback(const Callable &p_callable) override { theme_callback = p_callable; }
};

// Only for tests without [SceneTree]: those have no display server and no input that this could replace.
struct SystemScope {
	Input *input = nullptr;
	SystemDisplayServer *display_server = nullptr;

	SystemDisplayServer *operator->() const { return display_server; }

	SystemScope() {
		REQUIRE(DisplayServer::get_singleton() == nullptr);
		if (!Input::get_singleton()) {
			input = memnew(Input);
		}
		display_server = memnew(SystemDisplayServer);
	}
	~SystemScope() {
		memdelete(display_server);
		if (input) {
			memdelete(input);
		}
	}
};

struct EditorHintScope {
	bool before = Engine::get_singleton()->is_editor_hint();

	EditorHintScope() { Engine::get_singleton()->set_editor_hint(true); }
	~EditorHintScope() { Engine::get_singleton()->set_editor_hint(before); }
};

// Writes down in which order the callbacks and the signal arrive, and which color they see.
struct CallRecorder {
	static inline Vector<String> calls;
	static inline ColorTokenServer *server = nullptr;
	static inline Color seen_ink;

	static void first() {
		calls.push_back("first");
		seen_ink = server->get_color("ink");
	}
	static void second() { calls.push_back("second"); }
	static void on_signal() { calls.push_back("signal"); }
	static void remove_itself() {
		calls.push_back("remove_itself");
		server->remove_listener(callable_mp_static(&CallRecorder::remove_itself));
	}
};

static Ref<ColorTokens> create_ink_tokens() {
	Ref<ColorTokens> tokens;
	tokens.instantiate();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, ink_light);
	tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, ink_dark);
	return tokens;
}

TEST_CASE("[ColorTokenServer] The engine has one and it is a singleton for scripts (REQ-1)") {
	REQUIRE(ColorTokenServer::get_singleton() != nullptr);
	CHECK(Engine::get_singleton()->get_singleton_object("ColorTokenServer") == ColorTokenServer::get_singleton());
}

TEST_CASE("[ColorTokenServer] Without a resource the common names have colors (REQ-1)") {
	ServerScope server;
	MessageRecorder messages;
	CHECK(server->get_mode() == ColorTokenServer::MODE_SYSTEM);
	CHECK(server->get_tokens().is_null());
	CHECK(server->get_token_names() == ColorTokens::create_default()->get_token_names());
	CHECK(server->get_token_names().size() == 24);

	server->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_color("text") == text_light);
	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(server->get_color("text") == text_dark);
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[ColorTokenServer] A name of the resource gives its color for the look of now (REQ-1, REQ-5)") {
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	server->set_tokens(tokens);
	CHECK(server->get_tokens() == tokens);

	server->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_mode() == ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
	CHECK_FALSE(server->is_dark());
	CHECK(server->get_color("ink") == ink_light);

	// At once, without waiting for the end of the frame.
	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_DARK);
	CHECK(server->is_dark());
	CHECK(server->get_color("ink") == ink_dark);

	server->set_tokens(Ref<ColorTokens>());
	CHECK(server->get_color("text") == text_dark);
	CHECK(server->get_color("ink", Color(0, 1, 0)) == Color(0, 1, 0));
}

TEST_CASE("[ColorTokenServer] The names of the resource come first, then the missing common ones (REQ-1)") {
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	tokens->set_color("text", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	server->set_tokens(tokens);

	PackedStringArray expected = { "ink", "text" };
	for (const String &token_name : ColorTokens::create_default()->get_token_names()) {
		if (token_name != "text") {
			expected.push_back(token_name);
		}
	}
	CHECK(expected.size() == 25);
	CHECK(server->get_token_names() == expected);
}

TEST_CASE("[ColorTokenServer] A name with colors for high contrast only has no color in light and dark (REQ-16)") {
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	MessageRecorder messages;
	tokens->set_color("only_contrast", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 0));
	server->set_tokens(tokens);
	CHECK(messages.errors.is_empty());
	CHECK_FALSE(server->get_token_names().has("only_contrast"));
	CHECK(server->get_color("only_contrast") == unknown_color);
	CHECK(messages.warnings.size() == 1);
}

TEST_CASE("[ColorTokenServer] An unknown name gives magenta and one warning per name (REQ-16)") {
	ServerScope server;
	MessageRecorder messages;
	for (int i = 0; i < 3; i++) {
		CHECK(server->get_color("inc") == unknown_color);
	}
	REQUIRE(messages.warnings.size() == 1);
	CHECK(messages.warnings[0] == "ColorTokenServer: no token \"inc\". The default color is used.");

	CHECK(server->get_color("papre") == unknown_color);
	CHECK(messages.warnings.size() == 2);
	CHECK(messages.errors.is_empty());
}

TEST_CASE("[ColorTokenServer] An unknown name with an own default gives it without a warning (REQ-16)") {
	ServerScope server;
	MessageRecorder messages;
	CHECK(server->get_color("inc", Color(0, 0.5, 0)) == Color(0, 0.5, 0));
	CHECK(messages.warnings.is_empty());
	CHECK(messages.errors.is_empty());
}

TEST_CASE("[ColorTokenServer] A mode outside of the enum gives an error and changes nothing (REQ-5)") {
	ServerScope server;
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->flush();
	for (const int value : { -1, int(ColorTokenServer::MODE_MAX) }) {
		CAPTURE(value);
		MessageRecorder messages;
		server->set_mode(ColorTokenServer::Mode(value));
		CHECK(messages.errors.size() == 1);
		CHECK(server->get_mode() == ColorTokenServer::MODE_LIGHT);
		CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
		CHECK_FALSE(server->flush());
	}
}

TEST_CASE("[ColorTokenServer] If the system says nothing, the project setting decides (REQ-20)") {
	SystemScope system;
	system->supported = false;
	const ColorTokens::Appearance expected[] = { ColorTokens::APPEARANCE_DARK, ColorTokens::APPEARANCE_LIGHT, ColorTokens::APPEARANCE_DARK };
	for (int i = 0; i < ColorTokenServer::MODE_MAX; i++) {
		CAPTURE(i);
		SettingOverride setting(ColorTokenServer::SETTING_DEFAULT_MODE, i);
		ServerScope server;
		CHECK(server->get_mode() == ColorTokenServer::MODE_SYSTEM);
		CHECK(server->get_appearance() == expected[i]);
	}
}

TEST_CASE("[ColorTokenServer] At the start the mode is the one of the project setting (REQ-20)") {
	for (int i = 0; i < ColorTokenServer::MODE_MAX; i++) {
		CAPTURE(i);
		SettingOverride setting(ColorTokenServer::SETTING_DEFAULT_MODE, i);
		ServerScope server;
		server->start();
		CHECK(server->get_mode() == ColorTokenServer::Mode(i));
	}
}

TEST_CASE("[ColorTokenServer] The system decides only in the mode for it (REQ-5, REQ-6)") {
	SystemScope system;
	ServerScope server;
	server->start();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);

	system->dark = true;
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
	server->set_mode(ColorTokenServer::MODE_SYSTEM);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_DARK);
}

TEST_CASE("[ColorTokenServer] The game follows when the system reports a change (REQ-6)") {
	SystemScope system;
	ServerScope server;
	server->start();
	server->flush();
	REQUIRE(system->theme_callback.is_valid());

	system->dark = true;
	CHECK_FALSE(server->is_dark());
	system->theme_callback.call();
	CHECK(server->is_dark());
	CHECK(server->flush());
	CHECK_FALSE(server->flush());
}

TEST_CASE("[ColorTokenServer] The game asks the system when the window gets the focus (REQ-6)") {
	SystemScope system;
	ServerScope server;
	server->start();
	server->flush();

	system->focused = false;
	CHECK_FALSE(server->flush());
	system->dark = true;
	CHECK_FALSE(server->flush());
	CHECK_FALSE(server->is_dark());
	system->focused = true;
	CHECK(server->flush());
	CHECK(server->is_dark());
	CHECK(server->get_color("text") == text_dark);
}

TEST_CASE("[ColorTokenServer] A system without a look of its own gets no callback (REQ-6, REQ-18)") {
	SystemScope system;
	system->supported = false;
	ServerScope server;
	server->start();
	CHECK(system->theme_callback.is_null());
}

#ifdef TOOLS_ENABLED
TEST_CASE("[ColorTokenServer] In the editor the callback of the editor stays (REQ-6)") {
	SystemScope system;
	EditorHintScope editor_hint;
	const Callable editor_callback = callable_mp_static(&CallRecorder::second);
	system->set_system_theme_change_callback(editor_callback);
	ServerScope server;
	server->start();
	CHECK(system->theme_callback == editor_callback);
}
#endif // TOOLS_ENABLED

TEST_CASE("[ColorTokenServer] The signal comes once per frame, after all changes (REQ-8)") {
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(tokens);
	server->flush();
	SIGNAL_WATCH(server.server, "tokens_changed");
	Array once;
	once.push_back(Array());

	server->set_mode(ColorTokenServer::MODE_DARK);
	tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, Color(0, 0, 1));
	tokens->set_color("paper", ColorTokens::APPEARANCE_DARK, Color(1, 1, 1));
	SIGNAL_CHECK_FALSE("tokens_changed");
	CHECK(server->get_color("ink") == Color(0, 0, 1));
	CHECK(server->flush());
	SIGNAL_CHECK("tokens_changed", once);

	CHECK_FALSE(server->flush());
	SIGNAL_CHECK_FALSE("tokens_changed");
	SIGNAL_UNWATCH(server.server, "tokens_changed");
}

TEST_CASE("[ColorTokenServer] No signal if all colors are the same as before (REQ-8)") {
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(tokens);
	server->flush();
	SIGNAL_WATCH(server.server, "tokens_changed");

	SUBCASE("Changed and changed back in one frame") {
		server->set_mode(ColorTokenServer::MODE_DARK);
		server->set_mode(ColorTokenServer::MODE_LIGHT);
	}
	SUBCASE("The color of another look") {
		tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, Color(0, 0, 1));
	}
	SUBCASE("Another resource with the same colors") {
		server->set_tokens(create_ink_tokens());
	}
	SUBCASE("The old resource is no longer heard") {
		server->set_tokens(create_ink_tokens());
		tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 1));
		CHECK(server->get_color("ink") == ink_light);
	}
	CHECK_FALSE(server->flush());
	SIGNAL_CHECK_FALSE("tokens_changed");
	SIGNAL_UNWATCH(server.server, "tokens_changed");
}

TEST_CASE("[ColorTokenServer] The callbacks come before the signal, in their order (REQ-8)") {
	ServerScope server;
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(create_ink_tokens());
	server->flush();

	CallRecorder::calls.clear();
	CallRecorder::server = server.server;
	const Callable first = callable_mp_static(&CallRecorder::first);
	const Callable second = callable_mp_static(&CallRecorder::second);
	server->connect("tokens_changed", callable_mp_static(&CallRecorder::on_signal));
	server->add_listener(callable_mp_static(&CallRecorder::remove_itself));
	server->add_listener(first);
	server->add_listener(second);

	CHECK_FALSE(server->flush());
	CHECK(CallRecorder::calls.is_empty());

	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(server->flush());
	CHECK(CallRecorder::calls == Vector<String>({ "remove_itself", "first", "second", "signal" }));
	CHECK(CallRecorder::seen_ink == ink_dark);

	CallRecorder::calls.clear();
	server->remove_listener(first);
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK(server->flush());
	CHECK(CallRecorder::calls == Vector<String>({ "second", "signal" }));

	CallRecorder::calls.clear();
	CallRecorder::server = nullptr;
}

TEST_CASE("[ColorTokenServer] A wrong callback gives an error (REQ-8)") {
	ServerScope server;
	const Callable second = callable_mp_static(&CallRecorder::second);
	MessageRecorder messages;
	server->add_listener(Callable());
	CHECK(messages.errors.size() == 1);
	server->remove_listener(second);
	CHECK(messages.errors.size() == 2);
	server->add_listener(second);
	CHECK(messages.errors.size() == 2);
	server->add_listener(second);
	CHECK(messages.errors.size() == 3);
}

TEST_CASE("[ColorTokenServer] The start loads the resource of the project (REQ-1, REQ-17)") {
	const String path = TestUtils::get_temp_path("color_token_server_tokens.tres");
	REQUIRE(ResourceSaver::save(create_ink_tokens(), path) == OK);
	SettingOverride tokens_setting(ColorTokenServer::SETTING_TOKENS, path);
	SettingOverride mode_setting(ColorTokenServer::SETTING_DEFAULT_MODE, int(ColorTokenServer::MODE_LIGHT));

	ServerScope server;
	MessageRecorder messages;
	server->start();
	CHECK(messages.errors.is_empty());
	REQUIRE(server->get_tokens().is_valid());
	CHECK(server->get_color("ink").is_equal_approx(ink_light));
	CHECK(server->flush());
}

TEST_CASE("[ColorTokenServer] The project settings store the path of the file, not its UID (REQ-17)") {
	const PropertyInfo *info = ProjectSettings::get_singleton()->get_custom_property_info().getptr(ColorTokenServer::SETTING_TOKENS);
	REQUIRE(info != nullptr);
	CHECK(info->type == Variant::STRING);
	CHECK(info->hint == PROPERTY_HINT_FILE_PATH);
	CHECK(info->hint_string == "*.tres,*.res");
}

TEST_CASE("[ColorTokenServer] A missing or wrong file is one error that names it (REQ-17)") {
	String path;
	SUBCASE("Missing") {
		path = TestUtils::get_temp_path("color_token_server_missing.tres");
	}
	SUBCASE("Another resource") {
		path = TestUtils::get_temp_path("color_token_server_wrong.tres");
		Ref<Resource> other;
		other.instantiate();
		REQUIRE(ResourceSaver::save(other, path) == OK);
	}
	SettingOverride tokens_setting(ColorTokenServer::SETTING_TOKENS, path);
	SettingOverride mode_setting(ColorTokenServer::SETTING_DEFAULT_MODE, int(ColorTokenServer::MODE_LIGHT));

	ServerScope server;
	MessageRecorder messages;
	server->start();
	REQUIRE(messages.errors.size() == 1);
	CHECK(messages.errors[0] == vformat("ColorTokenServer: cannot load \"%s\". The default colors are used.", path));
	// The game goes on.
	CHECK(server->get_tokens().is_null());
	CHECK(server->get_color("text") == text_light);
}

} // namespace TestColorTokenServer
