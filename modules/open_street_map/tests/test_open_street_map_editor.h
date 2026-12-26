/**************************************************************************/
/*  test_open_street_map_editor.h                                         */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "../editor/open_street_map_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/color_picker.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace TestOpenStreetMapEditor {

class TestColorRow : public EditorPropertyOpenStreetMapColor {
public:
	void click(const Vector2 &p_position) {
		Ref<InputEventMouseButton> click;
		click.instantiate();
		click->set_button_index(MouseButton::LEFT);
		click->set_pressed(true);
		click->set_position(p_position);
		gui_input(click);
	}
	TestColorRow() :
			EditorPropertyOpenStreetMapColor(OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS) {}
};

// What the inspector does with a changed property, without undo.
static void _set_property(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing, Object *p_object) {
	p_object->set(p_property, p_value);
}

// The row "Buildings" of a node.
struct ColorRow {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	TestColorRow *row = memnew(TestColorRow);

	Color get_shown_color() const { return row->get_color_button()->get_pick_color(); }
	bool is_dimmed() const { return row->get_self_modulate().a < 1.0f && row->get_color_button()->get_modulate().a < 1.0f; }

	ColorRow() {
		row->set_label("Buildings");
		// A row that can be changed asks EditorNode for the open scenes, and the unit tests have no EditorNode.
		row->set_read_only(true);
		row->set_object_and_property(node, "color_overrides/buildings");
		row->set_read_only(false);
		row->set_checkable(true);
		row->connect("property_changed", callable_mp_static(&_set_property).bind(node));
		SceneTree::get_singleton()->get_root()->add_child(row);
		row->set_size(Size2(300, 30));
		row->update_property();
		MessageQueue::get_singleton()->flush();
	}
	~ColorRow() {
		memdelete(row);
		memdelete(node);
	}
};

static Ref<OpenStreetMapStyle> _make_style(const Color &p_buildings) {
	const Ref<OpenStreetMapStyle> style = OpenStreetMapStyle::create_default();
	const Ref<OpenStreetMapStyleRule> buildings = style->get_rules().back();
	buildings->set_color(p_buildings);
	return style;
}

TEST_CASE("[Editor][OpenStreetMap] REQ-7: the button below the style sets a new style with all rules") {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	Ref<EditorInspectorPluginOpenStreetMap> plugin;
	plugin.instantiate();
	REQUIRE(plugin->can_handle(node));
	CHECK_FALSE(plugin->parse_property(node, Variant::OBJECT, "style", PROPERTY_HINT_RESOURCE_TYPE, "OpenStreetMapStyle", PROPERTY_USAGE_DEFAULT));
	REQUIRE(plugin->added_editors.size() == 1);
	CHECK(plugin->added_editors.front()->get().add_to_end);
	Button *button = Object::cast_to<Button>(plugin->added_editors.front()->get().property_editor);
	REQUIRE(button);
	CHECK(button->get_text() == "Create Style");

	button->emit_signal(SceneStringName(pressed));
	REQUIRE(node->get_style().is_valid());
	CHECK(node->get_style()->get_rules().size() == OpenStreetMapStyle::create_default()->get_rules().size());
	memdelete(button);
	memdelete(node);
}

TEST_CASE("[Editor][OpenStreetMap] REQ-28: the tick of a row sets and clears the color of its category") {
	ColorRow color_row;
	const Vector2 tick = color_row.row->get_tick_rect().get_center();
	REQUIRE(color_row.row->get_tick_rect().has_area());

	color_row.row->click(tick);
	CHECK(color_row.node->has_color_override(OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS));
	CHECK(color_row.row->is_checked());
	CHECK_FALSE(color_row.is_dimmed());

	color_row.row->click(tick);
	CHECK_FALSE(color_row.node->has_color_override(OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS));
	CHECK_FALSE(color_row.row->is_checked());

	color_row.row->set_read_only(true);
	color_row.row->click(tick);
	CHECK_FALSE(color_row.node->has_color_override(OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS));
}

TEST_CASE("[Editor][OpenStreetMap] REQ-31: a row that is off shows the color of the style, dimmed, and the tick starts with it") {
	ColorRow color_row;
	CHECK(color_row.is_dimmed());
	CHECK(color_row.get_shown_color() == color_row.node->get_category_color(OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS));

	// Another style: the inspector asks the row whether it is still right.
	const Ref<OpenStreetMapStyle> style = _make_style(Color(1, 0, 0));
	color_row.node->set_style(style);
	CHECK_FALSE(color_row.row->is_cache_valid());
	color_row.row->update_property();
	CHECK(color_row.row->is_cache_valid());
	CHECK(color_row.get_shown_color() == Color(1, 0, 0));

	// The same style with another color.
	const Ref<OpenStreetMapStyleRule> buildings = style->get_rules().back();
	buildings->set_color(Color(0, 1, 0));
	CHECK(color_row.get_shown_color() == Color(0, 1, 0));

	color_row.row->click(color_row.row->get_tick_rect().get_center());
	CHECK(color_row.node->get("color_overrides/buildings") == Variant(Color(0, 1, 0)));
}

TEST_CASE("[Editor][OpenStreetMap] REQ-7: the row of a rule shows its key and values") {
	Ref<OpenStreetMapStyleRule> rule;
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule).is_empty());
	rule.instantiate();
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule).is_empty());
	rule->set_tag_key("building");
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule) == "building");
	rule->set_tag_key("highway");
	rule->set_tag_values({ "primary" });
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule) == "highway: primary");
	rule->set_tag_values({ "footway", "path", "steps" });
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule) == "highway: footway, path, steps");
	rule->set_tag_values({ "motorway", "trunk", "primary", "secondary" });
	CHECK(EditorPropertyOpenStreetMapRule::get_rule_text(rule) == "highway: motorway, trunk, primary, ...");
}

} // namespace TestOpenStreetMapEditor

#endif // TOOLS_ENABLED
