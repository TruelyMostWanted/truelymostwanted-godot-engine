/**************************************************************************/
/*  test_color_tokens.cpp                                                 */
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

TEST_FORCE_LINK(test_color_tokens)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "servers/color_tokens/color_tokens.h"
#include "servers/settings/accessibility_color_scheme.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestColorTokens {

struct ExpectedToken {
	const char *name;
	const char *scheme_role; // Empty: the scheme has no color for it.
	const char *light;
	const char *dark;
};

// The numbers of the class page and of the picture with the common names.
static const ExpectedToken expected_tokens[] = {
	{ "background", "surface", "F1F3F6", "1B1D22" },
	{ "surface", "surface", "FFFFFF", "272A31" },
	{ "surface_hover", "accent", "E6EBF2", "343842" },
	{ "text", "text", "1B1F24", "E8EAED" },
	{ "text_muted", "text", "5B6470", "A3ABB8" },
	{ "field_text", "field_text", "1B1F24", "E8EAED" },
	{ "accent", "accent", "2F6BD0", "3A68BF" },
	{ "accent_text", "text", "FFFFFF", "FFFFFF" },
	{ "accent_border", "accent_border", "1D4F9E", "8DB4FF" },
	{ "selection", "selection", "B9D3FF", "34507F" },
	{ "focus", "focus", "1D4F9E", "9CC0FF" },
	{ "border", "border", "848D9A", "787F8D" },
	{ "ok", "ok", "1E7A3C", "6FD08C" },
	{ "caution", "caution", "8A5A00", "F0C05A" },
	{ "problem", "problem", "C02B2B", "FF8A80" },
	{ "info", "text", "2563B8", "82B4FF" },
	{ "series_1", "", "0072B2", "56B4E9" },
	{ "series_2", "", "C75000", "FF9340" },
	{ "series_3", "", "00876A", "2FBF95" },
	{ "series_4", "", "B04A86", "E58FC0" },
	{ "series_5", "", "8A7000", "F0E442" },
	{ "series_6", "", "5B3FA8", "A99BFF" },
	{ "series_7", "", "3D4650", "F2F2F2" },
	{ "series_8", "", "8C2A1A", "D8654F" },
};

struct InvalidRename {
	const char *old_name;
	const char *new_name;
};

static const Color unknown_color = Color(1, 0, 1);

static Ref<ColorTokens> create_tokens() {
	Ref<ColorTokens> tokens;
	tokens.instantiate();
	return tokens;
}

// The arguments of "changed", emitted p_count times.
static Array emitted(int p_count) {
	Array result;
	for (int i = 0; i < p_count; i++) {
		result.push_back(Array());
	}
	return result;
}

static float get_contrast(const Color &p_a, const Color &p_b) {
	const float a = p_a.srgb_to_linear().get_luminance();
	const float b = p_b.srgb_to_linear().get_luminance();
	return (MAX(a, b) + 0.05f) / (MIN(a, b) + 0.05f);
}

TEST_CASE("[ColorTokens] A new resource is empty and its dictionaries are read-only") {
	Ref<ColorTokens> tokens = create_tokens();
	CHECK(tokens->get_light().is_empty());
	CHECK(tokens->get_dark().is_empty());
	CHECK(tokens->get_high_contrast_light().is_empty());
	CHECK(tokens->get_high_contrast_dark().is_empty());
	CHECK(tokens->get_light().is_read_only());
	CHECK(tokens->get_dark().is_read_only());
	CHECK(tokens->get_high_contrast_light().is_read_only());
	CHECK(tokens->get_high_contrast_dark().is_read_only());
	CHECK(tokens->get_token_names().is_empty());
	CHECK_FALSE(tokens->has_token("text"));
}

