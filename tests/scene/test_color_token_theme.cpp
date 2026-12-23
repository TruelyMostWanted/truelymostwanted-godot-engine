/**************************************************************************/
/*  test_color_token_theme.cpp                                            */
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

TEST_FORCE_LINK(test_color_token_theme)

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/color_token_theme.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/theme/theme_db.h"
#include "servers/color_tokens/color_token_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestColorTokenTheme {

static const Color ink_light = Color(0.25, 0.125, 0);
static const Color ink_dark = Color(0.75, 0.875, 1);
static const Color problem_light = Color(0.75, 0, 0.125);
static const Color problem_dark = Color(1, 0.5, 0.5);
static const Color fixed = Color(0.125, 0.5, 0.25);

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

// The colors of the engine's server for one test: `ink` and `problem`, light. As before at the end.
struct ColorsScope {
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	Ref<ColorTokens> tokens_before = server->get_tokens();
	ColorTokenServer::Mode mode_before = server->get_mode();
	Ref<ColorTokens> tokens;

	ColorTokenServer *operator->() const { return server; }

	// The end of a frame in Main::iteration().
	void end_frame() {
		MessageQueue::get_singleton()->flush();
		if (server->flush()) {
			MessageQueue::get_singleton()->flush();
		}
	}

	ColorsScope() {
		tokens.instantiate();
		tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, ink_light);
		tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, ink_dark);
		tokens->set_color("problem", ColorTokens::APPEARANCE_LIGHT, problem_light);
		tokens->set_color("problem", ColorTokens::APPEARANCE_DARK, problem_dark);
		server->set_tokens(tokens);
		server->set_mode(ColorTokenServer::MODE_LIGHT);
		end_frame();
	}
	~ColorsScope() {
		server->set_tokens(tokens_before);
		server->set_mode(mode_before);
		end_frame();
	}
};

static Ref<StyleBoxFlat> create_flat(const Color &p_background, const Color &p_border = Color(0, 0, 0)) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(p_background);
	style->set_border_color(p_border);
	style->set_corner_radius_all(7);
	return style;
}

// The theme of the guide: fonts, sizes, shapes and fixed colors, with two type variations.
static Ref<Theme> create_my_theme() {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Label", fixed);
	theme->set_font_size("font_size", "Label", 21);
	theme->set_constant("separation", "HBoxContainer", 9);
	theme->set_stylebox("normal", "Button", create_flat(fixed, fixed));
	theme->set_type_variation("DangerButton", "Button");
	theme->set_type_variation("MapLabel", "Label");
	theme->set_default_font_size(18);
	return theme;
}

// Without the links of the engine, so a test sees only its own.
static Ref<ColorTokenTheme> create_token_theme(const Ref<Theme> &p_source) {
	Ref<ColorTokenTheme> theme;
	theme.instantiate();
	theme->set_built_in_links(false);
	theme->set_source(p_source);
	return theme;
}

static Color get_flat_color(const Ref<Theme> &p_theme, const StringName &p_type, const StringName &p_item, const StringName &p_property) {
	const Ref<StyleBoxFlat> style = p_theme->get_stylebox(p_item, p_type);
	REQUIRE(style.is_valid());
	return style->get(p_property);
}

TEST_CASE("[SceneTree][ColorTokenTheme] Without changes it has the values of the class page") {
	Ref<ColorTokenTheme> theme;
	theme.instantiate();
	CHECK(theme->get_source().is_null());
	CHECK(theme->is_built_in_links());
	CHECK(theme->get_color_links().is_empty());
	CHECK(theme->get_color_links().is_read_only());
}

TEST_CASE("[SceneTree][ColorTokenTheme] It takes over all items of the source (REQ-10)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = create_my_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	colors.end_frame();
	CHECK(theme->get_color("font_color", "Label") == fixed);
	CHECK(theme->get_font_size("font_size", "Label") == 21);
	CHECK(theme->get_constant("separation", "HBoxContainer") == 9);
	CHECK(theme->get_stylebox("normal", "Button") == my_theme->get_stylebox("normal", "Button"));
	CHECK(theme->get_type_variation_base("DangerButton") == StringName("Button"));
	CHECK(theme->get_default_font_size() == 18);

	// Also after a change of the source.
	my_theme->set_color("font_color", "Label", Color(1, 1, 0));
	my_theme->clear_constant("separation", "HBoxContainer");
	my_theme->set_default_font_size(-1);
	colors.end_frame();
	CHECK(theme->get_color("font_color", "Label") == Color(1, 1, 0));
	CHECK_FALSE(theme->has_constant("separation", "HBoxContainer"));
	CHECK_FALSE(theme->has_default_font_size());

	theme->set_source(Ref<Theme>());
	colors.end_frame();
	CHECK_FALSE(theme->has_color("font_color", "Label"));
	CHECK_FALSE(theme->has_stylebox("normal", "Button"));
}

