/**************************************************************************/
/*  test_text_data_file.cpp                                               */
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

TEST_FORCE_LINK(test_text_data_file)

#include "core/config/project_settings.h"
#include "core/core_string_names.h"
#include "core/io/config_file.h"
#include "core/io/csv_format.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/serializer_options.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/object/class_db.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestTextDataFile {

class TextDataEntry : public Resource {
	GDCLASS(TextDataEntry, Resource);

	String title;
	int64_t level = 1;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &TextDataEntry::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &TextDataEntry::get_title);
		ClassDB::bind_method(D_METHOD("set_level", "value"), &TextDataEntry::set_level);
		ClassDB::bind_method(D_METHOD("get_level"), &TextDataEntry::get_level);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "level"), "set_level", "get_level");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_level(int64_t p_value) { level = p_value; }
	int64_t get_level() const { return level; }
};

static void register_text_data_test_types() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(TextDataEntry);
		registered = true;
	}
}

static void write_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

TEST_CASE("[CSV] Rows, cells and columns by index") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("id,name,team\n1,Ann,red\n2,Bob,blue\n3,Cleo,red\n") == OK);
	CHECK(csv->get_header() == PackedStringArray({ "id", "name", "team" }));
	CHECK(csv->get_row_count() == 3);
	CHECK(csv->get_column_count() == 3);
	const int team = csv->find_column("team");
	CHECK(team == 2);
	CHECK(csv->find_column("missing") == -1);
	CHECK(csv->find_rows(team, "red") == PackedInt32Array({ 0, 2 }));
	CHECK(csv->get_column(1) == PackedStringArray({ "Ann", "Bob", "Cleo" }));
	CHECK(csv->get_row(1) == PackedStringArray({ "2", "Bob", "blue" }));
	CHECK(csv->get_row_values(0)["name"] == "Ann");

	csv->set_cell(0, 4, "x"); // Extends the row.
	CHECK(csv->get_row(0).size() == 5);
	CHECK(csv->get_cell(0, 3) == "");
	csv->append_row(PackedStringArray({ "4", "Dan", "blue" }));
	csv->insert_row(0, PackedStringArray({ "0", "Zed", "green" }));
	CHECK(csv->get_cell(0, 1) == "Zed");
	csv->remove_row(0);
	csv->set_row(0, PackedStringArray({ "1", "Ann", "red" }));
	CHECK(csv->get_row_count() == 4);
	CHECK(csv->encode_to_text() == "id,name,team\n1,Ann,red\n2,Bob,blue\n3,Cleo,red\n4,Dan,blue\n");

	// Without headers, every line is a row.
	csv->set_headers(false);
	csv->set_delimiter(";");
	REQUIRE(csv->parse("a;b\n1;2\n") == OK);
	CHECK(csv->get_header().is_empty());
	CHECK(csv->get_row_count() == 2);
	CHECK(csv->encode_to_text() == "a;b\n1;2\n");
}

