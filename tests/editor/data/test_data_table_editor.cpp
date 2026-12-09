/**************************************************************************/
/*  test_data_table_editor.cpp                                            */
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

TEST_FORCE_LINK(test_data_table_editor)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/csv_format.h"
#include "core/io/data_operation.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/serializer_options.h"
#include "core/io/text_data_file.h"
#include "core/io/text_file.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_file_table.h"
#include "editor/data/data_table_editor.h"
#include "editor/data/editor_data_file.h"
#include "editor/import/resource_importer_csv_dataset.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

namespace TestDataTableEditor {

static Ref<JSON> make_json(const String &p_text) {
	Ref<JSON> json;
	json.instantiate();
	CHECK(json->parse(p_text) == OK);
	return json;
}

TEST_CASE("[DataTableEditor] Tables of JSON data") {
	Ref<JSON> json = make_json(R"([{"name": "knight", "hp": 100}, {"name": "archer"}])");
	Vector<DataFileTable::Location> tables = DataFileTable::find_tables(json);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].kind == StringName("document"));
	CHECK(String(tables[0].key).is_empty());
	CHECK(tables[0].row_count == 2);
	CHECK(DataTableEditor::can_edit(json.ptr()));
	CHECK(DataTableEditor::can_open_automatically(json.ptr()));

	// Opened on double-click only when at least two records share a key; "Open in Data Table Dock" opens any table.
	json = make_json(R"([{"event": "start"}, {"action": "jump"}])");
	CHECK(DataTableEditor::can_edit(json.ptr()));
	CHECK_FALSE(DataTableEditor::can_open_automatically(json.ptr()));
	json = make_json(R"([{"id": 1}])");
	CHECK_FALSE(DataTableEditor::can_open_automatically(json.ptr()));

	json = make_json(R"({"version": 2, "units": [{"id": 1}], "items": [{"id": 1}, {"id": 2}], "tags": ["a"]})");
	tables = DataFileTable::find_tables(json);
	REQUIRE(tables.size() == 2);
	CHECK(tables[0].key == Variant("units"));
	CHECK(tables[1].key == Variant("items"));
	CHECK(tables[1].row_count == 2);

	// Not table-shaped: values that are not all dictionaries, or dictionaries without fields.
	json = make_json(R"([{"id": 1}, 2])");
	CHECK(DataFileTable::find_tables(json).is_empty());
	json = make_json(R"([{}, {}])");
	CHECK_FALSE(DataTableEditor::can_edit(json.ptr()));
	json = make_json(R"({"name": "knight"})");
	CHECK_FALSE(DataTableEditor::can_edit(json.ptr()));
}

TEST_CASE("[DataTableEditor] A saved DataTable file opens with the file") {
	Ref<DataTable> table;
	table.instantiate();
	CHECK_FALSE(DataTableEditor::can_open_automatically(table.ptr())); // Made in the inspector or a script.
	table->set_path_cache("res://items.tres");
	CHECK(DataTableEditor::can_open_automatically(table.ptr()));
	table->set_path_cache("res://items.gdtable");
	CHECK(DataTableEditor::can_open_automatically(table.ptr()));
	table->set_path_cache("res://scene.tscn::DataTable_1");
	CHECK_FALSE(DataTableEditor::can_open_automatically(table.ptr()));
}

TEST_CASE("[DataTableEditor] A dictionary of records has the column Key") {
	const Ref<JSON> json = make_json(R"({"sword": {"dmg": 5}, "axe": {"dmg": 7}})");
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(json);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].kind == StringName("document"));
	CHECK(tables[0].row_count == 2);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, tables[0]);
	REQUIRE(file.is_valid());
	CHECK(file->get_column_name(0) == StringName("Key"));
	CHECK(file->get_cell(1, 0) == Variant("axe"));
	file->get_table()->set_cell(1, 1, 9);
	file->flush();
	CHECK(Dictionary(Dictionary(json->get_data())["axe"])["dmg"].get_type() == Variant::INT); // Whole numbers stay ints.
	CHECK(JSON::stringify(json->get_data()).contains("\"dmg\":9}"));
	CHECK(Dictionary(json->get_data()).size() == 2);
}

