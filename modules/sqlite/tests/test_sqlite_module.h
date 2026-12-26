/**************************************************************************/
/*  test_sqlite_module.h                                                  */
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

#include "../sqlite_database.h"
#include "../sqlite_options.h"
#include "../sqlite_serializer.h"

#include "core/io/data_layout.h"
#include "core/io/data_layout_column.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/variant/typed_dictionary.h"
#include "scene/main/load_request_data.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "tests/core/io/test_data_time_item.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The records of #862 on SQLite (#863): column types, round trips, keys, matching tables, errors, the busy rule.
namespace TestSQLiteModule {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

// An object inside a record, spread into `reward.gold`. RefCounted: an engine Resource class would be stored as its path.
class SQLiteTestReward : public RefCounted {
	GDCLASS(SQLiteTestReward, RefCounted);

	int64_t gold = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_gold", "gold"), &SQLiteTestReward::set_gold);
		ClassDB::bind_method(D_METHOD("get_gold"), &SQLiteTestReward::get_gold);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "gold"), "set_gold", "get_gold");
	}

public:
	void set_gold(int64_t p_gold) { gold = p_gold; }
	int64_t get_gold() const { return gold; }
};

// One element of a list of objects: the inner table `items.objectives`.
class SQLiteTestObjective : public RefCounted {
	GDCLASS(SQLiteTestObjective, RefCounted);

	String label;
	bool done = false;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_label", "label"), &SQLiteTestObjective::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &SQLiteTestObjective::get_label);
		ClassDB::bind_method(D_METHOD("set_done", "done"), &SQLiteTestObjective::set_done);
		ClassDB::bind_method(D_METHOD("is_done"), &SQLiteTestObjective::is_done);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
		ADD_PROPERTY(PropertyInfo(Variant::BOOL, "done"), "set_done", "is_done");
	}

public:
	static inline const LoadRequest *watched = nullptr; // The load that builds these objects.
	static inline bool seen_partial = false; // Its progress was between 0 and 1 while an object was built.

	void set_label(const String &p_label) {
		label = p_label;
		if (watched) {
			const int built = watched->get_completed_count();
			seen_partial = seen_partial || (built > 0 && built < watched->get_total_count());
		}
	}
	String get_label() const { return label; }
	void set_done(bool p_done) { done = p_done; }
	bool is_done() const { return done; }
};

// Every column type of the format rule: int, float, bool, text, bytes, a value with parts, a color, an enum, a list of
// simple values, an object inside and a list of objects.
class SQLiteTestItem : public RefCounted {
	GDCLASS(SQLiteTestItem, RefCounted);

	String id;
	int64_t price = 7;
	double ratio = 0.0;
	bool active = false;
	Vector2i grid_size;
	Color tint;
	int64_t kind = 0;
	PackedStringArray tags;
	PackedByteArray data;
	Ref<SQLiteTestReward> reward;
	TypedArray<SQLiteTestObjective> objectives;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "id"), &SQLiteTestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &SQLiteTestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_price", "price"), &SQLiteTestItem::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &SQLiteTestItem::get_price);
		ClassDB::bind_method(D_METHOD("set_ratio", "ratio"), &SQLiteTestItem::set_ratio);
		ClassDB::bind_method(D_METHOD("get_ratio"), &SQLiteTestItem::get_ratio);
		ClassDB::bind_method(D_METHOD("set_active", "active"), &SQLiteTestItem::set_active);
		ClassDB::bind_method(D_METHOD("is_active"), &SQLiteTestItem::is_active);
		ClassDB::bind_method(D_METHOD("set_grid_size", "grid_size"), &SQLiteTestItem::set_grid_size);
		ClassDB::bind_method(D_METHOD("get_grid_size"), &SQLiteTestItem::get_grid_size);
		ClassDB::bind_method(D_METHOD("set_tint", "tint"), &SQLiteTestItem::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &SQLiteTestItem::get_tint);
		ClassDB::bind_method(D_METHOD("set_kind", "kind"), &SQLiteTestItem::set_kind);
		ClassDB::bind_method(D_METHOD("get_kind"), &SQLiteTestItem::get_kind);
		ClassDB::bind_method(D_METHOD("set_tags", "tags"), &SQLiteTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &SQLiteTestItem::get_tags);
		ClassDB::bind_method(D_METHOD("set_data", "data"), &SQLiteTestItem::set_data);
		ClassDB::bind_method(D_METHOD("get_data"), &SQLiteTestItem::get_data);
		ClassDB::bind_method(D_METHOD("set_reward", "reward"), &SQLiteTestItem::set_reward);
		ClassDB::bind_method(D_METHOD("get_reward"), &SQLiteTestItem::get_reward);
		ClassDB::bind_method(D_METHOD("set_objectives", "objectives"), &SQLiteTestItem::set_objectives);
		ClassDB::bind_method(D_METHOD("get_objectives"), &SQLiteTestItem::get_objectives);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "id"), "set_id", "get_id");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ratio"), "set_ratio", "get_ratio");
		ADD_PROPERTY(PropertyInfo(Variant::BOOL, "active"), "set_active", "is_active");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "grid_size"), "set_grid_size", "get_grid_size");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Sword,Shield"), "set_kind", "get_kind");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "data"), "set_data", "get_data");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "reward", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT, "SQLiteTestReward"), "set_reward", "get_reward");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "objectives", PROPERTY_HINT_ARRAY_TYPE, "SQLiteTestObjective"), "set_objectives", "get_objectives");
	}

public:
	void set_id(const String &p_id) { id = p_id; }
	String get_id() const { return id; }
	void set_price(int64_t p_price) { price = p_price; }
	int64_t get_price() const { return price; }
	void set_ratio(double p_ratio) { ratio = p_ratio; }
	double get_ratio() const { return ratio; }
	void set_active(bool p_active) { active = p_active; }
	bool is_active() const { return active; }
	void set_grid_size(const Vector2i &p_size) { grid_size = p_size; }
	Vector2i get_grid_size() const { return grid_size; }
	void set_tint(const Color &p_tint) { tint = p_tint; }
	Color get_tint() const { return tint; }
	void set_kind(int64_t p_kind) { kind = p_kind; }
	int64_t get_kind() const { return kind; }
	void set_tags(const PackedStringArray &p_tags) { tags = p_tags; }
	PackedStringArray get_tags() const { return tags; }
	void set_data(const PackedByteArray &p_data) { data = p_data; }
	PackedByteArray get_data() const { return data; }
	void set_reward(const Ref<SQLiteTestReward> &p_reward) { reward = p_reward; }
	Ref<SQLiteTestReward> get_reward() const { return reward; }
	void set_objectives(const TypedArray<SQLiteTestObjective> &p_objectives) { objectives = p_objectives; }
	TypedArray<SQLiteTestObjective> get_objectives() const { return objectives; }
};

// A variable named like a generated column of the flat tables.
class SQLiteTestClash : public RefCounted {
	GDCLASS(SQLiteTestClash, RefCounted);

	int64_t index_value = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_index", "index"), &SQLiteTestClash::set_index);
		ClassDB::bind_method(D_METHOD("get_index"), &SQLiteTestClash::get_index);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "index"), "set_index", "get_index");
	}