TEST_CASE("[CSV] Insert and remove columns") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("id,name\n1,Ann\n2\n", true) == OK);
	Array once;
	once.push_back(Array());
	SIGNAL_WATCH(*csv, CoreStringName(changed));

	csv->insert_column(1, "team", "red");
	SIGNAL_CHECK("changed", once);
	CHECK(csv->get_parsed_text().is_empty()); // The kept text is dropped.
	CHECK(csv->get_header() == PackedStringArray({ "id", "team", "name" }));
	CHECK(csv->get_row(0) == PackedStringArray({ "1", "red", "Ann" }));
	CHECK(csv->get_row(1) == PackedStringArray({ "2", "red" })); // A short row gets the value at its column.
	csv->insert_column(3, "note"); // Appended without a value: short rows stay short.
	CHECK(csv->get_header() == PackedStringArray({ "id", "team", "name", "note" }));
	CHECK(csv->get_row(1) == PackedStringArray({ "2", "red" }));
	CHECK(csv->encode_to_text() == "id,team,name,note\n1,red,Ann\n2,red\n");
	csv->insert_column(4); // Appended without a name: the header still counts it.
	CHECK(csv->get_column_count() == 5);
	CHECK(csv->get_header() == PackedStringArray({ "id", "team", "name", "note", "" }));
	csv->remove_column(4);

	SIGNAL_DISCARD("changed");
	csv->remove_column(3);
	SIGNAL_CHECK("changed", once);
	csv->remove_column(0);
	CHECK(csv->get_header() == PackedStringArray({ "team", "name" }));
	CHECK(csv->get_row(0) == PackedStringArray({ "red", "Ann" }));
	CHECK(csv->get_row(1) == PackedStringArray({ "red" }));
	SIGNAL_DISCARD("changed");

	ERR_PRINT_OFF;
	csv->insert_column(3);
	csv->insert_column(-1);
	csv->remove_column(2);
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE("changed"); // Invalid indices change nothing.
	SIGNAL_UNWATCH(*csv, CoreStringName(changed));
	CHECK(csv->get_column_count() == 2);

	// Without a header and without a name, only the rows change.
	csv->set_headers(false);
	REQUIRE(csv->parse("a,b\n") == OK);
	csv->insert_column(0, String(), "x");
	CHECK(csv->get_header().is_empty());
	CHECK(csv->get_row(0) == PackedStringArray({ "x", "a", "b" }));
	// A new, empty CSV gets its header from the names.
	Ref<CSV> created;
	created.instantiate();
	created->insert_column(0, "id");
	created->insert_column(1, "name");
	CHECK(created->get_header() == PackedStringArray({ "id", "name" }));
	CHECK(created->encode_to_text() == "id,name\n");
}

TEST_CASE("[XML] XMLElement view over the stored tree") {
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<items version=\"2\"><item id=\"a\">Sword</item><group><item id=\"b\">Shield</item></group></items>", true) == OK);
	const Ref<XMLElement> root = xml->get_root();
	REQUIRE(root.is_valid());
	CHECK(xml->get_root() == root); // Built once.
	CHECK(root->get_name() == "items");
	CHECK(root->get_attribute("version") == "2");
	CHECK(root->get_attribute("missing", "none") == "none");
	CHECK(root->get_children().size() == 2);
	CHECK(root->get_children_by_name("item").size() == 1);
	const Ref<XMLElement> shield = xml->find_first("group/item");
	REQUIRE(shield.is_valid());
	CHECK(shield->get_text() == "Shield");
	CHECK(xml->find_all("item").size() == 1);
	CHECK(xml->find_first("nothing/here").is_null());

	// Writes go into the tree and drop the kept text.
	shield->set_attribute("id", "c");
	CHECK(xml->get_parsed_text().is_empty());
	Ref<XMLElement> extra;
	extra.instantiate();
	extra->set_name("item");
	extra->set_text("Bow");
	root->add_child(extra);
	CHECK(xml->find_all("item").size() == 2);
	const String text = xml->encode_to_text();
	CHECK(text.contains("id=\"c\""));
	CHECK(text.contains("<item>Bow</item>"));
	root->remove_child(extra);
	CHECK(xml->find_all("item").size() == 1);

	Ref<XML> created;
	created.instantiate();
	const Ref<XMLElement> config = created->create_root("config");
	config->set_attribute("name", "test");
	CHECK(created->encode_to_text().contains("<config name=\"test\""));
}

