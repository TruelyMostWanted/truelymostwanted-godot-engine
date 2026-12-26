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
#include "scene/gui/check_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/color_token_theme.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/theme/theme_db.h"
#include "servers/color_tokens/color_token_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/inspector/color_token_theme_editor_plugin.h"
#include "scene/gui/option_button.h"
#endif // TOOLS_ENABLED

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

TEST_CASE("[SceneTree][ColorTokenTheme] A theme with a ColorTokenTheme as source gives one signal per look (REQ-21)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_color_link("Button/colors/font_color", "problem");
	colors.end_frame(); // It listens before its source does.
	const Ref<ColorTokenTheme> base = create_token_theme(create_my_theme());
	SUBCASE("The source has a link") {
		base->set_color_link("Label/colors/font_color", "ink");
	}
	SUBCASE("The source has nothing to color") {
		// Then it gives no signal, and the theme has to do it alone.
	}
	theme->set_source(base);
	colors.end_frame();

	SIGNAL_WATCH(theme.ptr(), "changed");
	const Array once = { {} };
	for (const ColorTokenServer::Mode mode : { ColorTokenServer::MODE_DARK, ColorTokenServer::MODE_LIGHT }) {
		const bool is_dark = mode == ColorTokenServer::MODE_DARK;
		colors->set_mode(mode);
		colors.end_frame();
		SIGNAL_CHECK("changed", once);
		CHECK(theme->get_color("font_color", "Button") == (is_dark ? problem_dark : problem_light));
		if (!base->get_color_links().is_empty()) {
			CHECK(theme->get_color("font_color", "Label") == (is_dark ? ink_dark : ink_light));
		}
	}
	SIGNAL_UNWATCH(theme.ptr(), "changed");
}

TEST_CASE("[SceneTree][ColorTokenTheme] A theme built between two changes of one frame ends in the look of now (REQ-5)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	theme->set_color_link("Label/colors/font_color", "ink");
	colors.end_frame();

	colors->set_mode(ColorTokenServer::MODE_DARK);
	theme->set_color_link("Button/styles/normal:bg_color", "problem");
	theme->update();
	CHECK(theme->get_color("font_color", "Label") == ink_dark);
	colors->set_mode(ColorTokenServer::MODE_LIGHT);
	CHECK_FALSE(colors->flush());
	CHECK(theme->get_color("font_color", "Label") == ink_light);
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == problem_light);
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

TEST_CASE("[SceneTree][ColorTokenTheme] The lists of the inspector have the items of the source and the default theme (REQ-15)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = create_my_theme();
	my_theme->set_color("road_color", "MyMap", fixed);
	my_theme->set_constant("road_width", "MyRoad", 3);
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);

	const PackedStringArray types = theme->get_linkable_types();
	for (const char *type : { "Button", "DangerButton", "Label", "MapLabel", "MyMap", "ProgressBar" }) {
		CHECK_MESSAGE(types.has(type), type);
	}
	CHECK_FALSE(types.has("MyRoad")); // No color.
	PackedStringArray sorted_types = types;
	sorted_types.sort();
	CHECK(types == sorted_types);

	const auto find_properties = [&theme](const StringName &p_type, const StringName &p_item, bool &r_found) {
		r_found = false;
		for (const ColorTokenTheme::LinkableItem &item : theme->get_linkable_items(p_type)) {
			if (item.name == p_item) {
				CHECK_FALSE_MESSAGE(r_found, "Each item stands in the list once.");
				r_found = true;
				return item.properties;
			}
		}
		return Vector<StringName>();
	};
	bool found = false;
	CHECK(find_properties("DangerButton", "font_color", found).is_empty()); // Of Button.
	CHECK(found);
	CHECK(find_properties("DangerButton", "normal", found) == Vector<StringName>({ "bg_color", "border_color", "shadow_color" }));
	CHECK(find_properties("HSeparator", "separator", found) == Vector<StringName>({ "color" }));
	CHECK(find_properties("MyMap", "road_color", found).is_empty());
	CHECK(found);
	find_properties("Label", "normal", found); // A StyleBoxEmpty.
	CHECK_FALSE(found);

	// Every entry can be linked, without a message.
	for (const char *type : { "Button", "DangerButton", "Tree", "MyMap" }) {
		for (const ColorTokenTheme::LinkableItem &item : theme->get_linkable_items(type)) {
			if (item.properties.is_empty()) {
				const String path = vformat("%s/colors/%s", type, item.name);
				CHECK_MESSAGE(theme->has_linked_item(path), path);
			}
			for (const StringName &property : item.properties) {
				const String path = vformat("%s/styles/%s:%s", type, item.name, property);
				CHECK_MESSAGE(theme->has_linked_item(path), path);
			}
		}
	}
}