TEST_CASE("[SceneTree][ColorTokenTheme] A link wins over the source, all other colors stay (REQ-10)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = create_my_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_color_link("Label/colors/font_color", "ink");
	theme->set_color_link("Button/styles/normal:bg_color", "problem");
	colors.end_frame();

	CHECK(theme->get_color("font_color", "Label") == ink_light);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == problem_light);
	CHECK(get_flat_color(theme, "Button", "normal", "border_color") == fixed);
	const Ref<StyleBoxFlat> style = theme->get_stylebox("normal", "Button");
	CHECK(style->get_corner_radius(CORNER_TOP_LEFT) == 7); // Only the color is new.

	// The files of the project stay as they are.
	CHECK(my_theme->get_color("font_color", "Label") == fixed);
	CHECK(get_flat_color(my_theme, "Button", "normal", "bg_color") == fixed);

	theme->clear_color_link("Label/colors/font_color");
	theme->clear_color_link("Button/styles/normal:bg_color");
	colors.end_frame();
	CHECK(theme->get_color("font_color", "Label") == fixed);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == fixed);
}

TEST_CASE("[SceneTree][ColorTokenTheme] A type variation gets its own style box, from its base type (REQ-10)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
	theme->set_color_link("DangerButton/styles/normal:border_color", "ink");
	theme->set_color_link("MapLabel/colors/font_color", "ink");
	MessageRecorder messages;
	colors.end_frame();
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());

	CHECK(get_flat_color(theme, "DangerButton", "normal", "bg_color") == problem_light);
	CHECK(get_flat_color(theme, "DangerButton", "normal", "border_color") == ink_light);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == fixed);
	CHECK(theme->get_color("font_color", "MapLabel") == ink_light);
	CHECK(theme->get_color("font_color", "Label") == fixed);
}

TEST_CASE("[SceneTree][ColorTokenTheme] A style box of the default theme can be linked, without a source (REQ-10)") {
	ColorsScope colors;
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	REQUIRE(default_theme.is_valid());
	const Color default_color = get_flat_color(default_theme, "Button", "normal", "bg_color");
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_color_link("Button/styles/normal:bg_color", "ink");
	theme->set_color_link("HSeparator/styles/separator:color", "ink");
	colors.end_frame();
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == ink_light);
	CHECK(get_flat_color(default_theme, "Button", "normal", "bg_color") == default_color);
	const Ref<StyleBoxLine> line = theme->get_stylebox("separator", "HSeparator");
	REQUIRE(line.is_valid());
	CHECK(line->get_color() == ink_light);
}

TEST_CASE("[SceneTree][ColorTokenTheme] It follows the look before tokens_changed, with one signal (REQ-5, REQ-10)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("Label/colors/font_color", "ink");
	theme->set_color_link("Button/styles/normal:bg_color", "problem");
	colors.end_frame();
	SIGNAL_WATCH(theme.ptr(), "changed");

	colors->set_mode(ColorTokenServer::MODE_DARK);
	SIGNAL_CHECK_FALSE("changed");
	CHECK(colors->flush());
	const Array once = { {} };
	SIGNAL_CHECK("changed", once);
	CHECK(theme->get_color("font_color", "Label") == ink_dark);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == problem_dark);

	// Many own changes in one frame are one change too.
	theme->set_color_link("Label/colors/font_shadow_color", "ink");
	theme->set_color_link("Label/colors/font_outline_color", "ink");
	theme->clear_color_link("Button/styles/normal:bg_color");
	SIGNAL_CHECK_FALSE("changed");
	colors.end_frame();
	SIGNAL_CHECK("changed", once);
	CHECK(theme->get_color("font_outline_color", "Label") == ink_dark);
	SIGNAL_UNWATCH(theme.ptr(), "changed");
}

TEST_CASE("[SceneTree][ColorTokenTheme] A control shows the new color in the same frame (REQ-5, REQ-9)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("Button/colors/font_color", "ink");
	theme->update();
	Button *button = memnew(Button);
	button->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(button);
	CHECK(button->get_theme_color("font_color") == ink_light);

	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(button->get_theme_color("font_color") == ink_dark);
	memdelete(button);
}