public:
	void set_index(int64_t p_index) { index_value = p_index; }
	int64_t get_index() const { return index_value; }
};

// Counts its instances and the ones made outside the main thread.
class SQLiteTestNode : public Node {
	GDCLASS(SQLiteTestNode, Node);

	int price = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_price", "price"), &SQLiteTestNode::set_price);
		ClassDB::bind_method(D_METHOD("get_price"), &SQLiteTestNode::get_price);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "price"), "set_price", "get_price");
	}

public:
	static inline int alive = 0;
	static inline int made_on_worker = 0;

	void set_price(int p_price) { price = p_price; }
	int get_price() const { return price; }

	SQLiteTestNode() {
		alive++;
		made_on_worker += Thread::is_main_thread() ? 0 : 1;
	}
	~SQLiteTestNode() { alive--; }
};

static void _register_classes() {
	if (!ClassDB::class_exists("SQLiteTestItem")) {
		GDREGISTER_CLASS(SQLiteTestReward);
		GDREGISTER_CLASS(SQLiteTestObjective);
		GDREGISTER_CLASS(SQLiteTestItem);
		GDREGISTER_CLASS(SQLiteTestClash);
		GDREGISTER_CLASS(SQLiteTestNode);
	}
}

static Ref<SQLiteTestItem> _item(const String &p_id, int64_t p_price, int p_objectives = 0) {
	_register_classes();
	Ref<SQLiteTestItem> item;
	item.instantiate();
	item->set_id(p_id);
	item->set_price(p_price);
	item->set_ratio(0.5);
	item->set_active(true);
	item->set_grid_size(Vector2i(2, 1));
	item->set_tint(Color(1, 0, 0, 1));
	item->set_kind(1);
	item->set_tags(PackedStringArray({ "melee", "metal" }));
	item->set_data(PackedByteArray({ 0, 1, 254, 255 }));
	Ref<SQLiteTestReward> reward;
	reward.instantiate();
	reward->set_gold(p_price * 10);
	item->set_reward(reward);
	TypedArray<SQLiteTestObjective> objectives;
	for (int i = 0; i < p_objectives; i++) {
		Ref<SQLiteTestObjective> objective;
		objective.instantiate();
		objective->set_label(vformat("%s-%d", p_id, i));
		objective->set_done(i % 2 == 0);
		objectives.push_back(objective);
	}
	item->set_objectives(objectives);
	return item;
}

static TypedArray<SQLiteTestItem> _items() {
	TypedArray<SQLiteTestItem> items;
	items.push_back(_item("sword", 120, 2));
	items.push_back(_item("shield", 80, 0));
	items.push_back(_item("bow", 95, 1));
	return items;
}

static Ref<SQLiteDatabase> _open(const String &p_name) {
	const String path = TestUtils::get_temp_path(p_name);
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<SQLiteDatabase> db;
	db.instantiate();
	REQUIRE(db->open(path) == OK);
	return db;
}

static void _close(const Ref<SQLiteDatabase> &p_db) {
	const String path = p_db->get_database_path();
	p_db->close();
	DirAccess::remove_absolute(path);
}

static Ref<SQLiteOptions> _keyed(const String &p_key) {
	Ref<SQLiteOptions> options;
	options.instantiate();
	options->set_key(p_key);
	return options;
}

static String _declared(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_column) {
	const TypedArray<SQLiteColumn> columns = p_db->get_columns(p_table);
	for (int i = 0; i < columns.size(); i++) {
		const Ref<SQLiteColumn> column = columns[i];
		if (column->get_name() == p_column) {
			return column->get_declared_type();
		}
	}
	return "<missing>";
}

// Columns are found by name: #861 fixes no column order (the generated `key` follows the variables).
static int _primary_key_index(const Ref<SQLiteDatabase> &p_db, const String &p_table, const String &p_column) {
	const TypedArray<SQLiteColumn> columns = p_db->get_columns(p_table);
	for (int i = 0; i < columns.size(); i++) {
		const Ref<SQLiteColumn> column = columns[i];
		if (column->get_name() == p_column) {
			return column->get_primary_key_index();
		}
	}
	return -1;
}

TEST_CASE("[SQLiteSerializer] Every variable type gets its declared column type") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_types.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);

	CHECK(_declared(db, "items", "id") == "TEXT");
	CHECK(_declared(db, "items", "price") == "INTEGER");
	CHECK(_declared(db, "items", "ratio") == "REAL");
	CHECK(_declared(db, "items", "active") == "INTEGER bool");
	CHECK(_declared(db, "items", "grid_size.x") == "INTEGER vector2i");
	CHECK(_declared(db, "items", "grid_size.y") == "INTEGER vector2i");
	CHECK(_declared(db, "items", "tint") == "TEXT color");
	CHECK(_declared(db, "items", "kind") == "TEXT enum");
	CHECK(_declared(db, "items", "tags") == "TEXT packed_string_array");
	CHECK(_declared(db, "items", "data") == "BLOB");
	CHECK(_declared(db, "items", "reward.gold") == "INTEGER");
	CHECK(_declared(db, "items", "reward") == "<missing>");
	CHECK(_declared(db, "items", "objectives") == "<missing>");
	CHECK(db->has_table("items.objectives"));
	CHECK(_declared(db, "items.objectives", "parent") == "TEXT");
	CHECK(_declared(db, "items.objectives", "done") == "INTEGER bool");

	// The key is the primary key, never a rowid alias.
	const TypedArray<SQLiteColumn> columns = db->get_columns("items");
	const Ref<SQLiteColumn> id = columns[0];
	CHECK(id->get_name() == "id");
	CHECK(id->get_primary_key_index() == 1);
	CHECK(id->is_not_null());

	// The cells: an int key part, the text of a list, the bytes as a BLOB, the enum by name.
	const TypedArray<Dictionary> rows = db->query("SELECT \"grid_size.x\" AS x, tags, typeof(data) AS data_type, kind FROM items ORDER BY _rowid_;");
	REQUIRE(rows.size() == 3);
	const Dictionary first = rows[0];
	CHECK(int64_t(first["x"]) == 2);
	CHECK(String(first["tags"]) == "melee,metal");
	CHECK(String(first["data_type"]) == "blob");
	CHECK(String(first["kind"]) == "shield");
	_close(db);
}

