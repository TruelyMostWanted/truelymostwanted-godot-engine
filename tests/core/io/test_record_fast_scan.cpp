/**************************************************************************/
/*  test_record_fast_scan.cpp                                             */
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

TEST_FORCE_LINK(test_record_fast_scan)

#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/record_reader.h"
#include "core/io/xml_reader.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/yaml_records.h"
#endif
#ifdef MODULE_TOML_ENABLED
#include "modules/toml/toml_records.h"
#endif

// The fast scanners of the record readers (#597) read what the generic readers read: every file is loaded twice, with
// RecordReader::fast_scan on and off, and the tables must be equal (columns, types, cells).
namespace TestRecordFastScan {

// `p_valid`: the file must load (the case does not pass by failing the same way in both modes).
static void check_same(const String &p_name, const String &p_text, bool p_valid = false) {
	const String path = TestUtils::get_temp_path(p_name);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	}
	if (!p_valid) {
		ERR_PRINT_OFF;
	}
	RecordReader::fast_scan = false;
	const Ref<DataTable> generic = DataTable::load_table(path);
	RecordReader::fast_scan = true;
	const Ref<DataTable> fast = DataTable::load_table(path);
	ERR_PRINT_ON;
	REQUIRE(generic.is_valid() == fast.is_valid());
	if (p_valid) {
		CHECK_MESSAGE(generic.is_valid(), p_name);
	}
	if (generic.is_valid()) {
		CHECK_MESSAGE(fast->get_row_count() == generic->get_row_count(), p_name);
		REQUIRE(fast->get_column_count() == generic->get_column_count());
		for (int c = 0; c < generic->get_column_count(); c++) {
			CHECK_MESSAGE(fast->get_column_name(c) == generic->get_column_name(c), p_name);
			CHECK_MESSAGE(fast->get_column_type(c) == generic->get_column_type(c), vformat("%s column %d", p_name, c));
			for (int r = 0; r < generic->get_row_count(); r++) {
				const Variant a = fast->get_cell(r, c);
				const Variant b = generic->get_cell(r, c);
				CHECK_MESSAGE(a.get_type() == b.get_type(), vformat("%s cell %d,%d: %s vs %s", p_name, r, c, a, b));
				CHECK_MESSAGE(a == b, vformat("%s cell %d,%d: %s vs %s", p_name, r, c, a, b));
				if (a.get_type() == Variant::FLOAT && b.get_type() == Variant::FLOAT) {
					const double x = a;
					const double y = b;
					CHECK_MESSAGE(memcmp(&x, &y, sizeof(double)) == 0, vformat("%s cell %d,%d bits: %s vs %s", p_name, r, c, a, b)); // -0.0 and the last digit.
				}
			}
		}
	}
	DirAccess::remove_absolute(path);
}

static Ref<DataTable> make_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->set_row_name("Item");
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Price", Variant::FLOAT);
	table->add_column("Flag", Variant::BOOL);
	table->add_column("Text", Variant::STRING);
	for (int i = 0; i < p_rows; i++) {
		table->add_row(Dictionary{
				{ "Id", i - 3 },
				{ "Name", vformat("Item %d, \"quoted\" and 'single'", i) },
				{ "Price", i * 0.37 - 5.1 },
				{ "Flag", (i % 2) == 0 },
				{ "Text", i % 7 == 0 ? String::utf8("line\nbreak, comma \\ backslash \xc3\xa9 \xf0\x9f\x98\x80") : String("plain") } });
	}
	return table;
}

TEST_CASE("[RecordReader][FastScan] Written tables read the same through the fast and the generic readers") {
	// 3000 rows are far more than one read window (64 KiB) in every format: records meet the window end.
	const Ref<DataTable> table = make_table(3000);
	Vector<String> extensions = { "csv", "json", "ini", "xml" };
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
	for (const String &extension : extensions) {
		const String path = TestUtils::get_temp_path("fast_scan_table." + extension);
		REQUIRE(table->save(path) == OK);
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
		const String text = file->get_as_text();
		file.unref();
		DirAccess::remove_absolute(path);
		check_same("fast_scan_written." + extension, text);
	}
}

