/**************************************************************************/
/*  test_toml_module.h                                                    */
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

#include "../toml_options.h"
#include "../toml_reader.h"
#include "../toml_serializer.h"
#include "../toml_writer.h"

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

namespace TestTOMLModule {

// A resource with an int, a String, a value with parts and a list: one object of a typed array.
class TOMLTestItem : public Resource {
	GDCLASS(TOMLTestItem, Resource);

	int64_t id = 0;
	String label = "torch";
	Vector2 position;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "id"), &TOMLTestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &TOMLTestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_label", "label"), &TOMLTestItem::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &TOMLTestItem::get_label);
		ClassDB::bind_method(D_METHOD("set_position", "position"), &TOMLTestItem::set_position);
		ClassDB::bind_method(D_METHOD("get_position"), &TOMLTestItem::get_position);
		ClassDB::bind_method(D_METHOD("set_tags", "tags"), &TOMLTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &TOMLTestItem::get_tags);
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
	if (!ClassDB::class_exists("TOMLTestItem")) {
		GDREGISTER_CLASS(TOMLTestItem);
	}
}

static Ref<TOMLOptions> _named(const String &p_name) {
	Ref<TOMLOptions> options;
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

TEST_CASE("[TOML] A list of records is [[records]] tables, a nested object a sub-table, no type marker") {
	Dictionary first;
	first["id"] = "first_blood";
	first["tags"] = Array({ "melee", "metal" });
	Dictionary reward;
	reward["gold"] = 50;
	first["reward"] = reward;
	Array records;
	records.push_back(first);
	records.push_back(_record("survivor", 1));
	const String text = TOMLSerializer::serialize(records);
	CHECK(text == "[[records]]\nid = \"first_blood\"\ntags = [\"melee\", \"metal\"]\n\n[records.reward]\ngold = 50\n\n[[records]]\nid = \"survivor\"\nvalue = 1\n");
	CHECK(!text.contains("$type"));
	const Array back = TOMLDeserializer::deserialize(text, Variant());
	REQUIRE(back.size() == 2);
	CHECK(Dictionary(back[0]).get("tags", Variant()) == Variant(Array({ "melee", "metal" })));
	CHECK(Dictionary(Dictionary(back[0])["reward"])["gold"] == Variant(50));
	CHECK(Dictionary(back[1])["value"] == Variant(1));
}

TEST_CASE("[TOML] One record alone is the top of the file, with a name it is under its table") {
	Dictionary position;
	position["x"] = 4;
	position["y"] = 2;
	Dictionary value;
	value["name"] = "Ada";
	value["position"] = position;
	CHECK(TOMLSerializer::serialize(value) == "name = \"Ada\"\n\n[position]\nx = 4\ny = 2\n");
	CHECK(TOMLSerializer::serialize(value, _named("profile")) == "[profile]\nname = \"Ada\"\n\n[profile.position]\nx = 4\ny = 2\n");
	const Dictionary back = TOMLDeserializer::deserialize("[profile]\nname = \"Ada\"\n", Variant(), _named("profile"));
	CHECK(back["name"] == "Ada");
	const Dictionary top = TOMLDeserializer::deserialize("name = \"Ada\"\n", Variant());
	CHECK(top["name"] == "Ada");
}

TEST_CASE("[TOML] The name of a list: options.name, else the file name, else records") {
	Array records;
	records.push_back(_record("a", 1));
	CHECK(TOMLSerializer::serialize(records).begins_with("[[records]]"));
	CHECK(TOMLSerializer::serialize(records, _named("items")).begins_with("[[items]]"));
	CHECK(TOMLSerializer::serialize(records, _named("my items")).begins_with("[[\"my items\"]]"));
	const String path = TestUtils::get_temp_path("test_toml_fallback.toml");
	REQUIRE(TOMLSerializer::serialize_to_file(path, records) == OK);
	CHECK(FileAccess::get_file_as_string(path).begins_with("[[test_toml_fallback]]"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TOML] Values: numbers, quoting, null, empty values and inline lists") {
	Dictionary value;
	value["a"] = 3.5;
	value["b"] = 128.0;
	value["c"] = Math::INF;
	value["d"] = -Math::INF;
	value["e"] = "say \"hi\"\n";
	value["f"] = Variant();
	value["g"] = Array();
	value["h"] = "";
	CHECK(TOMLSerializer::serialize(value) == "a = 3.5\nb = 128.0\nc = inf\nd = -inf\ne = \"say \\\"hi\\\"\\n\"\ng = []\nh = \"\"\n");

	Dictionary x1;
	x1["x"] = 1;
	Dictionary x2;
	x2["x"] = 2;
	Array row1;
	row1.push_back(x1);
	row1.push_back(x2);
	Array grid;
	grid.push_back(row1);
	Dictionary holder;
	holder["grid"] = grid;
	CHECK(TOMLSerializer::serialize(holder) == "grid = [[{ x = 1 }, { x = 2 }]]\n");

	Array with_null;
	with_null.push_back(1);
	with_null.push_back(Variant());
	Dictionary bad;
	bad["list"] = with_null;
	const Ref<DataResult> result = TOMLSerializer::try_serialize(bad);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_message().contains("list[1]"));

	CHECK(TOMLSerializer::serialize(Array(), _named("items")) == "items = []\n");
	CHECK(TOMLSerializer::serialize(Array()).is_empty());
}

TEST_CASE("[TOML] The blank line between tables is an option") {
	Array records;
	records.push_back(_record("a", 1));
	records.push_back(_record("b", 2));
	Ref<TOMLOptions> options;
	options.instantiate();
	options->set_blank_line(false);
	CHECK(TOMLSerializer::serialize(records, options) == "[[records]]\nid = \"a\"\nvalue = 1\n[[records]]\nid = \"b\"\nvalue = 2\n");
}

TEST_CASE("[TOML] TOML 1.0 forms are read: dates as text, inline tables, number forms, comments, a byte order mark") {
	const String text = String::chr(0xFEFF) + "# comment\nwhen = 2026-12-11\nclock = 07:32:00\npos = { x = 1, y = 2 } # note\nbig = 1_000\nhex = 0xFF\nflag = true\nratio = +inf\n";
	const Dictionary data = TOMLDeserializer::deserialize(text, Variant());
	CHECK(data["when"] == "2026-12-11");
	CHECK(data["clock"] == "07:32:00");
	CHECK(Dictionary(data["pos"])["y"] == Variant(2));
	CHECK(data["big"] == Variant(1000));
	CHECK(data["hex"] == Variant(255));
	CHECK(data["flag"] == Variant(true));
	CHECK(Math::is_inf(double(data["ratio"])));
	const Array none = TOMLDeserializer::deserialize("# only a comment\n", Variant());
	CHECK(none.is_empty());
}

TEST_CASE("[TOML] A name takes exactly its entry, tables of other names are skipped") {
	const String text = "[[other]]\nid = \"x\"\n\n[[items]]\nid = \"a\"\n\n[[items]]\nid = \"b\"\n";
	const Array items = TOMLDeserializer::deserialize(text, Variant(), _named("items"));
	CHECK(items.size() == 2);
	const Ref<DataResult> missing = TOMLDeserializer::try_deserialize(text, Variant(), _named("quests"));
	CHECK(missing->get_error() == ERR_DOES_NOT_EXIST);
	const Array empty = TOMLDeserializer::deserialize("items = []\n", Variant(), _named("items"));
	CHECK(empty.is_empty());
}

TEST_CASE("[TOML] Errors carry their line and column") {
	const Ref<DataResult> broken = TOMLDeserializer::try_deserialize("id = 1\nno equal sign\n", Variant());
	CHECK(broken->get_error() == ERR_PARSE_ERROR);
	CHECK(broken->get_error_line() == 2);
	CHECK(broken->get_value().get_type() == Variant::NIL);
	CHECK(TOMLDeserializer::try_deserialize("a = 1\na = 2\n", Variant())->get_error() == ERR_PARSE_ERROR);
	CHECK(!TOMLDeserializer::try_deserialize("n = 9223372036854775808\n", Variant())->is_ok());
}

TEST_CASE("[TOML] Typed objects round-trip without a type marker, parts and lists included") {
	_register_item();
	Array items;
	for (int i = 0; i < 2; i++) {
		Ref<TOMLTestItem> item;
		item.instantiate();
		item->set_id(i + 1);
		item->set_position(Vector2(4, 2));
		item->set_tags(PackedStringArray({ "melee", "metal" }));
		items.push_back(item);
	}
	const String text = TOMLSerializer::serialize(items);
	CHECK(text.contains("[[records]]"));
	CHECK(text.contains("[records.position]"));
	CHECK(!text.contains("$type"));
	CHECK(!text.contains("$script"));
	Array target;
	target.set_typed(Variant::OBJECT, "TOMLTestItem", Variant());
	REQUIRE(TOMLDeserializer::deserialize_into(text, target) == OK);
	REQUIRE(target.size() == 2);
	Ref<TOMLTestItem> second = target[1];
	CHECK(second->get_id() == 2);
	CHECK(second->get_label() == "torch");
	CHECK(second->get_position() == Vector2(4, 2));
	CHECK(second->get_tags() == PackedStringArray({ "melee", "metal" }));
}

TEST_CASE("[TOML] A write goes through a temp file; a named write copies the other entries and replaces its own") {
	const String path = TestUtils::get_temp_path("test_toml_named.toml");
	Dictionary a;
	a["a"] = 1;
	Dictionary b;
	b["b"] = 2;
	REQUIRE(TOMLSerializer::serialize_to_file(path, a, _named("first")) == OK);
	REQUIRE(TOMLSerializer::serialize_to_file(path, b, _named("second")) == OK);
	a["a"] = 5;
	REQUIRE(TOMLSerializer::serialize_to_file(path, a, _named("first")) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "[first]\na = 5\n\n[second]\nb = 2\n");
	CHECK(!FileAccess::exists(path + ".tmp"));

	// Comments of the other entries stay; an entry as a top key is dropped and the new one is appended.
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string("# keep me\nfirst = [1, 2]\n\n# other\n[second]\nb = 2\n");
	file.unref();
	REQUIRE(TOMLSerializer::serialize_to_file(path, a, _named("first")) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "# keep me\n\n# other\n[second]\nb = 2\n\n[first]\na = 5\n");

	// An invalid old file stays as it was.
	file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string("not = = valid\n");
	file.unref();
	CHECK(TOMLSerializer::try_serialize_to_file(path, a, _named("first"))->get_error() == ERR_INVALID_DATA);
	CHECK(FileAccess::get_file_as_string(path) == "not = = valid\n");
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TOML] The reader returns records one at a time and reports a missing file") {
	const String path = TestUtils::get_temp_path("test_toml_reader.toml");
	Array list;
	for (int i = 0; i < 5; i++) {
		list.push_back(_record("r" + itos(i), i));
	}
	REQUIRE(TOMLSerializer::serialize_to_file(path, list) == OK);
	Ref<TOMLReader> reader = TOMLReader::open(path);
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

	Ref<TOMLReader> missing = TOMLReader::open(TestUtils::get_temp_path("test_toml_missing.toml"));
	CHECK(!missing->is_open());
	CHECK(missing->get_result()->get_error() != OK);
	CHECK(missing->read_record().get_type() == Variant::NIL);
}