TEST_CASE("[ColorTokens] Writing into a dictionary gives an error and changes nothing") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 1));
	SIGNAL_WATCH(tokens.ptr(), "changed");

	Dictionary light = tokens->get_light();
	CHECK(light.is_read_only());
	{
		ErrorDetector errors;
		ERR_PRINT_OFF;
		CHECK_FALSE(light.set(StringName("ink"), Color(1, 0, 0)));
		ERR_PRINT_ON;
		CHECK(errors.has_error);
	}
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 1));
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] Set, read and clear the color of one look (REQ-2)") {
	Ref<ColorTokens> tokens = create_tokens();
	SIGNAL_WATCH(tokens.ptr(), "changed");

	for (int i = 0; i < ColorTokens::APPEARANCE_MAX; i++) {
		const ColorTokens::Appearance appearance = ColorTokens::Appearance(i);
		const Color color = Color(0.25f * i, 0.5, 0.75);
		CHECK_FALSE(tokens->has_color("ink", appearance));
		tokens->set_color("ink", appearance, color);
		SIGNAL_CHECK("changed", emitted(1));
		CHECK(tokens->has_color("ink", appearance));
		CHECK(tokens->get_color("ink", appearance) == color);
	}
	CHECK(tokens->has_token("ink"));
	CHECK_FALSE(tokens->has_token("Ink"));
	CHECK(tokens->get_light().size() == 1);
	CHECK(tokens->get_dark().size() == 1);
	CHECK(tokens->get_high_contrast_light().size() == 1);
	CHECK(tokens->get_high_contrast_dark().size() == 1);
	CHECK(tokens->get_light().is_read_only());

	for (int i = 0; i < ColorTokens::APPEARANCE_MAX; i++) {
		const ColorTokens::Appearance appearance = ColorTokens::Appearance(i);
		CHECK(tokens->has_token("ink"));
		tokens->clear_color("ink", appearance);
		SIGNAL_CHECK("changed", emitted(1));
		CHECK_FALSE(tokens->has_color("ink", appearance));
	}
	// The last color is gone, and the name with it.
	CHECK_FALSE(tokens->has_token("ink"));
	CHECK(tokens->get_token_names().is_empty());

	// Without a color nothing happens.
	ErrorDetector errors;
	tokens->clear_color("ink", ColorTokens::APPEARANCE_LIGHT);
	CHECK_FALSE(errors.has_error);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] A missing color of an own name takes the next best (REQ-2)") {
	const Color light = Color(0.1, 0.2, 0.3);
	const Color dark = Color(0.7, 0.8, 0.9);
	const Color high_contrast_light = Color(0, 0, 0.5);
	const Color high_contrast_dark = Color(1, 1, 0.5);
	Ref<ColorTokens> tokens = create_tokens();
	ErrorDetector errors;

	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_DARK) == light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == light);

	tokens->set_color("paper", ColorTokens::APPEARANCE_DARK, dark);
	CHECK(tokens->get_color("paper", ColorTokens::APPEARANCE_LIGHT) == dark);
	CHECK(tokens->get_color("paper", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == dark);
	CHECK(tokens->get_color("paper", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == dark);

	tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, dark);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_DARK) == dark);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == dark);

	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT, high_contrast_light);
	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, high_contrast_dark);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == high_contrast_light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == high_contrast_dark);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == light);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_DARK) == dark);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[ColorTokens] The common names have a color in an empty resource (REQ-2, REQ-4)") {
	Ref<ColorTokens> tokens = create_tokens();
	const Ref<AccessibilityColorScheme> scheme_light = AccessibilityColorScheme::create_high_contrast_light();
	const Ref<AccessibilityColorScheme> scheme_dark = AccessibilityColorScheme::create_high_contrast_dark();
	ErrorDetector errors;

	for (const ExpectedToken &expected : expected_tokens) {
		CAPTURE(expected.name);
		const Color light = Color::html(expected.light);
		const Color dark = Color::html(expected.dark);
		const String role = expected.scheme_role;
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_LIGHT) == light);
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_DARK) == dark);
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == (role.is_empty() ? light : scheme_light->get_role_color(role, unknown_color)));
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == (role.is_empty() ? dark : scheme_dark->get_role_color(role, unknown_color)));
		CHECK_FALSE(tokens->has_token(expected.name));
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[ColorTokens] Own colors of a common name (REQ-2)") {
	const Color own = Color(0.2, 0.4, 0.6);
	Ref<ColorTokens> tokens = create_tokens();

	// The common color for dark comes before the own color for light.
	tokens->set_color("problem", ColorTokens::APPEARANCE_LIGHT, own);
	CHECK(tokens->get_color("problem", ColorTokens::APPEARANCE_LIGHT) == own);
	CHECK(tokens->get_color("problem", ColorTokens::APPEARANCE_DARK) == Color::html("FF8A80"));
	// The scheme color comes before the own color for light.
	CHECK(tokens->get_color("problem", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == AccessibilityColorScheme::create_high_contrast_light()->get_problem_color());

	// The scheme has no chart colors.
	tokens->set_color("series_1", ColorTokens::APPEARANCE_LIGHT, own);
	CHECK(tokens->get_color("series_1", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == own);
	CHECK(tokens->get_color("series_1", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == Color::html("56B4E9"));

	tokens->set_color("problem", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT, own);
	CHECK(tokens->get_color("problem", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == own);

	tokens->remove_token("problem");
	CHECK(tokens->get_color("problem", ColorTokens::APPEARANCE_LIGHT) == Color::html("C02B2B"));
}

TEST_CASE("[ColorTokens] Names are listed in the order in which they were added (REQ-3)") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("water", ColorTokens::APPEARANCE_DARK, Color(0, 0, 1));
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	tokens->set_color("_paper2", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 1));
	tokens->set_color("water", ColorTokens::APPEARANCE_LIGHT, Color(0, 1, 1));
	tokens->set_color("Ink", ColorTokens::APPEARANCE_LIGHT, Color(1, 0, 0));
	CHECK(tokens->get_token_names() == PackedStringArray({ "water", "ink", "_paper2", "Ink" }));
}

TEST_CASE("[ColorTokens] Rename a token (REQ-3)") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	tokens->set_color("water", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 1));
	tokens->set_color("water", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(0, 1, 1));
	tokens->set_color("paper", ColorTokens::APPEARANCE_LIGHT, Color(1, 1, 1));
	SIGNAL_WATCH(tokens.ptr(), "changed");

	SUBCASE("All colors and the place in the list stay") {
		tokens->rename_token("water", "sea");
		SIGNAL_CHECK("changed", emitted(1));
		CHECK(tokens->get_token_names() == PackedStringArray({ "ink", "sea", "paper" }));
		CHECK_FALSE(tokens->has_token("water"));
		CHECK(tokens->get_color("sea", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 1));
		CHECK(tokens->get_color("sea", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == Color(0, 1, 1));
		CHECK_FALSE(tokens->has_color("sea", ColorTokens::APPEARANCE_DARK));
		CHECK(StringName(tokens->get_light().get_key_at_index(1)) == StringName("sea"));
		CHECK(tokens->get_light().is_read_only());
	}

	SUBCASE("An invalid name gives an error and changes nothing") {
		static const InvalidRename invalid_renames[] = {
			{ "sky", "sea" }, // There is no such name.
			{ "text", "sea" }, // A common name that is not in the resource.
			{ "water", "ink" }, // Exists already.
			{ "water", "2sea" },
			{ "water", "" },
		};
		for (const InvalidRename &rename : invalid_renames) {
			CAPTURE(rename.old_name);
			CAPTURE(rename.new_name);
			ErrorDetector errors;
			ERR_PRINT_OFF;
			tokens->rename_token(rename.old_name, rename.new_name);
			ERR_PRINT_ON;
			CHECK(errors.has_error);
			CHECK(tokens->get_token_names() == PackedStringArray({ "ink", "water", "paper" }));
			CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 0));
			CHECK(tokens->get_color("water", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 1));
		}
		SIGNAL_CHECK_FALSE("changed");
	}
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] Remove a token (REQ-3)") {
	Ref<ColorTokens> tokens = create_tokens();
	for (int i = 0; i < ColorTokens::APPEARANCE_MAX; i++) {
		tokens->set_color("water", ColorTokens::Appearance(i), Color(0, 0, 1));
		tokens->set_color("ink", ColorTokens::Appearance(i), Color(0, 0, 0));
	}
	SIGNAL_WATCH(tokens.ptr(), "changed");
	ErrorDetector errors;

	tokens->remove_token("water");
	SIGNAL_CHECK("changed", emitted(1));
	CHECK_FALSE(tokens->has_token("water"));
	CHECK(tokens->get_token_names() == PackedStringArray({ "ink" }));
	CHECK(tokens->get_high_contrast_dark().size() == 1);

	// An unknown name changes nothing.
	tokens->remove_token("water");
	tokens->remove_token("text");
	SIGNAL_CHECK_FALSE("changed");
	CHECK_FALSE(errors.has_error);
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] A copy has its own colors (REQ-3)") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 1));

	const Ref<ColorTokens> copy = tokens->duplicate();
	REQUIRE(copy.is_valid());
	CHECK(copy->get_token_names() == PackedStringArray({ "ink" }));
	CHECK(copy->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == Color(1, 1, 1));

	copy->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(1, 0, 0));
	copy->set_color("water", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 1));
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 0));
	CHECK_FALSE(tokens->has_token("water"));

	tokens->remove_token("ink");
	CHECK(copy->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(1, 0, 0));
}

