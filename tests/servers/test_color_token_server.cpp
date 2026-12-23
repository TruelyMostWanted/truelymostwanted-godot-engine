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
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/settings/accessibility_settings_server.h"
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
	String name = "mock";
	bool supported = true;
	bool has_preference = true;
	bool dark = false;
	bool focused = true;
	Callable theme_callback;

	virtual String get_name() const override { return name; }
	virtual bool is_dark_mode_supported() const override { return supported; }
	virtual bool is_dark_mode() const override { return dark; }
	virtual bool has_dark_mode_preference() const override { return supported && has_preference; }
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

#ifdef TOOLS_ENABLED
struct EditorHintScope {
	bool before = Engine::get_singleton()->is_editor_hint();

	EditorHintScope() { Engine::get_singleton()->set_editor_hint(true); }
	~EditorHintScope() { Engine::get_singleton()->set_editor_hint(before); }
};
#endif // TOOLS_ENABLED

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

// Keeps the global shader parameters with their values. The one of the tests keeps only names and types.
class RecordingMaterialStorage : public RendererMaterialStorage {
	RendererMaterialStorage *before = nullptr;
	HashSet<RID> embedded_set;

public:
	HashMap<StringName, RSE::GlobalShaderParameterType> types;
	HashMap<StringName, Variant> values;
	HashMap<StringName, Variant> removed_values; // The last value of each removed parameter.

	virtual void global_shader_parameter_add(const StringName &p_name, RSE::GlobalShaderParameterType p_type, const Variant &p_value) override {
		CHECK_FALSE(types.has(p_name));
		types[p_name] = p_type;
		values[p_name] = p_value;
	}
	virtual void global_shader_parameter_remove(const StringName &p_name) override {
		CHECK(types.erase(p_name));
		removed_values[p_name] = global_shader_parameter_get(p_name);
		values.erase(p_name);
	}
	virtual Vector<StringName> global_shader_parameter_get_list() const override {
		Vector<StringName> names;
		for (const KeyValue<StringName, Variant> &kv : values) {
			names.push_back(kv.key);
		}
		names.sort_custom<StringName::AlphCompare>();
		return names;
	}
	virtual void global_shader_parameter_set(const StringName &p_name, const Variant &p_value) override {
		CHECK(types.has(p_name));
		values[p_name] = p_value;
	}
	virtual Variant global_shader_parameter_get(const StringName &p_name) const override {
		const Variant *value = values.getptr(p_name);
		return value ? *value : Variant();
	}
	virtual RSE::GlobalShaderParameterType global_shader_parameter_get_type(const StringName &p_name) const override {
		const RSE::GlobalShaderParameterType *type = types.getptr(p_name);
		return type ? *type : RSE::GLOBAL_VAR_TYPE_MAX;
	}

	// Not used by the tests.
	virtual void global_shader_parameter_set_override(const StringName &p_name, const Variant &p_value) override {}
	virtual void global_shader_parameters_load_settings(bool p_load_textures = true) override {}
	virtual void global_shader_parameters_clear() override {}
	virtual int32_t global_shader_parameters_instance_allocate(RID p_instance) override { return 0; }
	virtual void global_shader_parameters_instance_free(RID p_instance) override {}
	virtual void global_shader_parameters_instance_update(RID p_instance, int p_index, const Variant &p_value, int p_flags_count = 0) override {}
	virtual RID shader_allocate() override { return RID(); }
	virtual void shader_initialize(RID p_rid, bool p_embedded = true) override {}
	virtual void shader_free(RID p_rid) override {}
	virtual void shader_set_code(RID p_shader, const String &p_code) override {}
	virtual void shader_set_path_hint(RID p_shader, const String &p_path) override {}
	virtual String shader_get_code(RID p_shader) const override { return String(); }
	virtual void get_shader_parameter_list(RID p_shader, List<PropertyInfo> *p_param_list) const override {}
	virtual void shader_set_default_texture_parameter(RID p_shader, const StringName &p_name, RID p_texture, int p_index) override {}
	virtual RID shader_get_default_texture_parameter(RID p_shader, const StringName &p_name, int p_index) const override { return RID(); }
	virtual Variant shader_get_parameter_default(RID p_material, const StringName &p_param) const override { return Variant(); }
	virtual RenderingServerTypes::ShaderNativeSourceCode shader_get_native_source_code(RID p_shader) const override { return RenderingServerTypes::ShaderNativeSourceCode(); }
	virtual void shader_embedded_set_lock() override {}
	virtual const HashSet<RID> &shader_embedded_set_get() const override { return embedded_set; }
	virtual void shader_embedded_set_unlock() override {}
	virtual RID material_allocate() override { return RID(); }
	virtual void material_initialize(RID p_rid) override {}
	virtual void material_free(RID p_rid) override {}
	virtual void material_set_render_priority(RID p_material, int p_priority) override {}
	virtual void material_set_shader(RID p_shader_material, RID p_shader) override {}
	virtual void material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) override {}
	virtual Variant material_get_param(RID p_material, const StringName &p_param) const override { return Variant(); }
	virtual void material_set_next_pass(RID p_material, RID p_next_material) override {}
	virtual bool material_is_animated(RID p_material) override { return false; }
	virtual bool material_casts_shadows(RID p_material) override { return false; }
	virtual RSE::CullMode material_get_cull_mode(RID p_material) const override { return RSE::CULL_MODE_DISABLED; }
	virtual void material_get_instance_shader_parameters(RID p_material, List<InstanceShaderParam> *r_parameters) override {}
	virtual void material_update_dependency(RID p_material, DependencyTracker *p_instance) override {}

	RecordingMaterialStorage() {
		before = RSG::material_storage;
		RSG::material_storage = this;
	}
	~RecordingMaterialStorage() { RSG::material_storage = before; }

	// What a shader reads when the signal arrives.
	static inline Variant seen_ink;
	static void look() { seen_ink = RenderingServer::get_singleton()->global_shader_parameter_get("token_ink"); }
};