TEST_CASE("[TOML] A file call writes and reads the layout file of typed objects") {
	_register_item();
	const String path = TestUtils::get_temp_path("test_toml_layout.toml");
	Array items;
	Ref<TOMLTestItem> item;
	item.instantiate();
	item->set_id(7);
	items.push_back(item);
	REQUIRE(TOMLSerializer::serialize_to_file(path, items) == OK);
	const String layout_path = TOMLSerializer::get_layout_path(path, String());
	CHECK(layout_path.ends_with("test_toml_layout_data_layout.toml"));
	REQUIRE(FileAccess::exists(layout_path));
	CHECK(!FileAccess::get_file_as_string(layout_path).contains("value_type"));
	const Array records = TOMLDeserializer::deserialize_from_file(path, Variant());
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["id"] == Variant(7));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[TOML] The options keep their defaults and the try_ calls return the error") {
	Ref<TOMLOptions> options;
	options.instantiate();
	CHECK(options->get_entry_name().is_empty());
	CHECK(options->is_blank_line());
	CHECK(options->get_layout().is_null());
	CHECK(!options->is_build_on_worker());
	CHECK(options->get_mapping().is_valid());
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());
	CHECK(TOMLOptions::create_from_project_settings()->is_blank_line());
	CHECK(!TOMLSerializer::try_serialize_to_file("res://does_not_exist_dir/x.toml", Array())->is_ok());
}

