/**************************************************************************/
/*  test_osm_deserializer.h                                               */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestOSMDeserializer {

// Around the town hall of Vaduz: a shop, a street that ends where it began, a fence, a square, a bus stop and a large id.
static const char *TOWN = R"(<?xml version="1.0" encoding="UTF-8"?>
<osm version="0.6" generator="test">
	<note>Invented.</note>
	<bounds minlat="47.1" minlon="9.5" maxlat="47.2" maxlon="9.6"/>
	<node id="1" lat="47.15" lon="9.55"/>
	<node id="2" lat="47.15" lon="9.56"/>
	<node id="3" lat="47.16" lon="9.56"/>
	<node id="4" lat="47.16" lon="9.55"/>
	<node id="14483725366" lat="47.14" lon="9.54">
		<tag k="highway" v="bus_stop"/>
		<tag k="name" v="Caf&#233; &amp; Bar Zürich"/> <!-- codespell:ignore caf -->
	</node>
	<way id="10">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="4"/><nd ref="1"/>
		<tag k="building" v="yes"/>
		<tag k="name" v="Coop"/>
	</way>
	<way id="11">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/>
		<tag k="highway" v="residential"/>
	</way>
	<way id="12">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/>
		<tag k="barrier" v="fence"/>
	</way>
	<way id="13">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/>
		<tag k="highway" v="pedestrian"/>
		<tag k="area" v="yes"/>
	</way>
	<way id="14">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/>
		<tag k="leisure" v="track"/>
		<tag k="area" v="no"/>
	</way>
	<way id="15">
		<nd ref="1"/><nd ref="2"/><nd ref="3"/>
		<tag k="building" v="yes"/>
	</way>
	<way id="16"><nd ref="1"/><nd ref="2"/></way>
</osm>
)";

static String _write(const String &p_name, const String &p_text) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
	return path;
}

