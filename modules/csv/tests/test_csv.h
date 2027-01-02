/**************************************************************************/
/*  test_csv.h                                                            */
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

#include "../csv_deserializer.h"
#include "../csv_layout_file.h"
#include "../csv_reader.h"
#include "../csv_serializer.h"
#include "../csv_writer.h"

#include "core/config/project_settings.h"
#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/typed_dictionary.h"
#include "core/variant/variant_internal.h"
#include "scene/main/load_request_data.h"
#include "scene/main/scene_tree.h"
#include "tests/core/io/test_data_time_item.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For gdscript.

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace TestCSV {

// A typed class for the round trip: a text, a number and an enum.
class CsvItem : public Resource {
	GDCLASS(CsvItem, Resource);

	String item_name;
	int power = 1;
	int rarity = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &CsvItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &CsvItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_power", "value"), &CsvItem::set_power);
		ClassDB::bind_method(D_METHOD("get_power"), &CsvItem::get_power);
		ClassDB::bind_method(D_METHOD("set_rarity", "value"), &CsvItem::set_rarity);
		ClassDB::bind_method(D_METHOD("get_rarity"), &CsvItem::get_rarity);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "power"), "set_power", "get_power");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rarity", PROPERTY_HINT_ENUM, "Common,Rare,Epic"), "set_rarity", "get_rarity");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_power(int p_value) { power = p_value; }
	int get_power() const { return power; }
	void set_rarity(int p_value) { rarity = p_value; }
	int get_rarity() const { return rarity; }
};

// Flags whose default has set bits.
class CsvFlagged : public Resource {
	GDCLASS(CsvFlagged, Resource);

	int effects = 5;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_effects", "value"), &CsvFlagged::set_effects);
		ClassDB::bind_method(D_METHOD("get_effects"), &CsvFlagged::get_effects);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "effects", PROPERTY_HINT_FLAGS, "Fire,Ice,Poison"), "set_effects", "get_effects");
	}

public:
	void set_effects(int p_value) { effects = p_value; }
	int get_effects() const { return effects; }
};

// A list of texts in a cell: an empty list must come back empty, not null.
class CsvTagged : public Resource {
	GDCLASS(CsvTagged, Resource);

	String item_name;
	PackedStringArray tags;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &CsvTagged::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &CsvTagged::get_item_name);
		ClassDB::bind_method(D_METHOD("set_tags", "value"), &CsvTagged::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &CsvTagged::get_tags);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_tags(const PackedStringArray &p_value) { tags = p_value; }
	PackedStringArray get_tags() const { return tags; }
};

// A list of objects inside a record: a second file.
class CsvBag : public Resource {
	GDCLASS(CsvBag, Resource);

	String bag_name;
	TypedArray<CsvItem> items;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_bag_name", "value"), &CsvBag::set_bag_name);
		ClassDB::bind_method(D_METHOD("get_bag_name"), &CsvBag::get_bag_name);
		ClassDB::bind_method(D_METHOD("set_items", "value"), &CsvBag::set_items);
		ClassDB::bind_method(D_METHOD("get_items"), &CsvBag::get_items);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "bag_name"), "set_bag_name", "get_bag_name");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items", PROPERTY_HINT_ARRAY_TYPE, "CsvItem"), "set_items", "get_items");
	}

public:
	void set_bag_name(const String &p_value) { bag_name = p_value; }
	String get_bag_name() const { return bag_name; }
	void set_items(const TypedArray<CsvItem> &p_value) { items = p_value; }
	TypedArray<CsvItem> get_items() const { return items; }
};

// An object inside a record and a list of objects inside a record, each with a date.
class CsvEvent : public RefCounted {
	GDCLASS(CsvEvent, RefCounted);

	String title;
	Ref<DataTimeItem> item;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &CsvEvent::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &CsvEvent::get_title);
		ClassDB::bind_method(D_METHOD("set_item", "value"), &CsvEvent::set_item);
		ClassDB::bind_method(D_METHOD("get_item"), &CsvEvent::get_item);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "item", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "DataTimeItem"), "set_item", "get_item");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_item(const Ref<DataTimeItem> &p_value) { item = p_value; }
	Ref<DataTimeItem> get_item() const { return item; }
};

class CsvSchedule : public RefCounted {
	GDCLASS(CsvSchedule, RefCounted);

	String title;
	TypedArray<DataTimeItem> items;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_title", "value"), &CsvSchedule::set_title);
		ClassDB::bind_method(D_METHOD("get_title"), &CsvSchedule::get_title);
		ClassDB::bind_method(D_METHOD("set_items", "value"), &CsvSchedule::set_items);
		ClassDB::bind_method(D_METHOD("get_items"), &CsvSchedule::get_items);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "set_title", "get_title");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items", PROPERTY_HINT_ARRAY_TYPE, "DataTimeItem"), "set_items", "get_items");
	}

public:
	void set_title(const String &p_value) { title = p_value; }
	String get_title() const { return title; }
	void set_items(const TypedArray<DataTimeItem> &p_value) { items = p_value; }
	TypedArray<DataTimeItem> get_items() const { return items; }
};

// One typed list per element type that a DataLayout stores as a packed array, each with one value by default.
class CsvLists : public RefCounted {
	GDCLASS(CsvLists, RefCounted);

public:
	static constexpr int LIST_COUNT = 7;
	static constexpr Variant::Type ELEMENT_TYPES[LIST_COUNT] = { Variant::STRING, Variant::INT, Variant::FLOAT, Variant::VECTOR2, Variant::VECTOR3, Variant::VECTOR4, Variant::COLOR };

private:
	int amount = 1; // Not a list: an object whose cells are all empty is read as null.
	Array lists[LIST_COUNT];

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_amount", "value"), &CsvLists::set_amount);
		ClassDB::bind_method(D_METHOD("get_amount"), &CsvLists::get_amount);
		ClassDB::bind_method(D_METHOD("set_list", "index", "value"), &CsvLists::set_list);
		ClassDB::bind_method(D_METHOD("get_list", "index"), &CsvLists::get_list);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "amount"), "set_amount", "get_amount");
		for (int i = 0; i < LIST_COUNT; i++) {
			const String type_name = Variant::get_type_name(ELEMENT_TYPES[i]);
			ADD_PROPERTYI(PropertyInfo(Variant::ARRAY, "list_" + type_name.to_lower(), PROPERTY_HINT_ARRAY_TYPE, type_name), "set_list", "get_list", i);
		}
	}

public:
	void set_amount(int p_value) { amount = p_value; }
	int get_amount() const { return amount; }
	void set_list(int p_index, const Array &p_value) { lists[p_index] = p_value; }
	Array get_list(int p_index) const { return lists[p_index]; }

	void clear_lists() {
		for (int i = 0; i < LIST_COUNT; i++) {
			lists[i].clear();
		}
	}

	CsvLists() {
		for (int i = 0; i < LIST_COUNT; i++) {
			Variant element;
			Callable::CallError call_error;
			Variant::construct(ELEMENT_TYPES[i], element, nullptr, 0, call_error);
			lists[i].set_typed(ELEMENT_TYPES[i], StringName(), Variant());
			lists[i].push_back(element);
		}
	}
};

// The same record as an object inside a record and in a list of objects.
class CsvListHolder : public RefCounted {
	GDCLASS(CsvListHolder, RefCounted);

	Ref<CsvLists> inner;
	TypedArray<CsvLists> items;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_inner", "value"), &CsvListHolder::set_inner);
		ClassDB::bind_method(D_METHOD("get_inner"), &CsvListHolder::get_inner);
		ClassDB::bind_method(D_METHOD("set_items", "value"), &CsvListHolder::set_items);
		ClassDB::bind_method(D_METHOD("get_items"), &CsvListHolder::get_items);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "inner", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "CsvLists"), "set_inner", "get_inner");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items", PROPERTY_HINT_ARRAY_TYPE, "CsvLists"), "set_items", "get_items");
	}

public:
	void set_inner(const Ref<CsvLists> &p_value) { inner = p_value; }
	Ref<CsvLists> get_inner() const { return inner; }
	void set_items(const TypedArray<CsvLists> &p_value) { items = p_value; }
	TypedArray<CsvLists> get_items() const { return items; }
};

static void _check_empty_lists(const Ref<CsvLists> &p_record) {
	REQUIRE(p_record.is_valid());
	for (int i = 0; i < CsvLists::LIST_COUNT; i++) {
		const Array list = p_record->get_list(i);
		INFO(Variant::get_type_name(CsvLists::ELEMENT_TYPES[i]));
		CHECK(list.is_empty());
		CHECK(list.get_typed_builtin() == uint32_t(CsvLists::ELEMENT_TYPES[i]));
	}
}

// Holds its list as a Variant, as a script does: two records that got the same list change together.
class CsvReward : public RefCounted {
	GDCLASS(CsvReward, RefCounted);

	int gold = 5;
	Variant tags = PackedStringArray({ "default" });
	DateTime start_at = DateTime::from_unix_microseconds(1);

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_gold", "value"), &CsvReward::set_gold);
		ClassDB::bind_method(D_METHOD("get_gold"), &CsvReward::get_gold);
		ClassDB::bind_method(D_METHOD("set_tags", "value"), &CsvReward::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &CsvReward::get_tags);
		ClassDB::bind_method(D_METHOD("set_start_at", "value"), &CsvReward::set_start_at);
		ClassDB::bind_method(D_METHOD("get_start_at"), &CsvReward::get_start_at);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "gold"), "set_gold", "get_gold");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
		ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "start_at"), "set_start_at", "get_start_at");
	}

