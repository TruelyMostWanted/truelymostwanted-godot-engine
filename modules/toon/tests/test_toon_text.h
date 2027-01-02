/**************************************************************************/
/*  test_toon_text.h                                                      */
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

#include "../toon.h"
#include "../toon_text.h"

#include "core/io/file_access.h"
#include "core/variant/variant_utility.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The cases in the two tables are a part of the test suite of the TOON standard 4.4, https://github.com/toon-format/spec
// (tests/fixtures/decode). MIT License, Copyright (c) 2025-PRESENT Johann Schopplich.

namespace TestTOONText {

struct ValueCase {
	const char *name;
	const char *text;
	const char *value; // As str_to_var() reads it.
};

struct ErrorCase {
	const char *name;
	const char *text;
	int line;
};

// Name, text and value of each case as in tests/fixtures/decode; a number with a point or an exponent is a float here.
static const ValueCase VALUE_CASES[] = {
	{ "parses exponent forms in either case with optional exponent sign", "a: -1E+03\nb: 2.5e2\nc: 3E-02", "{\"a\": -1000.0, \"b\": 250.0, \"c\": 0.03}" },
	{ "parses negative zero as zero", "a: -0\nb: -0.0", "{\"a\": 0, \"b\": 0.0}" },
	{ "parses zero with exponent as number", "value: 0e1", "{\"value\": 0.0}" },
	{ "treats leading-zeros in array as strings", "nums[4]: 05,007,0123,01.5", "{\"nums\": [\"05\", \"007\", \"0123\", \"01.5\"]}" },
	{ "treats bare-fraction, trailing-dot, and leading-plus tokens as strings", "a: .5\nb: 1.\nc: +1", "{\"a\": \".5\", \"b\": \"1.\", \"c\": \"+1\"}" },
	{ "treats Infinity, NaN, and case variants of literals as strings", "a: Infinity\nb: -Infinity\nc: NaN\nd: True\ne: NULL", "{\"a\": \"Infinity\", \"b\": \"-Infinity\", \"c\": \"NaN\", \"d\": \"True\", \"e\": \"NULL\"}" },
	{ "treats hex and underscore-separated tokens as strings", "a: 0x10\nb: 1_000", "{\"a\": \"0x10\", \"b\": \"1_000\"}" },
	{ "parses strings that look like primitives when quoted", "items[4]: x,\"true\",\"42\",\"-3.14\"", "{\"items\": [\"x\", \"true\", \"42\", \"-3.14\"]}" },
	{ "parses quoted key containing escaped quotes and brackets with inline array", "\"has \\\"[2]\\\" in it\"[3]: 3,4,5", "{\"has \\\"[2]\\\" in it\": [3, 4, 5]}" },
	{ "decodes the inline element [] as a string, not an empty array", "a[1]: []", "{\"a\": [\"[]\"]}" },
	{ "closes a quoted token after an escaped backslash", "\"a\\\\\"[2]: \"y\\\\\",z", "{\"a\\\\\": [\"y\\\\\", \"z\"]}" },
	{ "decodes \\uXXXX with mixed-case hex digits", "val: \"a\\u00Abb\"", "{\"val\": \"a\302\253b\"}" },
	{ "parses quoted strings with newline, tab, and carriage return escapes", "[3]: \"line1\\nline2\",\"tab\\there\",\"return\\rcarriage\"", "[\"line1\\nline2\", \"tab\\there\", \"return\\rcarriage\"]" },
	{ "parses string with emoji and spaces", "hello \360\237\221\213 world", "\"hello \360\237\221\213 world\"" },
	{ "parses quoted hash-leading first cell as data, not comment", "items[1]{tag}:\n  \"#a\"", "{\"items\": [{\"tag\": \"#a\"}]}" },
	{ "parses hash after a key-value colon or mid-value as data, not an inline comment", "note: #x\nmsg: hello # world", "{\"note\": \"#x\", \"msg\": \"hello # world\"}" },
	{ "strips comment lines after the header and between tabular rows", "items[2]{id,name}:\n  # leading\n  1,Ada\n  # note\n  2,Bob", "{\"items\": [{\"id\": 1, \"name\": \"Ada\"}, {\"id\": 2, \"name\": \"Bob\"}]}" },
	{ "strips outdented comment inside nested object scope without closing it", "user:\n  id: 1\n# outdented note\n  name: Ada", "{\"user\": {\"id\": 1, \"name\": \"Ada\"}}" },
	{ "parses sibling nested field groups by depth-first cell assignment, with a name repeated across levels", "shipments[1]{id,sender{id,city},receiver{id,city}}:\n  s1,ACME,Berlin,Globex,Oslo", "{\"shipments\": [{\"id\": \"s1\", \"sender\": {\"id\": \"ACME\", \"city\": \"Berlin\"}, \"receiver\": {\"id\": \"Globex\", \"city\": \"Oslo\"}}]}" },
	{ "parses nested field groups with the pipe delimiter", "orders[2|]{id|customer{name|country}|total}:\n  1|Ada|DK|99\n  2|Bob|UK|149", "{\"orders\": [{\"id\": 1, \"customer\": {\"name\": \"Ada\", \"country\": \"DK\"}, \"total\": 99}, {\"id\": 2, \"customer\": {\"name\": \"Bob\", \"country\": \"UK\"}, \"total\": 149}]}" },
	{ "matches braces outside quoted names only when parsing field entries", "items[1]{\"a{b}\",c}:\n  1,2", "{\"items\": [{\"a{b}\": 1, \"c\": 2}]}" },
	{ "parses an unquoted colon after the active delimiter in a tabular row as data", "items[1|]{id|note}:\n  1|a:b", "{\"items\": [{\"id\": 1, \"note\": \"a:b\"}]}" },
	{ "trims spaces around field names", "items[1]{ a , n{x} , b }:\n  1,2,3", "{\"items\": [{\"a\": 1, \"n\": {\"x\": 2}, \"b\": 3}]}" },
	{ "parses list items whose first field is a tabular array, with and without sibling fields", "items[2]:\n  - users[2]{id,name}:\n      1,Ada\n      2,Bob\n    status: active\n  - users[2]{id,name}:\n      3,Cy\n      4,Dee", "{\"items\": [{\"users\": [{\"id\": 1, \"name\": \"Ada\"}, {\"id\": 2, \"name\": \"Bob\"}], \"status\": \"active\"}, {\"users\": [{\"id\": 3, \"name\": \"Cy\"}, {\"id\": 4, \"name\": \"Dee\"}]}]}" },
	{ "parses a list-form array as the first field of a list-item object", "items[1]:\n  - matrix[2]:\n      - [2]: 1,2\n      - [2]: 3,4\n    name: grid", "{\"items\": [{\"matrix\": [[1, 2], [3, 4]], \"name\": \"grid\"}]}" },
	{ "parses root-level array mixing primitive, object, and array of objects in list form", "[3]:\n  - summary\n  - id: 1\n    name: Ada\n  - [2]:\n    - id: 2\n    - status: draft", "[\"summary\", {\"id\": 1, \"name\": \"Ada\"}, [{\"id\": 2}, {\"status\": \"draft\"}]]" },
	{ "parses an empty object as the first field of a list-item object", "items[1]:\n  - a:\n    b: 1", "{\"items\": [{\"a\": {}, \"b\": 1}]}" },
	{ "parses list items shaped like headers without a colon as strings", "a[3]:\n  - [2]\n  - a[2]{x,x}\n  - [1,2,3]", "{\"a\": [\"[2]\", \"a[2]{x,x}\", \"[1,2,3]\"]}" },
	{ "parses a keyless keyed header as a root object", "[2:]{age,city}:\n  alice: 30,Berlin\n  bob: 25,Oslo", "{\"alice\": {\"age\": 30, \"city\": \"Berlin\"}, \"bob\": {\"age\": 25, \"city\": \"Oslo\"}}" },
	{ "parses keyed headers with the pipe and tab delimiters", "pipe[2:|]{host|port}:\n  alpha: a|8080\n  beta: b|9090\ntab[2:\t]{host\tport}:\n  alpha: a\t8080\n  beta: b\t9090", "{\"pipe\": {\"alpha\": {\"host\": \"a\", \"port\": 8080}, \"beta\": {\"host\": \"b\", \"port\": 9090}}, \"tab\": {\"alpha\": {\"host\": \"a\", \"port\": 8080}, \"beta\": {\"host\": \"b\", \"port\": 9090}}}" },
	{ "splits an entry row at its first unquoted colon before delimiter or header parsing", "m[2:]{v}:\n  a,b: 5\n  k[2]: 6", "{\"m\": {\"a,b\": {\"v\": 5}, \"k[2]\": {\"v\": 6}}}" },
	{ "parses a keyed header on a hyphen line", "items[2]:\n  - config[2:]{x}:\n      a: 1\n      b: 2\n    status: ok\n  - status: down", "{\"items\": [{\"config\": {\"a\": {\"x\": 1}, \"b\": {\"x\": 2}}, \"status\": \"ok\"}, {\"status\": \"down\"}]}" },
	{ "accepts a declared entry count of zero", "m[0:]{v}:", "{\"m\": {}}" },
	{ "parses a hyphen-leading line off item depth as a key-value line or a tabular row", "items[1]:\n  - a: 1\n    - y: 2\nrows[1]{a,b}:\n  - y,2", "{\"items\": [{\"a\": 1, \"- y\": 2}], \"rows\": [{\"a\": \"- y\", \"b\": 2}]}" },
	{ "parses keys whose closed mid-token quote span hides a colon or a bracket segment, or precedes one", "a\"b:c\"d: 1\ne\"[1]:\"f: 2\na\"b\"[2]: x,y", "{\"a\\\"b:c\\\"d\": 1, \"e\\\"[1]:\\\"f\": 2, \"a\\\"b\\\"\": [\"x\", \"y\"]}" },
	{ "parses an empty unquoted key as the empty key", ": 1\na:\n  : 2\nitems[1]:\n  - : 3\nm[1:]{v}:\n  : 4", "{\"\": 1, \"a\": {\"\": 2}, \"items\": [{\"\": 3}], \"m\": {\"\": {\"v\": 4}}}" },
	{ "treats a delimiter inside a closed or unclosed mid-token quote span as quoted", "k[2]: a\"b,c\",d\nu[1]: x\"y,z\nv[1]: x\\\"y,z", "{\"k\": [\"a\\\"b,c\\\"\", \"d\"], \"u\": [\"x\\\"y,z\"], \"v\": [\"x\\\\\\\"y,z\"]}" },
	{ "parses a nested tabular header with its own comma delimiter inside a pipe list", "items[1|]:\n  - t[1]{a,b}:\n      1,2", "{\"items\": [{\"t\": [{\"a\": 1, \"b\": 2}]}]}" },
	{ "parses empty tokens as empty string", "items[4]: a,,c,", "{\"items\": [\"a\", \"\", \"c\", \"\"]}" },
	{ "keeps a second carriage return before CRLF as content", "a: x\r\r\nb: 1", "{\"a\": \"x\\r\", \"b\": 1}" },
	{ "accepts blank lines after list, tabular, and keyed scopes end, at root and in a nested object", "items[1]:\n  - a\n\nb: 2\nc:\n  d[1]:\n    - x\n\n  e: 3\nt[1]{a}:\n  1\n\nm[1:]{v}:\n  k: 1\n\nz: 0", "{\"items\": [\"a\"], \"b\": 2, \"c\": {\"d\": [\"x\"], \"e\": 3}, \"t\": [{\"a\": 1}], \"m\": {\"k\": {\"v\": 1}}, \"z\": 0}" },
	{ "accepts correct indentation with custom indentSize (4 spaces with indentSize 4)", "a:\n    b: 1\nl[2]:\n    - b: 1\n        c: 2\n    - 1", "{\"a\": {\"b\": 1}, \"l\": [{\"b\": 1, \"c\": 2}, 1]}" },
};

// Cases that expect an error, with the line of ours.
static const ErrorCase ERROR_CASES[] = {
	{ "throws on tabular row value count mismatch with header field count", "items[2]{id,name}:\n  1,Ada\n  2", 3 },
	{ "throws on invalid escape sequence", "\"a\\b\"", 1 },
	{ "throws on a surrogate pair escape", "val: \"\\ud83d\\ude00\"", 1 },
	{ "throws on characters after a closing quote in an inline array cell", "k[2]: \"a\"x,b", 1 },
	{ "throws on duplicate sibling keys, one of them quoted, in strict mode", "name: Ada\n\"name\": Bob", 2 },
	{ "throws on duplicate entry keys in strict mode", "m[2:]{v}:\n  a: 1\n  a: 2", 3 },
	{ "throws on a list-item first-field header key repeated by a later header", "items[1]:\n  - t[1]{a}:\n      1\n    t[1]: 2", 4 },
	{ "throws on duplicate field names inside a nested field group", "items[0]{n{x,x}}:", 1 },
	{ "throws on a header delimiter mismatch inside a nested field group that row widths do not expose", "items[1|]{a|n{x,y}}:\n  1|2", 1 },
	{ "throws on a header line with an unclosed bracket segment", "a[1:", 1 },
	{ "throws on a length beyond the integer range that wraps to the value count", "a[18446744073709551617]: 1", 1 },
	{ "throws on a key-value line at row depth inside a tabular array", "items[2]{a,b}:\n  1,2\n  c: 3,4", 3 },
	{ "throws on tabular rows at depth +1 under a list-item first-field header", "x[1]:\n  - a[1]{p}:\n    1", 2 },
	{ "throws on a hyphen without a following space at item depth", "items[2]:\n  - a\n  -b", 3 },
	{ "throws on a keyless keyed header as a list item", "items[1]:\n  - [2:]{v}:\n      a: 1\n      b: 2", 2 },
	{ "throws on two primitives at root depth", "hello\nworld", 1 },
	{ "throws on trailing content after a keyed tabular root", "[2:]{v}:\n  a: 1\n  b: 2\njunk: 3", 4 },
	{ "throws on blank line between a nested header and its first row inside a list item", "outer[2]:\n  - inner[1]{a}:\n\n      1\n  - x", 3 },
	{ "throws on a tab-only line, which is not blank", "a: 1\n\t\nb: 2", 2 },
	{ "throws on an over-indented line under a primitive list item", "items[2]:\n  - a\n    b: 1\n  - c", 3 },
	{ "throws on a field line indented under a bare hyphen", "items[1]:\n  -\n    b: 1", 3 },
};

static TOONText::ParseResult parse_text(const String &p_text, bool p_check_counts = true, const String &p_record_name = String()) {
	TOONText::ParseOptions options;
	options.check_counts = p_check_counts;
	options.record_name = p_record_name;
	TOONText::ParseResult result;
	TOONText::parse(p_text, options, result);
	return result;
}

static String repeat_lines(const String &p_line, int p_count, int p_first_depth) {
	String text;
	for (int i = 0; i < p_count; i++) {
		text += String(" ").repeat(p_first_depth + i) + p_line + "\n";
	}
	return text;
}

// The texts of both tables are never seen, a wrong value would only show in a game.
TEST_CASE("[TOONText] Cases of the standard give the right values") {
	for (const ValueCase &value_case : VALUE_CASES) {
		const TOONText::ParseResult result = parse_text(String::utf8(value_case.text));
		CHECK_MESSAGE(result.error == OK, String::utf8(value_case.name), ": ", result.message);
		// As text: this compares the types and the order of the names too.
		const Variant expected = VariantUtilityFunctions::str_to_var(String::utf8(value_case.value));
		CHECK_MESSAGE(VariantUtilityFunctions::var_to_str(result.data) == VariantUtilityFunctions::var_to_str(expected), String::utf8(value_case.name));
	}

	// The whole numbers of 64 bits stay exact, a larger one is rounded with a warning.
	const TOONText::ParseResult numbers = parse_text("[3]: 9223372036854775807,-9223372036854775808,9223372036854775808");
	REQUIRE(numbers.error == OK);
	const Array list = numbers.data;
	CHECK(list[0] == Variant(INT64_MAX));
	CHECK(list[1] == Variant(INT64_MIN));
	CHECK(list[2].get_type() == Variant::FLOAT);
	CHECK(numbers.warning_count == 1);

	// No digit is lost in the first three, as our own writer gives them; the last one is rounded.
	const TOONText::ParseResult large = parse_text("[4]: 100000000000000000000,-150000000000000000000,1000000000000000000000,100000000000000000001");
	REQUIRE(large.error == OK);
	CHECK(Array(large.data)[0] == Variant(1e20));
	CHECK(large.warning_count == 1);
}

TEST_CASE("[TOONText] A broken text gives an error with its line, never a crash") {
	for (const ErrorCase &error_case : ERROR_CASES) {
		const TOONText::ParseResult result = parse_text(String::utf8(error_case.text));
		CHECK_MESSAGE(result.error == ERR_PARSE_ERROR, String::utf8(error_case.name));
		CHECK_MESSAGE(result.line == error_case.line, String::utf8(error_case.name), ": ", result.message);
		CHECK_MESSAGE(result.data.get_type() == Variant::NIL, String::utf8(error_case.name));
	}

	TOONText::ParseResult result = parse_text("# Shop\nitems[4]{id,price}:\n  sword,120\n  bow,80\n  axe,60");
	CHECK(result.message == "The header says 4 rows, but 3 follow.");
	CHECK(result.line == 2);
	result = parse_text("items[1000000000]{id}:\n  1\n  2\n  3");
	CHECK(result.message == "The header says 1000000000 rows, but 3 follow.");
	result = parse_text("\n```toon\nitems[1]: 1\n```");
	CHECK(result.message == "The line is a code fence. Load only the lines between the two fences.");
	CHECK(result.line == 2);
	CHECK(parse_text("a: 1e400").line == 1);

	// Deeper than 512 levels, and more than 32 levels of fields: a few bytes per row would make many Dictionaries.
	CHECK(parse_text(repeat_lines("a:", 511, 0)).error == OK);
	CHECK(parse_text(repeat_lines("a:", 2000, 0)).error == ERR_PARSE_ERROR);
	CHECK(parse_text("[1]:\n" + repeat_lines("- [1]:", 2000, 1)).error == ERR_PARSE_ERROR);
	CHECK(parse_text("[1]" + String("{a").repeat(32) + String("}").repeat(32) + ":\n  1").error == OK);
	result = parse_text("# Deep\n[1]" + String("{a").repeat(33) + String("}").repeat(33) + ":\n  1");
	CHECK(result.message == "More than 32 levels of fields in one table header.");
	CHECK(result.line == 2);
	CHECK(parse_text("[1]" + String("{a").repeat(100000) + ":\n  1").error == ERR_PARSE_ERROR);
}

TEST_CASE("[TOONText] A code fence has the same message wherever it stands") {
	const String fence_message = "The line is a code fence. Load only the lines between the two fences.";
	const String answer = "```toon\nitems[1]{id}:\n  sword\n```";
	TOONText::ParseResult result = parse_text(answer);
	CHECK(result.message == fence_message);
	CHECK(result.line == 1);
	// A sentence with a colon is a valid name, so the fence is the first line that is no TOON.
	result = parse_text("Here is your new list:\n\n" + answer);
	CHECK(result.message == fence_message);
	CHECK(result.line == 3);
	// Without a colon the sentence itself is the mistake.
	result = parse_text("Here is your new list\n\n" + answer);
	CHECK(result.message == "The line has no colon. A name and a colon stand in front of each value.");
	CHECK(result.line == 1);
	// Only the second fence was copied: behind a named list, and behind one without a name.
	for (const String &list : { String("items[1]{id}:\n  sword\n```"), String("[1]{id}:\n  sword\n```") }) {
		result = parse_text(list);
		CHECK(result.message == fence_message);
		CHECK(result.line == 3);
	}
	// With a colon it is a name, as the standard says.
	CHECK(parse_text("a: 1\n```b: 2").error == OK);
}

TEST_CASE("[TOONText] A wrong number of rows that is allowed, and the lines for errors and edits") {
	TOONText::ParseResult result = parse_text("items[10|]{id|price}:\n    sword|120\n    bow|80\ntags[1]: a,b", false);
	REQUIRE(result.error == OK);
	CHECK(Array(Dictionary(result.data)["items"]).size() == 2);
	CHECK(Array(Dictionary(result.data)["tags"]).size() == 2);
	REQUIRE(result.warnings.size() == 2);
	CHECK(result.warnings[0] == "Line 1: The header says 10 rows, but 2 follow.");
	CHECK(result.warnings[1] == "Line 4: The header says 1 value, but 2 follow.");
	CHECK(result.indent_width == 4);
	CHECK(result.separator == U'|');

	const String text = "# Head\nversion: 2\n\n# Units\nunits[2:]{hp}:\n  knight: 40\n  # The fast one.\n  archer: 25\nitems[2]:\n  - id: 1\n    name: Sword\n  - id: 2";
	result = parse_text(text, true, "items");
	REQUIRE(result.error == OK);
	REQUIRE(result.entries.size() == 3);
	CHECK(result.entries[1].key == "units");
	CHECK(result.entries[1].first_line == 5);
	CHECK(result.entries[1].last_line == 8);
	CHECK(result.entries[2].last_line == 12);
	CHECK(result.value_line == 9);
	CHECK(result.record_lines == PackedInt32Array({ 10, 12 }));
	CHECK(parse_text(text).record_lines == PackedInt32Array({ 2, 5, 9 }));
	CHECK(parse_text("items[2]{id}:\n  1\n  # Two\n  2").record_lines == PackedInt32Array({ 2, 4 }));

	// A file that is no UTF-8 names the line.
	const String path = TestUtils::get_temp_path("toon_text_latin.toon");
	const uint8_t bytes[] = { 'a', ':', ' ', '1', '\n', 'b', ':', ' ', 0xE4, '\n' };
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(bytes, std_size(bytes));
	file.unref();
	String file_text;
	CHECK(TOONText::read_file(path, file_text, result) == ERR_PARSE_ERROR);
	CHECK(result.line == 2);
}

} // namespace TestTOONText
