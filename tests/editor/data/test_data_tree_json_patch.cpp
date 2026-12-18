/**************************************************************************/
/*  test_data_tree_json_patch.cpp                                         */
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

TEST_FORCE_LINK(test_data_tree_json_patch)

#ifdef TOOLS_ENABLED

#include "core/core_string_names.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"

#include "modules/modules_enabled.gen.h" // For json.

#ifdef MODULE_JSON_ENABLED

namespace TestDataTreeJSONPatch {

// The edits of the Tree dock on a JSON resource: each one goes through the edit_text() of the JSON format and the new text is
// parsed back into the resource (one `changed` per edit, one per batch). A warning of the result is the notice.
struct Adapter {
	Ref<JSON> json;
	Ref<EditorDataFormat> format;
	String notice;
	String pending;
	int batch = 0;

	Error _apply(const Dictionary &p_edit) {
		ERR_FAIL_COND_V(format.is_null(), ERR_UNAVAILABLE);
		const String text = batch > 0 ? pending : json->get_parsed_text();
		const Ref<DataResult> result = format->edit_text(text, p_edit);
		ERR_FAIL_COND_V(result.is_null(), FAILED);
		if (result->get_error() != OK) {
			return result->get_error();
		}
		if (!result->get_warnings().is_empty()) {
			notice = String("\n").join(result->get_warnings());
		}
		const String edited = result->get_value();
		if (edited == text) {
			return OK;
		}
		if (batch > 0) {
			pending = edited;
			return OK;
		}
		// The parser takes no byte order mark: the text keeps it.
		const String bom = String::chr(0xFEFF);
		const Error err = EditorDataDocument::set_text_of(json, edited.trim_prefix(bom)); // One `changed`.
		if (err == OK && edited.begins_with(bom)) {
			json->parse(edited, true); // Keeps the text, also when it does not parse.
		}
		return err;
	}
	Error set_value(const PackedStringArray &p_path, const Variant &p_value) { return _apply(EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, p_path, String(), p_value)); }
	Error set_container(const PackedStringArray &p_path, const Variant &p_value) { return set_value(p_path, p_value); }
	Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) { return _apply(EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, p_path, p_key, p_value)); }
	Error remove(const PackedStringArray &p_path) { return _apply(EditorDataFormat::make_edit(EditorDataFormat::ACTION_REMOVE, p_path)); }
	Error rename(const PackedStringArray &p_path, const String &p_key) { return _apply(EditorDataFormat::make_edit(EditorDataFormat::ACTION_RENAME, p_path, p_key)); }
	Error move(const PackedStringArray &p_path, int p_index) { return _apply(EditorDataFormat::make_edit(EditorDataFormat::ACTION_MOVE, p_path, String(), Variant(), p_index)); }
	String get_text_notice() const { return notice; }
	void begin_batch() {
		if (batch++ == 0) {
			pending = json->get_parsed_text();
		}
	}
	void end_batch() {
		if (--batch == 0 && pending != json->get_parsed_text()) {
			EditorDataDocument::set_text_of(json, pending);
		}
	}
};

class ChangeCounter : public RefCounted {
	GDCLASS(ChangeCounter, RefCounted);

protected:
	static void _bind_methods() {}

public:
	int count = 0;
	void on_changed() { count++; }
};

static PackedStringArray path_of(std::initializer_list<String> p_segments) {
	PackedStringArray path;
	for (const String &segment : p_segments) {
		path.push_back(segment);
	}
	return path;
}

// Spelling that the encoder would change: `1.50`, `1e3`, a compact line, a tab indent.
static const char *fixture = "{\n\t\"name\": \"knight\",\n\t\"hp\": 1.50,\n\t\"big\": 1e3,\n\t\"tags\": [\"a\", \"b\"],\n\t\"stats\": {\n\t\t\"atk\": 5,\n\t\t\"def\": 2\n\t},\n\t\"items\": [\n\t\t{\"id\": 1},\n\t\t{\"id\": 2}\n\t]\n}\n";