public:
	void set_gold(int p_value) { gold = p_value; }
	int get_gold() const { return gold; }
	void set_tags(const Variant &p_value) { tags = p_value; }
	Variant get_tags() const { return tags; }
	void set_start_at(const DateTime &p_value) { start_at = p_value; }
	DateTime get_start_at() const { return start_at; }

	void append_tag(const String &p_tag) { VariantInternal::get_string_array(&tags)->push_back(p_tag); }

	static inline SafeNumeric<int> made_on_worker{ 0 };
	CsvReward() {
		if (!Thread::is_main_thread()) {
			made_on_worker.increment();
		}
	}
};

class CsvQuest : public RefCounted {
	GDCLASS(CsvQuest, RefCounted);

	Ref<CsvReward> reward;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_reward", "value"), &CsvQuest::set_reward);
		ClassDB::bind_method(D_METHOD("get_reward"), &CsvQuest::get_reward);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "reward", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "CsvReward"), "set_reward", "get_reward");
	}

public:
	void set_reward(const Ref<CsvReward> &p_value) { reward = p_value; }
	Ref<CsvReward> get_reward() const { return reward; }
};

class CsvQuestLog : public RefCounted {
	GDCLASS(CsvQuestLog, RefCounted);

	TypedArray<CsvReward> rewards;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_rewards", "value"), &CsvQuestLog::set_rewards);
		ClassDB::bind_method(D_METHOD("get_rewards"), &CsvQuestLog::get_rewards);
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rewards", PROPERTY_HINT_ARRAY_TYPE, "CsvReward"), "set_rewards", "get_rewards");
	}

public:
	void set_rewards(const TypedArray<CsvReward> &p_value) { rewards = p_value; }
	TypedArray<CsvReward> get_rewards() const { return rewards; }
};

// A converter of CsvReward that keeps what it was called with.
class CsvRewardConverter : public Object {
	GDCLASS(CsvRewardConverter, Object);

public:
	Array calls;

	Variant to_values(const Variant &p_object) { return Dictionary(); }
	Variant from_values(const Variant &p_values) {
		calls.push_back(p_values);
		Ref<CsvReward> reward;
		reward.instantiate();
		return reward;
	}
};

// Writes a CsvReward as one text (`gold:7`).
class CsvRewardTextConverter : public Object {
	GDCLASS(CsvRewardTextConverter, Object);

public:
	bool only_text = true; // It was never called with anything else.

	Variant to_values(const Variant &p_object) { return vformat("gold:%d", Ref<CsvReward>(p_object)->get_gold()); }
	Variant from_values(const Variant &p_values) {
		only_text = only_text && String(p_values).begins_with("gold:");
		Ref<CsvReward> reward;
		reward.instantiate();
		reward->set_gold(String(p_values).trim_prefix("gold:").to_int());
		return reward;
	}
};

static void _register_test_classes() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(CsvItem);
		GDREGISTER_CLASS(CsvFlagged);
		GDREGISTER_CLASS(CsvTagged);
		GDREGISTER_CLASS(CsvBag);
		GDREGISTER_CLASS(CsvEvent);
		GDREGISTER_CLASS(CsvSchedule);
		GDREGISTER_CLASS(CsvLists);
		GDREGISTER_CLASS(CsvListHolder);
		GDREGISTER_CLASS(CsvReward);
		GDREGISTER_CLASS(CsvQuest);
		GDREGISTER_CLASS(CsvQuestLog);
	}
}

static Ref<CsvItem> _make_item(const String &p_name, int p_power, int p_rarity) {
	Ref<CsvItem> item;
	item.instantiate();
	item->set_item_name(p_name);
	item->set_power(p_power);
	item->set_rarity(p_rarity);
	return item;
}

static Dictionary _record(const String &p_id, int p_power) {
	Dictionary record;
	record["id"] = p_id;
	record["power"] = p_power;
	return record;
}

TEST_CASE("[CSV] The reader reads quoted cells, a BOM, CRLF and empty lines") {
	const Ref<CSVReader> reader = CSVReader::open_text(String::utf8("\xEF\xBB\xBFid,note\r\n\r\nsword,\"a,b\"\"c\"\r\nshield,\"two\nlines\"\r\n"));
	REQUIRE(reader->is_open());
	CHECK(reader->get_column_names() == PackedStringArray({ "id", "note" }));
	Dictionary first = reader->read_record();
	CHECK(String(first["note"]) == "a,b\"c");
	Dictionary second = reader->read_record();
	CHECK(String(second["note"]) == "two\nlines");
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
}

TEST_CASE("[CSV] The reader detects the separator") {
	CHECK(CSVReader::open_text("a;b;c\n1;2;3\n")->get_separator() == ";");
	CHECK(CSVReader::open_text("a\tb\n1\t2\n")->get_separator() == "\t");
	CHECK(CSVReader::open_text("a,b\n1,2\n")->get_separator() == ",");
}