// ---- The reader paths that read a bare key, a string run and a number straight from the text (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[TOMLReader] Records of a file over 64 KiB read as written") {
	const String path = TestUtils::get_temp_path("test_toml_big.toml");
	for (int offset = 0; offset < 48; offset++) {
		String text = "# " + String("x").repeat(offset) + "\n";
		Array expected;
		for (int i = 0; i < 600; i++) {
			text += vformat("[[Items]]\r\nid = %d\r\nname = \"Item %d\"\r\nprice = %d.25\r\non = true\r\nnote = \"a\\tb \\\"q\\\" %s\"\r\nlit = 'c:\\dir %d'\r\nneg = -%d\r\n\r\n", i, i, i, String::chr(0xE4), i, i);
			Dictionary record;
			record["id"] = i;
			record["name"] = vformat("Item %d", i);
			record["price"] = i + 0.25;
			record["on"] = true;
			record["note"] = vformat("a\tb \"q\" %s", String::chr(0xE4));
			record["lit"] = vformat("c:\\dir %d", i);
			record["neg"] = -i;
			expected.push_back(record);
		}
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<TOMLReader> reader = TOMLReader::open(path);
		const Array records = reader->read_records(1000);
		REQUIRE(records.size() == 600);
		CHECK(records == expected);
		CHECK(reader->get_result()->is_ok());
		CHECK(reader->get_line() == text.count("\n") + 1);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TOMLReader] An error behind 64 KiB of a file keeps its line and column") {
	const String path = TestUtils::get_temp_path("test_toml_big_error.toml");
	for (int offset = 0; offset < 8; offset++) {
		String text = "# " + String("x").repeat(offset) + "\n";
		int lines = 1;
		for (int i = 0; i < 3000; i++) {
			text += vformat("[[Items]]\nid = %d\nname = \"Item %d\"\n", i, i);
			lines += 3;
		}
		const String bad = "k = \"" + String::chr(0xE4) + "\" @";
		text += bad + "\n";
		lines++;
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<TOMLReader> reader = TOMLReader::open(path);
		const Ref<DataResult> result = reader->get_result();
		CHECK(result->get_error() == ERR_PARSE_ERROR);
		CHECK(result->get_error_line() == lines);
		CHECK(result->get_error_column() == bad.find("@") + 1);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TOMLReader] Repeated keys, escapes, comments and odd numbers") {
	Ref<TOMLReader> twice = TOMLReader::open_text("a = 1\nb = 2\na = 3\n");
	CHECK(twice->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(twice->get_result()->get_error_line() == 3);
	CHECK(twice->get_line() == 3);

	Ref<TOMLReader> reader = TOMLReader::open_text("a = 0\nb = -7\nc = 1.5e3\nd = 0x1F\ne = 1_000\nf = \"\\u00e4\\n\"\ng = ''\nh = \"\"\n# done\n");
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	const Dictionary r = records[0];
	CHECK(r["a"] == Variant(0));
	CHECK(r["b"] == Variant(-7));
	CHECK(r["c"] == Variant(1500.0));
	CHECK(r["d"] == Variant(31));
	CHECK(r["e"] == Variant(1000));
	CHECK(r["f"] == String::chr(0xE4) + "\n");
	CHECK(r["g"] == "");
	CHECK(r["h"] == "");
	CHECK(reader->get_line() == 10);

	const char *bad[] = { "a = 01\n", "a = 1.\n", "a = 1__0\n", "a = \"x\ny\"\n", "a = trxe\n", "a = 99999999999999999999\n" };
	for (const char *text : bad) {
		Ref<TOMLReader> broken = TOMLReader::open_text(text);
		CHECK_MESSAGE(broken->get_result()->get_error() == ERR_PARSE_ERROR, text);
	}
}