struct Fixture {
	Ref<JSON> json;
	Adapter adapter;
	Ref<ChangeCounter> counter;

	Fixture(const String &p_text = fixture) {
		json.instantiate();
		REQUIRE(json->parse(p_text, true) == OK);
		adapter.json = json;
		adapter.format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format("JSON") : Ref<EditorDataFormat>();
		REQUIRE(adapter.format.is_valid());
		counter.instantiate();
		json->connect(CoreStringName(changed), callable_mp(counter.ptr(), &ChangeCounter::on_changed));
	}

	String text() const { return json->get_parsed_text(); }
	// The kept text reads as the data (numbers compared by value: the data goes through the text once).
	bool reads_as_data() const {
		Ref<JSON> parsed;
		parsed.instantiate();
		const Variant normalized = JSON::parse_string(JSON::stringify(json->get_data(), "", false, true));
		return parsed->parse(text().trim_prefix(String::chr(0xFEFF))) == OK && JSON::stringify(parsed->get_data(), "", false, true) == JSON::stringify(normalized, "", false, true);
	}
};

TEST_CASE("[EditorDataFormat][JSON][Patch] Set value keeps the rest of the text byte-identical") {
	Fixture f;
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 7) == OK);
	CHECK(f.text() == String(fixture).replace("\"atk\": 5", "\"atk\": 7"));
	CHECK(f.counter->count == 1);
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());

	// Strings, containers (indented like the file), array items, nested paths.
	CHECK(f.adapter.set_value(path_of({ "name" }), "mage \"2\"") == OK);
	CHECK(f.adapter.set_value(path_of({ "tags", "1" }), true) == OK);
	CHECK(f.adapter.set_value(path_of({ "items", "0" }), Dictionary()) == OK);
	Dictionary replacement;
	replacement["id"] = 9;
	CHECK(f.adapter.set_value(path_of({ "stats" }), replacement) == OK);
	CHECK(f.text().contains("\"hp\": 1.50,\n\t\"big\": 1e3,")); // Number spelling stays.
	CHECK(f.text().contains("\"tags\": [\"a\", true]"));
	CHECK(f.text().contains("\"stats\": {\n\t\t\"id\": 9\n\t},"));
	CHECK(f.text().ends_with("{},\n\t\t{\"id\": 2}\n\t]\n}\n"));
	CHECK(f.reads_as_data());
	CHECK(f.counter->count == 5);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] An unchanged value is a no-op") {
	Fixture f;
	CHECK(f.adapter.set_value(path_of({ "hp" }), 1.5) == OK); // `1.50` parses as 1.5.
	CHECK(f.adapter.set_value(path_of({ "big" }), 1000) == OK);
	CHECK(f.adapter.set_value(path_of({ "tags" }), Array({ "a", "b" })) == OK);
	CHECK(f.text() == fixture);
	CHECK(f.counter->count == 0);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Rename keeps order and spacing") {
	Fixture f;
	CHECK(f.adapter.rename(path_of({ "stats", "def" }), "armor") == OK);
	CHECK(f.text() == String(fixture).replace("\"def\"", "\"armor\""));
	CHECK(f.adapter.rename(path_of({ "name" }), "ti\"tle") == OK);
	CHECK(f.text().begins_with("{\n\t\"ti\\\"tle\": \"knight\",\n\t\"hp\""));
	CHECK(f.reads_as_data());
	CHECK(f.counter->count == 2);
	CHECK(f.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Insert copies the style of the last entry") {
	Fixture f;
	CHECK(f.adapter.add_value(path_of({ "stats" }), "hp", 30) == OK);
	CHECK(f.text() == String(fixture).replace("\"def\": 2\n", "\"def\": 2,\n\t\t\"hp\": 30\n"));
	CHECK(f.adapter.add_value(path_of({ "tags" }), String(), "c") == OK);
	CHECK(f.text().contains("\"tags\": [\"a\", \"b\", \"c\"],"));
	Dictionary item;
	item["id"] = 3;
	CHECK(f.adapter.add_value(path_of({ "items" }), String(), item) == OK);
	CHECK(f.text().contains("{\"id\": 2},\n\t\t{\n\t\t\t\"id\": 3\n\t\t}\n\t]\n}\n")); // A new container is encoded in the style of the file.
	CHECK(f.adapter.add_value(PackedStringArray(), "last", Array()) == OK);
	CHECK(f.text().ends_with("\t],\n\t\"last\": []\n}\n"));
	CHECK(f.reads_as_data());
	CHECK(f.counter->count == 4);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Insert into empty containers and compact files") {
	Fixture f("{\n\t\"a\": {},\n\t\"b\": [ ]\n}");
	CHECK(f.adapter.add_value(path_of({ "a" }), "x", 1) == OK);
	CHECK(f.adapter.add_value(path_of({ "b" }), String(), 2) == OK);
	CHECK(f.text() == "{\n\t\"a\": {\n\t\t\"x\": 1\n\t},\n\t\"b\": [\n\t\t2\n\t]\n}");
	CHECK(f.reads_as_data());

	Fixture compact("{\"a\":1, \"b\" : [1,2]}");
	CHECK(compact.adapter.add_value(PackedStringArray(), "c", "x") == OK);
	CHECK(compact.adapter.add_value(path_of({ "b" }), String(), 3) == OK);
	CHECK(compact.text() == "{\"a\":1, \"b\" : [1,2,3], \"c\" : \"x\"}");
	CHECK(compact.reads_as_data());
	CHECK(compact.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Remove first, middle, last and only entries") {
	Fixture f;
	CHECK(f.adapter.remove(path_of({ "name" })) == OK);
	CHECK(f.text() == String(fixture).replace("\t\"name\": \"knight\",\n", ""));
	CHECK(f.adapter.remove(path_of({ "stats", "def" })) == OK);
	CHECK(f.text().contains("\"stats\": {\n\t\t\"atk\": 5\n\t},"));
	CHECK(f.adapter.remove(path_of({ "items", "1" })) == OK);
	CHECK(f.text().ends_with("\"items\": [\n\t\t{\"id\": 1}\n\t]\n}\n"));
	CHECK(f.adapter.remove(path_of({ "tags", "0" })) == OK);
	CHECK(f.text().contains("\"tags\": [\"b\"],"));
	CHECK(f.adapter.remove(path_of({ "tags", "0" })) == OK);
	CHECK(f.text().contains("\"tags\": [],"));
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());
	CHECK(f.counter->count == 5);
	CHECK(f.adapter.remove(path_of({ "missing" })) != OK);
	CHECK(f.counter->count == 5);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Move changes the places of entries only") {
	Fixture f;
	CHECK(f.adapter.move(path_of({ "stats" }), 0) == OK);
	CHECK(f.text().begins_with("{\n\t\"stats\": {\n\t\t\"atk\": 5,\n\t\t\"def\": 2\n\t},\n\t\"name\": \"knight\",\n\t\"hp\": 1.50,"));
	CHECK(f.adapter.move(path_of({ "tags", "0" }), 1) == OK);
	CHECK(f.text().contains("\"tags\": [\"b\", \"a\"]"));
	CHECK(f.adapter.move(path_of({ "stats" }), 4) == OK);
	CHECK(f.text() == String(fixture).replace("\"tags\": [\"a\", \"b\"]", "\"tags\": [\"b\", \"a\"]"));
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Undo is the inverse edit and restores the text") {
	Fixture f;
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 7) == OK);
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 5) == OK);
	CHECK(f.adapter.rename(path_of({ "stats" }), "s") == OK);
	CHECK(f.adapter.rename(path_of({ "s" }), "stats") == OK);
	CHECK(f.adapter.add_value(path_of({ "tags" }), String(), "c") == OK);
	CHECK(f.adapter.remove(path_of({ "tags", "2" })) == OK);
	CHECK(f.text() == fixture);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] CRLF files keep their line endings") {
	const String crlf = String(fixture).replace("\n", "\r\n");
	Fixture f(crlf);
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 7) == OK);
	CHECK(f.adapter.add_value(path_of({ "stats" }), "hp", 30) == OK);
	Dictionary item;
	item["a"] = Array({ 1, 2 });
	CHECK(f.adapter.add_value(path_of({ "items" }), String(), item) == OK);
	CHECK(f.adapter.add_value(path_of({ "stats" }), "box", item) == OK);
	CHECK(f.adapter.remove(path_of({ "name" })) == OK);
	CHECK(f.text().replace("\r\n", "").contains("\n") == false); // No line break without its "\r".
	CHECK(f.text().begins_with("{\r\n\t\"hp\": 1.50,"));
	CHECK(f.text().ends_with("\r\n}\r\n"));
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] A byte order mark stays in the text") {
	Fixture f;
	f.json->parse(String::chr(0xFEFF) + String(fixture), true); // Keeps the text, also when it does not parse.
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 7) == OK);
	CHECK(f.text() == String::chr(0xFEFF) + String(fixture).replace("\"atk\": 5", "\"atk\": 7"));
	CHECK(f.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] A patch that does not read back is refused and the text stays") {
	// A repeated key: the reader keeps the last value, removing it shows the first one again.
	const String repeated = "{\"a\": 1, \"b\": 2, \"a\": 3}";
	Fixture f(repeated);
	CHECK(f.adapter.remove(path_of({ "a" })) != OK);
	CHECK(f.text() == repeated);
	CHECK(f.counter->count == 0);
	CHECK(double(Dictionary(f.json->get_data())["a"]) == 3.0);
	// The last of the repeated keys is the one a value edit changes.
	CHECK(f.adapter.set_value(path_of({ "a" }), 5) == OK);
	CHECK(f.text() == "{\"a\": 1, \"b\": 2, \"a\": 5}");
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Bulk edit: one verify, one `changed`") {
	Fixture f;
	f.adapter.begin_batch();
	CHECK(f.adapter.set_value(path_of({ "stats", "atk" }), 7) == OK);
	CHECK(f.adapter.rename(path_of({ "stats", "def" }), "armor") == OK);
	f.adapter.begin_batch(); // Nested.
	CHECK(f.adapter.add_value(path_of({ "stats" }), "hp", 30) == OK);
	CHECK(f.adapter.remove(path_of({ "items", "0" })) == OK);
	f.adapter.end_batch();
	CHECK(f.counter->count == 0);
	CHECK(f.text() == fixture); // Nothing kept before the end.
	f.adapter.end_batch();
	CHECK(f.counter->count == 1);
	CHECK(f.text().contains("\"atk\": 7,\n\t\t\"armor\": 2,\n\t\t\"hp\": 30\n\t}"));
	CHECK(f.text().ends_with("\"items\": [\n\t\t{\"id\": 2}\n\t]\n}\n"));
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());

	// An edit that cannot be patched inside the batch is refused; the others of the batch stay.
	Fixture g("{\"a\": 1, \"b\": 2, \"a\": 3}");
	g.adapter.begin_batch();
	CHECK(g.adapter.set_value(path_of({ "b" }), 5) == OK);
	CHECK(g.adapter.remove(path_of({ "a" })) != OK);
	CHECK(g.adapter.set_value(path_of({ "b" }), 6) == OK);
	g.adapter.end_batch();
	CHECK(g.counter->count == 1);
	CHECK(g.text() == "{\"a\": 1, \"b\": 6, \"a\": 3}");
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Replacing the root keeps the white space around it") {
	Fixture f;
	Dictionary data;
	data["x"] = 1;
	CHECK(f.adapter.set_container(PackedStringArray(), data) == OK);
	CHECK(f.text() == "{\n\t\"x\": 1\n}\n");
	CHECK(f.counter->count == 1);
}