TEST_CASE("[CSV] The reader reports errors with line and column") {
	Ref<CSVReader> unclosed = CSVReader::open_text("a,b\n1,\"open\n");
	unclosed->read_record();
	CHECK(unclosed->get_result()->get_error() == ERR_PARSE_ERROR);
	CHECK(unclosed->get_result()->get_error_line() == 2);
	Ref<CSVReader> duplicate = CSVReader::open_text("size,size\n1,2\n");
	CHECK_FALSE(duplicate->is_open());
	CHECK(duplicate->get_result()->get_error() == ERR_DUPLICATE_SYMBOL);
	// Names that differ only in case are two columns (#879), but both fit the same variable of a class or layout.
	CHECK(CSVReader::open_text("Grid_Size,gridSize\n1,2\n")->is_open());
	Ref<DataLayoutColumn> grid_size;
	grid_size.instantiate();
	grid_size->set_name("grid_size");
	TypedArray<DataLayoutColumn> layout_columns;
	layout_columns.push_back(grid_size);
	Ref<CSVOptions> with_layout;
	with_layout.instantiate();
	Ref<DataLayout> one_column;
	one_column.instantiate();
	one_column->set_columns(layout_columns);
	with_layout->set_layout(one_column);
	Ref<CSVReader> ambiguous = CSVReader::open_text("Grid_Size,gridSize\n1,2\n", with_layout);
	CHECK_FALSE(ambiguous->is_open());
	CHECK(ambiguous->get_result()->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(ambiguous->get_result()->get_error_column() == 11);
	Ref<CSVReader> wide = CSVReader::open_text("a\n1,2\n");
	wide->read_record();
	CHECK(wide->get_result()->get_error() == ERR_INVALID_DATA);
	Ref<CSVOptions> no_layout;
	no_layout.instantiate();
	no_layout->set_header(false);
	CHECK(CSVReader::open_text("1,2\n", no_layout)->get_result()->get_error() == ERR_UNCONFIGURED);
}

TEST_CASE("[CSV] The writer quotes whole cells and refuses nested values") {
	Ref<CSVWriter> writer = CSVWriter::open_text();
	Dictionary record = _record("a,b", 1);
	record["note"] = " padded";
	CHECK(writer->write_record(record) == OK);
	CHECK(writer->close() == OK);
	CHECK(writer->get_text() == "id,power,note\n\"a,b\",1,\" padded\"\n");
	Ref<CSVWriter> nested = CSVWriter::open_text();
	Dictionary bad;
	bad["inner"] = Dictionary();
	CHECK(nested->write_record(bad) == ERR_INVALID_DATA);
}

TEST_CASE("[CSV] Records round trip without a type marker") {
	Array records;
	records.push_back(_record("sword", 3));
	records.push_back(_record("shield", 5));
	const String text = CSVSerializer::serialize(records);
	CHECK(text == "id,power\nsword,3\nshield,5\n");
	CHECK_FALSE(text.contains("$type"));
	Array back = CSVDeserializer::deserialize(text);
	REQUIRE(back.size() == 2);
	CHECK(String(Dictionary(back[1])["power"]) == "5");
}

TEST_CASE("[CSV] A reserved column name stops the call and names the variable") {
	Array records;
	Dictionary record;
	record["index"] = 1;
	records.push_back(record);
	const Ref<DataResult> result = CSVSerializer::try_serialize(records);
	CHECK(result->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(result->get_error_variable() == "index");
	CHECK(result->get_value().get_type() == Variant::NIL);
}

TEST_CASE("[CSV] A list of objects is its own table") {
	Array effects;
	effects.push_back(_record("burn", 2));
	Dictionary item = _record("sword", 3);
	item["effects"] = effects;
	Array records;
	records.push_back(item);
	CHECK(CSVSerializer::try_serialize(records)->get_error() == ERR_INVALID_PARAMETER);
	const Dictionary tables = CSVSerializer::serialize_tables(records);
	REQUIRE(tables.has("data"));
	REQUIRE(tables.has("data.effects"));
	CHECK(String(tables["data.effects"]).begins_with("parent,id,power\n0,burn,2\n"));
	Array target;
	CHECK(CSVDeserializer::deserialize_tables_into(tables, target) == OK);
	REQUIRE(target.size() == 1);
	CHECK(Array(Dictionary(target[0])["effects"]).size() == 1);
}

TEST_CASE("[CSV] Files: the main file and the inner file are written together") {
	const String path = "user://csv_test_items.csv";
	Array effects;
	effects.push_back(_record("burn", 2));
	Dictionary item = _record("sword", 3);
	item["effects"] = effects;
	Array records;
	records.push_back(item);
	CHECK(CSVSerializer::serialize_to_file(path, records) == OK);
	CHECK(FileAccess::exists(path));
	CHECK(FileAccess::exists("user://csv_test_items.effects.csv"));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute("user://csv_test_items.effects.csv");
}

TEST_CASE("[CSV] A layout file round trips") {
	const String data_path = "user://csv_test_layout.csv";
	Dictionary record;
	record["id"] = "x";
	record["grid"] = 1;
	Ref<DataLayout> layout = DataLayout::create_from_record(record);
	REQUIRE(layout.is_valid());
	CHECK(CSVLayoutFile::save(data_path, layout) == OK);
	CHECK(CSVLayoutFile::exists(data_path));
	const Ref<DataResult> loaded = CSVLayoutFile::load(data_path);
	REQUIRE(loaded->is_ok());
	const Ref<DataLayout> back = loaded->get_value();
	CHECK(back->get_columns().size() == layout->get_columns().size());
	DirAccess::remove_absolute(CSVLayoutFile::get_path(data_path));
}

TEST_CASE("[CSV] CSVOptions refuses a bad separator") {
	Ref<CSVOptions> options;
	options.instantiate();
	ERR_PRINT_OFF;
	options->set_separator("ab");
	options->set_separator("\"");
	ERR_PRINT_ON;
	CHECK(options->get_separator() == "");
	options->set_separator(";");
	CHECK(options->get_separator() == ";");
}

TEST_CASE("[CSV] A typed array of objects round trips through text") {
	_register_test_classes();
	TypedArray<CsvItem> items;
	items.push_back(_make_item("sword", 3, 1));
	items.push_back(_make_item("", 5, 2));
	const Ref<DataResult> written = CSVSerializer::try_serialize(items);
	REQUIRE(written->is_ok());
	const String text = written->get_value();
	CHECK(text.begins_with("item_name,power,rarity\n"));
	CHECK_FALSE(text.contains("$type"));

	TypedArray<CsvItem> back;
	CHECK(CSVDeserializer::deserialize_into(text, back) == OK);
	REQUIRE(back.size() == 2);
	Ref<CsvItem> first = back[0];
	Ref<CsvItem> second = back[1];
	CHECK(first->get_item_name() == "sword");
	CHECK(first->get_power() == 3);
	CHECK(first->get_rarity() == 1);
	CHECK(second->get_item_name() == "");
	CHECK(second->get_rarity() == 2);
}

TEST_CASE("[CSV] One object alone round trips by class name") {
	_register_test_classes();
	const Ref<DataResult> written = CSVSerializer::try_serialize(_make_item("bow", 7, 0));
	REQUIRE(written->is_ok());
	const Variant back = CSVDeserializer::deserialize(written->get_value(), "CsvItem");
	Ref<CsvItem> item = back;
	REQUIRE(item.is_valid());
	CHECK(item->get_item_name() == "bow");
	CHECK(item->get_power() == 7);
}

TEST_CASE("[CSV] A missing file is an error result, not a crash") {
	_register_test_classes();
	TypedArray<CsvItem> target;
	const Ref<DataResult> result = CSVDeserializer::try_deserialize_from_file_into("user://csv_test_missing.csv", target);
	CHECK(result->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(result->get_value().get_type() == Variant::NIL);
}

TEST_CASE("[CSV] Without a header line, the layout names the columns: a round trip keeps empty texts and lists") {
	_register_test_classes();
	TypedArray<CsvTagged> items;
	Ref<CsvTagged> first;
	first.instantiate();
	first->set_item_name("sword");
	first->set_tags(PackedStringArray({ "sharp", "steel" }));
	items.push_back(first);
	Ref<CsvTagged> second;
	second.instantiate(); // Empty name, empty list.
	items.push_back(second);
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_header(false);
	options->set_layout(DataLayout::create_from_class(String("CsvTagged")));
	REQUIRE(options->get_layout().is_valid());
	const Ref<DataResult> written = CSVSerializer::try_serialize(items, options);
	REQUIRE(written->is_ok());
	const String text = written->get_value();
	CHECK_FALSE(text.begins_with("item_name"));

	TypedArray<CsvTagged> back;
	const Ref<DataResult> read = CSVDeserializer::try_deserialize_into(text, back, options);
	CHECK_MESSAGE(read->is_ok(), read->get_error_message());
	REQUIRE(back.size() == 2);
	const Ref<CsvTagged> first_back = back[0];
	const Ref<CsvTagged> second_back = back[1];
	CHECK(first_back->get_item_name() == "sword");
	CHECK(first_back->get_tags() == PackedStringArray({ "sharp", "steel" }));
	CHECK(second_back->get_item_name().is_empty());
	CHECK(second_back->get_tags().is_empty());
	// Read without a type: the empty list of the second record must not turn into null.
	const Ref<DataResult> plain = CSVDeserializer::try_deserialize(text, Variant(), options);
	REQUIRE(plain->is_ok());
	const Array records = plain->get_value();
	REQUIRE(records.size() == 2);
	const Variant tags = Dictionary(records[1]).get("tags", Variant());
	CHECK_MESSAGE(tags.get_type() != Variant::NIL, "The empty list reads back as null.");
	CHECK(tags.get_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(Dictionary(records[1]).get("item_name", Variant()) == Variant(String()));
	CHECK_MESSAGE(plain->get_warnings().is_empty(), "An empty cell of a typed column is not missing.");
}

TEST_CASE("[CSV] With a header line, an empty cell of a typed column reads as the empty value; without a layout it stays absent") {
	_register_test_classes();
	const String text = "item_name,tags\nsword,\"sharp,steel\"\n,\n";
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_layout(DataLayout::create_from_class(String("CsvTagged")));
	REQUIRE(options->get_layout().is_valid());
	const Ref<DataResult> typed = CSVDeserializer::try_deserialize(text, Variant(), options);
	REQUIRE(typed->is_ok());
	const Array records = typed->get_value();
	REQUIRE(records.size() == 2);
	const Dictionary second = records[1];
	CHECK(second.get("tags", Variant()).get_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(PackedStringArray(second.get("tags", Variant())).is_empty());
	CHECK(second.get("item_name", Variant()) == Variant(String()));
	CHECK_MESSAGE(typed->get_warnings().is_empty(), "An empty cell of a typed column is not missing.");

	// Into a class: the class layout types the empty cells.
	TypedArray<CsvTagged> back;
	const Ref<DataResult> into = CSVDeserializer::try_deserialize_into(text, back);
	CHECK_MESSAGE(into->is_ok(), into->get_error_message());
	REQUIRE(back.size() == 2);
	CHECK(Ref<CsvTagged>(back[1])->get_tags().is_empty());

	// No layout: the empty cells stay absent.
	const Ref<DataResult> plain = CSVDeserializer::try_deserialize(text);
	REQUIRE(plain->is_ok());
	const Array plain_records = plain->get_value();
	REQUIRE(plain_records.size() == 2);
	CHECK_FALSE(Dictionary(plain_records[1]).has("tags"));
	CHECK_FALSE(Dictionary(plain_records[1]).has("item_name"));
}

TEST_CASE("[CSV] Without a type, a file call finds the inner tables next to the file and ignores other files of the name") {
	Dictionary sword;
	sword["name"] = "Sword";
	sword["damage"] = 12;
	Array weapons;
	weapons.push_back(sword);
	Dictionary nested;
	nested["weapons"] = weapons;
	nested["gold"] = 30;
	const String folder = "user://csv_test_inner";
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join("data.csv");
	REQUIRE(CSVSerializer::try_serialize_to_file(path, nested)->is_ok());
	REQUIRE(FileAccess::exists(folder.path_join("data.weapons.csv")));
	// A careless copy next to it: no `parent` column, so it is no inner table.
	Ref<FileAccess> old = FileAccess::open(folder.path_join("data.old.csv"), FileAccess::WRITE);
	old->store_string("gold\n5\n");
	old.unref();
	const Ref<DataResult> result = CSVDeserializer::try_deserialize_from_file(path);
	CHECK_MESSAGE(result->is_ok(), result->get_error_message());
	// One row with inner tables, read without a type, is the Dictionary with its lists (#810, #868 S3), not a list of one record.
	REQUIRE(result->get_value().get_type() == Variant::DICTIONARY);
	const Dictionary record = result->get_value();
	CHECK(record.get("gold", Variant()) == Variant("30")); // Without a type or layout file the cells are text.
	const Array inner = record.get("weapons", Array());
	REQUIRE(inner.size() == 1);
	CHECK(Dictionary(inner[0]).get("name", "") == Variant("Sword"));
	// The text call cannot see the files next to it: it gives an error, not half the value.
	const Ref<DataResult> text_result = CSVDeserializer::try_deserialize(FileAccess::get_file_as_string(path));
	CHECK(text_result->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(text_result->get_error_message().contains("inner tables are missing"));
	for (const String &file : DirAccess::get_files_at(folder)) {
		DirAccess::remove_absolute(folder.path_join(file));
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[CSV][DataTableReader] The row cursor reads text cells, leaves empty cells absent and seeks both ways") {
	const String path = TestUtils::get_temp_path("csv_row_cursor.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("Id,Name\n1,Anna\n2,\n3,Cleo\n");
	}
	REQUIRE(DataTable::get_row_cursor_opener(path) != nullptr);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->read_row() == Dictionary{ { "Id", 1 }, { "Name", "Anna" } });
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 } });
	CHECK(reader->seek_row(0) == OK);
	CHECK(reader->read_row() == Dictionary{ { "Id", 1 }, { "Name", "Anna" } });
	CHECK(reader->seek_row(2) == OK);
	CHECK(reader->read_row() == Dictionary{ { "Id", 3 }, { "Name", "Cleo" } });
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(9) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->get_row_index() == 3);
	reader.unref();
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[CSV] The data of the resource is one dictionary per line, the header decides (#879)") {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	REQUIRE(csv.is_valid());

	// A column named "index" is a column like any other, every line has every column.
	csv->set_text("index;name\n0;\"Ann; B\"\n\n1;\n2\n");
	REQUIRE(csv->get_error_message().is_empty());
	CHECK(csv->get("data") == Variant(Array{ Dictionary{ { "index", "0" }, { "name", "Ann; B" } }, Dictionary{ { "index", "1" }, { "name", "" } }, Dictionary{ { "index", "2" }, { "name", "" } } }));

	// Only a repeated name is refused: two names that differ in case or underscores are two columns.
	csv->set_text("Name,name,na_me\nAnn,Bob,Lee\n");
	CHECK(csv->get_error_message().is_empty());
	CHECK(csv->get("data") == Variant(Array{ Dictionary{ { "Name", "Ann" }, { "name", "Bob" }, { "na_me", "Lee" } } }));
	CHECK(CSVDeserializer::deserialize("Name,name\nAnn,Bob\n") == Array{ Dictionary{ { "Name", "Ann" }, { "name", "Bob" } } });

	struct Case {
		const char *text;
		int line;
		int column;
	};
	const Case cases[] = {
		{ "id,,hp\n1,2,3\n", 1, 4 }, // An empty name.
		{ "id,\"hp\",hp\n1,2,3\n", 1, 9 }, // A repeated name.
		{ "id,hp\n1,2\n3,4,5\n", 3, 0 }, // More cells than columns.
		{ "id,hp\n1,\"2\n", 2, 3 }, // A quote that is not closed.
	};
	for (const Case &c : cases) {
		csv->set_text(c.text);
		CHECK_FALSE_MESSAGE(csv->get_error_message().is_empty(), c.text);
		CHECK_MESSAGE(csv->get_error_line() == c.line, c.text);
		CHECK_MESSAGE(csv->get_error_column() == c.column, c.text);
		CHECK_MESSAGE(csv->get("data") == Variant(Array()), c.text);
	}
}

TEST_CASE("[CSV] The resource of a .tsv file is separated by tabs, the Project Settings change no resource (#879)") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant header = settings->get_setting(CSVOptions::SETTING_HEADER);
	const Variant separator = settings->get_setting(CSVOptions::SETTING_SEPARATOR);
	settings->set_setting(CSVOptions::SETTING_HEADER, false);
	settings->set_setting(CSVOptions::SETTING_SEPARATOR, ";");
	const String path = TestUtils::get_temp_path("csv_resource.tsv");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("id\tfirst, middle, last\n1\tAnn, B, Lee\n"); // More commas than tabs.
	}
	const Variant expected = Array{ Dictionary{ { "id", "1" }, { "first, middle, last", "Ann, B, Lee" } } };
	const Ref<Resource> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get("data") == expected);
	const Ref<TextFile> tsv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	REQUIRE(tsv.is_valid());
	CHECK(tsv->load(path) == OK);
	CHECK(tsv->get("data") == expected);
	tsv->set_text(tsv->get_text()); // An edit in a tab of the editor.
	CHECK(tsv->get("data") == expected);
	DirAccess::remove_absolute(path);

	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	csv->set_text("id,name\n1,Ann\n");
	CHECK(csv->get("data") == Variant(Array{ Dictionary{ { "id", "1" }, { "name", "Ann" } } }));
	settings->set_setting(CSVOptions::SETTING_HEADER, header);
	settings->set_setting(CSVOptions::SETTING_SEPARATOR, separator);
}

