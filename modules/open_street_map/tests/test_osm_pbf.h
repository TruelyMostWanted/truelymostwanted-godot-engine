/**************************************************************************/
/*  test_osm_pbf.h                                                        */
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
#include "../osm_pbf_source.h"
#include "../osm_xml_source.h"

#include "core/io/compression.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestOSMPBF {

// Writes the numbers and fields of the format.
struct Writer {
	PackedByteArray bytes;

	Writer &number(uint64_t p_value) {
		while (p_value >= 0x80) {
			bytes.push_back(uint8_t(p_value) | 0x80);
			p_value >>= 7;
		}
		bytes.push_back(p_value);
		return *this;
	}
	Writer &signed_number(int64_t p_value) {
		return number((uint64_t(p_value) << 1) ^ uint64_t(p_value >> 63));
	}
	Writer &field(int p_field, uint64_t p_value) {
		return number(p_field << 3).number(p_value);
	}
	Writer &signed_field(int p_field, int64_t p_value) {
		return number(p_field << 3).signed_number(p_value);
	}
	Writer &field(int p_field, const PackedByteArray &p_bytes) {
		number((p_field << 3) | 2).number(p_bytes.size());
		bytes.append_array(p_bytes);
		return *this;
	}
	Writer &field(int p_field, const Writer &p_message) {
		return field(p_field, p_message.bytes);
	}
	Writer &field(int p_field, const String &p_text) {
		return field(p_field, p_text.to_utf8_buffer());
	}
};

enum Packing {
	PACKING_NONE,
	PACKING_ZLIB,
	PACKING_ZSTD,
};

// One block of the file with its head.
static PackedByteArray _file_block(const String &p_type, const PackedByteArray &p_blob) {
	Writer head;
	head.field(1, p_type).field(3, uint64_t(p_blob.size()));
	PackedByteArray result;
	for (int shift = 24; shift >= 0; shift -= 8) {
		result.push_back(head.bytes.size() >> shift);
	}
	result.append_array(head.bytes);
	result.append_array(p_blob);
	return result;
}

static PackedByteArray _pack(const PackedByteArray &p_content, Packing p_packing) {
	if (p_packing == PACKING_NONE) {
		return Writer().field(1, p_content).bytes;
	}
	const Compression::Mode mode = p_packing == PACKING_ZLIB ? Compression::MODE_DEFLATE : Compression::MODE_ZSTD;
	PackedByteArray packed;
	packed.resize(Compression::get_max_compressed_buffer_size(p_content.size(), mode));
	packed.resize(Compression::compress(packed.ptrw(), p_content.ptr(), p_content.size(), mode));
	return Writer().field(2, uint64_t(p_content.size())).field(p_packing == PACKING_ZLIB ? 3 : 7, packed).bytes;
}

static PackedByteArray _file_head(const PackedStringArray &p_features = { "OsmSchema-V0.6", "DenseNodes" }, const PackedByteArray &p_bounds = PackedByteArray()) {
	Writer head;
	if (!p_bounds.is_empty()) {
		head.field(1, p_bounds);
	}
	for (const String &feature : p_features) {
		head.field(4, feature);
	}
	return _file_block("OSMHeader", _pack(head.bytes, PACKING_NONE));
}

struct Format {
	Packing packing = PACKING_ZLIB;
	bool dense = true;
	int block_size = 8000; // Elements.
	int granularity = 100;
	int64_t latitude_offset = 0;
	int64_t longitude_offset = 0;
};

// The elements of one block.
struct BlockWriter {
	const Format &format;
	PackedStringArray texts = { "" };
	Writer single;
	Writer dense_ids;
	Writer dense_latitudes;
	Writer dense_longitudes;
	Writer dense_tags;
	int64_t last_id = 0;
	int64_t last_latitude = 0;
	int64_t last_longitude = 0;
	int count = 0;

	uint64_t get_text(const String &p_text) {
		const int64_t place = texts.find(p_text, 1);
		if (place > 0) {
			return place;
		}
		texts.push_back(p_text);
		return texts.size() - 1;
	}