TEST_CASE("[SQLiteSerializer] A list type that would get INTEGER affinity is declared TEXT array") {
	DataMapper::Settings settings;
	for (int type = Variant::PACKED_BYTE_ARRAY + 1; type <= Variant::PACKED_VECTOR4_ARRAY; type++) {
		const String declared = SQLiteSerializer::get_declared_type(Variant::Type(type), DataLayoutColumn::KIND_NONE, false, settings);
		CHECK_MESSAGE(SQLiteColumn::get_affinity_for_type(declared) == SQLiteColumn::AFFINITY_TEXT, declared);
	}
	CHECK(SQLiteSerializer::get_declared_type(Variant::PACKED_INT32_ARRAY, DataLayoutColumn::KIND_NONE, false, settings) == "TEXT array");
	CHECK(SQLiteSerializer::get_declared_type(Variant::PACKED_INT64_ARRAY, DataLayoutColumn::KIND_NONE, false, settings) == "TEXT array");
	CHECK(SQLiteSerializer::get_declared_type(Variant::PACKED_STRING_ARRAY, DataLayoutColumn::KIND_NONE, false, settings) == "TEXT packed_string_array");
	CHECK(SQLiteSerializer::get_declared_type(Variant::STRING_NAME, DataLayoutColumn::KIND_NONE, false, settings) == "TEXT string_name");
	CHECK(SQLiteSerializer::get_declared_type(Variant::COLOR, DataLayoutColumn::KIND_NONE, true, settings) == "REAL color");
	CHECK(SQLiteSerializer::get_declared_type(Variant::STRING, DataLayoutColumn::KIND_RESOURCE_PATH, false, settings) == "TEXT resource_path");
	settings.enum_form = DataMapperOptions::ENUM_FORM_NUMBER;
	CHECK(SQLiteSerializer::get_declared_type(Variant::INT, DataLayoutColumn::KIND_ENUM, false, settings) == "INTEGER enum");
}

TEST_CASE("[SQLiteDatabase][TimeSpan] The declared type of a column reads back as TimeSpan") {
	const String declared = SQLiteSerializer::get_declared_type(Variant::TIME_SPAN, DataLayoutColumn::KIND_NONE, false, DataMapper::Settings());
	CHECK(declared == "TEXT time_span");
	for (const String &text : { declared, String("TimeSpan") }) {
		INFO(text);
		Variant::Type type = Variant::NIL;
		DataLayoutColumn::ColumnKind kind = DataLayoutColumn::KIND_ENUM;
		SQLiteDatabase::declared_type_to_value_type(text, type, kind);
		CHECK(type == Variant::TIME_SPAN);
		CHECK(kind == DataLayoutColumn::KIND_NONE);
	}
}

TEST_CASE("[SQLiteSerializer] A typed array round-trips without a type marker") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_round_trip.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	CHECK(db->get_row_count("items") == 3);
	CHECK(db->get_row_count("items.objectives") == 3);
	for (const String &name : db->get_table_names()) {
		for (const String &column : db->get_column_names(name)) {
			CHECK_FALSE(column.begins_with("$"));
		}
	}

	TypedArray<SQLiteTestItem> target;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "items", target, _keyed("id")) == OK);
	REQUIRE(target.size() == 3);
	const Ref<SQLiteTestItem> sword = target[0];
	CHECK(sword->get_id() == "sword");
	CHECK(sword->get_price() == 120);
	CHECK(sword->get_ratio() == doctest::Approx(0.5));
	CHECK(sword->is_active());
	CHECK(sword->get_grid_size() == Vector2i(2, 1));
	CHECK(sword->get_tint().is_equal_approx(Color(1, 0, 0, 1)));
	CHECK(sword->get_kind() == 1);
	CHECK(sword->get_tags() == PackedStringArray({ "melee", "metal" }));
	CHECK(sword->get_data() == PackedByteArray({ 0, 1, 254, 255 }));
	REQUIRE(sword->get_reward().is_valid());
	CHECK(sword->get_reward()->get_gold() == 1200);
	REQUIRE(sword->get_objectives().size() == 2);
	CHECK(Ref<SQLiteTestObjective>(sword->get_objectives()[1])->get_label() == "sword-1");
	CHECK(Ref<SQLiteTestObjective>(sword->get_objectives()[0])->is_done());
	// Insertion order, not key order.
	CHECK(Ref<SQLiteTestItem>(target[1])->get_id() == "shield");
	CHECK(Ref<SQLiteTestItem>(target[1])->get_objectives().is_empty());
	CHECK(Ref<SQLiteTestItem>(target[2])->get_id() == "bow");

	// Without a key the hidden row number links the inner rows.
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "plain", _items()) == OK);
	CHECK(_declared(db, "plain", "index") == "INTEGER");
	TypedArray<SQLiteTestItem> plain;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "plain", plain) == OK);
	REQUIRE(plain.size() == 3);
	CHECK(Ref<SQLiteTestItem>(plain[0])->get_objectives().size() == 2);
	_close(db);
}

TEST_CASE("[SQLiteSerializer] One object alone, an empty list, empty values") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_one.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "best", _item("axe", 60, 1)) == OK);
	CHECK(db->get_row_count("best") == 1);
	const Variant read = SQLiteDeserializer::deserialize_table(db, "best", "SQLiteTestItem");
	const Ref<SQLiteTestItem> axe = read;
	REQUIRE(axe.is_valid());
	CHECK(axe->get_id() == "axe");
	CHECK(axe->get_objectives().size() == 1);

	// An empty typed array still creates the table with its columns.
	TypedArray<SQLiteTestItem> none;
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "empty", none) == OK);
	CHECK(db->has_table("empty"));
	CHECK(db->get_row_count("empty") == 0);
	CHECK(_declared(db, "empty", "price") == "INTEGER");

	// A NULL cell keeps the class default; one row only for one object.
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	REQUIRE(db->execute("UPDATE items SET price = NULL WHERE id = 'bow';") == OK);
	TypedArray<SQLiteTestItem> target;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "items", target, _keyed("id")) == OK);
	CHECK(Ref<SQLiteTestItem>(target[2])->get_price() == 7);
	const Ref<DataResult> one = SQLiteDeserializer::try_deserialize_table(db, "items", "SQLiteTestItem", _keyed("id"));
	CHECK(one->get_error() == ERR_INVALID_DATA);
	_close(db);
}

TEST_CASE("[SQLiteSerializer] Columns and inner tables come from the class, not from the data") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_layout.db");
	_register_classes();
	// An empty typed list: the engine classes below the top still give their columns and inner tables.
	TypedArray<SQLiteTestItem> none;
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "empty", none) == OK);
	CHECK(_declared(db, "empty", "reward") == "<missing>");
	CHECK(_declared(db, "empty", "objectives") == "<missing>");
	CHECK(_declared(db, "empty", "reward.gold") == "INTEGER");
	CHECK(db->has_table("empty.objectives"));
	CHECK(_declared(db, "empty.objectives", "label") == "TEXT");

	// Records whose engine-class lists are all empty: the inner table exists, and the same columns as with a full list.
	TypedArray<SQLiteTestItem> bare;
	bare.push_back(_item("shield", 80, 0));
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "bare", bare, _keyed("id")) == OK);
	CHECK(db->has_table("bare.objectives"));
	CHECK(db->get_row_count("bare.objectives") == 0);
	CHECK(_declared(db, "bare", "objectives") == "<missing>");
	CHECK(_declared(db, "bare.objectives", "done") == "INTEGER bool");
	CHECK(_declared(db, "bare.objectives", "parent") == "TEXT");
	TypedArray<SQLiteTestItem> target;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "bare", target, _keyed("id")) == OK);
	REQUIRE(target.size() == 1);
	CHECK(Ref<SQLiteTestItem>(target[0])->get_objectives().is_empty());

	// Colors as parts: the part columns exist without a row.
	Ref<SQLiteOptions> parts;
	parts.instantiate();
	parts->get_mapping()->set_color_form(DataMapperOptions::COLOR_FORM_PARTS);
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "empty_parts", none, parts) == OK);
	CHECK(_declared(db, "empty_parts", "tint.r") == "REAL color");
	CHECK(_declared(db, "empty_parts", "tint") == "<missing>");
	_close(db);
}