TEST_CASE("[DataTableEditor] Data CSVs and translation CSVs") {
	Ref<CSV> csv;
	csv.instantiate();
	csv->parse("name,hp\nknight,100\narcher,80\n");
	Vector<DataFileTable::Location> tables = DataFileTable::find_tables(csv);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].kind == StringName("csv"));
	CHECK(tables[0].row_count == 2);
	CHECK_FALSE(DataTableEditor::is_translation_csv(csv.ptr()));
	CHECK(DataTableEditor::can_edit(csv.ptr()));
	CHECK(DataTableEditor::can_open_automatically(csv.ptr()));

	// Locales only: a translation CSV, in the same dock (validated as translations).
	csv->parse("keys,en,de,_note\nHELLO,Hello,Hallo,greeting\n");
	CHECK(DataTableEditor::is_translation_csv(csv.ptr()));
	CHECK(DataTableEditor::can_edit(csv.ptr()));
	CHECK(DataTableEditor::can_open_automatically(csv.ptr()));

	// A column that looks like a locale ("id" is Indonesian) next to data columns: a data CSV.
	csv->parse("unit,id,hp\nknight,1,100\n");
	CHECK_FALSE(DataTableEditor::is_translation_csv(csv.ptr()));
	CHECK(DataTableEditor::can_open_automatically(csv.ptr()));
}

static bool is_translation_header(const Vector<String> &p_header) {
	CSV::TranslationHeader header;
	Ref<DataTableValidation> issues;
	issues.instantiate();
	CSV::check_translation_header(p_header, header, issues.ptr());
	return header.is_translation_table();
}

TEST_CASE("[CSV] Translation tables and data with locale-like columns") {
	CHECK(is_translation_header({ "keys", "en", "de" }));
	CHECK(is_translation_header({ "id", "en_US", "pt_BR", "_note", "?context" }));
	CHECK(is_translation_header({ "keys", "?plural", "en", "fr" }));
	// Data: a column that is no locale ("hp"), or one that only looks like one next to it ("id" is Indonesian).
	CHECK_FALSE(is_translation_header({ "unit", "id", "hp" }));
	CHECK_FALSE(is_translation_header({ "name", "it", "count" }));
	CHECK_FALSE(is_translation_header({ "keys", "en", "" }));
	CHECK_FALSE(is_translation_header({ "name", "hp" }));
	CHECK_FALSE(is_translation_header({ "keys" }));
}

