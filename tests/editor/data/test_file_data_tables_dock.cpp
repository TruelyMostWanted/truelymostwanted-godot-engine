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

#include "core/io/data_table.h"
#include "core/io/data_table_load_task.h"
#include "core/io/data_table_view.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_name_list.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/data/file_data_tree_dock.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/scene_string_names.h"
#include "tests/editor/data/large_text_dock.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For binary_layout, freetype.

#ifdef MODULE_PARQUET_ENABLED
#include "modules/parquet/editor/parquet_table_file.h"
#include "modules/parquet/parquet_deserializer.h"
#include "modules/parquet/parquet_serializer.h"
#endif
#ifdef MODULE_BINARY_LAYOUT_ENABLED
#include "modules/binary_layout/binary_layout.h"
#include "modules/binary_layout/binary_record_reader.h"
#include "modules/binary_layout/binary_record_writer.h"
#include "modules/binary_layout/editor/binary_record_file.h"
#endif

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED) && defined(MODULE_INI_ENABLED) && defined(MODULE_XML_ENABLED)
namespace TestFileDataTablesDock {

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

// A data file of a format class, also of a module (YAML, TOML), parsed from the text.
static Ref<Resource> make_format(const StringName &p_class, const String &p_text) {
	Ref<Resource> file = Object::cast_to<Resource>(ClassDB::instantiate(p_class));
	if (file.is_valid()) {
		EditorDataDocument::set_text_of(file, p_text);
		file->set_path_cache("res://test_file_data_tables_dock." + String(p_class).to_lower()); // The Tree dock edits a file with a path.
	}
	return file;
}

static String text_of(const Ref<Resource> &p_file) {
	return EditorDataDocument::get_text_of(p_file.ptr());
}

static String error_of(const Ref<Resource> &p_file) {
	int line = 0;
	return EditorDataDocument::get_error_of(p_file, line);
}

// Opens in the Tables dock, not in the Tree dock.
static void check_opens_in_tables(const Ref<Resource> &p_file, bool p_tables) {
	CHECK(FileDataTablesDock::can_open_automatically(p_file.ptr()) == p_tables);
	CHECK(FileDataTreeDock::can_open_automatically(p_file.ptr()) == !p_tables);
}

TEST_CASE("[FileDataTablesDock][CSV] Every CSV opens in the Tables dock, a CSV with a path column too, never in the Tree dock") {
	const char *texts[] = { "id,name\n1,Knight\n", "Path,Key,Value\nunits/knight,hp,100\nunits/archer,hp,60\n", "", "a,b\n\"open,1\n" };
	for (const char *text : texts) {
		const Ref<TextFile> csv = make_csv(String());
		csv->set_text(text);
		csv->set_path_cache("res://test_file_data_tables_dock_open.csv");
		CHECK(FileDataTablesDock::can_open_automatically(csv.ptr()));
		CHECK_FALSE(FileDataTreeDock::can_open_automatically(csv.ptr()));
		CHECK(FileDataTablesDock::can_show(csv.ptr()));
		CHECK(EditorDataDocument::can_open_automatically(csv));
	}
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
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 1);
	const Ref<FileDataTable> file = FileDataTable::create(json, locations[0]);
	REQUIRE(file.is_valid());

	CHECK(FileDataTablesDock::find_misfits(file->get_table(), Ref<DataLayout>()).is_empty());
	const Vector<FileDataTable::CellIssue> issues = FileDataTablesDock::find_misfits(file->get_table(), make_layout("value", Variant::INT));
	REQUIRE(issues.size() == 1);
	CHECK(issues[0].row == 1);
	CHECK(issues[0].column == file->find_column("value"));
	CHECK(issues[0].message.contains("five"));
}

TEST_CASE("[FileDataTablesDock] Columns come in order of first appearance") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2, "hp": 5}, {"name": "x", "id": 3}])") == OK);
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 1);
	const Ref<FileDataTable> file = FileDataTable::create(json, locations[0]);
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
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 3);
	CHECK(locations[2].row_count == 3);
}

TEST_CASE("[FileDataTablesDock] Attributes of XML elements are the columns") {
	const Ref<TextFile> xml = make_xml(R"(<units><unit id="knight" hp="100"/><unit id="archer" armor="2"/></units>)");
	const Vector<FileDataTable::Location> locations = FileDataTable::find(xml);
	REQUIRE(locations.size() == 1);
	const Ref<FileDataTable> file = FileDataTable::create(xml, locations[0]);
	REQUIRE(file.is_valid());
	REQUIRE(file->get_column_count() == 3);
	CHECK(file->get_column_name(0) == StringName("id"));
	CHECK(file->get_column_name(1) == StringName("hp"));
	CHECK(file->get_column_name(2) == StringName("armor"));
}

TEST_CASE("[FileDataTablesDock] A file above the document limit opens the dock, which names the limit and its setting (#879)") {
	const String path = TestUtils::get_temp_path("tables_above_limit.csv");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("a,b\n" + String("1,2\n").repeat(1100000)); // 4.2 MiB, above the default limit.
	}
	Ref<TextFile> csv;
	csv.instantiate();
	csv->set_path_cache(path);
	if (EditorDataDocument::is_above_document_limit(path)) { // Only with the csv module.
		CHECK(FileDataTablesDock::can_open_automatically(csv.ptr()));
		CHECK(EditorDataDocument::get_for(csv).is_null()); // Still plain text for the Script tab (#810).
		const String hint = EditorDataDocument::get_too_large_hint("CSV", 5 * 1024 * 1024);
		CHECK(hint.contains("data_files/csv/max_file_size_mb"));
		CHECK(hint.contains(String::humanize_size(5 * 1024 * 1024)));
		CHECK(hint.contains(String::humanize_size(4 * 1024 * 1024)));
	} else {
		CHECK_FALSE(ClassDB::class_exists("CSV"));
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[FileDataTablesDock] A file above the size limit is shown as too large, without reading it") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2}])", true) == OK);
	CHECK_FALSE(EditorDataDocument::is_too_large(json));
	// A JSON string as long as the limit: the text is one character over it.
	const String big = "\"" + String("x").repeat(int(EditorDataDocument::get_max_file_size("JSON")) - 1) + "\"";
	REQUIRE(json->parse(big, true) == OK);
	CHECK(EditorDataDocument::is_too_large(json));
	CHECK(FileDataTablesDock::can_show(json.ptr())); // A scalar, but the dock takes it to say it is too large.
	CHECK_FALSE(EditorDataDocument::can_open_automatically(json));
}

TEST_CASE("[FileDataTablesDock] A one-record file opens as a table of one row") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1, "name": "solo"}])", true) == OK);
	CHECK(EditorDataDocument::can_open_automatically(json));
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE(locations.size() == 1);
	const Ref<FileDataTable> file = FileDataTable::create(json, locations[0]);
	REQUIRE(file.is_valid());
	CHECK(file->get_row_count() == 1);
	REQUIRE(json->parse("[]", true) == OK);
	CHECK_FALSE(EditorDataDocument::can_open_automatically(json)); // No record: the dock says that it holds no table.
}

TEST_CASE("[FileDataTablesDock] The dock shows files that hold a table") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}, {"id": 2}])") == OK);
	CHECK(FileDataTablesDock::can_show(json.ptr()));
	REQUIRE(json->parse(R"(3)") == OK);
	CHECK_FALSE(FileDataTablesDock::can_show(json.ptr())); // A scalar is no table.
	const Ref<TextFile> csv = make_csv(String());
	CHECK(FileDataTablesDock::can_show(csv.ptr())); // An empty CSV says why it is empty.
}

TEST_CASE("[FileDataTablesDock] A layout is made from a table and gives the type suffixes") {
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": "a", "value": 1}])") == OK);
	const Ref<FileDataTable> file = FileDataTable::create(json, FileDataTable::find(json)[0]);
	const Ref<DataLayout> layout = FileDataTablesDock::layout_from_table(file->get_table());
	REQUIRE(layout->get_columns().size() == 2);
	CHECK(layout->get_column("value").is_valid());
	CHECK(FileDataTablesDock::get_type_suffix(Variant::INT, DataLayoutColumn::KIND_NONE) == "int");
	CHECK(FileDataTablesDock::get_type_suffix(Variant::STRING, DataLayoutColumn::KIND_NONE) == "String");
	CHECK(FileDataTablesDock::get_type_suffix(Variant::STRING, DataLayoutColumn::KIND_RESOURCE_PATH) == "path");
}

TEST_CASE("[FileDataTablesDock] YAML: a list of records at the top or under a key is a table (#810 T3)") {
	const Ref<Resource> top = make_format("YAML", "- id: 1\n  name: sword\n- id: 2\n  name: shield\n");
	REQUIRE(top.is_valid());
	CHECK(error_of(top).is_empty());
	Vector<FileDataTable::Location> locations = FileDataTable::find(top);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].row_count == 2);
	check_opens_in_tables(top, true);
	const Ref<FileDataTable> table = FileDataTable::create(top, locations[0]);
	REQUIRE(table.is_valid());
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_cell(1, table->find_column("name")) == Variant("shield"));

	const Ref<Resource> keyed = make_format("YAML", "items:\n  - id: 1\n    name: sword\n  - id: 2\n    name: shield\n");
	locations = FileDataTable::find(keyed);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].name.contains("items"));
	CHECK(locations[0].row_count == 2);
	check_opens_in_tables(keyed, true);
}

TEST_CASE("[FileDataTablesDock] INI: numbered sections open as a table here, named sections in the Tree dock (#810 T4)") {
	// #810 decision of 2026-12-15: `[item_1]`, `[item_2]` are the rows of the table `item`, like `[items/0]` and `[items.0]`.
	for (const String &text : { String("[items/0]\nname=\"sword\"\n\n[items/1]\nname=\"shield\"\n"), String("[items.0]\nname=\"sword\"\n\n[items.1]\nname=\"shield\"\n"), String("[item_1]\nname=\"sword\"\n\n[item_2]\nname=\"shield\"\n") }) {
		INFO(text);
		const Ref<Resource> ini = make_format("INI", text);
		const Vector<FileDataTable::Location> locations = FileDataTable::find(ini);
		REQUIRE(locations.size() == 1);
		CHECK(locations[0].row_count == 2);
		CHECK(FileDataTablesDock::can_show(ini.ptr()));
		check_opens_in_tables(ini, true);
	}
	// Sections with names are the nodes of a tree.
	check_opens_in_tables(make_format("INI", "[knight]\nhp=100\n\n[archer]\nhp=60\n"), false);

	// An edit in the dock keeps the section names `[item_1]`, `[item_2]`.
	const Ref<Resource> ini = make_format("INI", "[item_1]\nname=\"sword\"\n\n[item_2]\nname=\"shield\"\n");
	const Vector<FileDataTable::Location> locations = FileDataTable::find(ini);
	REQUIRE(locations.size() == 1);
	CHECK(String(locations[0].key) == "item");
	const Ref<FileDataTable> table = FileDataTable::create(ini, locations[0]);
	REQUIRE(table.is_valid());
	REQUIRE(table->get_row_count() == 2);
	table->get_table()->set_cell(1, table->find_column("name"), "buckler");
	table->flush();
	CHECK(table->take_last_error() == OK);
	CHECK(text_of(ini) == "[item_1]\nname=\"sword\"\n\n[item_2]\nname=\"buckler\"\n");
}

TEST_CASE("[FileDataTablesDock] TOML: an array of tables is a table (#810 T6)") {
	const Ref<Resource> toml = make_format("TOML", "[[items]]\nid = 1\nname = \"sword\"\n\n[[items]]\nid = 2\nname = \"shield\"\n");
	REQUIRE(toml.is_valid());
	CHECK(error_of(toml).is_empty());
	const Vector<FileDataTable::Location> locations = FileDataTable::find(toml);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].row_count == 2);
	check_opens_in_tables(toml, true);
	const Ref<FileDataTable> table = FileDataTable::create(toml, locations[0]);
	REQUIRE(table.is_valid());
	CHECK(table->get_cell(0, table->find_column("name")) == Variant("sword"));
}

TEST_CASE("[FileDataTablesDock] TOML: the only list of a file keeps its name (#879)") {
	const String text = "[[items]]\nid = 1\nname = \"sword\"\n\n[[items]]\nid = 2\nname = \"shield\"\n";
	const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton()->get_format("TOML");
	if (format.is_null()) {
		return; // The module is not in this build.
	}
	const Variant tree = format->get_tree_from_text(text);
	REQUIRE(tree.get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(tree).has("items"));

	const Ref<Resource> toml = make_format("TOML", text);
	const Vector<FileDataTable::Location> locations = FileDataTable::find(toml);
	REQUIRE(locations.size() == 1);
	CHECK(String(locations[0].name) == "items");
	const Ref<FileDataTable> table = FileDataTable::create(toml, locations[0]);
	// A changed cell, and an edit that writes the text again: the list stays `[[items]]`.
	table->get_table()->set_cell(1, table->find_column("name"), "buckler");
	table->flush();
	CHECK(table->take_last_error() == OK);
	CHECK(text_of(toml) == text.replace("shield", "buckler"));
	table->get_table()->remove_rows(0);
	table->flush();
	CHECK(table->take_last_error() == OK);
	CHECK(text_of(toml).begins_with("[[items]]\n"));
	const Dictionary after = format->get_tree_from_text(text_of(toml));
	REQUIRE(Array(after["items"]).size() == 1);
	CHECK(Dictionary(Array(after["items"])[0])["name"] == Variant("buckler"));
}

TEST_CASE("[FileDataTablesDock] YAML and TOML: a number nobody edited keeps its spelling (#3169)") {
	struct Case {
		const char *format;
		const char *text;
		const char *whole; // One column of whole numbers.
	};
	const Case cases[] = {
		{ "YAML", "- price: 12.5\n  size: 0x10\n- price: 1\n  size: 2\n- price: 1.50\n  size: 3\n", "- price: 1\n- price: 2\n" },
		{ "TOML", "[[items]]\nprice = 12.5\nsize = 0x10\n\n[[items]]\nprice = 1\nsize = 2\n\n[[items]]\nprice = 1.50\nsize = 3\n", "[[items]]\nprice = 1\n\n[[items]]\nprice = 2\n" },
	};
	for (const Case &c : cases) {
		INFO(c.format);
		const String text = c.text;
		const Ref<Resource> file = make_format(c.format, text);
		if (file.is_null()) {
			continue; // The module is not in this build.
		}
		const Vector<FileDataTable::Location> locations = FileDataTable::find(file);
		REQUIRE(locations.size() == 1);
		const Ref<FileDataTable> table = FileDataTable::create(file, locations[0]);
		REQUIRE(table->get_column_type(0) == Variant::FLOAT);
		table->get_table()->set_cell(0, 0, 13.5);
		table->flush();
		CHECK(text_of(file) == text.replace("12.5", "13.5"));
		// Two cells at once.
		table->get_table()->set_cell(0, 0, 14.5);
		table->get_table()->set_cell(2, 1, 4);
		table->flush();
		CHECK(text_of(file) == text.replace("12.5", "14.5").replace("3\n", "4\n"));
		// The list is written again: the `1` stays a whole number.
		table->get_table()->remove_rows(0);
		table->flush();
		CHECK(table->take_last_error() == OK);
		CHECK_FALSE(text_of(file).contains("1.0"));

		// Another type of the column is an edit of its numbers, there and back.
		const String whole = c.whole;
		const Ref<Resource> typed = make_format(c.format, whole);
		const Ref<FileDataTable> typed_table = FileDataTable::create(typed, FileDataTable::find(typed)[0]);
		typed_table->get_table()->set_column_type(0, Variant::FLOAT);
		typed_table->flush();
		CHECK(text_of(typed) == whole.replace("1\n", "1.0\n").replace("2\n", "2.0\n"));
		typed_table->get_table()->set_column_type(0, Variant::INT);
		typed_table->flush();
		CHECK(text_of(typed) == whole);
	}
}

