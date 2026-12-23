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

#include "editor/inspector/editor_properties.h"
#include "scene/gui/date_time_picker_button.h"
#include "scene/gui/label.h"
#include "scene/resources/style_box.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"

namespace TestEditorPropertyDateTime {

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

} // namespace TestEditorPropertyDateTime

#endif // TOOLS_ENABLED