// The list that the names must give: each with the prefix, sorted.
static Vector<StringName> create_parameter_list(const PackedStringArray &p_names) {
	Vector<StringName> list;
	for (const String &token_name : p_names) {
		list.push_back("token_" + token_name);
	}
	list.sort_custom<StringName::AlphCompare>();
	return list;
}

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

TEST_CASE("[ColorTokenServer] A desktop without a choice counts as a system that says nothing (REQ-5, REQ-20)") {
	SystemScope system;
	system->has_preference = false;
	const ColorTokens::Appearance expected[] = { ColorTokens::APPEARANCE_DARK, ColorTokens::APPEARANCE_LIGHT, ColorTokens::APPEARANCE_DARK };
	for (int i = 0; i < ColorTokenServer::MODE_MAX; i++) {
		CAPTURE(i);
		SettingOverride setting(ColorTokenServer::SETTING_DEFAULT_MODE, i);
		ServerScope server;
		CHECK(server->get_appearance() == expected[i]);
	}

	// The player chooses light while the game runs.
	ServerScope server;
	server->start();
	CHECK(server->is_dark());
	REQUIRE(system->theme_callback.is_valid());
	system->has_preference = true;
	system->theme_callback.call();
	CHECK_FALSE(server->is_dark());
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

TEST_CASE("[ColorTokenServer] The callbacks come without the signal if the colors changed back (REQ-5, REQ-8)") {
	ServerScope server;
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(create_ink_tokens());
	server->flush();
	const uint64_t flush_count = server->get_flush_count();

	CallRecorder::calls.clear();
	CallRecorder::server = server.server;
	server->connect("tokens_changed", callable_mp_static(&CallRecorder::on_signal));
	server->add_listener(callable_mp_static(&CallRecorder::first));
	server->set_mode(ColorTokenServer::MODE_DARK); // A theme that is built now has these colors.
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK_FALSE(server->flush());
	CHECK(CallRecorder::calls == Vector<String>({ "first" }));
	CHECK(server->get_flush_count() == flush_count + 1);

	CHECK_FALSE(server->flush());
	CHECK(CallRecorder::calls.size() == 1);
	CHECK(server->get_flush_count() == flush_count + 1);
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

TEST_CASE("[ColorTokenServer] A shader parameter comes, changes and goes with its name (REQ-12)") {
	SystemScope system;
	RecordingMaterialStorage storage;
	const RenderingServer *rendering_server = RenderingServer::get_singleton();
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	PackedStringArray names = ColorTokens::create_default()->get_token_names();
	names.push_back("ink");

	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(tokens);
	CHECK(rendering_server->global_shader_parameter_get_list().is_empty());
	server->flush();
	CHECK(rendering_server->global_shader_parameter_get_list() == create_parameter_list(names));
	CHECK(rendering_server->global_shader_parameter_get_type("token_ink") == RSE::GLOBAL_VAR_TYPE_COLOR);
	CHECK(rendering_server->global_shader_parameter_get("token_ink") == Variant(ink_light));
	CHECK(rendering_server->global_shader_parameter_get("token_text") == Variant(text_light));
	CHECK(server->has_shader_parameter("token_ink"));
	CHECK_FALSE(server->has_shader_parameter("ink"));

	// New before the signal.
	RecordingMaterialStorage::seen_ink = Variant();
	server->connect("tokens_changed", callable_mp_static(&RecordingMaterialStorage::look));
	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(rendering_server->global_shader_parameter_get("token_ink") == Variant(ink_light));
	server->flush();
	CHECK(RecordingMaterialStorage::seen_ink == Variant(ink_dark));
	CHECK(rendering_server->global_shader_parameter_get("token_text") == Variant(text_dark));

	tokens->rename_token("ink", "water");
	server->flush();
	names.erase("ink");
	names.push_back("water");
	CHECK(rendering_server->global_shader_parameter_get_list() == create_parameter_list(names));
	CHECK(rendering_server->global_shader_parameter_get("token_water") == Variant(ink_dark));

	tokens->remove_token("water");
	server->flush();
	names.erase("water");
	CHECK(rendering_server->global_shader_parameter_get_list() == create_parameter_list(names));
	CHECK_FALSE(server->has_shader_parameter("token_water"));
}

TEST_CASE("[ColorTokenServer] The shader parameters are there after the start, for the first scene (REQ-12)") {
	const String path = TestUtils::get_temp_path("color_token_server_shader_tokens.tres");
	REQUIRE(ResourceSaver::save(create_ink_tokens(), path) == OK);
	SettingOverride tokens_setting(ColorTokenServer::SETTING_TOKENS, path);
	SystemScope system;
	RecordingMaterialStorage storage;
	ServerScope server;
	server->start();
	CHECK(storage.types.has("token_ink"));

	// Main::setup2() applies the saved look of the player after the start, and then calls this.
	const Ref<ColorTokens> player_tokens = create_ink_tokens();
	player_tokens->set_color("theme_test_sand", ColorTokens::APPEARANCE_LIGHT, ink_light);
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->set_tokens(player_tokens);
	server->update_shader_parameters();
	CHECK(storage.types.has("token_theme_test_sand"));
	CHECK(server->get_mode() == ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_tokens() == player_tokens);
}

TEST_CASE("[ColorTokenServer] Without a resource there are no shader parameters (REQ-18)") {
	SystemScope system;
	RecordingMaterialStorage storage;
	const RenderingServer *rendering_server = RenderingServer::get_singleton();
	ServerScope server;
	server->start();
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->flush();
	CHECK(rendering_server->global_shader_parameter_get_list().is_empty());

	// The same colors as without a resource: no signal, but the parameters come and go.
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	server->set_tokens(tokens);
	CHECK_FALSE(server->flush());
	CHECK(rendering_server->global_shader_parameter_get_list() == create_parameter_list(tokens->get_token_names()));
	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting("shader_globals/token_text"));

	server->set_tokens(Ref<ColorTokens>());
	CHECK_FALSE(server->flush());
	CHECK(rendering_server->global_shader_parameter_get_list().is_empty());
	// Black, because the buffer of the renderer keeps the last value.
	CHECK(storage.removed_values.size() == uint32_t(tokens->get_token_names().size()));
	for (const KeyValue<StringName, Variant> &kv : storage.removed_values) {
		CAPTURE(kv.key);
		CHECK(kv.value == Variant(Color(0, 0, 0, 1)));
	}
}

TEST_CASE("[ColorTokenServer] A shader parameter of the project stays, with one error that names it (REQ-18)") {
	const String setting = "shader_globals/token_ink";
	Dictionary parameter;
	parameter["type"] = "float";
	parameter["value"] = 0.5;
	ProjectSettings::get_singleton()->set_setting(setting, parameter);

	{
		SystemScope system;
		RecordingMaterialStorage storage;
		RenderingServer *rendering_server = RenderingServer::get_singleton();
		rendering_server->global_shader_parameter_add("token_ink", RSE::GLOBAL_VAR_TYPE_FLOAT, 0.5);
		ServerScope server;
		MessageRecorder messages;
		server->set_mode(ColorTokenServer::MODE_LIGHT);
		server->set_tokens(create_ink_tokens());
		server->flush();
		server->set_mode(ColorTokenServer::MODE_DARK);
		server->flush();
		CHECK(messages.errors.size() == 1);
		CHECK(String(" ").join(messages.errors).contains("\"token_ink\""));
		CHECK_FALSE(server->has_shader_parameter("token_ink"));
		CHECK(server->has_shader_parameter("token_text"));
		CHECK(rendering_server->global_shader_parameter_get("token_ink") == Variant(0.5));

		server->set_tokens(Ref<ColorTokens>());
		server->flush();
		CHECK(rendering_server->global_shader_parameter_get_list() == Vector<StringName>({ "token_ink" }));
		CHECK(rendering_server->global_shader_parameter_get_type("token_ink") == RSE::GLOBAL_VAR_TYPE_FLOAT);
	}
	ProjectSettings::get_singleton()->set_setting(setting, Variant());
}

TEST_CASE("[ColorTokenServer] A headless game has colors, but no shader parameters (REQ-12)") {
	SystemScope system;
	system->name = "headless";
	RecordingMaterialStorage storage;
	ServerScope server;
	server->start();
	server->set_mode(ColorTokenServer::MODE_DARK);
	server->set_tokens(create_ink_tokens());
	CHECK(server->flush());
	CHECK(server->get_color("ink") == ink_dark);
	CHECK(RenderingServer::get_singleton()->global_shader_parameter_get_list().is_empty());
}

#ifdef TOOLS_ENABLED
TEST_CASE("[ColorTokenServer] A headless editor has the shader parameters, for import and export (REQ-12)") {
	SystemScope system;
	system->name = "headless";
	EditorHintScope editor_hint;
	RecordingMaterialStorage storage;
	ServerScope server;
	server->start();
	server->set_mode(ColorTokenServer::MODE_DARK);
	server->set_tokens(create_ink_tokens());
	CHECK(server->flush());
	CHECK(RenderingServer::get_singleton()->global_shader_parameter_get_type("token_ink") == RSE::GLOBAL_VAR_TYPE_COLOR);
	CHECK(RenderingServer::get_singleton()->global_shader_parameter_get("token_ink") == Variant(ink_dark));
}
#endif // TOOLS_ENABLED

// The accessibility server of the engine with a scheme on. Its file and values are as before at the end.
struct SchemeScope {
	SettingOverride autosave = SettingOverride("settings/general/autosave", false);
	AccessibilitySettingsServer *server = AccessibilitySettingsServer::get_singleton();
	String file_path_before = server->get_file_path();

	AccessibilitySettingsServer *operator->() const { return server; }

	void set_custom(const Ref<AccessibilityColorScheme> &p_scheme, const String &p_file) {
		const String path = TestUtils::get_temp_path(p_file);
		REQUIRE(ResourceSaver::save(p_scheme, path) == OK);
		server->set_custom_color_scheme_path(path);
		server->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_CUSTOM);
	}

	SchemeScope() { server->set_file_path(TestUtils::get_temp_path("color_token_scheme.ini")); }
	~SchemeScope() {
		server->reset_to_defaults();
		server->apply();
		server->set_file_path(file_path_before);
		ColorTokenServer::get_singleton()->flush();
	}
};

