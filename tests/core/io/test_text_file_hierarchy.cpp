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

#include "core/config/engine.h"
#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_data_file.h"
#include "core/io/text_file.h"
#include "core/io/text_values.h"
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

// A class that parses its text: "bad" in the text is an error in line 2.
class HookedTextFile : public TextFile {
	GDCLASS(HookedTextFile, TextFile);

protected:
	virtual Error _text_changed() override {
		calls++;
		if (text.contains("bad")) {
			error_message = "The text is bad.";
			error_line = 2;
			return ERR_PARSE_ERROR;
		}
		return OK;
	}

public:
	int calls = 0;
};

static void store_bytes(const String &p_path, const Vector<uint8_t> &p_bytes) {
	const Ref<FileAccess> access = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(access.is_valid());
	access->store_buffer(p_bytes);
}

TEST_CASE("[TextFile] Every way to a new text runs the hook, load() returns its error (#879)") {
	const String path = TestUtils::get_temp_path("text_file_hook.txt");
	Ref<HookedTextFile> file;
	file.instantiate();
	file->set_text("a\nbad");
	CHECK(file->calls == 1);
	CHECK(file->get_error_message() == "The text is bad.");
	CHECK(file->get_error_line() == 2);
	file->set_text("good");
	CHECK(file->calls == 2);
	CHECK(file->get_error_message().is_empty());
	CHECK(file->get_error_line() == 0);

	store_bytes(path, String("a\nbad").to_utf8_buffer());
	CHECK(file->load(path) == ERR_PARSE_ERROR);
	CHECK(file->calls == 3);
	CHECK(file->get_text() == "a\nbad");
	store_bytes(path, String("fine").to_utf8_buffer());
	file->reload_from_file();
	CHECK(file->calls == 4);
	CHECK(file->get_text() == "fine");
	CHECK(file->get_error_message().is_empty());

	// A file that cannot be read: the error, and the text stays.
	ERR_PRINT_OFF;
	CHECK(file->load(TestUtils::get_temp_path("text_file_hook_missing.txt")) != OK);
	CHECK(file->get_error_message().contains("text_file_hook_missing.txt"));
	CHECK(file->get_error_line() == 0);
	CHECK(file->get_text() == "fine");
	store_bytes(path, Vector<uint8_t>({ 'a', 0xE9, 0x28, 0xFF }));
	CHECK(file->load(path) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(file->get_error_message().contains("UTF-8"));
	CHECK(file->get_text() == "fine");
	CHECK(file->calls == 4);
	file->set_text("new");
	CHECK(file->get_error_message().is_empty());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TextFile] The loader gives an invalid file to the editor only, and a missing file to nobody (#879)") {
	GDREGISTER_CLASS(HookedTextFile);
	Ref<ResourceFormatLoaderTextData> loader;
	loader.instantiate("HookedTextFile", Vector<String>({ "hooked" }));
	const String path = TestUtils::get_temp_path("text_file_loader.hooked");
	const bool hint_before = Engine::get_singleton()->is_editor_hint();
	for (const bool editor : { false, true }) {
		INFO(editor);
		Engine::get_singleton()->set_editor_hint(editor);
		Error err = FAILED;
		store_bytes(path, String("good").to_utf8_buffer());
		Ref<TextFile> file = loader->load(path, path, &err);
		REQUIRE(file.is_valid());
		CHECK(err == OK);
		CHECK(file->get_text() == "good");

		store_bytes(path, String("bad").to_utf8_buffer());
		ERR_PRINT_OFF;
		file = loader->load(path, path, &err);
		CHECK(file.is_valid() == editor);
		CHECK((err == OK) == editor);
		if (file.is_valid()) {
			CHECK(file->get_text() == "bad");
			CHECK(file->get_error_line() == 2);
		}
		store_bytes(path, Vector<uint8_t>({ 'a', 0xE9, 0x28, 0xFF }));
		file = loader->load(path, path, &err);
		CHECK(file.is_valid() == editor);
		CHECK(err == (editor ? OK : ERR_INVALID_DATA));
		if (file.is_valid()) {
			CHECK(file->get_error_message().contains("UTF-8"));
		}
		file = loader->load(path + ".missing", path, &err);
		CHECK(file.is_null());
		CHECK(err != OK);
		ERR_PRINT_ON;
	}
	Engine::get_singleton()->set_editor_hint(hint_before);
	DirAccess::remove_absolute(path);
}

static const Vector<uint8_t> NOT_UTF8 = { 'a', ';', 0xE9, 0x28, 0xFF, '\n' }; // Text of an old Windows encoding.

TEST_CASE("[TextFile] A file that could not be read is never overwritten (#879)") {
	const String path = TestUtils::get_temp_path("text_file_unread.hooked");
	const String other = TestUtils::get_temp_path("text_file_unread_copy.hooked");
	Ref<HookedTextFile> file;
	file.instantiate();
	store_bytes(path, NOT_UTF8);
	ERR_PRINT_OFF;
	CHECK(file->load(path) == ERR_INVALID_DATA);
	CHECK(file->save(path) != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == NOT_UTF8);
	// A new text does not make the file read, nor does another file or another way to write the path.
	file->set_text("typed");
	CHECK(file->save(path) != OK);
	CHECK(file->save(path.get_base_dir().path_join("./" + path.get_file())) != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == NOT_UTF8);
	CHECK(file->save(other) == OK);
	CHECK(FileAccess::get_file_as_string(other) == "typed");
	CHECK(file->load(other) == OK);
	CHECK(file->save(path) != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == NOT_UTF8);
	Ref<ResourceFormatSaverTextData> saver;
	saver.instantiate("HookedTextFile", Vector<String>({ "hooked" }));
	CHECK(saver->save(file, path) != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == NOT_UTF8);
	ERR_PRINT_ON;

	// Converted and read again: saving works.
	store_bytes(path, String("a;b").to_utf8_buffer());
	CHECK(file->load(path) == OK);
	file->set_text("a;c");
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "a;c");

	// An empty file was read. A file that is missing, or was deleted since, is new.
	store_bytes(path, Vector<uint8_t>());
	CHECK(file->load(path) == OK);
	CHECK(file->save(path) == OK);
	store_bytes(path, NOT_UTF8);
	ERR_PRINT_OFF;
	CHECK(file->load(path) == ERR_INVALID_DATA);
	DirAccess::remove_absolute(path);
	CHECK(file->load(path) != OK);
	ERR_PRINT_ON;
	file->set_text("new");
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "new");
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(other);
}

