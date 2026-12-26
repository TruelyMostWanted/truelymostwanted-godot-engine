/**************************************************************************/
/*  test_open_street_map.h                                                */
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

#include "../open_street_map.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestOpenStreetMap {

// The shop of the DATAMODEL (#1512), a street, a bus stop and a house with a courtyard in its middle.
static Dictionary _make_data() {
	Dictionary data;
	data["version"] = 1;
	data["origin"] = PackedFloat64Array({ 47.1392, 9.5215 });
	data["bounds"] = Rect2(-1000, -1000, 2000, 2000);
	data["feature_ids"] = PackedInt64Array({ 364531973, 28712183, 5000000001, 77 });
	data["feature_sources"] = PackedByteArray({ 1, 1, 0, 2 });
	data["feature_types"] = PackedByteArray({ 2, 1, 0, 2 });
	data["ring_counts"] = PackedInt32Array({ 1, 1, 1, 2 });
	data["ring_sizes"] = PackedInt32Array({ 4, 3, 1, 4, 4 });
	data["points"] = PackedVector2Array({
			Vector2(0, 0),
			Vector2(10, 0),
			Vector2(10, 20),
			Vector2(0, 20), // The shop.
			Vector2(0, 50),
			Vector2(30, 50),
			Vector2(30, 60), // The street.
			Vector2(-7, 8), // The bus stop.
			Vector2(100, 100),
			Vector2(140, 100),
			Vector2(140, 140),
			Vector2(100, 140), // The house.
			Vector2(110, 110),
			Vector2(130, 110),
			Vector2(130, 130),
			Vector2(110, 130), // Its courtyard.
	});
	data["strings"] = PackedStringArray({ "building", "yes", "name", "Coop", "highway", "residential", "bus_stop" });
	data["tag_counts"] = PackedInt32Array({ 2, 1, 1, 1 });
	data["tags"] = PackedInt32Array({ 0, 1, 2, 3, 4, 5, 4, 6, 0, 1 });
	return data;
}

static Ref<OpenStreetMap> _make_map() {
	Ref<OpenStreetMap> map;
	map.instantiate();
	map->set("_data", _make_data());
	return map;
}

static Ref<OpenStreetMap> _make_map_at(double p_latitude, double p_longitude) {
	Dictionary data = _make_data();
	data["origin"] = PackedFloat64Array({ p_latitude, p_longitude });
	Ref<OpenStreetMap> map;
	map.instantiate();
	map->set("_data", data);
	return map;
}

TEST_CASE("[OpenStreetMap] REQ-6: the courtyard is a hole of its area") {
	Ref<OpenStreetMap> map = _make_map();
	REQUIRE(map->get_feature_count() == 4);

	CHECK(map->get_feature_points(3) == PackedVector2Array({ Vector2(100, 100), Vector2(140, 100), Vector2(140, 140), Vector2(100, 140) }));
	const TypedArray<PackedVector2Array> holes = map->get_feature_holes(3);
	REQUIRE(holes.size() == 1);
	CHECK(PackedVector2Array(holes[0]) == PackedVector2Array({ Vector2(110, 110), Vector2(130, 110), Vector2(130, 130), Vector2(110, 130) }));
	CHECK(map->get_feature_holes(0).is_empty());
	CHECK(map->get_feature_holes(1).is_empty());

	// The centroid is in the courtyard. The line through it has two inside parts of 10 m.
	const Vector2 center = map->get_feature_center(3);
	CHECK(center.is_equal_approx(Vector2(105, 120)));
}

TEST_CASE("[OpenStreetMap] REQ-10: latitude and longitude come back from a position") {
	const double origins[][2] = { { 47.1392, 9.5215 }, { 0.0, 0.0 }, { -33.86, 151.2 }, { 70.0, 20.0 } };
	const Vector2 positions[] = { Vector2(0, 0), Vector2(100000, 0), Vector2(0, -100000), Vector2(-70000, 70000), Vector2(12.5, -3.25) };
	for (const auto &origin : origins) {
		Ref<OpenStreetMap> map = _make_map_at(origin[0], origin[1]);
		CHECK(map->get_latitude(Vector2()) == doctest::Approx(origin[0]).epsilon(1e-12));
		CHECK(map->get_longitude(Vector2()) == doctest::Approx(origin[1]).epsilon(1e-12));
		CHECK(map->get_position(origin[0], origin[1]).length() < 0.001);
		for (const Vector2 &position : positions) {
			const Vector2 back = map->get_position(map->get_latitude(position), map->get_longitude(position));
			CHECK_MESSAGE(back.distance_to(position) < 0.1, vformat("%s came back as %s.", position, back));
		}
	}

	// North is up, east is right.
	Ref<OpenStreetMap> map = _make_map();
	const Vector2 north_east = map->get_position(47.15, 9.53);
	CHECK(north_east.x > 0);
	CHECK(north_east.y < 0);
}

