/**************************************************************************/
/*  test_editor_data_table.cpp                                            */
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

TEST_FORCE_LINK(test_editor_data_table)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_file_table.h"
#include "tests/test_utils.h"

namespace TestEditorDataTable {

typedef DataFileTable::Location Location;

static Ref<DataFileTable> open_table(const Ref<Resource> &p_resource, int p_index = 0) {
	const Vector<Location> locations = DataFileTable::find_tables(p_resource);
	CHECK(p_index < locations.size());
	return p_index < locations.size() ? DataFileTable::create_for(p_resource, locations[p_index]) : Ref<DataFileTable>();
}

TEST_CASE("[EditorDataTable] Records of JSON") {
	const String text = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\" }\n]\n";
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].kind == StringName("records"));
	CHECK(locations[0].key.get_type() == Variant::NIL);
	CHECK(locations[0].row_count == 2);
	CHECK(DataFileTable::can_open_automatically(json));

	// Mapping: the union of the keys, typed when all values agree; a missing key is an absent cell.
	Ref<DataFileTable> table = DataFileTable::create_for(json, locations[0]);
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == StringName("name"));
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_column_type(1) == Variant::INT); // Whole JSON numbers.
	CHECK(table->get_cell(0, 0) == Variant("knight"));
	CHECK(table->get_cell(0, 1) == Variant(100));
	CHECK_FALSE(table->has_cell(1, 1));
	// Untouched: the file keeps its text.
	CHECK(json->get_parsed_text() == text);

	// Round trip: every edit lands in the resource.
	const Variant snapshot = table->get_undo_snapshot();
	CHECK(snapshot == Variant(text));
	table->get_table()->set_cell(1, 1, 80);
	table->flush();
	CHECK(double(Dictionary(Array(json->get_data())[1])["hp"]) == 80.0);
	table->get_table()->add_row(Dictionary{ { "name", "mage" } });
	table->flush();
	CHECK(Array(json->get_data()).size() == 3);
	table->get_table()->rename_column(1, "health");
	table->flush();
	CHECK(Dictionary(Array(json->get_data())[0]).has("health"));
	CHECK(Dictionary(Array(json->get_data())[0]).keys()[1] == Variant("health")); // In its place.
	table->get_table()->erase_cell(2, 0);
	table->flush();
	CHECK(Dictionary(Array(json->get_data())[2]).is_empty());

	// Snapshot undo: the text byte for byte.
	CHECK(table->restore_undo_snapshot(snapshot));
	CHECK(json->get_parsed_text() == text);
	CHECK(table->get_row_count() == 2);
	CHECK(table->find_column("hp") == 1);

	// Reload after `changed`.
	REQUIRE(json->parse(R"({"version": 2, "units": [{"id": 1}, {"id": 2}]})", true) == OK);
	json->emit_changed();
	CHECK(table->get_column_count() == 0); // The table was at the root.
	table = open_table(json);
	CHECK(table->get_location().key == Variant("units"));
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_row_count() == 2);
}

TEST_CASE("[EditorDataTable] CSV") {
	const String text = "id,name\n1,Knight\n2\n";
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse(text, true) == OK);
	Ref<DataTableSchema> schema;
	schema.instantiate();
	Ref<DataTableColumn> id_field;
	id_field.instantiate();
	id_field->set_column_name("id");
	id_field->set_value_type(Variant::INT);
	schema->add_column(id_field);

	Ref<DataFileTable> table = open_table(csv);
	CHECK(table->get_column_type(0) == Variant::STRING);
	// The types of the hint schema; the schema itself is not taken.
	table->set_hint_schema(schema);
	CHECK(table->get_table()->get_schema() != schema);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_cell(1, 0) == Variant(2));
	CHECK(table->get_cell(0, 1) == Variant("Knight"));
	CHECK_FALSE(table->has_cell(1, 1)); // Past the end of a short row.
	CHECK(csv->get_parsed_text() == text);
	CHECK(table->get_undo_snapshot().get_type() == Variant::NIL); // Undone with inverse operations.

	// The inverse of setting an absent cell erases it: the short row is as before, byte for byte.
	const String encoded = csv->encode_to_text();
	table->get_table()->set_cell(1, 1, "Archer");
	table->flush();
	CHECK(csv->get_row(1).size() == 2);
	table->get_table()->erase_cell(1, 1);
	table->flush();
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(csv->get_row(1) == PackedStringArray({ "2" }));
	CHECK(csv->encode_to_text() == encoded);

	table->get_table()->set_cell(1, 1, "Archer");

	table->flush();
	CHECK(csv->get_cell(1, 1) == "Archer");
	table->get_table()->add_column("hp", Variant::STRING);
	table->flush();
	CHECK(csv->get_header() == PackedStringArray({ "id", "name", "hp" }));
	table->get_table()->rename_column(2, "health");
	table->flush();
	CHECK(csv->get_header()[2] == "health");
	table->get_table()->set_column_type(2, Variant::INT); // In place: the column stays.
	table->flush();
	CHECK(csv->get_header().size() == 3);
	table->get_table()->add_row(Dictionary{ { "id", 3 } });
	table->flush();
	CHECK(csv->get_row_count() == 3);
	CHECK(csv->get_cell(2, 0) == "3");
	table->get_table()->remove_rows(0);
	table->flush();
	CHECK(csv->get_cell(0, 0) == "2");

	// Reload after `changed`; a column keeps its file type while a cell does not convert.
	csv->set_cell(0, 0, "x");
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_cell(0, 0) == Variant("x")); // The file's text.
	CHECK(table->get_cell_state(0, 1) == DataFileTable::CELL_STATE_NONE);

	// In place: the cells that do not convert are reported and stay in the file.
	const Ref<DataTableValidation> validation = table->get_table()->set_column_type(1, Variant::INT);
	REQUIRE(validation.is_valid());
	CHECK(validation->get_issue_count() == 1);
	CHECK(validation->get_issue_row(0) == 0);
	CHECK(csv->get_cell(0, 1) == "Archer");
}