TEST_CASE("[ColorTokenServer] A preview changes the look and not the mode (REQ-14)") {
	SchemeScope scheme;
	ServerScope server;
	server->set_tokens(create_ink_tokens());
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	server->flush();

	server->set_preview(ColorTokens::APPEARANCE_DARK);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_DARK);
	CHECK(server->get_mode() == ColorTokenServer::MODE_LIGHT);
	CHECK(server->get_color("ink") == ink_dark);
	CHECK(server->flush()); // The open scenes are told.

	server->set_preview(ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT);
	CHECK(server->get_color("text") == Color(0, 0, 0));

	// It wins over the scheme too.
	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_DARK);
	server->set_preview(ColorTokens::APPEARANCE_LIGHT);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
	CHECK(server->get_color("ink") == ink_light);
	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_DEFAULT);

	ERR_PRINT_OFF;
	server->set_preview(ColorTokens::APPEARANCE_MAX);
	ERR_PRINT_ON;
	CHECK(server->get_preview() == ColorTokens::APPEARANCE_LIGHT);

	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
	server->set_preview(-1);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_DARK);
}

TEST_CASE("[ColorTokenServer] With a high contrast scheme the mode does not count (REQ-7)") {
	SchemeScope scheme;
	ServerScope server;
	server->set_tokens(create_ink_tokens());
	server->set_mode(ColorTokenServer::MODE_LIGHT);

	// The example of the class page, with a server that is asked after the change.
	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_LIGHT);
	server->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT);
	CHECK(int(server->get_appearance()) == 2);
	CHECK_FALSE(server->is_dark());
	CHECK(server->get_mode() == ColorTokenServer::MODE_DARK);
	CHECK(server->get_color("text") == Color(0, 0, 0));
	CHECK(server->get_color("ink") == ink_light); // An own name without a color for high contrast.

	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_DARK);
	server->update_colors();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK);
	CHECK(server->is_dark());
	CHECK(server->get_color("text") == Color(1, 1, 1));
	CHECK(server->get_color("ink") == ink_dark);

	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_DEFAULT);
	server->update_colors();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_DARK);
	CHECK(server->get_color("text") == text_dark);
}