TEST_CASE("[SceneTree][ColorTokenTheme] A link to nothing is known, a new link gets a fitting token (REQ-15, REQ-17)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	CHECK(theme->has_linked_item("DangerButton/styles/normal:bg_color"));
	CHECK(theme->has_linked_item("MapLabel/colors/font_color"));
	CHECK_FALSE(theme->has_linked_item("DangerButon/styles/normal:bg_color"));
	CHECK_FALSE(theme->has_linked_item("Label/styles/normal:bg_color"));
	CHECK_FALSE(theme->has_linked_item("Label/colors/fnt_color"));
	CHECK_FALSE(theme->has_linked_item("Label"));

	CHECK(theme->get_suggested_token("DangerButton/styles/normal:bg_color") == StringName("surface")); // Of Button.
	CHECK(theme->get_suggested_token("Button/styles/pressed:bg_color") == StringName("accent"));
	CHECK(theme->get_suggested_token("MyMap/colors/road_color") == StringName("text"));
	CHECK(theme->get_suggested_token("MyMap/styles/panel:border_color") == StringName("border"));
	CHECK(theme->get_suggested_token("MyMap/styles/panel:bg_color") == StringName("surface"));
}

TEST_CASE("[SceneTree][ColorTokenTheme] The inspector gets only the own properties") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	SIGNAL_WATCH(theme.ptr(), "property_list_changed");
	theme->set_color_link("Label/colors/font_color", "ink");
	colors.end_frame();
	REQUIRE(theme->has_color("font_color", "Label"));
	SIGNAL_CHECK_FALSE("property_list_changed"); // Else the inspector would build all rows again after each change.
	SIGNAL_UNWATCH(theme.ptr(), "property_list_changed");

	for (const bool reversed : { false, true }) { // The inspector asks for the reversed list.
		List<PropertyInfo> properties;
		theme->get_property_list(&properties, reversed);
		int own_count = 0;
		for (const PropertyInfo &info : properties) {
			CHECK_FALSE_MESSAGE(info.name.contains_char('/'), info.name);
			CHECK(info.name != "Label"); // The group of a type.
			own_count += info.name == "source" || info.name == "built_in_links" || info.name == "color_links";
		}
		CHECK(own_count == 3);
	}
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][ColorTokenTheme] The inspector names a wrong path and a wrong token (REQ-17)") {
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	const String wrong_item = "No theme item \"DangerButon/styles/normal:bg_color\".";
	const String wrong_token = "No token \"inc\".";
	CHECK(EditorPropertyColorLinks::get_link_messages(theme, "MapLabel/colors/font_color", "ink").is_empty());
	CHECK(EditorPropertyColorLinks::get_link_messages(theme, "DangerButon/styles/normal:bg_color", "problem") == PackedStringArray({ wrong_item }));
	CHECK(EditorPropertyColorLinks::get_link_messages(theme, "MapLabel/colors/font_color", "inc") == PackedStringArray({ wrong_token }));
	CHECK(EditorPropertyColorLinks::get_link_messages(theme, "DangerButon/styles/normal:bg_color", "inc") == PackedStringArray({ wrong_item, wrong_token }));
}

