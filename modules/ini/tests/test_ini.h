/**************************************************************************/
/*  test_ini.h                                                            */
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

#pragma once

#include "../ini.h"
#include "../ini_options.h"
#include "../ini_reader.h"
#include "../ini_serializer.h"
#include "../ini_writer.h"

#include "core/io/data_layout_column.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestINI {

// A resource with an int, a String, a value with parts and a list: one object of a typed array.
class INITestItem : public Resource {
	GDCLASS(INITestItem, Resource);

	int64_t id = 0;
	String label = "torch";
	Vector2 position;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "id"), &INITestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &INITestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_label", "label"), &INITestItem::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &INITestItem::get_label);
		ClassDB::bind_method(D_METHOD("set_position", "position"), &INITestItem::set_position);
		ClassDB::bind_method(D_METHOD("get_position"), &INITestItem::get_position);
		ClassDB::bind_method(D_METHOD("set_tags", "tags"), &INITestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &INITestItem::get_tags);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "id"), "set_id", "get_id");
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position"), "set_position", "get_position");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
	}

public:
	void set_id(int64_t p_id) { id = p_id; }
	int64_t get_id() const { return id; }
	void set_label(const String &p_label) { label = p_label; }
	String get_label() const { return label; }
	void set_position(const Vector2 &p_position) { position = p_position; }
	Vector2 get_position() const { return position; }
	void set_tags(const PackedStringArray &p_tags) { tags = p_tags; }
	PackedStringArray get_tags() const { return tags; }
};

static void _register_item() {
	if (!ClassDB::class_exists("INITestItem")) {
		GDREGISTER_CLASS(INITestItem);
	}
}

static Ref<INIOptions> _named(const String &p_name) {
	Ref<INIOptions> options;
	options.instantiate();
	options->set_entry_name(p_name);
	return options;
}

static Dictionary _record(const String &p_id, int p_value) {
	Dictionary record;
	record["id"] = p_id;
	record["value"] = p_value;
	return record;
}

TEST_CASE("[INI] Records in a list are numbered sections, a nested object a section path, a list inside a record numbered sections") {
	Dictionary first;
	first["id"] = "first_blood";
	first["tags"] = Array({ "melee", "metal" });
	Dictionary reward;
	reward["gold"] = 50;
	first["reward"] = reward;
	Array objectives;
	objectives.push_back(_record("a", 1));
	objectives.push_back(_record("b", 2));
	first["objectives"] = objectives;
	Dictionary second;
	second["id"] = "survivor";
	Array list;
	list.push_back(first);
	list.push_back(second);

	const String text = INISerializer::serialize(list);
	CHECK(text == "[0]\nid=first_blood\ntags=melee,metal\n\n[0/reward]\ngold=50\n\n[0/objectives/0]\nid=a\nvalue=1\n\n[0/objectives/1]\nid=b\nvalue=2\n\n[1]\nid=survivor\n");
	CHECK(text.find("$type") == -1);

	const Variant back = INIDeserializer::deserialize(text, Variant());
	REQUIRE(back.get_type() == Variant::ARRAY);
	const Array records = back;
	REQUIRE(records.size() == 2);
	const Dictionary first_back = records[0];
	CHECK(first_back["id"] == "first_blood");
	CHECK(first_back["tags"] == "melee,metal"); // Without a class every value is text.
	CHECK(Dictionary(first_back["reward"])["gold"] == "50");
	const Array objectives_back = first_back["objectives"];
	REQUIRE(objectives_back.size() == 2);
	CHECK(Dictionary(objectives_back[1])["id"] == "b");
}

TEST_CASE("[INI] One record alone is the top keys, a value with parts has dotted keys") {
	Dictionary record;
	record["name"] = "Ada";
	Dictionary position;
	position["x"] = 4;
	position["y"] = 2;
	record["position"] = position;
	CHECK(INISerializer::serialize(record) == "name=Ada\nposition.x=4\nposition.y=2\n");

	const Variant back = INIDeserializer::deserialize("name=Ada\nposition.x=4\nposition.y=2\n", Variant());
	REQUIRE(back.get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(Dictionary(back)["position"])["y"] == "2");
}

TEST_CASE("[INI] A name gives [items/0], a read of that name takes only that list") {
	Array statistics;
	statistics.push_back(_record("kills", 3));
	statistics.push_back(_record("deaths", 1));
	const Ref<INIOptions> options = _named("items");
	const String text = INISerializer::serialize(statistics, options);
	CHECK(text == "[items/0]\nid=kills\nvalue=3\n\n[items/1]\nid=deaths\nvalue=1\n");

	const Ref<DataResult> back = INIDeserializer::try_deserialize("[other]\nx=1\n\n" + text, Variant(), options);
	REQUIRE(back->is_ok());
	const Array records = back->get_value();
	CHECK(records.size() == 2);
	CHECK(Dictionary(records[0])["value"] == "3");

	const Ref<DataResult> missing = INIDeserializer::try_deserialize(text, Variant(), _named("quests"));
	CHECK(missing->get_error() == ERR_DOES_NOT_EXIST);
}

TEST_CASE("[INI] The blank line between sections is an option") {
	Array list;
	list.push_back(_record("a", 1));
	list.push_back(_record("b", 2));
	Ref<INIOptions> options;
	options.instantiate();
	options->set_blank_line(false);
	CHECK(INISerializer::serialize(list, options) == "[0]\nid=a\nvalue=1\n[1]\nid=b\nvalue=2\n");
}