TEST_CASE("[ColorTokens] create_default() has the 24 common names (REQ-4)") {
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	REQUIRE(tokens.is_valid());
	const PackedStringArray names = tokens->get_token_names();
	REQUIRE(names.size() == 24);
	REQUIRE(std_size(expected_tokens) == 24);
	CHECK(tokens->get_light().size() == 24);
	CHECK(tokens->get_dark().size() == 24);
	CHECK(tokens->get_high_contrast_light().is_empty());
	CHECK(tokens->get_high_contrast_dark().is_empty());

	int index = 0;
	for (const ExpectedToken &expected : expected_tokens) {
		CAPTURE(expected.name);
		CHECK(names[index++] == expected.name);
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_LIGHT) == Color::html(expected.light));
		CHECK(tokens->get_color(expected.name, ColorTokens::APPEARANCE_DARK) == Color::html(expected.dark));
	}
	// High contrast follows the scheme.
	CHECK(tokens->get_color("text", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == AccessibilityColorScheme::create_high_contrast_dark()->get_text_color());

	// Each call gives a new resource.
	tokens->set_color("text", ColorTokens::APPEARANCE_LIGHT, Color(1, 0, 0));
	CHECK(ColorTokens::create_default()->get_color("text", ColorTokens::APPEARANCE_LIGHT) == Color::html("1B1F24"));
}