TEST_CASE("[TextDataFile] Plain files load as format resources") {
	register_text_data_test_types();

	const String csv_path = TestUtils::get_temp_path("text_data_plain.csv");
	write_file(csv_path, "name,level\nAnn,3\n");
	const Ref<CSV> csv = ResourceLoader::load(csv_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(csv.is_valid());
	CHECK(csv->get_cell(0, 1) == "3");
	csv->append_row(PackedStringArray({ "Bob", "4" }));
	REQUIRE(ResourceSaver::save(csv, csv_path) == OK);
	CHECK(FileAccess::get_file_as_string(csv_path) == "name,level\nAnn,3\nBob,4\n");

	const String xml_path = TestUtils::get_temp_path("text_data_plain.xml");
	write_file(xml_path, "<list><entry/></list>");
	CHECK(ResourceLoader::get_resource_type(xml_path) == "XML");
	const Ref<XML> xml = ResourceLoader::load(xml_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(xml.is_valid());
	CHECK(xml->get_root()->get_name() == "list");
	REQUIRE(ResourceSaver::save(xml, xml_path) == OK);
	CHECK_FALSE(FileAccess::get_file_as_string(xml_path).contains("type="));

	// A plain JSON file still loads as JSON.
	const String json_path = TestUtils::get_temp_path("text_data_plain.json");
	write_file(json_path, "{\"a\": 1}");
	CHECK(ResourceLoader::get_resource_type(json_path) == "JSON");
	const Ref<JSON> json = ResourceLoader::load(json_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(json.is_valid());
}

TEST_CASE("[TextDataFile] Type check reads only the head of big files") {
	if (!ClassDB::class_exists("INI")) {
		return; // The module is off.
	}
	register_text_data_test_types();

	// A big plain file: the type comes from the extension, the marker search stops after 4 KB.
	String big = "[data]\n";
	for (int i = 0; i < 20000; i++) {
		big += vformat("key_%d=\"value with $type in the text\"\n", i);
	}
	const String big_path = TestUtils::get_temp_path("text_data_big.ini");
	write_file(big_path, big);
	CHECK(ResourceLoader::get_resource_type(big_path) == "INI");
	const Ref<Resource> ini = ResourceLoader::load(big_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(ini.is_valid());
	CHECK(Dictionary(Dictionary(ini->get("data"))["data"]).size() == 20000);
}

TEST_CASE("[CSV] Blocks of cells for copy, paste and undo") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp,speed\nknight,100,4\narcher,60\n") == OK);

	// Missing cells read as empty, rows past the end are left out.
	const Array block = csv->get_cells(0, 1, 5, 2);
	REQUIRE(block.size() == 2);
	CHECK(PackedStringArray(block[0]) == PackedStringArray({ "100", "4" }));
	CHECK(PackedStringArray(block[1]) == PackedStringArray({ "60", "" }));

	// A pasted tab-separated block overwrites cells and appends rows.
	Ref<CSV> tsv_format;
	tsv_format.instantiate();
	tsv_format->set_delimiter("\t");
	tsv_format->set_headers(false);
	const Array tsv = CSV::parse_string("70\t5\r\n50\t3\r\n", Ref<SerializerOptions>(), tsv_format);
	csv->set_cells(1, 1, tsv);
	CHECK(csv->get_row_count() == 3);
	CHECK(csv->get_row(1) == PackedStringArray({ "archer", "70", "5" }));
	CHECK(csv->get_row(2) == PackedStringArray({ "", "50", "3" }));

	// Writing the old block back and removing the appended row restores the data (the table editor's undo).
	Array old_block;
	old_block.push_back(PackedStringArray({ "60", "" }));
	csv->set_cells(1, 1, old_block);
	csv->remove_row(2);
	CHECK(csv->get_cell(1, 1) == "60");
	CHECK(csv->get_row_count() == 2);

	ERR_PRINT_OFF;
	csv->set_cells(5, 0, tsv);
	ERR_PRINT_ON;
	CHECK(csv->get_row_count() == 2);
}

TEST_CASE("[CSV] Cells wider than the header survive a text round trip") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("name,hp\nknight,100\n") == OK);
	Array block;
	block.push_back(PackedStringArray({ "90", "4", "fast" }));
	csv->set_cells(0, 1, block);

	// The text gets unnamed header columns, so parsing it again keeps every cell.
	const String text = csv->encode_to_text();
	CHECK(text == "name,hp,,\nknight,90,4,fast\n");
	REQUIRE(csv->parse(text) == OK);
	CHECK(csv->get_row(0) == PackedStringArray({ "knight", "90", "4", "fast" }));
}

} // namespace TestTextDataFile