TEST_CASE("[INI] Text is plain and quoted only where needed; keys with special characters are quoted") {
	Dictionary record;
	record["plain"] = "Sword of Dawn";
	record["spaces"] = "  padded ";
	record["comment"] = ";not a comment";
	record["hash"] = "#c0c0c8ff";
	record["quote"] = "say \"hi\"";
	record["lines"] = "a\nb";
	record["empty"] = "";
	record["nothing"] = Variant();
	record["res://a.png"] = 3;
	const String text = INISerializer::serialize(record);
	CHECK(text.contains("plain=Sword of Dawn\n"));
	CHECK(text.contains("spaces=\"  padded \"\n"));
	CHECK(text.contains("comment=\";not a comment\"\n"));
	CHECK(text.contains("quote=\"say \\\"hi\\\"\"\n"));
	CHECK(text.contains("lines=\"a\\nb\"\n"));
	CHECK(text.contains("empty=\n"));
	CHECK(text.contains("nothing=\n"));
	CHECK(text.contains("\"res://a.png\"=3\n"));

	const Dictionary back = INIDeserializer::deserialize(text, Variant());
	CHECK(back["spaces"] == "  padded ");
	CHECK(back["comment"] == ";not a comment");
	CHECK(back["hash"] == "#c0c0c8ff");
	CHECK(back["quote"] == "say \"hi\"");
	CHECK(back["lines"] == "a\nb");
	CHECK(back["empty"] == "");
	CHECK(back["res://a.png"] == "3");
}

TEST_CASE("[INI] Comments, a byte order mark, CRLF and spaces around the equal sign are read") {
	const String text = String::chr(0xFEFF) + "; first comment\r\n# second\r\n[0]\r\n  id = a  \r\n; inside\r\n\r\n[1]\r\nid=b\r\n";
	const Array records = INIDeserializer::deserialize(text, Variant());
	REQUIRE(records.size() == 2);
	CHECK(Dictionary(records[0])["id"] == "a");
	CHECK(Dictionary(records[1])["id"] == "b");
}

TEST_CASE("[INI] A key twice in a section: the last wins and a warning is returned") {
	const Ref<DataResult> result = INIDeserializer::try_deserialize("[0]\nid=a\nid=b\n", Variant());
	REQUIRE(result->is_ok());
	CHECK(Dictionary(Array(result->get_value())[0])["id"] == "b");
	CHECK(result->get_warnings().size() == 1);
}

TEST_CASE("[INI] Errors carry their line") {
	const Ref<DataResult> twice = INIDeserializer::try_deserialize("[0]\nid=a\n[0]\nid=b\n", Variant());
	CHECK(twice->get_error() == ERR_INVALID_DATA);
	CHECK(twice->get_error_line() == 3);
	CHECK(twice->get_value().get_type() == Variant::NIL);

	const Ref<DataResult> orphan = INIDeserializer::try_deserialize("[0]\nid=a\n[1]\nid=b\n[0/reward]\ngold=1\n", Variant());
	CHECK(orphan->get_error() == ERR_PARSE_ERROR);
	CHECK(orphan->get_error_line() == 5);

	const Ref<DataResult> broken = INIDeserializer::try_deserialize("[0]\nno equal sign\n", Variant());
	CHECK(broken->get_error() == ERR_PARSE_ERROR);
	CHECK(broken->get_error_line() == 2);

	const Ref<DataResult> value_and_section = INIDeserializer::try_deserialize("[0]\nreward=1\n[0/reward]\ngold=1\n", Variant());
	CHECK(value_and_section->get_error() == ERR_INVALID_DATA);
}

TEST_CASE("[INI] Typed objects round-trip without a type marker, parts and lists included") {
	_register_item();
	Array items;
	for (int i = 0; i < 3; i++) {
		Ref<INITestItem> item;
		item.instantiate();
		item->set_id(i + 1);
		item->set_label(i == 1 ? "  spaced " : "torch");
		item->set_position(Vector2(i, 2.5));
		PackedStringArray tags;
		tags.push_back("a,b");
		tags.push_back("c");
		item->set_tags(tags);
		items.push_back(item);
	}
	const String text = INISerializer::serialize(items);
	CHECK(text.find("$type") == -1);
	CHECK(text.contains("position.x=0.0\nposition.y=2.5\n"));

	const Array prototype(Array(), Variant::OBJECT, "INITestItem", Variant());
	const Ref<DataResult> back = INIDeserializer::try_deserialize(text, prototype);
	REQUIRE(back->is_ok());
	const Array records = back->get_value();
	REQUIRE(records.size() == 3);
	const Ref<INITestItem> second = records[1];
	REQUIRE(second.is_valid());
	CHECK(second->get_id() == 2);
	CHECK(second->get_label() == "  spaced ");
	CHECK(second->get_position() == Vector2(1, 2.5));
	CHECK(second->get_tags().size() == 2);
	CHECK(second->get_tags()[0] == "a,b");
	// One object alone is the top keys.
	const Ref<INITestItem> one = INIDeserializer::deserialize(INISerializer::serialize(items[0]), "INITestItem");
	REQUIRE(one.is_valid());
	CHECK(one->get_id() == 1);
}