// ---- The reader paths that take a whole cell from the chunk (#913) ----

static void _write_bytes(const String &p_path, const char *p_bytes, int p_length) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer((const uint8_t *)p_bytes, p_length);
}

TEST_CASE("[CSV] Records across the 64 KiB chunk border read as written") {
	const String path = TestUtils::get_temp_path("test_csv_chunk.csv");
	for (int offset = 0; offset < 48; offset++) {
		String text = "id,name,note,empty,last\r\n";
		Array expected;
		for (int i = 0; i < 1500; i++) {
			// A plain cell, a quoted one, one with a doubled quote, one with a line break, an empty one and a non-ASCII one.
			text += vformat("%d,%s,\"say \"\"hi\"\" %d\",,\"a\nb\"\r\n", i, String("n").repeat(offset % 7) + String::chr(0xE4) + itos(i), i);
			Dictionary record;
			record["id"] = itos(i);
			record["name"] = String("n").repeat(offset % 7) + String::chr(0xE4) + itos(i);
			record["note"] = vformat("say \"hi\" %d", i);
			record["empty"] = "";
			record["last"] = "a\nb";
			expected.push_back(record);
		}
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<CSVReader> reader = CSVReader::open(path);
		const Array records = reader->read_records(2000);
		REQUIRE(records.size() == 1500);
		CHECK(records == expected);
		CHECK(reader->get_result()->is_ok());
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[CSV] An error behind the 64 KiB chunk border keeps its line and column") {
	const String path = TestUtils::get_temp_path("test_csv_chunk_error.csv");
	for (int offset = 0; offset < 8; offset++) {
		String text = "id,name\n";
		int lines = 1;
		for (int i = 0; i < 6000; i++) {
			text += vformat("%d,Item %d\n", i, i);
			lines++;
		}
		text += String("x").repeat(offset) + "1,\"ab\"cd\"\n";
		lines++;
		const CharString bytes = text.utf8();
		_write_bytes(path, bytes.get_data(), bytes.length());
		Ref<CSVReader> reader = CSVReader::open(path);
		reader->read_records(8000);
		const Ref<DataResult> result = reader->get_result();
		CHECK(result->get_error() == ERR_PARSE_ERROR);
		CHECK(result->get_error_line() == lines);
		CHECK(result->get_error_column() == offset + 7);
		CHECK(result->get_error_message() == "Text after the closing quote of a cell.");
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[CSV] Cells at the end of the file and of a chunk, quotes at the end and invalid UTF-8") {
	Ref<CSVReader> end_plain = CSVReader::open_text("a,b\n1,2");
	const Array plain = end_plain->read_records(2);
	REQUIRE(plain.size() == 1);
	CHECK(Dictionary(plain[0])["b"] == "2");
	Ref<CSVReader> end_quoted = CSVReader::open_text("a,b\n1,\"2\"");
	const Array quoted = end_quoted->read_records(2);
	REQUIRE(quoted.size() == 1);
	CHECK(Dictionary(quoted[0])["b"] == "2");
	CHECK(end_quoted->get_result()->is_ok());
	Ref<CSVReader> unclosed = CSVReader::open_text("a,b\n1,\"2");
	unclosed->read_records(2);
	CHECK(unclosed->get_result()->get_error() == ERR_PARSE_ERROR);

	const String path = TestUtils::get_temp_path("test_csv_utf8.csv");
	const char bytes[] = "v,w\nx\xFF\xC3y,\"calf\xC3\xA9\"\n";
	_write_bytes(path, bytes, sizeof(bytes) - 1);
	Ref<CSVReader> reader = CSVReader::open(path);
	const Array records = reader->read_records(2);
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["v"] == String::utf8("x\xFF\xC3y"));
	CHECK(Dictionary(records[0])["w"] == String::utf8("calf\xC3\xA9"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[CSV] The writer quotes separators, quotes and line breaks and checks the keys of a record") {
	Ref<CSVWriter> writer = CSVWriter::open_text();
	CHECK(writer->write_record(Dictionary{ { "a", "x;y" }, { "b", "say \"hi\"" }, { "c", "one\ntwo" } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "a", "one\rtwo" }, { "b", "end " }, { "c", "," } }) == OK);
	// Another order of the keys, then missing keys and a null.
	CHECK(writer->write_record(Dictionary{ { "c", 1.5 }, { "a", true }, { "b", 7 } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "b", Variant() } }) == OK);
	CHECK(writer->write_record(Dictionary()) == OK);
	const String expected = "a,b,c\nx;y,\"say \"\"hi\"\"\",\"one\ntwo\"\n\"one\rtwo\",\"end \",\",\"\ntrue,7,1.5\n,,\n,,\n";
	CHECK(writer->get_text() == expected);
	// As many keys as columns, one of them unknown; the unknown key is named before a value that is not simple.
	CHECK(writer->write_record(Dictionary{ { "a", Array{ Dictionary() } }, { "b", 1 }, { "other", 2 } }) == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message().contains("\"other\""));
	CHECK(writer->get_text() == expected);

	// Columns of a caller that has one name twice: an unknown key is still found.
	Ref<CSVWriter> twice = CSVWriter::open_text(Ref<CSVOptions>(), PackedStringArray{ "a", "a" });
	CHECK(twice->write_record(Dictionary{ { "a", 1 } }) == OK);
	CHECK(twice->write_record(Dictionary{ { "a", 1 }, { "b", 2 } }) == ERR_INVALID_DATA);
	CHECK(twice->get_text() == "a,a\n1,1\n");

	// A key that is no text matches a column by its text, but gives no cell.
	Ref<CSVWriter> number = CSVWriter::open_text();
	CHECK(number->write_record(Dictionary{ { "1", "x" }, { "b", "y" } }) == OK);
	CHECK(number->write_record(Dictionary{ { 1, "x" }, { "b", "y" } }) == OK);
	CHECK(number->get_text() == "1,b\nx,y\n,y\n");
}

TEST_CASE("[CSV] The writer quotes the separator of its options only") {
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_separator(";");
	Ref<CSVWriter> writer = CSVWriter::open_text(options);
	CHECK(writer->write_record(Dictionary{ { "a", "x;y" }, { "b", "x,y" }, { "c", 1 } }) == OK);
	CHECK(writer->get_text() == "a;b;c\n\"x;y\";x,y;1\n");
}

TEST_CASE("[CSV][DataTableReader] Typed cells give the same table as cells read one by one") {
	const String path = TestUtils::get_temp_path("csv_typed_cells.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("i,f,b,s,mixed,empty\n1,1.5,true,x,7,\n007,2,false,,text,\n-3,,true,\"a,b\",1.5,\n");
	}
	for (const int step : { 1, 2, 10 }) {
		Ref<DataTable> tables[2];
		for (int way = 0; way < 2; way++) {
			tables[way].instantiate();
			Ref<DataTableReader> reader;
			reader.instantiate();
			REQUIRE(reader->open(path) == OK);
			while (!reader->is_eof()) {
				if (way == 0) {
					reader->read_rows(tables[way], step);
				} else {
					DataTableChunk chunk;
					reader->read_chunk(chunk, step);
					reader->append_chunk(tables[way], chunk);
				}
			}
		}
		REQUIRE(tables[0]->get_row_count() == 3);
		CHECK(tables[0]->get_column_types() == tables[1]->get_column_types());
		CHECK(tables[0]->get_rows() == tables[1]->get_rows());
		CHECK(tables[0]->get_column_type(2) == Variant::BOOL);
		CHECK_FALSE(tables[0]->has_cell(0, 5));
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[CSV] A save that fails leaves the old file as it was") {
	const Dictionary record = Dictionary{ { "id", 1 }, { "name", "sword" } };
	TestFailedSaves::check_failed_writer("failed_save.csv", record, [](const String &p_path) {
		return CSVWriter::open(p_path);
	});
	TestFailedSaves::check_failed_save("failed_save_serializer.csv", [&](const String &p_path) {
		return CSVSerializer::serialize_to_file(p_path, Array{ record });
	});
}

// ---- Requests: the data job of LoadRequest (#2523) ----

static void _next_frame() {
	if (SceneTree *tree = SceneTree::get_singleton()) {
		tree->emit_signal(SNAME("process_frame"));
	}
	MessageQueue::get_singleton()->flush();
}

// Frames until the request ends. Returns how many different values its progress had before 1.0.
static int _wait_for_request(const Ref<LoadRequest> &p_request) {
	int steps = 0;
	float ratio = p_request->get_ratio();
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (p_request->is_running() && OS::get_singleton()->get_ticks_msec() - start < 60000) {
		_next_frame();
		const float now = p_request->get_ratio();
		CHECK(now >= ratio);
		steps += now > ratio && now < 1.0f ? 1 : 0;
		ratio = now;
		OS::get_singleton()->delay_usec(100);
	}
	REQUIRE_FALSE(p_request->is_running());
	return steps;
}

static Ref<DataResult> _wait_for_failure(const Ref<LoadRequest> &p_request) {
	ERR_PRINT_OFF;
	_wait_for_request(p_request);
	ERR_PRINT_ON;
	CHECK(p_request->get_state() == LoadRequest::STATE_FAILED);
	REQUIRE(p_request->get_result().is_valid());
	return p_request->get_result();
}

// The steps of a build without threads; the worker again at the end.
struct NoWorker {
	NoWorker() { DataRequests::set_use_worker(false); }
	~NoWorker() {
#ifdef THREADS_ENABLED
		DataRequests::set_use_worker(true);
#endif
	}
};

// `p_text`: as a file without a type gives them back. Every name holds a line break.
static Array _make_records(int p_count, bool p_text = false, bool p_effects = false) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		Dictionary record = { { "id", p_text ? Variant(itos(i)) : Variant(i) }, { "name", vformat("Item number %d,\nwith a \"longer\" name", i) } };
		if (p_effects) {
			record["effects"] = Array{ Dictionary{ { "kind", "burn" }, { "power", p_text ? Variant(itos(i)) : Variant(i) } } };
		}
		records.push_back(record);
	}
	return records;
}

