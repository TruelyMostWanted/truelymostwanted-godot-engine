/**************************************************************************/
/*  test_file_data_table.cpp                                              */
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

TEST_FORCE_LINK(test_file_data_table)

#ifdef TOOLS_ENABLED

#include "core/io/data_operation.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/pck_package.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/localization_catalog.h"
#include "core/string/text_insertion_values.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/file_data_tree_dock.h"
#include "scene/resources/achievement.h"
#include "scene/resources/achievements.h"
#include "scene/resources/statistics.h"
#include "servers/subtitle/subtitle.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, parquet, xml.

#ifdef MODULE_PARQUET_ENABLED
#include "core/io/data_table_view.h"

#include "modules/parquet/parquet_reader.h"
#include "modules/parquet/parquet_serializer.h"
#endif

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestFileDataTable {

// An XML file with a text; null when the module is off.
static Ref<TextFile> make_xml(const String &p_text) {
	const Ref<TextFile> xml = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("XML")));
	if (xml.is_valid()) {
		xml->set_text(p_text);
		REQUIRE(xml->get_error_message().is_empty());
	}
	return xml;
}

// A CSV file with a text; null when the module is off.
static Ref<TextFile> make_csv(const String &p_text) {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	if (csv.is_valid()) {
		csv->set_text(p_text);
		REQUIRE(csv->get_error_message().is_empty());
	}
	return csv;
}

static String get_csv_cell(const Ref<TextFile> &p_csv, int p_row, const String &p_column) {
	return Dictionary(Array(p_csv->get("data"))[p_row])[p_column];
}

typedef FileDataTable::Location Location;

static Ref<FileDataTable> open_table(const Ref<Resource> &p_resource, int p_index = 0) {
	const Vector<Location> locations = FileDataTable::find(p_resource);
	CHECK(p_index < locations.size());
	return p_index < locations.size() ? FileDataTable::create(p_resource, locations[p_index]) : Ref<FileDataTable>();
}

// An INI file with a text; null when the module is off.
static Ref<TextFile> make_ini(const String &p_text) {
	const Ref<TextFile> ini = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("INI")));
	if (ini.is_valid()) {
		ini->set_text(p_text);
		REQUIRE(ini->get_error_message().is_empty());
	}
	return ini;
}

TEST_CASE("[FileDataTable] Document of JSON") {
	const String text = "[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\" }\n]\n";
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(text, true) == OK);
	const Vector<Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 1);
	CHECK(String(locations[0].key).is_empty()); // The root.
	CHECK(locations[0].row_count == 2);
	CHECK(EditorDataDocument::can_open_automatically(json));

	// Mapping: the union of the keys, typed when all values agree; a missing key is an absent cell.
	Ref<FileDataTable> table = FileDataTable::create(json, locations[0]);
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
	table->flush();
	const String snapshot = table->get_kept_text();
	CHECK(snapshot == text);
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
	CHECK(table->set_kept_text(snapshot));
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

TEST_CASE("[FileDataTable] Document of JSON: whole numbers stay whole, one decimal keeps the column a float") {
	// Godot's JSON reads every number as a float: a column whose numbers are all whole is an int column, so the first
	// edit of a file writes `100` and not `100.0` (#526). One decimal in the column keeps it a float.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"name": "knight", "hp": 100, "speed": 1.5}, {"name": "archer", "hp": 40, "speed": 2}])", true) == OK);
	CHECK(Dictionary(Array(json->get_data())[0])["hp"].get_type() == Variant::FLOAT);
	Ref<FileDataTable> table = open_table(json);
	CHECK(table->get_column_type(table->find_column("hp")) == Variant::INT);
	CHECK(table->get_column_type(table->find_column("speed")) == Variant::FLOAT);
	table->get_table()->set_cell(1, 0, "scout");
	table->flush();
	const String written = table->get_kept_text();
	CHECK(written.contains("100,"));
	CHECK_FALSE(written.contains("100.0"));
	CHECK(written.contains("1.5"));
}

TEST_CASE("[FileDataTable] Document of JSON: Key column, plain values, the rest of the file") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"version": 2, "items": {"sword": {"dmg": 5}, "bow": {"dmg": 3, "range": 9}}, "tags": ["a", "b"]})", true) == OK);
	const Vector<Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].key == Variant("items"));

	// A dictionary of records: the keys are the column Key.
	Ref<FileDataTable> items = open_table(json);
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
	FileDataTable::Location tags;
	tags.key = "tags";
	Ref<FileDataTable> values = FileDataTable::create(json, tags);
	REQUIRE(values->get_column_count() == 1);
	CHECK(values->get_column_name(0) == StringName("value"));
	values->get_table()->set_cell(1, 0, "c");
	values->flush();
	CHECK(Array(Dictionary(json->get_data())["tags"]) == Array({ "a", "c" }));
	values->get_table()->add_row(Dictionary{ { "value", "d" } });
	values->flush();
	CHECK(Array(Dictionary(json->get_data())["tags"]) == Array({ "a", "c", "d" }));
}