TEST_CASE("[INI] A write to a file goes through a temp file; a named write copies the other sections") {
	const String path = TestUtils::get_temp_path("test_ini_named.ini");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("; head\n[video]\nfullscreen=true\n\n[items/0]\nid=old\n\n[audio]\nvolume=3\n\n[items/1]\nid=older\n");
	}
	Array items;
	items.push_back(_record("new", 1));
	CHECK(INISerializer::serialize_to_file(path, items, _named("items")) == OK);
	CHECK(!FileAccess::exists(path + ".tmp"));
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text == "; head\n[video]\nfullscreen=true\n\n[items/0]\nid=new\nvalue=1\n\n[audio]\nvolume=3\n\n");

	// A writer that is freed without close() leaves the old file as it was.
	{
		Ref<INIWriter> writer = INIWriter::open(path, _named("items"));
		writer->write_record(_record("lost", 9));
	}
	CHECK(FileAccess::get_file_as_string(path) == text);
	CHECK(!FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[INI] The reader returns records one at a time and reports a missing file") {
	const String path = TestUtils::get_temp_path("test_ini_reader.ini");
	Array list;
	for (int i = 0; i < 5; i++) {
		list.push_back(_record("r" + itos(i), i));
	}
	REQUIRE(INISerializer::serialize_to_file(path, list) == OK);
	Ref<INIReader> reader = INIReader::open(path);
	REQUIRE(reader->is_open());
	CHECK(Dictionary(reader->read_record())["id"] == "r0");
	CHECK(reader->read_records(2).size() == 2);
	CHECK(!reader->is_eof());
	CHECK(reader->read_records(10).size() == 2);
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
	reader->close();
	DirAccess::remove_absolute(path);

	Ref<INIReader> missing = INIReader::open(TestUtils::get_temp_path("test_ini_missing.ini"));
	CHECK(!missing->is_open());
	CHECK(missing->get_result()->get_error() != OK);
	CHECK(missing->read_record().get_type() == Variant::NIL);
}

TEST_CASE("[INI] A file call writes and reads the layout file of typed objects") {
	_register_item();
	const String path = TestUtils::get_temp_path("test_ini_layout.ini");
	Array items;
	Ref<INITestItem> item;
	item.instantiate();
	item->set_id(7);
	items.push_back(item);
	REQUIRE(INISerializer::serialize_to_file(path, items) == OK);
	const String layout_path = INISerializer::get_layout_path(path, String());
	CHECK(layout_path.ends_with("test_ini_layout_data_layout.ini"));
	REQUIRE(FileAccess::exists(layout_path));
	const String layout_text = FileAccess::get_file_as_string(layout_path);
	CHECK(layout_text.contains("type="));
	CHECK(!layout_text.contains("value_type"));

	// A read without a type is typed by the layout file.
	const Array records = INIDeserializer::deserialize_from_file(path, Variant());
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["id"] == Variant(7));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[INI] The sections below a name are records the layout types; a whole file of sections stays text") {
	const String text = "[Audiobus/Master]\nvolume_db=0.5\nmuted=true\n\n[Audiobus/Music]\nvolume_db=-6.0\nmuted=false\n";
	Ref<DataLayoutColumn> volume;
	volume.instantiate();
	volume->set_name("volume_db");
	volume->set_value_type(Variant::FLOAT);
	Ref<DataLayoutColumn> muted;
	muted.instantiate();
	muted->set_name("muted");
	muted->set_value_type(Variant::BOOL);
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns({ volume, muted });
	Ref<INIOptions> options;
	options.instantiate();
	options->set_layout(layout);
	options->set_entry_name("Audiobus");
	const Array buses = INIDeserializer::deserialize(text, Variant(), options);
	REQUIRE(buses.size() == 2);
	CHECK(Dictionary(buses[1])["volume_db"] == Variant(-6.0));
	CHECK(Dictionary(buses[0])["muted"] == Variant(true));

	options->set_entry_name(String());
	const Dictionary whole = INIDeserializer::deserialize(text, Variant(), options);
	CHECK(Dictionary(Dictionary(whole["Audiobus"])["Music"])["volume_db"] == Variant("-6.0"));
}

TEST_CASE("[INI] The data of the resource is the whole file as text values (#879)") {
	Ref<INI> ini;
	ini.instantiate();
	ini->set_text("; head\nversion=2\n[video]\nwindow.width=800\ntitle=\"My Game\"\n\n[items/0]\nname=sword\n[items/1]\nname=bow\n[0]\na=1\n[Audiobus.Master]\nmute=true\n");
	REQUIRE(ini->get_error_message().is_empty());
	const Dictionary data = ini->get_data();
	CHECK(data.keys() == Array({ "version", "video", "items", "0", "Audiobus.Master" }));
	CHECK(data["version"] == Variant("2"));
	const Dictionary video = data["video"];
	CHECK(Dictionary(video["window"])["width"] == Variant("800"));
	CHECK(video["title"] == Variant("My Game"));
	const Array items = data["items"];
	REQUIRE(items.size() == 2);
	CHECK(Dictionary(items[1])["name"] == Variant("bow"));
	CHECK(Dictionary(data["Audiobus.Master"])["mute"] == Variant("true"));

	struct Case {
		const char *text;
		int line;
	};
	const Case cases[] = {
		{ "[a]\nsize=1\nsize.x=2\n", 3 }, // A value and a section.
		{ "[a]\nsize.x=2\nsize=1\n", 3 },
		{ "a=1\n[a]\n", 2 },
		{ "[items/1]\nname=bow\n", 1 }, // Skips an index.
		{ "[res://a]\nx=1\n", 1 }, // An empty name.
		{ "a=\"one\ntwo\"\n", 1 }, // A value over two lines, also when the second one looks like an entry.
		{ "a=\"one\nb=two\"\n", 1 },
		{ "a=[\n1,\n]\n", 2 },
		{ "a=1\n[broken\n", 2 },
	};
	for (const Case &c : cases) {
		ini->set_text(c.text);
		CHECK_MESSAGE(ini->get_error_line() == c.line, c.text);
		CHECK_FALSE_MESSAGE(ini->get_error_message().is_empty(), c.text);
		CHECK_MESSAGE(Dictionary(ini->get_data()).is_empty(), c.text);
	}
}