TEST_CASE("[OpenStreetMap] REQ-11: distances are less than 1 % wrong within 20 km") {
	// The true distances are geodesics on the WGS84 ellipsoid (formula of Vincenty).
	const struct {
		double origin[2];
		double place[2];
		double meters;
	} cases[] = {
		{ { 47.1392, 9.5215 }, { 47.1392, 9.7855 }, 20026.57 },
		{ { 47.1392, 9.5215 }, { 47.319, 9.5215 }, 19989.32 },
		{ { 70.0, 20.0 }, { 70.179, 20.0 }, 19969.80 },
		{ { 70.0, 20.0 }, { 69.821, 20.0 }, 19969.40 },
		{ { 70.0, 20.0 }, { 70.0, 20.52 }, 19856.94 },
		{ { 0.0, 0.0 }, { 0.18, 0.0 }, 19903.37 },
		{ { -33.86, 151.2 }, { -33.99, 151.35 }, 20007.55 },
	};
	for (const auto &test : cases) {
		Ref<OpenStreetMap> map = _make_map_at(test.origin[0], test.origin[1]);
		const double measured = map->get_position(test.place[0], test.place[1]).length();
		CHECK_MESSAGE(Math::abs(measured - test.meters) < test.meters * 0.01, vformat("Expected %f m, measured %f m.", test.meters, measured));
	}
}

TEST_CASE("[OpenStreetMap] The date line does not tear positions apart") {
	Ref<OpenStreetMap> map = _make_map_at(-17.0, 179.9);
	const Vector2 east = map->get_position(-17.0, -179.9);
	CHECK(east.x > 21000);
	CHECK(east.x < 21500);
	CHECK(map->get_longitude(east) == doctest::Approx(-179.9).epsilon(1e-6));
}

TEST_CASE("[OpenStreetMap] REQ-13: features are found by their tags, with name and shape") {
	Ref<OpenStreetMap> map = _make_map();
	CHECK(map->find_features("building") == PackedInt32Array({ 0, 3 }));
	CHECK(map->find_features("highway", "residential") == PackedInt32Array({ 1 }));
	CHECK(map->find_features("highway") == PackedInt32Array({ 1, 2 }));
	CHECK(map->find_features("Highway").is_empty());
	CHECK(map->find_features("highway", "motorway").is_empty());
	CHECK(map->find_features("yes").is_empty());

	CHECK(map->get_feature_type(0) == OpenStreetMap::FEATURE_TYPE_AREA);
	CHECK(map->get_feature_type(1) == OpenStreetMap::FEATURE_TYPE_LINE);
	CHECK(map->get_feature_type(2) == OpenStreetMap::FEATURE_TYPE_POINT);
	CHECK(map->get_feature_id(0) == "way/364531973");
	CHECK(map->get_feature_id(2) == "node/5000000001");
	CHECK(map->get_feature_id(3) == "relation/77");

	Dictionary tags = map->get_feature_tags(0);
	CHECK(tags.size() == 2);
	CHECK(tags["building"] == Variant("yes"));
	CHECK(tags["name"] == Variant("Coop"));
	tags["name"] = "changed";
	CHECK(map->get_feature_tags(0)["name"] == Variant("Coop"));

	CHECK(map->get_feature_points(1) == PackedVector2Array({ Vector2(0, 50), Vector2(30, 50), Vector2(30, 60) }));
	CHECK(map->get_feature_points(2) == PackedVector2Array({ Vector2(-7, 8) }));
	CHECK(map->get_bounds() == Rect2(-1000, -1000, 2000, 2000));

	CHECK(map->get_feature_center(0).is_equal_approx(Vector2(5, 10)));
	CHECK(map->get_feature_center(1).is_equal_approx(Vector2(20, 50))); // 20 of 40 m.
	CHECK(map->get_feature_center(2).is_equal_approx(Vector2(-7, 8)));
}

TEST_CASE("[OpenStreetMap] The center of an area is inside of it") {
	// A U that is open at the top: its centroid is between the two arms.
	Dictionary data = _make_data();
	data["feature_ids"] = PackedInt64Array({ 1 });
	data["feature_sources"] = PackedByteArray({ 1 });
	data["feature_types"] = PackedByteArray({ 2 });
	data["ring_counts"] = PackedInt32Array({ 1 });
	data["ring_sizes"] = PackedInt32Array({ 8 });
	data["points"] = PackedVector2Array({ Vector2(0, 0), Vector2(10, 0), Vector2(10, 90), Vector2(70, 90), Vector2(70, 0), Vector2(100, 0), Vector2(100, 100), Vector2(0, 100) });
	data["tag_counts"] = PackedInt32Array({ 5 });
	Ref<OpenStreetMap> map;
	map.instantiate();
	map->set("_data", data);
	REQUIRE(map->get_feature_count() == 1);
	const Vector2 center = map->get_feature_center(0);
	CHECK(center.x == doctest::Approx(85)); // The middle of the wider arm.
	CHECK(center.y > 0);
	CHECK(center.y < 90);
}

