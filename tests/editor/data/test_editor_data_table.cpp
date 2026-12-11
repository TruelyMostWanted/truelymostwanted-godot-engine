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
#include "core/io/data_operation.h"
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

TEST_CASE("[EditorDataTable] Document of JSON") {
	const String text = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\" }\n]\n";
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].kind == StringName("document"));
	CHECK(String(locations[0].key).is_empty()); // The root.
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

	// Reload after `changed`: the root is a dictionary now, its keys are the rows.
	REQUIRE(json->parse(R"({"version": 2, "units": [{"id": 1}, {"id": 2}]})", true) == OK);
	json->emit_changed();
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->get_cell(0, 0) == Variant("version"));
	CHECK(table->get_row_count() == 2);
	table = open_table(json);
	CHECK(table->get_location().key == Variant("units"));
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_row_count() == 2);
}

TEST_CASE("[EditorDataTable] Document of JSON: whole numbers stay whole, one decimal keeps the column a float") {
	// Godot's JSON reads every number as a float: a column whose numbers are all whole is an int column, so the first
	// edit of a file writes `100` and not `100.0` (#526). One decimal in the column keeps it a float.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"name": "knight", "hp": 100, "speed": 1.5}, {"name": "archer", "hp": 40, "speed": 2}])", true) == OK);
	CHECK(Dictionary(Array(json->get_data())[0])["hp"].get_type() == Variant::FLOAT);
	Ref<DataFileTable> table = open_table(json);
	CHECK(table->get_column_type(table->find_column("hp")) == Variant::INT);
	CHECK(table->get_column_type(table->find_column("speed")) == Variant::FLOAT);
	table->get_table()->set_cell(1, 0, "scout");
	table->flush();
	const String written = table->get_undo_snapshot();
	CHECK(written.contains("100,"));
	CHECK_FALSE(written.contains("100.0"));
	CHECK(written.contains("1.5"));
}

TEST_CASE("[EditorDataTable] Document of JSON: Key column, plain values, the rest of the file") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"version": 2, "items": {"sword": {"dmg": 5}, "bow": {"dmg": 3, "range": 9}}, "tags": ["a", "b"]})", true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].key == Variant("items"));

	// A dictionary of records: the keys are the column Key.
	Ref<DataFileTable> items = open_table(json);
	REQUIRE(items->get_column_count() == 3);
	CHECK(items->get_column_name(0) == StringName("Key"));
	CHECK(items->get_cell(1, 0) == Variant("bow"));
	CHECK(double(items->get_cell(1, 2)) == 9.0);
	items->get_table()->set_cell(0, 1, 7);
	items->get_table()->set_cell(0, 0, "blade");
	items->flush();
	const Dictionary data = json->get_data();
	CHECK(double(data["version"]) == 2.0); // Other keys stay.
	CHECK(Array(data["tags"]).size() == 2);
	const Dictionary written = data["items"];
	CHECK(Array(written.keys()) == Array({ "blade", "bow" })); // Renamed in its place.
	CHECK(double(Dictionary(written["blade"])["dmg"]) == 7.0);
	// A repeated Key is refused and the file reloaded.
	items->get_table()->set_cell(0, 0, "bow");
	items->flush();
	CHECK(items->take_last_error() == ERR_ALREADY_EXISTS);
	CHECK(items->get_cell(0, 0) == Variant("blade"));

	// Plain elements are the column `value` and stay plain.
	DataFileTable::Location tags;
	tags.kind = "document";
	tags.key = "tags";
	Ref<DataFileTable> values = DataFileTable::create_for(json, tags);
	REQUIRE(values->get_column_count() == 1);
	CHECK(values->get_column_name(0) == StringName("value"));
	values->get_table()->set_cell(1, 0, "c");
	values->flush();
	CHECK(Array(Dictionary(json->get_data())["tags"]) == Array({ "a", "c" }));
	values->get_table()->add_row(Dictionary{ { "value", "d" } });
	values->flush();
	CHECK(Array(Dictionary(json->get_data())["tags"]) == Array({ "a", "c", "d" }));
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

