/**************************************************************************/
/*  test_binary_layout.h                                                  */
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

#include "../binary_layout.h"
#include "../binary_record_deserializer.h"
#include "../binary_record_options.h"
#include "../binary_record_reader.h"
#include "../binary_record_serializer.h"
#include "../binary_record_writer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For gdscript.

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace TestBinaryLayout {

// An object inside a record. A RefCounted: an engine Resource class would be stored as its path.
class BinaryTestReward : public RefCounted {
	GDCLASS(BinaryTestReward, RefCounted);

	int64_t gold = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_gold", "gold"), &BinaryTestReward::set_gold);
		ClassDB::bind_method(D_METHOD("get_gold"), &BinaryTestReward::get_gold);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "gold"), "set_gold", "get_gold");
	}

public:
	void set_gold(int64_t p_gold) { gold = p_gold; }
	int64_t get_gold() const { return gold; }
};

// One element of a list of objects inside a record.
class BinaryTestEffect : public RefCounted {
	GDCLASS(BinaryTestEffect, RefCounted);

	String label;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_label", "label"), &BinaryTestEffect::set_label);
		ClassDB::bind_method(D_METHOD("get_label"), &BinaryTestEffect::get_label);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "label"), "set_label", "get_label");
	}

public:
	void set_label(const String &p_label) { label = p_label; }
	String get_label() const { return label; }
};

// A flat part of the test item: an int, a text, a value with parts, a color, an object, a list of simple values.
class BinaryTestItem : public Resource {
	GDCLASS(BinaryTestItem, Resource);

	String id;
	int64_t score = 0;
	Vector2 position;
	Color tint;
	Ref<BinaryTestReward> reward;
	PackedStringArray tags;
	TypedArray<BinaryTestEffect> effects;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_id", "id"), &BinaryTestItem::set_id);
		ClassDB::bind_method(D_METHOD("get_id"), &BinaryTestItem::get_id);
		ClassDB::bind_method(D_METHOD("set_score", "score"), &BinaryTestItem::set_score);
		ClassDB::bind_method(D_METHOD("get_score"), &BinaryTestItem::get_score);
		ClassDB::bind_method(D_METHOD("set_position", "position"), &BinaryTestItem::set_position);
		ClassDB::bind_method(D_METHOD("get_position"), &BinaryTestItem::get_position);
		ClassDB::bind_method(D_METHOD("set_tint", "tint"), &BinaryTestItem::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &BinaryTestItem::get_tint);
		ClassDB::bind_method(D_METHOD("set_reward", "reward"), &BinaryTestItem::set_reward);
		ClassDB::bind_method(D_METHOD("get_reward"), &BinaryTestItem::get_reward);
		ClassDB::bind_method(D_METHOD("set_tags", "tags"), &BinaryTestItem::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &BinaryTestItem::get_tags);
		ClassDB::bind_method(D_METHOD("set_effects", "effects"), &BinaryTestItem::set_effects);
		ClassDB::bind_method(D_METHOD("get_effects"), &BinaryTestItem::get_effects);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "id"), "set_id", "get_id");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "score"), "set_score", "get_score");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position"), "set_position", "get_position");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "reward", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT, "BinaryTestReward"), "set_reward", "get_reward");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "effects", PROPERTY_HINT_ARRAY_TYPE, "BinaryTestEffect"), "set_effects", "get_effects");
	}

public:
	void set_id(const String &p_id) { id = p_id; }
	String get_id() const { return id; }
	void set_score(int64_t p_score) { score = p_score; }
	int64_t get_score() const { return score; }
	void set_position(const Vector2 &p_position) { position = p_position; }
	Vector2 get_position() const { return position; }
	void set_tint(const Color &p_tint) { tint = p_tint; }
	Color get_tint() const { return tint; }
	void set_reward(const Ref<BinaryTestReward> &p_reward) { reward = p_reward; }
	Ref<BinaryTestReward> get_reward() const { return reward; }
	void set_tags(const PackedStringArray &p_tags) { tags = p_tags; }
	PackedStringArray get_tags() const { return tags; }
	void set_effects(const TypedArray<BinaryTestEffect> &p_effects) { effects = p_effects; }
	TypedArray<BinaryTestEffect> get_effects() const { return effects; }

	static void ensure_registered() {
		if (!ClassDB::class_exists("BinaryTestItem")) {
			GDREGISTER_CLASS(BinaryTestReward);
			GDREGISTER_CLASS(BinaryTestEffect);
			GDREGISTER_CLASS(BinaryTestItem);
		}
	}
};

static Ref<BinaryTestItem> _item(const String &p_id, int64_t p_score, bool p_reward = false) {
	BinaryTestItem::ensure_registered();
	Ref<BinaryTestItem> item;
	item.instantiate();
	item->set_id(p_id);
	item->set_score(p_score);
	item->set_position(Vector2(1.5, -2));
	item->set_tint(Color(0.25, 0.5, 0.75, 1));
	item->set_tags(PackedStringArray({ "melee", "metal" }));
	if (p_reward) {
		Ref<BinaryTestReward> reward;
		reward.instantiate();
		reward->set_gold(50);
		item->set_reward(reward);
	}
	return item;
}

static Ref<BinaryLayout> _kinds_layout() {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("a", BinaryLayout::FIELD_INT8);
	layout->add_field("b", BinaryLayout::FIELD_UINT16);
	layout->add_field("c", BinaryLayout::FIELD_INT32);
	layout->add_field("d", BinaryLayout::FIELD_UINT64);
	layout->add_field("e", BinaryLayout::FIELD_FLOAT32);
	layout->add_field("f", BinaryLayout::FIELD_FLOAT64);
	layout->add_field("g", BinaryLayout::FIELD_BOOL);
	layout->add_field("h", BinaryLayout::FIELD_TEXT, 8);
	layout->add_field("i", BinaryLayout::FIELD_VECTOR2);
	layout->add_field("j", BinaryLayout::FIELD_VECTOR3);
	layout->add_field("k", BinaryLayout::FIELD_COLOR);
	return layout;
}

TEST_CASE("[BinaryLayout] The fields have fixed sizes and offsets in order") {
	CHECK(sizeof(BinaryLayout::Field) == 16);
	const Ref<BinaryLayout> layout = _kinds_layout();
	CHECK(layout->get_field_count() == 11);
	CHECK(layout->get_field_offset(0) == 0);
	CHECK(layout->get_field_offset(1) == 1);
	CHECK(layout->get_field_offset(2) == 3);
	CHECK(layout->get_field_offset(3) == 7);
	CHECK(layout->get_field_offset(7) == 7 + 8 + 4 + 8 + 1);
	// 1 + 2 + 4 + 8 + 4 + 8 + 1 + 8 + 8 + 12 + 16
	CHECK(layout->get_record_size() == 72);
	CHECK(layout->find_field("H") == 7);
	CHECK(layout->find_field("missing") == -1);
	layout->remove_field(0);
	CHECK(layout->get_field_offset(0) == 0);
	CHECK(layout->get_record_size() == 71);
}