TEST_CASE("[SQLiteOptions] mapping is never null") {
	Ref<SQLiteOptions> options;
	options.instantiate();
	CHECK(options->get_mapping().is_valid());
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());
}

TEST_CASE("[SQLiteSerializer] Enums as numbers, colors as parts") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_forms.db");
	Ref<SQLiteOptions> options = _keyed("id");
	options->get_mapping()->set_enum_form(DataMapperOptions::ENUM_FORM_NUMBER);
	options->get_mapping()->set_color_form(DataMapperOptions::COLOR_FORM_PARTS);
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), options) == OK);
	CHECK(_declared(db, "items", "kind") == "INTEGER enum");
	CHECK(_declared(db, "items", "tint.r") == "REAL color");
	TypedArray<SQLiteTestItem> target;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "items", target, options) == OK);
	CHECK(Ref<SQLiteTestItem>(target[0])->get_kind() == 1);
	CHECK(Ref<SQLiteTestItem>(target[0])->get_tint().is_equal_approx(Color(1, 0, 0, 1)));
	_close(db);
}

TEST_CASE("[SQLiteSerializer] Keys: an int key, a Dictionary with the generated key, another primary key") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_keys.db");
	_register_classes();
	TypedDictionary<String, SQLiteTestReward> rewards;
	for (int i = 1; i <= 3; i++) {
		Ref<SQLiteTestReward> reward;
		reward.instantiate();
		reward->set_gold(i * 100);
		rewards[vformat("tier_%d", i)] = reward;
	}
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "rewards", rewards) == OK);
	CHECK(_declared(db, "rewards", "key") == "TEXT");
	CHECK(_primary_key_index(db, "rewards", "key") == 1);
	TypedDictionary<String, SQLiteTestReward> read;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "rewards", read) == OK);
	REQUIRE(read.size() == 3);
	CHECK(Ref<SQLiteTestReward>(read["tier_2"])->get_gold() == 200);

	// An int key is `INTEGER int`: not the rowid.
	REQUIRE(db->execute("CREATE TABLE gold (\"gold\" INTEGER int PRIMARY KEY NOT NULL);") == OK);
	TypedArray<SQLiteTestReward> golds;
	golds.push_back(rewards["tier_3"]);
	golds.push_back(rewards["tier_1"]);
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "gold", golds, _keyed("gold")) == OK);
	TypedArray<SQLiteTestReward> ordered;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "gold", ordered, _keyed("gold")) == OK);
	CHECK(Ref<SQLiteTestReward>(ordered[0])->get_gold() == 300);

	// The key names no variable; an existing table with another primary key.
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "items", _items(), _keyed("name"))->get_error() == ERR_INVALID_PARAMETER);
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "items", _items(), _keyed("price"))->get_error() == ERR_INVALID_DATA);
	CHECK(db->get_row_count("items") == 3);
	_close(db);
}

TEST_CASE("[SQLiteSerializer] An existing table: replace, added column, refused tables change nothing") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_match.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	TypedArray<SQLiteTestItem> two;
	two.push_back(_item("staff", 30, 1));
	two.push_back(_item("wand", 20, 0));
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", two, _keyed("id")) == OK);
	CHECK(db->get_row_count("items") == 2);
	CHECK(db->get_row_count("items.objectives") == 1);

	// A missing column is added, with a warning; an extra column that allows NULL is fine.
	REQUIRE(db->execute("CREATE TABLE \"old\" (\"id\" TEXT PRIMARY KEY NOT NULL, \"price\" INTEGER, \"note\" TEXT);") == OK);
	const Ref<DataResult> added = SQLiteSerializer::try_serialize_to_table(db, "old", two, _keyed("id"));
	CHECK(added->is_ok());
	CHECK(added->get_warnings().size() > 0);
	CHECK(_declared(db, "old", "ratio") == "REAL");

	// Another affinity, a missing key column, an extra NOT NULL column: ERR_INVALID_DATA, the rows stay.
	REQUIRE(db->execute("CREATE TABLE \"text_price\" (\"id\" TEXT PRIMARY KEY NOT NULL, \"price\" TEXT);") == OK);
	REQUIRE(db->execute("INSERT INTO \"text_price\" VALUES ('x', 'cheap');") == OK);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "text_price", two, _keyed("id"))->get_error() == ERR_INVALID_DATA);
	CHECK(db->get_row_count("text_price") == 1);
	CHECK(_declared(db, "text_price", "ratio") == "<missing>");
	REQUIRE(db->execute("CREATE TABLE \"no_key\" (\"price\" INTEGER);") == OK);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "no_key", two, _keyed("id"))->get_error() == ERR_INVALID_DATA);
	REQUIRE(db->execute("CREATE TABLE \"strict_extra\" (\"id\" TEXT PRIMARY KEY NOT NULL, \"owner\" TEXT NOT NULL);") == OK);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "strict_extra", two, _keyed("id"))->get_error() == ERR_INVALID_DATA);
	_close(db);
}

TEST_CASE("[SQLiteSerializer] One write is one savepoint inside a transaction of the caller") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_savepoint.db");
	REQUIRE(db->begin_transaction() == OK);
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	CHECK(db->is_in_transaction());
	REQUIRE(db->rollback() == OK);
	CHECK_FALSE(db->has_table("items"));
	_close(db);
}

TEST_CASE("[SQLiteSerializer] Errors: database, table name, generated names, missing tables, read-only") {
	_register_classes();
	CHECK(SQLiteSerializer::try_serialize_to_table(Ref<SQLiteDatabase>(), "items", _items())->get_error() == ERR_UNCONFIGURED);
	Ref<SQLiteDatabase> closed;
	closed.instantiate();
	CHECK(SQLiteDeserializer::try_deserialize_table(closed, "items", Variant())->get_error() == ERR_UNCONFIGURED);

	Ref<SQLiteDatabase> db = _open("sqlite_module_errors.db");
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "", _items())->get_error() == ERR_INVALID_PARAMETER);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "a.b", _items())->get_error() == ERR_INVALID_PARAMETER);
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "sqlite_items", _items())->get_error() == ERR_INVALID_PARAMETER);

	TypedArray<SQLiteTestClash> clashes;
	Ref<SQLiteTestClash> clash;
	clash.instantiate();
	clashes.push_back(clash);
	const Ref<DataResult> clashed = SQLiteSerializer::try_serialize_to_table(db, "clash", clashes);
	CHECK(clashed->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(clashed->get_error_variable() == "index");
	CHECK_FALSE(db->has_table("clash"));

	TypedArray<SQLiteTestItem> target;
	CHECK(SQLiteDeserializer::try_deserialize_table_into(db, "missing", target)->get_error() == ERR_FILE_NOT_FOUND);
	REQUIRE(db->execute("CREATE TABLE \"items\" (\"id\" TEXT, \"price\" INTEGER);") == OK);
	CHECK(SQLiteDeserializer::try_deserialize_table_into(db, "items", target)->get_error() == ERR_FILE_NOT_FOUND);

	const String path = db->get_database_path();
	db->close();
	REQUIRE(db->open(path, SQLiteDatabase::OPEN_MODE_READ_ONLY) == OK);
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		const Error expected = enabled ? ERR_READ_ONLY : ERR_FILE_CANT_WRITE;
		CHECK(SQLiteSerializer::try_serialize_to_table(db, "items", _items())->get_error() == expected);
		const Ref<LoadRequest> request = SQLiteSerializer::request_serialize_to_table(db, "items", _items());
		REQUIRE(request.is_valid());
		const uint64_t start = OS::get_singleton()->get_ticks_msec();
		ERR_PRINT_OFF; // Nothing is connected to `failed`: the error is printed.
		while (request->is_running() && OS::get_singleton()->get_ticks_msec() - start < 5000) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(1000);
		}
		ERR_PRINT_ON;
		CHECK(request->get_state() == LoadRequest::STATE_FAILED);
		CHECK(request->get_error() == expected);
	}
	_close(db);
}

