/**************************************************************************/
/*  test_open_street_map_2d.h                                             */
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

#include "../open_street_map_2d.h"

#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

namespace TestOpenStreetMap2D {

// Two crossing streets of 4 km, a footpath beside the center and a house.
static OpenStreetMapData _make_town() {
	OpenStreetMapData data;
	data.bounds = Rect2(-2000, -2000, 4000, 4000);
	const struct {
		OpenStreetMap::FeatureType type;
		const char *key;
		const char *value;
		PackedVector2Array points;
	} features[] = {
		{ OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { Vector2(-2000, 10), Vector2(2000, 10) } },
		{ OpenStreetMap::FEATURE_TYPE_LINE, "highway", "primary", { Vector2(10, -2000), Vector2(10, 2000) } },
		{ OpenStreetMap::FEATURE_TYPE_LINE, "highway", "footway", { Vector2(30, 30), Vector2(90, 30) } },
		{ OpenStreetMap::FEATURE_TYPE_AREA, "building", "yes", { Vector2(40, 40), Vector2(60, 40), Vector2(60, 60), Vector2(40, 60) } },
	};
	for (const auto &source : features) {
		OpenStreetMapFeature feature;
		feature.type = source.type;
		feature.first_ring = data.rings.size();
		feature.ring_count = 1;
		feature.first_tag = data.tags.size();
		feature.tag_count = 1;
		OpenStreetMapRing ring;
		ring.first_point = data.points.size();
		ring.point_count = source.points.size();
		data.rings.push_back(ring);
		for (const Vector2 &point : source.points) {
			data.points.push_back(point);
		}
		int32_t places[2];
		for (int i = 0; i < 2; i++) {
			const String text = i == 0 ? source.key : source.value;
			places[i] = data.strings.find(text);
			if (places[i] < 0) {
				places[i] = data.strings.size();
				data.strings.push_back(text);
			}
		}
		OpenStreetMapTag tag;
		tag.key = places[0];
		tag.value = places[1];
		data.tags.push_back(tag);
		data.features.push_back(feature);
	}
	return data;
}

static Ref<OpenStreetMap> _make_map() {
	Ref<OpenStreetMap> map;
	map.instantiate();
	OpenStreetMapData data = _make_town();
	map->fill(data, "The town office");
	return map;
}

static Ref<OpenStreetMapStyleRule> _make_street(const PackedStringArray &p_values, float p_width) {
	Ref<OpenStreetMapStyleRule> rule;
	rule.instantiate();
	rule->set_tag_key("highway");
	rule->set_tag_values(p_values);
	rule->set_width(p_width);
	return rule;
}

// The node in a viewport of 400 x 400 pixels. Its center is in the upper left corner.
struct Screen {
	SubViewport *viewport = memnew(SubViewport);
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);

	void show() {
		for (int i = 0; i < 500; i++) {
			node->update_view();
		}
	}
	const OpenStreetMapColorRun *find_run(int p_rule) const {
		const OpenStreetMapSquare *square = node->get_squares().getptr(Vector2i(0, 0));
		if (square) {
			for (const OpenStreetMapColorRun &run : square->color_runs) {
				if (run.rule == p_rule && !run.outline) {
					return &run;
				}
			}
		}
		return nullptr;
	}
	Color get_color(int p_rule) const {
		const OpenStreetMapColorRun *run = find_run(p_rule);
		return run ? node->get_run_color(*run) : Color(-1, -1, -1, -1);
	}

	Screen() {
		viewport->set_size(Vector2i(400, 400));
		SceneTree::get_singleton()->get_root()->add_child(viewport);
		viewport->add_child(node);
	}
	~Screen() { memdelete(viewport); }
};