TEST_CASE("[FileDataTable] CSV: cells are text as written, a layout types the columns, an edit writes only its cell") {
	const String text = "id,name\n007,Knight\n2\n";
	const Ref<TextFile> csv = make_csv(text);
	Ref<FileDataTable> table = open_table(csv);
	CHECK(table->is_csv());
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_cell(0, 0) == Variant("007")); // No layout: the text as written.
	CHECK(table->get_cell(0, 1) == Variant("Knight"));
	CHECK_FALSE(table->has_cell(1, 1)); // Past the end of a short row.
	CHECK(csv->get_text() == text);

	// The layout types the column when every cell converts; the layout itself is not taken into the file.
	Ref<DataLayout> layout;
	layout.instantiate();
	Ref<DataLayoutColumn> id_column;
	id_column.instantiate();
	id_column->set_name("id");
	id_column->set_value_type(Variant::INT);
	TypedArray<DataLayoutColumn> columns;
	columns.push_back(id_column);
	layout->set_columns(columns);
	table->set_layout(layout);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_cell(0, 0) == Variant(7));
	CHECK(table->get_cell(1, 0) == Variant(2));

	// One edit elsewhere: the spelling `007` of the untouched cell stays in the file.
	table->get_table()->set_cell(1, 1, "Archer");
	table->flush();
	CHECK(csv->get_text().contains("007,Knight"));
	CHECK(csv->get_text().contains("2,Archer"));
	CHECK(get_csv_cell(csv, 1, "name") == "Archer");
	table->get_table()->erase_cell(1, 1);
	table->flush();
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(csv->get_text().contains("007,Knight"));
	table->get_table()->set_cell(1, 1, "Archer");
	table->get_table()->add_column("hp", Variant::STRING);
	table->get_table()->set_cell(1, 2, "80");
	table->flush();
	CHECK(csv->get_text().begins_with("id,name,hp\n"));
	table->get_table()->rename_column(2, "health");
	table->flush();
	CHECK(csv->get_text().begins_with("id,name,health\n"));
	table->get_table()->add_row(Dictionary{ { "id", 3 } });
	table->flush();
	CHECK(Array(csv->get("data")).size() == 3);
	CHECK(get_csv_cell(csv, 2, "id") == "3");
	table->get_table()->remove_rows(0);
	table->flush();
	CHECK(get_csv_cell(csv, 0, "id") == "2");
	CHECK(table->get_row_count() == 2);

	// A header without a row is a table with its columns (#810 A8): the first column of an empty file is a header line.
	const Ref<TextFile> header_only = make_csv("id;name\n");
	Ref<FileDataTable> empty = open_table(header_only);
	REQUIRE(empty.is_valid());
	CHECK(empty->get_row_count() == 0);
	CHECK(empty->get_column_count() == 2);
	CHECK(empty->get_column_name(1) == StringName("name"));
	empty->get_table()->add_column("hp", Variant::STRING);
	empty->flush();
	CHECK(header_only->get_text() == "id;name;hp\n");
}

TEST_CASE("[FileDataTable] TSV: the tab separates whatever the cells hold, an edit keeps it") {
	// More commas than tabs in the first line: only the ending tells the separator.
	const String path = TestUtils::get_temp_path("file_data_table.tsv");
	const String text = "id\tfirst, middle, last\n1\tAnn, B, Lee\n2\tBob\n";
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton()->get_format_for_file(path);
	REQUIRE(format.is_valid());
	CHECK(format->get_format_name() == "CSV");
	const Array rows = format->get_tree(path);
	REQUIRE(rows.size() == 2);
	CHECK(Dictionary(rows[0]).get("first, middle, last", Variant()) == Variant("Ann, B, Lee"));
	CHECK(Array(format->read_file(path)->get_value()).size() == 2);

	const Ref<TextFile> tsv = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(tsv.is_valid());
	tsv->set_path_cache(path);
	const Ref<FileDataTable> table = open_table(tsv);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_cell(0, 1) == Variant("Ann, B, Lee"));
	table->get_table()->set_cell(1, 1, "Bob, C");
	table->flush();
	CHECK(EditorDataDocument::get_text_of(tsv.ptr()).contains("2\tBob, C"));
	CHECK(EditorDataDocument::get_text_of(tsv.ptr()).contains("1\tAnn, B, Lee"));
	DirAccess::remove_absolute(path);

	// A CSV file with another separator keeps it too.
	const Ref<EditorDataFormat> csv = EditorDataFormats::get_singleton()->get_format("CSV");
	const Ref<DataResult> edited = csv->edit_text("id;name\n1;Ann\n", EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, PackedStringArray({ "0", "name" }), String(), "Bob"));
	REQUIRE(edited->is_ok());
	CHECK(String(edited->get_value()) == "id;name\n1;Bob\n");
}

TEST_CASE("[FileDataTable] INI: a new row of numbered sections gets the next number (#879)") {
	const String text = "; items\n[item_1]\nhp=10\n\n[item_2]\nhp=20\n\n[item_7]\nhp=70\n";
	const Ref<TextFile> ini = make_ini(text);
	const Vector<Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 1);
	Ref<FileDataTable> table = FileDataTable::create(ini, locations[0]);
	REQUIRE(table->get_row_count() == 3);
	REQUIRE(table->get_column_type(0) == Variant::INT);
	table->get_table()->insert_row(1);
	table->flush();
	CHECK(table->get_last_error() == OK);
	REQUIRE(table->get_row_count() == 4);
	CHECK(ini->get_text().contains("[item_8]"));
	CHECK(ini->get_text().begins_with("; items\n[item_1]\nhp=10\n"));
	CHECK(table->get_cell(3, 0) == Variant(8));
}

