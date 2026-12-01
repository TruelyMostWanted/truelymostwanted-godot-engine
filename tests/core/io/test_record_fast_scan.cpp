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

#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/record_reader.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

// The fast scanners of the record readers (#597) read what the generic readers read: every file is loaded twice, with
// RecordReader::fast_scan on and off, and the tables must be equal (columns, types, cells).
namespace TestRecordFastScan {

static void check_same(const String &p_name, const String &p_text) {
	const String path = TestUtils::get_temp_path(p_name);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	}
	RecordReader::fast_scan = false;
	const Ref<DataTable> generic = DataTable::load_table(path);
	RecordReader::fast_scan = true;
	const Ref<DataTable> fast = DataTable::load_table(path);
	REQUIRE(generic.is_valid() == fast.is_valid());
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

} // namespace TestRecordFastScan
