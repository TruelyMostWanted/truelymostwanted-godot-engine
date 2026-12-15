/**************************************************************************/
/*  test_text_file_hierarchy.cpp                                          */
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

TEST_FORCE_LINK(test_text_file_hierarchy)

#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_data_file.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "tests/test_utils.h"

namespace TestTextFileHierarchy {

TEST_CASE("[TextFile] Class tree") {
	CHECK(ClassDB::is_parent_class("TextDataFile", "TextFile"));
	CHECK(ClassDB::is_parent_class("TextFile", "Resource"));
	for (const String type : { "CSV", "INI", "CFG", "XML" }) {
		CHECK_MESSAGE(ClassDB::is_parent_class(type, "TextDataFile"), type);
		CHECK_MESSAGE(ClassDB::is_parent_class(type, "TextFile"), type);
	}
	// JSON is Godot's class: a Resource, no TextFile (#879). ConfigFile stays outside the tree too.
	CHECK(ClassDB::get_parent_class("JSON") == StringName("Resource"));
	CHECK_FALSE(ClassDB::is_parent_class("ConfigFile", "TextFile"));
}

TEST_CASE("[TextFile] Text, load and save keep the Godot API") {
	Ref<TextFile> file;
	file.instantiate();
	CHECK_FALSE(file->has_text());
	file->set_text("hello\nworld");
	CHECK(file->has_text());
	CHECK(file->get_text() == "hello\nworld");

	const String path = TestUtils::get_temp_path("text_file_hierarchy.txt");
	CHECK(file->save(path) == OK);
	Ref<TextFile> loaded;
	loaded.instantiate();
	CHECK(loaded->load_text(path) == OK);
	CHECK(loaded->get_text() == "hello\nworld");
	CHECK(loaded->get_error_message().is_empty());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TextDataFile] The kept text and the error live in the TextFile part") {
	Ref<INI> ini;
	ini.instantiate();
	CHECK(ini->parse("[s]\na = 1\n", true) == OK);
	// Text of the TextFile API = the kept text.
	CHECK(ini->has_text());
	CHECK(ini->get_text() == "[s]\na = 1\n");
	CHECK(ini->get_parsed_text() == "[s]\na = 1\n");
	// A change of `data` drops the kept text; get_text() is then the encoded data.
	Dictionary data = ini->get_data().duplicate(true);
	Dictionary section = data["s"];
	section["b"] = 2;
	data["s"] = section;
	ini->set_data(data);
	CHECK(ini->has_text()); // The encoded data is the text.
	CHECK(ini->get_parsed_text().is_empty());
	CHECK(ini->get_text().contains("b=2"));
	// set_text() parses.
	ini->set_text("[b");
	CHECK_FALSE(ini->get_error_message().is_empty());
	CHECK(ini->get_error_line() == 1);
	ini->set_text("[s]\na=1\nb=2\n");
	CHECK(ini->get_error_message().is_empty());
	CHECK(Dictionary(Dictionary(ini->get_data())["s"]).size() == 2);
}

TEST_CASE("[JSON] Godot API of the instance stays") {
	Ref<JSON> json;
	json.instantiate();
	CHECK(json->parse("{\"x\": [1, 2, 3]}") == OK);
	CHECK(Dictionary(json->get_data()).has("x"));
	CHECK(json->get_parsed_text().is_empty());
	CHECK(json->parse("{", true) != OK);
	CHECK(json->get_parsed_text() == "{");
	CHECK_FALSE(json->get_error_message().is_empty());
	CHECK(JSON::parse_string("[1,2]").get_type() == Variant::ARRAY);
	CHECK(JSON::stringify(Array(), "", false) == "[]");
}

TEST_CASE("[CFG] Flat key=value text") {
	Ref<CFG> cfg;
	cfg.instantiate();
	CHECK(cfg->parse("; audio\nvolume=0.8\nname=\"Ann\"\n# other\nsize=Vector2(1, 2)\n") == OK);
	CHECK(cfg->get_keys() == PackedStringArray({ "volume", "name", "size" }));
	CHECK(double(cfg->get_value("volume")) == 0.8);
	CHECK(String(cfg->get_value("name")) == "Ann");
	CHECK(Vector2(cfg->get_value("size")) == Vector2(1, 2));
	CHECK(double(cfg->get_value("missing", 1.5)) == 1.5);
	CHECK(cfg->has_key("volume"));
	CHECK_FALSE(cfg->has_key("missing"));

	cfg->set_value("lives", 3);
	cfg->erase_key("name");
	CHECK(cfg->get_keys() == PackedStringArray({ "volume", "size", "lives" }));
	const String text = cfg->encode_to_text();
	CHECK(text == "volume=0.8\nsize=Vector2(1, 2)\nlives=3\n");

	Ref<CFG> back;
	back.instantiate();
	CHECK(back->parse(text) == OK);
	CHECK(back->get_data() == cfg->get_data());
}