TEST_CASE("[FileDataTable] INI: an edit of one table keeps the comments inside it") {
	const String master = "[Audiobus.Master]\n; master volume\nvolume_db = 0.0\nmuted=false\n; end of master\n\n";
	const String music = "; the music bus\n[Audiobus.Music]\nvolume_db=-6.0\n; music is loud\nmuted=true\n\n";
	const String text = "; audio settings\n" + master + music + "; the window\n[Window]\n; size\nwidth=1280\n";
	const Ref<TextFile> ini = make_ini(text);
	const Vector<Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 2);
	Ref<FileDataTable> table = FileDataTable::create(ini, locations[0]);
	REQUIRE(table->get_row_count() == 2);

	// A changed value changes its line only. The cells are text as written: the new text is `-3.0`.
	table->get_table()->set_cell(1, table->find_column("volume_db"), "-3.0");
	table->flush();
	String expected = text.replace("volume_db=-6.0", "volume_db=-3.0");
	CHECK(ini->get_text() == expected);

	// A removed row takes its section with it; the comments of the others stay.
	table->get_table()->remove_rows(0);
	table->flush();
	expected = expected.replace(master, "");
	CHECK(ini->get_text() == expected);

	// The one-row table keeps the comment above its key.
	Ref<FileDataTable> window = FileDataTable::create(ini, locations[1]);
	window->get_table()->set_cell(0, window->find_column("width"), 1920);
	window->flush();
	CHECK(ini->get_text() == expected.replace("width=1280", "width=1920"));
}

TEST_CASE("[FileDataTable] INI: new keys follow the column order, not the order of the edits") {
	const Ref<TextFile> ini = make_ini("[Audiobus.Music]\nvolume_db=-6.0\nmute=true\nsolo=false\nbus=2\n\n[Audiobus.Master]\n; first\nvolume_db=0.0\nbus=1\n");
	const Vector<Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 1);
	Ref<FileDataTable> table = FileDataTable::create(ini, locations[0]);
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
	CHECK(ini->get_text().ends_with("[Audiobus.Master]\n; first\nvolume_db=0.0\nmute=false\nsolo=true\nbus=1\n"));
}

TEST_CASE("[FileDataTable] INI: one table per section prefix") {
	const String text = "; heroes\n[Heroes.knight]\nhp=100\n\n[Heroes.archer]\nhp=80\nbow=true\n\n; the window\n[Window]\nwidth=1280\n";
	const Ref<TextFile> ini = make_ini(text);
	const Vector<Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 2);
	CHECK(locations[0].key == Variant("Heroes"));
	CHECK(locations[0].row_count == 2);
	CHECK(locations[1].key == Variant("Window"));
	CHECK(locations[1].row_count == 1);
	CHECK_FALSE(EditorDataDocument::can_open_automatically(ini));

	Ref<FileDataTable> table = FileDataTable::create(ini, locations[0]);
	CHECK(table->get_column_name(0) == StringName("Key"));
	CHECK(table->find_column("hp") == 1);
	CHECK(table->get_column_type(1) == Variant::STRING); // No layout: the text as written.
	CHECK(table->get_cell(1, 0) == Variant("archer"));
	CHECK(table->get_cell(1, 2) == Variant("true"));
	CHECK_FALSE(table->has_cell(0, 2));
	CHECK(ini->get_text() == text);
	table->flush();
	const String snapshot = table->get_kept_text();
	CHECK(snapshot == text);

	// The Key column renames the section; the other table and the comments of the file stay.
	table->get_table()->set_cell(1, 0, "ranger");
	table->flush();
	CHECK(Dictionary(ini->get("data")).keys() == Array({ "Heroes.knight", "Heroes.ranger", "Window" }));
	CHECK(ini->get_text().contains("[Heroes.ranger]\nhp=80\n"));
	table->get_table()->set_cell(0, 1, 120);
	table->flush();
	CHECK(ini->get_text().begins_with("; heroes\n[Heroes.knight]\nhp=120\n"));
	CHECK(ini->get_text().ends_with("\n\n; the window\n[Window]\nwidth=1280\n"));
	table->get_table()->insert_row(1);
	table->flush();
	CHECK(Dictionary(ini->get("data")).has("Heroes.new_key"));
	CHECK(table->set_kept_text(snapshot));
	CHECK(ini->get_text() == text);
	CHECK(table->get_cell(1, 0) == Variant("archer"));

	// The one-row table stays one section.
	Ref<FileDataTable> window = FileDataTable::create(ini, locations[1]);
	CHECK(window->get_row_count() == 1);
	CHECK(window->find_column("Key") == -1);
	window->get_table()->set_cell(0, window->find_column("width"), 1920);
	window->flush();
	CHECK(ini->get_text() == text.replace("width=1280", "width=1920"));

	// A list keeps its separator: renumbered after a removal.
	const Ref<TextFile> items = make_ini("[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n");
	const Vector<Location> list_locations = FileDataTable::find(items);
	REQUIRE(list_locations.size() == 1);
	CHECK(list_locations[0].key == Variant("items"));
	Ref<FileDataTable> list = FileDataTable::create(items, list_locations[0]);
	CHECK(list->get_column_count() == 1);
	CHECK(list->get_cell(1, 0) == Variant("shield"));
	list->get_table()->remove_rows(0);
	list->flush();
	CHECK(Dictionary(items->get("data"))["items"] == Variant(Array{ Dictionary{ { "name", "shield" } } }));
	list->get_table()->add_row(Dictionary{ { "name", "bow" } });
	list->flush();
	CHECK(Dictionary(Array(Dictionary(items->get("data"))["items"])[1])["name"] == Variant("bow"));

	ini->set_text(ini->get_text().replace("[Heroes.knight]\n", "[Heroes.knight]\nmp=5\n"));
	table->reload();
	CHECK(table->find_column("mp") != -1);
}