TEST_CASE("[BinaryLayout] Names are unique in any case, text sizes are checked") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	CHECK(layout->add_field("max_hp", BinaryLayout::FIELD_INT32) == OK);
	ERR_PRINT_OFF;
	CHECK(layout->add_field("MaxHp", BinaryLayout::FIELD_INT32) == ERR_DUPLICATE_SYMBOL);
	CHECK(layout->add_field("", BinaryLayout::FIELD_INT32) == ERR_INVALID_PARAMETER);
	CHECK(layout->add_field("text", BinaryLayout::FIELD_TEXT, 70000) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(layout->set_text_size("max_hp", 4) == ERR_INVALID_PARAMETER);
	CHECK(layout->set_text_size("nothing", 4) == ERR_DOES_NOT_EXIST);
	ERR_PRINT_ON;
	CHECK(layout->add_field("text", BinaryLayout::FIELD_TEXT) == OK);
	CHECK(layout->get_field_size(1) == BinaryLayout::DEFAULT_TEXT_SIZE);
	CHECK(layout->set_text_size("text", 16) == OK);
	CHECK(layout->get_record_size() == 4 + 16);
	// Only a text has a size of its own.
	CHECK(layout->set_field_size(0, 99) == OK);
	CHECK(layout->get_field_size(0) == 4);
	CHECK(layout->set_field_kind(0, BinaryLayout::FIELD_INT8) == OK);
	CHECK(layout->get_record_size() == 1 + 16);
}

TEST_CASE("[BinaryLayout] A layout that holds itself is refused") {
	Ref<BinaryLayout> outer;
	outer.instantiate();
	Ref<BinaryLayout> inner;
	inner.instantiate();
	TypedDictionary<StringName, BinaryLayout> layouts;
	layouts[StringName("effects")] = inner;
	outer->set_inner_layouts(layouts);
	CHECK(outer->get_inner_layouts().size() == 1);
	TypedDictionary<StringName, BinaryLayout> cycle;
	cycle[StringName("outer")] = outer;
	ERR_PRINT_OFF;
	inner->set_inner_layouts(cycle);
	ERR_PRINT_ON;
	CHECK(inner->get_inner_layouts().is_empty());
}

TEST_CASE("[BinaryLayout] A layout from a class: kinds, an object inside and a list of objects") {
	BinaryTestItem::ensure_registered();
	const Ref<BinaryLayout> layout = BinaryLayout::create_from_class(String("BinaryTestItem"));
	REQUIRE(layout.is_valid());
	CHECK(layout->find_field("id") >= 0);
	CHECK(layout->get_field_kind(layout->find_field("id")) == BinaryLayout::FIELD_TEXT);
	CHECK(layout->get_field_kind(layout->find_field("score")) == BinaryLayout::FIELD_INT64);
	CHECK(layout->get_field_kind(layout->find_field("position")) == BinaryLayout::FIELD_VECTOR2);
	CHECK(layout->get_field_kind(layout->find_field("tint")) == BinaryLayout::FIELD_COLOR);
	CHECK(layout->get_field_kind(layout->find_field("reward")) == BinaryLayout::FIELD_OBJECT);
	CHECK(layout->get_field_kind(layout->find_field("reward.gold")) == BinaryLayout::FIELD_INT64);
	CHECK(layout->get_field_kind(layout->find_field("tags")) == BinaryLayout::FIELD_TEXT);
	CHECK(layout->find_field("index") >= 0);
	REQUIRE(layout->get_inner_layouts().has(StringName("effects")));
	const Ref<BinaryLayout> effects = layout->get_inner_layouts()[StringName("effects")];
	REQUIRE(effects.is_valid());
	CHECK(effects->find_field("parent") >= 0);
	CHECK(effects->find_field("label") >= 0);
	// Not a field kind: no layout and no crash.
	ERR_PRINT_OFF;
	CHECK(BinaryLayout::create_from_class(Variant()).is_null());
	ERR_PRINT_ON;
}