TEST_CASE("[ResourceImporterCSVDataset] The importer of a new CSV") {
	const String folder = TestUtils::get_temp_path("csv_dataset_importer");
	DirAccess::make_dir_recursive_absolute(folder);
	const String data_path = folder.path_join("units.csv");
	const String translation_path = folder.path_join("texts.csv");
	{
		Ref<FileAccess> file = FileAccess::open(data_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("unit,id,hp\nknight,1,100\n");
	}
	{
		Ref<FileAccess> file = FileAccess::open(translation_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("keys,en,de\nHELLO,Hello,Hallo\n");
	}
	// A data CSV with an "id" column stays a dataset; the translation table goes to CSV Translation.
	CHECK_FALSE(ResourceImporterCSVDataset::is_translation_file(data_path));
	CHECK(ResourceImporterCSVDataset::is_translation_file(translation_path));
	Ref<ResourceImporterCSVDataset> importer;
	importer.instantiate();
	CHECK(importer->get_priority_for_file(data_path) > 1.0);
	CHECK(importer->get_priority_for_file(translation_path) < 1.0);
	DirAccess::remove_absolute(data_path);
	DirAccess::remove_absolute(translation_path);
}

TEST_CASE("[DataTableEditor] INI sections and XML elements") {
	Ref<INI> ini;
	ini.instantiate();
	ini->parse("[knight]\nhp=100\n[archer]\nhp=80\n");
	// A section without '.' or '/' is a table of its own with one row (#728).
	Vector<DataFileTable::Location> tables = DataFileTable::find_tables(ini);
	REQUIRE(tables.size() == 2);
	CHECK(tables[0].kind == StringName("ini"));
	CHECK(tables[0].key == Variant("knight"));
	CHECK(tables[1].row_count == 1);
	CHECK(DataTableEditor::can_edit(ini.ptr()));
	// The Data Tree opens INI files; the Data Table dock only with "Open in Data Table Dock".
	CHECK_FALSE(DataTableEditor::can_open_automatically(ini.ptr()));

	// The sections the codec writes for a list: [Items.0] .. [Items.n-1] are the rows of the table Items.
	ini->parse("[Items.0]\nId=1\n[Items.1]\nId=2\n");
	tables = DataFileTable::find_tables(ini);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].key == Variant("Items"));
	CHECK(tables[0].row_count == 2);
	const Ref<DataFileTable> list = DataFileTable::create_for(ini, tables[0]);
	REQUIRE(list.is_valid());
	list->get_table()->add_row(Dictionary{ { "Id", 3 } });
	list->flush();
	CHECK(Dictionary(ini->get_data()).has("Items.2"));

	Ref<XML> xml;
	xml.instantiate();
	xml->parse(R"(<units><unit id="knight" hp="100"/><unit id="archer"/></units>)");
	tables = DataFileTable::find_tables(xml);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].kind == StringName("document"));
	CHECK(tables[0].key == Variant("units"));
	CHECK(tables[0].row_count == 2);
	// Escaped names (the codec's `_xHHHH_`) are shown and written unescaped.
	xml->parse(R"(<units><unit Max_x0020_HP="5"/><unit Max_x0020_HP="6"/></units>)");
	tables = DataFileTable::find_tables(xml);
	REQUIRE(tables.size() == 1);
	const Ref<DataFileTable> escaped = DataFileTable::create_for(xml, tables[0]);
	REQUIRE(escaped.is_valid());
	CHECK(escaped->get_column_name(0) == StringName("Max HP"));
	escaped->get_table()->set_cell(1, 0, "7");
	escaped->flush();
	CHECK(Dictionary(Array(Dictionary(xml->get_data())[XML::KEY_CHILDREN])[1]).get(XML::KEY_ATTRIBUTES, Dictionary()) == Variant(Dictionary{ { "Max_x0020_HP", "7" } }));
	// Rows with text-only child elements only: their children are the columns (#481).
	xml->parse(R"(<units><unit><hp>1</hp></unit><unit><hp>2</hp></unit></units>)");
	CHECK(DataFileTable::find_tables(xml).size() == 1);
	// A table with two rows opens the Data Table dock on selection, like elements with attributes.
	CHECK(DataTableEditor::can_open_automatically(xml.ptr()));
}

[[maybe_unused]] static Ref<TextDataFile> make_format(const StringName &p_class, const String &p_text) {
	Ref<TextDataFile> format = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate(p_class)));
	CHECK(format.is_valid());
	if (format.is_valid()) {
		CHECK(format->parse(p_text) == OK);
	}
	return format;
}