TEST_CASE("[Editor][ColorTokenTheme] The inspector shows the token of a link, also one that does not exist (#2882)") {
	ColorsScope colors;
	const String path = "MapLabel/colors/font_color";
	const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
	MessageRecorder messages; // The theme warns about the unknown token.
	theme->set_color_link(path, "inc");
	EditorPropertyColorLinks *property = memnew(EditorPropertyColorLinks(theme));
	SceneTree::get_singleton()->get_root()->add_child(property);
	property->update_property();

	const TypedArray<Node> buttons = property->find_children("*", "OptionButton", true, false);
	REQUIRE(buttons.size() == 1);
	const OptionButton *button = Object::cast_to<OptionButton>(buttons[0]);
	CHECK(button->get_text() == "inc");
	CHECK(button->get_item_text(button->get_selected()) == "inc");
	CHECK(button->is_item_disabled(button->get_selected()));
	const Ref<DPITexture> swatch = button->get_button_icon();
	REQUIRE(swatch.is_valid());
	CHECK(swatch->get_source().contains("fill=\"#ff00ff\""));

	theme->set_color_link(path, "ink");
	property->update_property();
	CHECK(button->get_text() == "ink");
	CHECK_FALSE(button->is_item_disabled(button->get_selected()));

	theme->set_color_link(path, "inc");
	property->update_property();
	CHECK(button->get_text() == "inc");

	memdelete(property);
	CHECK(messages.errors.is_empty());
}

TEST_CASE("[SceneTree][ColorTokenTheme] The inspector plugin takes only a ColorTokenTheme") {
	Ref<EditorInspectorPluginColorTokenTheme> plugin;
	plugin.instantiate();
	const Ref<Theme> plain = create_my_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(plain);
	CHECK(plugin->can_handle(theme.ptr()));
	CHECK_FALSE(plugin->can_handle(plain.ptr()));
	CHECK_FALSE(plugin->can_handle(nullptr));
}
#endif // TOOLS_ENABLED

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
	my_theme->set_path(source_path, true); // Saving puts the old, empty path back, and a theme without a path is saved inside of the other one.
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
	theme->set_color_link("MapLabel/colors/font_color", "ink");
	colors.end_frame();
	REQUIRE(ResourceSaver::save(theme, theme_path) == OK);
	const Vector<uint8_t> source_bytes = FileAccess::get_file_as_bytes(source_path);
#ifdef TOOLS_ENABLED // Without the editor each save makes a new id for the external resource.
	const Vector<uint8_t> theme_bytes = FileAccess::get_file_as_bytes(theme_path);
#endif

	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	REQUIRE(ResourceSaver::save(my_theme, source_path) == OK);
	REQUIRE(ResourceSaver::save(theme, theme_path) == OK);
	CHECK(FileAccess::get_file_as_bytes(source_path) == source_bytes);
#ifdef TOOLS_ENABLED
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
	const uint32_t listener_count = colors->get_listener_count();
	{
		const Ref<ColorTokenTheme> theme = create_token_theme(create_my_theme());
		theme->update();
		CHECK(colors->get_listener_count() == listener_count + 1);
	}
	CHECK(colors->get_listener_count() == listener_count);
	MessageRecorder messages;
	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(messages.errors.is_empty());
}