TEST_CASE("[EditorDataTable] INI: an edit of one table keeps the comments inside it") {
	const String master = "[Audiobus.Master]\n; master volume\nvolume_db = 0.0\nmuted=false\n; end of master\n\n";
	const String music = "; the music bus\n[Audiobus.Music]\nvolume_db=-6.0\n; music is loud\nmuted=true\n\n";
	const String text = "; audio settings\n" + master + music + "; the window\n[Window]\n; size\nwidth=1280\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(ini);
	REQUIRE(locations.size() == 2);
	Ref<DataFileTable> table = DataFileTable::create_for(ini, locations[0]);
	REQUIRE(table->get_row_count() == 2);

	// A changed value changes its line only.
	table->get_table()->set_cell(1, table->find_column("volume_db"), -3.0);
	table->flush();
	String expected = text.replace("volume_db=-6.0", "volume_db=-3.0");
	CHECK(ini->get_parsed_text() == expected);

	// A removed row takes its section with it; the comments of the others stay.
	table->get_table()->remove_rows(0);
	table->flush();
	expected = expected.replace(master, "");
	CHECK(ini->get_parsed_text() == expected);

	// The one-row table keeps the comment above its key.
	Ref<DataFileTable> window = DataFileTable::create_for(ini, locations[1]);
	window->get_table()->set_cell(0, window->find_column("width"), 1920);
	window->flush();
	CHECK(ini->get_parsed_text() == expected.replace("width=1280", "width=1920"));
}

TEST_CASE("[EditorDataTable] INI: new keys follow the column order, not the order of the edits") {
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("[Audiobus.Music]\nvolume_db=-6.0\nmute=true\nsolo=false\nbus=2\n\n[Audiobus.Master]\n; first\nvolume_db=0.0\nbus=1\n", true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(ini);
	REQUIRE(locations.size() == 1);
	Ref<DataFileTable> table = DataFileTable::create_for(ini, locations[0]);
	const int mute = table->find_column("mute");
	const int solo = table->find_column("solo");
	REQUIRE(mute >= 0);
	REQUIRE(solo > mute);
	REQUIRE(table->find_column("bus") > solo);
	// The Master row lacks both; the later column is set first, both go before `bus`, in column order.
	const int master = table->get_table()->find_row("Master");
	REQUIRE(master >= 0);
	table->get_table()->set_cell(master, solo, true);
	table->get_table()->set_cell(master, mute, false);
	table->flush();
	CHECK(ini->get_parsed_text().ends_with("[Audiobus.Master]\n; first\nvolume_db=0.0\nmute=false\nsolo=true\nbus=1\n"));
}

TEST_CASE("[EditorDataTable] INI: one table per section prefix") {
	const String text = "; heroes\n[Heroes.knight]\nhp=100\n\n[Heroes.archer]\nhp=80\nbow=true\n\n; the window\n[Window]\nwidth=1280\n";
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(ini);
	REQUIRE(locations.size() == 2);
	CHECK(locations[0].kind == StringName("ini"));
	CHECK(locations[0].key == Variant("Heroes"));
	CHECK(locations[0].row_count == 2);
	CHECK(locations[1].key == Variant("Window"));
	CHECK(locations[1].row_count == 1);
	CHECK_FALSE(DataFileTable::can_open_automatically(ini));

	Ref<DataFileTable> table = DataFileTable::create_for(ini, locations[0]);
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->find_column("hp") == 1);
	CHECK(table->get_column_type(1) == Variant::INT);
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(table->get_cell(1, 2) == Variant(true));
	CHECK_FALSE(table->has_cell(0, 2));
	CHECK(ini->get_parsed_text() == text);
	const Variant snapshot = table->get_undo_snapshot();
	CHECK(snapshot == Variant(text));

	// The Key column renames the section; the other table and the comments of the file stay.
	table->get_table()->set_cell(1, 0, "ranger");
	table->flush();
	CHECK(ini->get_sections() == PackedStringArray({ "Heroes.knight", "Heroes.ranger", "Window" }));
	CHECK(int(ini->get_value("Heroes.ranger", "hp")) == 80);
	table->get_table()->set_cell(0, 1, 120);
	table->flush();
	CHECK(int(ini->get_value("Heroes.knight", "hp")) == 120);
	CHECK(ini->get_parsed_text().begins_with("; heroes\n[Heroes.knight]\nhp=120\n"));
	CHECK(ini->get_parsed_text().ends_with("\n\n; the window\n[Window]\nwidth=1280\n"));
	table->get_table()->insert_row(1);
	table->flush();
	CHECK(ini->has_section("Heroes.new_key"));
	CHECK(table->restore_undo_snapshot(snapshot));
	CHECK(ini->get_parsed_text() == text);
	CHECK(table->get_cell(1, 0) == Variant("archer"));

	// The one-row table stays one section.
	Ref<DataFileTable> window = DataFileTable::create_for(ini, locations[1]);
	CHECK(window->get_row_count() == 1);
	CHECK(window->find_column("Key") == -1);
	window->get_table()->set_cell(0, window->find_column("width"), 1920);
	window->flush();
	CHECK(ini->get_parsed_text() == text.replace("width=1280", "width=1920"));

	// A list keeps its separator: renumbered after a removal.
	Ref<INI> items;
	items.instantiate();
	REQUIRE(items->parse("[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n", true) == OK);
	const Vector<Location> list_locations = DataFileTable::find_tables(items);
	REQUIRE(list_locations.size() == 1);
	CHECK(list_locations[0].key == Variant("items"));
	Ref<DataFileTable> list = DataFileTable::create_for(items, list_locations[0]);
	CHECK(list->get_column_count() == 1);
	CHECK(list->get_cell(1, 0) == Variant("shield"));
	list->get_table()->remove_rows(0);
	list->flush();
	CHECK(String(items->get_value("items/0", "name")) == "shield");
	CHECK_FALSE(items->has_section("items/1"));
	list->get_table()->add_row(Dictionary{ { "name", "bow" } });
	list->flush();
	CHECK(String(items->get_value("items/1", "name")) == "bow");

	ini->set_value("Heroes.knight", "mp", 5);
	table->reload();
	CHECK(table->find_column("mp") != -1);
}