TEST_CASE("[CFG] A section is a parse error with its line") {
	Ref<CFG> cfg;
	cfg.instantiate();
	ERR_PRINT_OFF;
	CHECK(cfg->parse("a=1\n\n[audio]\nb=2\n") == ERR_PARSE_ERROR);
	ERR_PRINT_ON;
	CHECK(cfg->get_error_line() == 3);
	CHECK(cfg->get_error_message().contains("sections are not supported"));
	CHECK(Dictionary(cfg->get_data()).is_empty());
	CHECK(cfg->parse("a 1\n") == ERR_PARSE_ERROR);
	CHECK(cfg->get_error_line() == 1);
}

TEST_CASE("[CFG] Kept text keeps comments until the data changes") {
	Ref<CFG> cfg;
	cfg.instantiate();
	const String source = "; keep me\nvolume=0.8\n";
	CHECK(cfg->parse(source, true) == OK);
	CHECK(cfg->get_text() == source);
	cfg->set_value("volume", 0.5);
	CHECK(cfg->get_text() == "volume=0.5\n");
}

TEST_CASE("[CFG][INI] The extensions are separate") {
	Ref<CFG> cfg;
	cfg.instantiate();
	Ref<INI> ini;
	ini.instantiate();
	CHECK(cfg->get_recognized_extensions() == PackedStringArray({ "cfg" }));
	CHECK(ini->get_recognized_extensions() == PackedStringArray({ "ini" }));
	// INI still reads sections, with the shared scanner.
	CHECK(ini->parse("[a]\nb=1\n") == OK);
	CHECK(ini->get_value("a", "b") == Variant(1));
}

TEST_CASE("[TextFile] Each type saves only with its own extension") {
	Ref<CFG> cfg;
	cfg.instantiate();
	cfg->set_value("a", 1);
	const String good = TestUtils::get_temp_path("text_file_hierarchy.cfg");
	CHECK(ResourceSaver::save(cfg, good) == OK);
	const Ref<CFG> loaded = ResourceLoader::load(good, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(int(loaded->get_value("a")) == 1);
	DirAccess::remove_absolute(good);

	// Other extensions, also .tres and .res, are not recognized.
	ERR_PRINT_OFF;
	CHECK(ResourceSaver::save(cfg, TestUtils::get_temp_path("text_file_hierarchy.txt")) == ERR_FILE_UNRECOGNIZED);
	CHECK(ResourceSaver::save(cfg, TestUtils::get_temp_path("text_file_hierarchy.tres")) == ERR_FILE_UNRECOGNIZED);
	CHECK(ResourceSaver::save(cfg, TestUtils::get_temp_path("text_file_hierarchy.res")) == ERR_FILE_UNRECOGNIZED);
	Ref<INI> ini;
	ini.instantiate();
	CHECK(ResourceSaver::save(ini, TestUtils::get_temp_path("text_file_hierarchy_ini.tres")) == ERR_FILE_UNRECOGNIZED);
	ERR_PRINT_ON;
}

TEST_CASE("[TextDataFile] reload_from_file picks up an external edit") {
	for (const String extension : { "ini", "csv" }) {
		const String file = TestUtils::get_temp_path("text_file_reload." + extension);
		const String old_text = extension == "ini" ? "[s]\na=1\n" : "a\n1\n";
		const String new_text = old_text.replace("1", "2");
		{
			Ref<FileAccess> access = FileAccess::open(file, FileAccess::WRITE);
			REQUIRE(access.is_valid());
			access->store_string(old_text);
		}
		Ref<TextDataFile> data_file = ResourceLoader::load(file, "", ResourceFormatLoader::CACHE_MODE_REPLACE);
		REQUIRE(data_file.is_valid());
		CHECK_MESSAGE(data_file->get_text().contains("1"), extension);
		{
			Ref<FileAccess> access = FileAccess::open(file, FileAccess::WRITE);
			access->store_string(new_text);
		}
		data_file->reload_from_file();
		CHECK_MESSAGE(data_file->get_text().contains("2"), extension);
		CHECK_MESSAGE(!data_file->get_text().contains("1"), extension);
		DirAccess::remove_absolute(file);
	}
}

} // namespace TestTextFileHierarchy