TEST_CASE("[SQLiteDeserializer] A 0.3.2 WITHOUT ROWID table is read in key order, without a type as plain values") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_old.db");
	REQUIRE(db->execute("CREATE TABLE \"old\" (\"label\" TEXT PRIMARY KEY, \"done\" BOOLEAN) WITHOUT ROWID;") == OK);
	REQUIRE(db->execute("INSERT INTO \"old\" VALUES ('b', 1), ('a', 0);") == OK);
	const Variant plain = SQLiteDeserializer::deserialize_table(db, "old", Variant());
	REQUIRE(plain.get_type() == Variant::ARRAY);
	const Array rows = plain;
	REQUIRE(rows.size() == 2);
	CHECK(String(Dictionary(rows[0])["label"]) == "a");
	CHECK(Dictionary(rows[1])["done"].get_type() == Variant::BOOL);

	_register_classes();
	TypedArray<SQLiteTestObjective> target;
	REQUIRE(SQLiteDeserializer::deserialize_table_into(db, "old", target) == OK);
	REQUIRE(target.size() == 2);
	CHECK(Ref<SQLiteTestObjective>(target[1])->get_label() == "b");
	CHECK(Ref<SQLiteTestObjective>(target[1])->is_done());
	_close(db);
}

TEST_CASE("[SQLiteDatabase] get_table_layout() reads the declared types back") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_layout.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
	const Ref<DataLayout> layout = db->get_table_layout("items");
	REQUIRE(layout.is_valid());
	HashMap<String, Ref<DataLayoutColumn>> by_name;
	const TypedArray<DataLayoutColumn> columns = layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		by_name[column->get_name()] = column;
	}
	REQUIRE(by_name.has("grid_size"));
	CHECK(by_name["grid_size"]->get_value_type() == Variant::VECTOR2I);
	CHECK_FALSE(by_name.has("grid_size.x"));
	CHECK(by_name["active"]->get_value_type() == Variant::BOOL);
	CHECK(by_name["kind"]->get_value_type() == Variant::INT);
	CHECK(by_name["kind"]->get_kind() == DataLayoutColumn::KIND_ENUM);
	CHECK(by_name["tint"]->get_value_type() == Variant::COLOR);
	CHECK(by_name["tags"]->get_value_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(by_name["reward"]->get_value_type() == Variant::OBJECT);
	CHECK(by_name["objectives"]->get_value_type() == Variant::ARRAY);
	CHECK(SQLiteDatabase::get_type_word(Variant::PACKED_VECTOR2_ARRAY) == "packed_vector2_array");
	CHECK(SQLiteDatabase::get_type_word(Variant::TRANSFORM2D) == "transform2d");
	_close(db);
}

TEST_CASE("[SQLiteDatabase] A held database is busy for every other call") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_busy.db");
	REQUIRE(db->execute("CREATE TABLE t (a INTEGER);") == OK);
	Ref<RefCounted> holder;
	holder.instantiate();
	db->set_held_by(holder->get_instance_id());
	CHECK(db->execute("INSERT INTO t VALUES (1);") == ERR_BUSY);
	CHECK(db->query("SELECT * FROM t;").is_empty());
	CHECK(db->get_last_error() == ERR_BUSY);
	CHECK(db->prepare("SELECT 1;").is_null());
	CHECK(db->is_in_transaction());
	CHECK(db->is_open());
	CHECK(SQLiteSerializer::try_serialize_to_table(db, "items", _items())->get_error() == ERR_BUSY);
	CHECK(SQLiteDeserializer::try_deserialize_table(db, "t", Variant())->get_error() == ERR_BUSY);
	ERR_PRINT_OFF;
	db->close();
	ERR_PRINT_ON;
	CHECK(db->is_open());
	db->set_held_by(ObjectID());
	CHECK(db->execute("INSERT INTO t VALUES (1);") == OK);
	CHECK_FALSE(db->is_in_transaction());
	_close(db);
}

TEST_CASE("[SQLiteSerializer] request_ holds the database until it has finished") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_request.db");
	// A transaction of the caller: the request fails with ERR_BUSY and holds nothing.
	REQUIRE(db->begin_transaction() == OK);
	Ref<LoadRequest> refused = SQLiteSerializer::request_serialize_to_table(db, "items", _items());
	REQUIRE(refused.is_valid());
	CHECK_FALSE(db->is_held());
	ERR_PRINT_OFF; // Nothing is connected to `failed`: the error is printed.
	MessageQueue::get_singleton()->flush();
	ERR_PRINT_ON;
	CHECK(refused->get_error() == ERR_BUSY);
	REQUIRE(db->rollback() == OK);

	Ref<LoadRequest> request = SQLiteSerializer::request_serialize_to_table(db, "items", _items(), _keyed("id"));
	REQUIRE(request.is_valid());
	CHECK(db->is_held());
	CHECK(db->execute("SELECT 1;") == ERR_BUSY);
	// Run the worker and the main-thread end; a SceneTree would do this on its own.
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (db->is_held() && OS::get_singleton()->get_ticks_msec() - start < 5000) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK_FALSE(db->is_held());
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	CHECK(db->get_row_count("items") == 3);
	CHECK_FALSE(db->is_in_transaction());
	_close(db);
}

// About 12.5 MiB of text: more than ten blocks of DataRequests::BLOCK_SIZE (1 MiB).
static TypedArray<SQLiteTestObjective> _big_objectives(const String &p_mark) {
	_register_classes();
	const String text = String("x").repeat(64 * 1024);
	TypedArray<SQLiteTestObjective> objectives;
	for (int i = 0; i < 200; i++) {
		Ref<SQLiteTestObjective> objective;
		objective.instantiate();
		objective->set_label(p_mark + text);
		objectives.push_back(objective);
	}
	return objectives;
}

static void _next_frame() {
	if (SceneTree *tree = SceneTree::get_singleton()) {
		tree->emit_signal(SNAME("process_frame"));
	}
	MessageQueue::get_singleton()->flush();
}