TEST_CASE("[EditorDataTable] Large CSV read on demand") {
	const String path = TestUtils::get_temp_path("editor_data_table_reader.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_line("id,name");
		for (int i = 0; i < 1200; i++) {
			file->store_line(vformat("%d,name_%d", i, i));
		}
	}
	Ref<CSV> csv;
	csv.instantiate();
	csv->set_path_cache(path);
	Location location;
	location.kind = "csv_reader";
	Ref<DataFileTable> table = DataFileTable::create_for(csv, location);
	CHECK(table->get_row_count() == 1200);
	CHECK(table->get_column_name(1) == StringName("name"));
	CHECK(table->get_cell(1100, 1) == Variant("name_1100"));
	CHECK(String(table->get_cell(3, 0)) == "3");
	CHECK(table->is_column_read_only(0));
	table.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[EditorDataTable] INI sections and lists") {
	const String text = "[knight]\nhp=100\n\n[archer]\nhp=80\nbow=true\n\n[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(ini);
	REQUIRE(locations.size() == 2);
	CHECK(locations[0].key.get_type() == Variant::NIL);
	CHECK(locations[0].row_count == 4);
	CHECK(locations[1].key == Variant("items"));
	CHECK(locations[1].row_count == 2);
	CHECK_FALSE(DataFileTable::can_open_automatically(ini));

	Ref<DataFileTable> table = DataFileTable::create_for(ini, locations[0]);
	CHECK(table->get_column_name(0) == StringName("Section"));
	CHECK(table->find_column("hp") == 1);
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(table->get_cell(1, 2) == Variant(true));
	CHECK_FALSE(table->has_cell(0, 2));
	CHECK(ini->get_parsed_text() == text);
	const Variant snapshot = table->get_undo_snapshot();
	CHECK(snapshot == Variant(text));

	// The Section column renames the section in its place.
	table->get_table()->set_cell(1, 0, "ranger");
	table->flush();
	CHECK(ini->get_sections() == PackedStringArray({ "knight", "ranger", "items/0", "items/1" }));
	CHECK(int(ini->get_value("ranger", "hp")) == 80);
	table->get_table()->set_cell(0, 1, 120);
	table->flush();
	CHECK(int(ini->get_value("knight", "hp")) == 120);
	table->get_table()->insert_row(1);
	table->flush();
	CHECK(ini->get_sections()[1] == "section");

	// A list: renumbered after a removal.
	Ref<DataFileTable> list = DataFileTable::create_for(ini, locations[1]);
	CHECK(list->get_column_count() == 1);
	CHECK(list->get_cell(1, 0) == Variant("shield"));
	list->get_table()->remove_rows(0);
	list->flush();
	CHECK(String(ini->get_value("items/0", "name")) == "shield");
	CHECK_FALSE(ini->has_section("items/1"));

	CHECK(table->restore_undo_snapshot(snapshot));
	CHECK(ini->get_parsed_text() == text);
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(list->get_row_count() == 2); // Reloaded after `changed`.

	ini->set_value("knight", "mp", 5);
	CHECK(table->find_column("mp") != -1);
}