TEST_CASE("[INI] The try_ calls return the error instead of printing it and the options keep their defaults") {
	Ref<INIOptions> options;
	options.instantiate();
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->is_blank_line());
	CHECK(options->get_layout().is_null());
	CHECK(!options->is_build_on_worker());
	CHECK(options->get_mapping().is_valid());
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid()); // null becomes a fresh default.
	CHECK(INIOptions::create_from_project_settings()->is_blank_line());

	const Ref<DataResult> result = INISerializer::try_serialize_to_file("res://does_not_exist_dir/x.ini", Array());
	CHECK(!result->is_ok());
}

TEST_CASE("[INI] Named sections read as a Dictionary when the target type is a Dictionary, else as records (#868)") {
	const String text = "[stats]\nhp=10\nmp=4\n";
	const Variant untyped = INIDeserializer::deserialize(text, Variant());
	REQUIRE(untyped.get_type() == Variant::ARRAY); // Without a target type: records, as before.
	CHECK(Array(untyped).size() == 1);

	const Variant typed = INIDeserializer::deserialize(text, Variant::DICTIONARY);
	REQUIRE(typed.get_type() == Variant::DICTIONARY);
	const Dictionary stats = Dictionary(typed)["stats"];
	CHECK(stats["hp"] == "10");
	CHECK(stats["mp"] == "4");

	Dictionary target;
	CHECK(INIDeserializer::deserialize_into(text, target) == OK);
	REQUIRE(target.has("stats"));
	CHECK(Dictionary(target["stats"])["hp"] == "10");

	// A Dictionary written to INI comes back as the same Dictionary.
	Dictionary written;
	Dictionary inner;
	inner["hp"] = "10";
	written["stats"] = inner;
	CHECK(INIDeserializer::deserialize(INISerializer::serialize(written), Variant::DICTIONARY) == Variant(written));
}

TEST_CASE("[INI] A Dictionary with a list and a nested Dictionary reads back as that Dictionary (#868)") {
	Dictionary bow;
	bow["id"] = 1;
	bow["name"] = "bow";
	Dictionary axe;
	axe["id"] = 2;
	axe["name"] = "axe";
	Dictionary stats;
	stats["hp"] = 10;
	Dictionary value;
	value["title"] = "Armory";
	value["weapons"] = Array{ bow, axe };
	value["stats"] = stats;
	const String text = INISerializer::serialize(value);
	CHECK(text.contains("[weapons/0]"));
	const Variant back = INIDeserializer::deserialize(text, Variant());
	REQUIRE(back.get_type() == Variant::DICTIONARY);
	const Dictionary dictionary = back;
	CHECK(dictionary["title"] == "Armory");
	REQUIRE(dictionary["weapons"].get_type() == Variant::ARRAY);
	const Array weapons = dictionary["weapons"];
	REQUIRE(weapons.size() == 2);
	CHECK(Dictionary(weapons[1])["name"] == "axe");
	CHECK(Dictionary(dictionary["stats"])["hp"] == "10");

	// Lists of records keep reading as records, with numbered or named sections.
	const Array records = INIDeserializer::deserialize("[0]\nid=a\n[1]\nid=b\n", Variant());
	CHECK(records.size() == 2);
	const Variant named = INIDeserializer::deserialize("[knight]\nhp=10\n[archer]\nhp=8\n", Variant());
	REQUIRE(named.get_type() == Variant::ARRAY);
	CHECK(Array(named).size() == 2);
}