TEST_CASE("[OpenStreetMap] REQ-18: a map is saved and loaded, damaged data leaves it empty") {
	Ref<OpenStreetMap> map = _make_map();
	map->set_attribution(U"© OpenStreetMap contributors, openstreetmap.org/copyright");
	const Dictionary saved = map->get("_data");
	CHECK(saved == _make_data());

	for (const String &ending : { String("tres"), String("res") }) {
		const String path = TestUtils::get_temp_path("open_street_map." + ending);
		REQUIRE(ResourceSaver::save(map, path) == OK);
		Ref<OpenStreetMap> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_attribution() == map->get_attribution());
		CHECK(Dictionary(loaded->get("_data")) == saved);
	}

	// Each change damages one thing. Expected: one error, an empty map.
	const struct {
		const char *key;
		Variant value;
	} damages[] = {
		{ "version", 2 },
		{ "version", Variant() },
		{ "origin", PackedFloat64Array({ 47.0 }) },
		{ "origin", PackedFloat64Array({ 91.0, 0.0 }) },
		{ "bounds", 5 },
		{ "bounds", Rect2(0, 0, Math::INF, 1) },
		{ "feature_ids", PackedInt64Array({ 1 }) },
		{ "feature_types", PackedByteArray({ 2, 1, 0, 9 }) },
		{ "feature_sources", PackedByteArray({ 1, 1, 0, 3 }) },
		{ "ring_counts", PackedInt32Array({ 1, 1, 1, 1 }) },
		{ "ring_counts", PackedInt32Array({ 1, 1, 1, 2147483647 }) },
		{ "ring_sizes", PackedInt32Array({ 4, 3, 1, 4, 5 }) },
		{ "ring_sizes", PackedInt32Array({ 4, 3, 1, 4, 3 }) },
		{ "ring_sizes", PackedInt32Array({ 4, 3, 1, 9, -1 }) },
		{ "ring_sizes", PackedInt32Array({ 4, 1, 3, 4, 4 }) },
		{ "points", PackedVector2Array({ Vector2(0, 0) }) },
		{ "tag_counts", PackedInt32Array({ 2, 1, 1, 2 }) },
		{ "tag_counts", PackedInt32Array({ 2, 1, 1, 0 }) },
		{ "tags", PackedInt32Array({ 0, 1, 2, 3, 4, 5, 4, 6, 0, 7 }) },
		{ "tags", PackedInt32Array({ 0, 1, 2 }) },
		{ "strings", Variant() },
	};
	for (const auto &damage : damages) {
		Dictionary data = _make_data();
		data[damage.key] = damage.value;
		Ref<OpenStreetMap> damaged = _make_map();
		ErrorDetector detector;
		ERR_PRINT_OFF;
		damaged->set("_data", data);
		ERR_PRINT_ON;
		CHECK_MESSAGE(detector.has_error, vformat("No error for a damaged \"%s\".", damage.key));
		CHECK_MESSAGE(damaged->get_feature_count() == 0, vformat("Not empty with a damaged \"%s\".", damage.key));
		CHECK(damaged->get_bounds() == Rect2());
	}

	// An empty value is an empty map, no damage.
	ErrorDetector detector;
	map->set("_data", Dictionary());
	CHECK_FALSE(detector.has_error);
	CHECK(map->get_feature_count() == 0);
	CHECK(Dictionary(map->get("_data")).is_empty());
}

TEST_CASE("[OpenStreetMap] REQ-18: a saved map with a hole far beyond the earth is damaged") {
	Dictionary data = _make_data();
	PackedVector2Array points = data["points"];
	int hole = -1;
	{
		// The last ring of the area with two of them is its hole.
		const PackedInt32Array ring_counts = data["ring_counts"];
		const PackedInt32Array ring_sizes = data["ring_sizes"];
		int ring = 0;
		int first_point = 0;
		for (const int32_t count : ring_counts) {
			for (int i = 0; i < count; i++) {
				if (i > 0) {
					hole = first_point;
				}
				first_point += ring_sizes[ring++];
			}
		}
	}
	REQUIRE(hole >= 0);
	points.set(hole, Vector2(1e30, 0));
	data["points"] = points;
	Ref<OpenStreetMap> map;
	map.instantiate();
	ErrorDetector detector;
	ERR_PRINT_OFF;
	map->set("_data", data);
	ERR_PRINT_ON;
	CHECK(detector.has_error);
	CHECK(map->get_feature_count() == 0);
}