TEST_CASE("[FileDataTable] Document of XML: list elements") {
	const String text = R"(<units><unit id="knight"><hp>100</hp></unit><unit id="archer"/></units>)";
	const Ref<TextFile> xml = make_xml(text);
	const Vector<Location> locations = FileDataTable::find(xml);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].name == "units");
	CHECK(locations[0].row_count == 2);
	CHECK(EditorDataDocument::can_open_automatically(xml));

	// Attributes, then text-only child elements.
	Ref<FileDataTable> table = FileDataTable::create(xml, locations[0]);
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == StringName("id"));
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 1) == Variant(100)); // Texts that write back unchanged are typed (#729).
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(xml->get_text() == text);
	table->flush();
	const String snapshot = table->get_kept_text();

	// A new cell takes the kind of its column.
	table->get_table()->set_cell(1, 1, "80");
	table->flush();
	const Array children = Dictionary(xml->get("data"))["children"];
	const Dictionary first_archer = children[1];
	CHECK(Dictionary(first_archer["attributes"]).size() == 1);
	CHECK(Array(first_archer["children"]).size() == 1);
	table->get_table()->set_cell(1, 0, "ranger");
	table->flush();
	const Dictionary archer = Array(Dictionary(xml->get("data"))["children"])[1];
	CHECK(String(Dictionary(archer["attributes"])["id"]) == "ranger");
	// New rows follow the last row.
	table->get_table()->add_row(Dictionary{ { "id", "mage" } });
	table->flush();
	const Array next_children = Dictionary(xml->get("data"))["children"];
	REQUIRE(next_children.size() == 3);
	CHECK(String(Dictionary(next_children[2])["name"]) == "unit");

	CHECK(table->set_kept_text(snapshot));
	CHECK(xml->get_text() == text);
	CHECK(table->get_row_count() == 2);

	// The tag is escaped like the codec's: `Max HP` is a column, `Max_x0020_HP` the element.
	const Ref<TextFile> escaped = make_xml(R"(<units><unit><Max_x0020_HP>5</Max_x0020_HP></unit><unit><Max_x0020_HP>6</Max_x0020_HP></unit></units>)");
	Ref<FileDataTable> escaped_table = open_table(escaped);
	CHECK(escaped_table->get_column_name(0) == StringName("Max HP"));
	escaped_table->get_table()->set_cell(0, 0, "7");
	escaped_table->flush();
	CHECK(escaped->get_text().contains("<Max_x0020_HP>7</Max_x0020_HP>"));

	// Same-tag children further down; reload after `changed`.
	const Ref<TextFile> nested = make_xml(R"(<data><units><unit id="a"/><unit id="b"/><unit id="c"/></units></data>)");
	const Vector<Location> nested_locations = FileDataTable::find(nested);
	REQUIRE(nested_locations.size() == 1);
	CHECK(nested_locations[0].name == "data/units");
	xml->set_text(nested->get_text());
	CHECK(table->get_row_count() == 0); // No <units> under the root any more.
	CHECK(FileDataTable::create(xml, nested_locations[0])->get_row_count() == 3);
}

TEST_CASE("[FileDataTable] An edit of one container keeps the rest of every file") {
	// INI: the text outside the edited section is byte for byte the same.
	const Ref<TextFile> ini = make_ini("; head\n[player]\nhp=100\n\n; the list\n[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n");
	Ref<FileDataTable> items = open_table(ini, 1); // The tables player and items.
	REQUIRE(items->get_row_count() == 2);
	items->get_table()->set_cell(1, 0, "bow");
	items->flush();
	CHECK(ini->get_text() == "; head\n[player]\nhp=100\n\n; the list\n[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"bow\"\n");

	// XML: the declaration, the comment, the other elements and the indentation stay.
	const Ref<TextFile> xml = make_xml("<?xml version=\"1.0\"?>\n<!-- The game. -->\n<root>\n\t<title>Game</title>\n\t<units>\n\t\t<unit id=\"a\"/>\n\t\t<unit id=\"b\"/>\n\t</units>\n</root>\n");
	Ref<FileDataTable> units = open_table(xml);
	REQUIRE(units->get_row_count() == 2);
	units->get_table()->set_cell(1, 0, "c");
	units->flush();
	const String xml_text = xml->get_text();
	CHECK(xml_text.contains("<!-- The game. -->"));
	CHECK(xml_text.contains("\n\t<title>Game</title>\n"));
	CHECK(xml_text.contains("\n\t\t<unit id=\"a\"/>\n\t\t<unit id=\"c\"/>\n"));
	CHECK_FALSE(xml_text.contains("\"b\""));

	// JSON: the other keys keep their values and their order.
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"a": 1, "list": [{"x": 1}, {"x": 2}], "b": {"c": [true, null]}, "z": "end"})", true) == OK);
	Ref<FileDataTable> list = open_table(json);
	list->get_table()->set_cell(0, 0, 5);
	list->flush();
	const Dictionary data = json->get_data();
	CHECK(Array(data.keys()) == Array({ "a", "list", "b", "z" }));
	CHECK(double(data["a"]) == 1.0);
	CHECK(double(Dictionary(Array(data["list"])[0])["x"]) == 5.0);
	CHECK(Variant(data["b"]) == Variant(Dictionary{ { "c", Array({ true, Variant() }) } }));
	CHECK(String(data["z"]) == "end");
}

TEST_CASE("[FileDataTable] Document of JSON: rows of a plain list") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"tags": [1, 2, 3]})", true) == OK);
	FileDataTable::Location location;
	location.key = "tags";
	Ref<FileDataTable> table = FileDataTable::create(json, location);
	REQUIRE(table->get_row_count() == 3);
	table->get_table()->add_row(Dictionary{ { "value", 4 } });
	table->flush();
	CHECK(json->get_parsed_text() == R"({"tags": [1,2,3,4]})"); // Stays a list of plain values; the JSON of Godot reads numbers as floats.
	// A new row without a value is a null element, not an empty record.
	table->get_table()->add_row();
	table->flush();
	const Array tags = Dictionary(json->get_data())["tags"];
	REQUIRE(tags.size() == 5);
	CHECK(tags[4].get_type() == Variant::NIL);
	CHECK(double(tags[3]) == 4.0);
}