// A pretty-printed file of about p_size characters: items with ids, names and tags.
static String big_text(int p_size, int &r_items) {
	PackedStringArray lines;
	lines.push_back("{\n\t\"version\": 1.50,\n\t\"items\": [");
	int length = lines[0].length();
	int i = 0;
	while (length < p_size - 160) { // Ends below p_size with the last item.
		const String line = vformat("\t\t{\"id\": %d, \"name\": \"item_%d\", \"tags\": [\"a\", \"b\"], \"weight\": 0.25},", i, i);
		length += line.length() + 1;
		lines.push_back(line);
		i++;
	}
	lines.push_back("\t\t{\"id\": -1, \"name\": \"last\", \"tags\": [], \"weight\": 1}\n\t]\n}\n");
	r_items = i + 1;
	return String("\n").join(lines);
}

TEST_CASE("[EditorDataFormat][JSON][Patch][Measure] Verify cost by file size") {
	const int sizes[] = { 64 * 1024, 256 * 1024, 1024 * 1024, 4 * 1024 * 1024 };
	for (const int size : sizes) {
		int items = 0;
		const String text = big_text(size, items);
		Fixture f(text);
		const int middle = items / 2;
		uint64_t start = OS::get_singleton()->get_ticks_usec();
		CHECK(f.adapter.set_value(path_of({ "items", itos(middle), "name" }), "patched") == OK);
		const uint64_t set_usec = OS::get_singleton()->get_ticks_usec() - start;
		CHECK_FALSE(f.text().is_empty());
		CHECK(f.text().length() == text.length() + String("patched").length() - String(vformat("item_%d", middle)).length());
		start = OS::get_singleton()->get_ticks_usec();
		CHECK(f.adapter.add_value(path_of({ "items" }), String(), 1) == OK);
		const uint64_t add_usec = OS::get_singleton()->get_ticks_usec() - start;
		start = OS::get_singleton()->get_ticks_usec();
		CHECK(f.adapter.rename(path_of({ "version" }), "ver") == OK);
		const uint64_t rename_usec = OS::get_singleton()->get_ticks_usec() - start;
		start = OS::get_singleton()->get_ticks_usec();
		CHECK(f.adapter.remove(path_of({ "items", "0" })) == OK); // The worst case: the container is parsed again.
		const uint64_t remove_usec = OS::get_singleton()->get_ticks_usec() - start;
		CHECK_FALSE(f.text().is_empty());
		// A whole parse at every size: the text reads as the data.
		CHECK(f.reads_as_data());
		CHECK(f.adapter.get_text_notice().is_empty());
		start = OS::get_singleton()->get_ticks_usec();
		const String encoded = JSON::stringify(f.json->get_data(), "\t", false, true);
		const uint64_t encode_usec = OS::get_singleton()->get_ticks_usec() - start;
		MESSAGE(vformat("MEASURE %d KiB (%d chars, %d items): set_value %d us, add_value %d us, rename %d us, remove %d us, encode %d us (%d chars)", size / 1024, text.length(), items, set_usec, add_usec, rename_usec, remove_usec, encode_usec, encoded.length()));
	}
}