#ifdef MODULE_GDSCRIPT_ENABLED
TEST_CASE("[BinaryLayout] A layout from a script class keeps the fields of its inner list of script objects") {
	// The list is typed with a script class: its inner layout takes the variables of that class, not of Resource.
	GDScriptLanguage::get_singleton()->init();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String effect_path = "user://test_binary_layout_effect.gd";
	{
		Ref<FileAccess> file = FileAccess::open(effect_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("class_name BinaryTestScriptEffect\nextends Resource\n@export var label: String\n@export var power: int\n");
	}
	ScriptServer::add_global_class("BinaryTestScriptEffect", "Resource", "GDScript", effect_path, false, false);
	Ref<GDScript> item = memnew(GDScript);
	item->set_source_code("extends Resource\n@export var id: int\n@export var effects: Array[BinaryTestScriptEffect] = []\n");
	ERR_PRINT_OFF;
	const Error error = item->reload();
	ERR_PRINT_ON;
	CHECK(error == OK);
	if (error == OK) {
		const Ref<BinaryLayout> layout = BinaryLayout::create_from_class(item);
		REQUIRE(layout.is_valid());
		CHECK(layout->find_field("id") >= 0);
		REQUIRE(layout->get_inner_layouts().has(StringName("effects")));
		const Ref<BinaryLayout> effects = layout->get_inner_layouts()[StringName("effects")];
		REQUIRE(effects.is_valid());
		CHECK(effects->find_field("parent") >= 0);
		CHECK(effects->get_field_kind(effects->find_field("label")) == BinaryLayout::FIELD_TEXT);
		CHECK(effects->get_field_kind(effects->find_field("power")) == BinaryLayout::FIELD_INT64);
		CHECK(effects->get_field_count() == 3);
	}
	ScriptServer::remove_global_class("BinaryTestScriptEffect");
	DirAccess::remove_absolute(effect_path);
}
#endif // MODULE_GDSCRIPT_ENABLED

TEST_CASE("[BinaryLayout] A layout from records leaves out a variable of type Nil with a warning (#868 no. 19)") {
	// Node records without a script carry `script` = null: no field kind holds it, the other variables stay.
	Dictionary record;
	record["name"] = "Spawn0";
	record["position"] = Vector2(1, 2);
	record["script"] = Variant();
	record["meta"] = Variant();
	const Ref<DataLayout> source = DataLayout::create_from_record(record);
	REQUIRE(source.is_valid());
	// The warning names every dropped variable, so I see what the file leaves out.
	struct WarningCatcher {
		ErrorHandlerList handler;
		PackedStringArray warnings;
		static void catch_message(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
			if (p_type == ERR_HANDLER_WARNING) {
				((WarningCatcher *)p_self)->warnings.push_back(String::utf8(p_error));
			}
		}
	} catcher;
	catcher.handler.errfunc = &WarningCatcher::catch_message;
	catcher.handler.userdata = &catcher;
	add_error_handler(&catcher.handler);
	ERR_PRINT_OFF;
	const Ref<BinaryLayout> layout = BinaryLayout::create_from_data_layout(source);
	ERR_PRINT_ON;
	remove_error_handler(&catcher.handler);
	REQUIRE(catcher.warnings.size() == 1);
	CHECK(catcher.warnings[0].contains("type Nil"));
	CHECK(catcher.warnings[0].contains("\"script\""));
	CHECK(catcher.warnings[0].contains("\"meta\""));
	CHECK_FALSE(catcher.warnings[0].contains("\"name\""));
	REQUIRE(layout.is_valid());
	CHECK(layout->find_field("meta") < 0);
	CHECK(layout->find_field("script") < 0);
	CHECK(layout->get_field_kind(layout->find_field("name")) == BinaryLayout::FIELD_TEXT);
	CHECK(layout->get_field_kind(layout->find_field("position")) == BinaryLayout::FIELD_VECTOR2);
	CHECK(layout->get_field_count() == 2);
}

TEST_CASE("[BinaryRecord] Every kind round-trips through the writer and the reader, little-endian") {
	const Ref<BinaryLayout> layout = _kinds_layout();
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
	Dictionary record;
	record["a"] = -5;
	record["b"] = 65535;
	record["c"] = -2000000000;
	record["d"] = int64_t(1) << 62;
	record["e"] = 0.5;
	record["f"] = 0.1;
	record["g"] = true;
	record["h"] = String::utf8("ab\xC3\xA4");
	record["i"] = Vector2(1, 2);
	record["j"] = Vector3(1, 2, 3);
	record["k"] = Color(0.25, 0.5, 0.75, 1);
	CHECK(writer->write_record(record) == OK);
	CHECK(writer->write_record(record) == OK);
	CHECK(writer->close() == OK);
	const PackedByteArray bytes = writer->get_bytes();
	CHECK(bytes.size() == 144);
	CHECK(bytes[0] == 0xFB);
	CHECK(bytes[1] == 0xFF);
	CHECK(bytes[2] == 0xFF);
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(bytes, layout);
	REQUIRE(reader->is_open());
	CHECK(reader->get_record_count() == 2);
	const Dictionary back = reader->read_record();
	CHECK(back["a"] == Variant(-5));
	CHECK(back["b"] == Variant(65535));
	CHECK(back["c"] == Variant(-2000000000));
	CHECK(back["d"] == Variant(int64_t(1) << 62));
	CHECK(back["e"] == Variant(0.5));
	CHECK(double(back["f"]) == 0.1);
	CHECK(back["g"] == Variant(true));
	CHECK(back["h"] == Variant(String::utf8("ab\xC3\xA4")));
	CHECK(back["i"] == Variant(Vector2(1, 2)));
	CHECK(back["j"] == Variant(Vector3(1, 2, 3)));
	CHECK(back["k"] == Variant(Color(0.25, 0.5, 0.75, 1)));
	CHECK(!reader->is_eof());
	reader->read_record();
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
}

TEST_CASE("[BinaryRecord] The reader seeks to a record and reports a file of the wrong size") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("n", BinaryLayout::FIELD_INT32);
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
	for (int i = 0; i < 1000; i++) {
		Dictionary record;
		record["n"] = i;
		writer->write_record(record);
	}
	writer->close();
	const PackedByteArray bytes = writer->get_bytes();
	CHECK(bytes.size() == 4000);
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(bytes, layout);
	CHECK(reader->get_record_count() == 1000);
	CHECK(reader->seek_record(999) == OK);
	CHECK(reader->get_record_index() == 999);
	CHECK(Dictionary(reader->read_record())["n"] == Variant(999));
	CHECK(reader->seek_record(1000) == OK);
	CHECK(reader->is_eof());
	CHECK(reader->seek_record(1001) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(reader->seek_record(0) == OK);
	CHECK(reader->read_records(3).size() == 3);

	PackedByteArray odd = bytes;
	odd.push_back(1);
	const Ref<BinaryRecordReader> broken = BinaryRecordReader::open_bytes(odd, layout);
	CHECK(!broken->is_open());
	CHECK(broken->get_result()->get_error() == ERR_FILE_CORRUPT);
	const Ref<BinaryRecordReader> empty = BinaryRecordReader::open_bytes(PackedByteArray(), layout);
	CHECK(empty->is_open());
	CHECK(empty->get_record_count() == 0);
	CHECK(empty->get_result()->is_ok());
	Ref<BinaryLayout> no_fields;
	no_fields.instantiate();
	CHECK(BinaryRecordReader::open_bytes(bytes, no_fields)->get_result()->get_error() == ERR_UNCONFIGURED);
}

TEST_CASE("[BinaryRecord] A bad bool byte, a bad text and a uint64 above int64 fail on reading") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("flag", BinaryLayout::FIELD_BOOL);
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(PackedByteArray({ 7 }), layout);
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->get_error() == ERR_INVALID_DATA);
	CHECK(reader->get_result()->get_error_line() == 1);
	layout->clear();
	layout->add_field("text", BinaryLayout::FIELD_TEXT, 4);
	reader = BinaryRecordReader::open_bytes(PackedByteArray({ 0xC3, 0x28, 0, 0 }), layout);
	ERR_PRINT_OFF; // The text is no UTF-8.
	reader->read_record();
	ERR_PRINT_ON;
	CHECK(reader->get_result()->get_error() == ERR_INVALID_DATA);
	layout->clear();
	layout->add_field("big", BinaryLayout::FIELD_UINT64);
	reader = BinaryRecordReader::open_bytes(PackedByteArray({ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }), layout);
	reader->read_record();
	CHECK(reader->get_result()->get_error() == ERR_INVALID_DATA);
}