TEST_CASE("[EditorDataTable] Document of XML: list elements") {
	const String text = R"(<units><unit id="knight"><hp>100</hp></unit><unit id="archer"/></units>)";
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(text, true) == OK);
	const Vector<Location> locations = DataFileTable::find_tables(xml);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].key == Variant("units"));
	CHECK(locations[0].row_count == 2);
	CHECK(DataFileTable::can_open_automatically(xml));

	// Attributes, then text-only child elements.
	Ref<DataFileTable> table = DataFileTable::create_for(xml, locations[0]);
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == StringName("id"));
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 1) == Variant(100)); // Texts that write back unchanged are typed (#729).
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
	// New rows follow the last row.
	table->get_table()->add_row(Dictionary{ { "id", "mage" } });
	table->flush();
	const Array next_children = Dictionary(xml->get_data())[XML::KEY_CHILDREN];
	REQUIRE(next_children.size() == 3);
	CHECK(String(Dictionary(next_children[2])[XML::KEY_NAME]) == "unit");

	CHECK(table->restore_undo_snapshot(snapshot));
	CHECK(xml->get_parsed_text() == text);
	CHECK(table->get_row_count() == 2);

	// The tag is escaped like the codec's: `Max HP` is a column, `Max_x0020_HP` the element.
	Ref<XML> escaped;
	escaped.instantiate();
	REQUIRE(escaped->parse(R"(<units><unit><Max_x0020_HP>5</Max_x0020_HP></unit><unit><Max_x0020_HP>6</Max_x0020_HP></unit></units>)", true) == OK);
	Ref<DataFileTable> escaped_table = open_table(escaped);
	CHECK(escaped_table->get_column_name(0) == StringName("Max HP"));
	escaped_table->get_table()->set_cell(0, 0, "7");
	escaped_table->flush();
	CHECK(escaped->encode_to_text().contains("<Max_x0020_HP>7</Max_x0020_HP>"));

	// Same-tag children further down; reload after `changed`.
	Ref<XML> nested;
	nested.instantiate();
	REQUIRE(nested->parse(R"(<data><units><unit id="a"/><unit id="b"/><unit id="c"/></units></data>)") == OK);
	const Vector<Location> nested_locations = DataFileTable::find_tables(nested);
	REQUIRE(nested_locations.size() == 1);
	CHECK(nested_locations[0].name == "data/units");
	xml->set_data(nested->get_data());
	CHECK(table->get_row_count() == 0); // No <units> under the root any more.
	CHECK(DataFileTable::create_for(xml, nested_locations[0])->get_row_count() == 3);
}