TEST_CASE("[EditorDataFormat][JSON][Patch][Measure] One bulk edit of 1 000 rows") {
	int items = 0;
	const String text = big_text(200 * 1024, items);
	Fixture f(text);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	f.adapter.begin_batch();
	for (int i = 0; i < 1000; i++) {
		CHECK(f.adapter.set_value(path_of({ "items", itos(i), "weight" }), 2.5) == OK);
	}
	f.adapter.end_batch();
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(f.counter->count == 1);
	CHECK(f.reads_as_data());
	CHECK(f.adapter.get_text_notice().is_empty());
	MESSAGE(vformat("MEASURE bulk 1000 set_value in one batch (%d chars): %d us, one verify, one changed.", text.length(), usec));
}

TEST_CASE("[EditorDataFormat][JSON][Patch] A repeated key above 256 KiB is parsed as a whole") {
	int items = 0;
	String text = big_text(300 * 1024, items);
	REQUIRE(text.length() > 256 * 1024);
	text = text.replace("\"version\": 1.50,", "\"version\": 1.50,\n\t\"dup\": 1,").replace("\n\t]\n}\n", "\n\t],\n\t\"dup\": 2\n}\n");
	Fixture f(text);
	// Setting the last of the repeated keys reads back as the fragment.
	CHECK(f.adapter.set_value(path_of({ "dup" }), 5) == OK);
	CHECK_FALSE(f.text().is_empty());
	CHECK(f.text().ends_with("\"dup\": 5\n}\n"));
	CHECK(f.adapter.get_text_notice().is_empty());
	// Renaming it shows the first `dup` again: the fragment cannot tell, so the edit is refused.
	const String kept = f.text();
	CHECK(f.adapter.rename(path_of({ "dup" }), "other") != OK);
	CHECK(f.text() == kept);
	CHECK(Dictionary(f.json->get_data()).has("dup"));
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Untouched parts of a 1 MiB file stay byte-identical") {
	int items = 0;
	const String text = big_text(1024 * 1024, items);
	Fixture f(text);
	const String old_name = "\"item_1000\"";
	const int at = text.find(old_name);
	REQUIRE(at > 0);
	CHECK(f.adapter.set_value(path_of({ "items", "1000", "name" }), "patched") == OK);
	const String patched = f.text();
	REQUIRE_FALSE(patched.is_empty());
	CHECK(patched.substr(0, at) == text.substr(0, at));
	CHECK(patched.substr(at, 9) == "\"patched\"");
	CHECK(patched.substr(at + 9) == text.substr(at + old_name.length()));
	CHECK(f.adapter.get_text_notice().is_empty());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Escaped keys are located and renamed") {
	const String key = "a\"b";
	const String accent = String::chr(0xE9);
	Fixture f("{\"a\\\"b\": 1, \"\\u00e9\": 2, \"c\": 3}");
	CHECK(f.adapter.set_value(path_of({ key }), 5) == OK);
	CHECK(f.adapter.set_value(path_of({ accent }), 6) == OK);
	CHECK(f.text() == "{\"a\\\"b\": 5, \"\\u00e9\": 6, \"c\": 3}");
	CHECK(f.adapter.rename(path_of({ key }), "x\"y") == OK);
	CHECK(f.text() == "{\"x\\\"y\": 5, \"\\u00e9\": 6, \"c\": 3}");
	CHECK(f.adapter.get_text_notice().is_empty());
	CHECK(f.reads_as_data());
}