TEST_CASE("[RecordReader][FastScan] Shapes the generic readers handle are the same through the fast readers") {
	check_same("fast_scan_a.json", "[{\"a\":1,\"b\":\"x\\\"y\\\\z\\n\\u00e9\\ud83d\\ude00\",\"c\":true,\"d\":null,\"e\":-2.5e3,\"f\":12345678901234567890},{\"a\":2,\"b\":\"\",\"c\":false}]");
	check_same("fast_scan_b.json", "[\r\n  {\"a\": 1, \"n\": {\"x\": 1}},\r\n  {\"a\": 2, \"n\": [1, 2]}\r\n]\r\n");
	check_same("fast_scan_c.json", "{\"Items\":[{\"a\":1.5,\"b\":\"x\"},{\"a\":2,\"b\":\"y\"}]}");
	check_same("fast_scan_d.csv", "a,b,c\r\n1,\"x,y\",3.5\r\n2,\"he said \"\"hi\"\"\",\r\n3,\"multi\nline\",x");
	check_same("fast_scan_e.csv", "a,b\n1,\"ab\"cd\n2,\n\n3,end\n");
	check_same("fast_scan_f.ini", "[Items.0]\nId=1\nName=\"a \\\"b\\\"\"\nPrice=1.5\nOk=true\nN=null\nW=word\nV=Vector2(1, 2)\nE=\n; comment\n\n[Items.1]\nId=2\nName=x\n\n");
	check_same("fast_scan_g.xml", "<?xml version=\"1.0\"?>\n<Items>\n <Item><Id>1</Id><Name>a &amp; b &lt;</Name><E></E><F/></Item>\n <Item><Id>2</Id><Name>  sp  </Name><N a=\"1\">x</N></Item>\n<Item><Id>3</Id><Name><![CDATA[x]]></Name></Item></Items>");
	check_same("fast_scan_h.xml", "<Items><Item><Id>1</Id><Max_x0020_HP>5</Max_x0020_HP></Item><Item><Id>2</Id><Max_x0020_HP>&#65;</Max_x0020_HP></Item></Items>");
#ifdef MODULE_YAML_ENABLED
	check_same("fast_scan_i.yaml", "Items:\n  - Id: 1\n    Name: plain text, \"q\"\n    P: 1.5\n    B: true\n    S: 'it''s'\n    D: \"a \\\"b\\\"\"\n    N: null\n    Y: yes\n    O: 007\n    T: x # comment\n  - Id: 2\n    Name: x\n");
#endif
#ifdef MODULE_TOML_ENABLED
	check_same("fast_scan_j.toml", "[[Items]]\nId = 1\nName = \"a \\\"b\\\" \\u00e9\"\nP = 1.5\nB = true\nL = 'lit'\nE = 1e3\nT = 1979-05-27\n\n[[Items]]\nId = 2\nName = \"x\"  # c\n");
#endif
}

static Vector<String> all_extensions() {
	Vector<String> extensions = { "csv", "json", "ini", "xml" };
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
	return extensions;
}

static String field_value(int p_row, int p_field, int p_length) {
	String text = vformat("r%d_f%d_", p_row, p_field);
	text += String("lorem ipsum ").repeat(p_length / 12 + 1);
	return text.substr(0, MAX(p_length - 1, 1)) + "z";
}

static String join_lines(const Vector<String> &p_lines, const String &p_eol, bool p_final_eol) {
	String text;
	for (int i = 0; i < p_lines.size(); i++) {
		text += p_lines[i];
		if (i < p_lines.size() - 1 || p_final_eol) {
			text += p_eol;
		}
	}
	return text;
}