TEST_CASE("[EditorDataTable] XML elements") {
	const String text = R"(<units><unit id="knight"><hp>100</hp></unit><unit id="archer"/><note>Text</note></units>)";
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(xml);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].key == Variant("unit"));
	CHECK(locations[0].row_count == 2);
	CHECK(DataFileTable::can_open_automatically(xml));

	// Attributes, then text-only child elements.
	Ref<DataFileTable> table = DataFileTable::create_for(xml, locations[0]);
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == StringName("id"));
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 1) == Variant("100"));
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(xml->get_parsed_text() == text);
	const Variant snapshot = table->get_undo_snapshot();

	// A new cell takes the kind of its column.
	table->get_table()->set_cell(1, 1, "80");
	table->flush();
	const Array children = Dictionary(xml->get_data())[XML::KEY_CHILDREN];
	const Dictionary archer = children[1];
	CHECK(Dictionary(archer[XML::KEY_ATTRIBUTES]).size() == 1);
	CHECK(Array(archer[XML::KEY_CHILDREN]).size() == 1);
	table->get_table()->set_cell(1, 0, "ranger");
	table->flush();
	CHECK(String(Dictionary(archer[XML::KEY_ATTRIBUTES])["id"]) == "ranger");
	// New rows follow the last row, before the other elements.
	table->get_table()->add_row(Dictionary{ { "id", "mage" } });
	table->flush();
	const Array next_children = Dictionary(xml->get_data())[XML::KEY_CHILDREN];
	CHECK(String(Dictionary(next_children[2])[XML::KEY_NAME]) == "unit");
	CHECK(String(Dictionary(next_children[3])[XML::KEY_NAME]) == "note");

	CHECK(table->restore_undo_snapshot(snapshot));
	CHECK(xml->get_parsed_text() == text);
	CHECK(table->get_row_count() == 2);

	// Same-tag children further down; reload after `changed`.
	Ref<XML> nested;
	nested.instantiate();
	REQUIRE(nested->parse(R"(<data><units><unit id="a"/><unit id="b"/><unit id="c"/></units></data>)") == OK);
	const Vector<Location> nested_locations = DataFileTable::find_tables(nested);
	REQUIRE(nested_locations.size() == 1);
	CHECK(nested_locations[0].name == "units/unit");
	xml->set_data(nested->get_data());
	CHECK(table->get_row_count() == 0); // No <unit> under the root any more.
	CHECK(DataFileTable::create_for(xml, nested_locations[0])->get_row_count() == 3);
}

TEST_CASE("[EditorDataTable] Localization catalog") {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	catalog->add_locale("de");
	catalog->add_key("hello");
	catalog->set_text("hello", "en", "Hello");
	catalog->add_key("apple");
	catalog->set_plural_key("apple", "apples");
	catalog->set_plural_texts("apple", "en", PackedStringArray({ "apple", "apples" }));
	CHECK(DataFileTable::can_open_automatically(catalog)); // In the Data Tables dock (#481).

	Ref<DataFileTable> table = open_table(catalog);
	CHECK(table->get_column_name(0) == StringName("key"));
	CHECK(table->get_column_name(2) == StringName("plural"));
	const int en = table->find_column("en");
	const int de = table->find_column("de");
	REQUIRE(en >= 0);
	REQUIRE(de >= 0);
	CHECK(table->get_location().kind == SNAME("resource"));
	CHECK(table->get_row_count() == 3); // The plural form of "apple" is a row.
	CHECK(table->get_cell(0, en) == Variant("Hello"));
	CHECK(table->get_cell(1, en) == Variant("apple"));
	CHECK(table->get_cell(2, en) == Variant("apples"));
	CHECK(table->get_cell(2, table->find_column("plural")) == Variant("1"));
	CHECK(table->get_undo_snapshot().get_type() == Variant::NIL);

	table->get_table()->set_cell(0, de, "Hallo");
	table->flush();
	CHECK(catalog->get_text("hello", "de") == "Hallo");
	table->get_table()->set_cell(1, de, "Apfel");
	table->get_table()->set_cell(2, de, "Aepfel");
	table->flush();
	CHECK(catalog->get_plural_texts("apple", "de") == PackedStringArray({ "Apfel", "Aepfel" }));
	table->get_table()->set_cell(0, 0, "hi"); // Renames the key.
	table->flush();
	CHECK(catalog->has_key("hi"));
	CHECK_FALSE(catalog->has_key("hello"));

	// A row without a key stays in the table, not in the catalog, until it has a key.
	table->get_table()->add_row();
	table->flush();
	CHECK(table->get_row_count() == 4);
	CHECK(catalog->get_key_count() == 2);
	table->get_table()->set_cell(3, 0, "bye");
	table->flush();
	CHECK(catalog->has_key("bye"));
	table->get_table()->remove_rows(3);
	table->flush();
	CHECK_FALSE(catalog->has_key("bye"));

	// An empty row waits for its values over a reload; a change of the catalog shows in the table.
	table->get_table()->add_row();
	table->flush();
	catalog->set_text("late", "en", "Late");
	CHECK(table->get_row_count() == 5);
	CHECK(table->get_cell(3, en) == Variant("Late"));
	table->get_table()->remove_rows(4);
	table->flush();

	// A key twice is not applied: the table keeps the edit.
	const int rows = table->get_row_count();
	table->get_table()->add_row(Dictionary({ { "key", "hi" }, { "en", "Twice" } }));
	ERR_PRINT_OFF;
	table->flush();
	ERR_PRINT_ON;
	CHECK(table->get_row_count() == rows + 1);
	CHECK(catalog->get_text("hi", "en") != "Twice");
	table->get_table()->remove_rows(rows);
	table->flush();

	table->get_table()->add_column("fr");

	table->flush();
	CHECK(catalog->has_locale("fr"));
	table->get_table()->rename_column(table->find_column("fr"), "es");
	table->flush();
	CHECK(catalog->has_locale("es"));
	CHECK_FALSE(catalog->has_locale("fr"));

	// Reload after `changed`.
	catalog->add_locale("it");
	catalog->emit_changed();
	CHECK(table->find_column("it") != -1);
}

} // namespace TestEditorDataTable

#endif // TOOLS_ENABLED