// ---- The reader paths that work on the bytes of a line (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[INI] Records across the 64 KiB chunk border read like the same text read at once") {
	const String path = TestUtils::get_temp_path("test_ini_chunk.ini");
	// Every offset moves the lines over the border; the lines mix plain, quoted, escaped and non-ASCII values.
	for (int offset = 0; offset < 48; offset++) {
		String text = "; " + String("x").repeat(offset) + "\n";
		for (int i = 0; i < 700; i++) {
			text += vformat("[Items.%d]\nid=%d\nname=\"Item %d\"\nnote = \"say \\\"hi\\\" \\n %d\"\nplain =  text  %d  \numlaut=\"%s %d\"\n[Items.%d/reward]\ngold=%d\n\n", i, i, i, i, i, String::chr(0xE4), i, i, i * 3);
		}
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<INIReader> from_file = INIReader::open(path);
		Ref<INIReader> from_text = INIReader::open_text(text);
		const Array a = from_file->read_records(1000);
		const Array b = from_text->read_records(1000);
		REQUIRE(a.size() == 700);
		CHECK(a == b);
		CHECK(from_file->get_result()->is_ok());
		const Dictionary last = a[699];
		CHECK(last["name"] == "Item 699");
		CHECK(last["note"] == "say \"hi\" \n 699");
		CHECK(last["plain"] == "text  699");
		CHECK(last["umlaut"] == String::chr(0xE4) + " 699");
		CHECK(Dictionary(last["reward"])["gold"] == "2097");
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[INI] An error behind the 64 KiB chunk border keeps its line") {
	const String path = TestUtils::get_temp_path("test_ini_chunk_error.ini");
	for (int offset = 0; offset < 8; offset++) {
		String text = "; " + String("x").repeat(offset) + "\n";
		int lines = 1;
		for (int i = 0; i < 2000; i++) {
			text += vformat("[%d]\nkey=value %d\n", i, i);
			lines += 2;
		}
		text += "this line has no equal sign\n";
		lines++;
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<INIReader> from_file = INIReader::open(path);
		Ref<INIReader> from_text = INIReader::open_text(text);
		from_file->read_records(5000);
		from_text->read_records(5000);
		const Ref<DataResult> a = from_file->get_result();
		const Ref<DataResult> b = from_text->get_result();
		CHECK(a->get_error() == ERR_PARSE_ERROR);
		CHECK(a->get_error_line() == lines);
		CHECK(b->get_error_line() == lines);
		CHECK(a->get_error_message() == "'key=value' expected.");
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[INI] CR LF, quotes, escapes, repeated keys and odd keys") {
	Ref<INIReader> reader = INIReader::open_text("[a]\r\nplain = text \r\nquoted=\"x\"\r\nopen=\"x\" tail\r\nempty=\r\nlone=\"\r\nescaped=\"a\\\"b\\\\c\"\r\n1=one\r\nk=1\r\nk=2\r\n");
	const Array records = reader->read_records(2);
	const Ref<DataResult> result = reader->get_result();
	REQUIRE(result->is_ok());
	REQUIRE(records.size() == 1);
	const Dictionary a = records[0];
	CHECK(a["plain"] == "text");
	CHECK(a["quoted"] == "x");
	CHECK(a["open"] == "\"x\" tail");
	CHECK(a["empty"] == "");
	CHECK(a["lone"] == "\"");
	CHECK(a["escaped"] == "a\"b\\c");
	CHECK(a["1"] == "one");
	CHECK(a["k"] == "2");
	CHECK(result->get_warnings().size() == 1);
	CHECK(String(result->get_warnings()[0]).begins_with("Line 10:"));
}

TEST_CASE("[INI] Invalid UTF-8 in a line reads like Godot reads it") {
	const String path = TestUtils::get_temp_path("test_ini_utf8.ini");
	const char bytes[] = "[a]\nv=x\xFF\xC3y\nw=calf\xC3\xA9\n";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<INIReader> reader = INIReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("x\xFF\xC3y"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[INIReader] Records with more keys than the key cache holds") {
	String text;
	for (int row = 0; row < 3; row++) {
		text += vformat("[r%d]\n", row);
		for (int i = 0; i < 1000; i++) {
			text += vformat("key%d=%d\n", i, i + row);
		}
	}
	Ref<INIReader> reader = INIReader::open_text(text);
	const Array records = reader->read_records(10);
	REQUIRE(records.size() == 3);
	for (int row = 0; row < 3; row++) {
		const Dictionary record = records[row];
		REQUIRE(record.size() == 1000);
		CHECK(String(record["key999"]) == itos(999 + row));
		CHECK(String(record["key0"]) == itos(row));
	}
}

TEST_CASE("[INI] A save that fails leaves the old file as it was") {
	TestFailedSaves::check_failed_writer("failed_save.ini", Dictionary{ { "id", 1 }, { "name", "sword" } }, [](const String &p_path) {
		return INIWriter::open(p_path);
	});
}

// ---- Requests: the data job of `LoadRequest` (#919) ----

static void _frame() {
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends; false if it does not.
static bool _wait(const Ref<LoadRequest> &p_request) {
	for (int frame = 0; frame < 20000 && p_request->is_running(); frame++) {
		_frame();
		OS::get_singleton()->delay_usec(100);
	}
	return !p_request->is_running();
}

// Like _wait(), and counts how often the progress rose before the end.
static int _count_progress(const Ref<LoadRequest> &p_request) {
	int rises = 0;
	float ratio = p_request->get_ratio();
	for (int frame = 0; frame < 20000 && p_request->is_running(); frame++) {
		_frame();
		if (p_request->is_running()) {
			CHECK(p_request->get_ratio() >= ratio);
			rises += p_request->get_ratio() > ratio ? 1 : 0;
			ratio = p_request->get_ratio();
		}
	}
	return rises;
}

static Array _numbered_records(int p_count) {
	Array records;
	for (int idx = 0; idx < p_count; idx++) {
		records.push_back(Dictionary{ { "id", idx }, { "name", "sword" } });
	}
	return records;
}

// 0: the steps of a build without threads, 1: worker, 2: also builds on the worker.
static bool _set_request_mode(int p_mode) {
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(p_mode > 0);
	return true;
#else
	return p_mode == 0;
#endif
}

TEST_CASE("[SceneTree][INI] Request: 100,000 records are saved and loaded in order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const String path = TestUtils::get_temp_path("request_many.ini");
	_set_request_mode(0);
	const Ref<LoadRequest> save = INISerializer::request_serialize_to_file(path, _numbered_records(100000));
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	CHECK(_count_progress(save) > 1);
	REQUIRE(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	CHECK(_count_progress(load) > 2);
	REQUIRE(load->is_finished());
	CHECK(load->get_completed_count() == 100000);
	REQUIRE(target.size() == 100000);
	int misplaced = 0;
	for (int idx = 0; idx < target.size(); idx++) {
		misplaced += String(Dictionary(target[idx])["id"]) == itos(idx) ? 0 : 1;
	}
	CHECK(misplaced == 0);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][INI] Request: the same files and objects as a direct call, with the values of the call (REQ-23)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_items.ini");
	const String layout_path = INISerializer::get_layout_path(path, String());
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Array items;
		for (int idx = 0; idx < 5; idx++) {
			Ref<INITestItem> item;
			item.instantiate();
			item->set_id(idx + 1);
			item->set_position(Vector2(idx, 2.5));
			item->set_tags({ "a,b", "c" });
			items.push_back(item);
		}
		REQUIRE(INISerializer::serialize_to_file(path, items) == OK);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
		const Vector<uint8_t> layout_bytes = FileAccess::get_file_as_bytes(layout_path);
		REQUIRE_FALSE(bytes.is_empty());
		REQUIRE_FALSE(layout_bytes.is_empty());
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(layout_path);

		const Ref<LoadRequest> save = INISerializer::request_serialize_to_file(path, items);
		CHECK(save->is_running());
		Ref<INITestItem>(items[0])->set_id(99);
		items.clear();
		REQUIRE(_wait(save));
		CHECK(save->is_finished());
		CHECK(FileAccess::get_file_as_bytes(path) == bytes);
		CHECK(FileAccess::get_file_as_bytes(layout_path) == layout_bytes);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		CHECK_FALSE(FileAccess::exists(layout_path + ".tmp"));

		Ref<INIOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		Array target(Array(), Variant::OBJECT, "INITestItem", Variant());
		const Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, target, options);
		CHECK(target.is_empty());
		REQUIRE(_wait(load));
		CHECK(load->is_finished());
		REQUIRE(target.size() == 5);
		for (int idx = 0; idx < 5; idx++) {
			const Ref<INITestItem> item = target[idx];
			REQUIRE(item.is_valid());
			CHECK(item->get_id() == idx + 1);
			CHECK(item->get_position() == Vector2(idx, 2.5));
			CHECK(item->get_tags() == PackedStringArray({ "a,b", "c" }));
		}
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(layout_path);
	}
	_set_request_mode(1);
}

TEST_CASE("[SceneTree][INI] Request: loads into a typed dictionary and into one object, the warnings count all records") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_targets.ini");
	Dictionary entries(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "INITestItem", Variant());
	const Dictionary prototype = entries.duplicate();
	for (int idx = 0; idx < 3; idx++) {
		Ref<INITestItem> item;
		item.instantiate();
		item->set_id(idx + 1);
		entries["entry" + itos(idx)] = item;
	}
	REQUIRE(INISerializer::serialize_to_file(path, entries) == OK);
	Dictionary target = prototype.duplicate();
	target["old"] = entries["entry0"];
	Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, target);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	REQUIRE(target.size() == 3);
	for (int idx = 0; idx < 3; idx++) {
		CHECK(String(target.get_key_at_index(idx)) == "entry" + itos(idx));
		const Ref<INITestItem> item = target.get_value_at_index(idx);
		REQUIRE(item.is_valid());
		CHECK(item->get_id() == idx + 1);
	}

	REQUIRE(INISerializer::serialize_to_file(path, entries["entry2"]) == OK);
	Ref<INITestItem> object;
	object.instantiate();
	load = INIDeserializer::request_deserialize_from_file_into(path, object);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	CHECK(object->get_id() == 3);

	TestFailedSaves::store_text(path, "[0]\nid=1\n[1]\nid=2\n[2]\nid=3\n");
	const Array items(Array(), Variant::OBJECT, "INITestItem", Variant());
	const Ref<DataResult> direct = INIDeserializer::try_deserialize_from_file_into(path, items.duplicate());
	load = INIDeserializer::request_deserialize_from_file_into(path, items);
	REQUIRE(_wait(load));
	CHECK(items.size() == 3);
	const PackedStringArray warnings = load->get_result()->get_warnings();
	CHECK(warnings.has("variable \"label\" missing in 3 records"));
	CHECK(warnings == direct->get_warnings());
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(INISerializer::get_layout_path(path, String()));
}