TEST_CASE("[SceneTree][ColorTokenTheme] An own link wins, then the source, then the link of the engine (REQ-9, REQ-10)") {
	ColorsScope colors;
	const Color text = colors->get_color("text");
	const Color surface = colors->get_color("surface");
	const Ref<Theme> my_theme = create_my_theme(); // Sets "Label/colors/font_color" and "Button/styles/normal".
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_built_in_links(true);
	theme->set_color_link("LineEdit/colors/font_color", "ink");
	theme->set_color_link("CheckBox/colors/font_color", "ink");
	my_theme->set_color("font_color", "CheckBox", fixed);
	MessageRecorder messages;
	colors.end_frame();

	CHECK(theme->get_color("font_color", "LineEdit") == ink_light);
	CHECK(theme->get_color_link("LineEdit/colors/font_color") == StringName("ink"));
	CHECK(theme->get_color("font_color", "CheckBox") == ink_light);
	CHECK(theme->get_color("font_color", "Label") == fixed);
	CHECK(theme->get_color_link("Label/colors/font_color").is_empty());
	CHECK(theme->get_stylebox("normal", "Button") == my_theme->get_stylebox("normal", "Button"));
	CHECK(theme->get_color("font_color", "Button") == text);
	CHECK(theme->get_color_link("Button/colors/font_color") == StringName("text"));
	CHECK(get_flat_color(theme, "Button", "hover", "bg_color") == colors->get_color("surface_hover"));
	CHECK(get_flat_color(theme, "PanelContainer", "panel", "bg_color") == surface);

	// An OptionButton is a Button and takes its box from the source, as in every theme.
#ifndef ADVANCED_GUI_DISABLED // Without the class, ClassDB knows no Button above it.
	CHECK_FALSE(theme->has_stylebox("normal", "OptionButton"));
	CHECK(theme->get_color_link("OptionButton/styles/normal:bg_color").is_empty());
#endif // ADVANCED_GUI_DISABLED
	CHECK(theme->get_color_link("OptionButton/styles/hover:bg_color") == StringName("surface_hover"));

	theme->set_built_in_links(false);
	colors.end_frame();
	CHECK_FALSE(theme->has_color("font_color", "Button"));
	CHECK_FALSE(theme->has_stylebox("hover", "Button"));
	CHECK_FALSE(theme->has_icon("arrow", "OptionButton"));
	CHECK(theme->get_color_link("Button/colors/font_color").is_empty());
	CHECK(theme->get_color("font_color", "LineEdit") == ink_light);
	CHECK(messages.errors.is_empty());
	CHECK(messages.warnings.is_empty());
}

TEST_CASE("[SceneTree][ColorTokenTheme] A type variation keeps the links of the engine for its other colors (REQ-9)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = memnew(Theme);
	my_theme->set_type_variation("DangerButton", "Button");
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_built_in_links(true);
	theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
	colors.end_frame();
	CHECK(get_flat_color(theme, "DangerButton", "normal", "bg_color") == problem_light);
	CHECK(get_flat_color(theme, "DangerButton", "normal", "border_color") == colors->get_color("border"));

	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(get_flat_color(theme, "DangerButton", "normal", "bg_color") == problem_dark);
	CHECK(get_flat_color(theme, "DangerButton", "normal", "border_color") == colors->get_color("border"));
	CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == colors->get_color("surface"));
}

TEST_CASE("[SceneTree][ColorTokenTheme] The order of the links does not count (REQ-10)") {
	ColorsScope colors;
	const Ref<Theme> my_theme = create_my_theme();
	for (const bool is_base_first : { false, true }) {
		CAPTURE(is_base_first);
		const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
		if (is_base_first) {
			theme->set_color_link("Button/styles/normal:border_color", "ink");
		}
		theme->set_color_link("DangerButton/styles/normal:bg_color", "problem");
		if (!is_base_first) {
			theme->set_color_link("Button/styles/normal:border_color", "ink");
		}
		colors.end_frame();
		CHECK(get_flat_color(theme, "DangerButton", "normal", "bg_color") == problem_light);
		CHECK(get_flat_color(theme, "DangerButton", "normal", "border_color") == ink_light);
		CHECK(get_flat_color(theme, "Button", "normal", "bg_color") == fixed);
	}
}

// The box that a control of this type draws: each theme is asked for all types, as in ThemeOwner.
static Ref<StyleBox> find_drawn_box(const Ref<Theme> &p_theme, const StringName &p_type, const StringName &p_item) {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	Vector<StringName> types;
	StringName base = p_type;
	while (!default_theme->get_type_variation_base(base).is_empty()) {
		types.push_back(base);
		base = default_theme->get_type_variation_base(base);
	}
	ThemeDB::get_singleton()->get_native_type_dependencies(base, types);
	for (const Ref<Theme> &theme : { p_theme, default_theme }) {
		for (const StringName &type : types) {
			if (theme->has_stylebox(p_item, type)) {
				return theme->get_stylebox(p_item, type);
			}
		}
	}
	return Ref<StyleBox>();
}

