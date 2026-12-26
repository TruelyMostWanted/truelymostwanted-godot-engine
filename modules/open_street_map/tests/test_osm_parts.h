/**************************************************************************/
/*  test_osm_parts.h                                                      */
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

#include "../osm_deserializer.h"
#include "../osm_map_builder.h"
#include "../osm_xml_source.h"

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestOSMParts {

// "highway=service" becomes a tag, an empty text none.
static String _tags(const String &p_tags) {
	String text;
	for (const String &tag : p_tags.split(" ", false)) {
		text += vformat("<tag k=\"%s\" v=\"%s\"/>", tag.get_slicec('=', 0), tag.get_slicec('=', 1));
	}
	return text;
}

static String _node(int p_id, double p_latitude, double p_longitude, const String &p_tags = String()) {
	return vformat("<node id=\"%d\" lat=\"%s\" lon=\"%s\">%s</node>\n", p_id, String::num(p_latitude, 6), String::num(p_longitude, 6), _tags(p_tags));
}

static String _way(int p_id, const PackedInt32Array &p_points, const String &p_tags = String()) {
	String text = vformat("<way id=\"%d\">", p_id);
	for (const int32_t point : p_points) {
		text += vformat("<nd ref=\"%d\"/>", point);
	}
	return text + _tags(p_tags) + "</way>\n";
}

// "outer=12" is a line of the border.
static String _relation(int p_id, const String &p_members, const String &p_tags) {
	String text = vformat("<relation id=\"%d\">", p_id);
	for (const String &member : p_members.split(" ", false)) {
		text += vformat("<member type=\"way\" ref=\"%s\" role=\"%s\"/>", member.get_slicec('=', 1), member.get_slicec('=', 0));
	}
	return text + _tags(p_tags) + "</relation>\n";
}

// Four corners, their ids follow each other.
static String _corners(int p_first_id, double p_latitude, double p_longitude, double p_size) {
	return _node(p_first_id, p_latitude, p_longitude) + _node(p_first_id + 1, p_latitude, p_longitude + p_size) + _node(p_first_id + 2, p_latitude + p_size, p_longitude + p_size) + _node(p_first_id + 3, p_latitude + p_size, p_longitude);
}

static String _write(const String &p_elements) {
	const String path = TestUtils::get_temp_path("parts.osm");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("<osm version=\"0.6\">\n" + p_elements + "</osm>\n");
	return path;
}

static Ref<OSMOptions> _options(double p_latitude, double p_longitude, const Vector2 &p_size = Vector2()) {
	Ref<OSMOptions> options;
	options.instantiate();
	options->set_center_latitude(p_latitude);
	options->set_center_longitude(p_longitude);
	options->set_size(p_size);
	return options;
}

static Ref<DataResult> _read(const String &p_elements, const Ref<OSMOptions> &p_options = Ref<OSMOptions>()) {
	return OSMDeserializer::try_deserialize_from_file(_write(p_elements), p_options);
}

static String _get_ids(const Ref<OpenStreetMap> &p_map) {
	PackedStringArray ids;
	for (int i = 0; i < p_map->get_feature_count(); i++) {
		ids.push_back(p_map->get_feature_id(i));
	}
	return String(" ").join(ids);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-3: the rest of the file is never kept") {
	// 100 rows of 100 points, 111 m and 76 m apart, with a street between each two of a row.
	String nodes;
	String ways;
	for (int i = 0; i < 100; i++) {
		for (int j = 0; j < 100; j++) {
			const int id = i * 100 + j + 1;
			nodes += _node(id, 47.0 + i * 0.001, 9.0 + j * 0.001);
			if (j > 0) {
				ways += _way(id, { id - 1, id }, "highway=residential");
			}
		}
	}

	OSMMapBuilder::Options options;
	options.center_latitude = 47.05;
	options.center_longitude = 9.05;
	options.size = Vector2(1000, 1000);
	options.max_points = 300;
	// The usual order, and one that needs more passes.
	for (const String &text : { nodes + ways, ways + nodes }) {
		OSMXMLSource source;
		REQUIRE(source.open(_write(text)));
		OSMMapBuilder builder(&source, options);
		float progress = 0.0;
		bool forward = true;
		while (builder.step(0)) {
			forward = forward && builder.get_progress() >= progress;
			progress = builder.get_progress();
		}
		CHECK(forward);
		CHECK(builder.get_progress() == 1.0f);
		REQUIRE_MESSAGE(builder.get_error() == OK, builder.get_error_message());
		// 9 rows of 13 points lie in the square. 14 streets of each row touch it, with 15 points.
		CHECK(builder.get_data().features.size() == 9 * 14);
		CHECK(builder.get_data().points.size() == 9 * 14 * 2);
		CHECK(builder.get_peak_places() == 9 * 15);
	}
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-4: a street or house at the edge stays whole") {
	const String nodes = _node(1, 47.0, 9.0, "highway=bus_stop") + _node(2, 47.0, 9.1) + _node(3, 47.1, 9.1) + _node(4, 47.1, 9.0) + _node(5, 47.001, 9.001) + _node(6, 47.0, 8.9) + _node(7, 47.05, 9.05, "shop=bakery") + _corners(11, 46.9, 8.9, 0.2);
	const String ways = _way(20, { 1, 2, 3 }, "highway=residential") + // Begins in the square.
			_way(21, { 5, 2, 3, 5 }, "building=yes") + // One corner is in the square.
			_way(22, { 2, 3, 4 }, "highway=residential") + // Outside.
			_way(23, { 6, 2 }, "highway=residential") + // Goes through the square, but has no point there.
			_way(24, { 11, 12, 13, 14, 11 }) + // Goes around the square.
			_way(25, { 5, 3 }) + _way(26, { 3, 4, 5 });
	const String relations = _relation(30, "outer=24", "type=multipolygon natural=wood") + _relation(31, "outer=25 outer=26", "type=multipolygon natural=water");

	const Ref<OSMOptions> options = _options(47.0, 9.0, Vector2(1000, 600));
	for (const String &text : { nodes + ways + relations, relations + ways + nodes }) {
		const Ref<DataResult> result = _read(text, options);
		REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
		CHECK(result->get_warnings().is_empty());
		const Ref<OpenStreetMap> map = result->get_value();
		REQUIRE(_get_ids(map) == "node/1 way/20 way/21 relation/31");
		CHECK(map->get_feature_points(0)[0].length() < 0.01); // The center is (0, 0).
		REQUIRE(map->get_feature_points(1).size() == 3);
		CHECK(map->get_feature_points(1)[2].distance_to(map->get_position(47.1, 9.1)) < 0.01);
		CHECK(map->get_feature_points(2).size() == 3);
		CHECK(map->get_feature_points(3).size() == 3);
		CHECK(map->get_bounds() == Rect2(-500, -300, 1000, 600));
	}

	// Without a center, the square lies in the middle of the file: from 46.9 to 47.1 and from 8.9 to 9.1.
	const Ref<DataResult> result = _read(nodes + ways + relations, _options(0, 0, Vector2(1000, 600)));
	REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
	const Ref<OpenStreetMap> map = result->get_value();
	CHECK(_get_ids(map) == "node/1 way/20 way/21 relation/31");
	CHECK(map->get_latitude(Vector2()) == doctest::Approx(47.0).epsilon(1e-9));
	CHECK(map->get_longitude(Vector2()) == doctest::Approx(9.0).epsilon(1e-9));
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] A file without bounds gets those of its places") {
	const String text = _node(1, 47.14, 9.54, "shop=bakery") + _node(2, 47.16, 9.56);
	Ref<OpenStreetMap> map = _read(text)->get_value();
	REQUIRE(map.is_valid());
	CHECK(map->get_latitude(Vector2()) == doctest::Approx(47.15).epsilon(1e-9));
	CHECK(map->get_longitude(Vector2()) == doctest::Approx(9.55).epsilon(1e-9));
	CHECK(map->get_bounds().position.distance_to(map->get_position(47.16, 9.54)) < 0.1);
	CHECK(map->get_bounds().get_end().distance_to(map->get_position(47.14, 9.56)) < 0.1);

	// With a center of my own, they are still the ones of the file.
	map = _read(text, _options(47.1, 9.5))->get_value();
	REQUIRE(map.is_valid());
	CHECK(map->get_latitude(Vector2()) == doctest::Approx(47.1).epsilon(1e-9));
	CHECK(map->get_bounds().position.distance_to(map->get_position(47.16, 9.54)) < 0.1);
	CHECK(map->get_bounds().get_end().distance_to(map->get_position(47.14, 9.56)) < 0.1);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-6: courtyards and islands stay empty") {
	// A forest with a lake, an island in the lake with a clearing, and a second forest with a clearing.
	const String nodes = _corners(1, 47.0, 9.0, 0.01) + _corners(11, 47.002, 9.002, 0.006) + _corners(21, 47.003, 9.003, 0.004) + _corners(31, 47.0045, 9.0045, 0.001) + _corners(41, 47.0, 9.02, 0.01) + _corners(51, 47.004, 9.024, 0.002);
	const String ways = _way(100, { 1, 2, 3 }) + _way(101, { 1, 4, 3 }) + // Two halves of a border, the second one backwards.
			_way(110, { 12, 11 }) + _way(111, { 13, 14 }) + _way(112, { 11, 14 }) + _way(113, { 13, 12 }) + // Four sides, mixed up.
			_way(120, { 21, 22, 23, 24, 21 }) + _way(130, { 31, 32, 33, 34, 31 }) + _way(140, { 41, 42, 43, 44, 41 }) + _way(150, { 51, 52, 53, 54, 51 }, "natural=heath");
	const String relations = _relation(200, "inner=130 outer=100 inner=110 inner=111 outer=120 =140 outer=101 inner=112 inner=113 inner=150 inner=150", "type=multipolygon natural=wood") +
			_relation(201, "outer=120", "type=boundary name=No") + // Another kind of relation.
			_relation(202, "outer=120", "type=multipolygon") + // Does not say what it is.
			_relation(203, "outer=120", "type=multipolygon natural=sand");

	const Ref<DataResult> result = _read(nodes + ways + relations);
	REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
	CHECK(result->get_warnings().is_empty());
	const Ref<OpenStreetMap> map = result->get_value();
	REQUIRE(_get_ids(map) == "way/150 relation/200 relation/200 relation/200 relation/203");

	// The corner where each border begins, and the one of its hole.
	const struct {
		double border;
		double hole_latitude;
		double hole_longitude;
	} areas[] = {
		{ 9.0, 47.002, 9.002 },
		{ 9.003, 47.0045, 9.0045 },
		{ 9.02, 47.004, 9.024 },
	};
	for (const auto &area : areas) {
		int found = 0;
		for (int i = 1; i <= 3; i++) {
			Rect2 box(map->get_feature_points(i)[0], Vector2());
			for (const Vector2 &point : map->get_feature_points(i)) {
				box.expand_to(point);
			}
			if (Math::abs(box.position.x - map->get_position(47.0, area.border).x) > 1.0) {
				continue;
			}
			found++;
			CHECK(map->get_feature_type(i) == OpenStreetMap::FEATURE_TYPE_AREA);
			CHECK(map->get_feature_points(i).size() == 4);
			CHECK(map->get_feature_tags(i).size() == 2);
			CHECK(map->get_feature_tags(i)["natural"] == Variant("wood"));
			const TypedArray<PackedVector2Array> holes = map->get_feature_holes(i);
			REQUIRE(holes.size() == 1);
			const PackedVector2Array hole = holes[0];
			CHECK(hole.size() == 4);
			bool corner = false;
			for (const Vector2 &point : hole) {
				corner = corner || point.distance_to(map->get_position(area.hole_latitude, area.hole_longitude)) < 0.1;
			}
			CHECK(corner);
		}
		CHECK_MESSAGE(found == 1, area.border);
	}
	CHECK(map->get_feature_holes(4).is_empty());
	CHECK(map->get_feature_tags(4)["natural"] == Variant("sand"));
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-14: a map across the date line is in one piece") {
	const String places = _node(1, -17.0, 179.99) + _node(2, -17.0, -179.99) + _way(10, { 1, 2 }, "highway=residential");
	const String bounds = "<bounds minlat=\"-17.1\" minlon=\"%s\" maxlat=\"-16.9\" maxlon=\"%s\"/>\n";
	const struct {
		String text;
		Ref<OSMOptions> options;
	} files[] = {
		{ places, Ref<OSMOptions>() },
		{ vformat(bounds, "179.9", "-179.9") + places, Ref<OSMOptions>() },
		{ vformat(bounds, "-180", "180") + places, Ref<OSMOptions>() },
		{ places, _options(-17.0, 180.0) },
		{ places, _options(-17.0, -180.0) },
		{ places, _options(-17.0, 179.999, Vector2(3000, 3000)) },
		{ places, _options(-17.0, -179.999, Vector2(3000, 3000)) },
	};
	for (const auto &file : files) {
		const Ref<DataResult> result = _read(file.text, file.options);
		REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
		const Ref<OpenStreetMap> map = result->get_value();
		REQUIRE(map->get_feature_count() == 1);
		const PackedVector2Array points = map->get_feature_points(0);
		REQUIRE(points.size() == 2);
		// 0.02 degrees are 2.1 km here, the other way around the earth would be 38,000 km.
		CHECK(points[1].x - points[0].x == doctest::Approx(2130.0).epsilon(0.01));
		CHECK(points[0].length() < 2200.0);
		CHECK(map->get_bounds().grow(1.0).has_point(points[0]));
		CHECK(map->get_bounds().grow(1.0).has_point(points[1]));
		CHECK(map->get_bounds().size.x < 30000.0);
	}
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-19: missing parts give one warning that counts them") {
	const String nodes = _corners(1, 47.0, 9.0, 0.01) + _node(5, 86.0, 9.0, "natural=peak") + _node(6, 86.0, 9.1);
	const String ways = _way(10, { 1, 2, 99, 3 }, "highway=residential") + // Point 99 is missing.
			_way(11, { 4, 5, 6, 1 }, "highway=residential") + // Two points are too far north, one of them is a place too.
			_way(12, { 1, 2, 3 }) + _way(13, { 3, 4, 1 });
	const String relations = _relation(20, "outer=12 outer=98", "type=multipolygon natural=wood") + // Line 98 is missing.
			_relation(21, "outer=12 outer=13 inner=97", "type=multipolygon natural=water") + // Only the hole is missing.
			_relation(22, "outer=12", "type=multipolygon natural=sand"); // Does not close.
	const Ref<DataResult> result = _read(nodes + ways + relations);
	REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
	const Ref<OpenStreetMap> map = result->get_value();
	REQUIRE(_get_ids(map) == "way/10 way/11 relation/21");
	CHECK(map->get_feature_points(0).size() == 3);
	CHECK(map->get_feature_points(1).size() == 2);
	CHECK(map->get_feature_points(2).size() == 4);
	CHECK(map->get_feature_holes(2).is_empty());
	CHECK(map->get_feature_tags(2)["natural"] == Variant("water"));

	const PackedStringArray warnings = result->get_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].contains(": 3 parts are not in the file and were left out."));
	CHECK(warnings[0].contains(" 2 areas have no closed border and were left out."));
	CHECK(warnings[0].contains(" 2 points beyond 85 degrees north or south were left out."));

	const PackedStringArray single = _read(nodes + _way(10, { 1, 2, 99 }, "highway=residential"))->get_warnings();
	REQUIRE(single.size() == 1);
	CHECK(single[0].contains(": 1 part is not in the file and was left out."));
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] Nothing at the chosen center gives an error that says what is in the file") {
	const String text = _node(1, 47.14, 9.54, "shop=bakery") + _node(2, 47.16, 9.56);
	Ref<DataResult> result = _read(text, _options(52.5, 13.4, Vector2(2000, 2000)));
	CHECK(result->get_error() == ERR_DOES_NOT_EXIST);
	for (const String &number : { String("Nothing found around 52.5000, 13.4000. The file covers"), String("47.14"), String("47.16"), String("9.54"), String("9.56") }) {
		CHECK_MESSAGE(result->get_error_message().contains(number), result->get_error_message());
	}

	// With bounds, their numbers count.
	result = _read("<bounds minlat=\"47.1\" minlon=\"9.5\" maxlat=\"47.2\" maxlon=\"9.6\"/>" + text, _options(52.5, 13.4, Vector2(2000, 2000)));
	CHECK(result->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(result->get_error_message().contains("latitude 47.1000 to 47.2000 and longitude 9.5000 to 9.6000."));

	// Files without anything to show.
	CHECK(_read(_node(1, 47.14, 9.54))->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(_read(String())->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(_read(_way(10, { 1, 2 }, "highway=residential"))->get_error() == ERR_DOES_NOT_EXIST);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-3: an .osm file is read in parts") {
	const String path = TestUtils::get_temp_path("large_parts.osm");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("<osm version=\"0.6\">\n");
		String text;
		for (int i = 0; i < 1000; i++) {
			text += "<!-- > \" ' <node id=\"1\"> -->\n<user name=\"a > b\"/>\n<![CDATA[ </osm> ]]>\n";
		}
		while (file->get_position() < 8000000) {
			file->store_string(text);
		}
		file->store_string(_node(7, 47.0, 9.0, "shop=a>b") + "</osm>\n");
	}
	OSMXMLSource source;
	REQUIRE(source.open(path));
	REQUIRE(source.restart(OSMElement::KIND_ALL));
	OSMElement element;
	REQUIRE_MESSAGE(source.read(element), source.get_error_message());
	CHECK(element.id == 7);
	REQUIRE(element.tags.size() == 1);
	CHECK(element.tags[0].second == "a>b");
	CHECK_FALSE(source.read(element));
	CHECK(source.get_error() == OK);
	CHECK(source.get_buffer_size() <= 2000000);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-21: a step ends in a part of the file without anything of interest") {
	const String path = TestUtils::get_temp_path("many_places.osm");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("<osm version=\"0.6\">\n");
		for (int i = 1; i <= 200000; i++) {
			file->store_string(vformat("<node id=\"%d\" lat=\"47.%06d\" lon=\"9.0\"/>\n", i, i));
		}
		file->store_string(_way(1, { 1, 2, 3, 1 }) + _relation(2, "outer=1", "type=multipolygon natural=wood") + "</osm>\n");
	}
	OSMXMLSource source;
	REQUIRE(source.open(path));
	OSMMapBuilder builder(&source, OSMMapBuilder::Options());
	float progress = 0.0;
	float largest = 0.0;
	while (builder.step(0)) {
		largest = MAX(largest, builder.get_progress() - progress);
		progress = builder.get_progress();
	}
	REQUIRE_MESSAGE(builder.get_error() == OK, builder.get_error_message());
	CHECK(builder.get_data().features.size() == 1);
	CHECK(largest <= 0.05f);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-20: the copied tags of an area with many borders are limited") {
	String nodes;
	String ways;
	String members;
	String tags = "type=multipolygon";
	for (int i = 0; i < 1000; i++) {
		const int id = i * 3 + 1;
		nodes += _node(id, 47.0, 9.0 + i * 0.001) + _node(id + 1, 47.0, 9.0005 + i * 0.001) + _node(id + 2, 47.0005, 9.0 + i * 0.001);
		ways += _way(i + 1, { id, id + 1, id + 2, id });
		members += vformat("outer=%d ", i + 1);
		tags += vformat(" key%d=yes", i);
	}
	Ref<OSMOptions> options = _options(0, 0);
	options->set_max_points(5000);
	const Ref<DataResult> result = _read(nodes + ways + _relation(1, members, tags), options);
	CHECK(result->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(result->get_error_message().contains("max_points"));
	CHECK(_read(nodes + ways + _relation(1, members, "type=multipolygon natural=wood"), options)->is_ok());
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-21: many borders and holes stop no step for long") {
	const String path = TestUtils::get_temp_path("many_holes.osm");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		String relation = "<relation id=\"1\">";
		file->store_string("<osm version=\"0.6\">\n");
		for (int i = 0; i < 20000; i++) {
			const double latitude = 47.0 + (i / 200) * 0.001;
			const double longitude = 9.0 + (i % 200) * 0.001;
			file->store_string(_corners(i * 8 + 1, latitude, longitude, 0.0008) + _corners(i * 8 + 5, latitude + 0.0002, longitude + 0.0002, 0.0004));
			relation += vformat("<member type=\"way\" ref=\"%d\" role=\"outer\"/><member type=\"way\" ref=\"%d\" role=\"inner\"/>", i * 2 + 1, i * 2 + 2);
		}
		for (int i = 0; i < 40000; i++) {
			const int id = i * 4 + 1;
			file->store_string(_way(i + 1, { id, id + 1, id + 2, id + 3, id }));
		}
		file->store_string(relation + _tags("type=multipolygon natural=wood") + "</relation>\n</osm>\n");
	}
	OSMXMLSource source;
	REQUIRE(source.open(path));
	OSMMapBuilder builder(&source, OSMMapBuilder::Options());
	uint64_t longest = 0;
	bool more = true;
	while (more) {
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		more = builder.step(0);
		longest = MAX(longest, OS::get_singleton()->get_ticks_usec() - start);
	}
	REQUIRE_MESSAGE(builder.get_error() == OK, builder.get_error_message());
	CHECK(longest < 1000000);
	const OpenStreetMapData &data = builder.get_data();
	REQUIRE(data.features.size() == 20000);
	int complete = 0;
	for (const OpenStreetMapFeature &feature : data.features) {
		complete += feature.ring_count == 2 ? 1 : 0;
	}
	CHECK(complete == 20000);
}

} // namespace TestOSMParts
