/**************************************************************************/
/*  test_bson.h                                                           */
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

#include "../bson_record.h"

#include "core/math/date_time.h"
#include "core/variant/array.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

namespace TestBSON {

// One record with every type Godot has too, written by hand from the standard.
static const char *RECORD_HEX =
		"9a000000" // The size of the record.
		"10736d616c6c00f1ffffff" // small
		"126269670000f2052a01000000" // big
		"016e756d626572000000000000000840" // number
		"0274657874000d000000efbbbfc3a4e282acf09f988000" // text
		"087965730001" // yes
		"0a6e6f6e6500" // none
		"096461746500feffffffffffffff" // date
		"0a6e6f5f6461746500" // no_date
		"0572617700020000000000ff" // raw
		"046c69737400150000001030000100000002310002000000620000" // list
		"03696e6e6572000500000000" // inner
		"00";

static Dictionary _make_record() {
	Dictionary record;
	record["small"] = -15;
	record["big"] = int64_t(5000000000);
	record["number"] = 3.0;
	record["text"] = String::utf8("\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80").insert(0, String::chr(0xFEFF)); // Keeps its byte order mark.
	record["yes"] = true;
	record["none"] = Variant();
	record["date"] = DateTime::from_unix_microseconds(-1001); // Before 1970, cut to 2 milliseconds before.
	record["no_date"] = DateTime();
	record["raw"] = PackedByteArray({ 0, 255 });
	record["list"] = Array{ 1, "b" };
	record["inner"] = Dictionary();
	return record;
}

static PackedByteArray _to_bytes(const String &p_hex) {
	return p_hex.replace(" ", "").hex_decode();
}

// Records inside of each other, `p_levels` of them.
static PackedByteArray _make_nested(int p_levels) {
	PackedByteArray bytes;
	for (int level = p_levels - 1; level > 0; level--) {
		const uint32_t size = 5 + 8 * level;
		bytes.append_array({ uint8_t(size), uint8_t(size >> 8), uint8_t(size >> 16), uint8_t(size >> 24), 0x03, 'a', 0 });
	}
	bytes.append_array({ 5, 0, 0, 0, 0 });
	for (int level = 1; level < p_levels; level++) {
		bytes.push_back(0);
	}
	return bytes;
}

TEST_CASE("[BSON] Every type Godot has too becomes the bytes of the standard and comes back (#3265)") {
	const PackedByteArray expected = _to_bytes(RECORD_HEX);
	BSONRecord::Report report;
	LocalVector<uint8_t> bytes;
	REQUIRE(BSONRecord::write(_make_record(), report, bytes) == OK);
	CHECK(String::hex_encode_buffer(bytes.ptr(), bytes.size()) == String::hex_encode_buffer(expected.ptr(), expected.size()));

	Dictionary back;
	int64_t size = 0;
	REQUIRE(BSONRecord::read(expected.ptr(), expected.size(), report, back, size) == OK);
	CHECK(size == expected.size());
	CHECK(report.get_warnings().is_empty());
	Dictionary loaded = _make_record();
	loaded["date"] = DateTime::from_unix_microseconds(-2000);
	loaded["no_date"] = Variant();
	CHECK(back.size() == loaded.size());
	for (const Variant &key : loaded.get_key_list()) {
		CAPTURE(String(key));
		CHECK(back[key].get_type() == loaded[key].get_type());
		CHECK(back[key] == loaded[key]);
	}
}

TEST_CASE("[BSON] Broken bytes are an error with the record, the byte and the field (#3265)") {
	ErrorDetector errors;
	const struct {
		const char *hex;
		const char *message;
		const char *field;
	} cases[] = {
		{ "FFFFFF7F 10 6100 01000000 00", "Record 3, byte 100: The record claims 2147483647 bytes, 12 are left.", "" },
		{ "FFFFFFFF 00", "Record 3, byte 100: The record claims -1 bytes, it needs 5.", "" },
		{ "0E000000 02 6100 FFFFFF7F 6200 00", "Record 3, byte 107, field \"a\": The text claims 2147483647 bytes, 2 are left.", "a" },
		{ "0E000000 02 6100 00000000 6200 00", "Record 3, byte 107, field \"a\": The text claims 0 bytes, it needs 1.", "a" },
		{ "10000000 02 6100 04000000 62006300 00", "Record 3, byte 112, field \"a\": The text holds the character NUL.", "a" },
		{ "0F000000 02 6100 03000000 C08000 00", "Record 3, byte 111, field \"a\": The text is not valid UTF-8.", "a" },
		{ "0D000000 05 6100 FFFFFF7F 00 00", "Record 3, byte 107, field \"a\": The raw bytes claim 2147483647 bytes, 0 are left.", "a" },
		{ "15000000 03 6100 0D000000 04 6200 20000000 00 00 00", "Record 3, byte 114, field \"a.b\": The record claims 32 bytes, 5 are left.", "a.b" },
		{ "09000000 08 6100 02 00", "Record 3, byte 107, field \"a\": A boolean is 0 or 1, not 2.", "a" },
		{ "08000000 20 6100 00", "Record 3, byte 107, field \"a\": The type 0x20 is not known.", "a" },
		{ "07000000 08 61 00", "Record 3, byte 105: The name of a field has no end.", "" },
	};
	for (const auto &entry : cases) {
		const PackedByteArray bytes = _to_bytes(entry.hex);
		BSONRecord::Report report;
		report.record = 3;
		report.offset = 100;
		Dictionary record;
		int64_t size = 0;
		CHECK(BSONRecord::read(bytes.ptr(), bytes.size(), report, record, size) == ERR_FILE_CORRUPT);
		CHECK(report.message == entry.message);
		CHECK(report.field == entry.field);
	}

	// Cut at every place, and every byte replaced: an error or another value, never a crash or a message in the console.
	const PackedByteArray good = _to_bytes(RECORD_HEX);
	for (int i = 0; i < good.size(); i++) {
		BSONRecord::Report report;
		Dictionary record;
		int64_t size = 0;
		const PackedByteArray cut = good.slice(0, i);
		CHECK(BSONRecord::read(cut.ptr(), cut.size(), report, record, size) == ERR_FILE_CORRUPT);
		for (const uint8_t byte : { 0x00, 0x01, 0x7F, 0x80, 0xFF }) {
			PackedByteArray changed = good;
			changed.set(i, byte);
			BSONRecord::read(changed.ptr(), changed.size(), report, record, size);
		}
	}
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[BSON] Depth, NUL while saving, and a field that stands twice (#3265)") {
	BSONRecord::Report report;
	Dictionary record;
	int64_t size = 0;
	PackedByteArray bytes = _make_nested(BSONRecord::MAX_DEPTH);
	CHECK(BSONRecord::read(bytes.ptr(), bytes.size(), report, record, size) == OK);
	LocalVector<uint8_t> saved;
	CHECK(BSONRecord::write(record, report, saved) == OK);
	CHECK(saved.size() == bytes.size());
	Dictionary outer;
	outer["a"] = record;
	CHECK(BSONRecord::write(outer, report, saved) == ERR_INVALID_DATA);
	bytes = _make_nested(200000);
	CHECK(BSONRecord::read(bytes.ptr(), bytes.size(), report, record, size) == ERR_FILE_CORRUPT);

	String text = "a_b";
	text.set(1, 0);
	Dictionary inner;
	inner["name"] = Array{ text };
	outer["a"] = inner;
	CHECK(BSONRecord::write(outer, report, saved) == ERR_INVALID_DATA);
	CHECK(report.message == "Record 1, field \"a.name[0]\": The character NUL at position 1 cannot be saved.");

	bytes = _to_bytes("13000000 10 6100 01000000 10 6100 02000000 00");
	CHECK(BSONRecord::read(bytes.ptr(), bytes.size(), report, record, size) == OK);
	CHECK(record["a"] == Variant(2));
	REQUIRE(report.get_warnings().size() == 1);
	CHECK(report.get_warnings()[0] == "record 1, byte 11, field \"a\" stands twice, the last one counts");
}

} // namespace TestBSON