static Error _read_error(const String &p_text, const Ref<OSMOptions> &p_options = Ref<OSMOptions>()) {
	return OSMDeserializer::try_deserialize_from_file(_write("osm_error.osm", p_text), p_options)->get_error();
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-2: an .osm file becomes a map") {
	const String path = _write("town.osm", String::utf8(TOWN));
	const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(path);
	REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
	CHECK(result->get_warnings().is_empty());
	const Ref<OpenStreetMap> map = result->get_value();
	REQUIRE(map.is_valid());
	REQUIRE(map->get_feature_count() == 7);
	CHECK(map->get_attribution() == String(U"© OpenStreetMap contributors, openstreetmap.org/copyright"));

	// In the order of the file. The way without a tag is no feature.
	const char *ids[] = { "node/14483725366", "way/10", "way/11", "way/12", "way/13", "way/14", "way/15" };
	const OpenStreetMap::FeatureType types[] = {
		OpenStreetMap::FEATURE_TYPE_POINT,
		OpenStreetMap::FEATURE_TYPE_AREA, // A closed line.
		OpenStreetMap::FEATURE_TYPE_LINE, // A street that ends where it began.
		OpenStreetMap::FEATURE_TYPE_LINE, // A fence.
		OpenStreetMap::FEATURE_TYPE_AREA, // A street with area = yes.
		OpenStreetMap::FEATURE_TYPE_LINE, // Closed with area = no.
		OpenStreetMap::FEATURE_TYPE_LINE, // Not closed.
	};
	for (int i = 0; i < 7; i++) {
		CHECK(map->get_feature_id(i) == ids[i]);
		CHECK_MESSAGE(map->get_feature_type(i) == types[i], ids[i]);
	}
	const Dictionary stop = map->get_feature_tags(0);
	CHECK(stop.size() == 2);
	CHECK(stop["name"] == Variant(String(U"Café & Bar Zürich")));

	// The middle of the file is (0, 0), the bounds are the ones of the file.
	CHECK(map->get_latitude(Vector2()) == doctest::Approx(47.15).epsilon(1e-9));
	CHECK(map->get_longitude(Vector2()) == doctest::Approx(9.55).epsilon(1e-9));
	CHECK(map->get_bounds().position.distance_to(map->get_position(47.2, 9.5)) < 0.1);
	CHECK(map->get_bounds().get_end().distance_to(map->get_position(47.1, 9.6)) < 0.1);

	const PackedVector2Array shop = map->get_feature_points(1);
	REQUIRE(shop.size() == 4); // The first point is not repeated.
	CHECK(shop[0].distance_to(Vector2()) < 0.01);
	CHECK(shop[2].distance_to(map->get_position(47.16, 9.56)) < 0.01);
	CHECK(map->get_feature_points(2).size() == 4); // A line keeps its last point.

	// Every key and value once.
	const LocalVector<String> &strings = map->get_map_data().strings;
	for (uint32_t i = 0; i < strings.size(); i++) {
		CHECK(strings.find(strings[i]) == int64_t(i));
	}
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-17: the module has no network code") {
	Ref<DirAccess> dir = DirAccess::open("modules/open_street_map");
	if (dir.is_null()) {
		MESSAGE("The source folder is not here, nothing was checked.");
		return;
	}
	int count = 0;
	for (const String &folder : { String("modules/open_street_map"), String("modules/open_street_map/editor") }) {
		if (!DirAccess::exists(folder)) {
			continue;
		}
		for (const String &name : DirAccess::get_files_at(folder)) {
			if (name.get_extension() != "h" && name.get_extension() != "cpp") {
				continue;
			}
			count++;
			const String code = FileAccess::get_file_as_string(folder.path_join(name));
			for (const String &word : { String("http_client"), String("http_request"), String("stream_peer"), String("packet_peer"), String("core/io/ip"), String("net_socket") }) {
				CHECK_MESSAGE(!code.contains(word), vformat("%s uses %s.", name, word));
			}
		}
	}
	CHECK(count > 10);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-18: a damaged or wrong file gives one error") {
	const String town = String::utf8(TOWN);
	// Cut at every tenth of the file.
	for (int i = 1; i < 10; i++) {
		CHECK_MESSAGE(_read_error(town.left(town.length() * i / 10)) == ERR_FILE_CORRUPT, i);
	}
	CHECK(_read_error(town.replace("lat=\"47.15\"", "lat=\"north\"")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("lat=\"47.15\"", "")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("ref=\"2\"", "ref=\"two\"")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("id=\"10\"", "id=\"99999999999999999999\"")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("k=\"building\"", "")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("</way>", "</street>")) == ERR_FILE_CORRUPT);
	CHECK(_read_error(town.replace("<node id=\"1\"", "<node id=\"1\" visible=\"false\"")) == ERR_UNAVAILABLE);

	CHECK(_read_error("{ \"no\": \"map\" }") == ERR_FILE_UNRECOGNIZED);
	CHECK(_read_error("") == ERR_FILE_UNRECOGNIZED);
	CHECK(_read_error("<html><body/></html>") == ERR_FILE_UNRECOGNIZED);

	// A byte that is no text.
	const String path = TestUtils::get_temp_path("bytes.osm");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("<osm><node id=\"1\" lat=\"1\" lon=\"1\"><tag k=\"name\" v=\"");
		file->store_8(0xff);
		file->store_string("\"/></node></osm>");
	}
	CHECK(OSMDeserializer::try_deserialize_from_file(path)->get_error() == ERR_FILE_CORRUPT);
	CHECK(OSMDeserializer::try_deserialize_from_file("user://no_such_map.osm")->get_error() == ERR_FILE_NOT_FOUND);

	// The error says where.
	const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(_write("line.osm", town.replace("ref=\"2\"", "ref=\"two\"")));
	CHECK(result->get_error_line() == 14);
	CHECK(result->get_error_message().contains("line.osm"));

	// `try_` prints nothing, the other call prints one error and gives null.
	ErrorDetector detector;
	OSMDeserializer::try_deserialize_from_file("user://no_such_map.osm");
	CHECK_FALSE(detector.has_error);
	ERR_PRINT_OFF;
	CHECK(OSMDeserializer::deserialize_from_file("user://no_such_map.osm").is_null());
	ERR_PRINT_ON;
	CHECK(detector.has_error);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-20: too many points stop with an error that says what to set") {
	Ref<OSMOptions> options;
	options.instantiate();
	// 1 place, 4 + 4 + 4 + 3 + 4 + 3 points of the lines.
	options->set_max_points(23);
	const String path = _write("large.osm", String::utf8(TOWN));
	CHECK(OSMDeserializer::try_deserialize_from_file(path, options)->is_ok());
	options->set_max_points(22);
	const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(path, options);
	CHECK(result->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(result->get_error_message().contains("size"));
	CHECK(result->get_error_message().contains("max_points"));
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] Wrong options are kept and reading gives an error") {
	Ref<OSMOptions> options;
	options.instantiate();
	CHECK(options->get_center_latitude() == 0.0);
	CHECK(options->get_center_longitude() == 0.0);
	CHECK(options->get_size() == Vector2());
	CHECK(options->get_max_points() == 2000000);

	const struct {
		const char *property;
		Variant value;
	} wrong[] = {
		{ "center_latitude", 200.0 },
		{ "center_latitude", -85.5 },
		{ "center_latitude", Math::NaN },
		{ "center_longitude", 180.5 },
		{ "size", Vector2(-1, 5) },
		{ "size", Vector2(1000, 0) },
		{ "size", Vector2(0, 1000) },
		{ "max_points", 0 },
	};
	const String path = _write("options.osm", String::utf8(TOWN));
	for (const auto &test : wrong) {
		options.instantiate();
		options->set(test.property, test.value);
		if (test.value.get_type() != Variant::FLOAT || !Math::is_nan(double(test.value))) {
			CHECK(options->get(test.property) == test.value);
		}
		const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(path, options);
		CHECK_MESSAGE(result->get_error() == ERR_INVALID_PARAMETER, vformat("%s = %s", test.property, test.value));
		CHECK(result->get_error_variable() == test.property);
	}
}

} // namespace TestOSMDeserializer