TEST_CASE("[FileDataTable] An empty column stays over a reload, so column operations undo in order (#873)") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[\n\t{ \"name\": \"knight\", \"hp\": 100 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n", true) == OK);
	Ref<FileDataTable> table = open_table(json);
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

TEST_CASE("[FileDataTable] Empty cells keep the column order of a CSV") {
	const Ref<TextFile> csv = make_csv("id,note,hp,empty\n1,,5,\n2,old,6,\n");
	REQUIRE(csv.is_valid());
	Ref<FileDataTable> table = open_table(csv);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_column_count() == 4);
	CHECK(table->get_column_name(1) == StringName("note"));
	CHECK(table->get_column_name(3) == StringName("empty"));
	table->get_table()->set_cell(0, 2, "7");
	table->flush();
	CHECK(csv->get_text() == "id,note,hp,empty\n1,,7,\n2,old,6,\n");
	table->get_table()->erase_cell(1, 1);
	table->flush();
	CHECK(csv->get_text() == "id,note,hp,empty\n1,,7,\n2,,6,\n");
	table->get_table()->set_cell(1, 3, "new");
	table->flush();
	CHECK(csv->get_text() == "id,note,hp,empty\n1,,7,\n2,,6,new\n");
	// A column without a cell can be added and removed too.
	table->get_table()->add_column("later", Variant::STRING);
	table->flush();
	CHECK(csv->get_text() == "id,note,hp,empty,later\n1,,7,,\n2,,6,new,\n");
	table->get_table()->remove_column(1);
	table->flush();
	CHECK(csv->get_text() == "id,hp,empty,later\n1,7,,\n2,6,new,\n");
	CHECK(table->get_column_count() == 4);
}

TEST_CASE("[FileDataTable] Localization catalog") {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	catalog->add_locale("de");
	catalog->add_key("hello");
	catalog->set_text("hello", "en", "Hello");
	catalog->add_key("apple");
	catalog->set_plural_key("apple", "apples");
	catalog->set_plural_texts("apple", "en", PackedStringArray({ "apple", "apples" }));
	CHECK(FileDataTablesDock::can_open_automatically(catalog.ptr())); // In the Tables dock (#481).

	Ref<FileDataTable> table = open_table(catalog);
	REQUIRE(table.is_valid());
	CHECK(table->is_resource_table());
	CHECK(table->get_column_name(0) == StringName("key"));
	CHECK(table->get_column_name(1) == StringName("context"));
	CHECK(table->get_column_name(2) == StringName("plural"));
	const int en = table->find_column("en");
	const int de = table->find_column("de");
	REQUIRE(en >= 0);
	REQUIRE(de >= 0);
	CHECK(table->find_column("notes") >= 0);
	CHECK(table->get_row_count() == 3); // The plural form of "apple" is a row.
	CHECK(table->get_cell(0, en) == Variant("Hello"));
	CHECK(table->get_cell(1, en) == Variant("apple"));
	CHECK(table->get_cell(2, en) == Variant("apples"));
	CHECK(table->get_cell(2, table->find_column("plural")) == Variant("1"));
	CHECK(table->get_kept_text().is_empty()); // No text: undo reverts the operations.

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
	// So does a row with a text and no key yet.
	table->get_table()->set_cell(4, en, "Typed first");
	table->flush();
	catalog->set_text("late", "en", "Later");
	REQUIRE(table->get_row_count() == 5);
	CHECK(table->get_cell(4, en) == Variant("Typed first"));
	table->get_table()->remove_rows(4);
	table->flush();

	// A key twice is not applied and not printed as an error; the dock shows the reason.
	const int rows = table->get_row_count();
	table->get_table()->add_row(Dictionary({ { "key", "hi" }, { "en", "Twice" } }));
	table->flush();
	CHECK(table->get_row_count() == rows + 1);
	CHECK(catalog->get_text("hi", "en") != "Twice");
	CHECK_MESSAGE(table->get_last_error_message().contains("\"hi\" twice"), table->get_last_error_message());
	CHECK(table->take_last_error() == ERR_INVALID_DATA);
	table->get_table()->remove_rows(rows);
	table->flush();
	CHECK(table->get_last_error() == OK);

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
	// A locale that left the catalog leaves the table, also without a text.
	catalog->remove_locale("it");
	CHECK(table->find_column("it") == -1);
}

TEST_CASE("[FileDataTable] A refused key puts the cell back, also behind a waiting row") {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	for (const char *key : { "a", "b", "c" }) {
		catalog->set_text(key, "en", String(key).to_upper());
	}
	Ref<FileDataTable> table = open_table(catalog);
	REQUIRE(table.is_valid());
	const int en = table->find_column("en");
	table->get_table()->apply_operation(DataOperation::insert_rows(1, TypedArray<Dictionary>({ Dictionary({ { "en", "waits" } }) })));
	table->flush();
	table->get_table()->set_cell(3, 0, "a");
	table->flush();
	CHECK(table->take_last_error() == ERR_INVALID_DATA);
	REQUIRE(table->get_row_count() == 4);
	CHECK(table->get_cell(0, 0) == Variant("a"));
	CHECK(table->get_cell(1, en) == Variant("waits")); // At its place.
	CHECK(table->get_cell(2, 0) == Variant("b"));
	CHECK(table->get_cell(3, 0) == Variant("c"));
	CHECK(catalog->get_key_count() == 3);
}