TEST_CASE("[SceneTree][INI] Request: a load that fails keeps the target and names the line or the variable (REQ-19, REQ-28, REQ-43)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_broken.ini");
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Ref<INIOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, "[0]\nno equal sign\n");
		Array target = { 7 };
		Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_PARSE_ERROR);
		CHECK(load->get_result()->get_error_line() == 2);
		CHECK(target == Array({ 7 }));

		load = INIDeserializer::request_deserialize_from_file_into(path + ".missing", target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_FILE_NOT_FOUND);
		CHECK(load->get_result()->get_error_message().contains(path + ".missing"));
		CHECK(target == Array({ 7 }));

		// The second record does not fit.
		TestFailedSaves::store_text(path, "[0]\nid=1\n[1]\nid=x\n");
		Array items(Array(), Variant::OBJECT, "INITestItem", Variant());
		Ref<INITestItem> item;
		item.instantiate();
		items.push_back(item);
		load = INIDeserializer::request_deserialize_from_file_into(path, items, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(load->get_result()->get_error_variable() == "[1].id");
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));

		// The third variable of the object does not fit, the first two do.
		TestFailedSaves::store_text(path, "id=5\nlabel=axe\nposition=abc\n");
		item->set_id(1);
		load = INIDeserializer::request_deserialize_from_file_into(path, item, options);
		REQUIRE(_wait(load));
		ERR_PRINT_ON;
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(load->get_result()->get_error_variable() == "position");
		CHECK(item->get_id() == 1);
		CHECK(item->get_label() == "torch");
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][INI] REQ-28: a wrong value fails with the line of its record, in a request and in a direct load") {
	_register_item();
	const String path = TestUtils::get_temp_path("record_lines.ini");
	const Array items(Array(), Variant::OBJECT, "INITestItem", Variant());
	Dictionary counts;
	counts.set_typed(Variant::STRING, StringName(), Variant(), Variant::INT, StringName(), Variant());
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "INITestItem", Variant());
	Ref<INITestItem> object;
	object.instantiate();
	struct Case {
		const char *name; // The entry, or empty.
		const char *text;
		Variant target;
		const char *variable;
		int line;
	};
	const Case cases[] = {
		{ "", "; Items\n[0]\nid=1\n\n[1]\nlabel=b\nid=x\n[1/sub]\na=1\n[2]\nid=3\n", items, "[1].id", 5 },
		{ "items", "[old/0]\nid=1\n[items/0]\nid=1\n[old/1]\nid=2\n\n[items/1]\nid=x\n", items, "[1].id", 8 },
		{ "", "[a]\nid=1\n\n[\"b.c\"]\nlabel=b\nid=x\n", dictionary, "[b.c].id", 4 },
		{ "", "a.id=1\na.label=a\nb.label=b\nb.id=x\n", dictionary, "[b].id", 3 },
		// The last one of a repeated key counts, and its line.
		{ "", "a=1\nb=2\n\na=x\nc=3\n", counts, "[a]", 4 },
		{ "", "; One object\n\nlabel=axe\nid=x\n", object, "id", 3 },
		{ "", "; One object\n\n[0]\nlabel=axe\nid=x\n", object, "id", 3 },
		// A list is no object: the line where it starts.
		{ "", "\n[0]\nid=1\n[1]\nid=2\n", object, "", 2 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.text);
		TestFailedSaves::store_text(path, c.text);
		const Ref<INIOptions> options = _named(c.name);
		const Ref<DataResult> direct = INIDeserializer::try_deserialize_from_file_into(path, c.target, options);
		CHECK(direct->get_error() == ERR_INVALID_DATA);
		CHECK(direct->get_error_line() == c.line);
		CHECK(direct->get_error_variable() == c.variable);
		CHECK(INIDeserializer::try_deserialize_into(c.text, c.target, options)->get_error_line() == c.line);
		if (c.target.get_type() != Variant::OBJECT) {
			CHECK(INIDeserializer::try_deserialize(c.text, c.target, options)->get_error_line() == c.line);
		}
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, c.target, options);
			REQUIRE(_wait(load));
			ERR_PRINT_ON;
			CHECK(load->get_error() == ERR_INVALID_DATA);
			CHECK(load->get_result()->get_error_line() == c.line);
			CHECK(load->get_result()->get_error_variable() == c.variable);
		}
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][INI] REQ-19: a wrong value leaves the target as it was, in a request and in a direct load") {
	_register_item();
	const String path = TestUtils::get_temp_path("record_kept.ini");
	Ref<INITestItem> item;
	item.instantiate();
	item->set_id(1);
	Array items(Array(), Variant::OBJECT, "INITestItem", Variant());
	items.push_back(item);
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "INITestItem", Variant());
	dictionary["old"] = item;
	const Pair<const char *, Variant> cases[] = {
		{ "[0]\nid=5\n[1]\nid=x\n", items },
		{ "[new]\nid=5\n[old]\nid=x\n", dictionary },
		{ "id=5\nlabel=axe\nposition=abc\n", item },
	};
	const auto check_kept = [&]() {
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));
		REQUIRE(dictionary.size() == 1);
		CHECK(dictionary["old"] == Variant(item));
		CHECK(item->get_id() == 1);
		CHECK(item->get_label() == "torch");
	};
	for (const Pair<const char *, Variant> &c : cases) {
		CAPTURE(c.first);
		TestFailedSaves::store_text(path, c.first);
		CHECK(INIDeserializer::try_deserialize_from_file_into(path, c.second)->get_error() == ERR_INVALID_DATA);
		check_kept();
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			const Ref<INIOptions> options = _named(String());
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, c.second, options);
			REQUIRE(_wait(load));
			ERR_PRINT_ON;
			CHECK(load->get_error() == ERR_INVALID_DATA);
			check_kept();
		}
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][INI] Request: a canceled load or save changes nothing (REQ-18, REQ-20, REQ-43)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_cancel.ini");
	REQUIRE(INISerializer::serialize_to_file(path, _numbered_records(20000)) == OK);
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	_set_request_mode(0); // Without threads a frame does a part of the work: the cancel comes in the middle.
	Array list = { 7 };
	Dictionary dictionary = { { "old", 7 } };
	Ref<INITestItem> object;
	object.instantiate();
	for (const Variant &target : { Variant(list), Variant(dictionary), Variant(object) }) {
		const Ref<LoadRequest> load = INIDeserializer::request_deserialize_from_file_into(path, target);
		for (int frame = 0; frame < 20000 && target.get_type() == Variant::ARRAY && load->get_completed_count() == 0; frame++) {
			_frame();
		}
		REQUIRE(load->is_running());
		load->cancel();
		for (int frame = 0; frame < 10; frame++) {
			_frame();
		}
		CHECK(load->get_state() == LoadRequest::STATE_CANCELED);
	}
	CHECK(list == Array({ 7 }));
	CHECK(dictionary.size() == 1);
	CHECK(dictionary.has("old"));
	CHECK(object->get_id() == 0);

	const Ref<LoadRequest> save = INISerializer::request_serialize_to_file(path, _numbered_records(30000));
	for (int frame = 0; frame < 20000 && save->get_completed_count() == 0; frame++) {
		_frame();
	}
	REQUIRE(save->is_running());
	CHECK(FileAccess::exists(path + ".tmp"));
	save->cancel();
	for (int frame = 0; frame < 10; frame++) {
		_frame();
	}
	CHECK(save->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(FileAccess::get_file_as_bytes(path) == bytes);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][INI] Request: a save that fails keeps the old file and says what failed (REQ-21)") {
	const String path = TestUtils::get_temp_path("request_failed.ini");
	for (int mode = 0; mode < 2 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		// A folder cannot be replaced by a file.
		REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
		ERR_PRINT_OFF;
		const Ref<LoadRequest> blocked = INISerializer::request_serialize_to_file(path, _numbered_records(3));
		REQUIRE(_wait(blocked));
		ERR_PRINT_ON;
		CHECK(blocked->get_state() == LoadRequest::STATE_FAILED);
		CHECK(blocked->get_result()->get_error_message().contains(path));
		CHECK(DirAccess::exists(path));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		DirAccess::remove_absolute(path);
	}
	_set_request_mode(1);
}