	void add(const OSMElement &p_element) {
		count++;
		Writer keys;
		Writer values;
		for (const Pair<String, String> &tag : p_element.tags) {
			keys.number(get_text(tag.first));
			values.number(get_text(tag.second));
		}
		Writer message;
		if (p_element.kind == OSMElement::KIND_NODE) {
			const int64_t latitude = Math::round((p_element.latitude * 1e9 - format.latitude_offset) / format.granularity);
			const int64_t longitude = Math::round((p_element.longitude * 1e9 - format.longitude_offset) / format.granularity);
			if (format.dense) {
				dense_ids.signed_number(p_element.id - last_id);
				dense_latitudes.signed_number(latitude - last_latitude);
				dense_longitudes.signed_number(longitude - last_longitude);
				for (const Pair<String, String> &tag : p_element.tags) {
					dense_tags.number(get_text(tag.first)).number(get_text(tag.second));
				}
				dense_tags.number(0);
				last_id = p_element.id;
				last_latitude = latitude;
				last_longitude = longitude;
				return;
			}
			message.signed_field(1, p_element.id).field(2, keys).field(3, values).signed_field(8, latitude).signed_field(9, longitude);
			single.field(1, message);
			return;
		}

		message.field(1, uint64_t(p_element.id)).field(2, keys).field(3, values);
		Writer ids;
		int64_t last = 0;
		if (p_element.kind == OSMElement::KIND_WAY) {
			for (const int64_t id : p_element.refs) {
				ids.signed_number(id - last);
				last = id;
			}
			single.field(3, message.field(8, ids));
			return;
		}
		Writer roles;
		Writer types;
		for (const OSMElement::Member &member : p_element.members) {
			roles.number(get_text(member.role));
			ids.signed_number(member.id - last);
			types.number(member.kind == OSMElement::KIND_NODE ? 0 : (member.kind == OSMElement::KIND_WAY ? 1 : 2));
			last = member.id;
		}
		single.field(4, message.field(8, roles).field(9, ids).field(10, types));
	}

	PackedByteArray get_content() const {
		Writer list;
		for (const String &text : texts) {
			list.field(1, text);
		}
		Writer content;
		content.field(1, list);
		if (!dense_ids.bytes.is_empty()) {
			Writer places;
			places.field(1, dense_ids).field(8, dense_latitudes).field(9, dense_longitudes).field(10, dense_tags);
			content.field(2, Writer().field(2, places));
		}
		if (!single.bytes.is_empty()) {
			content.field(2, single);
		}
		// The format allows them behind the elements that need them.
		if (format.granularity != 100) {
			content.field(17, uint64_t(format.granularity));
		}
		if (format.latitude_offset != 0) {
			content.field(19, uint64_t(format.latitude_offset));
		}
		if (format.longitude_offset != 0) {
			content.field(20, uint64_t(format.longitude_offset));
		}
		return content.bytes;
	}

	BlockWriter(const Format &p_format) :
			format(p_format) {}
};

static String _write(const String &p_name, const PackedByteArray &p_bytes) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
	return path;
}

// The same map as in an .osm file.
static PackedByteArray _convert(const String &p_xml_path, const Format &p_format) {
	OSMXMLSource source;
	REQUIRE(source.open(p_xml_path));
	PackedByteArray bounds;
	if (source.bounds.known) {
		bounds = Writer()
						 .signed_field(1, Math::round(source.bounds.min_longitude * 1e9))
						 .signed_field(2, Math::round(source.bounds.max_longitude * 1e9))
						 .signed_field(3, Math::round(source.bounds.max_latitude * 1e9))
						 .signed_field(4, Math::round(source.bounds.min_latitude * 1e9))
						 .bytes;
	}
	PackedByteArray result = _file_head({ "OsmSchema-V0.6", "DenseNodes" }, bounds);
	REQUIRE(source.restart(OSMElement::KIND_ALL));
	OSMElement element;
	bool more = true;
	while (more) {
		BlockWriter block(p_format);
		while (block.count < p_format.block_size && (more = source.read(element))) {
			block.add(element);
		}
		if (block.count > 0) {
			result.append_array(_file_block("OSMData", _pack(block.get_content(), p_format.packing)));
		}
	}
	REQUIRE(source.get_error() == OK);
	return result;
}