TEST_CASE("[BinaryRecord] A value that does not fit stops the writer, nothing is clamped") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("small", BinaryLayout::FIELD_INT8);
	layout->add_field("text", BinaryLayout::FIELD_TEXT, 4);
	Dictionary record;
	record["small"] = 128;
	record["text"] = "ok";
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
	CHECK(writer->write_record(record) == ERR_INVALID_DATA);
	CHECK(writer->write_record(record) == ERR_INVALID_DATA);
	record["small"] = 127;
	record["text"] = "toolong";
	writer = BinaryRecordWriter::open_bytes(layout);
	CHECK(writer->write_record(record) == ERR_INVALID_DATA);
	// truncate cuts at a character border: "a" and the two bytes of U+00E4 do not fit 4 bytes together with "bc".
	layout->set_truncate(true);
	record["text"] = String::utf8("abc\xC3\xA4");
	writer = BinaryRecordWriter::open_bytes(layout);
	CHECK(writer->write_record(record) == OK);
	writer->close();
	const Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(writer->get_bytes(), layout);
	CHECK(Dictionary(reader->read_record())["text"] == Variant("abc"));
}

TEST_CASE("[BinaryRecord] A missing field is zero bytes with a warning, an unknown key is skipped with a warning") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("a", BinaryLayout::FIELD_INT16);
	layout->add_field("b", BinaryLayout::FIELD_INT16);
	Dictionary record;
	record["a"] = 1;
	record["zzz"] = 5;
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
	CHECK(writer->write_record(record) == OK);
	writer->close();
	CHECK(writer->get_bytes() == PackedByteArray({ 1, 0, 0, 0 }));
	CHECK(writer->get_result()->get_warnings().size() == 2);
}

TEST_CASE("[BinaryRecord] A writer over a file renames a temp file and keeps the old file after an error") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("n", BinaryLayout::FIELD_INT32);
	const String path = TestUtils::get_temp_path("test_binary_layout_writer.bin");
	{
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		Dictionary record;
		record["n"] = 7;
		writer->write_record(record);
		CHECK(FileAccess::exists(path + ".tmp"));
		CHECK(writer->close() == OK);
	}
	CHECK(FileAccess::get_file_as_bytes(path) == PackedByteArray({ 7, 0, 0, 0 }));
	CHECK(!FileAccess::exists(path + ".tmp"));
	{
		// A named write over an existing file: the forced flush in close() writes all records.
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		Dictionary record;
		record["n"] = 9;
		writer->write_record(record);
		writer->write_record(record);
		CHECK(writer->close() == OK);
	}
	CHECK(FileAccess::get_file_as_bytes(path) == PackedByteArray({ 9, 0, 0, 0, 9, 0, 0, 0 }));
	{
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		Dictionary record;
		record["n"] = Variant("text");
		CHECK(writer->write_record(record) == ERR_INVALID_DATA);
		CHECK(writer->close() == ERR_INVALID_DATA);
	}
	CHECK(FileAccess::get_file_as_bytes(path) == PackedByteArray({ 9, 0, 0, 0, 9, 0, 0, 0 }));
	CHECK(!FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}

// The layout of the test item without its list: one table.
static Ref<BinaryLayout> _flat_layout() {
	BinaryTestItem::ensure_registered();
	Ref<BinaryLayout> layout = BinaryLayout::create_from_class(String("BinaryTestItem"));
	layout->set_inner_layouts(TypedDictionary<StringName, BinaryLayout>());
	layout->remove_field(layout->find_field("index"));
	layout->set_text_size("id", 16);
	return layout;
}

static void _check_item(const Ref<BinaryTestItem> &p_item, const String &p_id, int64_t p_score, bool p_reward) {
	REQUIRE(p_item.is_valid());
	CHECK(p_item->get_id() == p_id);
	CHECK(p_item->get_score() == p_score);
	CHECK(p_item->get_position() == Vector2(1.5, -2));
	CHECK(p_item->get_tint() == Color(0.25, 0.5, 0.75, 1));
	CHECK(p_item->get_tags() == PackedStringArray({ "melee", "metal" }));
	if (p_reward) {
		REQUIRE(p_item->get_reward().is_valid());
		CHECK(p_item->get_reward()->get_gold() == 50);
	} else {
		CHECK(p_item->get_reward().is_null());
	}
}

TEST_CASE("[BinaryRecord] Typed objects round-trip without a type marker: parts, color, object inside, list of texts") {
	const Ref<BinaryLayout> layout = _flat_layout();
	TypedArray<BinaryTestItem> items;
	items.push_back(_item("first_blood", 3, true));
	items.push_back(_item("survivor", -1, false));
	const PackedByteArray bytes = BinaryRecordSerializer::serialize(items, layout);
	// id 16, score 8, position 8, tint 16, reward 1 + reward.gold 8, tags 32 (the list `effects` has no field: skipped).
	CHECK(layout->get_record_size() == 16 + 8 + 8 + 16 + 1 + 8 + 32);
	CHECK(bytes.size() == 2 * layout->get_record_size());
	// No header and no type: the first bytes are the text of the first id.
	CHECK(bytes[0] == 'f');
	CHECK(bytes[16] == 3);

	TypedArray<BinaryTestItem> back;
	CHECK(BinaryRecordDeserializer::deserialize_into(bytes, back, layout) == OK);
	REQUIRE(back.size() == 2);
	_check_item(back[0], "first_blood", 3, true);
	_check_item(back[1], "survivor", -1, false);

	const Variant built = BinaryRecordDeserializer::deserialize(bytes, TypedArray<BinaryTestItem>(), layout);
	CHECK(Array(built).size() == 2);
	// type = null: the flat records as the reader gives them.
	const Array flat = BinaryRecordDeserializer::deserialize(bytes, Variant(), layout);
	REQUIRE(flat.size() == 2);
	CHECK(Dictionary(flat[0])["reward"] == Variant(true));
	CHECK(Dictionary(flat[1])["reward"].get_type() == Variant::NIL);
	CHECK(!Dictionary(flat[1]).has("reward.gold"));
	CHECK(Dictionary(flat[0])["reward.gold"] == Variant(50));
}