TEST_CASE("[SceneTree][ColorTokenTheme] Controls without a box of their own color keep it (REQ-9, REQ-18)") {
	ColorsScope colors;
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_built_in_links(true);
	colors.end_frame();

	int empty_count = 0;
	List<StringName> types;
	default_theme->get_stylebox_type_list(&types);
	for (const StringName &type : types) {
		List<StringName> items;
		default_theme->get_stylebox_list(type, &items);
		for (const StringName &item : items) {
			const String path = vformat("%s/%s", type, item);
			const Ref<StyleBox> default_box = default_theme->get_stylebox(item, type);
			const Ref<StyleBox> box = find_drawn_box(theme, type, item);
			REQUIRE_MESSAGE(box.is_valid(), path);
			CHECK_MESSAGE(box->get_minimum_size() == default_box->get_minimum_size(), path);
			CHECK_MESSAGE(box->get_class() == default_box->get_class(), path);
			if (default_box->get_class() == "StyleBoxEmpty") {
				CHECK_MESSAGE(box == default_box, path);
				empty_count++;
			}
		}
	}
	CHECK(empty_count >= 14); // Those of the four types below are among them.

	for (const char *type : { "CheckBox", "CheckButton", "FlatButton", "FlatMenuButton" }) {
		for (const char *item : { "normal", "hover", "disabled" }) {
			const String path = vformat("%s/%s", type, item);
			CHECK_MESSAGE(find_drawn_box(theme, type, item) == default_theme->get_stylebox(item, type), path);
		}
	}

	// The controls themselves.
	CheckBox *check_box = memnew(CheckBox);
	check_box->set_theme(theme);
	Button *flat_button = memnew(Button);
	flat_button->set_theme(theme);
	flat_button->set_theme_type_variation("FlatButton");
	SceneTree::get_singleton()->get_root()->add_child(check_box);
	SceneTree::get_singleton()->get_root()->add_child(flat_button);
	CHECK(check_box->get_theme_stylebox("normal") == default_theme->get_stylebox("normal", "CheckBox"));
	CHECK(check_box->get_theme_stylebox("pressed") == default_theme->get_stylebox("pressed", "CheckBox"));
	CHECK(flat_button->get_theme_stylebox("normal") == default_theme->get_stylebox("normal", "FlatButton"));
	memdelete(check_box);
	memdelete(flat_button);

	// A box of the source counts for them too, as in every theme.
	const Ref<Theme> my_theme = create_my_theme(); // Sets "Button/styles/normal".
	theme->set_source(my_theme);
	colors.end_frame();
	CHECK_FALSE(theme->has_stylebox("normal", "CheckBox"));
	CHECK(theme->has_stylebox("pressed", "CheckBox"));
}

TEST_CASE("[SceneTree][ColorTokenTheme] A set bit of a BitmaskEdit has another box than an empty one (REQ-9)") {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	if (!default_theme->has_stylebox("on", "BitmaskEdit")) {
		MESSAGE("Skipped: this build has no BitmaskEdit (#946).");
		return;
	}
	ColorsScope colors;
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_built_in_links(true);
	for (const ColorTokenServer::Mode mode : { ColorTokenServer::MODE_LIGHT, ColorTokenServer::MODE_DARK }) {
		colors->set_mode(mode);
		colors.end_frame();
		CHECK(get_flat_color(theme, "BitmaskEdit", "off", "bg_color") == colors->get_color("surface"));
		CHECK(get_flat_color(theme, "BitmaskEdit", "disabled", "bg_color") == colors->get_color("surface"));
		CHECK(get_flat_color(theme, "BitmaskEdit", "on", "bg_color") == colors->get_color("accent"));
		CHECK(get_flat_color(theme, "BitmaskEdit", "on_disabled", "bg_color") == colors->get_color("accent"));
		CHECK(theme->get_color("font_on_color", "BitmaskEdit") == colors->get_color("accent_text"));
		for (const char *item : { "off", "on", "on_disabled", "disabled" }) {
			const Ref<StyleBoxFlat> box = theme->get_stylebox(item, "BitmaskEdit");
			CHECK_MESSAGE(box->get_border_width_min() > 0, item);
		}
	}
}