TEST_CASE("[EditorDataTable] Document of a path CSV") {
	Ref<CSV> csv;
	csv.instantiate();
	csv->set_header(PackedStringArray({ "Path", "Key", "Value" }));
	Array rows;
	rows.push_back(PackedStringArray({ "player", "hp", "100" }));
	rows.push_back(PackedStringArray({ "player", "name", "Knight" }));
	rows.push_back(PackedStringArray({ "world", "seed", "7" }));
	csv->set_data(rows);
	DataFileTable::Location location;
	location.kind = "document";
	location.key = "player";
	Ref<DataFileTable> table = DataFileTable::create_for(csv, location);
	REQUIRE(table->get_row_count() == 2);
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->get_cell(1, 0) == Variant("name"));
	table->get_table()->set_cell(0, 1, "90");
	table->get_table()->add_row(Dictionary{ { "Key", "mp" }, { "value", "5" } });
	table->flush();
	CHECK(csv->get_cell(0, 2) == "90");
	CHECK(csv->get_row_count() == 4);
	CHECK(csv->get_row(3).size() == 3); // The other container stays.
	CHECK(Array(csv->get_data()).size() == 4);
}

TEST_CASE("[EditorDataTable] An edit of one container keeps the rest of every file") {
	// INI: the text outside the edited section is byte for byte the same.
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("; head\n[player]\nhp=100\n\n; the list\n[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n", true) == OK);
	Ref<DataFileTable> items = open_table(ini, 1); // The tables player and items.
	REQUIRE(items->get_row_count() == 2);
	items->get_table()->set_cell(1, 0, "bow");
	items->flush();
	CHECK(ini->get_parsed_text() == "; head\n[player]\nhp=100\n\n; the list\n[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"bow\"\n");
	CHECK(int(ini->get_value("player", "hp")) == 100);

	// XML: the declaration, the comment, the other elements and the indentation stay.
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<?xml version=\"1.0\"?>\n<!-- The game. -->\n<root>\n\t<title>Game</title>\n\t<units>\n\t\t<unit id=\"a\"/>\n\t\t<unit id=\"b\"/>\n\t</units>\n</root>\n", true) == OK);
	Ref<DataFileTable> units = open_table(xml);
	REQUIRE(units->get_row_count() == 2);
	units->get_table()->set_cell(1, 0, "c");
	units->flush();
	const String xml_text = xml->encode_to_text();
	CHECK(xml_text.contains("<!-- The game. -->"));
	CHECK(xml_text.contains("\n\t<title>Game</title>\n"));
	CHECK(xml_text.contains("\n\t\t<unit id=\"a\"/>\n\t\t<unit id=\"c\"/>\n"));
	CHECK_FALSE(xml_text.contains("\"b\""));

	// JSON: the other keys keep their values and their order.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"a": 1, "list": [{"x": 1}, {"x": 2}], "b": {"c": [true, null]}, "z": "end"})", true) == OK);
	Ref<DataFileTable> list = open_table(json);
	list->get_table()->set_cell(0, 0, 5);
	list->flush();
	const Dictionary data = json->get_data();
	CHECK(Array(data.keys()) == Array({ "a", "list", "b", "z" }));
	CHECK(double(data["a"]) == 1.0);
	CHECK(Dictionary(Array(data["list"])[0])["x"] == Variant(5));
	CHECK(Variant(data["b"]) == Variant(Dictionary{ { "c", Array({ true, Variant() }) } }));
	CHECK(String(data["z"]) == "end");

	// A path CSV: the rows of the other paths stay as they are, in their place.
	Ref<CSV> csv;
	csv.instantiate();
	csv->set_header(PackedStringArray({ "Path", "Key", "Value" }));
	Array rows;
	rows.push_back(PackedStringArray({ "world", "seed", "7" }));
	rows.push_back(PackedStringArray({ "player", "hp", "100" }));
	rows.push_back(PackedStringArray({ "audio", "volume", "3" }));
	csv->set_data(rows);
	DataFileTable::Location player;
	player.kind = "document";
	player.key = "player";
	Ref<DataFileTable> values = DataFileTable::create_for(csv, player);
	values->get_table()->set_cell(0, 1, "90");
	values->flush();
	REQUIRE(csv->get_row_count() == 3);
	CHECK(csv->get_row(0) == PackedStringArray({ "world", "seed", "7" }));
	CHECK(csv->get_row(1) == PackedStringArray({ "player", "hp", "90" }));
	CHECK(csv->get_row(2) == PackedStringArray({ "audio", "volume", "3" }));
}