TEST_CASE("[BinaryRecord] A file call writes one file and reads it back, an empty list is an empty file") {
	const Ref<BinaryLayout> layout = _flat_layout();
	const String path = TestUtils::get_temp_path("test_binary_layout_items.bin");
	TypedArray<BinaryTestItem> items;
	items.push_back(_item("first_blood", 3, true));
	REQUIRE(BinaryRecordSerializer::serialize_to_file(path, items, layout) == OK);
	CHECK(FileAccess::get_file_as_bytes(path).size() == layout->get_record_size());
	TypedArray<BinaryTestItem> back;
	CHECK(BinaryRecordDeserializer::deserialize_from_file_into(path, back, layout) == OK);
	REQUIRE(back.size() == 1);
	_check_item(back[0], "first_blood", 3, true);
	// Seek to a record of the file.
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open(path, layout);
	CHECK(reader->get_record_count() == 1);
	CHECK(Dictionary(reader->read_record())["id"] == Variant("first_blood"));
	reader.unref();
	CHECK(BinaryRecordSerializer::serialize_to_file(path, TypedArray<BinaryTestItem>(), layout) == OK);
	CHECK(FileAccess::get_file_as_bytes(path).is_empty());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryRecord] A list of objects is its own table and its own file, linked by parent") {
	BinaryTestItem::ensure_registered();
	const Ref<BinaryLayout> layout = BinaryLayout::create_from_class(String("BinaryTestItem"));
	REQUIRE(layout.is_valid());
	layout->set_text_size("id", 16);
	TypedArray<BinaryTestItem> items;
	Ref<BinaryTestItem> first = _item("first_blood", 3, true);
	Ref<BinaryTestEffect> burn;
	burn.instantiate();
	burn->set_label("burn");
	Ref<BinaryTestEffect> freeze;
	freeze.instantiate();
	freeze->set_label("freeze");
	TypedArray<BinaryTestEffect> effects;
	effects.push_back(burn);
	effects.push_back(freeze);
	first->set_effects(effects);
	items.push_back(first);
	items.push_back(_item("survivor", 1, false));

	// Text calls refuse a layout with inner layouts.
	ERR_PRINT_OFF;
	CHECK(BinaryRecordSerializer::serialize(items, layout).is_empty());
	CHECK(BinaryRecordSerializer::try_serialize(items, layout)->get_error() == ERR_INVALID_PARAMETER);
	CHECK(BinaryRecordDeserializer::try_deserialize(PackedByteArray(), Variant(), layout)->get_error() == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;

	const Dictionary tables = BinaryRecordSerializer::serialize_tables(items, layout);
	REQUIRE(tables.size() == 2);
	CHECK(tables.has("data"));
	CHECK(tables.has("data.effects"));
	TypedArray<BinaryTestItem> from_tables;
	CHECK(BinaryRecordDeserializer::deserialize_tables_into(tables, from_tables, layout) == OK);
	REQUIRE(from_tables.size() == 2);
	_check_item(from_tables[0], "first_blood", 3, true);
	CHECK(Ref<BinaryTestItem>(from_tables[0])->get_effects().size() == 2);
	CHECK(Ref<BinaryTestEffect>(Ref<BinaryTestItem>(from_tables[0])->get_effects()[1])->get_label() == "freeze");
	CHECK(Ref<BinaryTestItem>(from_tables[1])->get_effects().is_empty());

	const String path = TestUtils::get_temp_path("test_binary_layout_list.bin");
	const String inner_path = TestUtils::get_temp_path("test_binary_layout_list.effects.bin");
	REQUIRE(BinaryRecordSerializer::serialize_to_file(path, items, layout) == OK);
	CHECK(FileAccess::exists(path));
	CHECK(FileAccess::exists(inner_path));
	CHECK(!FileAccess::exists(path + ".tmp"));
	TypedArray<BinaryTestItem> from_files;
	CHECK(BinaryRecordDeserializer::deserialize_from_file_into(path, from_files, layout) == OK);
	REQUIRE(from_files.size() == 2);
	CHECK(Ref<BinaryTestItem>(from_files[0])->get_effects().size() == 2);

	// A missing inner file is an error.
	DirAccess::remove_absolute(inner_path);
	const Ref<DataResult> missing = BinaryRecordDeserializer::try_deserialize_from_file_into(path, from_files, layout);
	CHECK(missing->get_error() == ERR_FILE_NOT_FOUND);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryRecord] Errors: no layout, a wrong file, a key that is no field, a class variable named like a generated field") {
	const Ref<BinaryLayout> layout = _flat_layout();
	TypedArray<BinaryTestItem> items;
	items.push_back(_item("a", 1, false));
	CHECK(BinaryRecordSerializer::try_serialize(items, Ref<BinaryLayout>())->get_error() == ERR_INVALID_PARAMETER);
	CHECK(BinaryRecordDeserializer::try_deserialize(PackedByteArray(), Variant(), Ref<BinaryLayout>())->get_error() == ERR_INVALID_PARAMETER);
	Ref<BinaryRecordOptions> options;
	options.instantiate();
	options->set_key("nothing");
	CHECK(BinaryRecordSerializer::try_serialize(items, layout, options)->get_error() == ERR_INVALID_PARAMETER);
	// A file of another layout: bytes are left over.
	const PackedByteArray odd = PackedByteArray({ 1, 2, 3 });
	const Ref<DataResult> wrong = BinaryRecordDeserializer::try_deserialize(odd, Variant(), layout);
	CHECK(wrong->get_error() == ERR_FILE_CORRUPT);
	CHECK(BinaryRecordDeserializer::try_deserialize_from_file_into(TestUtils::get_temp_path("no_such_binary_layout_file.bin"), items, layout)->get_error() == ERR_FILE_NOT_FOUND);
	// A variable called like a generated column (key, index, parent, value) stops the call and names the variable.
	Array records;
	Dictionary record;
	record["id"] = "a";
	record["value"] = 1;
	records.push_back(record);
	Ref<BinaryLayout> plain;
	plain.instantiate();
	plain->add_field("id", BinaryLayout::FIELD_TEXT);
	plain->add_field("value", BinaryLayout::FIELD_INT32);
	const Ref<DataResult> clash = BinaryRecordSerializer::try_serialize(records, plain);
	CHECK(clash->get_error() == ERR_DUPLICATE_SYMBOL);
	CHECK(clash->get_error_variable() == "value");
}

TEST_CASE("[BinaryRecord] A Dictionary of records needs the key field, the key option names it") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("key", BinaryLayout::FIELD_TEXT, 8);
	layout->add_field("score", BinaryLayout::FIELD_INT32);
	Dictionary first;
	first["score"] = 4;
	Dictionary second;
	second["score"] = 9;
	Dictionary records;
	records["alpha"] = first;
	records["beta"] = second;
	const PackedByteArray bytes = BinaryRecordSerializer::serialize(records, layout);
	CHECK(bytes.size() == 24);
	const Dictionary back = BinaryRecordDeserializer::deserialize(bytes, int64_t(Variant::DICTIONARY), layout);
	REQUIRE(back.size() == 2);
	CHECK(Dictionary(back["beta"])["score"] == Variant(9));
	Ref<BinaryLayout> no_key;
	no_key.instantiate();
	no_key->add_field("score", BinaryLayout::FIELD_INT32);
	CHECK(BinaryRecordSerializer::try_serialize(records, no_key)->get_error() == ERR_INVALID_PARAMETER);
}