TEST_CASE("[ColorTokens] The default colors are readable (REQ-4)") {
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	static const char *texts[] = { "text", "text_muted", "field_text", "ok", "caution", "problem", "info" };
	static const char *lines[] = { "border", "accent_border", "focus", "series_1", "series_2", "series_3", "series_4", "series_5", "series_6", "series_7", "series_8" };
	static const char *panels[] = { "background", "surface" };

	for (const ColorTokens::Appearance appearance : { ColorTokens::APPEARANCE_LIGHT, ColorTokens::APPEARANCE_DARK }) {
		CAPTURE(int(appearance));
		for (const char *panel : panels) {
			CAPTURE(panel);
			const Color panel_color = tokens->get_color(panel, appearance);
			for (const char *text : texts) {
				CAPTURE(text);
				CHECK(get_contrast(tokens->get_color(text, appearance), panel_color) >= 4.5f);
			}
			for (const char *line : lines) {
				CAPTURE(line);
				CHECK(get_contrast(tokens->get_color(line, appearance), panel_color) >= 3.0f);
			}
		}
		CHECK(get_contrast(tokens->get_color("accent_text", appearance), tokens->get_color("accent", appearance)) >= 4.5f);
		CHECK(get_contrast(tokens->get_color("text", appearance), tokens->get_color("surface_hover", appearance)) >= 4.5f);
		CHECK(get_contrast(tokens->get_color("text_muted", appearance), tokens->get_color("surface_hover", appearance)) >= 4.5f);
		CHECK(get_contrast(tokens->get_color("field_text", appearance), tokens->get_color("selection", appearance)) >= 4.5f);
	}
}