// A table file of `p_rows` records with the fields Id, Fl and `p_fields` text fields of `p_length` bytes, in the format of `p_extension`.
static String build_records(const String &p_extension, const String &p_table, const String &p_key, int p_rows, int p_fields, int p_length, const String &p_eol, bool p_final_eol) {
	Vector<String> lines;
	if (p_extension == "csv") {
		String header = "Id,Fl";
		for (int f = 0; f < p_fields; f++) {
			header += "," + p_key + itos(f);
		}
		lines.push_back(header);
	} else if (p_extension == "json") {
		lines.push_back("[");
	} else if (p_extension == "xml") {
		lines.push_back("<" + p_table + ">");
	} else if (p_extension == "yaml") {
		lines.push_back(p_table + ":");
	}
	for (int r = 0; r < p_rows; r++) {
		const String id = itos(r);
		const String fl = String::num(r * 0.5 + 0.25);
		const bool last = r == p_rows - 1;
		if (p_extension == "csv") {
			String row = id + "," + fl;
			for (int f = 0; f < p_fields; f++) {
				row += "," + field_value(r, f, p_length);
			}
			lines.push_back(row);
		} else if (p_extension == "json") {
			String row = "{\"Id\":" + id + ",\"Fl\":" + fl;
			for (int f = 0; f < p_fields; f++) {
				row += ",\"" + p_key + itos(f) + "\":\"" + field_value(r, f, p_length) + "\"";
			}
			lines.push_back(row + (last ? "}" : "},"));
		} else if (p_extension == "ini") {
			lines.push_back("[" + p_table + "." + id + "]");
			lines.push_back("Id=" + id);
			lines.push_back("Fl=" + fl);
			for (int f = 0; f < p_fields; f++) {
				lines.push_back(p_key + itos(f) + "=" + field_value(r, f, p_length));
			}
			if (!last) {
				lines.push_back("");
			}
		} else if (p_extension == "xml") {
			String row = "<Item><Id>" + id + "</Id><Fl>" + fl + "</Fl>";
			for (int f = 0; f < p_fields; f++) {
				row += "<" + p_key + itos(f) + ">" + field_value(r, f, p_length) + "</" + p_key + itos(f) + ">";
			}
			lines.push_back(row + "</Item>");
		} else if (p_extension == "yaml") {
			lines.push_back("  - Id: " + id);
			lines.push_back("    Fl: " + fl);
			for (int f = 0; f < p_fields; f++) {
				lines.push_back("    " + p_key + itos(f) + ": " + field_value(r, f, p_length));
			}
		} else { // toml
			lines.push_back("[[" + p_table + "]]");
			lines.push_back("Id = " + id);
			lines.push_back("Fl = " + fl);
			for (int f = 0; f < p_fields; f++) {
				lines.push_back(p_key + itos(f) + " = \"" + field_value(r, f, p_length) + "\"");
			}
			if (!last) {
				lines.push_back("");
			}
		}
	}
	if (p_extension == "json") {
		lines.push_back("]");
	} else if (p_extension == "xml") {
		lines.push_back("</" + p_table + ">");
	}
	// JSON and XML end with their closing bracket: "no final newline" means it follows the last record at once.
	if (!p_final_eol && (p_extension == "json" || p_extension == "xml")) {
		const String last = lines[lines.size() - 1];
		lines.resize(lines.size() - 1);
		lines.set(lines.size() - 1, lines[lines.size() - 1] + last);
	}
	return join_lines(lines, p_eol, p_final_eol);
}

