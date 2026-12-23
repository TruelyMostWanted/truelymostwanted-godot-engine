/**************************************************************************/
/*  test_editor_property_date_time.cpp                                    */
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

TEST_FORCE_LINK(test_editor_property_date_time)

#ifdef TOOLS_ENABLED

#include "core/object/message_queue.h"
#include "editor/inspector/editor_properties.h"
#include "scene/gui/date_time_picker_button.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "tests/editor/inspector/editor_row_theme.h"

namespace TestEditorPropertyDateTime {

class TestRow : public EditorPropertyDateTime {
public:
	Ref<StyleBoxFlat> get_field() const { return theme_cache.child_background; }
};

TEST_CASE("[SceneTree][EditorPropertyDateTime] The row shows the longest date that fits") {
	const Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	REQUIRE(font.is_valid());
	const auto get_width = [&font](const String &p_text) {
		return font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).width;
	};
	const auto get_text = [&font](const DateTime &p_date, float p_width) {
		return p_date.format(EditorPropertyDateTime::get_fitting_format(p_date, font, 14, p_width, DateTime::UTC), DateTime::UTC);
	};

	const DateTime date = DateTime::from_parts(2026, 12, 24, 18, 30, 15, DateTime::UTC);
	const float long_width = get_width("24 December 2026, 18:30");
	const float short_width = get_width("2026-12-24 18:30");
	REQUIRE(short_width < long_width);
	CHECK(get_text(date, long_width + 100) == "24 December 2026, 18:30");
	CHECK(get_text(date, long_width) == "24 December 2026, 18:30");
	CHECK(get_text(date, long_width - 1) == "2026-12-24 18:30");
	CHECK(get_text(date, short_width) == "2026-12-24 18:30");
	CHECK(get_text(date, short_width - 1) == "2026-12-24");
	CHECK(get_text(date, 0) == "2026-12-24");

	// A shorter month needs less room.
	const DateTime may = DateTime::from_parts(2026, 5, 24, 18, 30, 15, DateTime::UTC);
	CHECK(get_text(may, long_width - 1) == "24 May 2026, 18:30");
}

TEST_CASE("[Editor][SceneTree][EditorPropertyDateTime] The tooltip has no gap between the name and the colon") {
	Ref<StyleBoxEmpty> label_style; // As in the theme of the editor.
	label_style.instantiate();
	label_style->set_content_margin_individual(8, 4, 8, 4);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylebox("normal", "Label", label_style);
	EditorPropertyDateTime *property = memnew(EditorPropertyDateTime);
	property->set_theme(theme);

	const DateTimePickerButton *button = Object::cast_to<DateTimePickerButton>(property->get_child(2)); // Behind the two boxes of every row.
	REQUIRE(button != nullptr);
	Control *tooltip = button->make_custom_tooltip("opens_at: DateTime\nSaved as: 2026-12-24T17:30:00Z");
	REQUIRE(tooltip != nullptr);
	const Node *first_line = tooltip->get_child(0)->get_child(0);
	const Label *name = Object::cast_to<Label>(first_line->get_child(0));
	const Label *type = Object::cast_to<Label>(first_line->get_child(1));
	CHECK(name->get_text() == "opens_at");
	CHECK(type->get_text() == ": DateTime");
	CHECK(name->get_theme_stylebox("normal")->get_margin(SIDE_LEFT) == 8); // In line with the other texts.
	CHECK(name->get_theme_stylebox("normal")->get_margin(SIDE_RIGHT) == 0);
	CHECK(type->get_theme_stylebox("normal")->get_margin(SIDE_LEFT) == 0);
	CHECK(label_style->get_margin(SIDE_RIGHT) == 8); // The theme stays as it is.
	memdelete(tooltip);
	memdelete(property);
}