TEST_CASE("[FileDataTablesDock] A file without a table brings the Tree dock to the front; shown here, it says why (#810 T9)") {
	struct Case {
		const char *format;
		const char *text;
		const char *reason;
	};
	const Case cases[] = {
		{ "JSON", "[]", "holds no table" },
		{ "JSON", "{}", "holds no table" },
		{ "JSON", "42", "holds no table" },
		{ "XML", "", "empty" },
		{ "TOML", "", "empty" },
		{ "INI", "", "empty" },
		{ "JSON", "[{\"id\": 1,", "error" },
	};
	for (const Case &c : cases) {
		INFO(c.format, " ", c.text);
		const Ref<Resource> file = make_format(c.format, c.text);
		REQUIRE(file.is_valid());
		CHECK(FileDataTable::find(file).is_empty());
		// #810 decision of 2026-12-15: the Tree dock comes to the front, this dock does not take it too.
		check_opens_in_tables(file, false);
		String hint;
		bool first_column = true;
		CHECK(FileDataTablesDock::get_no_table_reason(file, hint, first_column).contains(c.reason));
		CHECK_FALSE(hint.is_empty());
		CHECK_FALSE(first_column);
	}
	// An empty CSV is a table without columns: it opens here and offers its first column.
	const Ref<TextFile> csv = make_csv(String());
	check_opens_in_tables(make_format("CSV", ""), true);
	String hint;
	bool first_column = false;
	CHECK(FileDataTablesDock::get_no_table_reason(csv, hint, first_column).contains("CSV"));
	CHECK(first_column);
}

TEST_CASE("[FileDataTablesDock] A nested file opens in the Tree dock, one record with plain values here (#810 T10, T8)") {
	check_opens_in_tables(make_format("JSON", R"({"settings": {"audio": {"volume": 1}, "video": {"vsync": true}}})"), false);
	const Ref<Resource> record = make_format("JSON", R"({"id": 1, "name": "solo"})");
	check_opens_in_tables(record, true);
	const Vector<FileDataTable::Location> locations = FileDataTable::find(record);
	REQUIRE(locations.size() == 1);
	CHECK(locations[0].row_count == 1);
	const Ref<FileDataTable> table = FileDataTable::create(record, locations[0]);
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_column_count() == 2);
	table->get_table()->set_cell(0, table->find_column("name"), "duo");
	table->flush();
	CHECK(Variant(record->get("data")).get_type() == Variant::DICTIONARY); // Still one object.
	CHECK(String(Dictionary(record->get("data"))["name"]) == "duo");
	table->get_table()->insert_row(1);
	table->flush();
	CHECK(table->take_last_error() == ERR_INVALID_PARAMETER); // One object is one row: refused, read again.
	CHECK(Variant(record->get("data")).get_type() == Variant::DICTIONARY);
}

TEST_CASE("[FileDataTablesDock] An XML element with text is no table; the Tree dock shows it (#810 T10)") {
	for (const String &text : { String("<items>\n\t<item>sword</item>\n\t<item>shield</item>\n</items>\n"), String("<items>\n\t<item id=\"1\">sword</item>\n\t<item id=\"2\">shield</item>\n</items>\n") }) {
		INFO(text);
		const Ref<Resource> xml = make_format("XML", text);
		REQUIRE(xml.is_valid());
		CHECK(error_of(xml).is_empty());
		CHECK_FALSE(FileDataTablesDock::can_show(xml.ptr()));
		check_opens_in_tables(xml, false);
	}
}

TEST_CASE("[FileDataTablesDock] Databases, table resources and plain text are not shown here (#810 T11)") {
	Ref<DataTable> table;
	table.instantiate();
	CHECK_FALSE(FileDataTablesDock::can_show(table.ptr()));
	CHECK_FALSE(FileDataTablesDock::can_open_automatically(table.ptr()));
	Ref<TextFile> notes;
	notes.instantiate();
	notes->set_text("a,b\n1,2\n");
	CHECK_FALSE(FileDataTablesDock::can_open_automatically(notes.ptr()));
	if (ClassDB::class_exists("SQLiteDatabase") && ClassDB::can_instantiate("SQLiteDatabase")) {
		Object *database = ClassDB::instantiate("SQLiteDatabase");
		CHECK_FALSE(FileDataTablesDock::can_open_automatically(database));
		if (!Object::cast_to<RefCounted>(database)) {
			memdelete(database);
		} else {
			Ref<RefCounted> keep(Object::cast_to<RefCounted>(database));
		}
	}
}

// The dock in the scene tree with one file; its history is a test UndoRedo.
class DockScope {
public:
	UndoRedo *undo_redo = nullptr;
	FileDataTablesDock *dock = nullptr;
	Ref<Resource> file;

	static void flush() { MessageQueue::get_singleton()->flush(); }

	DockScope(const StringName &p_class, const String &p_text) :
			DockScope(make_format(p_class, p_text)) {}

	explicit DockScope(const Ref<Resource> &p_file) {
		undo_redo = memnew(UndoRedo);
		EditorDataDocument::test_undo_redo = undo_redo;
		dock = memnew(FileDataTablesDock);
		SceneTree::get_singleton()->get_root()->add_child(dock);
		file = p_file;
		dock->edit(file);
		flush();
	}

	~DockScope() {
		memdelete(dock);
		flush(); // The updates the dock queued for itself.
		if (EditorCommandPalette::get_singleton()) {
			memdelete(EditorCommandPalette::get_singleton()); // Made by the dock shortcut; the EditorNode owns it in the editor.
		}
		EditorDataDocument::test_undo_redo = nullptr;
		memdelete(undo_redo);
	}

	Ref<EditorDataDocument> document() const { return EditorDataDocument::get_for(file); }
	String text() const { return text_of(file); }
	bool enabled(FileDataTablesDock::Tool p_tool) const { return !dock->get_tool_button(p_tool)->is_disabled(); }
	void press(FileDataTablesDock::Tool p_tool) {
		dock->get_tool_button(p_tool)->emit_signal(SceneStringName(pressed));
		flush();
	}
	void edit_mode() {
		document()->set_edited_in(EditorDataDocument::tables_dock());
		document()->set_mode(EditorDataDocument::MODE_EDIT);
		flush();
	}
};

static const char *ITEMS = R"([{"name": "sword", "hp": 5}, {"name": "shield", "hp": 3}, {"name": "bow", "hp": 7}])";

// Saves the resource to a temporary file, loads it with Load DataLayout... and removes the file again.
static void load_layout_file(FileDataTablesDock *p_dock, const Ref<Resource> &p_resource, const String &p_name) {
	const String path = TestUtils::get_temp_path(p_name);
	REQUIRE(ResourceSaver::save(p_resource, path) == OK);
	p_dock->load_layout(path);
	DirAccess::remove_absolute(path);
}

// The Tree of a dock with a theme variation and the place among those.
static Tree *find_tree(Node *p_parent, const StringName &p_variation, int p_index = 0) {
	for (Node *node : p_parent->iterate_children()) {
		Tree *tree = Object::cast_to<Tree>(node);
		if (tree && tree->get_theme_type_variation() == p_variation && p_index-- == 0) {
			return tree;
		}
		tree = find_tree(node, p_variation, p_index);
		if (tree) {
			return tree;
		}
	}
	return nullptr;
}

#ifdef MODULE_FREETYPE_ENABLED
// The tests have no theme font: a real one, so that the names have a width.
static void set_list_font(Control *p_list) {
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	p_list->add_theme_font_override(SceneStringName(font), font);
}

// The Files list of a dock shows the only file with its full name, and the two columns fit into the list.
static void check_file_name(Tree *p_list, float p_width, const String &p_name) {
	p_list->set_size(Size2(p_width, 200));
	DockScope::flush();
	TreeItem *item = p_list->get_root()->get_first_child();
	REQUIRE(item);
	REQUIRE(item->get_minimum_size(0).width > 100);
	CHECK(item->get_text(0) == p_name);
	CHECK(p_list->get_column_width(0) >= item->get_minimum_size(0).width);
	CHECK(p_list->get_column_width(0) + p_list->get_column_width(1) <= p_width);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] The lists have room for three whole rows, the open file is in view (#879)") {
	DockScope scope("JSON", ITEMS);
	FileDataTreeDock *tree_dock = memnew(FileDataTreeDock);
	SceneTree::get_singleton()->get_root()->add_child(tree_dock);
	Vector<Ref<Resource>> files;
	for (int i = 0; i < 6; i++) {
		files.push_back(make_format("JSON", ITEMS));
		files[i]->set_path_cache(vformat("res://test_lists_%d.json", i));
		scope.dock->edit(files[i]);
		tree_dock->edit(files[i]);
	}
	for (Control *dock : { (Control *)scope.dock, (Control *)tree_dock }) {
		Tree *list = find_tree(dock, "FileDataList");
		REQUIRE(list);
		set_list_font(list);
		dock->set_size(Size2(900, 330));
		for (int i = 0; i < 4; i++) {
			DockScope::flush(); // The minimum size, the layout, the scroll position.
		}
		TreeItem *first = list->get_root()->get_first_child();
		REQUIRE(first);
		const float room = list->get_size().height - list->get_theme_stylebox(SceneStringName(panel))->get_minimum_size().height;
		CHECK(list->get_item_rect(first).size.height > 10);
		CHECK(room >= 3 * list->get_item_rect(first).size.height);
		REQUIRE(list->get_selected());
		const Rect2 open = list->get_item_rect(list->get_selected());
		CHECK(open.position.y >= 0);
		CHECK(open.get_end().y <= list->get_size().height);
	}
	memdelete(tree_dock);
	DockScope::flush();
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] The Files list shows the full file name, the folder is shortened (#879)") {
	const String name = "items_data_layout.json";
	const String long_name = "enemies_of_the_northern_mountains.json";
	DockScope scope("JSON", ITEMS);
	FileDataTreeDock *tree_dock = memnew(FileDataTreeDock);
	SceneTree::get_singleton()->get_root()->add_child(tree_dock);
	tree_dock->edit(scope.file);
	for (Control *dock : { (Control *)scope.dock, (Control *)tree_dock }) {
		Tree *list = find_tree(dock, "FileDataList");
		REQUIRE(list);
		set_list_font(list);
		scope.document()->mark_saved();
		scope.file->set_path_cache("res://game/content/definitions/" + name);
		scope.document()->emit_signal(SNAME("text_changed"));
		DockScope::flush();
		check_file_name(list, 300, name);
		CHECK(list->get_root()->get_first_child()->get_tooltip_text(0) == "res://game/content/definitions/" + name);
		scope.file->set_path_cache("res://game/content/definitions/" + long_name);
		REQUIRE(scope.document()->commit_text(scope.text() + " ", "Edit")); // Unsaved.
		DockScope::flush();
		check_file_name(list, 420, long_name + " (*)");
	}
	memdelete(tree_dock);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] A hidden dock shows the changes when it is shown again (#879)") {
	DockScope scope("JSON", ITEMS);
	FileDataTreeDock *tree_dock = memnew(FileDataTreeDock);
	SceneTree::get_singleton()->get_root()->add_child(tree_dock);
	tree_dock->edit(scope.file);
	DockScope::flush();
	for (Control *dock : { (Control *)scope.dock, (Control *)tree_dock }) {
		Tree *list = find_tree(dock, "FileDataList");
		REQUIRE(list);
		scope.document()->mark_saved();
		DockScope::flush();
		const String saved = list->get_root()->get_first_child()->get_text(0);
		dock->hide();
		REQUIRE(scope.document()->commit_text(scope.text() + " ", "Edit"));
		DockScope::flush();
		CHECK(list->get_root()->get_first_child()->get_text(0) == saved); // Nothing was built.
		dock->show();
		DockScope::flush();
		CHECK(list->get_root()->get_first_child()->get_text(0) != saved);
		CHECK(list->get_root()->get_first_child()->get_text(0).ends_with("(*)"));
	}
	memdelete(tree_dock);
}

TEST_CASE("[FileDataNameList][SceneTree][Editor] Only a name wider than the whole list is shortened, and is shown in full again in a wider one (#879)") {
	const String name = "enemies_of_the_northern_mountains.json (*)";
	for (const bool trims_notes : { true, false }) {
		FileDataNameList *list = memnew(FileDataNameList(trims_notes));
		SceneTree::get_singleton()->get_root()->add_child(list);
		set_list_font(list);
		list->create_item();
		list->add_row(name, "12 rows");
		TreeItem *item = list->get_root()->get_first_child();
		check_file_name(list, 520, name);
		const float width = trims_notes ? 160 : 240;
		list->set_size(Size2(width, 200));
		DockScope::flush();
		const String cut = item->get_text(0);
		CHECK(cut.contains(U"\u2026"));
		CHECK(cut.ends_with("(*)"));
		CHECK(cut.length() > 8);
		CHECK(list->get_column_width(0) + list->get_column_width(1) <= width);
		CHECK(list->get_column_width(1) >= (trims_notes ? 0 : item->get_minimum_size(1).width)); // The row count stays whole.
		check_file_name(list, 520, name);
		memdelete(list);
	}
}

#endif // MODULE_FREETYPE_ENABLED

TEST_CASE("[FileDataTreeDock][SceneTree][Editor] Values of every type have the same alignment (#879)") {
	DockScope scope("JSON", "{\"config\": {\"count\": 1, \"speed\": 1.5, \"on\": true, \"title\": \"a\"}}");
	FileDataTreeDock *dock = memnew(FileDataTreeDock);
	SceneTree::get_singleton()->get_root()->add_child(dock);
	dock->edit(scope.file, "config");
	DockScope::flush();
	Tree *table = find_tree(dock, "FileDataAttributeTable");
	REQUIRE(table);
	int rows = 0;
	for (TreeItem *item = table->get_root()->get_first_child(); item; item = item->get_next()) {
		CHECK_MESSAGE(item->get_text_alignment(2) == HORIZONTAL_ALIGNMENT_LEFT, item->get_text(0));
		rows++;
	}
	CHECK(rows == 4);
	memdelete(dock);
}

// Both data docks with two JSON files that hold a list each, `a.json` and `b.json` of a temporary folder.
class TextFileDocks {
public:
	const String folder = TestUtils::get_temp_path("data_docks_text");
	const String a_path = folder.path_join("a.json");
	const String b_path = folder.path_join("b.json");
	DockScope scope;
	FileDataTreeDock *tree_dock = nullptr;
	Ref<Resource> a;
	Ref<Resource> b;

	TextFileDocks() :
			scope("JSON", ITEMS) {
		tree_dock = memnew(FileDataTreeDock);
		SceneTree::get_singleton()->get_root()->add_child(tree_dock);
		REQUIRE(DirAccess::make_dir_recursive_absolute(folder) == OK);
		a = open(a_path);
		b = open(b_path);
		REQUIRE(scope.dock->get_open_file_count() == 3); // With the one of the DockScope.
		REQUIRE(tree_dock->get_open_file_count() == 2);
	}

	~TextFileDocks() {
		memdelete(tree_dock);
		DirAccess::remove_absolute(a_path);
		DirAccess::remove_absolute(b_path);
		DirAccess::remove_absolute(folder);
	}

	Ref<Resource> open(const String &p_path) {
		{
			const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(ITEMS);
		}
		const Ref<Resource> resource = ResourceLoader::load(p_path);
		REQUIRE(resource.is_valid());
		scope.dock->edit(resource);
		tree_dock->edit(resource);
		DockScope::flush();
		return resource;
	}
};

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A text file or its folder deleted in the FileSystem dock leaves the list (#3106)") {
	TextFileDocks docks;
	FileDataTablesDock *dock = docks.scope.dock;
	// The order of the FileSystem dock: the path of the resource goes first.
	docks.a->set_path("");
	dock->file_removed(docks.a_path);
	DockScope::flush();
	CHECK(dock->get_open_file_count() == 2);
	docks.b->set_path("");
	dock->folder_removed(docks.folder + "/");
	DockScope::flush();
	CHECK(dock->get_open_file_count() == 1);
}