TEST_CASE("[FileDataTable][CSV][Measure] One cell edit in a sparse CSV of 1 MB (#879)") {
	const int column_count = 60;
	String text = "id";
	for (int column = 1; column < column_count; column++) {
		text += ",column" + itos(column);
	}
	text += "\n";
	int row_count = 0;
	while (text.length() < 1024 * 1024) {
		text += itos(row_count);
		for (int column = 1; column < column_count; column++) {
			text += (column + row_count) % 10 == 0 ? ",value" + itos(row_count) : String(",");
		}
		text += "\n";
		row_count++;
	}
	Ref<TextFile> file;
	file.instantiate();
	file->set_path("res://sparse.csv");
	file->set_text(text);
	Ref<FileDataTable> table = open_table(file);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_row_count() == row_count);
	for (int i = 0; i < 2; i++) {
		const int column = i % 2 == 0 ? 10 : 11; // Row 0: a filled and an empty cell.
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		table->get_table()->set_cell(0, column, "new" + itos(i));
		table->flush();
		MESSAGE(vformat("MEASURE sparse CSV (%d chars, %d rows, %d columns), %s cell: %d us", text.length(), row_count, column_count, i % 2 == 0 ? "filled" : "empty", OS::get_singleton()->get_ticks_usec() - start));
		CHECK(table->take_last_error() == OK);
	}
	CHECK(file->get_text() == text.replace_first(",value0,,", ",new0,new1,"));
}

TEST_CASE("[FileDataTable] Resource catalogs and the other resources with a table") {
	Ref<ResourceLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->set_localized_path("res://logo.png", "de", "res://logo_de.png");
	catalog->set_expected_type("res://logo.png", "Texture2D");
	Ref<FileDataTable> paths = open_table(catalog);
	REQUIRE(paths.is_valid());
	const int type = paths->find_column("type");
	REQUIRE(type == 2);
	CHECK(paths->get_cell(0, type) == Variant("Texture2D"));
	paths->get_table()->set_cell(0, paths->find_column("de"), "res://logo_de2.png");
	paths->flush();
	CHECK(catalog->get_localized_path("res://logo.png", "de") == "res://logo_de2.png");
	CHECK(catalog->get_expected_type("res://logo.png") == StringName("Texture2D"));

	Ref<Achievements> achievements;
	achievements.instantiate();
	Ref<TextInsertionValues> values;
	values.instantiate();
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	Ref<Statistics> statistics;
	statistics.instantiate();
	Ref<PCKPackage> package;
	package.instantiate();
	REQUIRE(package->add_file_from_buffer("a.txt", Vector<uint8_t>({ 1, 2 })) == OK);
	for (const Ref<Resource> &resource : { Ref<Resource>(achievements), Ref<Resource>(values), Ref<Resource>(catalog), Ref<Resource>(statistics), Ref<Resource>(package) }) {
		CHECK(FileDataTablesDock::can_show(resource.ptr()));
		CHECK(FileDataTablesDock::can_open_automatically(resource.ptr()));
		CHECK_FALSE(FileDataTreeDock::can_open_automatically(resource.ptr()));
		CHECK(EditorDataDocument::get_for(resource).is_valid());
	}
	CHECK(FileDataTablesDock::can_show(subtitle.ptr()));
	CHECK_FALSE(FileDataTablesDock::can_open_automatically(subtitle.ptr())); // The Subtitles dock edits it.
	Ref<Resource> plain;
	plain.instantiate();
	CHECK_FALSE(FileDataTablesDock::can_show(plain.ptr()));
	CHECK(EditorDataDocument::get_for(plain).is_null());

	Ref<FileDataTable> counters = open_table(statistics);
	REQUIRE(counters.is_valid());
	counters->get_table()->add_row(Dictionary({ { "id", "kills" }, { "display_name", "Kills" }, { "value_type", "int" } }));
	counters->flush();
	CHECK(counters->take_last_error() == OK);
	CHECK(Ref<DataTable>(statistics->to_data_table())->get_row_count() == 1);
	Ref<FileDataTable> files = open_table(package);
	REQUIRE(files.is_valid());
	REQUIRE(files->get_row_count() == 1);
	files->get_table()->set_cell(0, files->find_column("destination_path"), "res://b.txt");
	files->flush();
	CHECK(files->take_last_error() == OK);
	CHECK(package->has_file("b.txt"));
	CHECK_FALSE(package->has_file("a.txt"));

	// An edit lands in the resource; a refused one says why.
	Ref<FileDataTable> table = open_table(achievements);
	REQUIRE(table.is_valid());
	table->get_table()->add_row(Dictionary({ { "id", "first_win" }, { "display_name", "First Win" } }));
	table->flush();
	CHECK(table->take_last_error() == OK);
	CHECK(Ref<DataTable>(achievements->to_data_table())->get_row_count() == 1);
	table->get_table()->add_row(Dictionary({ { "id", "first_win" } }));
	ERR_PRINT_OFF;
	table->flush();
	ERR_PRINT_ON;
	CHECK(table->get_last_error() != OK);
	CHECK(Ref<DataTable>(achievements->to_data_table())->get_row_count() == 1);
}

#ifdef MODULE_PARQUET_ENABLED
// An edit as the dock makes it: a cell by row id and column id.
static Error set_cell_change(const Ref<DataTableView> &p_view, int p_row_id, int p_column_id, const Variant &p_value) {
	Array cell;
	cell.push_back(p_value);
	Array changes;
	changes.push_back(cell);
	return p_view->set_cell_changes(PackedInt32Array({ p_row_id }), PackedInt32Array({ p_column_id }), changes);
}