// Runs the steps in frames; true when a progress between 0 and 1 was seen, between two frames or, without a SceneTree, while
// the objects are built (all in one frame then). Cancels at the first one.
static bool _run_request(const Ref<SQLiteDatabase> &p_db, const Ref<LoadRequest> &p_request, bool p_cancel) {
	bool partial = false;
	SQLiteTestObjective::watched = p_request.ptr();
	SQLiteTestObjective::seen_partial = false;
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (p_db->is_held() && OS::get_singleton()->get_ticks_msec() - start < 20000) {
		_next_frame();
		const int done = p_request->get_completed_count();
		if (p_db->is_held() && done > 0 && done < p_request->get_total_count()) {
			partial = true;
			if (p_cancel && p_request->get_state() == LoadRequest::STATE_RUNNING) {
				p_request->cancel();
			}
		}
		OS::get_singleton()->delay_usec(200);
	}
	SQLiteTestObjective::watched = nullptr;
	partial = partial || SQLiteTestObjective::seen_partial;
	return partial;
}

TEST_CASE("[SQLiteSerializer] request_ works in blocks: progress by rows, cancel at a block boundary rolls back") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_blocks.db");
	// A write in blocks: the ratio is rows done / rows at the start.
	Ref<LoadRequest> write = SQLiteSerializer::request_serialize_to_table(db, "big", _big_objectives("a"));
	REQUIRE(write.is_valid());
	CHECK(_run_request(db, write, false));
	CHECK_FALSE(db->is_held());
	REQUIRE(write->get_result().is_valid());
	CHECK(write->get_result()->is_ok());
	CHECK(write->get_completed_count() == write->get_total_count());
	CHECK(db->get_row_count("big") == 200);

	// A read in blocks.
	TypedArray<SQLiteTestObjective> target;
	Ref<LoadRequest> read = SQLiteDeserializer::request_deserialize_table_into(db, "big", target);
	REQUIRE(read.is_valid());
	CHECK(_run_request(db, read, false));
	REQUIRE(read->get_result().is_valid());
	CHECK(read->get_result()->is_ok());
	CHECK(read->get_total_count() == 200);
	CHECK(read->get_completed_count() == 200);
	REQUIRE(target.size() == 200);
	CHECK(Ref<SQLiteTestObjective>(target[199])->get_label().begins_with("a"));

	// cancel() after the first rows: at most one more row is written, then ROLLBACK, then the hold ends.
	Ref<LoadRequest> canceled = SQLiteSerializer::request_serialize_to_table(db, "big", _big_objectives("b"));
	REQUIRE(canceled.is_valid());
	CHECK(_run_request(db, canceled, true));
	CHECK(canceled->get_state() == LoadRequest::STATE_CANCELED);
	CHECK_FALSE(db->is_held());
	CHECK_FALSE(db->is_in_transaction());
	CHECK(db->get_row_count("big") == 200);
	const TypedArray<Dictionary> first = db->query("SELECT substr(label, 1, 1) AS mark FROM big LIMIT 1;");
	REQUIRE(first.size() == 1);
	CHECK(String(Dictionary(first[0])["mark"]) == "a");
	_close(db);
}

// ---- Requests: the data job of LoadRequest (#2527) ----

// Frames until the request ends. Returns how often its progress rose before 1.0.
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

// 0: the steps of a build without threads, 1: worker, 2: also builds on the worker. The worker again at the end.
struct RequestMode {
	static constexpr int COUNT =
#ifdef THREADS_ENABLED
			3;
#else
			1;
#endif
	Ref<SQLiteOptions> options;

	explicit RequestMode(int p_mode) {
		DataRequests::set_use_worker(p_mode > 0);
		options.instantiate();
		options->set_build_on_worker(p_mode == 2);
	}
	~RequestMode() { DataRequests::set_use_worker(COUNT > 1); }
};

static Array _records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		records.push_back(Dictionary{ { "id", i }, { "name", vformat("Item number %d", i) } });
	}
	return records;
}

static String _first_label(const Ref<SQLiteDatabase> &p_db) {
	const TypedArray<Dictionary> rows = p_db->query("SELECT label FROM marks LIMIT 1;");
	return rows.is_empty() ? String() : String(Dictionary(rows[0])["label"]);
}

static TypedArray<SQLiteTestObjective> _marks(const String &p_label, int p_count) {
	_register_classes();
	TypedArray<SQLiteTestObjective> marks;
	for (int i = 0; i < p_count; i++) {
		Ref<SQLiteTestObjective> mark;
		mark.instantiate();
		mark->set_label(p_label);
		marks.push_back(mark);
	}
	return marks;
}

TEST_CASE("[SceneTree][SQLiteSerializer] Request: 100,000 records keep their order, the progress rises in steps (REQ-12, REQ-13, REQ-14)") {
	const RequestMode mode(0); // Without threads too, like on the web.
	Ref<SQLiteDatabase> db = _open("sqlite_request_large.db");
	const Ref<LoadRequest> save = SQLiteSerializer::request_serialize_to_table(db, "large", _records(100000));
	CHECK(save->get_kind() == LoadRequest::KIND_DATA_WRITE);
	CHECK(save->get_total_count() == 100000);
	save->set_frame_budget_msec(2);
	CHECK(_wait_for_request(save) > 1);
	CHECK(save->is_finished());
	CHECK(save->get_completed_count() == 100000);

	Array target;
	const Ref<LoadRequest> load = SQLiteDeserializer::request_deserialize_table_into(db, "large", target);
	CHECK(load->get_kind() == LoadRequest::KIND_DATA_READ);
	CHECK(load->get_total_count() == 0); // Not known before every row is read.
	load->set_frame_budget_msec(2);
	CHECK(_wait_for_request(load) > 1);
	CHECK(load->is_finished());
	CHECK(load->get_total_count() == 100000);
	CHECK(load->get_completed_count() == 100000);
	REQUIRE(target.size() == 100000);
	bool in_order = true;
	for (int i = 0; i < target.size(); i++) {
		in_order = in_order && int(Dictionary(target[i])["id"]) == i;
	}
	CHECK(in_order);
	CHECK(String(Dictionary(target[99999])["name"]) == "Item number 99999");
	_close(db);
}

