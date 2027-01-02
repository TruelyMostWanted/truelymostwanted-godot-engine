/**************************************************************************/
/*  test_toon_printer.h                                                   */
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

#include "../toon_printer.h"
#include "../toon_text.h"
#include "../toon_writer.h"

#include "core/variant/variant_utility.h"
#include "tests/test_macros.h"

// The cases in the table are a part of the test suite of the TOON standard 4.4, https://github.com/toon-format/spec
// (tests/fixtures/encode). MIT License, Copyright (c) 2025-PRESENT Johann Schopplich.

namespace TestTOONPrinter {

struct PrintCase {
	const char *name;
	const char *value; // As str_to_var() reads it.
	const char *text;
	char separator;
	int indent_width;
};

static const PrintCase PRINT_CASES[] = {
	{ "quotes strings containing delimiters in nested arrays", "{\"pairs\": [[\"a\", \"b\"], [\"c,d\", \"e:f\", \"true\"]]}", "pairs[2]:\n  - [2]: a,b\n  - [3]: \"c,d\",\"e:f\",\"true\"", ',', 2 },
	{ "encodes empty inner arrays", "{\"pairs\": [[], []]}", "pairs[2]:\n  - [0]:\n  - [0]:", ',', 2 },
	{ "encodes root-level array mixing primitive, object, and array of objects in list form", "[\"summary\", {\"id\": 1, \"name\": \"Ada\"}, [{\"id\": 2}, {\"status\": \"draft\"}]]", "[3]:\n  - summary\n  - id: 1\n    name: Ada\n  - [2]:\n    - id: 2\n    - status: draft", ',', 2 },
	{ "uses list form for a tabular-eligible array in list-item position", "{\"a\": [[{\"x\": 1}, {\"x\": 2}]]}", "a[1]:\n  - [2]:\n    - x: 1\n    - x: 2", ',', 2 },
	{ "encodes empty root-level array", "[]", "[]", ',', 2 },
	{ "uses list form for objects with different fields", "{\"items\": [{\"id\": 1, \"name\": \"First\"}, {\"id\": 2, \"name\": \"Second\", \"extra\": true}]}", "items[2]:\n  - id: 1\n    name: First\n  - id: 2\n    name: Second\n    extra: true", ',', 2 },
	{ "uses tabular form for a list-item object's first field, with and without sibling fields", "{\"items\": [{\"users\": [{\"id\": 1, \"name\": \"Ada\"}, {\"id\": 2, \"name\": \"Bob\"}], \"status\": \"active\"}, {\"users\": [{\"id\": 3, \"name\": \"Cy\"}, {\"id\": 4, \"name\": \"Dee\"}]}]}", "items[2]:\n  - users[2]{id,name}:\n      1,Ada\n      2,Bob\n    status: active\n  - users[2]{id,name}:\n      3,Cy\n      4,Dee", ',', 2 },
	{ "places empty arrays on the hyphen line when first and at field depth when later", "{\"items\": [{\"data\": [], \"name\": \"Ada\"}, {\"name\": \"Bob\", \"data\": []}]}", "items[2]:\n  - data: []\n    name: Ada\n  - name: Bob\n    data: []", ',', 2 },
	{ "uses field order from first object for tabular headers", "{\"items\": [{\"a\": 1, \"b\": 2, \"c\": 3}, {\"c\": 30, \"b\": 20, \"a\": 10}]}", "items[2]{a,b,c}:\n  1,2,3\n  10,20,30", ',', 2 },
	{ "uses list form for arrays containing empty objects", "{\"items\": [{}, {}]}", "items[2]:\n  -\n  -", ',', 2 },
	{ "encodes a keyed-eligible object in a tabular column as a nested field group", "{\"a\": [{\"t\": {\"p\": {\"x\": 1}, \"q\": {\"x\": 2}}, \"other\": 9}]}", "a[1]{t{p{x},q{x}},other}:\n  1,2,9", ',', 2 },
	{ "places an empty object first field on the hyphen line", "{\"items\": [{\"a\": {}, \"b\": 1}]}", "items[1]:\n  - a:\n    b: 1", ',', 2 },
	{ "quotes strings that look like literals or numbers in arrays", "{\"items\": [\"x\", \"true\", \"42\", \"-3.14\"]}", "items[4]: x,\"true\",\"42\",\"-3.14\"", ',', 2 },
	{ "encodes null values in tabular form", "{\"items\": [{\"id\": 1, \"value\": null}, {\"id\": 2, \"value\": \"test\"}]}", "items[2]{id,value}:\n  1,null\n  2,test", ',', 2 },
	{ "collapses a uniform nested object column into a nested field group", "{\"orders\": [{\"id\": 1, \"customer\": {\"name\": \"Ada\", \"country\": \"DK\"}, \"total\": 99}, {\"id\": 2, \"customer\": {\"country\": \"UK\", \"name\": \"Bob\"}, \"total\": 149}]}", "orders[2]{id,customer{name,country},total}:\n  1,Ada,DK,99\n  2,Bob,UK,149", ',', 2 },
	{ "falls back to list form when a column mixes null and objects", "{\"orders\": [{\"id\": 1, \"customer\": {\"name\": \"Ada\"}}, {\"id\": 2, \"customer\": null}]}", "orders[2]:\n  - id: 1\n    customer:\n      name: Ada\n  - id: 2\n    customer: null", ',', 2 },
	{ "falls back to list form when a nested column contains an empty object", "{\"items\": [{\"id\": 1, \"meta\": {}}]}", "items[1]:\n  - id: 1\n    meta:", ',', 2 },
	{ "uses the active delimiter inside nested field groups", "{\"orders\": [{\"id\": 1, \"customer\": {\"name\": \"Ada\", \"country\": \"DK\"}, \"total\": 99}, {\"id\": 2, \"customer\": {\"name\": \"Bob\", \"country\": \"UK\"}, \"total\": 149}]}", "orders[2|]{id|customer{name|country}|total}:\n  1|Ada|DK|99\n  2|Bob|UK|149", '|', 2 },
	{ "encodes nested arrays with pipe delimiter", "{\"pairs\": [[\"a\", \"b\"], [\"c\", \"d\"]], \"items\": [{\"k\": [[1, {\"x\": 1}]]}]}", "pairs[2|]:\n  - [2|]: a|b\n  - [2|]: c|d\nitems[1|]:\n  - k[1|]:\n      - [2|]:\n        - 1\n        - x: 1", '|', 2 },
	{ "does not quote commas in tabular values with tab delimiter", "{\"items\": [{\"id\": 1, \"note\": \"a,b\"}, {\"id\": 2, \"note\": \"c,d\"}]}", "items[2\t]{id\tnote}:\n  1\ta,b\n  2\tc,d", '\t', 2 },
	{ "encodes an eligible root object with a keyless keyed header", "{\"alice\": {\"age\": 30, \"city\": \"Berlin\"}, \"bob\": {\"age\": 25, \"city\": \"Oslo\"}}", "[2:]{age,city}:\n  alice: 30,Berlin\n  bob: 25,Oslo", ',', 2 },
	{ "uses the active delimiter in keyed headers and entry-row cells", "{\"servers\": {\"alpha\": {\"host\": \"a.example.com\", \"port\": 8080, \"note\": \"x|y\"}, \"beta\": {\"host\": \"b.example.com\", \"port\": 9090, \"note\": \"p,q\"}}}", "servers[2:|]{host|port|note}:\n  alpha: a.example.com|8080|\"x|y\"\n  beta: b.example.com|9090|p,q", '|', 2 },
	{ "keeps single-entry objects in nested form", "{\"config\": {\"only\": {\"a\": 1, \"b\": 2}}}", "config:\n  only:\n    a: 1\n    b: 2", ',', 2 },
	{ "emits a keyed header on the hyphen line when it is the first field of a list item", "{\"items\": [{\"config\": {\"a\": {\"x\": 1}, \"b\": {\"x\": 2}}, \"status\": \"ok\"}, {\"status\": \"down\"}]}", "items[2]:\n  - config[2:]{x}:\n      a: 1\n      b: 2\n    status: ok\n  - status: down", ',', 2 },
	{ "never encodes an anonymous array element in keyed tabular form", "{\"items\": [{\"a\": {\"x\": 1}, \"b\": {\"x\": 2}}, 5]}", "items[2]:\n  - a:\n      x: 1\n    b:\n      x: 2\n  - 5", ',', 2 },
	{ "encodes an empty root object as an empty document", "{}", "", ',', 2 },
	{ "quotes keys with a leading or interior hyphen", "{\"-lead\": 1, \"a-b\": 2}", "\"-lead\": 1\n\"a-b\": 2", ',', 2 },
	{ "keeps dotted and literal-named keys unquoted", "{\"a.b\": 1, \"true\": 2}", "a.b: 1\ntrue: 2", ',', 2 },
	{ "escapes newline and quotes in keys", "{\"line\\n\": 1, \"he said \\\"hi\\\"\": 2}", "\"line\\n\": 1\n\"he said \\\"hi\\\"\": 2", ',', 2 },
	{ "keeps strings that only resemble numbers or literals, a leading byte-order mark, or DEL unquoted", "{\"a\": \".5\", \"b\": \"NaN\", \"c\": \"True\", \"d\": \"\357\273\277x\", \"e\": \"a\177b\", \"f\": \"\331\244\331\242\"}", "a: .5\nb: NaN\nc: True\nd: \357\273\277x\ne: a\177b\nf: \331\244\331\242", ',', 2 },
	{ "escapes U+0004, U+0008, and U+000C via \\uXXXX and keeps DEL, U+0085, and U+2028 literal in quoted strings", "{\"val\": \"a\\u0004\\b\\fb\", \"sep\": \"a:\177\302\205\342\200\250b\"}", "val: \"a\\u0004\\u0008\\u000cb\"\nsep: \"a:\177\302\205\342\200\250b\"", ',', 2 },
	{ "quotes strings with structural meanings in arrays", "{\"items\": [\"[5\", \"x]\", \"- item\", \"{key\", \"y}\"]}", "items[5]: \"[5\",\"x]\",\"- item\",\"{key\",\"y}\"", ',', 2 },
	{ "encodes negative zero as zero", "-0.0", "0", ',', 2 },
	{ "encodes large integer without exponent notation", "1000000.0", "1000000", ',', 2 },
	{ "encodes floats with their shortest round-trip digits", "[0.3333333333333333, 0.30000000000000004, -1e-06]", "[3]: 0.3333333333333333,0.30000000000000004,-0.000001", ',', 2 },
	{ "indents list-item sibling fields by indentSize", "{\"a\": [{\"b\": 1, \"c\": 2}, 1]}", "a[2]:\n    - b: 1\n        c: 2\n    - 1", ',', 4 },
};

static String print_text(const Variant &p_value, char32_t p_separator = ',', int p_indent_width = 2) {
	TOONPrinter::Printer printer;
	printer.separator = p_separator;
	printer.indent_width = p_indent_width;
	printer.write_value(p_value);
	return printer.text;
}

static Variant read_text(const String &p_text) {
	TOONText::ParseResult result;
	TOONText::parse(p_text, TOONText::ParseOptions(), result);
	CHECK_MESSAGE(result.error == OK, result.message);
	return result.data;
}

// Another program has to read the same values, in the game a wrong text is not seen.
TEST_CASE("[TOONPrinter] Cases of the standard give the right text") {
	for (const PrintCase &print_case : PRINT_CASES) {
		const Variant value = VariantUtilityFunctions::str_to_var(String::utf8(print_case.value));
		CHECK_MESSAGE(print_text(value, print_case.separator, print_case.indent_width) == String::utf8(print_case.text), String::utf8(print_case.name));
	}

	// The borders of the exponent, and the whole numbers of 64 bits.
	CHECK(print_text(Array{ 0.000001, 0.00000095, 1e20, 1e21, -1.5e300, 5.0, 120.25 }) == "[7]: 0.000001,9.5e-7,100000000000000000000,1e+21,-1.5e+300,5,120.25");
	CHECK(print_text(Array{ INT64_MAX, INT64_MIN }) == "[2]: 9223372036854775807,-9223372036854775808");

	// Each text comes back unchanged, in a row, in a field and alone.
	for (const String &text : { String("a, b"), String("a|b"), String("say \"hi\" \\ bye"), String("1\n2\r\n\t3"), String("#ff0000"), String("- x"), String(" x "), String("null"), String("-1e5"), String("[]"), String(), String("```"), String::chr(0xFEFF) + "x" }) {
		for (const char32_t separator : { U',', U'\t', U'|' }) {
			Dictionary record;
			record[text] = text;
			CHECK(read_text(print_text(text, separator)) == Variant(text));
			CHECK(read_text(print_text(record, separator)) == Variant(record));
			CHECK(read_text(print_text(Array{ record, record }, separator)) == Variant(Array{ record, record }));
		}
	}
}

TEST_CASE("[TOONPrinter] Too deep, holding itself or not to be written: an error, never a crash") {
	// 512 levels are written and read again, one more is an error.
	Variant list = Array{ 1 };
	Dictionary record;
	record["a"] = 1;
	for (int i = 1; i < 512; i++) {
		list = Array{ list };
		if (i < 32) {
			Dictionary outer;
			outer["a"] = record;
			record = outer;
		}
	}
	TOONPrinter::Report report;
	CHECK(TOONPrinter::check(list, String(), 1, report));
	CHECK(read_text(print_text(list)) == list);
	CHECK_FALSE(TOONPrinter::check(Array{ list }, String(), 1, report));
	CHECK(TOONPrinter::is_too_deep(Array{ list }, 1));

	// 32 levels of fields are a table, deeper records a list.
	CHECK(print_text(Array{ record }).begins_with("[1]{a{"));
	CHECK(read_text(print_text(Array{ record })) == Variant(Array{ record }));
	Dictionary deeper;
	deeper["a"] = record;
	CHECK(print_text(Array{ deeper }).begins_with("[1]:\n  - a:\n"));
	CHECK(read_text(print_text(Array{ deeper })) == Variant(Array{ deeper }));

	Array loop;
	loop.push_back(loop);
	bool needs_copy = false;
	Ref<TOONOptions> options;
	options.instantiate();
	CHECK(TOONWriter::to_plain(loop, options, needs_copy)->get_error() == ERR_INVALID_DATA);
	loop.clear();

	// The place of each problem.
	Dictionary item;
	item["price"] = Math::INF;
	report = TOONPrinter::Report();
	CHECK(TOONPrinter::check(Array{ 1, Array{ item, Math::NaN } }, "items", 2, report));
	CHECK(report.warning_count == 2);
	REQUIRE(report.warnings.size() == 2);
	CHECK(report.warnings[0] == "\"items[1][0].price\" is infinite, it is saved as null.");
	CHECK(print_text(Array{ item }) == "[1]{price}:\n  null");
	item["7"] = 1;
	item[7] = 1;
	CHECK_FALSE(TOONPrinter::check(item, String(), 1, report));
	CHECK(report.variable == "7");
	const char32_t half[] = { 'a', 0xD83D };
	CHECK_FALSE(TOONPrinter::check(String::utf32_unchecked(Span<char32_t>(half, 2)), String(), 1, report));
}

} // namespace TestTOONPrinter