TEST_CASE("[BinaryRecord] The options keep their defaults, never a null mapping") {
	Ref<BinaryRecordOptions> options;
	options.instantiate();
	CHECK(options->get_key().is_empty());
	CHECK(!options->is_build_on_worker());
	CHECK(options->get_mapping().is_valid());
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());
	CHECK(BinaryRecordOptions::create_from_project_settings().is_valid());
	CHECK(options->duplicate_for_request().is_valid());
}

// ---- Field order (#2216) ----

// The example of the data model (#1105): 16 bytes per record, three records.
static Ref<BinaryLayout> _drops_layout(BinaryLayout::StorageOrder p_order, int p_records_per_block) {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("id", BinaryLayout::FIELD_INT32);
	layout->add_field("item_name", BinaryLayout::FIELD_TEXT, 8);
	layout->add_field("price", BinaryLayout::FIELD_INT32);
	layout->set_order(p_order);
	layout->set_records_per_block(p_records_per_block);
	return layout;
}

static Dictionary _drop(int64_t p_id, const String &p_name, int64_t p_price) {
	Dictionary record;
	record["id"] = p_id;
	record["item_name"] = p_name;
	record["price"] = p_price;
	return record;
}

static Array _drops() {
	Array records;
	records.push_back(_drop(1, "Sword", 10));
	records.push_back(_drop(2, "Bow", 15));
	records.push_back(_drop(3, "Axe", 12));
	return records;
}

static PackedByteArray _drops_by_fields() {
	return PackedByteArray({ 1, 0, 0, 0, 2, 0, 0, 0,
			'S', 'w', 'o', 'r', 'd', 0, 0, 0, 'B', 'o', 'w', 0, 0, 0, 0, 0,
			10, 0, 0, 0, 15, 0, 0, 0,
			3, 0, 0, 0,
			'A', 'x', 'e', 0, 0, 0, 0, 0,
			12, 0, 0, 0 });
}

static PackedByteArray _drops_by_records() {
	return PackedByteArray({ 1, 0, 0, 0, 'S', 'w', 'o', 'r', 'd', 0, 0, 0, 10, 0, 0, 0,
			2, 0, 0, 0, 'B', 'o', 'w', 0, 0, 0, 0, 0, 15, 0, 0, 0,
			3, 0, 0, 0, 'A', 'x', 'e', 0, 0, 0, 0, 0, 12, 0, 0, 0 });
}

static PackedByteArray _write_bytes(const Array &p_records, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(p_layout);
	CHECK(writer->write_records(p_records) == OK);
	CHECK(writer->close() == OK);
	return writer->get_bytes();
}

static Array _read_bytes(const PackedByteArray &p_bytes, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(p_bytes, p_layout);
	const Array records = reader->read_records(int(reader->get_record_count()));
	CHECK(reader->get_result()->is_ok());
	CHECK(reader->is_eof());
	return records;
}

TEST_CASE("[BinaryRecord] REQ-1: field order writes and reads the bytes of the data model, the last block is shorter") {
	const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_FIELDS, 2);
	CHECK(_write_bytes(_drops(), layout) == _drops_by_fields());
	CHECK(_read_bytes(_drops_by_fields(), layout) == _drops());

	const String path = TestUtils::get_temp_path("test_binary_layout_fields.bin");
	Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
	CHECK(writer->write_records(_drops()) == OK);
	CHECK(writer->close() == OK);
	CHECK(FileAccess::get_file_as_bytes(path) == _drops_by_fields());
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open(path, layout);
	CHECK(reader->get_record_count() == 3);
	CHECK(reader->read_records(3) == _drops());
	reader.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryRecord] REQ-5: the plan places every value in both orders") {
	BinaryRecordPlan plan;
	String reason;
	REQUIRE(plan.make(_drops_layout(BinaryLayout::ORDER_FIELDS, 2), reason) == OK);
	CHECK(plan.get_place(plan.fields[2], 0, plan.get_block(0, 3)) == 24);
	CHECK(plan.get_place(plan.fields[2], 1, plan.get_block(1, 3)) == 28);
	CHECK(plan.get_block(2, 3).first == 2);
	CHECK(plan.get_block(2, 3).count == 1);
	CHECK(plan.get_place(plan.fields[0], 2, plan.get_block(2, 3)) == 32);
	CHECK(plan.get_place(plan.fields[1], 2, plan.get_block(2, 3)) == 36);
	CHECK(plan.get_place(plan.fields[2], 2, plan.get_block(2, 3)) == 44);
	REQUIRE(plan.make(_drops_layout(BinaryLayout::ORDER_RECORDS, 2), reason) == OK);
	CHECK(plan.get_place(plan.fields[2], 0, plan.get_block(0, 3)) == 12);
	CHECK(plan.get_place(plan.fields[2], 2, plan.get_block(2, 3)) == 44);
}

TEST_CASE("[BinaryRecord] REQ-1: both orders give the same records for every number of records around a block") {
	for (int kinds = 0; kinds < 2; kinds++) {
		const Ref<BinaryLayout> by_records = kinds ? _kinds_layout() : _flat_layout();
		const Ref<BinaryLayout> by_fields = kinds ? _kinds_layout() : _flat_layout();
		by_fields->set_order(BinaryLayout::ORDER_FIELDS);
		for (const int count : { 0, 1, 3, 4, 5, 8 }) {
			CAPTURE(kinds);
			CAPTURE(count);
			Array records;
			for (int i = 0; i < count; i++) {
				Dictionary record;
				if (kinds) {
					record["a"] = -i;
					record["b"] = 65535 - i;
					record["c"] = -2000000000 + i;
					record["d"] = (int64_t(1) << 62) + i;
					record["e"] = 0.5 * i;
					record["f"] = 0.1 * i;
					record["g"] = i % 2 == 0;
					record["h"] = "h" + itos(i);
					record["i"] = Vector2(i, 2);
					record["j"] = Vector3(1, i, 3);
					record["k"] = Color(0.25, 0.5, 0.75, i);
				} else {
					record["id"] = "id" + itos(i);
					record["score"] = i;
					record["position"] = Vector2(i, -i);
					record["tint"] = Color(0.25, 0.5, i, 1);
					record["reward"] = i % 2 == 0 ? Variant(true) : Variant(); // Every second object is absent.
					if (i % 2 == 0) {
						record["reward.gold"] = 50 + i;
					}
					record["tags"] = "t" + itos(i);
				}
				records.push_back(record);
			}
			by_fields->set_records_per_block(4);
			const PackedByteArray bytes = _write_bytes(records, by_fields);
			CHECK(bytes.size() == count * by_fields->get_record_size());
			CHECK(_read_bytes(bytes, by_fields) == records);
			const PackedByteArray record_bytes = _write_bytes(records, by_records);
			CHECK(record_bytes.size() == bytes.size());
			CHECK(_read_bytes(record_bytes, by_records) == records);
			// Blocks of one record are the bytes of record order.
			by_fields->set_records_per_block(1);
			CHECK(_write_bytes(records, by_fields) == record_bytes);
		}
	}
}