TEST_CASE("[RecordReader][FastScan] Line ends, the last record without a newline, records longer than the lookahead and the chunk") {
	int counter = 0;
	for (const String &extension : all_extensions()) {
		INFO(extension);
		for (const String &eol : { String("\n"), String("\r\n") }) {
			for (int final_eol = 0; final_eol < 2; final_eol++) {
				check_same(vformat("fast_scan_eol_%d.%s", counter++, extension), build_records(extension, "Items", "f", 4, 2, 40, eol, final_eol != 0), true);
			}
			// 5000 bytes: more than the 4096 lookahead; 70000 and 200000: more than one 64 KiB chunk, the window doubles and shifts.
			check_same(vformat("fast_scan_big_%d.%s", counter++, extension), build_records(extension, "Items", "f", 3, 1, 5000, eol, false), true);
			check_same(vformat("fast_scan_big_%d.%s", counter++, extension), build_records(extension, "Items", "f", 3, 1, 70000, eol, true), true);
			check_same(vformat("fast_scan_big_%d.%s", counter++, extension), build_records(extension, "Items", "f", 2, 1, 200000, eol, false), true);
			// Many fields of one record: the record is larger than the chunk but every line is short.
			check_same(vformat("fast_scan_wide_%d.%s", counter++, extension), build_records(extension, "Items", "f", 3, 800, 100, eol, true), true);
		}
	}
}

TEST_CASE("[RecordReader][FastScan] UTF-8 byte order mark") {
	int counter = 0;
	const String bom = String::chr(0xFEFF);
	for (const String &extension : all_extensions()) {
		INFO(extension);
		check_same(vformat("fast_scan_bom_%d.%s", counter++, extension), bom + build_records(extension, "Items", "f", 4, 2, 40, "\n", true), true);
		check_same(vformat("fast_scan_bom_%d.%s", counter++, extension), bom + build_records(extension, "Items", "f", 3, 1, 70000, "\r\n", false), true);
	}
}

TEST_CASE("[RecordReader][FastScan] Non-ASCII table, section and field names") {
	int counter = 0;
	const String table = String("It") + String::chr(0xe9) + "ms";
	const String key = "f" + String::chr(0xfc) + String::chr(0x4e2d);
	for (const String &extension : all_extensions()) {
		INFO(extension);
		if (extension == "toml") {
			continue; // Bare TOML keys are ASCII only (quoted keys: next case).
		}
		check_same(vformat("fast_scan_utf8_%d.%s", counter++, extension), build_records(extension, table, key, 4, 3, 30, "\n", true), true);
		check_same(vformat("fast_scan_utf8_%d.%s", counter++, extension), build_records(extension, table, key, 3, 2, 70000, "\r\n", false), true);
	}
}

// One value in every format as the text the file holds, in two records.
static String build_value(const String &p_extension, const String &p_value) {
	Vector<String> lines;
	if (p_extension == "csv") {
		lines = { "v", p_value, p_value };
	} else if (p_extension == "json") {
		lines = { "[{\"v\":" + p_value + "},", "{\"v\":" + p_value + "}]" };
	} else if (p_extension == "ini") {
		lines = { "[Items.0]", "v=" + p_value, "", "[Items.1]", "v=" + p_value };
	} else if (p_extension == "xml") {
		lines = { "<Items><Item><v>" + p_value + "</v></Item>", "<Item><v>" + p_value + "</v></Item></Items>" };
	} else if (p_extension == "yaml") {
		lines = { "Items:", "  - v: " + p_value, "  - v: " + p_value };
	} else {
		lines = { "[[Items]]", "v = " + p_value, "", "[[Items]]", "v = " + p_value };
	}
	return join_lines(lines, "\n", true);
}

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[RecordReader][FastScan] TOML quoted non-ASCII keys") {
	const String a = "\"f" + String::chr(0xfc) + "\"";
	const String b = "\"" + String::chr(0x4e2d) + "\"";
	check_same("fast_scan_utf8_quoted.toml", "[[Items]]\nId = 1\n" + a + " = \"a\"\n" + b + " = 2.5\n\n[[Items]]\nId = 2\n" + a + " = \"b\"\n", true);
}
#endif