TEST_CASE("[ColorTokenServer] The server of the engine follows the accessibility settings (REQ-7, REQ-8)") {
	SchemeScope scheme;
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	const Ref<ColorTokens> tokens_before = server->get_tokens();
	const Ref<ColorTokens> tokens = create_ink_tokens();
	tokens->set_color("surface", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(0.125, 0.125, 0));
	server->set_tokens(tokens);
	server->flush();
	SIGNAL_WATCH(server, "tokens_changed");

	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_DARK);
	CHECK(server->get_color("surface") == Color(0.125, 0.125, 0)); // At once.
	SIGNAL_CHECK_FALSE("tokens_changed");
	CHECK(server->flush());
	const Array once = { {} };
	SIGNAL_CHECK("tokens_changed", once);

	// Menus take the scheme, drawings and shaders the names: the same colors.
	static const char *roles[] = { "text", "field_text", "ok", "problem", "caution", "selection", "focus", "surface", "accent", "border", "accent_border" };
	for (const char *role : roles) {
		CHECK(server->get_color(role) == scheme->get_scheme_color(role));
	}

	tokens->set_color("surface", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(0, 0.125, 0.125));
	CHECK(server->get_color("surface") == Color(0, 0.125, 0.125));
	CHECK(scheme->get_scheme_color("surface") == Color(0, 0.125, 0.125));
	CHECK(server->flush());
	SIGNAL_CHECK("tokens_changed", once);
	CHECK_FALSE(server->flush());

	SIGNAL_UNWATCH(server, "tokens_changed");
	server->set_tokens(tokens_before);
}