TEST_CASE("[SceneTree][OpenStreetMap] A new OpenStreetMap2D has the documented values, a wrong number changes nothing") {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	CHECK(node->get_map().is_null());
	CHECK(node->get_style().is_null());
	CHECK(node->get_pixels_per_meter() == 1.0f);

	node->set_pixels_per_meter(8);
	for (float wrong : { 0.0f, -1.0f, float(Math::INF), float(Math::NaN) }) {
		ErrorDetector detector;
		ERR_PRINT_OFF;
		node->set_pixels_per_meter(wrong);
		ERR_PRINT_ON;
		CHECK_MESSAGE(detector.has_error, vformat("No error for %f.", wrong));
		CHECK(node->get_pixels_per_meter() == 8.0f);
	}
	memdelete(node);
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-12: positions follow the pixels per meter and the transform of the node") {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	node->set_pixels_per_meter(8);
	node->set_position(Vector2(100, 50));
	CHECK(node->map_to_global(Vector2(10, -2)).is_equal_approx(Vector2(180, 34)));
	CHECK(node->global_to_map(Vector2(180, 34)).is_equal_approx(Vector2(10, -2)));

	node->set_rotation(Math::PI / 2);
	node->set_scale(Vector2(2, 2));
	CHECK(node->map_to_global(Vector2(10, 0)).is_equal_approx(Vector2(100, 210)));
	CHECK(node->global_to_map(Vector2(100, 210)).is_equal_approx(Vector2(10, 0)));

	ERR_PRINT_OFF;
	{
		ErrorDetector detector;
		CHECK(node->map_to_global(Vector2(Math::NaN, 0)) == Vector2());
		CHECK(detector.has_error);
	}
	{
		ErrorDetector detector;
		CHECK(node->global_to_map(Vector2(0, Math::INF)) == Vector2());
		CHECK(detector.has_error);
	}
	{
		node->set_scale(Vector2(0, 0));
		ErrorDetector detector;
		CHECK(node->global_to_map(Vector2(1, 1)) == Vector2());
		CHECK(detector.has_error);
	}
	ERR_PRINT_ON;
	memdelete(node);
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-25: a node without a map or with an empty one has a warning") {
	OpenStreetMap2D *node = memnew(OpenStreetMap2D);
	REQUIRE(node->get_configuration_warnings().size() == 1);
	CHECK(node->get_configuration_warnings()[0].contains("no map"));

	Ref<OpenStreetMap> empty;
	empty.instantiate();
	node->set_map(empty);
	REQUIRE(node->get_configuration_warnings().size() == 1);
	CHECK(node->get_configuration_warnings()[0].contains("empty"));

	node->set_map(_make_map());
	CHECK(node->get_configuration_warnings().is_empty());
	memdelete(node);
}