TEST_CASE("[RecordReader][FastScan] Numbers: the exact fast path and the cases it leaves to the generic parser") {
	// Up to 15 digits and exponents up to 22 are parsed by the scanner; the rest is read by the generic parser.
	const char *numbers[] = {
		"0.1", "0.30000000000000004", "1e22", "1e23", "1e-22", "1e-23", "1E5", "1.5E+3", "-2.5e-3", "-0.0", "0.0", "5e-324",
		"1.7976931348623157e308", "123456789012345", "1234567890123456", "123456789.123456", "999999999999999.9", "12345678901234567890",
		"0.000001", "1.50", "100", "-7", "007", "1e0", "4.35", "0.1e1"
	};
	int counter = 0;
	for (const String &extension : all_extensions()) {
		INFO(extension);
		for (const char *number : numbers) {
			// Not every format takes every spelling (YAML 1e5, XML and CSV text): both modes must agree, valid or not.
			check_same(vformat("fast_scan_num_%d.%s", counter++, extension), build_value(extension, number), false);
		}
	}
	// The text of float cells in CSV is kept: the scanner and the generic reader keep the same text.
	check_same("fast_scan_float_text.csv", "a,b,c,d,e\n1.50,1e3,0.10, 1,2.0\n2.0,0.5,3,4,1.0e0\n-0.0,1E5,+1.5,.5,5.\n", true);
	// JSON numbers with a fraction or an exponent are floats, with spaces, signs and in a row.
	check_same("fast_scan_json_numbers.json", "[{\"a\": 1, \"b\": -1.5, \"c\" : 2e3 ,\"d\":0.1,\"e\":1E-2},{\"a\":-0,\"b\":0.0,\"c\":-0.0,\"d\":123456789012345.5,\"e\":1.5e+300}]", true);
}

TEST_CASE("[RecordReader][FastScan] Values the scanners leave to the generic parser") {
	check_same("fast_scan_generic_a.ini", "[Items.0]\nId=1\nQ=\"a\" b\nV=Vector2(1, 2)\nW=  spaced out  \nE=\n\n[Items.1]\nId=2\nQ=\"c\"\nV=[1, 2]\n", true);
#ifdef MODULE_YAML_ENABLED
	check_same("fast_scan_generic_b.yaml", "Items:\n  - Id: 1\n    E: 1e5\n    Y: yes\n    Q: 'it''s'\n    C: x # c\n    N: ~\n    L: [1, 2]\n  - Id: 2\n    E: 2.5\n    Y: no\n", true);
#endif
#ifdef MODULE_TOML_ENABLED
	check_same("fast_scan_generic_c.toml", "[[Items]]\nId = 1\nM = \"\"\"\nline1\nline2\"\"\"\na.b = 5\nD = 1979-05-27T07:32:00Z\nA = [1, 2,\n  3]\n\n[[Items]]\nId = 2\nM = 'x'\n", true);
#endif
}

// What a reader returns for a file: the error, its line and message, and the records read before it.
struct ReadResult {
	Error open_error = OK;
	int records = 0;
	Error error = OK;
	int line = 0;
	String message;
};

template <typename T>
static ReadResult read_with(const String &p_text) {
	Ref<T> reader;
	reader.instantiate();
	ReadResult result;
	result.open_error = reader->open_bytes(p_text.to_utf8_buffer(), Ref<SerializerOptions>());
	while (result.open_error == OK && !reader->is_eof() && result.records < 100000) {
		if (reader->read_record().is_empty() && reader->get_error() != OK) {
			break;
		}
		result.records++;
	}
	result.error = reader->get_error();
	result.line = reader->get_error_line();
	result.message = reader->get_error_message();
	return result;
}

static ReadResult read_text(const String &p_extension, const String &p_text) {
	if (p_extension == "csv") {
		return read_with<CSVRecordReader>(p_text);
	} else if (p_extension == "json") {
		return read_with<JSONRecordReader>(p_text);
	} else if (p_extension == "ini") {
		return read_with<INIRecordReader>(p_text);
	} else if (p_extension == "xml") {
		return read_with<XMLRecordReader>(p_text);
	}
#ifdef MODULE_YAML_ENABLED
	if (p_extension == "yaml") {
		return read_with<YAMLRecordReader>(p_text);
	}
#endif
#ifdef MODULE_TOML_ENABLED
	if (p_extension == "toml") {
		return read_with<TOMLRecordReader>(p_text);
	}
#endif
	return ReadResult();
}