TEST_CASE("[EditorDataTable] Document of JSON: rows of a plain list") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"tags": [1, 2, 3]})", true) == OK);
	DataFileTable::Location location;
	location.kind = "document";
	location.key = "tags";
	Ref<DataFileTable> table = DataFileTable::create_for(json, location);
	REQUIRE(table->get_row_count() == 3);
	table->get_table()->add_row(Dictionary{ { "value", 4 } });
	table->flush();
	CHECK(Array(Dictionary(json->get_data())["tags"]) == Array({ 1, 2, 3, 4 })); // Stays a list of plain values.
	// A new row without a value is a null element, not an empty record.
	table->get_table()->add_row();
	table->flush();
	const Array tags = Dictionary(json->get_data())["tags"];
	REQUIRE(tags.size() == 5);
	CHECK(tags[4].get_type() == Variant::NIL);
	CHECK(tags[3] == Variant(4));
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
	CHECK(DataFileTable::can_open_automatically(catalog)); // In the Tables dock (#481).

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

TEST_CASE("[EditorDataTable] An empty column stays over a reload, so column operations undo in order (#873)") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n", true) == OK);
	Ref<DataFileTable> table = open_table(json);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_column_count() == 2);
	const Ref<DataOperation> insert = DataOperation::insert_column("extra", Variant::STRING, 1);
	REQUIRE(table->get_table()->apply_operation(insert) == OK);
	table->flush();
	table->reload(); // The file has no "extra": no format writes an empty column.
	REQUIRE(table->get_column_count() == 3);
	CHECK(table->get_column_name(1) == StringName("extra"));
	const Ref<DataOperation> retype = DataOperation::set_column_type(2, Variant::FLOAT);
	REQUIRE(table->get_table()->apply_operation(retype) == OK);
	table->flush();
	table->reload();
	REQUIRE(table->get_column_count() == 3);
	// Undo in reverse order: the shape still matches each operation.
	CHECK(table->get_table()->revert_operation(retype) == OK);
	CHECK(table->get_table()->revert_operation(insert) == OK);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 1) == Variant(100));

	// A column whose cells were removed from the file is gone after the reload.
	REQUIRE(json->parse("[\n\t{ \"name\": \"knight\" }\n]\n", true) == OK);
	table->reload();
	CHECK(table->get_column_count() == 1);
}

} // namespace TestEditorDataTable

#endif // TOOLS_ENABLED