TEST_CASE("[FileDataTreeDock][SceneTree][Editor] A text file or its folder deleted in the FileSystem dock leaves the list (#3106)") {
	TextFileDocks docks;
	FileDataTreeDock *dock = docks.tree_dock;
	docks.a->set_path("");
	dock->file_removed(docks.a_path);
	DockScope::flush();
	CHECK(dock->get_open_file_count() == 1);
	docks.b->set_path("");
	dock->folder_removed(docks.folder + "/");
	DockScope::flush();
	CHECK(dock->get_open_file_count() == 0);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] A renamed text file stays listed with its new path, and leaves when it is deleted (#3106)") {
	bool inspected = false;
	SUBCASE("The resource gets its path after the signal") {}
	SUBCASE("The resource is in the inspector, which sets its path before the docks hear the signal") {
		inspected = true;
	}
	TextFileDocks docks;
	const String new_path = docks.folder.path_join("c.json");
	REQUIRE(DirAccess::rename_absolute(docks.a_path, new_path) == OK);
	if (inspected) {
		docks.a->set_path(new_path);
	}
	docks.scope.dock->file_moved(docks.a_path, new_path);
	docks.tree_dock->file_moved(docks.a_path, new_path);
	DockScope::flush();
	CHECK(docks.a->get_path() == new_path);
	CHECK(docks.scope.dock->get_open_file_count() == 3);
	CHECK(docks.tree_dock->get_open_file_count() == 2);

	docks.a->set_path("");
	CHECK(DirAccess::remove_absolute(new_path) == OK);
	docks.scope.dock->file_removed(new_path);
	docks.tree_dock->file_removed(new_path);
	DockScope::flush();
	CHECK(docks.scope.dock->get_open_file_count() == 2);
	CHECK(docks.tree_dock->get_open_file_count() == 1);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] A text file saved under another name and then deleted leaves the lists (#3106)") {
	TextFileDocks docks;
	const String new_path = docks.folder.path_join("c.json");
	docks.a->set_path(new_path); // Save As: the docks hear nothing of it.
	// The order of the FileSystem dock when the file is deleted.
	docks.scope.dock->resource_removed(docks.a);
	docks.tree_dock->resource_removed(docks.a);
	docks.a->set_path("");
	docks.scope.dock->file_removed(new_path);
	docks.tree_dock->file_removed(new_path);
	DockScope::flush();
	CHECK(docks.scope.dock->get_open_file_count() == 2);
	CHECK(docks.tree_dock->get_open_file_count() == 1);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] A text file moved over one that only the other dock lists closes that one (#3106)") {
	bool tables_first = false;
	SUBCASE("The Tables dock hears the signal first") {
		tables_first = true;
	}
	SUBCASE("The Tree dock hears the signal first") {}
	TextFileDocks docks;
	// The Tables dock lists only b.json, the Tree dock only c.json, and c.json is moved over b.json.
	FileDataTablesDock *tables = docks.scope.dock;
	FileDataTreeDock *tree = docks.tree_dock;
	const String c_path = docks.folder.path_join("c.json");
	const Ref<Resource> c = docks.open(c_path);
	tables->file_removed(docks.a_path);
	tables->file_removed(c_path);
	tree->file_removed(docks.a_path);
	tree->file_removed(docks.b_path);
	DockScope::flush();
	REQUIRE(tables->get_open_file_count() == 2);
	REQUIRE(tree->get_open_file_count() == 1);

	REQUIRE(DirAccess::remove_absolute(docks.b_path) == OK);
	REQUIRE(DirAccess::rename_absolute(c_path, docks.b_path) == OK);
	if (tables_first) {
		tables->file_moved(c_path, docks.b_path);
	}
	tree->file_moved(c_path, docks.b_path);
	if (!tables_first) {
		tables->file_moved(c_path, docks.b_path);
	}
	DockScope::flush();
	CHECK(c->get_path() == docks.b_path);
	CHECK(tables->get_open_file_count() == 1); // The one of the DockScope.
	CHECK(tree->get_open_file_count() == 1);

	// The other way round: a.json, open only in the Tables dock, is moved over the file of the Tree dock.
	tables->edit(docks.a);
	DockScope::flush();
	REQUIRE(DirAccess::remove_absolute(docks.b_path) == OK);
	REQUIRE(DirAccess::rename_absolute(docks.a_path, docks.b_path) == OK);
	if (!tables_first) {
		tree->file_moved(docks.a_path, docks.b_path);
	}
	tables->file_moved(docks.a_path, docks.b_path);
	if (tables_first) {
		tree->file_moved(docks.a_path, docks.b_path);
	}
	DockScope::flush();
	CHECK(docks.a->get_path() == docks.b_path);
	CHECK(tables->get_open_file_count() == 2);
	CHECK(tree->get_open_file_count() == 0);
}