// 5200 drops in groups of 1000 records with gzip, opened for changes.
struct ParquetChanges {
	static constexpr int ROWS = 5200;
	String path = TestUtils::get_temp_path("file_data_table.parquet");
	Ref<DataTableView> view;
	Ref<FileDataTable> table;
	PackedByteArray bytes;

	ParquetChanges() {
		Array records;
		for (int i = 0; i < ROWS; i++) {
			Dictionary record({ { "item_name", vformat("Item %d", i) }, { "level", i % 50 }, { "price", i } });
			if (i % 10 == 9) {
				record.erase("level");
			}
			records.push_back(record);
		}
		Ref<ParquetOptions> options;
		options.instantiate();
		options->set_records_per_group(1000);
		options->set_compression(ParquetOptions::COMPRESSION_GZIP);
		REQUIRE(ParquetSerializer::serialize_to_file(path, records, options) == OK);
		bytes = FileAccess::get_file_as_bytes(path);
		view.instantiate();
		view->set_threaded(false);
		REQUIRE(view->open(path) == OK);
		table.instantiate();
		REQUIRE(table->use_view(view) == OK);
	}
	// Runs the job to its end in small steps; returns their number.
	int finish() {
		int steps = 1;
		while (!table->work_job(1)) {
			steps++;
			CHECK(table->get_job_progress() <= 1.0f);
		}
		return steps;
	}
	void change_price_and_add_rare() {
		CHECK(set_cell_change(view, 5001, 2, 20) == OK);
		CHECK(table->insert_column(3, "rare", Variant::BOOL) == OK);
		CHECK(set_cell_change(view, 5001, 3, true) == OK);
	}
	void check_untouched() {
		CHECK(FileAccess::get_file_as_bytes(path) == bytes);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		CHECK(view->is_modified());
		CHECK(view->get_row_values(5001) == Dictionary({ { "item_name", "Item 5001" }, { "level", 1 }, { "price", 20 }, { "rare", true } }));
	}
	~ParquetChanges() {
		table.unref();
		view->close();
		DirAccess::remove_absolute(path);
	}
};

TEST_CASE("[FileDataTable][Parquet] Save writes the changes of all pages, group by group (REQ-23, REQ-25)") {
	ParquetChanges changes;
	const Ref<FileDataTable> &table = changes.table;
	const Ref<DataTableView> &view = changes.view;
	changes.change_price_and_add_rare();
	CHECK(table->rename_column(0, "item") == OK);
	CHECK(table->move_column(2, 0) == OK);
	CHECK(table->get_column_name(0) == StringName("price"));
	CHECK(view->remove_row_ids(PackedInt32Array({ 0 })).size() == 1);
	CHECK(view->insert_row_at(0, Dictionary({ { "item", "New" }, { "rare", false } })) == ParquetChanges::ROWS);
	CHECK(changes.view->is_modified());
	CHECK(FileAccess::get_file_as_bytes(changes.path) == changes.bytes); // Only Save writes.

	REQUIRE(table->start_save() == OK);
	CHECK(table->is_job_running());
	CHECK(set_cell_change(view, 1, 0, 3) == ERR_BUSY);
	CHECK(table->start_save() == ERR_BUSY);
	CHECK(table->rename_column(0, "cost") == ERR_BUSY);
	CHECK(table->start_count(0, Variant::STRING) == ERR_BUSY);
	CHECK(table->get_last_error() == ERR_BUSY); // Of the refused call, not of the Save.
	CHECK(changes.finish() > 5);
	CHECK(table->get_last_error() == OK);
	CHECK_FALSE(table->is_job_running());
	CHECK_FALSE(view->is_modified());
	CHECK(table->get_column_count() == 4);
	CHECK(view->get_row_values(5001).get("price", 0) == Variant(20));

	const Ref<ParquetReader> reader = ParquetReader::open(changes.path);
	REQUIRE(reader->is_open());
	CHECK(reader->get_record_count() == ParquetChanges::ROWS);
	CHECK(reader->get_compression() == ParquetOptions::COMPRESSION_GZIP);
	CHECK(reader->get_records_per_group() == 1000);
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	REQUIRE(columns.size() == 4);
	CHECK(Ref<DataLayoutColumn>(columns[0])->get_name() == StringName("price"));
	CHECK(Ref<DataLayoutColumn>(columns[3])->get_value_type() == Variant::BOOL);
	const Array records = reader->read_records(ParquetChanges::ROWS);
	REQUIRE(records.size() == ParquetChanges::ROWS);
	CHECK(records[0] == Variant(Dictionary({ { "item", "New" }, { "rare", false } })));
	CHECK(records[1] == Variant(Dictionary({ { "price", 1 }, { "item", "Item 1" }, { "level", 1 } })));
	CHECK(records[9] == Variant(Dictionary({ { "price", 9 }, { "item", "Item 9" } })));
	CHECK(records[5001] == Variant(Dictionary({ { "price", 20 }, { "item", "Item 5001" }, { "level", 1 }, { "rare", true } })));
}