TEST_CASE("[SceneTree][SQLiteSerializer] Request: the values of the start are saved, objects build on both threads (REQ-23)") {
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		Ref<SQLiteDatabase> db = _open("sqlite_request_objects.db");
		TypedArray<SQLiteTestItem> items;
		for (int idx = 0; idx < 300; idx++) {
			items.push_back(_item(vformat("item %d", idx), idx, idx % 3));
		}
		const Ref<LoadRequest> save = SQLiteSerializer::request_serialize_to_table(db, "items", items);
		CHECK(save->get_total_count() == 600); // The rows of both tables.
		Ref<SQLiteTestItem>(items[299])->set_price(-1); // Too late for the table.
		items.clear();
		_wait_for_request(save);
		CHECK(save->is_finished());

		TypedArray<SQLiteTestItem> target;
		target.push_back(_item("old", 0));
		const Ref<LoadRequest> load = SQLiteDeserializer::request_deserialize_table_into(db, "items", target, mode.options);
		CHECK(target.size() == 1); // Set in the last step.
		_wait_for_request(load);
		CHECK(load->is_finished());
		CHECK(load->get_total_count() == 300);
		REQUIRE(target.size() == 300);
		bool in_order = true;
		for (int idx = 0; idx < 300; idx++) {
			const Ref<SQLiteTestItem> item = target[idx];
			in_order = in_order && item.is_valid() && item->get_price() == idx && item->get_objectives().size() == idx % 3;
		}
		CHECK(in_order);

		// Plain records are copied too.
		Array records = _records(2);
		const Ref<LoadRequest> plain = SQLiteSerializer::request_serialize_to_table(db, "plain", records);
		Dictionary second = records[1];
		second["name"] = "late";
		_wait_for_request(plain);
		const TypedArray<Dictionary> rows = db->query("SELECT name FROM plain;");
		REQUIRE(rows.size() == 2);
		CHECK(String(Dictionary(rows[1])["name"]) == "Item number 1");
		_close(db);
	}
}

TEST_CASE("[SceneTree][SQLiteDeserializer] Request: one object, a dictionary of objects, an empty table") {
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		Ref<SQLiteDatabase> db = _open("sqlite_request_targets.db");
		REQUIRE(SQLiteSerializer::serialize_to_table(db, "solo", _item("solo", 7, 2)) == OK);
		Ref<SQLiteTestItem> item = _item("old", 1);
		_wait_for_request(SQLiteDeserializer::request_deserialize_table_into(db, "solo", item, mode.options));
		CHECK(item->get_id() == "solo");
		CHECK(item->get_price() == 7);
		CHECK(item->get_objectives().size() == 2);

		REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items(), _keyed("id")) == OK);
		TypedDictionary<String, SQLiteTestItem> by_id;
		by_id["old"] = item;
		const Ref<LoadRequest> load = SQLiteDeserializer::request_deserialize_table_into(db, "items", by_id, mode.options);
		_wait_for_request(load);
		CHECK(load->is_finished());
		CHECK(load->get_total_count() == 3); // One step per entry.
		REQUIRE(by_id.size() == 3);
		CHECK(String(by_id.get_key_at_index(0)) == "sword");
		CHECK(Ref<SQLiteTestItem>(by_id["bow"])->get_price() == 95);

		TypedArray<SQLiteTestObjective> marks = _marks("old", 1);
		REQUIRE(SQLiteSerializer::serialize_to_table(db, "marks", _marks("none", 0)) == OK);
		const Ref<LoadRequest> empty = SQLiteDeserializer::request_deserialize_table_into(db, "marks", marks, mode.options);
		_wait_for_request(empty);
		CHECK(empty->is_finished());
		CHECK(marks.is_empty());
		_close(db);
	}
}

TEST_CASE("[SceneTree][SQLiteSerializer] Request: cancel leaves the target and the table as they were (REQ-18, REQ-27, REQ-43)") {
	const RequestMode mode(0); // The first frame does a part of the work, for certain.
	Ref<SQLiteDatabase> db = _open("sqlite_request_cancel.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "marks", _marks("a", 20000)) == OK);

	TypedArray<SQLiteTestObjective> list = _marks("old", 1);
	const Variant old_mark = list[0];
	Ref<LoadRequest> request = SQLiteDeserializer::request_deserialize_table_into(db, "marks", list);
	request->set_frame_budget_msec(1);
	for (int frame = 0; frame < 1000 && request->get_completed_count() == 0; frame++) {
		_next_frame(); // Reading the rows takes the first frames.
	}
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	request->cancel();
	CHECK(db->execute("DELETE FROM marks;") == ERR_BUSY); // Not rolled back yet.
	_next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK_FALSE(db->is_held());
	CHECK_FALSE(db->is_in_transaction());
	REQUIRE(list.size() == 1);
	CHECK(list[0] == old_mark);

	request = SQLiteSerializer::request_serialize_to_table(db, "marks", _marks("b", 20000));
	request->set_frame_budget_msec(1);
	_next_frame();
	CHECK(request->is_running());
	CHECK(request->get_completed_count() > 0);
	request->cancel();
	CHECK(db->query("SELECT label FROM marks;").is_empty());
	CHECK(db->get_last_error() == ERR_BUSY);
	_next_frame();
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK_FALSE(db->is_held());
	CHECK_FALSE(db->is_in_transaction());
	CHECK(db->get_row_count("marks") == 20000);
	CHECK(_first_label(db) == "a");

	REQUIRE(SQLiteSerializer::serialize_to_table(db, "solo", _item("new", 9)) == OK);
	const Ref<SQLiteTestItem> item = _item("old", 1);
	request = SQLiteDeserializer::request_deserialize_table_into(db, "solo", item);
	request->cancel();
	_next_frame();
	_next_frame();
	CHECK_FALSE(db->is_held());
	CHECK(item->get_id() == "old");
	CHECK(item->get_price() == 1);
	_close(db);
}

TEST_CASE("[SceneTree][SQLiteSerializer] Request: every other call is busy until the request is done (REQ-27)") {
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		Ref<SQLiteDatabase> db = _open("sqlite_request_busy.db");
		const Ref<LoadRequest> save = SQLiteSerializer::request_serialize_to_table(db, "marks", _marks("a", 2000));
		CHECK(db->get_held_by() == save->get_instance_id());
		CHECK(db->execute("SELECT 1;") == ERR_BUSY);
		CHECK(SQLiteSerializer::try_serialize_to_table(db, "marks", _marks("b", 1))->get_error() == ERR_BUSY);
		TypedArray<SQLiteTestObjective> target;
		CHECK(SQLiteDeserializer::try_deserialize_table_into(db, "marks", target)->get_error() == ERR_BUSY);
		const Ref<LoadRequest> second = SQLiteDeserializer::request_deserialize_table_into(db, "marks", target);
		if (i == 0) { // A worker may be done with the save by now.
			CHECK(db->get_held_by() == save->get_instance_id()); // Refused, it does not end the hold of the first one.
		}
		ERR_PRINT_OFF;
		_wait_for_request(second);
		ERR_PRINT_ON;
		CHECK(second->get_error() == ERR_BUSY);
		_wait_for_request(save);
		CHECK(save->is_finished());
		CHECK_FALSE(db->is_held());
		CHECK(db->get_row_count("marks") == 2000);
		CHECK(_first_label(db) == "a");
		_close(db);
	}
}