TEST_CASE("[TOMLReader] Invalid UTF-8 in a file reads like Godot reads it") {
	const String path = TestUtils::get_temp_path("test_toml_utf8.toml");
	const char bytes[] = "v = \"x\xFF\xC3y\"\nw = \"calf\xC3\xA9\"\n";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<TOMLReader> reader = TOMLReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("x\xFF\xC3y"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[TOMLReader] Records with more keys than the key cache holds") {
	String text;
	for (int row = 0; row < 3; row++) {
		text += "[[items]]\n";
		for (int i = 0; i < 1000; i++) {
			text += vformat("key%d = %d\n", i, i + row);
		}
	}
	Ref<TOMLReader> reader = TOMLReader::open_text(text);
	const Array records = reader->read_records(10);
	REQUIRE(records.size() == 3);
	for (int row = 0; row < 3; row++) {
		const Dictionary record = records[row];
		REQUIRE(record.size() == 1000);
		CHECK(String(record["key999"]) == itos(999 + row));
		CHECK(String(record["key0"]) == itos(row));
	}
}

TEST_CASE("[TOML] A save that fails leaves the old file as it was") {
	TestFailedSaves::check_failed_writer("failed_save.toml", Dictionary{ { "id", 1 }, { "name", "sword" } }, [](const String &p_path) {
		return TOMLWriter::open(p_path);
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

TEST_CASE("[SceneTree][TOML] Request: 100,000 records are saved and loaded in order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const String path = TestUtils::get_temp_path("request_many.toml");
	_set_request_mode(0);
	const Ref<LoadRequest> save = TOMLSerializer::request_serialize_to_file(path, _numbered_records(100000));
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	CHECK(_count_progress(save) > 1);
	REQUIRE(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, target);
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

TEST_CASE("[SceneTree][TOML] Request: the same files and objects as a direct call, with the values of the call (REQ-23)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_items.toml");
	const String layout_path = TOMLSerializer::get_layout_path(path, String());
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Array items;
		for (int idx = 0; idx < 5; idx++) {
			Ref<TOMLTestItem> item;
			item.instantiate();
			item->set_id(idx + 1);
			item->set_position(Vector2(idx, 2.5));
			item->set_tags({ "a,b", "c" });
			items.push_back(item);
		}
		REQUIRE(TOMLSerializer::serialize_to_file(path, items) == OK);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
		const Vector<uint8_t> layout_bytes = FileAccess::get_file_as_bytes(layout_path);
		REQUIRE_FALSE(bytes.is_empty());
		REQUIRE_FALSE(layout_bytes.is_empty());
		DirAccess::remove_absolute(path);
		DirAccess::remove_absolute(layout_path);

		const Ref<LoadRequest> save = TOMLSerializer::request_serialize_to_file(path, items);
		CHECK(save->is_running());
		Ref<TOMLTestItem>(items[0])->set_id(99);
		items.clear();
		REQUIRE(_wait(save));
		CHECK(save->is_finished());
		CHECK(FileAccess::get_file_as_bytes(path) == bytes);
		CHECK(FileAccess::get_file_as_bytes(layout_path) == layout_bytes);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		CHECK_FALSE(FileAccess::exists(layout_path + ".tmp"));

		Ref<TOMLOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		Array target(Array(), Variant::OBJECT, "TOMLTestItem", Variant());
		const Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, target, options);
		CHECK(target.is_empty());
		REQUIRE(_wait(load));
		CHECK(load->is_finished());
		REQUIRE(target.size() == 5);
		for (int idx = 0; idx < 5; idx++) {
			const Ref<TOMLTestItem> item = target[idx];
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

TEST_CASE("[SceneTree][TOML] Request: loads into a typed dictionary and into one object, the warnings count all records") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_targets.toml");
	Dictionary entries(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "TOMLTestItem", Variant());
	const Dictionary prototype = entries.duplicate();
	for (int idx = 0; idx < 3; idx++) {
		Ref<TOMLTestItem> item;
		item.instantiate();
		item->set_id(idx + 1);
		entries["entry" + itos(idx)] = item;
	}
	REQUIRE(TOMLSerializer::serialize_to_file(path, entries) == OK);
	Dictionary target = prototype.duplicate();
	target["old"] = entries["entry0"];
	Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, target);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	REQUIRE(target.size() == 3);
	for (int idx = 0; idx < 3; idx++) {
		CHECK(String(target.get_key_at_index(idx)) == "entry" + itos(idx));
		const Ref<TOMLTestItem> item = target.get_value_at_index(idx);
		REQUIRE(item.is_valid());
		CHECK(item->get_id() == idx + 1);
	}

	REQUIRE(TOMLSerializer::serialize_to_file(path, entries["entry2"]) == OK);
	Ref<TOMLTestItem> object;
	object.instantiate();
	load = TOMLDeserializer::request_deserialize_from_file_into(path, object);
	REQUIRE(_wait(load));
	CHECK(load->is_finished());
	CHECK(object->get_id() == 3);

	TestFailedSaves::store_text(path, "[[items]]\nid = 1\n[[items]]\nid = 2\n[[items]]\nid = 3\n");
	const Array items(Array(), Variant::OBJECT, "TOMLTestItem", Variant());
	const Ref<DataResult> direct = TOMLDeserializer::try_deserialize_from_file_into(path, items.duplicate());
	load = TOMLDeserializer::request_deserialize_from_file_into(path, items);
	REQUIRE(_wait(load));
	CHECK(items.size() == 3);
	const PackedStringArray warnings = load->get_result()->get_warnings();
	CHECK(warnings.has("variable \"label\" missing in 3 records"));
	CHECK(warnings == direct->get_warnings());
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(TOMLSerializer::get_layout_path(path, String()));
}

TEST_CASE("[SceneTree][TOML] Request: a load that fails keeps the target and names the line or the variable (REQ-19, REQ-28, REQ-43)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_broken.toml");
	for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		Ref<TOMLOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, "id = 1\nno equal sign\n");
		Array target = { 7 };
		Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_PARSE_ERROR);
		CHECK(load->get_result()->get_error_line() == 2);
		CHECK(target == Array({ 7 }));

		load = TOMLDeserializer::request_deserialize_from_file_into(path + ".missing", target, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_FILE_NOT_FOUND);
		CHECK(load->get_result()->get_error_message().contains(path + ".missing"));
		CHECK(target == Array({ 7 }));

		// The second record does not fit.
		TestFailedSaves::store_text(path, "[[items]]\nid = 1\n[[items]]\nid = \"x\"\n");
		Array items(Array(), Variant::OBJECT, "TOMLTestItem", Variant());
		Ref<TOMLTestItem> item;
		item.instantiate();
		items.push_back(item);
		load = TOMLDeserializer::request_deserialize_from_file_into(path, items, options);
		REQUIRE(_wait(load));
		CHECK(load->get_error() == ERR_INVALID_DATA);
		CHECK(load->get_result()->get_error_variable() == "[1].id");
		REQUIRE(items.size() == 1);
		CHECK(items[0] == Variant(item));

		// The third variable of the object does not fit, the first two do.
		TestFailedSaves::store_text(path, "id = 5\nlabel = \"axe\"\nposition = \"abc\"\n");
		item->set_id(1);
		load = TOMLDeserializer::request_deserialize_from_file_into(path, item, options);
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

TEST_CASE("[SceneTree][TOML] REQ-28: a wrong value fails with the line of its record, in a request and in a direct load") {
	_register_item();
	const String path = TestUtils::get_temp_path("record_lines.toml");
	const Array items(Array(), Variant::OBJECT, "TOMLTestItem", Variant());
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "TOMLTestItem", Variant());
	Ref<TOMLTestItem> object;
	object.instantiate();
	struct Case {
		const char *name; // The entry, or empty.
		const char *text;
		Variant target;
		const char *variable;
		int line;
	};
	const Case cases[] = {
		{ "", "# Items\n[[items]]\nid = 1\n\n[[items]]\nlabel = \"\"\"\nb\n\"\"\"\nid = \"x\"\n[items.sub]\na = 1\n[[items]]\nid = 3\n", items, "[1].id", 5 },
		{ "items", "version = 2\nother = [1, 2]\nitems = [\n  { id = 1 },\n  # Here\n  { id = \"x\" },\n]\nlast = [1]\n", items, "[1].id", 6 },
		{ "items", "[[old]]\nid = 1\n[[items]]\nid = 1\n[[old]]\nid = 2\n\n[[items]]\nid = \"x\"\n", items, "[1].id", 8 },
		{ "numbers", "numbers = [1,\n  2,\n  \"x\"]\n", numbers, "[2]", 3 },
		{ "", "[a]\nid = 1\n\n[\"b.c\"]\nlabel = \"b\"\nid = \"x\"\n", dictionary, "[b.c].id", 4 },
		{ "", "a.id = 1\na.label = \"a\"\nb.label = \"b\"\nb.id = \"x\"\n", dictionary, "[b].id", 3 },
		{ "shop", "first = 1\n[shop.a]\nid = 1\n[shop.b]\nid = \"x\"\n", dictionary, "[b].id", 4 },
		{ "shop", "[shop]\na = { id = 1 }\n\nb = { id = \"x\" }\n", dictionary, "[b].id", 4 },
		{ "", "# One object\n\nlabel = \"axe\"\nid = \"x\"\n", object, "id", 3 },
		{ "hero", "first = 1\n[hero]\nlabel = \"axe\"\nid = \"x\"\n", object, "id", 2 },
		// A list is no object: the line where it starts.
		{ "", "\n[[items]]\nid = 1\n[[items]]\nid = 2\n", object, "", 2 },
	};
	for (const Case &c : cases) {
		CAPTURE(c.text);
		TestFailedSaves::store_text(path, c.text);
		const Ref<TOMLOptions> options = _named(c.name);
		const Ref<DataResult> direct = TOMLDeserializer::try_deserialize_from_file_into(path, c.target, options);
		CHECK(direct->get_error() == ERR_INVALID_DATA);
		CHECK(direct->get_error_line() == c.line);
		CHECK(direct->get_error_variable() == c.variable);
		CHECK(TOMLDeserializer::try_deserialize_into(c.text, c.target, options)->get_error_line() == c.line);
		if (c.target.get_type() != Variant::OBJECT) {
			CHECK(TOMLDeserializer::try_deserialize(c.text, c.target, options)->get_error_line() == c.line);
		}
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, c.target, options);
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

TEST_CASE("[SceneTree][TOML] REQ-19: a wrong value leaves the target as it was, in a request and in a direct load") {
	_register_item();
	const String path = TestUtils::get_temp_path("record_kept.toml");
	Ref<TOMLTestItem> item;
	item.instantiate();
	item->set_id(1);
	Array items(Array(), Variant::OBJECT, "TOMLTestItem", Variant());
	items.push_back(item);
	Dictionary dictionary;
	dictionary.set_typed(Variant::STRING, StringName(), Variant(), Variant::OBJECT, "TOMLTestItem", Variant());
	dictionary["old"] = item;
	const Pair<const char *, Variant> cases[] = {
		{ "[[items]]\nid = 5\n[[items]]\nid = \"x\"\n", items },
		{ "[new]\nid = 5\n[old]\nid = \"x\"\n", dictionary },
		{ "id = 5\nlabel = \"axe\"\nposition = \"abc\"\n", item },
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
		CHECK(TOMLDeserializer::try_deserialize_from_file_into(path, c.second)->get_error() == ERR_INVALID_DATA);
		check_kept();
		for (int mode = 0; mode < 3 && _set_request_mode(mode); mode++) {
			CAPTURE(mode);
			const Ref<TOMLOptions> options = _named(String());
			options->set_build_on_worker(mode == 2);
			ERR_PRINT_OFF;
			const Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, c.second, options);
			REQUIRE(_wait(load));
			ERR_PRINT_ON;
			CHECK(load->get_error() == ERR_INVALID_DATA);
			check_kept();
		}
	}
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][TOML] Request: a canceled load or save changes nothing (REQ-18, REQ-20, REQ-43)") {
	_register_item();
	const String path = TestUtils::get_temp_path("request_cancel.toml");
	REQUIRE(TOMLSerializer::serialize_to_file(path, _numbered_records(20000)) == OK);
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	_set_request_mode(0); // Without threads a frame does a part of the work: the cancel comes in the middle.
	Array list = { 7 };
	Dictionary dictionary = { { "old", 7 } };
	Ref<TOMLTestItem> object;
	object.instantiate();
	for (const Variant &target : { Variant(list), Variant(dictionary), Variant(object) }) {
		const Ref<LoadRequest> load = TOMLDeserializer::request_deserialize_from_file_into(path, target);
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

	const Ref<LoadRequest> save = TOMLSerializer::request_serialize_to_file(path, _numbered_records(30000));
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

TEST_CASE("[SceneTree][TOML] Request: a save that fails keeps the old file and says what failed (REQ-21)") {
	const String path = TestUtils::get_temp_path("request_failed.toml");
	for (int mode = 0; mode < 2 && _set_request_mode(mode); mode++) {
		CAPTURE(mode);
		// The second record cannot be written.
		TestFailedSaves::store_text(path, "old");
		Array records = _numbered_records(3);
		Array with_null;
		with_null.push_back(Variant());
		records[1] = Dictionary{ { "list", with_null } };
		ERR_PRINT_OFF;
		const Ref<LoadRequest> halfway = TOMLSerializer::request_serialize_to_file(path, records);
		REQUIRE(_wait(halfway));
		ERR_PRINT_ON;
		CHECK(halfway->get_error() == ERR_INVALID_DATA);
		CHECK(halfway->get_completed_count() < 3);
		CHECK(halfway->get_result()->get_error_message().contains("list[0]"));
		CHECK(TestFailedSaves::has_text(path, "old"));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
		DirAccess::remove_absolute(path);

		// A folder cannot be replaced by a file.
		REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
		ERR_PRINT_OFF;
		const Ref<LoadRequest> blocked = TOMLSerializer::request_serialize_to_file(path, _numbered_records(3));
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

TEST_CASE("[SceneTree][TOML] Request: a direct save of the same file is busy, the request ends as normal (REQ-48)") {
	const String path = TestUtils::get_temp_path("request_busy.toml");
	_set_request_mode(0);
	const Ref<LoadRequest> save = TOMLSerializer::request_serialize_to_file(path, _numbered_records(3));
	ERR_PRINT_OFF;
	CHECK(TOMLSerializer::serialize_to_file(path, _numbered_records(1)) == ERR_BUSY);
	ERR_PRINT_ON;
	const Ref<DataResult> busy = TOMLSerializer::try_serialize_to_file(path, _numbered_records(1));
	CHECK(busy->get_error() == ERR_BUSY);
	CHECK(busy->get_error_message().contains(path));
	const Ref<TOMLWriter> writer = TOMLWriter::open(path);
	CHECK(writer->write_record(Dictionary{ { "id", 9 } }) == ERR_BUSY);
	CHECK(writer->close() == ERR_BUSY);
	REQUIRE(_wait(save));
	CHECK(save->is_finished());
	CHECK(Array(TOMLDeserializer::deserialize_from_file(path, Variant::ARRAY)).size() == 3);
	CHECK(TOMLSerializer::serialize_to_file(path, _numbered_records(1)) == OK);
	_set_request_mode(1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][TOML] Request: nodes of a load that is canceled or fails are freed (REQ-18, REQ-19)") {
	const String path = TestUtils::get_temp_path("request_nodes.toml");
	String records = "";
	for (int idx = 0; idx < 20000; idx++) {
		records += String("[[items]]\nprocess_priority = 1\n");
	}
	const Dictionary by_name(Dictionary(), Variant::STRING, StringName(), Variant(), Variant::OBJECT, "Node", Variant());
	_set_request_mode(0); // The first frames do a part of the work, for certain.
	int before = 0;
	for (int round = 0; round < 2; round++) { // The first round fills the caches.
		before = ObjectDB::get_object_count();
		TypedArray<Node> nodes;
		TestFailedSaves::store_text(path, records);
		Ref<LoadRequest> request = TOMLDeserializer::request_deserialize_from_file_into(path, nodes);
		request->set_frame_budget_msec(1);
		for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
			_frame();
		}
		CHECK(request->is_running());
		CHECK(request->get_completed_count() > 0);
		request->cancel();
		_frame();

		ERR_PRINT_OFF;
		TestFailedSaves::store_text(path, records + "[[items]]\nprocess_priority = \"x\"\n");
		request = TOMLDeserializer::request_deserialize_from_file_into(path, nodes);
		CHECK(_wait(request));
		CHECK(request->get_error() == ERR_INVALID_DATA);
		TestFailedSaves::store_text(path, "[a]\nprocess_priority = 1\n[b]\nprocess_priority = \"x\"\n");
		request = TOMLDeserializer::request_deserialize_from_file_into(path, by_name);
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

} // namespace TestTOMLModule