TEST_CASE("[ColorTokens] The colors are saved as text and come back exactly (REQ-22)") {
	const String path = TestUtils::get_temp_path("color_tokens").path_join("color_tokens.tres");
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());

	Ref<ColorTokens> tokens = ColorTokens::create_default();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color::html("3b2f20"));
	tokens->set_color("ink", ColorTokens::APPEARANCE_DARK, Color::html("d9cfb8"));
	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT, Color(1.0f / 3.0f, 0.1f, 0.7f, 0.123456f));
	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 1));
	REQUIRE(ResourceSaver::save(tokens, path) == OK);

	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("type=\"ColorTokens\""));
	CHECK(text.contains("light = Dictionary[StringName, Color]({"));
	CHECK(text.contains("&\"ink\": Color("));

	const Ref<ColorTokens> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	PackedStringArray sorted_names = tokens->get_token_names();
	sorted_names.sort();
	CHECK(loaded->get_token_names() == sorted_names); // Godot sorts the names when it saves a .tres file.
	CHECK(loaded->get_light() == tokens->get_light());
	CHECK(loaded->get_dark() == tokens->get_dark());
	CHECK(loaded->get_high_contrast_light() == tokens->get_high_contrast_light());
	CHECK(loaded->get_high_contrast_dark() == tokens->get_high_contrast_dark());
	CHECK(loaded->get_light().is_read_only());
	CHECK(loaded->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT) == Color(1.0f / 3.0f, 0.1f, 0.7f, 0.123456f));

	DirAccess::remove_absolute(path);
}

TEST_CASE("[ColorTokens] After loading, names without a color for light are in the alphabetical order too (REQ-22)") {
	const String path = TestUtils::get_temp_path("color_tokens").path_join("color_token_names.tres");
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());

	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("water", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 1));
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	tokens->set_color("moss", ColorTokens::APPEARANCE_DARK, Color(0, 1, 0));
	tokens->set_color("edge", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT, Color(1, 1, 1));
	tokens->set_color("sand", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 0));
	CHECK(tokens->get_token_names() == PackedStringArray({ "water", "ink", "moss", "edge", "sand" }));
	REQUIRE(ResourceSaver::save(tokens, path) == OK);

	const Ref<ColorTokens> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	const PackedStringArray sorted_names = { "edge", "ink", "moss", "sand", "water" };
	CHECK(loaded->get_token_names() == sorted_names);
	CHECK_FALSE(loaded->has_color("moss", ColorTokens::APPEARANCE_LIGHT));

	// The editor works on a copy.
	const Ref<ColorTokens> copy = loaded->duplicate();
	CHECK(copy->get_token_names() == sorted_names);

	// A name that is added later still comes at the end.
	loaded->set_color("blue", ColorTokens::APPEARANCE_DARK, Color(0, 0, 1));
	CHECK(loaded->get_token_names() == PackedStringArray({ "edge", "ink", "moss", "sand", "water", "blue" }));

	DirAccess::remove_absolute(path);
}