TEST_CASE("[SceneTree][CSV] Request: 100,000 records keep their order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const String path = TestUtils::get_temp_path("csv_request_large.csv");
	const Ref<LoadRequest> save = CSVSerializer::request_serialize_to_file(path, _make_records(100000));
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	CHECK(_wait_for_request(save) > 1);
	CHECK(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = CSVDeserializer::request_deserialize_from_file_into(path, target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	CHECK(_wait_for_request(load) > 1);
	CHECK(load->is_finished());
	CHECK(load->get_total_count() == 100000);
	CHECK(target == _make_records(100000, true));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: the values of the start are saved, objects build on both threads (REQ-23)") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("csv_request_objects.csv");
	for (int mode = 0; mode < 3; mode++) {
		CAPTURE(mode); // 0: no threads, 1: worker, 2: also builds on the worker.
#ifndef THREADS_ENABLED
		if (mode > 0) {
			break;
		}
#endif
		DataRequests::set_use_worker(mode > 0);
		TypedArray<CsvItem> items;
		for (int i = 0; i < 5000; i++) {
			items.push_back(_make_item(vformat("item\n%d", i), i, i % 3));
		}
		const Ref<LoadRequest> save = CSVSerializer::request_serialize_to_file(path, items);
		Ref<CsvItem>(items[4999])->set_power(-1); // Too late for the file.
		items.clear();
		_wait_for_request(save);
		CHECK(save->is_finished());
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));

		Ref<CSVOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);
		TypedArray<CsvItem> target;
		target.push_back(_make_item("old", 0, 0));
		const Ref<LoadRequest> load = CSVDeserializer::request_deserialize_from_file_into(path, target, options);
		CHECK(target.size() == 1); // Set in the last step.
		_wait_for_request(load);
		CHECK(load->is_finished());
		REQUIRE(target.size() == 5000);
		bool in_order = true;
		for (int i = 0; i < 5000; i++) {
			const Ref<CsvItem> item = target[i];
			in_order = in_order && item.is_valid() && item->get_item_name() == vformat("item\n%d", i) && item->get_power() == i && item->get_rarity() == i % 3;
		}
		CHECK(in_order);

		// Records with a list of objects: the rows of two files.
		TypedArray<CsvBag> bags;
		for (int i = 0; i < 3000; i++) {
			Ref<CsvBag> bag;
			bag.instantiate();
			bag->set_bag_name(vformat("bag %d", i));
			TypedArray<CsvItem> content;
			for (int j = 0; j < i % 3; j++) {
				content.push_back(_make_item("content", i + j, 0));
			}
			bag->set_items(content);
			bags.push_back(bag);
		}
		_wait_for_request(CSVSerializer::request_serialize_to_file(path, bags));
		TypedArray<CsvBag> bags_back;
		const Ref<LoadRequest> load_bags = CSVDeserializer::request_deserialize_from_file_into(path, bags_back, options);
		_wait_for_request(load_bags);
		CHECK(load_bags->is_finished());
		REQUIRE(bags_back.size() == 3000);
		for (int i = 0; i < 3000; i++) {
			const Ref<CsvBag> bag = bags_back[i];
			in_order = in_order && bag.is_valid() && bag->get_bag_name() == vformat("bag %d", i) && bag->get_items().size() == i % 3;
			in_order = in_order && (i % 3 < 2 || Ref<CsvItem>(bag->get_items()[1])->get_power() == i + 1);
		}
		CHECK(in_order);
	}
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(TestUtils::get_temp_path("csv_request_objects.items.csv"));
}