TEST_CASE("[SceneTree][INI] Request: a direct save of the same file is busy, the request ends as normal (REQ-48)") {
	const String path = TestUtils::get_temp_path("request_busy.ini");
	_set_request_mode(0);
	const Ref<LoadRequest> save = INISerializer::request_serialize_to_file(path, _numbered_records(3));
	ERR_PRINT_OFF;
	CHECK(INISerializer::serialize_to_file(path, _numbered_records(1)) == ERR_BUSY);
	ERR_PRINT_ON;
	const Ref<DataResult> busy = INISerializer::try_serialize_to_file(path, _numbered_records(1));
	CHECK(busy->get_error() == ERR_BUSY);
	CHECK(busy->get_error_message().contains(path));
	const Ref<INIWriter> writer = INIWriter::open(path);
	CHECK(writer->write_record(Dictionary{ { "id", 9 } }) == ERR_BUSY);
	CHECK(writer->close() == ERR_BUSY);
	REQUIRE(_wait(save));
	CHECK(save->is_finished());
	CHECK(Array(INIDeserializer::deserialize_from_file(path, Variant::ARRAY)).size() == 3);
	CHECK(INISerializer::serialize_to_file(path, _numbered_records(1)) == OK);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[INI] Text with one record is one object with a type and plain dictionaries without (REQ-38, REQ-39)") {
	_register_item();
	for (const String &text : { String("id=7\nlabel=axe\n"), String("[0]\nid=7\nlabel=axe\n") }) {
		CAPTURE(text);
		const Ref<INITestItem> item = INIDeserializer::deserialize(text, "INITestItem");
		REQUIRE(item.is_valid());
		CHECK(item->get_id() == 7);
		CHECK(item->get_label() == "axe");
		Ref<INITestItem> target;
		target.instantiate();
		CHECK(INIDeserializer::deserialize_into(text, target) == OK);
		CHECK(target->get_id() == 7);

		const Variant plain = INIDeserializer::deserialize(text, Variant());
		const Variant record = plain.get_type() == Variant::ARRAY ? Array(plain)[0] : plain;
		REQUIRE(record.get_type() == Variant::DICTIONARY);
		CHECK(Dictionary(record)["id"] == "7");
	}
}