TEST_CASE("[BinaryRecord] REQ-5, REQ-13: jumps in field order, with blocks smaller and larger than the chunk of 64 KiB") {
	const int total = 12000;
	Array records;
	for (int i = 0; i < total; i++) {
		records.push_back(_drop(i, "n" + itos(i), i * 2));
	}
	const String path = TestUtils::get_temp_path("test_binary_layout_jumps.bin");
	for (const int per_block : { 3, 5000 }) { // 5000 records are 80000 bytes.
		CAPTURE(per_block);
		const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_FIELDS, per_block);
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		CHECK(writer->write_records(records) == OK);
		CHECK(writer->close() == OK);
		// The file is written in parts, the bytes in one piece.
		CHECK(FileAccess::get_file_as_bytes(path) == _write_bytes(records, layout));
		Ref<BinaryRecordReader> reader = BinaryRecordReader::open(path, layout);
		REQUIRE(reader->get_record_count() == total);
		for (const int index : { 11999, 0, 4999, 5000, 7501, 7500, 2, 4096, 10001, 1 }) {
			CAPTURE(index);
			CHECK(reader->seek_record(index) == OK);
			CHECK(reader->get_record_index() == index);
			CHECK(reader->read_record() == records[index]);
		}
		CHECK(reader->seek_record(total) == OK);
		CHECK(reader->is_eof());
		CHECK(reader->seek_record(total + 1) == ERR_PARAMETER_RANGE_ERROR);
		CHECK(reader->seek_record(0) == OK);
		CHECK(reader->read_records(total) == records);
		reader.unref();
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryRecord] REQ-15: a cut file and a broken value in field order give an error with the place") {
	const Ref<BinaryLayout> drops = _drops_layout(BinaryLayout::ORDER_FIELDS, 2);
	PackedByteArray cut = _drops_by_fields();
	cut.resize(47);
	const Ref<BinaryRecordReader> broken = BinaryRecordReader::open_bytes(cut, drops);
	CHECK_FALSE(broken->is_open());
	CHECK(broken->get_result()->get_error() == ERR_FILE_CORRUPT);

	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("n", BinaryLayout::FIELD_INT8);
	layout->add_field("flag", BinaryLayout::FIELD_BOOL);
	layout->set_order(BinaryLayout::ORDER_FIELDS);
	layout->set_records_per_block(2);
	// The fourth record holds the bad bool, the second of its block.
	Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(PackedByteArray({ 1, 2, 1, 0, 3, 4, 1, 7 }), layout);
	CHECK(reader->read_records(4).size() == 3);
	CHECK(reader->get_result()->get_error() == ERR_INVALID_DATA);
	CHECK(reader->get_result()->get_error_line() == 4);
	CHECK(reader->get_result()->get_error_column() == 2);
}

TEST_CASE("[BinaryLayout] REQ-2: files and saved layouts of 0.3.3 read as before, default values are not saved") {
	const String path = TestUtils::get_temp_path("test_binary_layout_order.tres");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[gd_resource type=\"BinaryLayout\" format=3]\n\n[resource]\nfield_count = 3\nfield_0/name = &\"id\"\nfield_0/kind = 2\nfield_0/size = 4\nfield_1/name = &\"item_name\"\nfield_1/kind = 11\nfield_1/size = 8\nfield_2/name = &\"price\"\nfield_2/kind = 2\nfield_2/size = 4\n");
	}
	const Ref<BinaryLayout> old = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(old.is_valid());
	CHECK(old->get_order() == BinaryLayout::ORDER_RECORDS);
	CHECK(old->get_records_per_block() == 4096);
	CHECK(_read_bytes(_drops_by_records(), old) == _drops());
	CHECK(_write_bytes(_drops(), old) == _drops_by_records());
	REQUIRE(ResourceSaver::save(old, path) == OK);
	String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("\nfield_count = 3"));
	CHECK_FALSE(text.contains("\norder ="));
	CHECK_FALSE(text.contains("\nrecords_per_block ="));

	// The block size stays saved while it is gray.
	old->set_records_per_block(1024);
	REQUIRE(ResourceSaver::save(old, path) == OK);
	text = FileAccess::get_file_as_string(path);
	CHECK_FALSE(text.contains("\norder ="));
	CHECK(text.contains("\nrecords_per_block = 1024"));
	const Ref<BinaryLayout> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_records_per_block() == 1024);
	CHECK(Ref<BinaryLayout>(loaded->duplicate())->get_records_per_block() == 1024);

	REQUIRE(ResourceSaver::save(_drops_layout(BinaryLayout::ORDER_FIELDS, 2), path) == OK);
	const Ref<BinaryLayout> fields = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(fields.is_valid());
	CHECK(fields->get_order() == BinaryLayout::ORDER_FIELDS);
	CHECK(_read_bytes(_drops_by_fields(), fields) == _drops());
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryLayout] REQ-1: a wrong order and a wrong block size change nothing") {
	const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_FIELDS, 2);
	ERR_PRINT_OFF;
	layout->set("order", 2);
	layout->set("order", -1);
	layout->set("records_per_block", 0);
	layout->set("records_per_block", 1048577);
	ERR_PRINT_ON;
	CHECK(layout->get_order() == BinaryLayout::ORDER_FIELDS);
	CHECK(layout->get_records_per_block() == 2);
	layout->set("records_per_block", 1);
	CHECK(layout->get_records_per_block() == 1);
	layout->set("records_per_block", 1048576);
	CHECK(layout->get_records_per_block() == 1048576);
	layout->set("order", 0);
	CHECK(layout->get_order() == BinaryLayout::ORDER_RECORDS);
}