TEST_CASE("[SceneTree][ColorTokenTheme] Another look keeps shapes, margins and a larger font (REQ-9)") {
	ColorsScope colors;
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	const Ref<Theme> my_theme = memnew(Theme);
	const Ref<ColorTokenTheme> theme = create_token_theme(my_theme);
	theme->set_built_in_links(true);
	my_theme->set_default_font_size(31);
	my_theme->set_font_size("font_size", "Button", 40);
	colors.end_frame();
	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	CHECK(theme->get_default_font_size() == 31);
	CHECK(theme->get_font_size("font_size", "Button") == 40);

	const Ref<StyleBoxFlat> style = theme->get_stylebox("normal", "Button");
	const Ref<StyleBoxFlat> default_style = default_theme->get_stylebox("normal", "Button");
	REQUIRE(style.is_valid());
	REQUIRE(default_style.is_valid());
	CHECK(style->get_minimum_size() == default_style->get_minimum_size());
	CHECK(style->get_corner_radius(CORNER_TOP_LEFT) == default_style->get_corner_radius(CORNER_TOP_LEFT));
	// A panel and a button on it have the same color, the line shows where the button is.
	CHECK(style->get_border_width_min() > 0);
}

TEST_CASE("[SceneTree][ColorTokenTheme] Icons with one color follow the text, all others stay (REQ-9)") {
	ColorsScope colors;
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_built_in_links(true);
	colors.end_frame();
	const Ref<DPITexture> default_icon = default_theme->get_icon("arrow", "OptionButton");
	const Ref<DPITexture> light_icon = theme->get_icon("arrow", "OptionButton");
	REQUIRE(default_icon.is_valid());
	REQUIRE(light_icon.is_valid());
	CHECK(light_icon != default_icon);
	CHECK(default_icon->get_color_map().is_empty());
	CHECK(light_icon->get_size() == default_icon->get_size());
	const Array light_colors = light_icon->get_color_map().values();
	REQUIRE(light_colors.size() == 1);
	CHECK(light_colors[0] == Variant(colors->get_color("text")));

	colors->set_mode(ColorTokenServer::MODE_DARK);
	colors.end_frame();
	const Ref<DPITexture> dark_icon = theme->get_icon("arrow", "OptionButton");
	REQUIRE(dark_icon.is_valid());
	const Array dark_colors = dark_icon->get_color_map().values();
	REQUIRE(dark_colors.size() == 1);
	CHECK(dark_colors[0] == Variant(colors->get_color("text")));

	// Drawn once for each look.
	colors->set_mode(ColorTokenServer::MODE_LIGHT);
	colors.end_frame();
	CHECK(theme->get_icon("arrow", "OptionButton") == light_icon);

	// The box and its check mark, and what shows a color of the user.
	CHECK_FALSE(theme->has_icon("checked", "CheckBox"));
	CHECK(theme->has_icon("unchecked", "CheckBox"));
	// The checkerboard behind a transparent color.
	CHECK_FALSE(theme->has_icon("sample_bg", "ColorPicker"));
	CHECK_FALSE(theme->has_icon("bg", "ColorPickerButton"));
	CHECK_FALSE(theme->has_icon("preset_bg", "ColorPresetButton"));
	CHECK_FALSE(theme->has_icon("completion_color_bg", "CodeEdit"));
	CHECK_FALSE(theme->has_icon("picker_cursor", "ColorPicker"));
}