TEST_CASE("[OpenStreetMap] Emits changed once when it is filled") {
	Ref<OpenStreetMap> source = _make_map();
	Ref<OpenStreetMap> map;
	map.instantiate();
	SIGNAL_WATCH(map.ptr(), "changed");

	Array once;
	once.push_back(Array());
	map->set("_data", _make_data());
	SIGNAL_CHECK("changed", once);

	OpenStreetMapData data = source->get_map_data();
	map->fill(data, "Me");
	SIGNAL_CHECK("changed", once);
	CHECK(map->get_attribution() == "Me");
	CHECK(map->get_feature_count() == 4);

	map->set_attribution("Me");
	SIGNAL_CHECK_FALSE("changed");
	map->set_attribution("You");
	SIGNAL_CHECK("changed", once);
	SIGNAL_UNWATCH(map.ptr(), "changed");
}

TEST_CASE("[OpenStreetMap] Invalid input gives an error and an empty value") {
	Ref<OpenStreetMap> map = _make_map();
	Ref<OpenStreetMap> empty;
	empty.instantiate();
	CHECK(empty->get_feature_count() == 0);
	CHECK(empty->get_bounds() == Rect2());
	CHECK(empty->get_attribution().is_empty());
	CHECK(empty->find_features("building").is_empty());

#define CHECK_OSM_ERROR(m_check) \
	{ \
		ErrorDetector detector; \
		ERR_PRINT_OFF; \
		const bool matches = m_check; \
		ERR_PRINT_ON; \
		CHECK(matches); \
		CHECK(detector.has_error); \
	}

	CHECK_OSM_ERROR(map->find_features("").is_empty());
	for (int index : { -1, 4 }) {
		CHECK_OSM_ERROR(map->get_feature_type(index) == OpenStreetMap::FEATURE_TYPE_POINT);
		CHECK_OSM_ERROR(map->get_feature_id(index).is_empty());
		CHECK_OSM_ERROR(map->get_feature_tags(index).is_empty());
		CHECK_OSM_ERROR(map->get_feature_points(index).is_empty());
		CHECK_OSM_ERROR(map->get_feature_holes(index).is_empty());
		CHECK_OSM_ERROR(map->get_feature_center(index) == Vector2());
	}
	CHECK_OSM_ERROR(map->get_position(85.1, 0) == Vector2());
	CHECK_OSM_ERROR(map->get_position(-85.1, 0) == Vector2());
	CHECK_OSM_ERROR(map->get_position(0, 180.1) == Vector2());
	CHECK_OSM_ERROR(map->get_position(Math::NaN, 0) == Vector2());
	CHECK_OSM_ERROR(map->get_position(0, Math::INF) == Vector2());
	CHECK_OSM_ERROR(map->get_latitude(Vector2(Math::NaN, 0)) == 0.0);
	CHECK_OSM_ERROR(map->get_longitude(Vector2(0, Math::INF)) == 0.0);
	CHECK_OSM_ERROR(empty->get_position(47, 9) == Vector2());
	CHECK_OSM_ERROR(empty->get_latitude(Vector2()) == 0.0);
	CHECK_OSM_ERROR(empty->get_longitude(Vector2()) == 0.0);
#undef CHECK_OSM_ERROR
}

// Keeps the text of the last error.
struct ErrorText {
	ErrorHandlerList handler;
	String text;

	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		((ErrorText *)p_self)->text = String::utf8(p_errorexp);
	}

	ErrorText() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorText() { remove_error_handler(&handler); }
};

TEST_CASE("[OpenStreetMap] A wrong index and a wrong place are named in the error") {
	const Ref<OpenStreetMap> map = _make_map();
	ErrorText error;
	ERR_PRINT_OFF;
	CHECK(map->get_feature_tags(9000).is_empty());
	const String index_text = error.text;
	CHECK(map->get_position(190.2, 9.5) == Vector2());
	const String latitude_text = error.text;
	CHECK(map->get_position(47.1, 190.2) == Vector2());
	const String longitude_text = error.text;
	ERR_PRINT_ON;
	CHECK(index_text == "The map has no feature 9000. It has 4.");
	CHECK(latitude_text == "Latitude 190.2 is not between -85 and 85. First latitude, then longitude.");
	CHECK(longitude_text == "Longitude 190.2 is not between -180 and 180.");
}

} // namespace TestOpenStreetMap