TEST_CASE("[BinaryRecord] REQ-13: a block of more than 64 MiB is refused, only in field order") {
	Ref<BinaryLayout> layout;
	layout.instantiate();
	layout->add_field("text", BinaryLayout::FIELD_TEXT, 128);
	layout->set_order(BinaryLayout::ORDER_FIELDS);
	layout->set_records_per_block(524288); // Exactly 64 MiB.
	CHECK(BinaryRecordReader::open_bytes(PackedByteArray(), layout)->is_open());
	CHECK(BinaryRecordWriter::open_bytes(layout)->is_open());
	layout->set_records_per_block(524289);
	const Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(PackedByteArray(), layout);
	CHECK_FALSE(reader->is_open());
	CHECK(reader->get_result()->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(reader->get_result()->get_error_message().contains("takes 65 MiB, at most 64 MiB"));
	const Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
	CHECK_FALSE(writer->is_open());
	CHECK(writer->get_result()->get_error() == ERR_OUT_OF_MEMORY);
	layout->set_order(BinaryLayout::ORDER_RECORDS);
	CHECK(BinaryRecordReader::open_bytes(PackedByteArray(), layout)->is_open());
	CHECK(BinaryRecordWriter::open_bytes(layout)->is_open());
	// The text of the mockup (#1107).
	layout->set_order(BinaryLayout::ORDER_FIELDS);
	layout->set_text_size("text", 117);
	layout->set_records_per_block(1048576);
	CHECK(BinaryRecordReader::open_bytes(PackedByteArray(), layout)->get_result()->get_error_message() == "a block of 1048576 records takes 117 MiB, at most 64 MiB are allowed. Lower records_per_block of the BinaryLayout.");
}

TEST_CASE("[BinaryRecord] REQ-18: a stopped or failed write in field order leaves the old file") {
	const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_FIELDS, 2);
	const String path = TestUtils::get_temp_path("test_binary_layout_fields_old.bin");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(_drops_by_fields());
	}
	{
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		CHECK(writer->write_records(_drops()) == OK);
		CHECK(writer->write_record(_drop(4, "much too long", 1)) == ERR_INVALID_DATA); // In the second block.
		CHECK(writer->get_result()->get_error_message().begins_with("Record 4:"));
		CHECK(writer->close() == ERR_INVALID_DATA);
	}
	CHECK(FileAccess::get_file_as_bytes(path) == _drops_by_fields());
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	{
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(path, layout);
		CHECK(writer->write_record(_drop(9, "Bow", 9)) == OK);
		CHECK(FileAccess::exists(path + ".tmp"));
	} // Freed without close().
	CHECK(FileAccess::get_file_as_bytes(path) == _drops_by_fields());
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[BinaryRecord] REQ-1: the serializer follows the order of every layout, also of an inner one") {
	BinaryTestItem::ensure_registered();
	const Ref<BinaryLayout> layout = BinaryLayout::create_from_class(String("BinaryTestItem"));
	REQUIRE(layout.is_valid());
	layout->set_order(BinaryLayout::ORDER_FIELDS);
	const Ref<BinaryLayout> inner = layout->get_inner_layouts()[StringName("effects")];
	REQUIRE(inner.is_valid());
	CHECK(inner->get_order() == BinaryLayout::ORDER_RECORDS);
	Ref<BinaryTestItem> first = _item("first_blood", 3, true);
	TypedArray<BinaryTestEffect> effects;
	for (const char *label : { "burn", "freeze" }) {
		Ref<BinaryTestEffect> effect;
		effect.instantiate();
		effect->set_label(label);
		effects.push_back(effect);
	}
	first->set_effects(effects);
	TypedArray<BinaryTestItem> items;
	items.push_back(first);
	items.push_back(_item("survivor", 1, false));
	const Dictionary tables = BinaryRecordSerializer::serialize_tables(items, layout);
	const PackedByteArray outer_bytes = tables["data"];
	const PackedByteArray inner_bytes = tables["data.effects"];
	REQUIRE(outer_bytes.size() == 2 * layout->get_record_size());
	REQUIRE(inner_bytes.size() == 2 * inner->get_record_size());
	const int id = layout->find_field("id");
	CHECK(outer_bytes[layout->get_field_offset(id) * 2] == 'f');
	CHECK(outer_bytes[layout->get_field_offset(id) * 2 + layout->get_field_size(id)] == 's');
	CHECK(inner_bytes[inner->get_field_offset(inner->find_field("label"))] == 'b');
	TypedArray<BinaryTestItem> back;
	CHECK(BinaryRecordDeserializer::deserialize_tables_into(tables, back, layout) == OK);
	REQUIRE(back.size() == 2);
	_check_item(back[0], "first_blood", 3, true);
	_check_item(back[1], "survivor", 1, false);
	REQUIRE(Ref<BinaryTestItem>(back[0])->get_effects().size() == 2);
	CHECK(Ref<BinaryTestEffect>(Ref<BinaryTestItem>(back[0])->get_effects()[1])->get_label() == "freeze");
}

TEST_CASE("[BinaryLayout] REQ-1: the copy for a request keeps the order, also of an inner layout") {
	const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_FIELDS, 2);
	TypedDictionary<StringName, BinaryLayout> layouts;
	layouts[StringName("effects")] = _drops_layout(BinaryLayout::ORDER_FIELDS, 7);
	layout->set_inner_layouts(layouts);
	const Ref<BinaryLayout> copy = layout->duplicate_for_request();
	CHECK(copy->get_order() == BinaryLayout::ORDER_FIELDS);
	CHECK(copy->get_records_per_block() == 2);
	CHECK(_read_bytes(_drops_by_fields(), copy) == _drops());
	const Ref<BinaryLayout> inner = copy->get_inner_layouts()[StringName("effects")];
	REQUIRE(inner.is_valid());
	CHECK(inner->get_order() == BinaryLayout::ORDER_FIELDS);
	CHECK(inner->get_records_per_block() == 7);
}

TEST_CASE("[BinaryLayout] REQ-21: the inspector shows the order first, the block size is gray for records and stays saved") {
	const Ref<BinaryLayout> layout = _drops_layout(BinaryLayout::ORDER_RECORDS, 2);
	for (const BinaryLayout::StorageOrder storage_order : { BinaryLayout::ORDER_RECORDS, BinaryLayout::ORDER_FIELDS }) {
		layout->set_order(storage_order);
		List<PropertyInfo> properties;
		layout->get_property_list(&properties);
		PackedStringArray names;
		uint32_t usage = 0;
		for (const PropertyInfo &property : properties) {
			names.push_back(property.name);
			if (property.name == "records_per_block") {
				usage = property.usage;
			}
		}
		REQUIRE(names.has("order"));
		CHECK(names.find("records_per_block") == names.find("order") + 1);
		CHECK(names.find("truncate") == names.find("order") + 2);
		CHECK(names.find("field_count") > names.find("truncate"));
		CHECK((usage & PROPERTY_USAGE_DEFAULT) == PROPERTY_USAGE_DEFAULT);
		CHECK(bool(usage & PROPERTY_USAGE_READ_ONLY) == (storage_order == BinaryLayout::ORDER_RECORDS));
	}
}

} //namespace TestBinaryLayout