TEST_CASE("[SceneTree][CSV] Request: a dictionary, one object, simple values, warnings and the file name") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("csv_request.v2.tsv");
	TypedDictionary<int, CsvItem> by_id;
	by_id[7] = _make_item("sword", 3, 1);
	by_id[9] = _make_item("bow", 4, 0);
	_wait_for_request(CSVSerializer::request_serialize_to_file(path, by_id));
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.begins_with("key\titem_name\tpower\trarity\n")); // A .tsv file has tabs.
	CHECK(CSVSerializer::serialize_to_file(path, by_id) == OK);
	CHECK(FileAccess::get_file_as_string(path) == text);
	by_id.clear();
	_wait_for_request(CSVDeserializer::request_deserialize_from_file_into(path, by_id));
	REQUIRE(by_id.size() == 2);
	REQUIRE(by_id.has(9));
	CHECK(Ref<CsvItem>(by_id[9])->get_item_name() == "bow");

	_wait_for_request(CSVSerializer::request_serialize_to_file(path, _make_item("solo", 7, 1)));
	const Ref<CsvItem> item = _make_item("old", 0, 0);
	const Ref<LoadRequest> load = CSVDeserializer::request_deserialize_from_file_into(path, item);
	_wait_for_request(load);
	CHECK(load->is_finished());
	CHECK(item->get_item_name() == "solo");
	CHECK(item->get_power() == 7);

	_wait_for_request(CSVSerializer::request_serialize_to_file(path, Array{ 5, 6 }));
	TypedArray<int> numbers;
	_wait_for_request(CSVDeserializer::request_deserialize_from_file_into(path, numbers));
	REQUIRE(numbers.size() == 2);
	CHECK(int(numbers[1]) == 6);

	// One warning per variable, not one per record.
	TestFailedSaves::store_text(path, "item_name\tpower\trarity\tcolor\na\t1\t0\tred\nb\t2\t0\tblue\nc\t3\t0\tred\n");
	TypedArray<CsvItem> items;
	const Ref<LoadRequest> with_warning = CSVDeserializer::request_deserialize_from_file_into(path, items);
	_wait_for_request(with_warning);
	REQUIRE(with_warning->get_result().is_valid());
	const PackedStringArray warnings = with_warning->get_result()->get_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].contains("\"color\""));
	CHECK(warnings[0].ends_with("in 3 records"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: cancel leaves the target and the old files as they were (REQ-18, REQ-20, REQ-43)") {
	_register_test_classes();
	const NoWorker no_worker; // The first frames do a part of the work, for certain.
	const String path = TestUtils::get_temp_path("csv_request_cancel.csv");
	REQUIRE(CSVSerializer::serialize_to_file(path, _make_records(20000)) == OK);
	const String old_text = FileAccess::get_file_as_string(path);

	Array list = { 7 };
	Ref<LoadRequest> request = CSVDeserializer::request_deserialize_from_file_into(path, list);
	request->set_frame_budget_msec(1);
	for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
		_next_frame(); // Reading the first block may take the whole budget.
	}
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	request->cancel();
	_next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(list == Array{ 7 });

	request = CSVSerializer::request_serialize_to_file(path, _make_records(20000));
	request->set_frame_budget_msec(1);
	_next_frame();
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	CHECK(FileAccess::exists(path + ".tmp"));
	request->cancel();
	_next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK(FileAccess::get_file_as_string(path) == old_text);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	TestFailedSaves::store_text(path, "key,item_name,power\nk,new,9\n");
	Dictionary dictionary = { { "old", 1 } };
	const Ref<CsvItem> item = _make_item("old", 1, 0);
	const Ref<LoadRequest> into_dictionary = CSVDeserializer::request_deserialize_from_file_into(path, dictionary);
	const Ref<LoadRequest> into_object = CSVDeserializer::request_deserialize_from_file_into(path, item);
	into_dictionary->cancel();
	into_object->cancel();
	_next_frame();
	_next_frame();
	CHECK(dictionary == Dictionary{ { "old", 1 } });
	CHECK(item->get_item_name() == "old");
	CHECK(item->get_power() == 1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: a load that fails names the line and leaves the target as it was (REQ-19, REQ-28, REQ-37, REQ-43)") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("csv_request_broken.csv");
	TypedArray<CsvItem> list;
	list.push_back(_make_item("old", 1, 0));
	const auto load = [&](const Variant &p_target) {
		return _wait_for_failure(CSVDeserializer::request_deserialize_from_file_into(path, p_target));
	};

	TestFailedSaves::store_text(path, "item_name,power\nsword,1\nbow,\"2\n");
	Ref<DataResult> result = load(list);
	CHECK(result->get_error() == ERR_PARSE_ERROR);
	CHECK(result->get_error_line() == 3);

	// A value that does not fit, behind an empty line and a cell of two lines.
	TestFailedSaves::store_text(path, "item_name,power\nsword,1\n\n\"two\nlines\",2\nbow,many\n");
	result = load(list);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_line() == 6);
	CHECK(result->get_error_variable() == "power");

	TestFailedSaves::store_text(path, "power,power\n1,2\n");
	result = load(list);
	CHECK(result->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(result->get_error_line() == 1);
	CHECK(result->get_error_message().contains("\"power\""));

	// The name fits and the power does not: the name goes back, also in the direct call.
	TestFailedSaves::store_text(path, "item_name,power\nnew,many\n");
	const Ref<CsvItem> item = _make_item("old", 1, 0);
	result = load(item);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_line() == 2);
	CHECK(result->get_error_variable() == "power");
	CHECK(item->get_item_name() == "old");
	CHECK(item->get_power() == 1);
	CHECK_FALSE(CSVDeserializer::try_deserialize_from_file_into(path, item)->is_ok());
	CHECK(item->get_item_name() == "old");

	// A key that comes again many blocks later.
	{
		const NoWorker no_worker;
		String text = "key,note\n";
		for (int i = 0; i < 10000; i++) {
			text += vformat("k%d,a longer note for the row\n", i);
		}
		TestFailedSaves::store_text(path, text + "k0,again\n");
		Dictionary dictionary = { { "old", 1 } };
		result = load(dictionary);
		CHECK(result->get_error() == ERR_DUPLICATE_SYMBOL);
		CHECK(result->get_error_line() == 10002);
		CHECK(dictionary == Dictionary{ { "old", 1 } });
	}

	DirAccess::remove_absolute(path);
	CHECK(load(list)->get_error() == ERR_FILE_NOT_FOUND);
	REQUIRE(list.size() == 1);
	CHECK(Ref<CsvItem>(list[0])->get_item_name() == "old");
}

TEST_CASE("[SceneTree][CSV] Request: nodes of a load that is canceled are freed") {
	const NoWorker no_worker;
	const String path = TestUtils::get_temp_path("csv_request_nodes.csv");
	TestFailedSaves::store_text(path, "process_priority\n" + String("1\n").repeat(20000));
	int before = 0;
	for (int round = 0; round < 2; round++) { // The first round fills the caches.
		before = ObjectDB::get_object_count();
		TypedArray<Node> nodes;
		const Ref<LoadRequest> request = CSVDeserializer::request_deserialize_from_file_into(path, nodes);
		request->set_frame_budget_msec(1);
		for (int frame = 0; frame < 100 && request->get_completed_count() == 0; frame++) {
			_next_frame();
		}
		CHECK(request->is_running());
		CHECK(request->get_completed_count() > 0);
		request->cancel();
		_next_frame();
		CHECK(nodes.is_empty());
	}
	CHECK(ObjectDB::get_object_count() == before);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: a save of several files that fails says why and which files are new (REQ-21, REQ-22)") {
	const String path = TestUtils::get_temp_path("csv_request_several.csv");
	const String inner = TestUtils::get_temp_path("csv_request_several.effects.csv");
	REQUIRE(CSVSerializer::serialize_to_file(path, _make_records(2, false, true)) == OK);
	const String old_text = FileAccess::get_file_as_string(path);
	const String old_inner = FileAccess::get_file_as_string(inner);

	// Halfway: the file of the inner table cannot be written, the main table is complete.
	REQUIRE(DirAccess::make_dir_recursive_absolute(inner + ".tmp") == OK);
	const Ref<LoadRequest> halfway = CSVSerializer::request_serialize_to_file(path, _make_records(3, false, true));
	CHECK(halfway->get_total_count() == 6); // The rows of both files.
	CHECK(_wait_for_failure(halfway)->get_error_message().contains(inner));
	CHECK(FileAccess::get_file_as_string(path) == old_text);
	CHECK(FileAccess::get_file_as_string(inner) == old_inner);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(inner + ".tmp");

	// While the files are replaced: a folder stands where the second file goes.
	DirAccess::remove_absolute(inner);
	const String kept = inner.path_join("kept.txt");
	REQUIRE(DirAccess::make_dir_recursive_absolute(inner) == OK);
	TestFailedSaves::store_text(kept, "old");
	const String message = _wait_for_failure(CSVSerializer::request_serialize_to_file(path, _make_records(3, false, true)))->get_error_message();
	CHECK(message.contains(inner));
	CHECK(message.get_slice("Already replaced", 1).contains(path));
	CHECK_FALSE(FileAccess::exists(inner + ".tmp"));
	DirAccess::remove_absolute(kept);
	DirAccess::remove_absolute(inner);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: a direct save of the same file is busy (REQ-48)") {
	const String path = TestUtils::get_temp_path("csv_request_busy.csv");
	const String inner = TestUtils::get_temp_path("csv_request_busy.effects.csv");
	const Ref<LoadRequest> save = CSVSerializer::request_serialize_to_file(path, _make_records(2, false, true));
	const Array other = { Dictionary{ { "id", 3 } } };
	ERR_PRINT_OFF;
	CHECK(CSVSerializer::serialize_to_file(path, other) == ERR_BUSY);
	ERR_PRINT_ON;
	CHECK(CSVSerializer::try_serialize_to_file(inner, other)->get_error() == ERR_BUSY);
	CHECK(CSVWriter::open(path)->write_record(other[0]) == ERR_BUSY);
	_wait_for_request(save);
	CHECK(save->is_finished());
	CHECK(CSVDeserializer::deserialize_from_file(path) == Variant(_make_records(2, true, true)));
	CHECK(CSVSerializer::serialize_to_file(path, other) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "id\n3\n");
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(inner);
}

TEST_CASE("[CSV] A TimeSpan and a DateTime of an object round-trip as text, an empty date stays empty") {
	const String text = CSVSerializer::serialize(DataTimeItem::create_records());
	CHECK(text == "wait,at\n04:00:00,2026-12-24T17:30:00Z\n-02:00:00,\n");
	TypedArray<DataTimeItem> back;
	CHECK(CSVDeserializer::deserialize_into(text, back) == OK);
	CHECK(DataTimeItem::are_records(back));
}