#ifdef MODULE_YAML_ENABLED
TEST_CASE("[DataTableEditor] YAML tables") {
	Ref<TextDataFile> yaml = make_format("YAML", "- name: knight\n  hp: 100\n  speed: 0.1\n- name: archer\n  hp: 80\n");
	REQUIRE(yaml.is_valid());
	CHECK(DataFileTable::find_tables(yaml).size() == 1);
	// Several documents: not a table (the encoder writes the first document only).
	yaml = make_format("YAML", "- name: knight\n---\n- name: archer\n");
	REQUIRE(yaml.is_valid());
	CHECK(DataFileTable::find_tables(yaml).is_empty());

	// An edit writes the table under its key and keeps the other keys.
	yaml = make_format("YAML", "title: units\nunits:\n  - name: knight\n  - name: archer\n");
	REQUIRE(yaml.is_valid());
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(yaml);
	REQUIRE(tables.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(yaml, tables[0]);
	file->get_table()->set_cell(1, 0, "mage");
	file->flush();
	CHECK(Dictionary(yaml->get_data())["title"] == Variant("units"));
	CHECK(Dictionary(Array(Dictionary(yaml->get_data())["units"])[1])["name"] == Variant("mage"));
}

TEST_CASE("[DataTableEditor] A YAML edit keeps the comments outside the edited table") {
	Ref<TextDataFile> yaml = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("YAML")));
	REQUIRE(yaml.is_valid());
	const String text = "# The units of the game.\ntitle: units # shown in the menu\n\n# The roster.\nunits:\n  - name: knight\n  - name: archer\n\n# Settings below.\nsettings:\n  volume: 3 # loud\n";
	REQUIRE(yaml->parse(text, true) == OK);
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(yaml);
	REQUIRE(tables.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(yaml, tables[0]);
	file->get_table()->set_cell(1, 0, "mage");
	file->flush();
	CHECK(Dictionary(Array(Dictionary(yaml->get_data())["units"])[1])["name"] == Variant("mage"));
	const String saved = yaml->get_parsed_text();
	CHECK(saved.contains("# The units of the game."));
	CHECK(saved.contains("title: units # shown in the menu"));
	CHECK(saved.contains("# The roster."));
	CHECK(saved.contains("# Settings below."));
	CHECK(saved.contains("volume: 3 # loud"));
	CHECK(saved.contains("mage"));
	CHECK_FALSE(saved.contains("archer"));
	// The same text, read again, has the edit.
	Ref<TextDataFile> again = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("YAML")));
	REQUIRE(again->parse(saved) == OK);
	CHECK(Variant(again->get_data()) == Variant(yaml->get_data()));
}

TEST_CASE("[DataTableEditor] A YAML cell edit at depth 2 patches only its line") {
	Ref<TextDataFile> yaml = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("YAML")));
	REQUIRE(yaml.is_valid());
	const String text = "# The game.\ntitle: units # shown in the menu\n\nconfig:\n  # Inside the edited key.\n  units:\n    - name: knight\n    - name: archer\n\n# Settings below.\nsettings:\n  volume: 3 # loud\n";
	REQUIRE(yaml->parse(text, true) == OK);
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(yaml);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].key == Variant("config/units"));
	const Ref<DataFileTable> file = DataFileTable::create_for(yaml, tables[0]);
	file->get_table()->set_cell(1, 0, "mage");
	file->flush();
	CHECK(file->take_last_error() == OK);
	const String saved = yaml->get_parsed_text();
	// A cell edit is a value edit like in the tree: only its line changes, comments inside the key included (#581).
	CHECK(saved == text.replace("archer", "mage"));
	CHECK(file->get_text_notice().is_empty());
	Ref<TextDataFile> again = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("YAML")));
	REQUIRE(again->parse(saved) == OK);
	CHECK(Variant(again->get_data()) == Variant(yaml->get_data()));
}
#endif // MODULE_YAML_ENABLED

#ifdef MODULE_TOML_ENABLED
TEST_CASE("[DataTableEditor] TOML arrays of tables") {
	Ref<TextDataFile> toml = make_format("TOML", "title = \"units\"\n\n[[unit]]\nname = \"knight\"\nhp = 100\nspeed = 0.1\n\n[[unit]]\nname = \"archer\"\nhp = 80\n");
	REQUIRE(toml.is_valid());
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(toml);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].key == Variant("unit"));
	CHECK(tables[0].row_count == 2);
	// An edit keeps the other keys.
	const Ref<DataFileTable> file = DataFileTable::create_for(toml, tables[0]);
	file->get_table()->set_cell(1, 1, 90);
	file->flush();
	CHECK(Dictionary(toml->get_data())["title"] == Variant("units"));
	CHECK(int(Dictionary(Array(Dictionary(toml->get_data())["unit"])[1])["hp"]) == 90);
}