TEST_CASE("[Editor][SceneTree][EditorPropertyDateTime] The row has the colors of the editor theme (#2717)") {
	const struct {
		const char *style;
		Color base_color;
		bool dark;
	} themes[] = {
		{ "Modern", Color(0.161, 0.161, 0.161), true },
		{ "Modern", Color(0.03, 0.21, 0.26), true },
		{ "Truely", Color(0.161, 0.161, 0.161), true },
		{ "Modern", Color(0.9, 0.9, 0.9), false }, // After the dark ones, so nothing of them may stay.
	};
	const char *states[] = { "focus", "pressed", "hover_pressed" };

	TestRow *row = memnew(TestRow);
	SceneTree::get_singleton()->get_root()->add_child(row);
	const DateTimePickerButton *button = Object::cast_to<DateTimePickerButton>(row->get_child(2)); // Behind the two boxes of every row.
	REQUIRE(button != nullptr);
	for (const auto &data : themes) {
		CAPTURE(data.style);
		CAPTURE(data.base_color.to_html());
		const EditorRowTheme row_theme(data.style, data.base_color, data.dark);
		row->set_theme(row_theme.theme);
		MessageQueue::get_singleton()->flush();

		REQUIRE(row->get_field().is_valid());
		const Color field_color = row->get_field()->get_bg_color();
		CHECK(field_color == row_theme.config.surface_lower_color);
		if (String(data.style) == "Truely") {
			CHECK(field_color.to_html(false) == "21262e"); // As Label, Position and Script.
		}
		CHECK(button->get_theme_color("font_color") == row_theme.config.font_color);
		CHECK(button->get_theme_color("font_disabled_color") == row_theme.config.font_disabled_color);
		CHECK(button->get_theme_color("icon_disabled_color") == row_theme.config.icon_disabled_color);
		for (const char *state : states) {
			CAPTURE(state);
			const String text_color = vformat("font_%s_color", state);
			const String icon_color = vformat("icon_%s_color", state);
			CHECK(button->has_theme_color_override(text_color) == data.dark);
			CHECK(button->has_theme_color_override(icon_color) == data.dark);
			if (data.dark) {
				// Focus and popup change neither the text nor the icon.
				CHECK(button->get_theme_color(text_color) == row_theme.config.font_color);
				CHECK(button->get_theme_color(icon_color) == Color(1, 1, 1));
			}
		}
	}
	memdelete(row);
}

TEST_CASE("[Editor][SceneTree][EditorPropertyDateTime] In the default dark theme, the row looks like the mockup (#2717)") {
	const EditorRowTheme row_theme("Modern", Color(0.161, 0.161, 0.161));
	TestRow *row = memnew(TestRow);
	row->set_theme(row_theme.theme);
	SceneTree::get_singleton()->get_root()->add_child(row);
	MessageQueue::get_singleton()->flush();
	const DateTimePickerButton *button = Object::cast_to<DateTimePickerButton>(row->get_child(2));
	REQUIRE(button != nullptr);

	REQUIRE(row->get_field().is_valid());
	const Color field_color = row->get_field()->get_bg_color();
	CHECK(EditorRowTheme::looks_like(field_color, Color(0, 0, 0, 0), "1d1d1d"));
	CHECK(EditorRowTheme::looks_like(field_color, button->get_theme_color("font_color"), "c9c9c9"));
	CHECK(EditorRowTheme::looks_like(field_color, button->get_theme_color("font_disabled_color"), "6a6a6a"));
	// The icon is #e0e0e0.
	CHECK(EditorRowTheme::looks_like(field_color, Color::html("e0e0e0") * button->get_theme_color("icon_normal_color"), "e0e0e0"));
	CHECK(EditorRowTheme::looks_like(field_color, Color::html("e0e0e0") * button->get_theme_color("icon_disabled_color"), "616161"));

	Control *tooltip = button->make_custom_tooltip("opens_at: DateTime");
	REQUIRE(tooltip != nullptr);
	const Label *name = Object::cast_to<Label>(tooltip->get_child(0)->get_child(0)->get_child(0));
	REQUIRE(name != nullptr);
	CHECK(name->get_theme_color("font_color") == row_theme.config.font_color);
	memdelete(tooltip);
	memdelete(row);
}

} // namespace TestEditorPropertyDateTime

#endif // TOOLS_ENABLED
