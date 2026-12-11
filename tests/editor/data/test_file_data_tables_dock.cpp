/**************************************************************************/
/*  test_file_data_tables_dock.cpp                                        */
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

TEST_FORCE_LINK(test_file_data_tables_dock)

#ifdef TOOLS_ENABLED

#include "core/io/csv_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "editor/data/data_file_table.h"
#include "editor/data/file_data_tables_dock.h"

namespace TestFileDataTablesDock {

static Ref<DataLayout> make_layout(const StringName &p_name, Variant::Type p_type) {
	Ref<DataLayoutColumn> column;
	column.instantiate();
	column->set_name(p_name);
	column->set_value_type(p_type);
	TypedArray<DataLayoutColumn> columns;
	columns.push_back(column);
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(columns);
	return layout;
}

TEST_CASE("[FileDataTablesDock] Names are cut in the middle") {
	CHECK(FileDataTablesDock::elide_middle("items.csv", 30) == "items.csv");
	const String elided = FileDataTablesDock::elide_middle("ed_json_serializer_options_long_name.json", 20);
	CHECK(elided.length() == 20);
	CHECK(elided.begins_with("ed_json_se"));
	CHECK(elided.ends_with("me.json"));
	CHECK(elided.contains(U"…"));
}

TEST_CASE("[FileDataTablesDock] A value fits a layout type when it converts") {
	CHECK(FileDataTablesDock::fits_type(3, Variant::INT));
	CHECK(FileDataTablesDock::fits_type("3", Variant::INT));
	CHECK(FileDataTablesDock::fits_type("3.5", Variant::FLOAT));
	CHECK(FileDataTablesDock::fits_type(2, Variant::FLOAT));
	CHECK(FileDataTablesDock::fits_type("true", Variant::BOOL));
	CHECK(FileDataTablesDock::fits_type("", Variant::INT)); // A gap.
	CHECK(FileDataTablesDock::fits_type("five", Variant::STRING));
	CHECK_FALSE(FileDataTablesDock::fits_type("five", Variant::INT));
	CHECK_FALSE(FileDataTablesDock::fits_type("maybe", Variant::BOOL));
	CHECK_FALSE(FileDataTablesDock::fits_type(2.5, Variant::INT));
}

TEST_CASE("[FileDataTablesDock] A cell that does not fit the layout is an issue") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": "kills", "value": 3}, {"id": "play_time", "value": "five"}, {"id": "coins"}])") == OK);
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, locations[0]);
	REQUIRE(file.is_valid());

	CHECK(FileDataTablesDock::find_misfits(file->get_table(), Ref<DataLayout>()).is_null());
	const Ref<DataTableValidation> issues = FileDataTablesDock::find_misfits(file->get_table(), make_layout("value", Variant::INT));
	REQUIRE(issues.is_valid());
	REQUIRE(issues->get_issue_count() == 1);
	CHECK(issues->get_issue_row(0) == 1);
	CHECK(issues->get_issue_column(0) == file->find_column("value"));
	CHECK(issues->get_issue_message(0).contains("five"));
}

TEST_CASE("[FileDataTablesDock] Columns come in order of first appearance") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2, "hp": 5}, {"name": "x", "id": 3}])") == OK);
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, locations[0]);
	REQUIRE(file.is_valid());
	REQUIRE(file->get_column_count() == 3);
	CHECK(file->get_column_name(0) == StringName("id"));
	CHECK(file->get_column_name(1) == StringName("hp"));
	CHECK(file->get_column_name(2) == StringName("name"));
	CHECK_FALSE(file->has_cell(0, 1)); // A missing value is an empty cell.
}

TEST_CASE("[FileDataTablesDock] A file with three tables lists all three") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"({"units": [{"id": 1}, {"id": 2}], "items": [{"id": 1}], "levels": [{"n": 1}, {"n": 2}, {"n": 3}], "version": 2})") == OK);
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 3);
	CHECK(locations[2].row_count == 3);
}

TEST_CASE("[FileDataTablesDock] Attributes of XML elements are the columns") {
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse(R"(<units><unit id="knight" hp="100"/><unit id="archer" armor="2"/></units>)") == OK);
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(xml);
	REQUIRE(locations.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(xml, locations[0]);
	REQUIRE(file.is_valid());
	REQUIRE(file->get_column_count() == 3);
	CHECK(file->get_column_name(0) == StringName("id"));
	CHECK(file->get_column_name(1) == StringName("hp"));
	CHECK(file->get_column_name(2) == StringName("armor"));
}

TEST_CASE("[FileDataTablesDock] A file above the size limit is shown as too large, without reading it") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2}])", true) == OK);
	CHECK_FALSE(DataFileTable::is_too_large(json));
	// A JSON string as long as the limit: the text is one character over it.
	const String big = "\"" + String("x").repeat(int(DataFileTable::AUTO_OPEN_SIZE) - 1) + "\"";
	REQUIRE(json->parse(big, true) == OK);
	CHECK(DataFileTable::is_too_large(json));
	CHECK(FileDataTablesDock::can_show(json.ptr())); // A scalar, but the dock takes it to say it is too large.
	CHECK_FALSE(DataFileTable::can_open_automatically(json));
}

TEST_CASE("[FileDataTablesDock] A one-record file opens as a table of one row") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1, "name": "solo"}])", true) == OK);
	CHECK(DataFileTable::can_open_automatically(json));
	const Vector<DataFileTable::Location> locations = DataFileTable::find_tables(json);
	REQUIRE(locations.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, locations[0]);
	REQUIRE(file.is_valid());
	CHECK(file->get_row_count() == 1);
	REQUIRE(json->parse("[]", true) == OK);
	CHECK_FALSE(DataFileTable::can_open_automatically(json)); // No record: the dock says that it holds no table.
}

TEST_CASE("[FileDataTablesDock] The dock shows files that hold a table") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2}])") == OK);
	CHECK(FileDataTablesDock::can_show(json.ptr()));
	REQUIRE(json->parse(R"(3)") == OK);
	CHECK_FALSE(FileDataTablesDock::can_show(json.ptr())); // A scalar is no table.
	Ref<CSV> csv;
	csv.instantiate();
	CHECK(FileDataTablesDock::can_show(csv.ptr())); // An empty CSV says why it is empty.
	CHECK(FileDataTablesDock::make_data(Ref<TextFile>(csv)) == Ref<TextDataFile>(csv));
}

TEST_CASE("[FileDataTablesDock] A layout is made from a table and gives the type suffixes") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": "a", "value": 1}])") == OK);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, DataFileTable::find_tables(json)[0]);
	const Ref<DataLayout> layout = FileDataTablesDock::layout_from_table(file->get_table());
	REQUIRE(layout->get_columns().size() == 2);
	const Ref<DataTableSchema> schema = FileDataTablesDock::layout_to_schema(layout);
	REQUIRE(schema.is_valid());
	CHECK(schema->get_column("value").is_valid());
	CHECK(FileDataTablesDock::get_type_suffix(Variant::INT, DataLayoutColumn::KIND_NONE) == "int");
	CHECK(FileDataTablesDock::get_type_suffix(Variant::STRING, DataLayoutColumn::KIND_NONE) == "String");
	CHECK(FileDataTablesDock::get_type_suffix(Variant::STRING, DataLayoutColumn::KIND_RESOURCE_PATH) == "path");
}

} // namespace TestFileDataTablesDock

#endif // TOOLS_ENABLED