TEST_CASE("[SceneTree][ColorTokenTheme] Only these items of the default theme have no link (REQ-9)") {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	Ref<ColorTokenTheme> theme;
	theme.instantiate();
	static const char *kept_items[] = {
		"AchievementItem/icon_locked_modulate",
		"CheckBox/checkbox_unchecked_color",
		"CheckButton/button_unchecked_color",
		"CodeEdit/bookmark_color",
		"CodeEdit/breakpoint_color",
		"CodeEdit/completion_existing_color",
		"CodeEdit/executing_line_color",
		"CodeEdit/folded_code_region_color",
		"CodeEdit/word_highlighted_color",
		"ColorPicker/focused_not_editing_cursor_color",
		"FileDialog/file_icon_color",
		"FileDialog/folder_icon_color",
		"GraphEdit/connection_hover_tint_color",
		"GraphEdit/connection_rim_color",
		"GraphEdit/connection_valid_target_tint_color",
		"GraphEdit/selection_fill",
		"GraphEditMinimap/resizer_color",
		"GraphFrame/resizer_color",
		"GraphNode/resizer_color",
		"ItemList/scroll_hint_color",
		"JSONEdit/mark_color",
		"LineEdit/clear_button_color",
		"LineEdit/clear_button_color_pressed",
		"ScrollContainer/scroll_hint_horizontal_color",
		"ScrollContainer/scroll_hint_vertical_color",
		"SpinBox/down_disabled_icon_modulate",
		"SpinBox/down_hover_icon_modulate",
		"SpinBox/down_icon_modulate",
		"SpinBox/down_pressed_icon_modulate",
		"SpinBox/up_disabled_icon_modulate",
		"SpinBox/up_hover_icon_modulate",
		"SpinBox/up_icon_modulate",
		"SpinBox/up_pressed_icon_modulate",
		"SplitContainer/touch_dragger_color",
		"SplitContainer/touch_dragger_hover_color",
		"SplitContainer/touch_dragger_pressed_color",
		"TabBar/drop_mark_color",
		"TabContainer/drop_mark_color",
		"TextEdit/word_highlighted_color",
		"Tree/scroll_hint_color",
	};
	HashSet<String> expected;
	for (const char *item : kept_items) {
		expected.insert(item);
	}
	// The checkerboard behind a picture, in a build with PaintCanvas (#940).
	for (const char *item : { "checker_dark_color", "checker_light_color" }) {
		if (default_theme->has_color(item, "PaintCanvas")) {
			expected.insert(String("PaintCanvas/") + item);
		}
	}
	List<StringName> types;
	default_theme->get_color_type_list(&types);
	for (const StringName &type : types) {
		List<StringName> items;
		default_theme->get_color_list(type, &items);
		for (const StringName &item : items) {
			const String name = item;
			const String path = vformat("%s/colors/%s", type, item);
			const bool is_linked = !theme->get_color_link(path).is_empty();
			if (name.contains("outline") || name.contains("shadow") || default_theme->get_color(item, type).a == 0.0) {
				CHECK_FALSE_MESSAGE(is_linked, path);
				continue;
			}
			const String short_path = vformat("%s/%s", type, item);
			CHECK_MESSAGE(is_linked != expected.has(short_path), path);
			expected.erase(short_path);
		}
	}
	for (const String &path : expected) {
		FAIL_CHECK("The default theme has no item " << path);
	}
}

static float get_contrast(const Color &p_a, const Color &p_b) {
	const float a = p_a.srgb_to_linear().get_luminance();
	const float b = p_b.srgb_to_linear().get_luminance();
	return (MAX(a, b) + 0.05f) / (MIN(a, b) + 0.05f);
}

// The filled box that a control of this type draws for one of the items, the first one it finds.
static bool find_box_color(const Ref<Theme> &p_theme, const Vector<StringName> &p_types, const Vector<String> &p_items, Color &r_color) {
	for (const String &item : p_items) {
		for (const StringName &type : p_types) {
			if (!p_theme->has_stylebox(item, type)) {
				continue;
			}
			const Ref<StyleBoxFlat> style = p_theme->get_stylebox(item, type);
			if (style.is_valid() && style->is_draw_center_enabled() && style->get_bg_color().a > 0.0) {
				r_color = style->get_bg_color();
				return true;
			}
			break;
		}
	}
	return false;
}