TEST_CASE("[SceneTree][INI] Request: nodes of a load that is canceled or fails are freed (REQ-18, REQ-19)") {
	const String path = TestUtils::get_temp_path("request_nodes.ini");
	String records = "";
	for (int idx = 0; idx < 20000; idx++) {
		records += vformat("[%d]\nprocess_priority=1\n", idx);
	}
	const Dictionary by_name(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "Node", Variant());
	_set_request_mode(0); // The first frames do a part of the work, for certain.
	int before = 0;
	for (int round = 0; round < 2; round++) { // The first round fills the caches.
		before = ObjectDB::get_object_count();
		TypedArray<Node> nodes;
		TestFailedSaves::store_text(path, records);
		Ref<LoadRequest> request = INIDeserializer::request_deserialize_from_file_into(path, nodes);
		request->set_frame_budget_msec(1);
		for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
			_frame();
		}
		CHECK(request->is_running());
		CHECK(request->get_completed_count() > 0);
		request->cancel();
		_frame();

		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, records + "[x]\nprocess_priority=x\n");
		request = INIDeserializer::request_deserialize_from_file_into(path, nodes);
		CHECK(_wait(request));
		CHECK(request->get_error() == ERR_INVALID_DATA);
		TestFailedSaves::store_text(path, "[a]\nprocess_priority=1\n[b]\nprocess_priority=x\n");
		request = INIDeserializer::request_deserialize_from_file_into(path, by_name);
		CHECK(_wait(request));
		CHECK(request->get_error() == ERR_INVALID_DATA);
		ERR_PRINT_ON;
		request.unref();
		_frame();
		CHECK(nodes.is_empty());
		CHECK(by_name.is_empty());
	}
	CHECK(ObjectDB::get_object_count() == before);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

} // namespace TestINI
