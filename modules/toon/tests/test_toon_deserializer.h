/**************************************************************************/
/*  test_toon_deserializer.h                                              */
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

#include "../toon_deserializer.h"
#include "../toon_options.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/variant/typed_array.h"
#include "core/variant/typed_dictionary.h"
#include "scene/main/load_request_data.h"
#include "scene/main/scene_tree.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestTOONDeserializer {

class ToonTestItem : public Resource {
	GDCLASS(ToonTestItem, Resource);

	String id;
	double price = 1.5;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "value"), &ToonTestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &ToonTestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_price", "value"), &ToonTestItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &ToonTestItem::get_price);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "id"), "set_id", "get_id");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "price"), "set_price", "get_price");
	}

public:
	void set_id(const String &p_value) { id = p_value; }
	String get_id() const { return id; }
	void set_price(double p_value) { price = p_value; }
	double get_price() const { return price; }
};

// 0: a direct call, 1: the steps of a build without threads (web), 2: the worker reads, 3: it builds too.
static constexpr int MODE_COUNT =
#ifdef THREADS_ENABLED
		4;
#else
		2;
#endif

static Ref<DataResult> load(int p_mode, const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	if (p_mode == 0) {
		return TOONDeserializer::try_deserialize_from_file_into(p_path, p_target, p_options);
	}
	DataRequests::set_use_worker(p_mode > 1);
	p_options->set_build_on_worker(p_mode == 3);
	ERR_PRINT_OFF; // A request prints its error and its warning.
	const Ref<LoadRequest> request = TOONDeserializer::request_deserialize_from_file_into(p_path, p_target, p_options);
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (request->is_running() && OS::get_singleton()->get_ticks_msec() - start < 60000) {
		SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	ERR_PRINT_ON;
	DataRequests::set_use_worker(MODE_COUNT > 2);
	REQUIRE_FALSE(request->is_running());
	return request->get_result();
}

TEST_CASE("[SceneTree][TOONDeserializer] A load into my objects, direct and in the background: all of it, or nothing and the line") {
	if (!ClassDB::class_exists("ToonTestItem")) {
		GDREGISTER_CLASS(ToonTestItem);
	}
	Ref<ToonTestItem> old_item;
	old_item.instantiate();
	old_item->set_id("old");
	TypedArray<ToonTestItem> list;
	TypedDictionary<String, ToonTestItem> dictionary;
	Ref<ToonTestItem> object;
	object.instantiate();

	struct FailCase {
		const char *name; // The entry, or empty.
		const char *text;
		Variant target;
		Error error;
		int line;
		const char *variable;
	};
	const FailCase fail_cases[] = {
		// The answer breaks off: rows are missing.
		{ "", "# Shop\nitems[3]{id,price}:\n  sword,5\n  bow,8", list, ERR_PARSE_ERROR, 2, "" },
		{ "", "items[2]{id,price}:\n  sword,5\n  bow", list, ERR_PARSE_ERROR, 3, "" },
		{ "", "", list, ERR_INVALID_DATA, 0, "" },
		// A value that does not fit: the line of its record.
		{ "", "items[2]{id,price}:\n  sword,5\n  # Here\n  bow,many", list, ERR_INVALID_DATA, 4, "[1].price" },
		{ "", "[2]:\n  - id: sword\n    price: 5\n  - id: bow\n    price: many", list, ERR_INVALID_DATA, 4, "[1].price" },
		{ "items", "version: 2\nitems[2]{id,price}:\n  sword,5\n  bow,many\nlast: 1", list, ERR_INVALID_DATA, 4, "[1].price" },
		{ "", "[2:]{id,price}:\n  a: sword,5\n  b: bow,many", dictionary, ERR_INVALID_DATA, 3, "[b].price" },
		// Without a list as target the only entry keeps its name, and its line.
		{ "", "\nitems[1]{id,price}:\n  sword,5", dictionary, ERR_INVALID_DATA, 2, "[items]" },
		{ "", "id: new\nprice: many", object, ERR_INVALID_DATA, 1, "price" },
		{ "things", "items[1]{id,price}:\n  sword,5", list, ERR_DOES_NOT_EXIST, 0, "" },
	};
	const String path = TestUtils::get_temp_path("toon_deserializer.toon");
	const auto write = [&](const String &p_text) {
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	};
	for (int mode = 0; mode < MODE_COUNT; mode++) {
		CAPTURE(mode);
		Ref<TOONOptions> options;
		options.instantiate();
		list.clear();
		list.push_back(old_item);
		dictionary.clear();
		dictionary["old"] = old_item;
		object->set_id("old");
		object->set_price(1.5);
		for (const FailCase &c : fail_cases) {
			CAPTURE(c.text);
			write(c.text);
			options->set_entry_name(c.name);
			const Ref<DataResult> result = load(mode, path, c.target, options);
			CHECK(result->get_error() == c.error);
			CHECK(result->get_error_line() == c.line);
			CHECK(result->get_error_variable() == c.variable);
			REQUIRE(list.size() == 1);
			CHECK(list[0] == Variant(old_item));
			REQUIRE(dictionary.size() == 1);
			CHECK(dictionary["old"] == Variant(old_item));
			CHECK(object->get_id() == "old");
			CHECK(object->get_price() == 1.5);
		}

		// 10 rows are announced, 9 come, and that is allowed. `5` is 5.0 in the class.
		String text = "items[10]{id,price}:";
		for (int i = 0; i < 9; i++) {
			text += vformat("\n  item %d,%d", i, i + 5);
		}
		write(text);
		options->set_entry_name(String());
		options->set_check_counts(false);
		const Ref<DataResult> result = load(mode, path, list, options);
		CHECK(result->is_ok());
		CHECK(result->get_warnings() == PackedStringArray{ "Line 1: The header says 10 rows, but 9 follow." });
		REQUIRE(list.size() == 9);
		CHECK(Ref<ToonTestItem>(list[8])->get_id() == "item 8");
		CHECK(Ref<ToonTestItem>(list[0])->get("price") == Variant(5.0));
	}
	DirAccess::remove_file_or_error(path);
}

} // namespace TestTOONDeserializer
