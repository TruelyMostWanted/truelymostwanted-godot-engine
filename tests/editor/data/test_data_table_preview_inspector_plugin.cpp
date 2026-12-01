/**************************************************************************/
/*  test_data_table_preview_inspector_plugin.cpp                          */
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

TEST_FORCE_LINK(test_data_table_preview_inspector_plugin)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "editor/data/data_table_preview_inspector_plugin.h"

namespace TestDataTablePreviewInspectorPlugin {

using Preview = DataTablePreview;

static Dictionary record(const String &p_name, double p_hp, bool p_flying = false) {
	Dictionary result;
	result["name"] = p_name;
	result["hp"] = p_hp;
	result["flying"] = p_flying;
	return result;
}

TEST_CASE("[DataTablePreview] Finds the table of the data") {
	Preview::Shape shape;
	// A list of records at the root.
	Array list;
	list.push_back(record("Slime", 12));
	list.push_back(record("Bat", 6, true));
	REQUIRE(Preview::find_records(list, shape));
	CHECK(shape.row_count == 2);
	CHECK(shape.name.is_empty());
	CHECK_FALSE(shape.keyed);

	// A dictionary of records at the root: one row per entry.
	Dictionary map;
	map["slime"] = record("Slime", 12);
	map["bat"] = record("Bat", 6);
	map["boss"] = record("Boss", 100);
	REQUIRE(Preview::find_records(map, shape));
	CHECK(shape.row_count == 3);
	CHECK(shape.keyed);

	// The only key of the document.
	Dictionary document;
	document["enemies"] = list;
	REQUIRE(Preview::find_records(document, shape));
	CHECK(shape.name == "enemies");
	CHECK(shape.row_count == 2);

	// Other content next to the table: the first table at the root.
	Dictionary mixed;
	mixed["version"] = 3;
	Array tags;
	tags.push_back("a");
	tags.push_back("b");
	mixed["tags"] = tags;
	mixed["enemies"] = list;
	mixed["boss"] = Variant();
	REQUIRE(Preview::find_records(mixed, shape));
	CHECK(shape.name == "enemies");

	// No table.
	CHECK_FALSE(Preview::find_records(Variant(), shape));
	CHECK_FALSE(Preview::find_records(42, shape));
	CHECK_FALSE(Preview::find_records(Array(), shape));
	CHECK_FALSE(Preview::find_records(Dictionary(), shape));
	CHECK_FALSE(Preview::find_records(tags, shape));
	Array one_plain = list.duplicate();
	one_plain.push_back(7);
	CHECK_FALSE(Preview::find_records(one_plain, shape)); // One element is no record.
}

TEST_CASE("[DataTablePreview] Takes the columns and types of the first rows and only the first rows") {
	Array list;
	for (int i = 0; i < 250; i++) {
		list.push_back(record(vformat("unit_%d", i), i, i % 2 == 0));
	}
	Preview::Shape shape;
	REQUIRE(Preview::find_records(list, shape));
	const Ref<DataTable> table = Preview::create_table(shape, false);
	CHECK(table->get_row_count() == Preview::PREVIEW_ROWS);
	REQUIRE(table->get_column_count() == 3);
	CHECK(table->get_column_name(0) == "name");
	CHECK(table->get_column_type(0) == Variant::STRING);
	CHECK(table->get_column_type(1) == Variant::FLOAT);
	CHECK(table->get_column_type(2) == Variant::BOOL);
	CHECK(table->get_cell(9, 0) == Variant("unit_9"));
	// The rows are counted from the list, not from the preview table.
	CHECK(shape.row_count == 250);
	CHECK(Preview::get_summary_text(shape, 3) == U"250 rows × 3 columns");

	// JSON reads every number as a float: a column of whole numbers is an int column.
	const Ref<DataTable> json_table = Preview::create_table(shape, true);
	CHECK(json_table->get_column_type(1) == Variant::INT);
	// Only the first rows are scanned: a fraction in the 251st row changes nothing.
	list.push_back(record("Half", 0.5));
	REQUIRE(Preview::find_records(list, shape));
	CHECK(Preview::create_table(shape, true)->get_column_type(1) == Variant::INT);
	Array fractions;
	fractions.push_back(record("Half", 0.5));
	fractions.push_back(record("One", 1));
	REQUIRE(Preview::find_records(fractions, shape));
	CHECK(Preview::create_table(shape, true)->get_column_type(1) == Variant::FLOAT);
}

TEST_CASE("[DataTablePreview] A dictionary of records gets the key as its first column") {
	Dictionary map;
	for (int i = 0; i < 30; i++) {
		map[vformat("unit_%d", i)] = record("Name", i);
	}
	Preview::Shape shape;
	REQUIRE(Preview::find_records(map, shape));
	const Ref<DataTable> table = Preview::create_table(shape, true);
	CHECK(table->get_row_count() == Preview::PREVIEW_ROWS);
	REQUIRE(table->get_column_count() == 4);
	CHECK(table->get_column_name(0) == "Key");
	CHECK(table->get_cell(0, 0) == Variant("unit_0"));
	CHECK(table->get_cell(9, 0) == Variant("unit_9"));
	CHECK(Preview::get_summary_text(shape, 4) == U"30 rows × 4 columns");
	// The key of the table in front, singular forms.
	Preview::Shape named;
	named.name = "units";
	named.row_count = 1;
	CHECK(Preview::get_summary_text(named, 1) == U"units: 1 row × 1 column");
	named.row_count = 100000;
	// The thousands separator follows the locale (set by other tests), so only the parts are checked.
	const String large = Preview::get_summary_text(named, 10);
	CHECK(large.begins_with("units: "));
	CHECK(large.contains("rows"));
	CHECK(large.ends_with("10 columns"));
}

TEST_CASE("[DataTablePreview] Records with different keys give the union of the columns") {
	Array list;
	Dictionary first;
	first["a"] = 1;
	Dictionary second;
	second["b"] = "x";
	second["a"] = 2;
	list.push_back(first);
	list.push_back(second);
	Preview::Shape shape;
	REQUIRE(Preview::find_records(list, shape));
	const Ref<DataTable> table = Preview::create_table(shape, false);
	REQUIRE(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == "a");
	CHECK(table->get_column_name(1) == "b");
	CHECK_FALSE(table->has_cell(0, 1));
	CHECK(table->has_cell(1, 1));
}

TEST_CASE("[DataTablePreview] Previews JSON and the text data formats, not CSV") {
	Ref<JSON> json;
	json.instantiate();
	Ref<CSV> csv;
	csv.instantiate();
	Ref<Resource> other;
	other.instantiate();
	CHECK(Preview::can_preview(json.ptr()));
	CHECK_FALSE(Preview::can_preview(csv.ptr()));
	CHECK_FALSE(Preview::can_preview(other.ptr()));
	Ref<DataTablePreviewInspectorPlugin> plugin;
	plugin.instantiate();
	CHECK(plugin->can_handle(json.ptr()));
	CHECK_FALSE(plugin->can_handle(csv.ptr()));

	REQUIRE(json->parse("{\"enemies\": [{\"name\": \"Slime\", \"hp\": 12}, {\"name\": \"Bat\", \"hp\": 6}]}") == OK);
	Preview::Shape shape;
	REQUIRE(Preview::find_records(Preview::get_data(json.ptr()), shape));
	CHECK(shape.name == "enemies");
	CHECK(shape.row_count == 2);
}

TEST_CASE("[DataTablePreview][Performance] 100 000 rows: the preview reads the first rows only") {
	Array list;
	for (int i = 0; i < 100000; i++) {
		Dictionary row;
		for (int column = 0; column < 10; column++) {
			row[vformat("column_%d", column)] = column % 3 == 0 ? Variant(vformat("text_%d", i)) : Variant(double(i + column));
		}
		list.push_back(row);
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	Preview::Shape shape;
	REQUIRE(Preview::find_records(list, shape));
	const Ref<DataTable> table = Preview::create_table(shape, true);
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(shape.row_count == 100000);
	CHECK(table->get_row_count() == Preview::PREVIEW_ROWS);
	CHECK(table->get_column_count() == 10);
	CHECK(usec < 50000); // The acceptance of #556 for the whole inspection; the preview itself is far below.
	MESSAGE(vformat("Shape and preview table of 100 000 rows x 10 columns: %d us.", usec));

	Dictionary map;
	for (int i = 0; i < 100000; i++) {
		map[vformat("unit_%d", i)] = list[i % 1000];
	}
	const uint64_t map_start = OS::get_singleton()->get_ticks_usec();
	REQUIRE(Preview::find_records(map, shape));
	const Ref<DataTable> map_table = Preview::create_table(shape, true);
	const uint64_t map_usec = OS::get_singleton()->get_ticks_usec() - map_start;
	CHECK(map_table->get_row_count() == Preview::PREVIEW_ROWS);
	MESSAGE(vformat("Same as a dictionary of 100 000 records: %d us.", map_usec));
}

} // namespace TestDataTablePreviewInspectorPlugin

#endif // TOOLS_ENABLED