TEST_CASE("[SceneTree][ColorTokenTheme] A ColorTokenTheme can be the source, a circle is an error (REQ-10, REQ-17)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> base = create_token_theme(create_my_theme());
	base->set_color_link("Label/colors/font_color", "ink");
	const Ref<ColorTokenTheme> theme = create_token_theme(base);
	theme->set_color_link("Button/styles/normal:bg_color", "problem");
	theme->update(); // Builds the source too.
	CHECK(theme->get_color("font_color", "Label") == ink_light);

	colors->set_mode(ColorTokenServer::MODE_DARK);
	CHECK(colors->flush());
	CHECK(theme->get_color("font_color", "Label") == ink_dark);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == problem_dark);

	const Ref<Theme> source_before = base->get_source();
	{
		MessageRecorder messages;
		base->set_source(theme);
		theme->set_source(theme);
		CHECK(messages.errors.size() == 2);
	}
	CHECK(base->get_source() == source_before);
	CHECK(theme->get_source() == base);
}

TEST_CASE("[SceneTree][ColorTokenTheme] get_color_link() gives the token, or an empty name (REQ-10)") {
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
	CHECK(theme->get_color_link("DangerButton/styles/normal:bg_color") == StringName("problem"));
	MessageRecorder messages;
	CHECK(theme->get_color_link("Label/colors/font_color").is_empty()); // The source sets it.
	CHECK(theme->get_color_link("no path").is_empty());
	theme->clear_color_link("Label/colors/font_color");
	theme->clear_color_link("no path");
	theme->set_color_link("DangerButton/styles/normal:bg_color", "ink");
	CHECK(theme->get_color_link("DangerButton/styles/normal:bg_color") == StringName("ink"));
	CHECK(theme->get_color_links().size() == 1);
	theme->clear_color_link("DangerButton/styles/normal:bg_color");
	CHECK(theme->get_color_link("DangerButton/styles/normal:bg_color").is_empty());
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[SceneTree][ColorTokenTheme] A path in the wrong form is an error and changes nothing (REQ-17)") {
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	static const char *wrong_paths[] = {
		"", "Label", "Label/font_color", "Label/colors", "Label/colors/", "/colors/font_color", "Label/fonts/font", "Label/colors/font color",
		"Button/styles/normal", "Button/styles/normal:", "Button/styles/:bg_color", "Button/styles/normal:corner_radius", "Button/styles/normal:bg_color:x", "Label/colors/font_color/x"
	};
	TypedDictionary<String, StringName> links;
	for (const char *path : wrong_paths) {
		MessageRecorder messages;
		theme->set_color_link(path, "ink");
		CHECK_MESSAGE(messages.errors.size() == 1, path);
		if (messages.errors.size() == 1) {
			CHECK(messages.errors[0].contains(vformat("\"%s\"", path)));
		}
		links.set(path, "ink");
	}
	CHECK(theme->get_color_links().is_empty());

	// A whole dictionary: the wrong ones are left out, the order stays.
	links.set("Label/colors/font_color", "ink");
	links.set("Button/styles/normal:bg_color", "problem");
	{
		MessageRecorder messages;
		theme->set_color_links(links);
		CHECK(messages.errors.size() == std_size(wrong_paths));
	}
	CHECK(theme->get_color_links().size() == 2);
	CHECK(theme->get_color_links().keys()[0] == Variant("Label/colors/font_color"));
	CHECK(theme->get_color_links().is_read_only());
}

TEST_CASE("[SceneTree][ColorTokenTheme] A link to nothing is one message that names it, the rest works (REQ-17)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = create_my_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_color_link("DangerButon/styles/normal:bg_color", "problem"); // The typo of the mockup.
	theme->set_color_link("Label/styles/normal:bg_color", "problem"); // A StyleBoxEmpty.
	theme->set_color_link("Label/colors/fnt_color", "ink");
	theme->set_color_link("Label/colors/font_color", "ink");
	{
		MessageRecorder messages;
		colors.end_frame();
		REQUIRE(messages.errors.size() == 2);
		CHECK(messages.errors[0].contains("\"DangerButon/styles/normal:bg_color\""));
		CHECK(messages.errors[1].contains("\"Label/styles/normal:bg_color\""));
		CHECK(messages.errors[1].contains("StyleBoxEmpty"));
		REQUIRE(messages.warnings.size() == 1);
		CHECK(messages.warnings[0].contains("\"Label/colors/fnt_color\""));
	}
	CHECK(theme->get_color("font_color", "Label") == ink_light);
	CHECK(theme->get_color("fnt_color", "Label") == ink_light);
	CHECK(theme->get_color_links().size() == 4); // The links are kept.

	// Not again with each change.
	MessageRecorder messages;
	my_theme->set_constant("separation", "HBoxContainer", 3);
	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
	CHECK(theme->get_color("font_color", "Label") == ink_dark);

	// The style box comes later.
	my_theme->set_stylebox("normal", "DangerButon", create_flat(fixed));
	colors.end_frame();
	CHECK(get_flat_color(theme, "DangerButon", "normal", "bg_color") == problem_dark);
}