TEST_CASE("[FileDataTablesDock][FileDataTreeDock][SceneTree][Editor] A text file moved over a listed one takes its place in both docks (#3106)") {
	TextFileDocks docks;
	REQUIRE(DirAccess::remove_absolute(docks.b_path) == OK);
	REQUIRE(DirAccess::rename_absolute(docks.a_path, docks.b_path) == OK);
	docks.scope.dock->file_moved(docks.a_path, docks.b_path);
	docks.tree_dock->file_moved(docks.a_path, docks.b_path);
	DockScope::flush();
	CHECK(docks.a->get_path() == docks.b_path);
	CHECK(docks.scope.dock->get_open_file_count() == 2);
	CHECK(docks.tree_dock->get_open_file_count() == 1);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] View Mode shows the table read-only; sort and filter change the view only (#810 A1)") {
	DockScope scope("JSON", ITEMS);
	FileDataTablesDock *dock = scope.dock;
	REQUIRE(dock->get_shown_table().is_valid());
	CHECK(dock->get_shown_table()->get_row_count() == 3);
	CHECK(dock->get_status_text().contains("read-only"));
	CHECK(dock->get_empty_text().is_empty());
	for (FileDataTablesDock::Tool tool : { FileDataTablesDock::TOOL_ADD_ROW, FileDataTablesDock::TOOL_DUPLICATE_ROWS, FileDataTablesDock::TOOL_DELETE_ROWS, FileDataTablesDock::TOOL_ADD_COLUMN, FileDataTablesDock::TOOL_UNDO, FileDataTablesDock::TOOL_REDO }) {
		CHECK_FALSE(scope.enabled(tool));
	}
	CHECK_FALSE(dock->get_grid()->is_editable());
	const String before = scope.text();
	dock->get_grid()->emit_signal(SNAME("cell_edited"), 0, 1, 9);
	scope.flush();
	CHECK(scope.text() == before);

	dock->get_grid()->set_sort_column(1);
	CHECK(dock->get_grid()->get_table_row(0) == 1); // shield, hp 3.
	dock->get_grid()->set_filter_text("sword");
	CHECK(dock->get_grid()->get_shown_row_count() == 1);
	CHECK(scope.text() == before);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A file without a table replaces the shown one and says why (#810 T9)") {
	DockScope scope("JSON", ITEMS);
	REQUIRE(scope.dock->get_shown_table().is_valid());
	scope.dock->edit(make_format("JSON", "[]"));
	DockScope::flush();
	CHECK(scope.dock->get_open_file_count() == 2);
	CHECK(scope.dock->get_shown_table().is_null());
	CHECK(scope.dock->get_empty_text().contains("holds no table"));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A file the Tree dock takes never leaves the previous table shown (bug 23, #810 T9)") {
	DockScope scope("JSON", ITEMS);
	REQUIRE(scope.dock->get_shown_table().is_valid());
	const Ref<Resource> nested = make_format("JSON", R"({"settings": {"audio": {"volume": 1}}})");
	nested->set_path_cache("res://nested_settings.json");
	check_opens_in_tables(nested, false);

	// The Tree dock takes it: the grid is cleared, the empty state names the file, the list keeps its files.
	scope.dock->show_opened_elsewhere(nested);
	DockScope::flush();
	CHECK(scope.dock->get_shown_table().is_null());
	CHECK(scope.dock->get_grid()->get_table().is_null());
	CHECK(scope.dock->get_empty_text().contains("nested_settings.json"));
	CHECK(scope.dock->get_open_file_count() == 1);
	CHECK(scope.dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->is_disabled());

	// Selecting the old file again shows its table.
	scope.dock->edit(scope.file);
	DockScope::flush();
	REQUIRE(scope.dock->get_shown_table().is_valid());
	CHECK(scope.dock->get_shown_table()->get_row_count() == 3);
	CHECK(scope.dock->get_empty_text().is_empty());

	// A file that is in the list is shown with its own state (here: its table), not the empty state.
	const Ref<Resource> empty = make_format("JSON", "[]");
	empty->set_path_cache("res://empty_list.json");
	scope.dock->edit(empty);
	DockScope::flush();
	CHECK(scope.dock->get_shown_table().is_null());
	scope.dock->show_opened_elsewhere(scope.file);
	DockScope::flush();
	REQUIRE(scope.dock->get_shown_table().is_valid());
	CHECK(scope.dock->get_shown_table()->get_row_count() == 3);
}

// Localization catalogs (#879): what the Data Table dock of 0.3.2 could do.

static Ref<TextLocalizationCatalog> make_catalog() {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->add_locale("en");
	catalog->add_locale("de");
	catalog->set_channel("ui");
	catalog->set_plural_rule("de", "nplurals=2; plural=(n != 1);");
	catalog->set_text("hello", "en", "Hello");
	catalog->set_text("hello", "de", "Hallo");
	catalog->set_text("back", "en", "Back", "menu");
	catalog->set_plural_key("apple", "apples");
	catalog->set_plural_texts("apple", "en", PackedStringArray({ "apple", "apples" }));
	catalog->set_note("hello", "greeting");
	return catalog;
}

// Emitted by the grid for a typed cell.
static void type_cell(DockScope &p_scope, int p_row, int p_column, const String &p_text) {
	p_scope.dock->get_grid()->emit_signal(SNAME("cell_edited"), p_row, p_column, p_text);
	DockScope::flush();
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A catalog opens with both modes, missing translations are gaps") {
	const Ref<TextLocalizationCatalog> catalog = make_catalog();
	DockScope scope(catalog);
	scope.document()->mark_saved(); // The undo history of the test starts here.
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 4);
	const int en = table->find_column("en");
	const int de = table->find_column("de");
	// Rows: hello, back @ menu, apple, the further plural form of apple.
	CHECK(table->get_cell_state(0, de) == FileDataTable::CELL_STATE_NONE);
	CHECK(table->get_cell_state(1, de) == FileDataTable::CELL_STATE_MISSING);
	CHECK(table->get_cell_state(2, de) == FileDataTable::CELL_STATE_MISSING);
	CHECK(table->get_cell_state(3, de) == FileDataTable::CELL_STATE_NONE); // A locale may have fewer forms.
	CHECK(table->get_cell_state(1, en) == FileDataTable::CELL_STATE_NONE);
	CHECK(table->get_cell_message(1, de).contains("de"));
	CHECK(table->get_cell_message(0, de).is_empty());
	const String status = scope.dock->get_status_text();
	CHECK_MESSAGE(status.contains("3 keys, 2 locales"), status);
	CHECK_MESSAGE(status.contains("Missing translations: en: 0, de: 2"), status);
	CHECK_MESSAGE(status.contains("No issues"), status);
	CHECK_MESSAGE(status.contains("read-only"), status);
	CHECK_MESSAGE(status.contains("[unsaved TextLocalizationCatalog]"), status);

	// View Mode takes no edit.
	CHECK_FALSE(scope.enabled(FileDataTablesDock::TOOL_ADD_ROW));
	type_cell(scope, 1, de, "Nein");
	CHECK(catalog->get_text("back", "de", "menu").is_empty());
	CHECK_FALSE(scope.dock->add_locale("fr"));

	scope.edit_mode();
	CHECK(scope.enabled(FileDataTablesDock::TOOL_ADD_ROW));
	CHECK_FALSE(scope.dock->get_status_text().contains("script editor")); // No Script tab is locked.
	CHECK_FALSE(scope.document()->is_unsaved());
	type_cell(scope, 1, de, U"Zurück");
	CHECK(catalog->get_text("back", "de", "menu") == U"Zurück");
	CHECK(table->get_cell_state(1, de) == FileDataTable::CELL_STATE_NONE);
	CHECK(scope.dock->get_status_text().contains("de: 1"));
	CHECK(scope.document()->is_unsaved());
	CHECK(catalog->get_channel() == StringName("ui"));
	CHECK(catalog->get_note("hello") == "greeting");
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK(catalog->get_text("back", "de", "menu").is_empty());
	CHECK_FALSE(scope.document()->is_unsaved());
	CHECK(scope.dock->get_status_text().contains("de: 2"));
	scope.press(FileDataTablesDock::TOOL_REDO);
	CHECK(catalog->get_text("back", "de", "menu") == U"Zurück");
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Catalog keys: add, rename, paste, duplicate, remove, a taken key") {
	const Ref<TextLocalizationCatalog> catalog = make_catalog();
	DockScope scope(catalog);
	scope.edit_mode();
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	const int en = table->find_column("en");
	const int de = table->find_column("de");

	type_cell(scope, 0, 0, "welcome");
	CHECK(catalog->get_text("welcome", "de") == "Hallo");
	CHECK_FALSE(catalog->has_key("hello"));

	// A taken key is refused with the reason, nothing is recorded.
	const int steps = scope.undo_redo->get_history_count();
	type_cell(scope, 0, 0, "apple");
	CHECK(table->get_cell(0, 0) == Variant("welcome"));
	CHECK(catalog->has_key("welcome"));
	CHECK(scope.undo_redo->get_history_count() == steps);
	CHECK_MESSAGE(scope.dock->get_status_text().contains("\"apple\" twice"), scope.dock->get_status_text());

	// A new row behind a key goes behind its plural forms; a text without a key is an issue until it has one.
	scope.dock->get_grid()->select_row(2);
	scope.press(FileDataTablesDock::TOOL_ADD_ROW);
	REQUIRE(table->get_row_count() == 5);
	CHECK(table->get_cell(3, 2) == Variant("1"));
	CHECK_FALSE(table->has_cell(4, 0));
	type_cell(scope, 4, en, "Bye");
	CHECK(table->get_cell_state(4, 0) == FileDataTable::CELL_STATE_INVALID);
	CHECK(scope.dock->get_status_text().contains("1 issue"));
	type_cell(scope, 4, 0, "bye");
	CHECK(catalog->get_text("bye", "en") == "Bye");
	CHECK(scope.dock->get_status_text().contains("No issues"));

	// Paste over several cells is one step.
	scope.dock->get_grid()->emit_signal(SNAME("cells_pasted"), PackedInt32Array({ 0, 4 }), PackedInt32Array({ de, de }), Array{ "Willkommen", U"Tschüss" });
	DockScope::flush();
	CHECK(catalog->get_text("welcome", "de") == "Willkommen");
	CHECK(catalog->get_text("bye", "de") == U"Tschüss");
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK(catalog->get_text("welcome", "de") == "Hallo");
	CHECK(catalog->get_text("bye", "de").is_empty());

	// The copy of a key waits for its own key.
	scope.dock->get_grid()->select_row(0);
	scope.press(FileDataTablesDock::TOOL_DUPLICATE_ROWS);
	REQUIRE(table->get_row_count() == 6);
	CHECK_FALSE(table->has_cell(1, 0));
	CHECK(table->get_cell(1, de) == Variant("Hallo"));
	CHECK(catalog->get_key_count() == 4);
	scope.press(FileDataTablesDock::TOOL_UNDO);

	// A key and its forms are removed and come back.
	scope.dock->get_grid()->select_row(2);
	scope.dock->get_grid()->select_row(3, false);
	scope.press(FileDataTablesDock::TOOL_DELETE_ROWS);
	CHECK_FALSE(catalog->has_key("apple"));
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK(catalog->get_plural_texts("apple", "en") == PackedStringArray({ "apple", "apples" }));
	CHECK(catalog->get_plural_key("apple") == "apples");
	CHECK(catalog->find_key("apple") == 2);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Add Locale, Remove Locale and Add Note Column of a catalog are undone") {
	const Ref<TextLocalizationCatalog> catalog = make_catalog();
	DockScope scope(catalog);
	scope.edit_mode();
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	const Dictionary before = catalog->get("data");

	CHECK(scope.dock->get_tool_button(FileDataTablesDock::TOOL_ADD_COLUMN)->get_text().contains("Locale"));
	CHECK(scope.dock->add_locale("fr"));
	DockScope::flush();
	CHECK(catalog->get_locales() == PackedStringArray({ "en", "de", "fr" }));
	CHECK(table->find_column("fr") == table->find_column("de") + 1);
	CHECK(scope.dock->get_status_text().contains("fr: 3"));
	CHECK_FALSE(scope.dock->add_locale("fr"));
	CHECK_MESSAGE(scope.dock->get_status_text().contains("has the locale \"fr\" already"), scope.dock->get_status_text());
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK_FALSE(catalog->has_locale("fr"));
	CHECK(Dictionary(catalog->get("data")) == before);

	CHECK(scope.dock->remove_catalog_column(table->find_column("de")));
	DockScope::flush();
	CHECK(catalog->get_locales() == PackedStringArray({ "en" }));
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK(catalog->get_plural_rule("de") == "nplurals=2; plural=(n != 1);");
	CHECK(Dictionary(catalog->get("data")) == before); // Texts, order, rule, channel and notes.

	CHECK(scope.dock->add_note_column("_max_length"));
	DockScope::flush();
	CHECK(catalog->get_note_columns().has("max_length"));
	CHECK(table->find_column("_max_length") == table->get_column_count() - 1);
	CHECK_FALSE(scope.dock->add_note_column("max_length"));
	CHECK_FALSE(scope.dock->add_note_column("context"));
	type_cell(scope, 0, table->find_column("_max_length"), "12");
	CHECK(catalog->get_note("hello", StringName(), "max_length") == "12");
	CHECK(scope.dock->remove_catalog_column(table->find_column("_max_length")));
	CHECK_FALSE(catalog->get_note_columns().has("max_length"));
	for (int i = 0; i < 3; i++) {
		scope.press(FileDataTablesDock::TOOL_UNDO);
	}
	CHECK(Dictionary(catalog->get("data")) == before);
	CHECK_FALSE(scope.dock->remove_catalog_column(0)); // The key column stays.
	CHECK_FALSE(scope.dock->remove_catalog_column(table->find_column("notes")));
}

// Presses Close in the menu of the Files list. Its text is translated when an earlier test set the editor language.
static void press_close(const DockScope &p_scope) {
	for (const Variant &node : p_scope.dock->find_children("*", "PopupMenu", true, false)) {
		PopupMenu *menu = Object::cast_to<PopupMenu>(node);
		if (menu->get_item_count() > 0 && menu->get_item_text(0) == TTR("Show in FileSystem")) {
			menu->emit_signal(SceneStringName(id_pressed), menu->get_item_id(menu->get_item_count() - 1)); // Close.
			DockScope::flush();
			return;
		}
	}
	FAIL("The Files menu is missing.");
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Close keeps a file with unsaved edits open and says why (#879)") {
	const String path = TestUtils::get_temp_path("close_catalog.tres");
	REQUIRE(ResourceSaver::save(make_catalog(), path) == OK);
	const Ref<TextLocalizationCatalog> catalog = ResourceLoader::load(path);
	REQUIRE(catalog.is_valid());
	{
		DockScope scope(catalog);
		scope.document()->mark_saved();
		scope.edit_mode();
		const Ref<FileDataTable> table = scope.dock->get_shown_table();
		REQUIRE(table.is_valid());
		type_cell(scope, 1, table->find_column("de"), U"Zurück");
		press_close(scope);
		CHECK(scope.dock->get_shown_table() == table);
		CHECK_MESSAGE(scope.dock->get_status_text().contains("Save or undo"), scope.dock->get_status_text());
		scope.press(FileDataTablesDock::TOOL_UNDO);
		press_close(scope);
		CHECK(scope.dock->get_shown_table().is_null());

		// Deleted on disk, without an edit: it can be closed.
		scope.dock->edit(catalog);
		DockScope::flush();
		scope.document()->mark_saved();
		DirAccess::remove_absolute(path);
		CHECK(scope.document()->check_missing());
		CHECK(scope.document()->is_unsaved());
		press_close(scope);
		CHECK(scope.dock->get_shown_table().is_null());
	}

	// Built into a scene: the scene keeps the edits, and it is the one to mark as unsaved.
	const Ref<TextLocalizationCatalog> built_in = make_catalog();
	CHECK(EditorDataDocument::get_scene_path_of(built_in).is_empty());
	built_in->set_path("res://close_catalog.tscn::1");
	CHECK(EditorDataDocument::get_scene_path_of(built_in) == "res://close_catalog.tscn");
	DockScope scope(built_in);
	scope.document()->mark_saved();
	scope.edit_mode();
	type_cell(scope, 1, scope.dock->get_shown_table()->find_column("de"), U"Zurück");
	CHECK(scope.document()->is_unsaved());
	CHECK_FALSE(scope.document()->loses_edits_on_close());
	press_close(scope);
	CHECK(scope.dock->get_shown_table().is_null());
	CHECK(built_in->get_text("back", "de", "menu") == U"Zurück");
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Undo never meets another row after the catalog changed elsewhere (#879)") {
	const Ref<TextLocalizationCatalog> catalog = make_catalog();
	DockScope scope(catalog);
	scope.edit_mode();
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	const int de = table->find_column("de");
	FileDataTablesDock::edit_insert_row(scope.document()->get_history_id(), table, 1, Dictionary());
	DockScope::flush();
	REQUIRE(table->get_row_count() == 5);

	SUBCASE("A text changed: the empty row keeps its place and is undone") {
		catalog->set_text("hello", "en", "Hi");
		DockScope::flush();
		REQUIRE(table->get_row_count() == 5);
		CHECK_FALSE(table->has_cell(1, 0));
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(table->get_row_count() == 4);
		CHECK(catalog->get_key_count() == 3);
		CHECK(catalog->get_text("hello", "en") == "Hi");
	}
	SUBCASE("One key replaced by another, the same count: the step is dropped") {
		catalog->remove_key("hello");
		catalog->set_text("bye", "en", "Bye");
		DockScope::flush();
		REQUIRE(table->get_row_count() == 5);
		scope.document()->mark_saved();
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(catalog->get_key_count() == 3);
		CHECK(catalog->has_key("back", "menu"));
		CHECK(catalog->has_key("apple"));
		CHECK(catalog->has_key("bye"));
		CHECK(scope.document()->is_unsaved());
		scope.press(FileDataTablesDock::TOOL_REDO);
		CHECK(catalog->get_key_count() == 3);
		CHECK(table->get_row_count() == 5);
	}
	SUBCASE("A cell step does not write into the text of another key") {
		scope.press(FileDataTablesDock::TOOL_UNDO);
		type_cell(scope, 0, de, "Servus");
		catalog->remove_key("hello");
		catalog->set_text("bye", "de", "Ade");
		DockScope::flush();
		REQUIRE(table->get_row_count() == 4);
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(catalog->get_text("back", "de", "menu").is_empty());
		CHECK(catalog->get_text("bye", "de") == "Ade");
	}
	SUBCASE("A key typed twice is undone step by step") {
		scope.press(FileDataTablesDock::TOOL_UNDO);
		type_cell(scope, 0, 0, "one");
		type_cell(scope, 0, 0, "two");
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(catalog->has_key("one"));
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(catalog->has_key("hello"));
		scope.press(FileDataTablesDock::TOOL_REDO);
		scope.press(FileDataTablesDock::TOOL_REDO);
		CHECK(catalog->has_key("two"));
	}
}

// A table resource like one with a script of the user: its table has no columns.
class ColumnlessTableResource : public Resource {
	GDCLASS(ColumnlessTableResource, Resource);

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("to_data_table"), &ColumnlessTableResource::to_data_table);
		ClassDB::bind_method(D_METHOD("set_from_data_table", "table"), &ColumnlessTableResource::set_from_data_table);
	}

public:
	int rows = 0;

	Ref<DataTable> to_data_table() const { return memnew(DataTable); }
	Error set_from_data_table(const Ref<DataTable> &p_table) {
		rows = p_table->get_row_count();
		return OK;
	}
};

// The instance of a script without @tool in the editor: it names the methods of the script, and none can be called.
class SleepingScriptInstance : public PlaceHolderScriptInstance {
public:
	bool has_method(const StringName &p_method) const override { return true; }

	explicit SleepingScriptInstance(Object *p_owner) :
			PlaceHolderScriptInstance(nullptr, Ref<Script>(), p_owner) {}
};

TEST_CASE("[FileDataTablesDock] A resource whose script does not run in the editor is no table (#879)") {
	Ref<Resource> sleeping;
	sleeping.instantiate();
	sleeping->set_script_instance(memnew(SleepingScriptInstance(sleeping.ptr())));
	REQUIRE(sleeping->has_method("to_data_table"));
	CHECK_FALSE(EditorDataDocument::is_table_resource(sleeping.ptr()));
	CHECK_FALSE(FileDataTablesDock::can_show(sleeping.ptr()));
	CHECK_FALSE(FileDataTablesDock::can_open_automatically(sleeping.ptr()));

	// The methods of the class itself still run.
	const Ref<TextLocalizationCatalog> catalog = make_catalog();
	catalog->set_script_instance(memnew(SleepingScriptInstance(catalog.ptr())));
	CHECK(EditorDataDocument::is_table_resource(catalog.ptr()));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A resource table without columns takes a row (#879)") {
	GDREGISTER_CLASS(ColumnlessTableResource);
	Ref<ColumnlessTableResource> resource;
	resource.instantiate();
	DockScope scope(resource);
	scope.edit_mode();
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_column_count() == 0);
	FileDataTablesDock::edit_insert_row(scope.document()->get_history_id(), table, 0, Dictionary());
	DockScope::flush();
	CHECK(table->get_row_count() == 1);
	CHECK(resource->rows == 1);
	scope.press(FileDataTablesDock::TOOL_UNDO);
	CHECK(table->get_row_count() == 0);
	CHECK(resource->rows == 0);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A catalog is saved in its own format and reloaded from disk, Save POT writes the template") {
	for (const String &ending : {
				 String("tres"),
				 String("lcat"),
				 String("csv"),
				 String("json"),
				 String("ini"),
				 String("xml"),
#ifdef MODULE_TOML_ENABLED
				 String("toml"),
#endif
#ifdef MODULE_YAML_ENABLED
				 String("yaml"),
#endif
		 }) {
		const String path = TestUtils::get_temp_path("tables_dock_catalog." + ending);
		Ref<TextLocalizationCatalog> catalog = make_catalog();
		REQUIRE(ResourceSaver::save(catalog, path) == OK);
		catalog = ResourceLoader::load(path, "TextLocalizationCatalog", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(catalog.is_valid());
		catalog->set_path_cache(path);
		{
			DockScope scope(catalog);
			scope.edit_mode();
			const Ref<FileDataTable> table = scope.dock->get_shown_table();
			REQUIRE(table.is_valid());
			// A .tres lists the keys by name.
			const auto find_row = [](const Ref<FileDataTable> &p_table, const String &p_key) {
				int row = 0;
				while (row < p_table->get_row_count() - 1 && p_table->get_cell(row, 0) != Variant(p_key)) {
					row++;
				}
				return row;
			};
			type_cell(scope, find_row(table, "back"), table->find_column("de"), U"Zurück");
			CHECK(EditorDataDocument::get_unsaved_paths().has(path)); // Asked for before quitting.
			CHECK(EditorDataDocument::must_ask_before_reload(catalog)); // A change on disk never drops the edit silently.
			CHECK(EditorDataDocument::save_all() == 1);
			DockScope::flush();
			CHECK_FALSE(scope.document()->is_unsaved());
			if (ending == "lcat") {
				catalog->set_note("hello", "greeting");
				scope.document()->mark_saved();
				CHECK_MESSAGE(scope.dock->get_status_text().contains("not stored in .lcat"), scope.dock->get_status_text());
			}
			const Ref<TextLocalizationCatalog> saved = ResourceLoader::load(path, "TextLocalizationCatalog", ResourceFormatLoader::CACHE_MODE_IGNORE);
			REQUIRE(saved.is_valid());
			CHECK_MESSAGE(saved->get_text("back", "de", "menu") == U"Zurück", ending);
			CHECK_MESSAGE(saved->get_plural_texts("apple", "en").size() == 2, ending);

			// Another program writes the file.
			saved->set_text("hello", "de", "Moin");
			REQUIRE(ResourceSaver::save(saved, path) == OK);
			// What reload_from_file() does for a file of the project (`res://`); the test file is outside.
			catalog->copy_from(ResourceLoader::load(path, "TextLocalizationCatalog", ResourceFormatLoader::CACHE_MODE_IGNORE));
			scope.document()->reloaded();
			DockScope::flush();
			const Ref<FileDataTable> read = scope.dock->get_shown_table();
			REQUIRE(read.is_valid());
			CHECK_MESSAGE(read->get_cell(find_row(read, "hello"), read->find_column("de")) == Variant("Moin"), ending);

			const String pot = TestUtils::get_temp_path("tables_dock_catalog.pot");
			CHECK(scope.dock->save_pot(pot) == OK);
			const String text = FileAccess::get_file_as_string(pot);
			CHECK(text == catalog->to_po());
			CHECK(text.contains("msgctxt \"menu\""));
			DirAccess::remove_absolute(pot);
		}
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A translation CSV shows its gaps, a data CSV stays data") {
	{
		DockScope scope("CSV", "keys,?context,en,de,_note\nHELLO,,Hello,,greeting\nBACK,menu,Back,Zurueck,\nBACK,,Back,Hinten,\nHELLO,,Hi,Hi,\n");
		const Ref<FileDataTable> table = scope.dock->get_shown_table();
		REQUIRE(table.is_valid());
		CHECK(FileDataTablesDock::is_translation_csv(table));
		CHECK(table->get_column_name(1) == StringName("?context")); // The order of the header, though the first row has no context.
		CHECK(table->get_cell_state(0, 3) == FileDataTable::CELL_STATE_MISSING);
		CHECK(table->get_cell_state(1, 4) == FileDataTable::CELL_STATE_NONE); // A note is no translation.
		CHECK(table->get_cell_state(3, 0) == FileDataTable::CELL_STATE_INVALID); // HELLO twice.
		CHECK(table->get_cell_state(2, 0) == FileDataTable::CELL_STATE_NONE); // Another context.
		const String status = scope.dock->get_status_text();
		CHECK_MESSAGE(status.contains("Missing translations: en: 0, de: 1"), status);
		CHECK_MESSAGE(status.contains("1 issue"), status);
		scope.edit_mode();
		type_cell(scope, 0, 3, "Hallo");
		CHECK_MESSAGE(scope.text().contains("HELLO,,Hello,Hallo,greeting"), scope.text());
		CHECK(scope.dock->get_tool_button(FileDataTablesDock::TOOL_ADD_COLUMN)->get_text().contains("Column"));
	}
	{
		// A new locale without a text yet is a column too.
		DockScope scope("CSV", "keys,en,fr\nHELLO,Hello,\n");
		REQUIRE(scope.dock->get_shown_table().is_valid());
		CHECK(scope.dock->get_shown_table()->find_column("fr") == 2);
		CHECK_MESSAGE(scope.dock->get_status_text().contains("fr: 1"), scope.dock->get_status_text());
	}
	// A column that looks like a locale ("id" is Indonesian) next to data columns: a data CSV.
	for (const char *text : { "unit,id,hp\nknight,1,\n", "name,it,count\na,,1\n", "name,hp\nknight,\n", "keys\nA\n" }) {
		DockScope scope("CSV", text);
		const Ref<FileDataTable> table = scope.dock->get_shown_table();
		REQUIRE(table.is_valid());
		CHECK_FALSE(FileDataTablesDock::is_translation_csv(table));
		CHECK(table->get_cell_state(0, table->get_column_count() - 1) == FileDataTable::CELL_STATE_NONE);
		CHECK_FALSE(scope.dock->get_status_text().contains("Missing"));
	}
}

TEST_CASE("[FileDataTablesDock] Catalogs and CSVs opened as TextFile open in the Tables dock") {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	CHECK(FileDataTablesDock::can_show(catalog.ptr()));
	CHECK(FileDataTablesDock::can_open_automatically(catalog.ptr()));
	Ref<TextFile> text_file;
	text_file.instantiate();
	text_file->set_path_cache("res://translations.csv");
	CHECK(FileDataTablesDock::can_show(text_file.ptr()));
	CHECK(FileDataTablesDock::can_open_automatically(text_file.ptr()));
	text_file->set_path_cache("res://notes.txt");
	CHECK_FALSE(FileDataTablesDock::can_show(text_file.ptr()));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] The Files list names a file above the document limit, never \"No data file open\" (#879)") {
	const String path = TestUtils::get_temp_path("tables_list_above_limit.json");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("{\"a\": \"" + String("1,2 ").repeat(300000) + "\"}"); // 1.1 MiB, and no list: it has no pages (#919).
	}
	EditorSettings *editor_settings = EditorSettings::get_singleton();
	const Variant json_limit = editor_settings->get_setting("data_files/json/max_file_size_mb");
	editor_settings->set_setting("data_files/json/max_file_size_mb", 1);
	if (EditorDataDocument::is_above_document_limit(path)) { // Only with the json module.
		FileDataTablesDock *dock = memnew(FileDataTablesDock); // No file listed, as in the editor before the large file.
		SceneTree::get_singleton()->get_root()->add_child(dock);
		DockScope::flush();
		CHECK(dock->get_files_empty_text().contains("No data file open"));
		Ref<TextFile> text_file;
		text_file.instantiate();
		text_file->set_path_cache(path);
		dock->show_opened_elsewhere(text_file);
		DockScope::flush();
		CHECK_FALSE(dock->get_files_empty_text().contains("No data file open"));
		// Listed and marked, also behind an open file.
		Tree *list = find_tree(dock, "FileDataList");
		REQUIRE(list);
		CHECK(list->is_visible());
		REQUIRE(list->get_root()->get_first_child());
		CHECK(String(list->get_root()->get_first_child()->get_metadata(1)) == "tables_list_above_limit.json (too large)");
		CHECK(list->get_selected() == list->get_root()->get_first_child());
		const Ref<Resource> small = make_format("JSON", ITEMS);
		dock->edit(small);
		DockScope::flush();
		REQUIRE(list->get_root()->get_child_count() == 2);
		CHECK(dock->get_shown_table().is_valid());
		list->get_root()->get_child(1)->select(0);
		DockScope::flush();
		CHECK(dock->get_shown_table().is_null());
		CHECK(list->get_selected() == list->get_root()->get_child(1));
		memdelete(dock);
		DockScope::flush();
		if (EditorCommandPalette::get_singleton()) {
			memdelete(EditorCommandPalette::get_singleton());
		}
	}
	editor_settings->set_setting("data_files/json/max_file_size_mb", json_limit);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] One DataLayout shared by two files: Change Type reaches both, a Script tab save saves it (#873)") {
	const String a_path = TestUtils::get_temp_path("tables_dock_shared_a.json");
	const String b_path = TestUtils::get_temp_path("tables_dock_shared_b.json");
	const String layout_path = TestUtils::get_temp_path("tables_dock_shared_data_layout.tres");
	REQUIRE(ResourceSaver::save(make_layout("hp", Variant::STRING), layout_path) == OK);
	const auto disk_type = [&]() {
		const Ref<DataLayout> saved = ResourceLoader::load(layout_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		return saved.is_valid() && saved->get_column("hp").is_valid() ? saved->get_column("hp")->get_value_type() : Variant::NIL;
	};
	{
		DockScope scope("JSON", R"([{"name": "sword", "hp": "5"}, {"name": "shield", "hp": "3"}])");
		const Ref<Resource> a = scope.file;
		a->set_path_cache(a_path);
		scope.dock->load_layout(layout_path);
		const Ref<Resource> b = make_format("JSON", R"([{"name": "bow", "hp": "7"}])");
		b->set_path_cache(b_path);
		scope.dock->edit(b);
		DockScope::flush();
		scope.dock->load_layout(layout_path);
		DockScope::flush();
		const Ref<DataLayout> layout = scope.dock->get_layout();
		REQUIRE(layout.is_valid());
		scope.dock->edit(a);
		DockScope::flush();
		REQUIRE(scope.dock->get_layout() == layout); // One layout, two files.

		scope.edit_mode();
		const int hp = scope.dock->get_shown_table()->find_column("hp");
		REQUIRE(hp >= 0);
		scope.dock->get_grid()->emit_signal(SNAME("column_edit_requested"), hp, DataTableGrid::COLUMN_ACTION_RETYPE, Variant::INT);
		DockScope::flush();
		CHECK(layout->get_column("hp")->get_value_type() == Variant::INT);

		// The other file reads the new type at once.
		scope.dock->edit(b);
		DockScope::flush();
		REQUIRE(scope.dock->get_shown_table().is_valid());
		CHECK(scope.dock->get_shown_table()->get_column_type(scope.dock->get_shown_table()->find_column("hp")) == Variant::INT);

		// A Script tab save of the other file leaves the layout on disk: the change belongs to the file where it was made.
		REQUIRE(ResourceSaver::save(b, b_path) == OK);
		scope.dock->resource_saved(b.ptr());
		DockScope::flush();
		CHECK(disk_type() == Variant::STRING);

		// A Script tab save of that file saves the layout.
		REQUIRE(ResourceSaver::save(a, a_path) == OK);
		scope.dock->resource_saved(a.ptr());
		DockScope::flush();
		CHECK(disk_type() == Variant::INT);
	}
	DirAccess::remove_absolute(a_path);
	DirAccess::remove_absolute(b_path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A pasted block is one undo step (#810 A5)") {
	DockScope scope("JSON", ITEMS);
	scope.edit_mode();
	const String before = scope.text();
	scope.dock->get_grid()->emit_signal(SNAME("cells_pasted"), PackedInt32Array({ 0, 0, 1, 1 }), PackedInt32Array({ 0, 1, 0, 1 }), Array({ "axe", 9, "spear", 4 }));
	DockScope::flush();
	Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 3);
	CHECK(table->get_cell(0, 0) == Variant("axe"));
	CHECK(table->get_cell(1, 1) == Variant(4));
	CHECK(scope.text().contains("spear"));
	CHECK_FALSE(scope.document()->undo().is_empty());
	DockScope::flush();
	CHECK(scope.text() == before);
	CHECK(scope.dock->get_shown_table()->get_cell(0, 0) == Variant("sword"));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Apply Sort Order writes the sorted rows; a selected cell enables the column moves (#810 A7)") {
	DockScope scope("JSON", ITEMS);
	scope.edit_mode();
	DataTableGrid *grid = scope.dock->get_grid();
	CHECK_FALSE(scope.enabled(FileDataTablesDock::TOOL_APPLY_SORT_ORDER));
	grid->set_sort_column(1);
	grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
	DockScope::flush();
	CHECK(grid->get_table_row(0) == 2); // bow, hp 7.
	CHECK(scope.enabled(FileDataTablesDock::TOOL_APPLY_SORT_ORDER));
	scope.press(FileDataTablesDock::TOOL_APPLY_SORT_ORDER);
	const String text = scope.text();
	CHECK(text.find("bow") < text.find("sword"));
	CHECK(text.find("sword") < text.find("shield"));
	CHECK(grid->get_sort_column() == DataTableGrid::SORT_COLUMN_NONE);

	grid->select_cell(0, 0);
	DockScope::flush();
	CHECK_FALSE(scope.enabled(FileDataTablesDock::TOOL_MOVE_COLUMN_LEFT));
	CHECK(scope.enabled(FileDataTablesDock::TOOL_MOVE_COLUMN_RIGHT));
	scope.press(FileDataTablesDock::TOOL_MOVE_COLUMN_RIGHT);
	CHECK(scope.dock->get_shown_table()->get_column_name(1) == StringName("name"));
	CHECK(scope.enabled(FileDataTablesDock::TOOL_MOVE_COLUMN_LEFT));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] An empty CSV offers its first column, not a row (#810 A8)") {
	DockScope scope("CSV", "");
	scope.edit_mode();
	CHECK(scope.dock->get_empty_text().contains("CSV"));
	CHECK_FALSE(scope.enabled(FileDataTablesDock::TOOL_ADD_ROW));
	scope.press(FileDataTablesDock::TOOL_ADD_ROW);
	CHECK(scope.text().strip_edges().is_empty());
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Change Type follows the DataLayout; cells that do not convert are cleared in one undo step (#810 A11)") {
	DockScope scope("JSON", R"([{"name": "sword", "hp": "5"}, {"name": "shield", "hp": "many"}])");
	Ref<DataLayout> layout = make_layout("hp", Variant::STRING);
	load_layout_file(scope.dock, layout, "tables_dock_change_type_data_layout.tres");
	DockScope::flush();
	REQUIRE(scope.dock->get_layout().is_valid());
	scope.edit_mode();
	const String before = scope.text();
	const int hp = scope.dock->get_shown_table()->find_column("hp");
	REQUIRE(hp >= 0);
	scope.dock->get_grid()->emit_signal(SNAME("column_edit_requested"), hp, DataTableGrid::COLUMN_ACTION_RETYPE, Variant::INT);
	DockScope::flush();
	Ref<FileDataTable> table = scope.dock->get_shown_table();
	CHECK(table->get_column_type(hp) == Variant::INT);
	CHECK(table->get_cell(0, hp) == Variant(5));
	CHECK_FALSE(table->has_cell(1, hp));
	CHECK_FALSE(scope.text().contains("many"));
	CHECK(scope.dock->get_layout()->get_column("hp")->get_value_type() == Variant::INT);
	table->reload();
	CHECK(table->get_column_type(hp) == Variant::INT); // The layout does not take the old type back.

	CHECK_FALSE(scope.document()->undo().is_empty());
	DockScope::flush();
	CHECK(scope.text() == before);
	CHECK(scope.dock->get_shown_table()->get_cell(1, hp) == Variant("many"));
	CHECK(scope.dock->get_layout()->get_column("hp")->get_value_type() == Variant::STRING); // The same undo step.
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Change Type with a DataLayout undoes the layout type too and saves the layout with the file (#810 A11)") {
	const String data_path = TestUtils::get_temp_path("tables_dock_retype.json");
	const String layout_path = TestUtils::get_temp_path("tables_dock_retype_data_layout.tres");
	REQUIRE(ResourceSaver::save(make_layout("hp", Variant::STRING), layout_path) == OK);
	const auto disk_type = [&]() {
		const Ref<DataLayout> saved = ResourceLoader::load(layout_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		return saved.is_valid() && saved->get_column("hp").is_valid() ? saved->get_column("hp")->get_value_type() : Variant::NIL;
	};
	{
		DockScope scope("JSON", R"([{"name": "sword", "hp": "5"}, {"name": "shield", "hp": "many"}])");
		scope.file->set_path_cache(data_path); // Save writes here.
		scope.dock->load_layout(layout_path);
		DockScope::flush();
		REQUIRE(scope.dock->get_layout().is_valid());
		const Ref<DataLayout> layout = scope.dock->get_layout();
		scope.edit_mode();
		const String before = scope.text();
		const int hp = scope.dock->get_shown_table()->find_column("hp");
		REQUIRE(hp >= 0);
		scope.dock->get_grid()->emit_signal(SNAME("column_edit_requested"), hp, DataTableGrid::COLUMN_ACTION_RETYPE, Variant::INT);
		DockScope::flush();
		const String after = scope.text();
		CHECK(layout->get_column("hp")->get_value_type() == Variant::INT);
		CHECK(disk_type() == Variant::STRING); // Not saved before the file is.

		// Undo restores cells, text and layout type at once; redo sets them again.
		CHECK_FALSE(scope.document()->undo().is_empty());
		DockScope::flush();
		CHECK(scope.text() == before);
		CHECK(layout->get_column("hp")->get_value_type() == Variant::STRING);
		CHECK(scope.dock->get_shown_table()->get_cell(1, hp) == Variant("many"));
		CHECK_FALSE(scope.document()->has_undo());
		CHECK_FALSE(scope.document()->redo().is_empty());
		DockScope::flush();
		CHECK(scope.text() == after);
		CHECK(layout->get_column("hp")->get_value_type() == Variant::INT);

		// Saving the data file saves the layout; undo and a second save put the old type back on disk.
		REQUIRE(scope.document()->save() == OK);
		DockScope::flush();
		CHECK(disk_type() == Variant::INT);
		CHECK_FALSE(scope.document()->undo().is_empty());
		DockScope::flush();
		CHECK(disk_type() == Variant::INT); // Undo alone writes nothing.
		REQUIRE(scope.document()->save() == OK);
		DockScope::flush();
		CHECK(disk_type() == Variant::STRING);
	}
	DirAccess::remove_absolute(data_path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A value that does not fit is refused with the reason, nothing is written (#810 A12)") {
	DockScope scope("JSON", ITEMS);
	scope.edit_mode();
	const String before = scope.text();
	const String reason = "\"abc\" is not a value of the column \"hp\" (int). Nothing was changed.";
	scope.dock->get_grid()->emit_signal(SNAME("cells_refused"), PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), PackedStringArray({ "abc" }), reason);
	DockScope::flush();
	CHECK(scope.dock->get_status_text().contains(reason));
	CHECK(scope.text() == before);
	CHECK(scope.dock->get_shown_table()->get_cell(0, 1) == Variant(5));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A layout without a matching column, or no layout at all, is refused (#810 K5)") {
	DockScope scope("JSON", ITEMS);
	load_layout_file(scope.dock, make_layout("speed", Variant::FLOAT), "tables_dock_wrong_data_layout.tres");
	DockScope::flush();
	CHECK(scope.dock->get_status_text().contains("has no columns to take."));
	CHECK(scope.dock->get_layout().is_null());
	CHECK(scope.dock->get_shown_table()->get_row_count() == 3);

	Ref<Resource> other;
	other.instantiate();
	load_layout_file(scope.dock, other, "tables_dock_no_data_layout.tres");
	DockScope::flush();
	CHECK(scope.dock->get_status_text().contains("is no DataLayout."));
	CHECK(scope.dock->get_layout().is_null());
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A nested value shows as {…} or [3] and is not edited here (#810 K6)") {
	DockScope scope("JSON", R"([{"name": "sword", "stats": {"hp": 5}, "tags": ["a", "b", "c"]}])");
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	REQUIRE(table.is_valid());
	const int stats = table->find_column("stats");
	const int tags = table->find_column("tags");
	REQUIRE(stats >= 0);
	REQUIRE(tags >= 0);
	CHECK(scope.dock->get_grid()->get_shown_text(0, stats) == U"{…}");
	CHECK(scope.dock->get_grid()->get_shown_text(0, tags) == "[3]");
	scope.edit_mode();
	const String before = scope.text();
	scope.dock->get_grid()->emit_signal(SNAME("cell_edited"), 0, stats, "x");
	DockScope::flush();
	CHECK(scope.text() == before);
	CHECK(scope.dock->get_status_text().contains("Tree dock"));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Column edits are written at once and keep the key order (#810 A3)") {
	struct Case {
		const char *format;
		const char *text;
	};
	const Case cases[] = {
		{ "JSON", R"([{"name": "sword", "hp": 5, "cost": 10}, {"name": "shield", "hp": 3, "cost": 20}])" },
		{ "TOML", "[[items]]\nname = \"sword\"\nhp = 5\ncost = 10\n\n[[items]]\nname = \"shield\"\nhp = 3\ncost = 20\n" },
	};
	for (const Case &c : cases) {
		INFO(c.format);
		DockScope scope(c.format, c.text);
		scope.document()->mark_saved();
		scope.edit_mode();
		DataTableGrid *grid = scope.dock->get_grid();
		grid->emit_signal(SNAME("column_edit_requested"), 3, DataTableGrid::COLUMN_ACTION_INSERT, Dictionary{ { "name", "rare" }, { "type", Variant::BOOL } });
		DockScope::flush();
		CHECK(scope.dock->get_shown_table()->find_column("rare") == 3);
		CHECK(scope.document()->is_unsaved());
		CHECK(scope.text().contains("rare"));

		grid->emit_signal(SNAME("column_edit_requested"), 1, DataTableGrid::COLUMN_ACTION_RENAME, "health");
		DockScope::flush();
		const String text = scope.text();
		CHECK_FALSE(text.contains("hp"));
		CHECK(text.find("name") < text.find("health"));
		CHECK(text.find("health") < text.find("cost")); // The renamed key stays in its place.
		CHECK(scope.dock->get_shown_table()->get_column_name(1) == StringName("health"));
	}
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A table opened before reads the file again only when it is needed (#879)") {
	DockScope scope("JSON", R"({"first": [{"n": 1}, {"n": 2}], "second": [{"m": 1}]})");
	scope.edit_mode();
	const TypedArray<Node> lists = scope.dock->find_children("*", "FileDataNameList", true, false);
	REQUIRE(lists.size() == 2); // Files and Tables.
	Tree *list = Object::cast_to<Tree>(lists[1]);
	const auto open_table = [&](int p_index) {
		list->get_root()->get_child(p_index)->select(0);
		DockScope::flush();
	};
	const auto add_column = [&](const String &p_name) {
		scope.dock->get_grid()->emit_signal(SNAME("column_edit_requested"), 1, DataTableGrid::COLUMN_ACTION_INSERT, Dictionary{ { "name", p_name }, { "type", Variant::BOOL } });
		DockScope::flush();
	};
	const Ref<FileDataTable> first = scope.dock->get_shown_table();
	REQUIRE(first->find_column("n") == 0);
	const String original = scope.text();
	add_column("a");
	const String with_a = scope.text();
	REQUIRE(with_a != original);

	open_table(1);
	const Ref<FileDataTable> second = scope.dock->get_shown_table();
	REQUIRE(second != first);
	SIGNAL_WATCH(first->get_table().ptr(), SNAME("columns_changed"));
	add_column("b");
	const String with_b = scope.text();
	REQUIRE(with_b != with_a);
	SIGNAL_CHECK_FALSE(SNAME("columns_changed")); // Nobody shows it: nothing is read.
	CHECK(first->is_stale());

	// Text typed in the Script tab: the list counts its rows, the table has them when it is shown again.
	REQUIRE(scope.document()->commit_text(with_b.replace("{\"n\": 1", "{\"n\": 0}, {\"n\": 1"), "Edit"));
	DockScope::flush();
	REQUIRE(scope.text() != with_b);
	CHECK(first->get_row_count() == 2);
	CHECK(list->get_root()->get_child(0)->get_text(1).begins_with("3 "));
	SIGNAL_UNWATCH(first->get_table().ptr(), SNAME("columns_changed"));
	open_table(0);
	CHECK(scope.dock->get_shown_table() == first);
	CHECK(first->get_row_count() == 3);
	CHECK_FALSE(first->is_stale());

	// The undo of a step of a hidden table works on its current rows.
	open_table(1);
	for (const String &text : { with_b, with_a, original }) {
		CHECK_FALSE(scope.document()->undo().is_empty());
		DockScope::flush();
		CHECK(scope.text() == text);
	}
	for (const String &text : { with_a, with_b }) {
		CHECK_FALSE(scope.document()->redo().is_empty());
		DockScope::flush();
		CHECK(scope.text() == text);
	}
	open_table(0);
	CHECK(first->get_row_count() == 2);
	CHECK(first->find_column("a") == 1);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] Column actions undo and redo one by one, in order (#810 A4)") {
	DockScope scope("JSON", ITEMS);
	scope.edit_mode();
	DataTableGrid *grid = scope.dock->get_grid();
	PackedStringArray texts;
	texts.push_back(scope.text());
	grid->emit_signal(SNAME("column_edit_requested"), 2, DataTableGrid::COLUMN_ACTION_INSERT, Dictionary{ { "name", "rare" }, { "type", Variant::BOOL } });
	DockScope::flush();
	texts.push_back(scope.text());
	grid->emit_signal(SNAME("column_edit_requested"), 1, DataTableGrid::COLUMN_ACTION_RENAME, "health");
	DockScope::flush();
	texts.push_back(scope.text());
	grid->select_cell(0, 2);
	scope.press(FileDataTablesDock::TOOL_MOVE_COLUMN_LEFT);
	texts.push_back(scope.text());
	grid->emit_signal(SNAME("column_edit_requested"), 0, DataTableGrid::COLUMN_ACTION_REMOVE, Variant());
	DockScope::flush();
	texts.push_back(scope.text());
	for (int i = 1; i < texts.size(); i++) {
		CHECK_MESSAGE(texts[i] != texts[i - 1], "step ", i, " wrote nothing");
	}
	for (int i = texts.size() - 2; i >= 0; i--) {
		CHECK_FALSE(scope.document()->undo().is_empty());
		DockScope::flush();
		CHECK_MESSAGE(scope.text() == texts[i], "undo to step ", i);
	}
	for (int i = 1; i < texts.size(); i++) {
		CHECK_FALSE(scope.document()->redo().is_empty());
		DockScope::flush();
		CHECK_MESSAGE(scope.text() == texts[i], "redo to step ", i);
	}
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A cell that does not fit the layout is red with the reason and counted (#810 K3)") {
	DockScope scope("JSON", R"([{"name": "sword", "hp": 5}, {"name": "shield", "hp": "many"}])");
	load_layout_file(scope.dock, make_layout("hp", Variant::INT), "tables_dock_misfit_data_layout.tres");
	DockScope::flush();
	const Ref<FileDataTable> table = scope.dock->get_shown_table();
	const int hp = table->find_column("hp");
	CHECK(table->get_cell_state(1, hp) == FileDataTable::CELL_STATE_INVALID);
	CHECK(table->get_cell_message(1, hp).contains("many"));
	CHECK(table->get_cell_state(0, hp) == FileDataTable::CELL_STATE_NONE);
	CHECK(scope.dock->get_status_text().contains("1 cell does not fit its type"));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] The column menu and a title click sort the view and enable Apply Sort Order (#810 A7)") {
	DockScope scope("JSON", ITEMS);
	scope.edit_mode();
	DataTableGrid *grid = scope.dock->get_grid();
	Array once;
	once.push_back(Array());
	SIGNAL_WATCH(grid, "sort_changed");
	grid->set_sort_column(1);
	SIGNAL_CHECK("sort_changed", once);
	grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING); // Only the order: still announced.
	SIGNAL_CHECK("sort_changed", once);
	grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
	SIGNAL_CHECK_FALSE("sort_changed");
	SIGNAL_UNWATCH(grid, "sort_changed");
	DockScope::flush();
	CHECK(scope.enabled(FileDataTablesDock::TOOL_APPLY_SORT_ORDER));
}

// A grid that notes the table rows it draws (the font color is asked once per drawn cell).
class DrawCountingGrid : public FileDataTablesGrid {
public:
	mutable HashSet<int> drawn_rows;

protected:
	virtual Color _get_cell_font_color(int p_row, int p_column) const override {
		drawn_rows.insert(p_row);
		return FileDataTablesGrid::_get_cell_font_color(p_row, p_column);
	}
};

TEST_CASE("[FileDataTablesDock][SceneTree] A big table draws only the rows on screen (#810 B5)") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_column("hp", Variant::INT);
	for (int i = 0; i < 20000; i++) {
		Dictionary row;
		row["name"] = "item " + itos(i);
		row["hp"] = i;
		table->add_row(row);
	}
	DrawCountingGrid *grid = memnew(DrawCountingGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	grid->queue_redraw();
	DockScope::flush();
	// 300 px show about a dozen rows; a few more around them are fine, never the whole table.
	REQUIRE_FALSE(grid->drawn_rows.is_empty());
	CHECK_LT(grid->drawn_rows.size(), 60u);
	CHECK(grid->drawn_rows.has(0));
	CHECK_FALSE(grid->drawn_rows.has(19999));

	grid->drawn_rows.clear();
	grid->ensure_cell_visible(15000, 0);
	grid->queue_redraw();
	DockScope::flush();
	REQUIRE_FALSE(grid->drawn_rows.is_empty());
	CHECK_LT(grid->drawn_rows.size(), 60u);
	CHECK(grid->drawn_rows.has(15000));
	for (const int row : grid->drawn_rows) {
		CHECK_GE(row, 14940);
		CHECK_LE(row, 15060);
	}
	memdelete(grid);
}

#ifdef MODULE_BINARY_LAYOUT_ENABLED
// A binary layout file of two records (`name` 8 bytes of text, `hp` int32) and its layout next to it.
static Ref<BinaryLayout> make_binary_layout() {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("name", BinaryLayout::FIELD_TEXT, 8);
	layout->add_field("hp", BinaryLayout::FIELD_INT32);
	return layout;
}

static Array read_binary(const String &p_path, const Ref<BinaryLayout> &p_layout) {
	const Ref<BinaryRecordReader> reader = BinaryRecordReader::open(p_path, p_layout);
	return reader.is_valid() && reader->is_open() ? reader->read_records(int(reader->get_record_count())) : Array();
}

#ifdef MODULE_PARQUET_ENABLED
// A Parquet file with `p_rows` drops, every tenth without a level, shown in a dock.
struct ParquetDock {
	const String path = TestUtils::get_temp_path("tables_dock_drops.parquet");
	DockScope scope = DockScope("JSON", ITEMS);
	FileDataTablesDock *dock = scope.dock;
	LineEdit *filter = nullptr;

	explicit ParquetDock(int p_rows, int p_cut = 0) {
		Array records;
		for (int i = 0; i < p_rows; i++) {
			Dictionary record({ { "item_name", vformat("Item %d", i) }, { "level", i % 50 }, { "price", p_rows - i } });
			if (i % 10 == 2) {
				record.erase("level");
			}
			records.push_back(record);
		}
		Ref<ParquetOptions> options;
		if (p_rows == 0) { // Without a record only a layout names the columns.
			options.instantiate();
			options->set_layout(make_layout("item_name", Variant::STRING));
		}
		const PackedByteArray bytes = ParquetSerializer::serialize(records, options);
		write(bytes.slice(0, bytes.size() - p_cut));
		const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(FileDataTablesDock::is_paged_file(file.ptr()));
		CHECK(FileDataTablesDock::can_open_automatically(file.ptr()));
		CHECK_FALSE(FileDataTreeDock::can_open_automatically(file.ptr()));
		dock->edit_paged(file);
		DockScope::flush();
		filter = find_edit(dock, "Filter the whole file");
		REQUIRE(filter);
	}
	void write(const PackedByteArray &p_bytes) const {
		const Ref<FileAccess> access = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(access.is_valid());
		access->store_buffer(p_bytes);
	}
	static LineEdit *find_edit(Node *p_parent, const String &p_placeholder) {
		for (Node *node : p_parent->iterate_children()) {
			LineEdit *edit = Object::cast_to<LineEdit>(node);
			if (edit && edit->get_placeholder() == p_placeholder) {
				return edit;
			}
			edit = find_edit(node, p_placeholder);
			if (edit) {
				return edit;
			}
		}
		return nullptr;
	}
	// The button of the mode switch or of the page bar with this start of its tooltip.
	Button *button(const String &p_tooltip, Node *p_parent = nullptr) const {
		for (Node *node : (p_parent ? p_parent : dock)->iterate_children()) {
			Button *found = Object::cast_to<Button>(node);
			if (found && found->get_tooltip_text().begins_with(p_tooltip)) {
				return found;
			}
			found = button(p_tooltip, node);
			if (found) {
				return found;
			}
		}
		return nullptr;
	}
	void press(const String &p_tooltip) const {
		Button *found = button(p_tooltip);
		REQUIRE(found);
		REQUIRE_FALSE(found->is_disabled());
		found->emit_signal(SceneStringName(pressed));
		DockScope::flush();
	}
	// Undo or redo, as Ctrl+Z: the dock has no visible button for a file in pages.
	void step(bool p_redo) const {
		dock->get_tool_button(p_redo ? FileDataTablesDock::TOOL_REDO : FileDataTablesDock::TOOL_UNDO)->emit_signal(SceneStringName(pressed));
		DockScope::flush();
	}
	Ref<DataTableView> view() const { return dock->get_shown_table()->get_view(); }
	// Runs a started sort or filter to its end.
	void finish() const {
		for (int i = 0; i < 10000 && view()->is_loading(); i++) {
			view()->step();
		}
		REQUIRE(view()->get_state() == DataTableView::STATE_READY);
		DockScope::flush();
	}
	void filter_rows(const String &p_text) const {
		view()->set_threaded(false);
		filter->set_text(p_text);
		filter->emit_signal(SceneStringName(text_submitted), p_text);
		finish();
	}
	~ParquetDock() { DirAccess::remove_absolute(path); }
};

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A Parquet file opens in pages, without any setup (REQ-19)") {
	const ParquetDock parquet(2500);
	FileDataTablesDock *dock = parquet.dock;
	REQUIRE(dock->get_shown_table().is_valid());
	CHECK(dock->get_page_text() == "Page 1 of 3 | 2,500 rows");
	CHECK(dock->get_shown_table()->get_row_count() == 1000);
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_empty_text() == "");
	CHECK(dock->get_no_rows_text() == "");
	CHECK_FALSE(dock->get_grid()->is_editable());
	CHECK_FALSE(parquet.button("Edit Mode: the dock edits the file.")->is_disabled());
	CHECK_FALSE(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->is_visible());

	// A missing value is empty, not 0.
	CHECK(dock->get_grid()->get_shown_text(0, 1) == "0");
	CHECK_FALSE(dock->get_shown_table()->has_cell(2, 1));
	CHECK(dock->get_grid()->get_absent_text() == " ");

	// Every button of the page bar.
	CHECK(parquet.button("First page")->is_disabled());
	CHECK(parquet.button("Previous page")->is_disabled());
	parquet.press("Next page");
	CHECK(dock->get_page_text() == "Page 2 of 3 | 2,500 rows");
	CHECK(dock->get_shown_table()->get_cell(0, 0) == Variant("Item 1000"));
	CHECK(dock->get_grid()->get_row_number_offset() == 1000);
	parquet.press("Last page");
	CHECK(dock->get_page_text() == "Page 3 of 3 | 2,500 rows");
	CHECK(dock->get_shown_table()->get_row_count() == 500);
	CHECK(parquet.button("Next page")->is_disabled());
	CHECK(parquet.button("Last page")->is_disabled());
	parquet.press("Previous page");
	CHECK(dock->get_page_text() == "Page 2 of 3 | 2,500 rows");
	parquet.press("First page");
	CHECK(dock->get_page_text() == "Page 1 of 3 | 2,500 rows");

	// The other files have no page bar, and their missing values keep the dash.
	dock->edit(parquet.scope.file);
	DockScope::flush();
	CHECK(dock->get_page_text() == "");
	CHECK(dock->get_grid()->get_absent_text() == "");
	CHECK(dock->get_grid()->get_row_number_offset() == 0);
	CHECK(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->is_visible());
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A file clicked again stays one entry (REQ-19, REQ-23)") {
	const ParquetDock parquet(3);
	const String other_path = TestUtils::get_temp_path("tables_dock_between.parquet");
	REQUIRE(DirAccess::copy_absolute(parquet.path, other_path) == OK);
	{
		const Ref<Resource> file = ResourceLoader::load(parquet.path);
		CHECK(ResourceLoader::load(parquet.path) == file);
		CHECK(ResourceLoader::load(parquet.path, "", ResourceFormatLoader::CACHE_MODE_IGNORE) != file);
		parquet.dock->edit_paged(ResourceLoader::load(other_path));
		DockScope::flush();
		parquet.dock->edit_paged(file); // The dock has another instance of it.
		DockScope::flush();
	}
	int entries = 0;
	const TypedArray<Node> trees = parquet.dock->find_children("*", "Tree", true, false);
	for (int i = 0; i < trees.size(); i++) {
		const TreeItem *root = Object::cast_to<Tree>(trees[i])->get_root();
		for (const TreeItem *item = root ? root->get_first_child() : nullptr; item; item = item->get_next()) {
			entries += item->get_text(0).contains(".parquet") ? 1 : 0;
		}
	}
	CHECK(entries == 2);
	CHECK(parquet.view()->get_path() == parquet.path);
	DirAccess::remove_absolute(other_path);
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] The filter keeps the focus in Edit Mode (REQ-25)") {
	const ParquetDock parquet(30);
	parquet.press("Edit Mode");
	parquet.filter->grab_focus();
	REQUIRE(parquet.filter->has_focus());
	parquet.filter_rows("Item 2");
	CHECK(parquet.view()->get_row_count() == 11);
	CHECK(parquet.filter->has_focus());
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] Sort and filter look at the whole file (REQ-19)") {
	const ParquetDock parquet(2500);
	FileDataTablesDock *dock = parquet.dock;
	parquet.view()->set_threaded(false);
	dock->get_grid()->set_sort_column(2);
	parquet.finish();
	CHECK(dock->get_shown_table()->get_cell(0, 0) == Variant("Item 2499")); // The lowest price is on the last page.

	parquet.filter_rows("Item 249");
	CHECK(dock->get_page_text() == "Page 1 of 1 | 11 of 2,500 rows"); // 249 and 2490 to 2499.
	parquet.filter_rows("nothing like this");
	CHECK(dock->get_shown_table()->get_row_count() == 0);
	CHECK(dock->get_no_rows_text() == ""); // The file has rows.
	CHECK(dock->get_empty_text() == "No row matches the filter.");
	CHECK_FALSE(dock->get_grid()->is_visible());
	CHECK(dock->get_page_text() == "Page 1 of 1 | 0 of 2,500 rows"); // The page bar stays.
	parquet.filter_rows("");
	CHECK(dock->get_empty_text() == "");
	CHECK(dock->get_grid()->is_visible());
	CHECK(dock->get_page_text() == "Page 1 of 3 | 2,500 rows");
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A file without records shows its columns and says so (REQ-19)") {
	const ParquetDock parquet(0);
	REQUIRE(parquet.dock->get_shown_table().is_valid());
	CHECK(parquet.dock->get_shown_table()->get_column_count() == 1);
	CHECK(parquet.dock->get_no_rows_text() == "This table has no rows.");
	CHECK(parquet.dock->get_page_text() == "Page 1 of 1 | 0 rows");
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A cut file shows the reason, the dock goes on (REQ-15)") {
	ERR_PRINT_OFF;
	const ParquetDock parquet(20, 9);
	ERR_PRINT_ON;
	FileDataTablesDock *dock = parquet.dock;
	CHECK(dock->get_alert_text() == "tables_dock_drops.parquet is broken: the end of the file is missing.");
	CHECK(dock->get_shown_table().is_null());
	CHECK(dock->get_page_text() == "");
	const Button *edit = parquet.button("tables_dock_drops.parquet is broken");
	REQUIRE(edit);
	CHECK(edit->is_disabled());
	dock->edit(parquet.scope.file);
	DockScope::flush();
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_shown_table().is_valid());
}
TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] Changes on two pages are counted, undone and saved (REQ-23, REQ-25)") {
	const ParquetDock parquet(2500);
	FileDataTablesDock *dock = parquet.dock;
	FileDataTablesGrid *grid = dock->get_grid();
	parquet.view()->set_threaded(false);
	parquet.press("Edit Mode");
	REQUIRE(grid->is_editable());
	CHECK_FALSE(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->is_disabled());
	CHECK(dock->get_tool_button(FileDataTablesDock::TOOL_DELETE_ROWS)->is_disabled());

	// A cell of the first page, a missing one of the second.
	grid->emit_signal(SNAME("cell_edited"), 1, 2, 20);
	parquet.press("Next page");
	grid->emit_signal(SNAME("cell_edited"), 2, 1, 7);
	DockScope::flush();
	CHECK(dock->get_status_text().ends_with("2 cells changed, not saved"));
	CHECK(dock->get_unsaved_binary_paths().has(parquet.path));

	// A row below the first one, and a column. They count too, the cells of the new row do not.
	grid->select_row(0);
	dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->emit_signal(SceneStringName(pressed));
	DockScope::flush();
	CHECK(dock->get_page_text() == "Page 2 of 3 | 2,501 rows");
	CHECK_FALSE(dock->get_shown_table()->has_cell(1, 0));
	grid->emit_signal(SNAME("cell_edited"), 1, 0, "Torch");
	grid->emit_signal(SNAME("column_edit_requested"), 3, int(DataTableGrid::COLUMN_ACTION_INSERT), Dictionary({ { "name", "rare" }, { "type", int(Variant::BOOL) } }));
	DockScope::flush();
	CHECK(dock->get_shown_table()->get_column_type(3) == Variant::BOOL);
	CHECK(dock->get_status_text().ends_with("2 cells changed, 1 row and 1 column added, not saved"));

	// Back to the file as it is, and forward again. The page of the change is shown.
	for (int i = 0; i < 5; i++) {
		CHECK(EditorDataDocument::test_undo_redo->has_undo());
		parquet.step(false);
	}
	CHECK_FALSE(EditorDataDocument::test_undo_redo->has_undo());
	CHECK(dock->get_unsaved_binary_paths().is_empty());
	CHECK(dock->get_page_text() == "Page 1 of 3 | 2,500 rows");
	CHECK(dock->get_shown_table()->get_cell(1, 2) == Variant(2499));
	for (int i = 0; i < 5; i++) {
		parquet.step(true);
	}
	CHECK(dock->get_status_text().ends_with("2 cells changed, 1 row and 1 column added, not saved"));

	// Only Save writes. Undo starts new then.
	dock->save_binary_files();
	dock->finish_saves();
	parquet.finish();
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_unsaved_binary_paths().is_empty());
	CHECK_FALSE(EditorDataDocument::test_undo_redo->has_undo());
	const Array saved = ParquetDeserializer::deserialize_from_file(parquet.path);
	REQUIRE(saved.size() == 2501);
	CHECK(Dictionary(saved[1])["price"] == Variant(20));
	CHECK(Dictionary(saved[1001])["item_name"] == Variant("Torch"));
	CHECK(Dictionary(saved[1003])["level"] == Variant(7));
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] Rows and columns are deleted, moved and renamed with undo (REQ-23)") {
	const ParquetDock parquet(20);
	FileDataTablesDock *dock = parquet.dock;
	FileDataTablesGrid *grid = dock->get_grid();
	parquet.view()->set_threaded(false);
	parquet.press("Edit Mode");

	grid->emit_signal(SNAME("rows_removal_requested"), PackedInt32Array({ 3, 1 }));
	DockScope::flush();
	CHECK(dock->get_page_text() == "Page 1 of 1 | 18 rows");
	CHECK(dock->get_status_text().ends_with("2 rows deleted, not saved"));
	parquet.step(false);
	CHECK(dock->get_shown_table()->get_cell(1, 0) == Variant("Item 1"));
	CHECK(dock->get_shown_table()->get_cell(3, 0) == Variant("Item 3"));

	grid->select_row(4);
	dock->get_tool_button(FileDataTablesDock::TOOL_DUPLICATE_ROWS)->emit_signal(SceneStringName(pressed));
	DockScope::flush();
	CHECK(dock->get_shown_table()->get_cell(5, 0) == Variant("Item 4"));
	parquet.step(false);

	grid->emit_signal(SNAME("column_edit_requested"), 2, int(DataTableGrid::COLUMN_ACTION_RENAME), "cost");
	grid->emit_signal(SNAME("column_edit_requested"), 1, int(DataTableGrid::COLUMN_ACTION_REMOVE), Variant());
	DockScope::flush();
	REQUIRE(dock->get_shown_table()->get_column_count() == 2);
	CHECK(dock->get_shown_table()->get_column_name(1) == StringName("cost"));
	CHECK(dock->get_status_text().ends_with("1 column changed, 1 column deleted, not saved"));
	// A name that is taken: the red bar, nothing changes.
	grid->emit_signal(SNAME("column_edit_requested"), 1, int(DataTableGrid::COLUMN_ACTION_RENAME), "item_name");
	DockScope::flush();
	CHECK(dock->get_alert_text() == "The table has a column of this name.");
	parquet.step(false);
	parquet.step(false);
	DockScope::flush();
	CHECK(dock->get_shown_table()->get_column_name(2) == StringName("price"));
	CHECK(dock->get_unsaved_binary_paths().is_empty());
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A value that does not fit, and a new column type (REQ-23)") {
	const ParquetDock parquet(20);
	FileDataTablesDock *dock = parquet.dock;
	FileDataTablesGrid *grid = dock->get_grid();
	parquet.view()->set_threaded(false);
	parquet.press("Edit Mode");

	grid->emit_signal(SNAME("cells_refused"), PackedInt32Array({ 1 }), PackedInt32Array({ 2 }), PackedStringArray({ "cheap" }), "");
	DockScope::flush();
	CHECK(dock->get_alert_text() == "\"cheap\" is no int. The cell keeps 19.");
	CHECK(dock->get_unsaved_binary_paths().is_empty());

	// Every int fits a String: no question.
	grid->emit_signal(SNAME("column_edit_requested"), 2, int(DataTableGrid::COLUMN_ACTION_RETYPE), int(Variant::STRING));
	DockScope::flush();
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_shown_table()->get_cell(1, 2) == Variant("19"));

	// No name is an int: the dialog says how many become empty, and changes nothing before Change.
	grid->emit_signal(SNAME("column_edit_requested"), 0, int(DataTableGrid::COLUMN_ACTION_RETYPE), int(Variant::INT));
	DockScope::flush();
	ConfirmationDialog *dialog = nullptr;
	for (Node *node : dock->iterate_children()) {
		ConfirmationDialog *found = Object::cast_to<ConfirmationDialog>(node);
		dialog = found && found->get_title() == "Change Column Type" ? found : dialog;
	}
	REQUIRE(dialog);
	CHECK(dialog->get_text() == "\"item_name\" from String to int:\n20 values are no int. They become empty.");
	CHECK(dock->get_shown_table()->get_column_type(0) == Variant::STRING);
	dialog->emit_signal(SceneStringName(confirmed));
	DockScope::flush();
	CHECK(dock->get_shown_table()->get_column_type(0) == Variant::INT);
	CHECK_FALSE(dock->get_shown_table()->has_cell(0, 0));
	parquet.step(false);
	CHECK(dock->get_shown_table()->get_cell(0, 0) == Variant("Item 0"));
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A cancelled or refused Save keeps the file and the changes (REQ-24, REQ-25)") {
	const ParquetDock parquet(2500);
	FileDataTablesDock *dock = parquet.dock;
	const PackedByteArray old_file = FileAccess::get_file_as_bytes(parquet.path);
	parquet.view()->set_threaded(false);
	parquet.press("Edit Mode");
	dock->get_grid()->emit_signal(SNAME("cell_edited"), 1, 2, 20);
	DockScope::flush();

	// Cancelled between two groups of rows. Paging works meanwhile, editing does not.
	dock->set_first_job_usec(0);
	dock->save_binary_files();
	CHECK_FALSE(dock->work_jobs(0));
	parquet.press("Next page");
	CHECK(dock->get_page_text() == "Page 2 of 3 | 2,500 rows");
	CHECK(dock->get_progress_text() == "Saving tables_dock_drops.parquet");
	CHECK_FALSE(dock->get_grid()->is_editable());
	CHECK(dock->get_tool_button(FileDataTablesDock::TOOL_ADD_ROW)->is_disabled());
	parquet.press("Stop. The file and the changes");
	CHECK(dock->get_progress_text() == "");
	CHECK(dock->get_grid()->is_editable());
	CHECK(FileAccess::get_file_as_bytes(parquet.path) == old_file);
	CHECK_FALSE(FileAccess::exists(parquet.path + ".tmp"));
	CHECK(dock->get_status_text().ends_with("1 cell changed, not saved"));

	// The temp file cannot be written: a folder has its name.
	REQUIRE(DirAccess::make_dir_absolute(parquet.path + ".tmp") == OK);
	dock->save_binary_files();
	DockScope::flush();
	DirAccess::remove_absolute(parquet.path + ".tmp");
	CHECK(dock->get_alert_text().begins_with("tables_dock_drops.parquet was not saved: "));
	CHECK(dock->get_alert_text().ends_with("The old file is still there, and so are your changes."));
	CHECK(dock->get_unsaved_binary_paths().has(parquet.path));

	// Another program wrote the file: Save does not touch it, undoing the edits reads it.
	Array records;
	records.push_back(Dictionary({ { "item_name", "Sword" } }));
	const PackedByteArray other = ParquetSerializer::serialize(records);
	parquet.write(other);
	dock->save_binary_files();
	DockScope::flush();
	CHECK(dock->get_alert_text().begins_with("tables_dock_drops.parquet changed on disk since it was read."));
	CHECK(FileAccess::get_file_as_bytes(parquet.path) == other);
	ERR_PRINT_OFF; // The view still reads the old file until the edit is undone.
	parquet.step(false);
	ERR_PRINT_ON;
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_page_text() == "Page 1 of 1 | 1 row");
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A file or folder deleted in the FileSystem dock leaves the list (#3091)") {
	const ParquetDock parquet(3);
	FileDataTablesDock *dock = parquet.dock;
	const int listed = dock->get_open_file_count();
	const String folder = TestUtils::get_temp_path("tables_dock_deleted");
	REQUIRE(DirAccess::make_dir_recursive_absolute(folder) == OK);
	const String path = folder.path_join("drops.parquet");
	const String binary_path = folder.path_join("items.bin");
	const Ref<BinaryLayout> layout = make_binary_layout();
	REQUIRE(ResourceSaver::save(layout, BinaryRecordFile::get_default_layout_path(binary_path)) == OK);
	for (const bool whole_folder : { false, true }) {
		CAPTURE(whole_folder);
		REQUIRE(DirAccess::copy_absolute(parquet.path, path) == OK);
		const Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(binary_path, layout);
		REQUIRE(writer->write_records(Array{ Dictionary{ { "name", "sword" }, { "hp", 5 } } }) == OK);
		REQUIRE(writer->close() == OK);
		const Ref<Resource> file = ResourceLoader::load(path);
		const Ref<Resource> binary = ResourceLoader::load(binary_path);
		dock->edit_paged(file);
		dock->edit_binary(binary);
		DockScope::flush();
		REQUIRE(dock->get_open_file_count() == listed + 2);

		// The order of the FileSystem dock: the path of the resource goes first.
		file->set_path("");
		binary->set_path("");
		CHECK(DirAccess::remove_absolute(path) == OK);
		CHECK(DirAccess::remove_absolute(binary_path) == OK);
		if (whole_folder) {
			dock->folder_removed(folder + "/");
		} else {
			dock->file_removed(path);
			CHECK(dock->get_open_file_count() == listed + 1);
			dock->file_removed(binary_path);
		}
		DockScope::flush();
		CHECK(dock->get_open_file_count() == listed);
	}
	DirAccess::remove_absolute(BinaryRecordFile::get_default_layout_path(binary_path));
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A renamed file keeps its edits and Save writes it (#3091)") {
	bool inspected = false;
	SUBCASE("The resource gets its path after the signal") {}
	SUBCASE("The resource is in the inspector, which sets its path before the dock hears the signal") {
		inspected = true;
	}
	const ParquetDock parquet(2500);
	FileDataTablesDock *dock = parquet.dock;
	const String old_path = TestUtils::get_temp_path("tables_dock_old_name.parquet");
	const String new_path = TestUtils::get_temp_path("tables_dock_new_name.parquet");
	REQUIRE(DirAccess::copy_absolute(parquet.path, old_path) == OK);
	const Ref<Resource> file = ResourceLoader::load(old_path);
	dock->edit_paged(file);
	DockScope::flush();
	parquet.press("Edit Mode");
	dock->get_grid()->emit_signal(SNAME("cell_edited"), 1, 2, 20);
	DockScope::flush();

	REQUIRE(DirAccess::rename_absolute(old_path, new_path) == OK);
	if (inspected) {
		file->set_path(new_path);
	}
	dock->file_moved(old_path, new_path);
	file->set_path(new_path);
	DockScope::flush();
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_unsaved_binary_paths().has(new_path));
	parquet.press("Next page");
	CHECK(dock->get_shown_table()->get_cell(0, 0) == Variant("Item 1000"));
	parquet.step(false);
	CHECK(dock->get_unsaved_binary_paths().is_empty());
	parquet.step(true);
	parquet.filter_rows("Item 2499");
	CHECK(parquet.view()->get_row_count() == 1);

	dock->save_binary_files();
	dock->finish_saves();
	parquet.finish();
	CHECK(dock->get_alert_text() == "");
	CHECK(dock->get_unsaved_binary_paths().is_empty());
	CHECK_FALSE(FileAccess::exists(old_path));
	const Array saved = ParquetDeserializer::deserialize_from_file(new_path);
	REQUIRE(saved.size() == 2500);
	CHECK(Dictionary(saved[1])["price"] == Variant(20));
	DirAccess::remove_absolute(new_path);
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] A file moved over a listed one takes its place (#3091)") {
	const ParquetDock parquet(3);
	FileDataTablesDock *dock = parquet.dock;
	const int listed = dock->get_open_file_count();
	const String moved_path = TestUtils::get_temp_path("tables_dock_moved.parquet");
	const String target_path = TestUtils::get_temp_path("tables_dock_target.parquet");
	REQUIRE(DirAccess::copy_absolute(parquet.path, moved_path) == OK);
	REQUIRE(ParquetSerializer::serialize_to_file(target_path, Array{ Dictionary{ { "item_name", "Old" } } }) == OK);
	const Ref<Resource> target = ResourceLoader::load(target_path); // Held elsewhere too, as by the inspector.
	const Ref<Resource> moved = ResourceLoader::load(moved_path);
	dock->edit_paged(target);
	dock->edit_paged(moved);
	DockScope::flush();
	REQUIRE(dock->get_open_file_count() == listed + 2);

	REQUIRE(DirAccess::remove_absolute(target_path) == OK);
	REQUIRE(DirAccess::rename_absolute(moved_path, target_path) == OK);
	dock->file_moved(moved_path, target_path);
	moved->set_path(target_path);
	DockScope::flush();
	CHECK(dock->get_open_file_count() == listed + 1);
	CHECK(moved->get_path() == target_path);
	REQUIRE(dock->get_shown_table().is_valid());
	CHECK(parquet.view()->get_path() == target_path);
	CHECK(dock->get_page_text() == "Page 1 of 1 | 3 rows");
	CHECK(dock->get_alert_text() == "");
	DirAccess::remove_absolute(target_path);
}

TEST_CASE("[FileDataTablesDock][Parquet][SceneTree][Editor] Duplicate Rows adds nothing when the file cannot be read (#3091)") {
	const ParquetDock parquet(3);
	FileDataTablesDock *dock = parquet.dock;
	const String path = TestUtils::get_temp_path("tables_dock_unread.parquet");
	Array records;
	for (int i = 0; i < 700; i++) {
		records.push_back(Dictionary({ { "item_name", vformat("Item %d", i) } }));
	}
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(100); // The first row is read from the file again.
	REQUIRE(ParquetSerializer::serialize_to_file(path, records, options) == OK);
	dock->edit_paged(ResourceLoader::load(path));
	DockScope::flush();
	parquet.press("Edit Mode");

	records.resize(650);
	REQUIRE(ParquetSerializer::serialize_to_file(path, records, options) == OK); // Another program.
	dock->get_grid()->select_row(0);
	ERR_PRINT_OFF;
	dock->get_tool_button(FileDataTablesDock::TOOL_DUPLICATE_ROWS)->emit_signal(SceneStringName(pressed));
	DockScope::flush();
	ERR_PRINT_ON;
	CHECK(dock->get_alert_text() == "The selected rows cannot be read from the file. No row was added.");
	CHECK(dock->get_page_text() == "Page 1 of 1 | 650 rows");
	CHECK(dock->get_unsaved_binary_paths().is_empty());
	CHECK_FALSE(EditorDataDocument::test_undo_redo->has_undo());
	DirAccess::remove_absolute(path);
}

#endif // MODULE_PARQUET_ENABLED

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A binary layout file opens as a table, edits through its layout and saves its records (#810 T7)") {
	const String path = TestUtils::get_temp_path("tables_dock_items.bin");
	const String layout_path = BinaryRecordFile::get_default_layout_path(path);
	const Ref<BinaryLayout> layout = make_binary_layout();
	REQUIRE(ResourceSaver::save(layout, layout_path) == OK);
	{
		const Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		REQUIRE(writer.is_valid());
		REQUIRE(writer->write_records(Array{ Dictionary{ { "name", "sword" }, { "hp", 5 } }, Dictionary{ { "name", "shield" }, { "hp", 3 } } }) == OK);
		REQUIRE(writer->close() == OK);
	}
	const PackedByteArray before = FileAccess::get_file_as_bytes(path);
	{
		const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(FileDataTablesDock::is_binary_file(file.ptr()));
		CHECK(FileDataTablesDock::can_open_automatically(file.ptr()));
		CHECK_FALSE(FileDataTreeDock::can_open_automatically(file.ptr()));

		DockScope scope("JSON", ITEMS);
		FileDataTablesDock *dock = scope.dock;
		dock->edit_binary(file);
		DockScope::flush();

		// Open, show the rows: one column per field, typed by its kind; no mode switch, the dock is the editor.
		const Ref<FileDataTable> table = dock->get_shown_table();
		REQUIRE(table.is_valid());
		CHECK(table->get_row_count() == 2);
		REQUIRE(table->get_column_count() == 2);
		const int name = table->find_column("name");
		const int hp = table->find_column("hp");
		CHECK(table->get_column_type(hp) == Variant::INT);
		CHECK(table->get_cell(1, name) == Variant("shield"));
		CHECK(dock->get_grid()->is_editable());
		CHECK(scope.enabled(FileDataTablesDock::TOOL_ADD_ROW));
		CHECK_FALSE(scope.enabled(FileDataTablesDock::TOOL_ADD_COLUMN)); // The layout gives the columns.
		CHECK(dock->get_status_text().contains("tables_dock_items.bin"));

		// Edit one cell: in memory until Save, one undo step.
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 0, hp, 9);
		DockScope::flush();
		CHECK(table->get_cell(0, hp) == Variant(9));
		CHECK(!dock->get_unsaved_binary_paths().is_empty());
		CHECK(dock->get_unsaved_binary_paths() == PackedStringArray{ path });
		CHECK(FileAccess::get_file_as_bytes(path) == before);

		// A value that does not fit its field is refused with the reason; the cell keeps its value.
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 1, hp, int64_t(10000000000));
		DockScope::flush();
		CHECK(dock->get_shown_table()->get_cell(1, hp) == Variant(3));
		CHECK(dock->get_status_text().contains("hp"));
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 1, name, "much too long");
		DockScope::flush();
		CHECK(dock->get_shown_table()->get_cell(1, name) == Variant("shield"));

		// Undo and redo the edit; undo back to the file is no unsaved change.
		REQUIRE(scope.enabled(FileDataTablesDock::TOOL_UNDO));
		scope.press(FileDataTablesDock::TOOL_UNDO);
		CHECK(dock->get_shown_table()->get_cell(0, hp) == Variant(5));
		CHECK_FALSE(!dock->get_unsaved_binary_paths().is_empty());
		scope.press(FileDataTablesDock::TOOL_REDO);
		CHECK(dock->get_shown_table()->get_cell(0, hp) == Variant(9));

		// Another layout is refused while the edits are unsaved.
		dock->load_layout(layout_path);
		CHECK(dock->get_status_text().contains("Save or undo"));

		// Save, read back with a new reader: equal.
		dock->save_binary_files();
		DockScope::flush();
		CHECK_FALSE(!dock->get_unsaved_binary_paths().is_empty());
		const Array expected = Array{ Dictionary{ { "name", "sword" }, { "hp", 9 } }, Dictionary{ { "name", "shield" }, { "hp", 3 } } };
		CHECK(read_binary(path, layout) == expected);
	}
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A binary file without its layout shows its size; a wrong layout says why and writes nothing (#810 T7)") {
	const String path = TestUtils::get_temp_path("tables_dock_loose.bin");
	const String wrong_path = TestUtils::get_temp_path("tables_dock_wrong_binary_layout.tres");
	Ref<BinaryLayout> wrong;
	wrong.instantiate();
	wrong->add_field("id", BinaryLayout::FIELD_INT64);
	REQUIRE(ResourceSaver::save(wrong, wrong_path) == OK);
	{
		const Ref<FileAccess> out = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_buffer(PackedByteArray{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }); // 12 bytes: no multiple of 8.
	}
	const PackedByteArray before = FileAccess::get_file_as_bytes(path);
	{
		// The loader takes a `.bin` file only with its layout file next to it (#873), so the file without a layout is made here.
		Ref<BinaryRecordFile> file;
		file.instantiate();
		file->set_path_cache(path);
		REQUIRE(FileDataTablesDock::is_binary_file(file.ptr()));
		DockScope scope("JSON", ITEMS);
		FileDataTablesDock *dock = scope.dock;
		dock->edit_binary(file);
		DockScope::flush();
		CHECK(dock->get_shown_table().is_null());
		CHECK(dock->get_empty_text().contains("binary file of"));

		dock->load_layout(wrong_path);
		DockScope::flush();
		CHECK(dock->get_shown_table().is_null());
		CHECK(dock->get_empty_text().contains("does not read"));
		dock->save_binary_files();
		CHECK(FileAccess::get_file_as_bytes(path) == before);

		// A DataLayout is no BinaryLayout.
		const String data_layout_path = TestUtils::get_temp_path("tables_dock_loose_data_layout.tres");
		REQUIRE(ResourceSaver::save(make_layout("id", Variant::INT), data_layout_path) == OK);
		dock->load_layout(data_layout_path);
		CHECK(dock->get_status_text().contains("is no BinaryLayout"));
		DirAccess::remove_absolute(data_layout_path);
	}
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(wrong_path);
}
TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A .bin file is a binary table only when its layout file lies next to it, else an ordinary file (#873)") {
	const String path = TestUtils::get_temp_path("tables_dock_rule.bin");
	const String layout_path = BinaryRecordFile::get_default_layout_path(path);
	{
		const Ref<FileAccess> out = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_buffer(PackedByteArray{ 1, 2, 3, 4, 5, 6, 7, 8 }); // A buffer of another kind, as a glTF file has.
	}
	// Without the layout file: no table type, no resource.
	CHECK(ResourceLoader::get_resource_type(path).is_empty());
	CHECK_FALSE(ResourceLoader::exists(path, "BinaryRecordFile"));
	ERR_PRINT_OFF;
	CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE).is_null());
	ERR_PRINT_ON;
	// With it: a binary record file that carries the layout.
	REQUIRE(ResourceSaver::save(make_binary_layout(), layout_path) == OK);
	CHECK(ResourceLoader::get_resource_type(path) == "BinaryRecordFile");
	CHECK(ResourceLoader::exists(path, "BinaryRecordFile"));
	const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	CHECK(FileDataTablesDock::is_binary_file(file.ptr()));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] A binary file: + Row is saved, a file changed on disk is never overwritten, an empty file is a table of 0 rows (#810 T7)") {
	const String path = TestUtils::get_temp_path("tables_dock_rows.bin");
	const String layout_path = BinaryRecordFile::get_default_layout_path(path);
	const Ref<BinaryLayout> layout = make_binary_layout();
	REQUIRE(ResourceSaver::save(layout, layout_path) == OK);
	const auto write = [&](const Array &p_records) {
		const Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		REQUIRE(writer.is_valid());
		REQUIRE(writer->write_records(p_records) == OK);
		REQUIRE(writer->close() == OK);
	};
	write(Array{ Dictionary{ { "name", "sword" }, { "hp", 5 } }, Dictionary{ { "name", "shield" }, { "hp", 3 } } });
	{
		const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DockScope scope("JSON", ITEMS);
		FileDataTablesDock *dock = scope.dock;
		dock->edit_binary(file);
		DockScope::flush();
		REQUIRE(dock->get_shown_table().is_valid());
		const int name = dock->get_shown_table()->find_column("name");
		const int hp = dock->get_shown_table()->find_column("hp");

		// + Row, fill it, save: three records on disk.
		scope.press(FileDataTablesDock::TOOL_ADD_ROW);
		REQUIRE(dock->get_shown_table()->get_row_count() == 3);
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 2, name, "bow");
		DockScope::flush();
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 2, hp, 7);
		DockScope::flush();
		dock->save_binary_files();
		DockScope::flush();
		const Array saved = read_binary(path, layout);
		CHECK(saved.size() == 3);
		CHECK(saved.has(Dictionary{ { "name", "bow" }, { "hp", 7 } }));

		// Serialize As writes the file again while an edit waits: Save is refused and the new file stays.
		dock->get_grid()->emit_signal(SNAME("cell_edited"), 0, hp, 1);
		DockScope::flush();
		REQUIRE(!dock->get_unsaved_binary_paths().is_empty());
		write(Array{ Dictionary{ { "name", "axe" }, { "hp", 2 } } });
		const PackedByteArray rewritten = FileAccess::get_file_as_bytes(path);
		dock->save_binary_files();
		DockScope::flush();
		CHECK(dock->get_status_text().contains("changed on disk"));
		CHECK(FileAccess::get_file_as_bytes(path) == rewritten);
		CHECK(dock->get_unsaved_binary_paths().size() == 1);

		// Undo the edit: nothing of mine is left, the dock reads the new file.
		scope.press(FileDataTablesDock::TOOL_UNDO);
		DockScope::flush();
		REQUIRE(dock->get_shown_table().is_valid());
		CHECK(dock->get_shown_table()->get_row_count() == 1);
		CHECK(dock->get_shown_table()->get_cell(0, name) == Variant("axe"));
	}
	{
		// A 0-byte file with its layout: a table without rows.
		REQUIRE(FileAccess::open(path, FileAccess::WRITE).is_valid());
		const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DockScope scope("JSON", ITEMS);
		scope.dock->edit_binary(file);
		DockScope::flush();
		REQUIRE(scope.dock->get_shown_table().is_valid());
		CHECK(scope.dock->get_shown_table()->get_row_count() == 0);
		CHECK(scope.dock->get_shown_table()->get_column_count() == 2);
	}
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