// A shop, a street, a bus stop with a large id, and a forest with a lake in the middle.
static const char *VILLAGE = R"(<osm version="0.6">
	<bounds minlat="-33.1" minlon="-70.1" maxlat="-33.0" maxlon="-70.0"/>
	<node id="1" lat="-33.05" lon="-70.05"/>
	<node id="2" lat="-33.05" lon="-70.0499"/>
	<node id="3" lat="-33.0499" lon="-70.0499"/>
	<node id="4" lat="-33.0499" lon="-70.05"/>
	<node id="14483725366" lat="-33.0512345" lon="-70.0512345"><tag k="highway" v="bus_stop"/><tag k="name" v="Café Zürich"/></node>
	<node id="11" lat="-33.06" lon="-70.06"/>
	<node id="12" lat="-33.06" lon="-70.05"/>
	<node id="13" lat="-33.05" lon="-70.06"/>
	<node id="21" lat="-33.058" lon="-70.058"/>
	<node id="22" lat="-33.058" lon="-70.057"/>
	<node id="23" lat="-33.057" lon="-70.058"/>
	<way id="100"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="4"/><nd ref="1"/><tag k="building" v="yes"/><tag k="name" v="Coop"/></way>
	<way id="101"><nd ref="4"/><nd ref="14483725366"/><nd ref="11"/><tag k="highway" v="residential"/></way>
	<way id="102"><nd ref="11"/><nd ref="12"/><nd ref="13"/></way>
	<way id="103"><nd ref="11"/><nd ref="13"/></way>
	<way id="104"><nd ref="21"/><nd ref="22"/><nd ref="23"/><nd ref="21"/></way>
	<relation id="200">
		<member type="way" ref="102" role="outer"/><member type="way" ref="104" role="inner"/><member type="way" ref="103" role="outer"/><member type="node" ref="1" role="label"/>
		<tag k="type" v="multipolygon"/><tag k="natural" v="wood"/>
	</relation>
</osm>
)";

static String _write_village() {
	return _write("village.osm", String::utf8(VILLAGE).to_utf8_buffer());
}

static Error _read_error(const PackedByteArray &p_bytes) {
	return OSMDeserializer::try_deserialize_from_file(_write("error.osm.pbf", p_bytes))->get_error();
}