TEST_CASE("[CSV] An empty DateTime of an object inside a record stays empty, an object without values stays null") {
	_register_test_classes();
	const TypedArray<DataTimeItem> items = DataTimeItem::create_records(); // Registers the class; the second date is empty.
	Ref<CsvEvent> dateless;
	dateless.instantiate();
	dateless->set_title("market");
	dateless->set_item(items[1]);
	Ref<CsvEvent> without_item;
	without_item.instantiate();
	without_item->set_title("rest");
	TypedArray<CsvEvent> events;
	events.push_back(dateless);
	events.push_back(without_item);

	TypedArray<CsvEvent> back;
	CHECK(CSVDeserializer::deserialize_into(CSVSerializer::serialize(events), back) == OK);
	REQUIRE(back.size() == 2);
	const Ref<DataTimeItem> item = Ref<CsvEvent>(back[0])->get_item();
	REQUIRE(item.is_valid());
	CHECK(item->get_wait() == TimeSpan::from_hours(-2));
	CHECK(item->get_at().is_empty());
	CHECK(Ref<CsvEvent>(back[1])->get_title() == "rest");
	CHECK(Ref<CsvEvent>(back[1])->get_item().is_null());
}

TEST_CASE("[CSV] An empty DateTime in a list of objects stays empty, from tables and from files") {
	_register_test_classes();
	Ref<CsvSchedule> schedule;
	schedule.instantiate();
	schedule->set_title("winter");
	schedule->set_items(DataTimeItem::create_records());
	TypedArray<CsvSchedule> schedules;
	schedules.push_back(schedule);

	TypedArray<CsvSchedule> from_tables;
	CHECK(CSVDeserializer::deserialize_tables_into(CSVSerializer::serialize_tables(schedules), from_tables) == OK);
	REQUIRE(from_tables.size() == 1);
	CHECK(DataTimeItem::are_records(Ref<CsvSchedule>(from_tables[0])->get_items()));

	const String path = "user://csv_test_schedule.csv";
	REQUIRE(CSVSerializer::serialize_to_file(path, schedules) == OK);
	TypedArray<CsvSchedule> from_files;
	CHECK(CSVDeserializer::deserialize_from_file_into(path, from_files) == OK);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute("user://csv_test_schedule.items.csv");
	REQUIRE(from_files.size() == 1);
	CHECK(DataTimeItem::are_records(Ref<CsvSchedule>(from_files[0])->get_items()));
}

TEST_CASE("[CSV] An empty typed list loads again, flat, in an object inside a record and in a list of objects") {
	_register_test_classes();
	Ref<CsvLists> emptied;
	emptied.instantiate();
	emptied->clear_lists();

	TypedArray<CsvLists> records;
	records.push_back(emptied);
	TypedArray<CsvLists> flat;
	CHECK(CSVDeserializer::deserialize_into(CSVSerializer::serialize(records), flat) == OK);
	REQUIRE(flat.size() == 1);
	_check_empty_lists(flat[0]);

	Ref<CsvListHolder> holder;
	holder.instantiate();
	holder->set_inner(emptied);
	holder->set_items(records);
	TypedArray<CsvListHolder> holders;
	holders.push_back(holder);
	TypedArray<CsvListHolder> back;
	CHECK(CSVDeserializer::deserialize_tables_into(CSVSerializer::serialize_tables(holders), back) == OK);
	REQUIRE(back.size() == 1);
	const Ref<CsvListHolder> holder_back = back[0];
	_check_empty_lists(holder_back->get_inner());
	REQUIRE(holder_back->get_items().size() == 1);
	_check_empty_lists(holder_back->get_items()[0]);
}

TEST_CASE("[CSV] Flags without a set bit load again as 0, an empty cell stays the default (#3391)") {
	_register_test_classes();
	Ref<CsvFlagged> none;
	none.instantiate();
	none->set_effects(0);
	TypedArray<CsvFlagged> records;
	records.push_back(none);
	TypedArray<CsvFlagged> back;
	REQUIRE(CSVDeserializer::deserialize_into(CSVSerializer::serialize(records), back) == OK);
	REQUIRE(back.size() == 1);
	CHECK(Ref<CsvFlagged>(back[0])->get_effects() == 0);

	REQUIRE(CSVDeserializer::deserialize_into("effects\n\"\"\n", back) == OK);
	REQUIRE(back.size() == 1);
	CHECK(Ref<CsvFlagged>(back[0])->get_effects() == 5);
}

TEST_CASE("[CSV] Each record with an empty list gets a list of its own (#3071)") {
	_register_test_classes();
	TypedArray<CsvReward> rewards;
	REQUIRE(CSVDeserializer::deserialize_into("gold,tags\n1,\n2,\n", rewards) == OK);
	REQUIRE(rewards.size() == 2);
	Ref<CsvReward>(rewards[0])->append_tag("x");
	CHECK(PackedStringArray(Ref<CsvReward>(rewards[0])->get_tags()) == PackedStringArray({ "x" }));
	CHECK(PackedStringArray(Ref<CsvReward>(rewards[1])->get_tags()).is_empty());

	TypedArray<CsvQuest> quests;
	REQUIRE(CSVDeserializer::deserialize_into("reward.gold,reward.tags\n1,\n2,\n", quests) == OK);
	REQUIRE(quests.size() == 2);
	const Ref<CsvReward> first = Ref<CsvQuest>(quests[0])->get_reward();
	const Ref<CsvReward> second = Ref<CsvQuest>(quests[1])->get_reward();
	REQUIRE(first.is_valid());
	REQUIRE(second.is_valid());
	first->append_tag("x");
	CHECK(PackedStringArray(first->get_tags()) == PackedStringArray({ "x" }));
	CHECK(PackedStringArray(second->get_tags()).is_empty());
}

TEST_CASE("[CSV] An empty cell never calls the converter of an object inside a record (#3071)") {
	_register_test_classes();
	DataMapper *mapper = DataMapper::get_singleton();
	CsvRewardConverter converter;
	REQUIRE(mapper->register_converter("CsvReward", callable_mp(&converter, &CsvRewardConverter::to_values), callable_mp(&converter, &CsvRewardConverter::from_values)) == OK);
	TypedArray<CsvQuest> quests;
	const Error error = CSVDeserializer::deserialize_into("reward.gold,reward.tags\n1,\n2,\n", quests);
	mapper->unregister_converter("CsvReward");
	CHECK(error == OK);
	REQUIRE(converter.calls.size() == 2); // Once per object, never with an empty Dictionary.
	CHECK(Dictionary(converter.calls[0]).get("gold", Variant()) == Variant("1"));
	CHECK(Dictionary(converter.calls[1]).get("gold", Variant()) == Variant("2"));
}

TEST_CASE("[SceneTree][CSV] A converter that writes a text needs no inner table and is only called with its texts (REQ-40)") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("csv_converter_text.csv");
	Ref<CsvReward> first;
	first.instantiate();
	first->set_gold(7);
	Ref<CsvReward> second;
	second.instantiate();
	second->set_gold(8);
	Ref<CsvQuestLog> log;
	log.instantiate();
	log->set_rewards(Array{ first, second });
	TypedArray<CsvQuestLog> logs;
	logs.push_back(log);

	DataMapper *mapper = DataMapper::get_singleton();
	CsvRewardTextConverter converter;
	REQUIRE(mapper->register_converter("CsvReward", callable_mp(&converter, &CsvRewardTextConverter::to_values), callable_mp(&converter, &CsvRewardTextConverter::from_values)) == OK);
	const Error saved = CSVSerializer::serialize_to_file(path, logs);
	TypedArray<CsvQuestLog> direct;
	const Error loaded = CSVDeserializer::deserialize_from_file_into(path, direct);
	TypedArray<CsvQuestLog> back;
	const Ref<LoadRequest> load = CSVDeserializer::request_deserialize_from_file_into(path, back);
	_wait_for_request(load);
	mapper->unregister_converter("CsvReward");
	DirAccess::remove_absolute(path);

	CHECK(saved == OK);
	CHECK(loaded == OK);
	CHECK(load->is_finished());
	CHECK(converter.only_text);
	for (const TypedArray<CsvQuestLog> &result : { direct, back }) {
		REQUIRE(result.size() == 1);
		const TypedArray<CsvReward> rewards = Ref<CsvQuestLog>(result[0])->get_rewards();
		REQUIRE(rewards.size() == 2);
		CHECK(Ref<CsvReward>(rewards[0])->get_gold() == 7);
		CHECK(Ref<CsvReward>(rewards[1])->get_gold() == 8);
	}
}

TEST_CASE("[CSV] Without a type, an empty cell of an object inside a record is left out (#3071)") {
	_register_test_classes();
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_layout(DataLayout::create_from_class("CsvQuest"));
	const Ref<DataResult> result = CSVDeserializer::try_deserialize("reward.gold,reward.tags\n1,x\n2,\n", Variant(), options);
	REQUIRE(result->is_ok());
	const Array records = result->get_value();
	REQUIRE(records.size() == 2);
	const Dictionary filled = Dictionary(records[0])["reward"];
	const Dictionary empty = Dictionary(records[1])["reward"];
	CHECK(filled.get("tags", Variant()) == Variant("x"));
	CHECK(empty.get("gold", Variant()) == Variant("2"));
	CHECK_FALSE(empty.has("tags"));
}