#ifdef DEBUG_ENABLED // Else the memory is not counted.
TEST_CASE("[FileDataTable][Parquet] Save never holds the whole file in memory (REQ-25)") {
	static constexpr int ROWS = 20000;
	const String path = TestUtils::get_temp_path("file_data_table_memory.parquet");
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(1000);
	{
		Array records;
		for (int i = 0; i < ROWS; i++) {
			records.push_back(Dictionary({ { "item_name", vformat("Item %d", i) }, { "level", i % 50 }, { "price", i } }));
		}
		REQUIRE(ParquetSerializer::serialize_to_file(path, records, options) == OK);
	}
	uint64_t before = Memory::get_mem_usage();
	int64_t whole = 0;
	{
		const Array records = ParquetReader::open(path)->read_records(ROWS);
		CHECK(records.size() == ROWS);
		whole = int64_t(Memory::get_mem_usage()) - int64_t(before);
	}

	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	REQUIRE(view->open(path) == OK);
	Ref<FileDataTable> table;
	table.instantiate();
	REQUIRE(table->use_view(view) == OK);
	CHECK(set_cell_change(view, 15001, 2, 20) == OK);
	before = Memory::get_mem_usage();
	REQUIRE(table->start_save() == OK);
	int64_t most = 0;
	while (!table->work_job(1)) {
		most = MAX(most, int64_t(Memory::get_mem_usage()) - int64_t(before));
	}
	CHECK(table->get_last_error() == OK);
	INFO("Save: ", most, " bytes, all records: ", whole, " bytes");
	CHECK(most > 0);
	CHECK(most < whole / 4); // One group is a 20th of the file.
	CHECK(view->get_row_values(15001).get("price", 0) == Variant(20));
	table.unref();
	view->close();
	DirAccess::remove_absolute(path);
}
#endif // DEBUG_ENABLED

TEST_CASE("[FileDataTable][Parquet] A cancelled or failed Save leaves the file and the changes (REQ-18, REQ-24)") {
	ParquetChanges changes;
	const Ref<FileDataTable> &table = changes.table;
	changes.change_price_and_add_rare();

	REQUIRE(table->start_save() == OK);
	CHECK_FALSE(table->work_job(1));
	CHECK(FileAccess::exists(changes.path + ".tmp"));
	table->cancel_job();
	changes.check_untouched();

	// A folder is where the new file should be.
	REQUIRE(DirAccess::make_dir_absolute(changes.path + ".tmp") == OK);
	ERR_PRINT_OFF;
	CHECK(table->start_save() != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(table->get_last_error_message().is_empty());
	CHECK_FALSE(table->is_job_running());
	DirAccess::remove_absolute(changes.path + ".tmp");
	changes.check_untouched();

	// Another program changes the file while it is saved.
	REQUIRE(table->start_save() == OK);
	{
		const Ref<FileAccess> file = FileAccess::open(changes.path, FileAccess::READ_WRITE);
		REQUIRE(file.is_valid());
		file->seek_end();
		file->store_8(0);
	}
	changes.finish();
	CHECK(table->get_last_error() == ERR_FILE_CORRUPT);
	CHECK(table->start_save() == ERR_FILE_CORRUPT);
	changes.bytes.push_back(0);
	changes.check_untouched();
}

TEST_CASE("[FileDataTable][Parquet] Another type counts the values that do not fit, undo gives them back (REQ-23)") {
	ParquetChanges changes;
	const Ref<FileDataTable> &table = changes.table;
	const Ref<DataTableView> &view = changes.view;
	CHECK(set_cell_change(view, 3, 0, "12") == OK);
	CHECK(view->remove_row_ids(PackedInt32Array({ 4 })).size() == 1);
	REQUIRE(table->start_count(0, Variant::INT) == OK);
	CHECK_FALSE(table->work_job(1));
	CHECK(table->start_count(2, Variant::STRING) == ERR_BUSY); // Refused: the first one counts on.
	CHECK(changes.finish() > 5);
	CHECK(table->get_last_error() == OK);
	CHECK(table->get_misfit_count() == ParquetChanges::ROWS - 2);
	REQUIRE(table->start_count(2, Variant::STRING) == OK);
	changes.finish();
	CHECK(table->get_misfit_count() == 0);

	const Array before = table->get_column_state();
	CHECK(table->change_column_type(0, Variant::INT) == OK);
	CHECK(table->get_cell(3, 0) == Variant(12));
	CHECK_FALSE(table->has_cell(2, 0));
	CHECK(table->set_column_state(before) == OK);
	CHECK(table->get_cell(3, 0) == Variant("12"));
	CHECK(table->get_cell(2, 0) == Variant("Item 2"));

	CHECK(table->rename_column(0, "price") == ERR_ALREADY_EXISTS);
	CHECK_FALSE(table->take_last_error() == OK);
	CHECK(table->change_column_type(0, Variant::COLOR) == ERR_INVALID_PARAMETER);
	CHECK(table->remove_column(0) == OK);
	CHECK(table->remove_column(0) == OK);
	CHECK(table->remove_column(0) == ERR_INVALID_PARAMETER);
	CHECK(table->get_column_count() == 1);
}

TEST_CASE("[FileDataTable][Parquet] Save keeps the group size of a file with one group (REQ-30)") {
	const String path = TestUtils::get_temp_path("file_data_table_group.parquet");
	Array records;
	for (int i = 0; i < 10; i++) {
		records.push_back(Dictionary({ { "level", i } }));
	}
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(100);
	REQUIRE(ParquetSerializer::serialize_to_file(path, records, options) == OK);
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	REQUIRE(view->open(path) == OK);
	Ref<FileDataTable> table;
	table.instantiate();
	REQUIRE(table->use_view(view) == OK);
	CHECK(set_cell_change(view, 3, 0, 42) == OK);
	REQUIRE(table->start_save() == OK);
	while (!table->work_job(1000)) {
	}
	CHECK(table->get_last_error() == OK);

	const Ref<ParquetReader> reader = ParquetReader::open(path);
	REQUIRE(reader->is_open());
	CHECK(reader->get_records_per_group() == 100);
	CHECK(reader->read_records(20).size() == 10);
	reader->close();
	table.unref();
	view->close();
	DirAccess::remove_absolute(path);
}
#endif // MODULE_PARQUET_ENABLED

} // namespace TestFileDataTable

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