TEST_CASE("[DataTableEditor] A TOML edit keeps the comments outside the edited table") {
	Ref<TextDataFile> toml = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("TOML")));
	REQUIRE(toml.is_valid());
	const String text = "# Header comment.\ntitle = \"units\" # the title\n\n# Knight.\n[[unit]]\nname = \"knight\"\nhp = 100\n\n[[unit]]\nname = \"archer\"\nhp = 80\n\n# Audio settings.\n[audio]\nvolume = 3 # loud\n";
	REQUIRE(toml->parse(text, true) == OK);
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(toml);
	REQUIRE(tables.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(toml, tables[0]);
	file->get_table()->set_cell(1, 1, 90);
	file->flush();
	CHECK(int(Dictionary(Array(Dictionary(toml->get_data())["unit"])[1])["hp"]) == 90);
	const String saved = toml->get_parsed_text();
	CHECK(saved.contains("# Header comment."));
	CHECK(saved.contains("title = \"units\" # the title"));
	CHECK(saved.contains("# Knight."));
	CHECK(saved.contains("# Audio settings."));
	CHECK(saved.contains("volume = 3 # loud"));
	CHECK(saved.contains("hp = 90"));
	Ref<TextDataFile> again = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("TOML")));
	REQUIRE(again->parse(saved) == OK);
	CHECK(Variant(again->get_data()) == Variant(toml->get_data()));
}

TEST_CASE("[DataTableEditor] A TOML edit at depth 2 writes only its top-level key again") {
	Ref<TextDataFile> toml = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("TOML")));
	REQUIRE(toml.is_valid());
	const String text = "# Header comment.\ntitle = \"game\" # the title\n\n[game]\n# Inside the edited key.\nname = \"g\"\n\n[[game.unit]]\nname = \"knight\"\nhp = 100\n\n[[game.unit]]\nname = \"archer\"\nhp = 80\n\n# Audio settings.\n[audio]\nvolume = 3 # loud\n";
	REQUIRE(toml->parse(text, true) == OK);
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(toml);
	REQUIRE(tables.size() == 1);
	CHECK(tables[0].key == Variant("game/unit"));
	const Ref<DataFileTable> file = DataFileTable::create_for(toml, tables[0]);
	file->get_table()->set_cell(1, 1, 90);
	file->flush();
	CHECK(file->take_last_error() == OK);
	const String saved = toml->get_parsed_text();
	CHECK(saved.begins_with("# Header comment.\ntitle = \"game\" # the title\n"));
	CHECK(saved.contains("# Audio settings.\n[audio]\nvolume = 3 # loud\n"));
	CHECK(saved.contains("hp = 90"));
	CHECK_FALSE(saved.contains("# Inside the edited key."));
	Ref<TextDataFile> again = Ref<TextDataFile>(Object::cast_to<TextDataFile>(ClassDB::instantiate("TOML")));
	REQUIRE(again->parse(saved) == OK);
	CHECK(Variant(again->get_data()) == Variant(toml->get_data()));
}
#endif // MODULE_TOML_ENABLED

TEST_CASE("[DataTableEditor] Catalogs and CSVs opened as TextFile open in the Data Table dock") {
	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	CHECK(DataTableEditor::can_edit(catalog.ptr()));
	CHECK(DataTableEditor::can_open_automatically(catalog.ptr()));
	Ref<TextFile> text_file;
	text_file.instantiate();
	text_file->set_path_cache("res://translations.csv");
	CHECK(DataTableEditor::can_edit(text_file.ptr()));
	CHECK(DataTableEditor::can_open_automatically(text_file.ptr()));
	text_file->set_path_cache("res://notes.txt");
	CHECK_FALSE(DataTableEditor::can_edit(text_file.ptr()));
}

static DataTableEditorExtension *create_test_extension(DataTableEditor *p_dock) {
	return nullptr;
}