TEST_CASE("[ColorTokenServer] A custom scheme wins over the colors of the project (REQ-7)") {
	SchemeScope scheme;
	ServerScope server;
	const Ref<ColorTokens> tokens = create_ink_tokens();
	const Color own_series = Color(0.5, 0.25, 0.125);
	tokens->set_color("text", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(0.5, 0.5, 0.5));
	tokens->set_color("text_muted", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(0.5, 0.5, 0.5));
	tokens->set_color("series_1", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, own_series);
	server->set_tokens(tokens);

	Ref<AccessibilityColorScheme> custom = AccessibilityColorScheme::create_high_contrast_dark();
	custom->set_text_color(Color(1, 1, 0));
	custom->set_surface_color(Color(0, 0, 0.25));
	scheme.set_custom(custom, "color_token_scheme_dark.tres");
	server->update_colors();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK);
	CHECK(server->get_color("text") == Color(1, 1, 0));
	CHECK(server->get_color("text_muted") == Color(1, 1, 0)); // Its scheme color is the one of the text.
	CHECK(server->get_color("background") == Color(0, 0, 0.25));
	// Names without a scheme color take the one of the project.
	CHECK(server->get_color("series_1") == own_series);
	CHECK(server->get_color("ink") == ink_dark);

	// Dark or light: the surface against the text.
	custom = AccessibilityColorScheme::create_high_contrast_dark();
	custom->set_text_color(Color(0.25, 0, 0));
	custom->set_surface_color(Color(1, 1, 0.75));
	scheme.set_custom(custom, "color_token_scheme_light.tres");
	server->update_colors();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT);
	CHECK(server->get_color("surface") == Color(1, 1, 0.75));
	CHECK(server->get_color("ink") == ink_light);
}

TEST_CASE("[ColorTokenServer] A custom scheme that cannot be loaded leaves the mode as it is (REQ-7, REQ-17)") {
	SchemeScope scheme;
	ServerScope server;
	server->set_mode(ColorTokenServer::MODE_LIGHT);
	scheme->set_color_scheme(AccessibilitySettingsServer::COLOR_SCHEME_CUSTOM);
	server->update_colors();
	CHECK(server->get_appearance() == ColorTokens::APPEARANCE_LIGHT);
	CHECK(server->get_color("text") == text_light);
}

} // namespace TestColorTokenServer