// A file with one block of elements.
static PackedByteArray _file(const PackedByteArray &p_blob) {
	PackedByteArray result = _file_head();
	result.append_array(_file_block("OSMData", p_blob));
	return result;
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-2: an .osm.pbf file gives the same map as its .osm file") {
	const String xml_path = _write_village();
	const Ref<DataResult> expected_result = OSMDeserializer::try_deserialize_from_file(xml_path);
	REQUIRE_MESSAGE(expected_result->is_ok(), expected_result->get_error_message());
	const Ref<OpenStreetMap> expected = expected_result->get_value();
	REQUIRE(expected->get_feature_count() == 4);

	Format formats[7];
	formats[1].packing = PACKING_NONE;
	formats[2].packing = PACKING_ZSTD;
	formats[3].dense = false;
	formats[4].block_size = 3;
	formats[5].dense = false;
	formats[5].block_size = 1;
	formats[6].granularity = 50;
	formats[6].latitude_offset = -33000000000;
	formats[6].longitude_offset = 1000000050;
	for (int i = 0; i < 7; i++) {
		// The ending says nothing, the content counts.
		const String path = _write(i % 2 == 0 ? "village.osm.pbf" : "village_packed.osm", _convert(xml_path, formats[i]));
		const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(path);
		REQUIRE_MESSAGE(result->is_ok(), vformat("%d: %s", i, result->get_error_message()));
		CHECK(result->get_warnings().is_empty());
		const Ref<OpenStreetMap> map = result->get_value();
		CHECK(map->get_latitude(Vector2()) == doctest::Approx(-33.05).epsilon(1e-9));
		CHECK(map->get_longitude(Vector2()) == doctest::Approx(-70.05).epsilon(1e-9));
		CHECK(map->get_bounds().position.distance_to(expected->get_bounds().position) < 0.01);
		CHECK(map->get_bounds().size.distance_to(expected->get_bounds().size) < 0.01);
		REQUIRE(map->get_feature_count() == expected->get_feature_count());
		for (int j = 0; j < map->get_feature_count(); j++) {
			CHECK(map->get_feature_id(j) == expected->get_feature_id(j));
			CHECK(map->get_feature_type(j) == expected->get_feature_type(j));
			CHECK(map->get_feature_tags(j) == expected->get_feature_tags(j));
			CHECK(map->get_feature_holes(j).size() == expected->get_feature_holes(j).size());
		}
		const LocalVector<Vector2> &points = map->get_map_data().points;
		const LocalVector<Vector2> &expected_points = expected->get_map_data().points;
		REQUIRE(points.size() == expected_points.size());
		for (uint32_t j = 0; j < points.size(); j++) {
			CHECK(points[j].distance_to(expected_points[j]) < 0.01);
		}
	}
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] An .osm.pbf file can be read again and again, and only what is asked for") {
	Format format;
	format.block_size = 2;
	OSMPBFSource source;
	REQUIRE(source.open(_write("again.osm.pbf", _convert(_write_village(), format))));
	const struct {
		int kinds;
		int count;
	} passes[] = {
		{ OSMElement::KIND_WAY, 5 },
		{ OSMElement::KIND_ALL, 17 },
		{ OSMElement::KIND_NODE, 11 },
		{ OSMElement::KIND_RELATION, 1 },
		{ OSMElement::KIND_WAY, 5 },
		{ OSMElement::KIND_ALL, 17 },
	};
	OSMElement element;
	for (const auto &pass : passes) {
		REQUIRE(source.restart(pass.kinds));
		int count = 0;
		while (source.read(element)) {
			CHECK((element.kind & pass.kinds) != 0);
			count++;
		}
		CHECK(source.get_error() == OK);
		CHECK(count == pass.count);
		CHECK(source.get_position() == source.get_length());
	}

	// A pass that stopped in the middle does not hide the rest of the block.
	REQUIRE(source.restart(OSMElement::KIND_ALL));
	REQUIRE(source.read(element));
	REQUIRE(source.restart(OSMElement::KIND_NODE));
	int count = 0;
	while (source.read(element)) {
		count++;
	}
	CHECK(count == 11);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-3: a square of an .osm.pbf file") {
	Ref<OSMOptions> options;
	options.instantiate();
	options->set_center_latitude(-33.05);
	options->set_center_longitude(-70.05);
	options->set_size(Vector2(100, 100));
	Format format;
	format.block_size = 4;
	const Ref<DataResult> result = OSMDeserializer::try_deserialize_from_file(_write("square.osm.pbf", _convert(_write_village(), format)), options);
	REQUIRE_MESSAGE(result->is_ok(), result->get_error_message());
	const Ref<OpenStreetMap> map = result->get_value();
	// The bus stop is outside, the street reaches into the square, the forest does not.
	REQUIRE(map->get_feature_count() == 2);
	CHECK(map->get_feature_id(0) == "way/100");
	CHECK(map->get_feature_id(1) == "way/101");
	CHECK(map->get_feature_points(1).size() == 3);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-18: a damaged or wrong .osm.pbf file gives one error") {
	ErrorDetector detector;
	const String xml_path = _write_village();
	Format format;
	const PackedByteArray village = _convert(xml_path, format);
	CHECK(_read_error(village) == OK);

	// Cut everywhere behind the first block.
	const int head_size = _file_head({ "OsmSchema-V0.6", "DenseNodes" }, Writer().signed_field(1, -70100000000).signed_field(2, -70000000000).signed_field(3, -33000000000).signed_field(4, -33100000000).bytes).size();
	for (int i = head_size + 1; i < village.size(); i += 5) {
		CHECK_MESSAGE(_read_error(village.slice(0, i)) == ERR_FILE_CORRUPT, i);
	}
	// A wrong byte in the packed part.
	for (int i = village.size() - 40; i < village.size(); i += 3) {
		PackedByteArray bytes = village;
		bytes.write[i] = bytes[i] ^ 0x55;
		CHECK_MESSAGE(_read_error(bytes) == ERR_FILE_CORRUPT, i);
	}
	CHECK(_read_error(_file(Writer().field(2, uint64_t(10)).field(3, PackedByteArray({ 1, 2, 3 })).bytes)) == ERR_FILE_CORRUPT);
	CHECK(_read_error(_file(Writer().field(2, uint64_t(10)).field(7, PackedByteArray({ 1, 2, 3 })).bytes)) == ERR_FILE_CORRUPT);
	// The head of the file is block 1.
	const String broken_path = _write("error.osm.pbf", _file(Writer().field(2, uint64_t(10)).field(3, PackedByteArray({ 1, 2, 3 })).bytes));
	CHECK(OSMDeserializer::try_deserialize_from_file(broken_path)->get_error_message().ends_with(": Block 2 is damaged."));

	// Wrong bytes in a block that is not packed, wherever they are: an error or another map, but no crash.
	format.packing = PACKING_NONE;
	const PackedByteArray plain = _convert(xml_path, format);
	for (int i = head_size; i < plain.size(); i += 3) {
		PackedByteArray bytes = plain;
		bytes.write[i] = 0xff;
		_read_error(bytes);
	}

	// A text that is none, a tag without a text, a list that is too short.
	Writer texts;
	texts.field(1, String()).field(1, PackedByteArray({ 0xff, 0xfe })).field(1, String("highway"));
	const auto read_place = [&texts](const Writer &p_place) {
		return _read_error(_file(_pack(Writer().field(1, texts).field(2, Writer().field(1, p_place)).bytes, PACKING_NONE)));
	};
	const auto make_place = [](uint64_t p_key, uint64_t p_value) {
		return Writer().signed_field(1, 1).field(2, Writer().number(p_key)).field(3, Writer().number(p_value)).signed_field(8, 10).signed_field(9, 10);
	};
	CHECK(read_place(make_place(2, 2)) == OK);
	CHECK(read_place(make_place(2, 1)) == ERR_FILE_CORRUPT);
	CHECK(read_place(make_place(2, 7)) == ERR_FILE_CORRUPT);
	CHECK(read_place(Writer().signed_field(1, 1).field(2, Writer().number(2)).signed_field(8, 10).signed_field(9, 10)) == ERR_FILE_CORRUPT);

	// Larger than the format allows. The sizes are only claimed, so no memory may be taken for them.
	const uint64_t too_large = 32 * 1024 * 1024 + 1;
	CHECK(_read_error(_file(Writer().field(2, too_large).field(3, PackedByteArray({ 1, 2, 3 })).bytes)) == ERR_FILE_CORRUPT);
	PackedByteArray bytes = _file_head();
	const PackedByteArray claimed = Writer().field(1, String("OSMData")).field(3, too_large).bytes;
	bytes.append_array({ 0, 0, 0, uint8_t(claimed.size()) });
	bytes.append_array(claimed);
	CHECK(_read_error(bytes) == ERR_FILE_CORRUPT);
	bytes = _file_head();
	bytes.append_array({ 0, 1, 0, 1 });
	CHECK(_read_error(bytes) == ERR_FILE_CORRUPT);

	// What the engine cannot read.
	CHECK(_read_error(_file(Writer().field(2, uint64_t(10)).field(4, PackedByteArray({ 1, 2, 3 })).bytes)) == ERR_UNAVAILABLE); // LZMA.
	CHECK(_read_error(_file(Writer().field(2, uint64_t(10)).field(6, PackedByteArray({ 1, 2, 3 })).bytes)) == ERR_UNAVAILABLE); // LZ4.
	CHECK(_read_error(_file_head({ "OsmSchema-V0.6", "HistoricalInformation" })) == ERR_UNAVAILABLE);
	CHECK(_read_error(_file_head({ "OsmSchema-V0.6", "SomethingNew" })) == ERR_UNAVAILABLE);

	// Map tiles have the same ending: a layer with a name, plain or packed with gzip.
	CHECK(_read_error(Writer().field(3, Writer().field(15, uint64_t(2)).field(1, String("water"))).bytes) == ERR_FILE_UNRECOGNIZED);
	CHECK(_read_error({ 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00 }) == ERR_FILE_UNRECOGNIZED);

	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[OpenStreetMap][OSMDeserializer] REQ-20: a small .osm.pbf file cannot fill the memory with tags, points or texts") {
	Ref<OSMOptions> options;
	options.instantiate();
	options->set_max_points(10);
	const auto read = [&options](const PackedByteArray &p_content) {
		return OSMDeserializer::try_deserialize_from_file(_write("packed.osm.pbf", _file(_pack(p_content, PACKING_ZLIB))), options);
	};
	Writer texts;
	texts.field(1, String()).field(1, String("highway"));
	Writer ones;
	for (int i = 0; i < 100000; i++) {
		ones.number(1);
	}

	const Writer place = Writer().signed_field(1, 1).field(2, ones).field(3, ones).signed_field(8, 10).signed_field(9, 10);
	Ref<DataResult> result = read(Writer().field(1, texts).field(2, Writer().field(1, place)).bytes);
	CHECK(result->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(result->get_error_message().contains("size"));
	CHECK(result->get_error_message().contains("max_points"));

	const Writer line = Writer().field(1, uint64_t(1)).field(2, Writer().number(1)).field(3, Writer().number(1)).field(8, ones);
	CHECK(read(Writer().field(1, texts).field(2, Writer().field(3, line)).bytes)->get_error() == ERR_OUT_OF_MEMORY);

	// Two million empty texts, 2 bytes each.
	PackedByteArray empty_texts;
	empty_texts.resize(4000000);
	for (int i = 0; i < empty_texts.size(); i += 2) {
		empty_texts.set(i, (1 << 3) | 2);
		empty_texts.set(i + 1, 0);
	}
	CHECK(read(Writer().field(1, empty_texts).bytes)->get_error() == ERR_FILE_CORRUPT);
}

} // namespace TestOSMPBF