TEST_CASE("[TextFile] The editor keeps an unread file safe until a reload reads it (#879)") {
	GDREGISTER_CLASS(HookedTextFile);
	Ref<ResourceFormatLoaderTextData> loader;
	loader.instantiate("HookedTextFile", Vector<String>({ "hooked" }));
	const String path = TestUtils::get_temp_path("text_file_unread_editor.hooked");
	const bool hint_before = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	store_bytes(path, NOT_UTF8);
	ERR_PRINT_OFF;
	const Ref<TextFile> file = loader->load(path, path);
	REQUIRE(file.is_valid());
	file->set_path_cache(path); // As ResourceLoader does.
	CHECK(file->save(path) != OK);
	// CACHE_MODE_REPLACE reads the file again and copies it into the resource.
	const Ref<TextFile> again = loader->load(path, path);
	REQUIRE(again.is_valid());
	file->set_text("typed");
	CHECK(file->copy_from(again) == OK);
	CHECK(file->get_text().is_empty());
	CHECK(file->get_error_message().contains("UTF-8"));
	CHECK(file->save(path) != OK);
	CHECK(FileAccess::get_file_as_bytes(path) == NOT_UTF8);
	ERR_PRINT_ON;

	store_bytes(path, String("good").to_utf8_buffer());
	SUBCASE("reload_from_file()") {
		file->reload_from_file();
	}
	SUBCASE("copy_from()") {
		CHECK(file->copy_from(loader->load(path, path)) == OK);
	}
	CHECK(file->get_text() == "good");
	CHECK(file->get_error_message().is_empty());
	file->set_text("edited");
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "edited");
	Engine::get_singleton()->set_editor_hint(hint_before);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TextFile] Saving keeps the byte order mark of the file (#879)") {
	const String path = TestUtils::get_temp_path("text_file_bom.txt");
	const Vector<uint8_t> plain = String("a;b\r\n1;2\r\n").to_utf8_buffer();
	Vector<uint8_t> marked = { 0xEF, 0xBB, 0xBF };
	marked.append_array(plain);
	Ref<TextFile> file;
	file.instantiate();
	store_bytes(path, marked);
	CHECK(file->load(path) == OK);
	CHECK(file->get_text() == "a;b\r\n1;2\r\n");
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == marked);
	file->set_text("x");
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == Vector<uint8_t>({ 0xEF, 0xBB, 0xBF, 'x' }));
	// The copy into a cached resource takes it over, a duplicate has none.
	Ref<TextFile> cached;
	cached.instantiate();
	CHECK(cached->copy_from(file) == OK);
	CHECK(cached->save(path) == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == Vector<uint8_t>({ 0xEF, 0xBB, 0xBF, 'x' }));
	const Ref<TextFile> copy = file->duplicate();
	copy->set_text("x");
	CHECK(copy->save(path) == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == Vector<uint8_t>({ 'x' }));

	// A file without the mark gets none, also after one with it.
	store_bytes(path, plain);
	CHECK(file->load(path) == OK);
	CHECK(file->save(path) == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == plain);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TextValues] A tree is read-only down to its leaves (#879)") {
	Dictionary shared;
	shared["x"] = 1;
	Array list;
	list.push_back(shared);
	list.push_back(Array{ 1, 2 });
	Dictionary tree;
	tree["list"] = list;
	tree["again"] = shared;
	tree["text"] = "a";
	TextValues::make_tree_read_only(tree);
	CHECK(tree.is_read_only());
	CHECK(Array(tree["list"]).is_read_only());
	CHECK(Dictionary(Array(tree["list"])[0]).is_read_only());
	CHECK(Array(Array(tree["list"])[1]).is_read_only());
	CHECK(Dictionary(tree["again"]).is_read_only());
	CHECK_FALSE(Dictionary(tree.duplicate(true)).is_read_only());
	TextValues::make_tree_read_only(3);
}

} // namespace TestTextFileHierarchy