TEST_CASE("[ColorTokens] Assign a whole dictionary (REQ-22)") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("old", ColorTokens::APPEARANCE_LIGHT, Color(0, 1, 0));
	tokens->set_color("kept", ColorTokens::APPEARANCE_DARK, Color(0, 1, 0));
	SIGNAL_WATCH(tokens.ptr(), "changed");

	TypedDictionary<StringName, Color> colors;
	colors.set(StringName("ink"), Color(0, 0, 0));

	SUBCASE("It replaces the colors of the look") {
		ErrorDetector errors;
		tokens->set_light(colors);
		CHECK_FALSE(errors.has_error);
		SIGNAL_CHECK("changed", emitted(1));
		CHECK(tokens->get_token_names() == PackedStringArray({ "kept", "ink" }));

		// The dictionary of the caller stays his own.
		CHECK_FALSE(colors.is_read_only());
		colors.set(StringName("ink"), Color(1, 0, 0));
		CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 0));
	}

	SUBCASE("A name that is not allowed is left out with an error") {
		colors.set(StringName("2ink"), Color(1, 0, 0));
		colors.set(StringName("my ink"), Color(1, 0, 0));
		colors.set(StringName("paper"), Color(1, 1, 1));
		for (int i = 0; i < ColorTokens::APPEARANCE_MAX; i++) {
			CAPTURE(i);
			ErrorDetector errors;
			ERR_PRINT_OFF;
			switch (i) {
				case ColorTokens::APPEARANCE_LIGHT:
					tokens->set_light(colors);
					break;
				case ColorTokens::APPEARANCE_DARK:
					tokens->set_dark(colors);
					break;
				case ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT:
					tokens->set_high_contrast_light(colors);
					break;
				default:
					tokens->set_high_contrast_dark(colors);
					break;
			}
			ERR_PRINT_ON;
			CHECK(errors.has_error);
			SIGNAL_CHECK("changed", emitted(1));
			CHECK(tokens->has_color("ink", ColorTokens::Appearance(i)));
			CHECK(tokens->has_color("paper", ColorTokens::Appearance(i)));
			CHECK_FALSE(tokens->has_color("2ink", ColorTokens::Appearance(i)));
			CHECK_FALSE(tokens->has_color("my ink", ColorTokens::Appearance(i)));
		}
		CHECK(tokens->get_token_names() == PackedStringArray({ "ink", "paper" }));
	}
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] set_color() refuses a name that is not allowed") {
	Ref<ColorTokens> tokens = create_tokens();
	SIGNAL_WATCH(tokens.ptr(), "changed");
	static const char *invalid_names[] = { "", "1ink", "my ink", "my-ink", "ink!", "a/b" };
	for (const char *invalid_name : invalid_names) {
		CAPTURE(invalid_name);
		ErrorDetector errors;
		ERR_PRINT_OFF;
		tokens->set_color(invalid_name, ColorTokens::APPEARANCE_LIGHT, Color(1, 0, 0));
		ERR_PRINT_ON;
		CHECK(errors.has_error);
	}
	CHECK(tokens->get_token_names().is_empty());
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

TEST_CASE("[ColorTokens] An unknown name gives an error and magenta") {
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	for (int i = 0; i < ColorTokens::APPEARANCE_MAX; i++) {
		ErrorDetector errors;
		ERR_PRINT_OFF;
		CHECK(tokens->get_color("inc", ColorTokens::Appearance(i)) == unknown_color);
		ERR_PRINT_ON;
		CHECK(errors.has_error);
	}

	ErrorDetector errors;
	CHECK_FALSE(tokens->has_color("inc", ColorTokens::APPEARANCE_LIGHT));
	CHECK_FALSE(tokens->has_token("inc"));
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[ColorTokens] An appearance outside of the enum gives an error") {
	Ref<ColorTokens> tokens = create_tokens();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(0, 0, 0));
	SIGNAL_WATCH(tokens.ptr(), "changed");
	for (const int value : { -1, int(ColorTokens::APPEARANCE_MAX) }) {
		CAPTURE(value);
		const ColorTokens::Appearance appearance = ColorTokens::Appearance(value);
		ErrorDetector errors;
		ERR_PRINT_OFF;
		tokens->set_color("ink", appearance, Color(1, 0, 0));
		CHECK(errors.has_error);
		errors.clear();
		tokens->clear_color("ink", appearance);
		CHECK(errors.has_error);
		errors.clear();
		CHECK_FALSE(tokens->has_color("ink", appearance));
		CHECK(errors.has_error);
		errors.clear();
		CHECK(tokens->get_color("ink", appearance) == unknown_color);
		CHECK(errors.has_error);
		ERR_PRINT_ON;
	}
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_LIGHT) == Color(0, 0, 0));
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(tokens.ptr(), "changed");
}

} // namespace TestColorTokens