TEST_CASE("[SceneTree][SQLiteDeserializer] Request: one that fails says why and changes nothing (REQ-19, REQ-43)") {
	_register_classes();
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		Ref<SQLiteDatabase> db = _open("sqlite_request_broken.db");
		const auto fails = [&](const Ref<LoadRequest> &p_request) {
			ERR_PRINT_OFF;
			_wait_for_request(p_request);
			ERR_PRINT_ON;
			CHECK(p_request->get_state() == LoadRequest::STATE_FAILED);
			CHECK_FALSE(db->is_held());
			CHECK_FALSE(db->is_in_transaction());
			REQUIRE(p_request->get_result().is_valid());
			return p_request->get_result();
		};
		TypedArray<SQLiteTestItem> list;
		list.push_back(_item("old", 1));
		Ref<DataResult> result = fails(SQLiteDeserializer::request_deserialize_table_into(db, "missing", list, mode.options));
		CHECK(result->get_error() == ERR_FILE_NOT_FOUND);
		CHECK(result->get_error_message().contains("missing"));

		// The price of the second record does not fit.
		REQUIRE(SQLiteSerializer::serialize_to_table(db, "items", _items()) == OK);
		REQUIRE(db->execute("UPDATE items SET price = 'many' WHERE id = 'shield';") == OK);
		result = fails(SQLiteDeserializer::request_deserialize_table_into(db, "items", list, mode.options));
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "[1].price");
		TypedDictionary<String, SQLiteTestItem> by_id;
		by_id["old"] = list[0];
		Ref<SQLiteOptions> keyed = mode.options->duplicate();
		keyed->set_key("id");
		CHECK(fails(SQLiteDeserializer::request_deserialize_table_into(db, "items", by_id, keyed))->get_error() == ERR_INVALID_DATA);
		CHECK(by_id.size() == 1);
		CHECK(by_id.has("old"));

		// The id fits and the price does not: the id goes back, in a direct call too.
		const Ref<SQLiteTestItem> item = _item("old", 1);
		CHECK(fails(SQLiteDeserializer::request_deserialize_table_into(db, "items", item, mode.options))->get_error() == ERR_INVALID_DATA); // Three rows.
		REQUIRE(SQLiteSerializer::serialize_to_table(db, "solo", _item("new", 9)) == OK);
		REQUIRE(db->execute("UPDATE solo SET price = 'many';") == OK);
		result = fails(SQLiteDeserializer::request_deserialize_table_into(db, "solo", item, mode.options));
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_variable() == "price");
		CHECK(SQLiteDeserializer::try_deserialize_table_into(db, "solo", item)->get_error() == ERR_INVALID_DATA);
		CHECK(item->get_id() == "old");
		CHECK(item->get_price() == 1);
		REQUIRE(list.size() == 1);
		CHECK(Ref<SQLiteTestItem>(list[0])->get_id() == "old");

		// A save that fails halfway: the key of the last row is there already.
		REQUIRE(SQLiteSerializer::serialize_to_table(db, "keyed", _items(), _keyed("id")) == OK);
		TypedArray<SQLiteTestItem> twice;
		twice.push_back(_item("new", 1));
		twice.push_back(_item("new", 2));
		result = fails(SQLiteSerializer::request_serialize_to_table(db, "keyed", twice, _keyed("id")));
		CHECK(result->get_error() == ERR_INVALID_DATA);
		CHECK(result->get_error_message().contains("keyed"));
		CHECK(db->get_row_count("keyed") == 3);
		_close(db);
	}
}

TEST_CASE("[SceneTree][SQLiteDeserializer] Request: nodes are built on the main thread and freed when the load fails") {
	_register_classes();
	for (int i = 0; i < RequestMode::COUNT; i++) {
		CAPTURE(i);
		const RequestMode mode(i);
		Ref<SQLiteDatabase> db = _open("sqlite_request_nodes.db");
		REQUIRE(db->execute("CREATE TABLE nodes (key TEXT PRIMARY KEY NOT NULL, price INTEGER);") == OK);
		REQUIRE(db->execute("INSERT INTO nodes VALUES ('a', 1), ('b', 2), ('c', 'many');") == OK);
		TypedArray<SQLiteTestNode> nodes;
		TypedDictionary<String, SQLiteTestNode> by_key;
		SQLiteTestNode::made_on_worker = 0;
		const int before = SQLiteTestNode::alive;
		for (const Variant &target : { Variant(nodes), Variant(by_key) }) {
			const Ref<LoadRequest> broken = SQLiteDeserializer::request_deserialize_table_into(db, "nodes", target, mode.options);
			ERR_PRINT_OFF;
			_wait_for_request(broken);
			ERR_PRINT_ON;
			CHECK(broken->get_error() == ERR_INVALID_DATA);
			CHECK(SQLiteTestNode::alive == before);
		}
		REQUIRE(db->execute("UPDATE nodes SET price = 3 WHERE key = 'c';") == OK);
		_wait_for_request(SQLiteDeserializer::request_deserialize_table_into(db, "nodes", nodes, mode.options));
		REQUIRE(nodes.size() == 3);
		CHECK(SQLiteTestNode::alive == before + 3);
		CHECK(SQLiteTestNode::made_on_worker == 0);
		CHECK(Object::cast_to<SQLiteTestNode>(nodes[2])->get_price() == 3);
		for (const Variant &node : nodes) {
			memdelete(Object::cast_to<SQLiteTestNode>(node));
		}
		_close(db);
	}
}

// Writes a SQLiteTestObjective as its label.
class SQLiteLabelConverter : public Object {
	GDCLASS(SQLiteLabelConverter, Object);

public:
	Variant to_values(const Variant &p_object) { return Ref<SQLiteTestObjective>(p_object)->get_label(); }
	Variant from_values(const Variant &p_values) {
		Ref<SQLiteTestObjective> objective;
		objective.instantiate();
		objective->set_label(p_values);
		return objective;
	}
};

TEST_CASE("[SQLiteSerializer] A converter that writes a text needs no inner table (REQ-40)") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_converter.db");
	const TypedArray<SQLiteTestItem> items = _items();
	DataMapper *mapper = DataMapper::get_singleton();
	SQLiteLabelConverter converter;
	REQUIRE(mapper->register_converter("SQLiteTestObjective", callable_mp(&converter, &SQLiteLabelConverter::to_values), callable_mp(&converter, &SQLiteLabelConverter::from_values)) == OK);
	const Error saved = SQLiteSerializer::serialize_to_table(db, "items", items);
	TypedArray<SQLiteTestItem> back;
	const Error loaded = SQLiteDeserializer::deserialize_table_into(db, "items", back);
	mapper->unregister_converter("SQLiteTestObjective");
	CHECK(saved == OK);
	CHECK(loaded == OK);
	REQUIRE(back.size() == 3);
	const TypedArray<SQLiteTestObjective> objectives = Ref<SQLiteTestItem>(back[0])->get_objectives();
	REQUIRE(objectives.size() == 2);
	CHECK(Ref<SQLiteTestObjective>(objectives[1])->get_label() == "sword-1");
	_close(db);
}

TEST_CASE("[SQLiteSerializer] A TimeSpan and a DateTime of an object round-trip as text") {
	Ref<SQLiteDatabase> db = _open("sqlite_module_time.db");
	REQUIRE(SQLiteSerializer::serialize_to_table(db, "timers", DataTimeItem::create_records()) == OK);
	CHECK(_declared(db, "timers", "wait") == "TEXT time_span");
	CHECK(_declared(db, "timers", "at") == "TEXT date_time");
	TypedArray<DataTimeItem> back;
	CHECK(SQLiteDeserializer::deserialize_table_into(db, "timers", back) == OK);
	CHECK(DataTimeItem::are_records(back));
	_close(db);
}

} // namespace TestSQLiteModule