TEST_CASE("[SceneTree][OpenStreetMap] Only the squares in view and next to it are prepared") {
	Screen screen;
	screen.show();
	CHECK(screen.node->get_squares().is_empty());

	screen.node->set_map(_make_map());
	screen.show();
	// 400 pixels are 400 m, and 128 m more on each side: from -128 to 528.
	CHECK(screen.node->get_squares().size() == 16);
	CHECK(screen.node->get_squares().has(Vector2i(-1, -1)));
	CHECK(screen.node->get_squares().has(Vector2i(2, 2)));
	CHECK_FALSE(screen.node->get_squares().has(Vector2i(3, 0)));

	SUBCASE("The camera moves") {
		screen.viewport->set_canvas_transform(Transform2D(0, Vector2(-1000, 0)));
		screen.show();
		CHECK(screen.node->get_squares().has(Vector2i(5, 0)));
		CHECK(screen.node->get_squares().has(Vector2i(-1, -1)));
	}
	SUBCASE("More pixels per meter show less of the map") {
		screen.node->set_map(nullptr);
		screen.show();
		CHECK(screen.node->get_squares().is_empty());
		screen.node->set_pixels_per_meter(10);
		screen.node->set_map(_make_map());
		screen.show();
		CHECK(screen.node->get_squares().size() == 4);
	}
	SUBCASE("A parent clips its contents") {
		Control *panel = memnew(Control);
		panel->set_size(Vector2(40, 40));
		panel->set_clip_contents(true);
		screen.viewport->add_child(panel);
		OpenStreetMap2D *minimap = memnew(OpenStreetMap2D);
		minimap->set_map(_make_map());
		panel->add_child(minimap);
		for (int i = 0; i < 100; i++) {
			minimap->update_view();
		}
		CHECK(minimap->get_squares().size() == 4);
	}
	SUBCASE("A hidden node prepares nothing") {
		screen.node->hide();
		screen.node->set_map(_make_map());
		screen.show();
		CHECK(screen.node->get_squares().is_empty());
	}
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-5: a node without a style uses the built-in look") {
	Screen screen;
	screen.node->set_map(_make_map());
	screen.show();
	CHECK(screen.get_color(16).is_equal_approx(Color::html("fad473"))); // Main roads.
	CHECK(screen.get_color(17).is_equal_approx(Color::html("c9b7a6"))); // Buildings.
	CHECK(screen.node->get_style().is_null());
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-8: a change of the style, a rule or the map is seen") {
	Screen screen;
	const Ref<OpenStreetMapStyleRule> street = _make_street({ "primary" }, 8);
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules({ street });
	const Ref<OpenStreetMap> map = _make_map();
	screen.node->set_map(map);
	screen.node->set_style(style);
	screen.show();
	const Ref<ArrayMesh> before = screen.node->get_squares()[Vector2i(0, 0)].mesh;
	REQUIRE(before.is_valid());

	SUBCASE("A color: the triangles stay") {
		street->set_color(Color(0, 0, 1));
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == before);
		CHECK(screen.get_color(0) == Color(0, 0, 1));
	}
	SUBCASE("A width") {
		street->set_width(20);
		REQUIRE(screen.node->get_squares().has(Vector2i(0, 0)));
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == before); // The old one until the new one is ready.
		screen.show();
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh != before);
	}
	SUBCASE("The rules") {
		style->set_rules({ _make_street({ "footway" }, 2), street });
		screen.show();
		CHECK(screen.find_run(0) != nullptr);
		CHECK(screen.find_run(1) != nullptr);
	}
	SUBCASE("The map is loaded again") {
		OpenStreetMapData data = _make_town();
		data.features.resize(1);
		map->fill(data, String());
		CHECK(screen.node->get_squares().size() == 16); // The old ones until the new ones are ready.
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == before);
		screen.show();
		CHECK(screen.node->get_squares().size() == 4); // Only the street from west to east, in one row.
	}
	SUBCASE("Another style with the same widths: only the colors change") {
		const Ref<OpenStreetMapStyleRule> night_street = _make_street({ "primary" }, 8);
		night_street->set_color(Color(0, 0, 1));
		Ref<OpenStreetMapStyle> night;
		night.instantiate();
		night->set_rules({ night_street });
		screen.node->set_style(night);
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == before);
		CHECK(screen.get_color(0) == Color(0, 0, 1));
		street->set_width(30); // The style of before says nothing any more.
		screen.show();
		CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == before);
	}
	SUBCASE("Another style") {
		screen.node->set_style(nullptr);
		screen.show();
		CHECK(screen.find_run(16) != nullptr);
		street->set_width(30);
		CHECK_FALSE(screen.node->get_squares().is_empty());
	}
}

TEST_CASE("[SceneTree][OpenStreetMap] REQ-9: a rule disappears when a meter is too small on the screen") {
	Screen screen;
	const Ref<OpenStreetMapStyleRule> street = _make_street({ "primary" }, 8);
	const Ref<OpenStreetMapStyleRule> footway = _make_street({ "footway" }, 2);
	footway->set_min_pixels_per_meter(2);
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules({ street, footway });
	screen.node->set_style(style);
	screen.node->set_map(_make_map());
	screen.node->set_pixels_per_meter(2);
	screen.show();
	CHECK(screen.get_color(0).a == 1.0f);
	CHECK(screen.get_color(1).a == 1.0f);
	const Ref<ArrayMesh> mesh = screen.node->get_squares()[Vector2i(0, 0)].mesh;

	SUBCASE("The zoom of the camera") {
		screen.viewport->set_canvas_transform(Transform2D().scaled(Vector2(0.9, 0.9)));
	}
	SUBCASE("The scale of the node") {
		screen.node->set_scale(Vector2(0.9, 0.9));
	}
	SUBCASE("The pixels per meter") {
		screen.node->set_pixels_per_meter(1.8);
	}
	SUBCASE("The rule") {
		footway->set_min_pixels_per_meter(2.1);
	}
	screen.show();
	CHECK(screen.get_color(0).a == 1.0f);
	CHECK(screen.get_color(1).a == 0.0f);
	CHECK(screen.node->get_squares()[Vector2i(0, 0)].mesh == mesh);

	screen.viewport->set_canvas_transform(Transform2D().scaled(Vector2(4, 4)));
	screen.show();
	CHECK(screen.get_color(1).a == 1.0f);
}

} // namespace TestOpenStreetMap2D