TEST_CASE("[EditorDataFormat][JSON][Patch] Values JSON cannot spell are refused") {
	const Variant values[] = { Variant(Math::NaN), Variant(Vector2(1, 2)) };
	for (const Variant &value : values) {
		Fixture f;
		CHECK(f.adapter.set_value(path_of({ "hp" }), value) != OK);
		CHECK(f.text() == fixture);
	}
}

TEST_CASE("[EditorDataFormat][JSON][Patch] An infinity is refused, the text stays") {
	Fixture f;
	CHECK(f.adapter.set_value(path_of({ "hp" }), Math::INF) != OK);
	CHECK(f.text() == fixture);
}

TEST_CASE("[EditorDataFormat][JSON][Patch] A table edit keeps the spelling of the other cells") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse("[\n\t{ \"name\": \"knight\", \"hp\": 1.50 },\n\t{ \"name\": \"archer\", \"hp\": 80 }\n]\n", true) == OK);
	const Vector<FileDataTable::Location> locations = FileDataTable::find(json);
	REQUIRE_FALSE(locations.is_empty());
	Ref<FileDataTable> table = FileDataTable::create(json, locations[0]);
	REQUIRE(table.is_valid());
	FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ 1 }), PackedInt32Array({ 0 }), Array{ "ranger" });
	const String text = json->get_parsed_text();
	CHECK(text.contains("\"hp\": 1.50"));
	CHECK(text.contains("\"ranger\""));
	CHECK_FALSE(text.contains("\"archer\""));
	CHECK(text.begins_with("[\n\t{ \"name\": \"knight\""));
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

} // namespace TestDataTreeJSONPatch

#endif // MODULE_JSON_ENABLED

#endif // TOOLS_ENABLED