// The file fails (`p_must_fail`) or loads the same way in both modes: same error code, line and message, same records before it.
static void check_same_error(const String &p_extension, const String &p_text, bool p_must_fail = true) {
	INFO(vformat("%s: %s", p_extension, p_text));
	ERR_PRINT_OFF;
	RecordReader::fast_scan = false;
	const ReadResult generic = read_text(p_extension, p_text);
	RecordReader::fast_scan = true;
	const ReadResult fast = read_text(p_extension, p_text);
	ERR_PRINT_ON;
	if (p_must_fail) {
		const bool failed = generic.open_error != OK || generic.error != OK;
		CHECK_MESSAGE(failed, "the generic reader fails");
	}
	CHECK(fast.open_error == generic.open_error);
	CHECK(fast.records == generic.records);
	CHECK(fast.error == generic.error);
	CHECK(fast.line == generic.line);
	CHECK(fast.message == generic.message);
}

TEST_CASE("[RecordReader][FastScan] Malformed files fail the same way, with the same line") {
	// Numbers: the scanner must not read `1-2` as 1 or `-` as 0.
	for (const String &number : { String("1-2"), String("1.2.3"), String("-"), String("1e"), String("1e+"), String("--1"), String("1+2"), String("12345678901234567890-") }) {
		check_same_error("json", "[{\"a\":" + number + "},{\"a\":2}]");
		check_same_error("json", "[{\"a\":1},\n{\"a\":" + number + ",\"b\":3}]");
	}
	// JSON.parse() takes these, so the scanner must hand them over (same value in both modes).
	check_same_error("json", "[{\"a\":1.e5},{\"a\":-.5}]", false);
	check_same_error("json", "[{\"a\":1},{\"a\":2,]");
	check_same_error("json", "[{\"a\":1},{\"a\":\"unclosed}]");
	check_same_error("json", "[{\"a\":1},{\"a\":");
	check_same_error("json", "[{\"a\":1},{\"a\":2}");
	check_same_error("json", "[{\"a\":trux},{\"a\":2}]");
	check_same_error("csv", "a,b\n1,2\n3,\"unclosed\n");
	check_same_error("csv", "a,b\n1,\"x\"y\n2,3\n", false);
	check_same_error("ini", "[Items.0]\nId=1\n[Items.1\nId=2\n");
	check_same_error("ini", "[Items.0]\nId=1\nbroken line\n[Items.1]\nId=2\n", false);
	check_same_error("ini", "[Items.0]\nId=1\nName=\"unclosed\n[Items.1]\nId=2\n", false);
	check_same_error("xml", "<Items><Item><a>1</a></Item><Item><a>2</a>");
	check_same_error("xml", "<Items><Item><a>1</a></Item><Item><a>2</b></Item></Items>", false);
	check_same_error("xml", "<Items><Item><a>1</a></Item><Item><a>2</a></Item>");
#ifdef MODULE_YAML_ENABLED
	check_same_error("yaml", "Items:\n  - a: 1\n  - a: [2\n");
	check_same_error("yaml", "Items:\n  - a: 1\n  - a: \"unclosed\n");
	check_same_error("yaml", "Items:\n  - a: 1\n  - a 2\n", false);
#endif
#ifdef MODULE_TOML_ENABLED
	check_same_error("toml", "[[Items]]\na = 1\n\n[[Items]]\na = = 2\n");
	check_same_error("toml", "[[Items]]\na = 1\n\n[[Items]]\na = \"unclosed\n");
	check_same_error("toml", "[[Items]]\na = 1\n\n[[Items]]\na 2\n", false);
#endif
}

} // namespace TestRecordFastScan