TEST_CASE("[CSV] An empty DateTime stays empty in another name style, in a record and in a list of objects (#3071)") {
	_register_test_classes();
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	mapping->set_name_case(DataMapperOptions::NAME_CASE_CAMEL);
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_mapping(mapping);
	Ref<CsvReward> dateless;
	dateless.instantiate();
	dateless->set_start_at(DateTime());
	TypedArray<CsvReward> rewards;
	rewards.push_back(dateless);

	const String text = CSVSerializer::serialize(rewards, options);
	REQUIRE(text.contains("startAt"));
	TypedArray<CsvReward> flat;
	CHECK(CSVDeserializer::deserialize_into(text, flat, options) == OK);
	REQUIRE(flat.size() == 1);
	CHECK(Ref<CsvReward>(flat[0])->get_start_at().is_empty());

	Ref<CsvQuestLog> quest_log;
	quest_log.instantiate();
	quest_log->set_rewards(rewards);
	TypedArray<CsvQuestLog> logs;
	logs.push_back(quest_log);
	TypedArray<CsvQuestLog> back;
	CHECK(CSVDeserializer::deserialize_tables_into(CSVSerializer::serialize_tables(logs, options), back, options) == OK);
	REQUIRE(back.size() == 1);
	const TypedArray<CsvReward> rewards_back = Ref<CsvQuestLog>(back[0])->get_rewards();
	REQUIRE(rewards_back.size() == 1);
	CHECK(Ref<CsvReward>(rewards_back[0])->get_start_at().is_empty());
}

TEST_CASE("[SceneTree][CSV] Request: typed empty cells keep their type, flat, in an object inside a record and in a list of objects (#3071)") {
	_register_test_classes();
	const String flat_path = TestUtils::get_temp_path("csv_request_empty_cells.csv");
	constexpr int COUNT = 10000; // More than one block without threads.
	{
		String text = "gold,tags,start_at\n";
		for (int i = 0; i < COUNT; i++) {
			text += itos(i) + ",,\n";
		}
		const Ref<FileAccess> file = FileAccess::open(flat_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}

	const String holder_path = TestUtils::get_temp_path("csv_request_empty_lists.csv");
	Ref<CsvLists> emptied;
	emptied.instantiate();
	emptied->clear_lists();
	TypedArray<CsvLists> records;
	records.push_back(emptied);
	Ref<CsvListHolder> holder;
	holder.instantiate();
	holder->set_inner(emptied);
	holder->set_items(records);
	TypedArray<CsvListHolder> holders;
	holders.push_back(holder);
	REQUIRE(CSVSerializer::serialize_to_file(holder_path, holders) == OK);

	for (int mode = 0; mode < 3; mode++) {
		CAPTURE(mode); // 0: no threads, 1: worker, 2: also builds on the worker.
#ifndef THREADS_ENABLED
		if (mode > 0) {
			break;
		}
#endif
		DataRequests::set_use_worker(mode > 0);
		Ref<CSVOptions> options;
		options.instantiate();
		options->set_build_on_worker(mode == 2);

		TypedArray<CsvReward> rewards;
		const Ref<LoadRequest> load_flat = CSVDeserializer::request_deserialize_from_file_into(flat_path, rewards, options);
		_wait_for_request(load_flat);
		CHECK(load_flat->is_finished());
		REQUIRE(rewards.size() == COUNT);
		bool all_empty = true;
		for (int i = 0; i < COUNT; i++) {
			const Ref<CsvReward> reward = rewards[i];
			const Variant tags = reward->get_tags();
			all_empty = all_empty && reward->get_gold() == i && tags.get_type() == Variant::PACKED_STRING_ARRAY && PackedStringArray(tags).is_empty() && reward->get_start_at().is_empty();
		}
		CHECK(all_empty);

		TypedArray<CsvListHolder> back;
		const Ref<LoadRequest> load_holders = CSVDeserializer::request_deserialize_from_file_into(holder_path, back, options);
		_wait_for_request(load_holders);
		CHECK(load_holders->is_finished());
		REQUIRE(back.size() == 1);
		const Ref<CsvListHolder> holder_back = back[0];
		_check_empty_lists(holder_back->get_inner());
		REQUIRE(holder_back->get_items().size() == 1);
		_check_empty_lists(holder_back->get_items()[0]);
	}
#ifdef THREADS_ENABLED
	DataRequests::set_use_worker(true);
#endif
	DirAccess::remove_absolute(flat_path);
	DirAccess::remove_absolute(holder_path);
	DirAccess::remove_absolute(TestUtils::get_temp_path("csv_request_empty_lists.items.csv"));
}

static Variant _wrong_to_values(const Variant &p_object) {
	return Dictionary();
}

// A converter that returns an object of another class.
inline Variant wrong_from_values(const Variant &p_values) {
	return Ref<RefCounted>(memnew(RefCounted));
}

TEST_CASE("[SceneTree][CSV] A converter of another class fails and leaves the target, also with as many values as before (REQ-19)") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("wrong_class.csv");
	DataMapper *mapper = DataMapper::get_singleton();
	REQUIRE(mapper->register_converter("CsvItem", callable_mp_static(&_wrong_to_values), callable_mp_static(&wrong_from_values)) == OK);
	const Ref<CsvItem> old = memnew(CsvItem);
	TypedArray<CsvItem> list;
	list.push_back(old);
	TypedDictionary<String, CsvItem> by_name;
	by_name["a"] = old;
	Ref<CSVOptions> keyed;
	keyed.instantiate();
	keyed->set_key("item_name");
	ERR_PRINT_OFF;
	TestFailedSaves::store_text(path, "item_name,power\na,1\n");
	CHECK(CSVDeserializer::try_deserialize_from_file_into(path, list)->get_error() == ERR_INVALID_DATA);
	Ref<LoadRequest> request = CSVDeserializer::request_deserialize_from_file_into(path, list);
	_wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	TestFailedSaves::store_text(path, "item_name,power\na,1\n");
	CHECK(CSVDeserializer::try_deserialize_from_file_into(path, by_name, keyed)->get_error() == ERR_INVALID_DATA);
	request = CSVDeserializer::request_deserialize_from_file_into(path, by_name, keyed);
	_wait_for_request(request);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(mapper->unregister_converter("CsvItem"));
	REQUIRE(list.size() == 1);
	CHECK(list[0] == Variant(old));
	REQUIRE(by_name.size() == 1);
	CHECK(by_name["a"] == Variant(old));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[SceneTree][CSV] Request: objects inside a record are made on the main thread only (REQ-12)") {
	_register_test_classes();
	const String path = TestUtils::get_temp_path("csv_request_inner_class.csv");
	TestFailedSaves::store_text(path, "reward.gold,reward.tags\n1,\n");
	CsvReward::made_on_worker.set(0);
	TypedArray<CsvQuest> quests;
	const Ref<LoadRequest> request = CSVDeserializer::request_deserialize_from_file_into(path, quests);
	_wait_for_request(request);
	CHECK(request->is_finished());
	CHECK(CsvReward::made_on_worker.get() == 0);
	REQUIRE(quests.size() == 1);
	CHECK(Ref<CsvQuest>(quests[0])->get_reward()->get_gold() == 1);
	DirAccess::remove_absolute(path);
}

#ifdef MODULE_GDSCRIPT_ENABLED
// Whether an error says that ClassDB does not know a class.
static void _find_class_error(void *p_found, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	if (String::utf8(p_message).contains("Cannot get class")) {
		static_cast<SafeFlag *>(p_found)->set();
	}
}

TEST_CASE("[SceneTree][CSV] Request: an object of a script class inside a record loads without an error (#3136)") {
	GDScriptLanguage::get_singleton()->init();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String item_path = "user://test_csv_script_item.gd";
	TestFailedSaves::store_text(item_path, "class_name CsvTestScriptItem\nextends Resource\n@export var label: String\n@export var power: int\n");
	ScriptServer::add_global_class("CsvTestScriptItem", "Resource", "GDScript", item_path, false, false);
	Ref<GDScript> slot = memnew(GDScript);
	slot->set_source_code("extends Resource\n@export var id: int\n@export var item: CsvTestScriptItem\n");
	ERR_PRINT_OFF;
	const Error error = slot->reload();
	ERR_PRINT_ON;
	CHECK(error == OK);
	if (error == OK) {
		const String path = TestUtils::get_temp_path("csv_request_script_class.csv");
		TestFailedSaves::store_text(path, "id,item.label,item.power\n1,Sword,7\n");
		Array slots;
		slots.set_typed(Variant::OBJECT, "Resource", slot);
		SafeFlag found;
		ErrorHandlerList handler;
		handler.errfunc = _find_class_error;
		handler.userdata = &found;
		add_error_handler(&handler);
		const Ref<LoadRequest> request = CSVDeserializer::request_deserialize_from_file_into(path, slots);
		_wait_for_request(request);
		remove_error_handler(&handler);
		CHECK_FALSE(found.is_set());
		CHECK(request->is_finished());
		CHECK(slots.size() == 1);
		if (slots.size() == 1) {
			const Ref<Resource> item = Ref<Resource>(slots[0])->get("item");
			CHECK(item.is_valid());
			CHECK((item.is_valid() && item->get("label") == Variant("Sword") && item->get("power") == Variant(7)));
		}
		DirAccess::remove_absolute(path);
	}
	ScriptServer::remove_global_class("CsvTestScriptItem");
	DirAccess::remove_absolute(item_path);
}
#endif // MODULE_GDSCRIPT_ENABLED

} // namespace TestCSV