TEST_CASE("[SceneTree][ColorTokenTheme] Every text of the built-in controls can be read, light and dark (REQ-9)") {
	// Text whose box has another name than its state.
	struct TextOnBox {
		const char *type;
		const char *item;
		const char *box_type;
		const char *box;
	};
	static const TextOnBox texts[] = {
		{ "ProgressBar", "font_color", "ProgressBar", "background" },
		{ "ProgressBar", "font_color", "ProgressBar", "fill" },
		{ "Window", "title_color", "Window", "embedded_border" },
		{ "Window", "title_color", "Window", "embedded_unfocused_border" },
		{ "Tree", "title_button_color", "Tree", "title_button_normal" },
		{ "Tree", "title_button_color", "Tree", "title_button_hover" },
		{ "Tree", "title_button_color", "Tree", "title_button_pressed" },
		{ "Tree", "font_color", "Tree", "custom_button" },
		{ "Tree", "custom_button_font_highlight", "Tree", "custom_button_hover" },
		{ "Tree", "font_color", "Tree", "custom_button_pressed" },
		{ "DataTableGrid", "title_button_color", "DataTableGrid", "title_button_normal" },
		{ "DataTableGrid", "title_invalid_color", "DataTableGrid", "title_button_normal" },
		{ "DataTableGrid", "title_type_color", "DataTableGrid", "title_type_chip" },
		{ "GraphNodeTitleLabel", "font_color", "GraphNode", "titlebar" },
		{ "GraphNodeTitleLabel", "font_color", "GraphNode", "titlebar_selected" },
		{ "FoldableContainer", "font_color", "FoldableContainer", "title_panel" },
		{ "FoldableContainer", "hover_font_color", "FoldableContainer", "title_hover_panel" },
		{ "FoldableContainer", "hover_font_color", "FoldableContainer", "title_collapsed_hover_panel" },
		{ "FoldableContainer", "collapsed_font_color", "FoldableContainer", "title_collapsed_panel" },
		{ "TimeSpanPicker", "sign_pressed_font_color", "TimeSpanPicker", "sign_pressed" },
		{ "DateTimePicker", "day_picked_font_color", "DateTimePicker", "day_picked" },
		{ "CommandConsole", "warning_color", "CommandConsole", "panel" },
		{ "CommandConsole", "error_color", "CommandConsole", "panel" },
		{ "CommandConsole", "command_color", "CommandConsole", "panel" },
		{ "AchievementItem", "description_color", "AchievementItem", "panel" },
	};

	ColorsScope colors;
	colors->set_tokens(Ref<ColorTokens>()); // The colors of the engine.
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	const Ref<ColorTokenTheme> theme = create_token_theme(Ref<Theme>());
	theme->set_built_in_links(true);

	for (const ColorTokenServer::Mode mode : { ColorTokenServer::MODE_LIGHT, ColorTokenServer::MODE_DARK }) {
		colors->set_mode(mode);
		colors.end_frame();
		const char *look = mode == ColorTokenServer::MODE_LIGHT ? " (light)" : " (dark)";

		for (const TextOnBox &text : texts) {
			const String path = vformat("%s/%s on %s/%s", text.type, text.item, text.box_type, text.box) + look;
			Color box;
			const bool has_box = find_box_color(theme, { text.box_type }, { text.box }, box);
			CHECK_MESSAGE(has_box, path);
			if (has_box) {
				CHECK_MESSAGE(get_contrast(theme->get_color(text.item, text.type), box) >= 4.5f, path);
			}
		}

		int text_count = 0;
		List<StringName> types;
		default_theme->get_color_type_list(&types);
		for (const StringName &type : types) {
			Vector<StringName> type_chain = { type };
			const StringName base = default_theme->get_type_variation_base(type);
			ThemeDB::get_singleton()->get_native_type_dependencies(base.is_empty() ? type : base, type_chain);
			List<StringName> items;
			default_theme->get_color_list(type, &items);
			for (const StringName &item : items) {
				const String name = item;
				if (!name.begins_with("font_") || name.contains("outline") || name.contains("shadow") || default_theme->get_color(item, type).a == 0.0) {
					continue;
				}
				const String state = name.trim_prefix("font_").trim_suffix("_color");
				Color box = colors->get_color("surface"); // Without an own box it stands on a panel.
				if (name == "font_selected_color" && theme->has_color("selection_color", type)) {
					box = theme->get_color("selection_color", type);
				} else if (state == "hover_pressed") {
					find_box_color(theme, type_chain, { state, "pressed", "normal" }, box);
				} else {
					find_box_color(theme, type_chain, { state, "tab_" + state, "normal", "panel" }, box);
				}
				const String path = vformat("%s/%s", type, item) + look;
				CHECK_MESSAGE(get_contrast(theme->get_color(item, type), box) >= 4.5f, path);
				text_count++;
			}
		}
		CHECK(text_count > 60); // The loop found the texts.
	}
}

} // namespace TestColorTokenTheme