#endif // MODULE_BINARY_LAYOUT_ENABLED

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-1: A large CSV opens in pages while its rows are counted") {
	const LargeTextDock large("tables_dock_large.csv", String("\n").join(LargeTextDock::make_lines(false)) + "\n");
	FileDataTablesDock *dock = large.dock;
	REQUIRE(large.view().is_valid());
	CHECK(dock->get_page_text().begins_with("Page 1 of ? | "));
	CHECK(dock->get_page_text().ends_with(" so far"));
	CHECK(dock->get_progress_text() == "Counting rows");
	CHECK(large.button("Last page")->is_disabled());

	large.press("Stop.");
	CHECK(large.view().is_null()); // Cancel closes the file in the dock.
	CHECK(dock->get_progress_text() == "");

	large.open();
	large.finish();
	CHECK(dock->get_progress_text() == "");
	CHECK(dock->get_page_text() == "Page 1 of 25 | 25,000 rows");
	large.press("Last page");
	CHECK(large.table()->get_cell(999, 1) == Variant("Item 24999 of the large table in the shop"));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-2, REQ-3, REQ-4: The pages, the sort and the filter of a large JSON list cover the whole file") {
	const LargeTextDock large("tables_dock_large.json", String("\n").join(LargeTextDock::make_lines(true)) + "\n");
	FileDataTablesDock *dock = large.dock;
	dock->get_grid()->set_sort_column(2); // Asked for while the rows are counted: it waits.
	LargeTextDock::flush();
	large.finish();
	large.finish();
	CHECK(large.table()->get_cell(0, 2) == Variant(1)); // The last row of the file.

	dock->get_grid()->set_sort_column(-1);
	LargeTextDock::flush();
	large.finish();
	bool same = true;
	for (int page = 0; page < 25; page++) {
		for (int row = 0; row < 1000; row++) {
			const int i = page * 1000 + row;
			const int price = LargeTextDock::ROWS - i;
			same = same && large.table()->get_cell(row, 0) == Variant(i) && large.table()->get_cell(row, 2) == Variant(price);
		}
		if (page < 24) {
			large.press("Next page");
		}
	}
	CHECK(same);

	large.filter_rows("Item 2499");
	CHECK(dock->get_progress_text() == "Filtering 25,000 rows");
	large.finish();
	CHECK(dock->get_page_text() == "Page 1 of 1 | 11 of 25,000 rows"); // 2499 and 24990 to 24999.
	dock->get_grid()->set_sort_column(2);
	LargeTextDock::flush();
	CHECK(dock->get_progress_text() == "Sorting 25,000 rows");
	CHECK(large.table()->get_cell(0, 0) == Variant(2499)); // The old order until it is done.
	large.press("Stop.");
	CHECK(dock->get_progress_text() == "");
	CHECK(dock->get_page_text() == "Page 1 of 1 | 11 of 25,000 rows");
	CHECK(large.table()->get_cell(0, 0) == Variant(2499));
}

TEST_CASE("[FileDataTablesDock][SceneTree][Editor] REQ-28: A broken line of a large CSV is named, the rows before it are shown") {
	const LargeTextDock large("tables_dock_broken.csv", String("\n").join(LargeTextDock::make_lines(false)) + "\n1,2,3,4,5\n");
	large.finish();
	const String alert = large.dock->get_alert_text();
	CHECK(alert.begins_with("Line 25,002: the row has 5 cells, the header has 3."));
	CHECK(alert.ends_with("The 25,000 rows before it are shown, read-only."));
	CHECK(large.button("Edit Mode") == nullptr); // Its tooltip says why it is off.
	large.press("Last page");
	CHECK(large.table()->get_cell(999, 0) == Variant(24999));
	CHECK(large.dock->get_alert_text() == alert);
}

} // namespace TestFileDataTablesDock

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED && MODULE_INI_ENABLED && MODULE_XML_ENABLED

#endif // TOOLS_ENABLED
