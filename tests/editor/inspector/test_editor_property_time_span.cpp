/**************************************************************************/
/*  test_editor_property_time_span.cpp                                    */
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

TEST_FORCE_LINK(test_editor_property_time_span)

#ifdef TOOLS_ENABLED

#include "core/object/message_queue.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/inspector/editor_properties.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"
#include "tests/editor/inspector/editor_row_theme.h"

namespace TestEditorPropertyTimeSpan {

class TestRow : public EditorPropertyTimeSpan {
public:
	Ref<StyleBoxFlat> get_field() const { return theme_cache.child_background; }
};

// A row of the inspector for a time in the metadata of an object, with the width of the inspector.
struct TimeSpanRow {
	Ref<RefCounted> object;
	TestRow *row = nullptr;
	LocalVector<EditorSpinSlider *> fields;

	void set_time(const TimeSpan &p_time) {
		object->set_meta("time", p_time);
		row->update_property();
		MessageQueue::get_singleton()->flush();
	}

	void set_width(float p_width) {
		row->set_size(Size2(p_width, 0));
		MessageQueue::get_singleton()->flush();
	}

	bool is_below_each_other() const {
		return fields[1]->get_global_position().y > fields[0]->get_global_position().y;
	}

	// Whether the field shows its whole number beside the arrows, with the distances of EditorSpinSlider.
	static bool has_room(const EditorSpinSlider *p_field) {
		const Ref<Font> font = p_field->get_theme_font("font", "LineEdit");
		const int font_size = p_field->get_theme_font_size("font_size", "LineEdit");
		const Ref<StyleBox> box = p_field->get_theme_stylebox(p_field->is_read_only() ? "read_only" : "normal", "LineEdit");
		const float side = box->get_offset().x;
		const float label_width = font->get_string_size(p_field->get_label(), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width;
		const float label_box_width = MAX(label_width + side * 2, float(p_field->get_label_box_min_width()));
		const float number_start = label_box_width - side + p_field->get_label_box_inset() / 2 + 4 * EDSCALE + side;
		float number_end = p_field->get_size().width - (box->get_minimum_size().width - side);
		if (p_field->get_control_state() != EditorSpinSlider::CONTROL_STATE_HIDE) {
			number_end -= p_field->get_theme_icon("updown", "EditorSpinSlider")->get_width();
		}
		return font->get_string_size(p_field->get_text_value(), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width <= number_end - number_start;
	}

	bool all_have_room() const {
		for (const EditorSpinSlider *field : fields) {
			if (!has_room(field)) {
				return false;
			}
		}
		return true;
	}

	void find_fields(Node *p_node) {
		for (int i = 0; i < p_node->get_child_count(); i++) {
			EditorSpinSlider *field = Object::cast_to<EditorSpinSlider>(p_node->get_child(i));
			if (field) {
				fields.push_back(field);
			} else {
				find_fields(p_node->get_child(i));
			}
		}
	}

	TimeSpanRow(const TimeSpan &p_time, float p_width, float p_scale = 1.0) {
		EditorScale::set_scale(p_scale);
		object.instantiate();
		row = memnew(TestRow);
		row->set_label("Elapsed");
		row->set_object_and_property(object.ptr(), "metadata/time");
		find_fields(row);
		SceneTree::get_singleton()->get_root()->add_child(row);
		set_time(p_time);
		set_width(p_width);
	}

	~TimeSpanRow() {
		memdelete(row);
		EditorScale::set_scale(1.0);
	}
};

TEST_CASE("[Editor][EditorPropertyTimeSpan] Every number has enough room at the start width of the dock (#2708)") {
	const TimeSpan times[] = {
		TimeSpan(0, 0, 0, 0, 182.4),
		TimeSpan(0, 0, 0, 0, 182.423),
		TimeSpan(365, 23, 59, 59, 999.999),
		TimeSpan() - TimeSpan(365, 23, 59, 59, 999.999),
		TimeSpan(10000000, 20, 48, 40, 888.888),
	};
	for (const float scale : { 1.0f, 2.0f }) {
		TimeSpanRow time_row(TimeSpan(), 280 * scale, scale);
		REQUIRE(time_row.fields.size() == 5);
		for (const bool read_only : { false, true }) {
			time_row.row->set_read_only(read_only);
			for (const Control::LayoutDirection direction : { Control::LAYOUT_DIRECTION_LTR, Control::LAYOUT_DIRECTION_RTL }) {
				time_row.row->set_layout_direction(direction);
				for (const float width : { 280.0f, 320.0f, 360.0f, 400.0f, 460.0f, 540.0f }) {
					time_row.set_width(width * scale);
					for (const TimeSpan &time : times) {
						time_row.set_time(time);
						CAPTURE(scale);
						CAPTURE(read_only);
						CAPTURE(int(direction));
						CAPTURE(width);
						CAPTURE(time.to_text());
						for (const EditorSpinSlider *field : time_row.fields) {
							CAPTURE(field->get_label());
							CHECK(TimeSpanRow::has_room(field));
						}
					}
				}
			}
		}
	}
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] The width of the row decides, the same way in both directions (#2708)") {
	TimeSpanRow time_row(TimeSpan(0, 0, 0, 0, 182.423), 200);
	REQUIRE(time_row.fields.size() == 5);
	CHECK(time_row.is_below_each_other());

	LocalVector<bool> below;
	int switches = 0;
	for (int width = 200; width <= 1000; width += 5) {
		time_row.set_width(width);
		CAPTURE(width);
		CHECK(time_row.all_have_room());
		below.push_back(time_row.is_below_each_other());
		if (below.size() > 1 && below[below.size() - 1] != below[below.size() - 2]) {
			switches++;
		}
	}
	CHECK(switches == 1);

	// Wide enough: one row of equal fields, as before.
	CHECK_FALSE(time_row.is_below_each_other());
	for (const EditorSpinSlider *field : time_row.fields) {
		CHECK(Math::abs(field->get_size().width - time_row.fields[0]->get_size().width) <= 1);
		CHECK(field->get_global_position().y == time_row.fields[0]->get_global_position().y);
	}

	for (int i = below.size() - 1; i >= 0; i--) {
		const int width = 200 + i * 5;
		time_row.set_width(width);
		CAPTURE(width);
		CHECK(time_row.all_have_room());
		CHECK(time_row.is_below_each_other() == below[i]);
	}
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] A running time does not switch the arrangement (#2708)") {
	TimeSpanRow time_row(TimeSpan(), 200);
	REQUIRE(time_row.fields.size() == 5);
	for (int width = 200; width <= 1000; width += 5) {
		time_row.set_width(width);
		CAPTURE(width);
		time_row.set_time(TimeSpan());
		const bool below = time_row.is_below_each_other();
		time_row.set_time(TimeSpan(0, 0, 0, 1, 111.111));
		CHECK(time_row.is_below_each_other() == below);
		time_row.set_time(TimeSpan(0, 20, 48, 40, 888.888));
		CHECK(time_row.is_below_each_other() == below);
	}
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] With horizontal editing off, a wide row stays below each other (#2708)") {
	EditorSettings::get_singleton()->set_setting("interface/inspector/horizontal_vector_types_editing", false);
	TimeSpanRow time_row(TimeSpan(0, 0, 0, 0, 182.423), 1000);
	REQUIRE(time_row.fields.size() == 5);
	CHECK(time_row.is_below_each_other());
	CHECK(time_row.all_have_room());
	time_row.set_width(280);
	CHECK(time_row.is_below_each_other());
	CHECK(time_row.all_have_room());
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] In a dark theme, the row has the colors of the theme (#2717)") {
	const struct {
		const char *style;
		Color base_color;
	} themes[] = {
		{ "Modern", Color(0.161, 0.161, 0.161) },
		{ "Modern", Color(0.03, 0.21, 0.26) },
		{ "Truely", Color(0.161, 0.161, 0.161) },
	};
	for (const auto &data : themes) {
		CAPTURE(data.style);
		CAPTURE(data.base_color.to_html());
		const EditorRowTheme row_theme(data.style, data.base_color);
		TimeSpanRow time_row(TimeSpan(0, 0, 25, 0, 0), 1000);
		REQUIRE(time_row.fields.size() == 5);
		time_row.row->set_theme(row_theme.theme);
		MessageQueue::get_singleton()->flush();

		REQUIRE(time_row.row->get_field().is_valid());
		const Color field_color = time_row.row->get_field()->get_bg_color();
		CHECK(field_color == row_theme.config.surface_lower_color);
		if (String(data.style) == "Truely") {
			CHECK(field_color.to_html(false) == "21262e"); // As Label, Position and Script.
		}
		for (const EditorSpinSlider *field : time_row.fields) {
			const Ref<StyleBoxFlat> label_box = field->get_theme_stylebox("label_bg");
			REQUIRE(label_box.is_valid());
			CHECK(label_box->get_bg_color().is_equal_approx(field_color.darkened(0.2)));
			// Without an override, the number has the color of LineEdit, as in all other rows.
			CHECK_FALSE(field->has_theme_color_override("font_color"));
			// The same hue as the texts of the theme.
			CHECK(Color(field->get_theme_color("label_color"), 1).is_equal_approx(Color(row_theme.config.font_color, 1)));
			CHECK(Color(field->get_theme_color("read_only_label_color"), 1).is_equal_approx(Color(row_theme.config.font_readonly_color, 1)));
			CHECK(Color(field->get_theme_color("font_uneditable_color"), 1).is_equal_approx(Color(row_theme.config.font_readonly_color, 1)));
		}
	}
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] In the default dark theme, the row looks like the mockup (#2717)") {
	const EditorRowTheme row_theme("Modern", Color(0.161, 0.161, 0.161));
	TimeSpanRow time_row(TimeSpan(0, 0, 25, 0, 0), 1000);
	REQUIRE(time_row.fields.size() == 5);
	time_row.row->set_theme(row_theme.theme);
	MessageQueue::get_singleton()->flush();

	REQUIRE(time_row.row->get_field().is_valid());
	const Color field_color = time_row.row->get_field()->get_bg_color();
	CHECK(EditorRowTheme::looks_like(field_color, Color(0, 0, 0, 0), "1d1d1d"));
	const Color half(1, 1, 1, 0.5); // The spin slider draws its label with half the alpha.
	for (const EditorSpinSlider *field : time_row.fields) {
		const Ref<StyleBoxFlat> label_box = field->get_theme_stylebox("label_bg");
		REQUIRE(label_box.is_valid());
		const Color box_color = label_box->get_bg_color();
		CHECK(EditorRowTheme::looks_like(box_color, Color(0, 0, 0, 0), "161616"));
		CHECK(EditorRowTheme::looks_like(box_color, field->get_theme_color("label_color") * half, "8d8d8d"));
		CHECK(EditorRowTheme::looks_like(box_color, field->get_theme_color("read_only_label_color") * half, "575757"));
		CHECK(EditorRowTheme::looks_like(field_color, field->get_theme_color("font_color", "LineEdit"), "c9c9c9"));
		CHECK(EditorRowTheme::looks_like(field_color, field->get_theme_color("font_uneditable_color"), "5c5c5c"));
		// The arrows of read-only fields are #b3b3b3 with an alpha of 0.8.
		CHECK(EditorRowTheme::looks_like(field_color, Color::html("b3b3b3cc") * field->get_theme_color("updown_disabled_modulate"), "535353"));
	}
}

TEST_CASE("[Editor][EditorPropertyTimeSpan] In a light theme, the row has no colors of its own (#2717)") {
	const EditorRowTheme dark("Modern", Color(0.161, 0.161, 0.161));
	TimeSpanRow time_row(TimeSpan(0, 0, 25, 0, 0), 1000);
	REQUIRE(time_row.fields.size() == 5);
	time_row.row->set_theme(dark.theme);
	MessageQueue::get_singleton()->flush();
	REQUIRE(time_row.fields[0]->has_theme_color_override("label_color"));

	const EditorRowTheme light("Modern", Color(0.9, 0.9, 0.9), false);
	time_row.row->set_theme(light.theme);
	MessageQueue::get_singleton()->flush();
	REQUIRE(time_row.row->get_field().is_valid());
	CHECK(time_row.row->get_field()->get_bg_color() == light.config.surface_lower_color);
	for (const EditorSpinSlider *field : time_row.fields) {
		CHECK_FALSE(field->has_theme_stylebox_override("label_bg"));
		for (const char *color : { "label_color", "read_only_label_color", "font_color", "font_uneditable_color", "updown_disabled_modulate" }) {
			CAPTURE(color);
			CHECK_FALSE(field->has_theme_color_override(color));
		}
	}
}

} // namespace TestEditorPropertyTimeSpan

#endif // TOOLS_ENABLED