TEST_CASE("[DataTableEditor] Modules register extensions before the dock exists") {
	const int before = DataTableEditor::get_extension_count();
	DataTableEditor::register_extension(&create_test_extension);
	CHECK(DataTableEditor::get_extension_count() == before + 1);
	DataTableEditor::unregister_extension(&create_test_extension);
	CHECK(DataTableEditor::get_extension_count() == before);
}

TEST_CASE("[DataTableEditor] Only a path CSV offers the Data Tree dock") {
	const String data = TestUtils::get_temp_path("data_tree_data.csv");
	const String path_form = TestUtils::get_temp_path("data_tree_path.csv");
	const String semicolon = TestUtils::get_temp_path("data_tree_semicolon.csv");
	FileAccess::open(data, FileAccess::WRITE)->store_string("name,hp\nknight,100\n");
	FileAccess::open(path_form, FileAccess::WRITE)->store_string("Path,Key,Value\nHero,hp,100\n");
	FileAccess::open(semicolon, FileAccess::WRITE)->store_string("path; key; value\n");
	CHECK_FALSE(EditorContextMenuPluginDataTable::has_path_header(data));
	CHECK(EditorContextMenuPluginDataTable::has_path_header(path_form));
	CHECK(EditorContextMenuPluginDataTable::has_path_header(semicolon));
	CHECK_FALSE(EditorContextMenuPluginDataTable::has_path_header(data + ".missing"));
	for (const String &file : { data, path_form, semicolon }) {
		DirAccess::remove_absolute(file);
	}
}