TEST_CASE("[SceneTree][ColorTokenTheme] An unknown token gives magenta and one warning (REQ-16)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_color_link("Label/colors/font_color", "theme_test_inc");
	theme->set_color_link("Button/colors/font_color", "theme_test_inc");
	MessageRecorder messages;
	colors.end_frame();
	CHECK(theme->get_color("font_color", "Label") == Color(1, 0, 1));
	CHECK(messages.errors.is_empty());
	REQUIRE(messages.warnings.size() == 1);
	CHECK(messages.warnings[0].contains("\"theme_test_inc\""));
}

TEST_CASE("[SceneTree][ColorTokenTheme] Another look changes no file (REQ-11)") {
	ColorsScope colors;
	const String source_path = TestUtils::get_temp_path("color_token_my_theme.tres");
	const String theme_path = TestUtils::get_temp_path("color_token_game_theme.tres");
	const Ref<Theme> my_theme = create_my_theme();
	REQUIRE(ResourceSaver::save(my_theme, source_path, ResourceSaver::FLAG_CHANGE_PATH) == OK);
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
	theme->set_color_link("MapLabel/colors/font_color", "ink");
	colors.end_frame();
	REQUIRE(ResourceSaver::save(theme, theme_path) == OK);
	const Vector<uint8_t> source_bytes = FileAccess::get_file_as_bytes(source_path);
	const Vector<uint8_t> theme_bytes = FileAccess::get_file_as_bytes(theme_path);

	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	REQUIRE(ResourceSaver::save(my_theme, source_path) == OK);
	REQUIRE(ResourceSaver::save(theme, theme_path) == OK);
	CHECK(FileAccess::get_file_as_bytes(source_path) == source_bytes);
#ifdef TOOLS_ENABLED // Without the editor each save makes a new id for the external resource.
	CHECK(FileAccess::get_file_as_bytes(theme_path) == theme_bytes);
#endif

	// Only the three properties, not the finished items.
	const String text = FileAccess::get_file_as_string(theme_path);
	CHECK(text.contains("[gd_resource type=\"ColorTokenTheme\""));
	CHECK(text.contains("source = ExtResource("));
	CHECK(text.contains("built_in_links = false"));
	CHECK(text.contains("\"DangerButton/styles/normal:bg_color\": &\"problem\""));
	CHECK_FALSE(text.contains("StyleBoxFlat"));
	CHECK_FALSE(text.contains("Label/colors/font_color ="));
	CHECK_FALSE(text.contains("default_font_size"));

	const Ref<ColorTokenTheme> loaded = ResourceLoader::load(theme_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	loaded->update();
	CHECK(loaded->get_color("font_color", "MapLabel") == ink_dark);
	CHECK(get_flat_color(loaded, "DangerButton", "normal", "bg_color") == problem_dark);
	CHECK(loaded->get_font_size("font_size", "Label") == 21);
}

TEST_CASE("[SceneTree][ColorTokenTheme] A copy has the same links and items") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("Label/colors/font_color", "ink");
	colors.end_frame();
	const Ref<ColorTokenTheme> copy = theme->duplicate();
	REQUIRE(copy.is_valid());
	CHECK(copy->get_source() == theme->get_source());
	CHECK_FALSE(copy->is_built_in_links());
	copy->set_color_link("Label/colors/font_color", "problem");
	colors.end_frame();
	CHECK(copy->get_color("font_color", "Label") == problem_light);
	CHECK(theme->get_color("font_color", "Label") == ink_light);

	// Reload into the same resource: all properties get the values they have, the items come back.
	CHECK(theme->copy_from(theme->duplicate()) == OK);
	colors.end_frame();
	CHECK(theme->get_color("font_color", "Label") == ink_light);
	CHECK(theme->get_font_size("font_size", "Label") == 21);
}

TEST_CASE("[SceneTree][ColorTokenTheme] A freed theme no longer listens") {
	ColorsScope colors;
	{
		const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
		theme->update();
	}
	MessageRecorder messages;
	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(messages.errors.is_empty());
}

} // namespace TestColorTokenTheme