TEST_CASE("[DataTableEditor] A table file above the document limit loads as a read-only table") {
	const String path = TestUtils::get_temp_path("large.json");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[{\"n\":1},{\"n\":2}]");
	}
	const String text = TestUtils::get_temp_path("large.txt");
	{
		Ref<FileAccess> file = FileAccess::open(text, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[{\"n\":1}]");
	}
	const Variant limit = GLOBAL_GET("application/data_tables/document_limit_mb");
	CHECK_FALSE(EditorDataFile::is_large(path)); // 4 MiB: a small file opens as text.
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", 0);
	CHECK(EditorDataFile::is_large(path));
	CHECK_FALSE(EditorDataFile::is_large(path + ".missing"));
	CHECK_FALSE(EditorDataFile::is_large(text)); // No table format.
	CHECK_FALSE(EditorDataFile::is_large("res://scene.tscn::JSON_1"));
	// Without the dock (no editor), the caller opens the file as before.
	CHECK_FALSE(DataTableEditor::open_large(path));

	Ref<EditorDataFile> data_file = EditorDataFile::open(path);
	REQUIRE(data_file.is_valid());
	CHECK(data_file->get_table()->get_path() == path);
	CHECK(data_file->is_loading());
	for (int i = 0; i < 100000 && data_file->is_loading(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	CHECK(data_file->get_load_error() == OK);
	CHECK(data_file->get_table()->get_row_count() == 2);
	ERR_PRINT_OFF;
	CHECK(EditorDataFile::open(path + ".missing").is_null());
	ERR_PRINT_ON;
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", limit);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(text);
}

// The large file saves (#555): its edits are DataOperations, the save streams a snapshot in the background.
static Error large_save_error = OK;

static void record_large_save(int p_error) {
	large_save_error = Error(p_error);
}

static void wait_large_file(const Ref<EditorDataFile> &p_file) {
	for (int i = 0; i < 100000 && (p_file->is_loading() || p_file->is_saving()); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	MessageQueue::get_singleton()->flush();
}

static String large_file_text(const String &p_path) {
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path);
	return String::utf8(reinterpret_cast<const char *>(bytes.ptr()), int(bytes.size()));
}

// A file the writer produced itself: loading and saving it again gives the same bytes.
static String make_large_file(const String &p_name, const Ref<Resource> &p_format = Ref<Resource>()) {
	Array records;
	for (int i = 0; i < 3000; i++) {
		Dictionary record;
		record["id"] = i;
		record["name"] = vformat("item %d", i);
		records.push_back(record);
	}
	const String path = TestUtils::get_temp_path(p_name);
	const Ref<DataTable> table = DataTable::create_from_records(records);
	REQUIRE(table->save(path, Ref<SerializerOptions>(), p_format) == OK);
	return path;
}

// A file as Python's json.dumps() writes it: a space after the colon and after the comma, one line or indented.
static String make_python_style_file(const String &p_name, bool p_indented) {
	String text = "[";
	for (int i = 0; i < 3000; i++) {
		if (p_indented) {
			text += String(i > 0 ? "," : "") + "\n  {\n    " + vformat("\"id\": %d,\n    \"name\": \"item %d\"", i, i) + "\n  }";
		} else {
			text += String(i > 0 ? ", " : "") + vformat("{\"id\": %d, \"name\": \"item %d\"}", i, i);
		}
	}
	text += p_indented ? "\n]" : "]";
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(text);
	return path;
}

static Ref<EditorDataFile> open_large_file(const String &p_path) {
	Ref<EditorDataFile> file = EditorDataFile::open(p_path);
	REQUIRE(file.is_valid());
	wait_large_file(file);
	REQUIRE(file->get_load_error() == OK);
	return file;
}

static Ref<DataOperation> make_large_edit(const Ref<EditorDataFile> &p_file, const String &p_value) {
	const int name_column = p_file->get_table()->find_column("name");
	REQUIRE(name_column >= 0);
	return DataOperation::set_cells(PackedInt32Array({ 0 }), PackedInt32Array({ name_column }), Array{ p_value });
}

TEST_CASE("[DataTableEditor] A large file keeps its layout after an edit, undo and save") {
	const Variant limit = GLOBAL_GET("application/data_tables/document_limit_mb");
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", 0);
	Ref<JSON> compact_json;
	compact_json.instantiate();
	compact_json->set_indent(String());
	Ref<JSON> tabs_json;
	tabs_json.instantiate();
	tabs_json->set_indent("\t");
	Ref<JSON> spaces_json;
	spaces_json.instantiate();
	spaces_json->set_indent("    ");
	struct Source {
		String name;
		Ref<Resource> format;
	};
	const Source sources[] = { { "layout_compact.json", compact_json }, { "layout_tabs.json", tabs_json }, { "layout_spaces.json", spaces_json }, { "layout_standard.json", Ref<Resource>() }, { "layout.csv", Ref<Resource>() }, { "python_compact.json", Ref<Resource>() }, { "python_indent.json", Ref<Resource>() } };
	for (const Source &source : sources) {
		const String path = source.name.begins_with("python_") ? make_python_style_file(source.name, source.name.contains("indent")) : make_large_file(source.name, source.format);
		const Vector<uint8_t> original = FileAccess::get_file_as_bytes(path);
		REQUIRE(original.size() > 0);
		Ref<EditorDataFile> file = open_large_file(path);
		const int name_column = file->get_table()->find_column("name");
		const Variant before = file->get_table()->get_cell(0, name_column);
		const Ref<DataOperation> edit = make_large_edit(file, "changed");
		REQUIRE(file->get_table()->apply_operation(edit) == OK);
		REQUIRE(file->get_table()->revert_operation(edit) == OK);
		CHECK(file->get_table()->get_cell(0, name_column) == before);
		REQUIRE(file->save() == OK);
		wait_large_file(file);
		CHECK_MESSAGE(FileAccess::get_file_as_bytes(path) == original, source.name);
		file.unref();
		DirAccess::remove_absolute(path);
	}
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", limit);
}

TEST_CASE("[DataTableEditor] A large file saves a snapshot: edits during the save wait for the next one") {
	const Variant limit = GLOBAL_GET("application/data_tables/document_limit_mb");
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", 0);
	const String path = make_large_file("snapshot_save.csv");
	const Vector<uint8_t> original = FileAccess::get_file_as_bytes(path);
	Ref<EditorDataFile> file = open_large_file(path);
	large_save_error = ERR_BUG;
	file->connect("save_finished", callable_mp_static(&record_large_save));
	REQUIRE(file->get_table()->apply_operation(make_large_edit(file, "first")) == OK);
	REQUIRE(file->save() == OK);
	CHECK(file->is_saving());
	ERR_PRINT_OFF;
	CHECK(file->save() == ERR_BUSY);
	ERR_PRINT_ON;
	REQUIRE(file->get_table()->apply_operation(make_large_edit(file, "second")) == OK); // After the snapshot: not in this file.
	wait_large_file(file);
	CHECK_FALSE(file->is_saving());
	CHECK(large_save_error == OK);
	String saved = large_file_text(path);
	CHECK(saved.contains("first"));
	CHECK_FALSE(saved.contains("second"));
	REQUIRE(file->save() == OK);
	wait_large_file(file);
	saved = large_file_text(path);
	CHECK(saved.contains("second"));
	CHECK_FALSE(saved.contains("first"));
	CHECK(FileAccess::get_file_as_bytes(path) != original);
	file.unref();
	DirAccess::remove_absolute(path);
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", limit);
}

TEST_CASE("[DataTableEditor] A large file reports a failed save and can save again") {
	const Variant limit = GLOBAL_GET("application/data_tables/document_limit_mb");
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", 0);
	const String path = make_large_file("failed_save.csv");
	Ref<EditorDataFile> file = open_large_file(path);
	large_save_error = OK;
	file->connect("save_finished", callable_mp_static(&record_large_save));
	// The file is gone and a folder of its name is in its place: nothing can be written there.
	DirAccess::remove_absolute(path);
	REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
	ERR_PRINT_OFF;
	REQUIRE(file->save() == OK);
	wait_large_file(file);
	ERR_PRINT_ON;
	CHECK_FALSE(file->is_saving());
	CHECK(large_save_error != OK);
	DirAccess::remove_absolute(path);
	large_save_error = ERR_BUG;
	REQUIRE(file->save() == OK);
	wait_large_file(file);
	CHECK(large_save_error == OK);
	CHECK(FileAccess::exists(path));
	file.unref();
	DirAccess::remove_absolute(path);
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", limit);
}

TEST_CASE("[DataTableEditor] Closing a large file during its save waits for the task and finishes the file") {
	const Variant limit = GLOBAL_GET("application/data_tables/document_limit_mb");
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", 0);
	const String path = make_large_file("close_save.csv");
	for (int round = 0; round < 5; round++) {
		Ref<EditorDataFile> file = open_large_file(path);
		REQUIRE(file->get_table()->apply_operation(make_large_edit(file, vformat("round %d", round))) == OK);
		REQUIRE(file->save() == OK);
		file->close();
		file.unref(); // The destructor waits for the worker; the deferred end finds no object.
		MessageQueue::get_singleton()->flush();
		CHECK(large_file_text(path).contains(vformat("round %d", round)));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}
	// Closed while loading, then opened again.
	Ref<EditorDataFile> loading = EditorDataFile::open(path);
	REQUIRE(loading.is_valid());
	loading.unref();
	MessageQueue::get_singleton()->flush();
	Ref<EditorDataFile> again = open_large_file(path);
	CHECK(again->get_table()->get_row_count() == 3000);
	again.unref();
	DirAccess::remove_absolute(path);
	ProjectSettings::get_singleton()->set_setting("application/data_tables/document_limit_mb", limit);
}

TEST_CASE("[DataTableEditor] Only a source with its own Save has pending edits") {
	Ref<JSON> json = make_json("[{\"name\": \"a\"}]");
	const Vector<DataFileTable::Location> tables = DataFileTable::find_tables(json);
	REQUIRE(tables.size() == 1);
	const Ref<DataFileTable> file = DataFileTable::create_for(json, tables[0]);
	file->get_table()->set_cell(0, 0, "b");
	file->flush();
	CHECK_FALSE(file->has_pending_changes());
	CHECK(Dictionary(Array(json->get_data())[0])["name"] == Variant("b"));
}

} // namespace TestDataTableEditor

#endif // TOOLS_ENABLED
