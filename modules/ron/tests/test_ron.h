/**************************************************************************/
/*  test_ron.h                                                            */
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

#include "../ron.h"
#include "../ron_deserializer.h"
#include "../ron_emitter.h"
#include "../ron_marks.h"
#include "../ron_serializer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "tests/core/io/test_failed_saves.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestRON {

static Dictionary mark_struct(const String &p_name, const String &p_field, const Variant &p_value) {
	return Dictionary{ { RONMarks::STRUCT, p_name }, { p_field, p_value } };
}

static Dictionary mark_tuple(const String &p_name, const Array &p_values) {
	return Dictionary{ { RONMarks::TUPLE, p_name }, { RONMarks::VALUES, p_values } };
}

static Dictionary mark_range(const Variant &p_from, const Variant &p_to, bool p_inclusive) {
	return Dictionary{ { RONMarks::RANGE, Array{ p_from, p_to } }, { RONMarks::INCLUSIVE, p_inclusive } };
}

static String nest(int p_depth) {
	return String("[").repeat(p_depth) + String("]").repeat(p_depth);
}

static Array nest_lists(int p_depth) {
	Array list;
	for (int i = 1; i < p_depth; i++) {
		Array outer;
		outer.push_back(list); // `Array{ list }` would be a copy.
		list = outer;
	}
	return list;
}

// A class of a game, with the declarations an export of GDScript or C# gives.
class RonTestEnemy : public RefCounted {
	GDCLASS(RonTestEnemy, RefCounted);

	Dictionary values;

protected:
	static void _bind_methods() {}

	bool _set(const StringName &p_name, const Variant &p_value) {
		if (!values.has(String(p_name))) {
			return false;
		}
		values[String(p_name)] = p_value;
		return true;
	}

	bool _get(const StringName &p_name, Variant &r_value) const {
		if (!values.has(String(p_name))) {
			return false;
		}
		r_value = values[String(p_name)];
		return true;
	}

	void _get_property_list(List<PropertyInfo> *p_list) const {
		p_list->push_back(PropertyInfo(Variant::INT, "hp"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, "speed"));
		p_list->push_back(PropertyInfo(Variant::STRING, "title"));
		p_list->push_back(PropertyInfo(Variant::INT, "state", PROPERTY_HINT_ENUM, "UP,MOVE_LEFT"));
		p_list->push_back(PropertyInfo(Variant::INT, "flags", PROPERTY_HINT_FLAGS, "FIRE,ICE"));
		p_list->push_back(PropertyInfo(Variant::ARRAY, "weak_to", PROPERTY_HINT_TYPE_STRING, "2/2:FIRE:0,ICE:1"));
		p_list->push_back(PropertyInfo(Variant::DICTIONARY, "loot", PROPERTY_HINT_TYPE_STRING, "2/2:FIRE:0,ICE:1;2:"));
		p_list->push_back(PropertyInfo(Variant::DICTIONARY, "any_map"));
		p_list->push_back(PropertyInfo(Variant::VECTOR2I, "position"));
		p_list->push_back(PropertyInfo(Variant::RECT2, "area"));
		p_list->push_back(PropertyInfo(Variant::COLOR, "tint"));
		p_list->push_back(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "raw"));
		p_list->push_back(PropertyInfo(Variant::NIL, "attack", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT));
		p_list->push_back(PropertyInfo(Variant::OBJECT, "pet", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "RonTestEnemy"));
	}

public:
	RonTestEnemy() {
		Array weak_to;
		weak_to.set_typed(Variant::INT, StringName(), Variant());
		Dictionary loot;
		loot.set_typed(Variant::INT, StringName(), Variant(), Variant::INT, StringName(), Variant());
		values = Dictionary{ { "hp", 1 }, { "speed", 1.0 }, { "title", "" }, { "state", 0 }, { "flags", 0 }, { "weak_to", weak_to }, { "loot", loot },
			{ "any_map", Dictionary() }, { "position", Vector2i() }, { "area", Rect2() }, { "tint", Color() }, { "raw", PackedByteArray() }, { "attack", Variant() }, { "pet", Variant() } };
	}
};

class RonTestPet : public RonTestEnemy {
	GDCLASS(RonTestPet, RonTestEnemy);

protected:
	static void _bind_methods() {}
};

// A node with a variable for another node.
class RonTestNode : public Node {
	GDCLASS(RonTestNode, Node);

	Variant target;

protected:
	static void _bind_methods() {}

	bool _set(const StringName &p_name, const Variant &p_value) {
		if (p_name != StringName("target")) {
			return false;
		}
		target = p_value;
		return true;
	}

	bool _get(const StringName &p_name, Variant &r_value) const {
		if (p_name != StringName("target")) {
			return false;
		}
		r_value = target;
		return true;
	}

	void _get_property_list(List<PropertyInfo> *p_list) const {
		p_list->push_back(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_NODE_TYPE, "Timer"));
	}
};

static Ref<RONOptions> select_variable(const String &p_variable) {
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties({ p_variable });
	Ref<RONOptions> options;
	options.instantiate();
	options->get_mapping()->set_selection(selection);
	return options;
}

static void wait_for_request(const Ref<LoadRequest> &p_request) {
	REQUIRE(p_request.is_valid());
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (p_request->is_running() && OS::get_singleton()->get_ticks_msec() - start < 60000) {
		if (SceneTree *tree = SceneTree::get_singleton()) {
			tree->emit_signal(SNAME("process_frame"));
		}
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	REQUIRE_FALSE(p_request->is_running());
}

TEST_CASE("[RON] Every form comes back unchanged after it was read and written") {
	// Decimal numbers: the nearest double, and the same one again from our own text. The reader rounds them itself.
	const struct {
		String text;
		double value;
	} decimals[] = {
		{ "0.1", 0.1 },
		{ "0.30000000000000004", 0.30000000000000004 },
		{ "123456789012345678901234567890.0", 123456789012345678901234567890.0 },
		{ "9007199254740993.0", 9007199254740992.0 }, // Exactly between two: the even one.
		{ "9007199254740995.0", 9007199254740996.0 },
		{ "1.00000000000000011102230246251565404236316680908203125", 1.0 },
		{ "1.00000000000000011102230246251565404236316680908203126", 1.0000000000000002 },
		{ "0." + String("1").repeat(900), 1.0 / 9.0 },
		{ "2.2250738585072014e-308", 2.2250738585072014e-308 },
		{ "2.225073858507201e-308", 2.225073858507201e-308 }, // The largest one below the normal numbers.
		{ "5e-324", 4.9406564584124654e-324 },
		{ "2e-324", 0.0 },
		{ "1.7976931348623157e308", 1.7976931348623157e308 },
		{ "1e400", Math::INF },
		{ "1e-400", 0.0 },
		{ "-2.5", -2.5 },
		{ ".5", 0.5 },
		{ "5.", 5.0 },
		{ "1e5", 100000.0 },
		{ "1_0.2_5", 10.25 },
		{ "1f32", 1.0 },
		{ "-inf", -Math::INF },
	};
	for (const auto &c : decimals) {
		CAPTURE(c.text);
		const Variant value = RONDeserializer::deserialize(c.text);
		REQUIRE(value.get_type() == Variant::FLOAT);
		CHECK(double(value) == c.value);
		const Variant again = RONDeserializer::deserialize(RONSerializer::serialize(value));
		REQUIRE(again.get_type() == Variant::FLOAT);
		CHECK(double(again) == c.value);
	}
	CHECK(Math::is_nan(double(RONDeserializer::deserialize("NaN"))));
	CHECK(RONSerializer::serialize(Math::NaN) == "NaN");

	// Every other form. `written` is empty when the text comes back as it was.
	const Dictionary wrapped_map{ { RONMarks::MAP, Dictionary{ { RONMarks::MAP, 1 } } } };
	const Dictionary big_int{ { RONMarks::BIG_INT, "18446744073709551615" } };
	const String above_128_bits = "1" + String("0").repeat(45);
	const struct {
		String text;
		Variant data;
		String written;
	} forms[] = {
		// Whole numbers.
		{ "9223372036854775807", INT64_MAX, "" },
		{ "-9223372036854775808", INT64_MIN, "" },
		{ "18446744073709551615", big_int, "" },
		{ "-9223372036854775809", Dictionary{ { RONMarks::BIG_INT, "-9223372036854775809" } }, "" },
		{ above_128_bits, Dictionary{ { RONMarks::BIG_INT, above_128_bits } }, "" },
		{ "0x" + String("F").repeat(32), Dictionary{ { RONMarks::BIG_INT, "340282366920938463463374607431768211455" } }, "340282366920938463463374607431768211455" },
		{ "0xFF", 255, "255" },
		{ "0b1_0", 2, "2" },
		{ "0o17", 15, "15" },
		{ "1_000", 1000, "1000" },
		{ "+5", 5, "5" },
		{ "5u8", 5, "5" },
		{ "b'a'", 97, "97" },
		{ "12.0", 12.0, "" },
		// Values, names and brackets.
		{ "true", true, "" },
		{ "None", Variant(), "" },
		{ "\"None\"", "None", "" },
		{ "Up", Dictionary{ { RONMarks::UNIT, "Up" } }, "" },
		{ "()", Dictionary{ { RONMarks::UNIT, "" } }, "" },
		{ "( )", Dictionary{ { RONMarks::UNIT, "" } }, "()" },
		{ "Name()", mark_tuple("Name", Array()), "" },
		{ "Point (1, 2)", mark_tuple("Point", Array{ 1, 2 }), "Point(1, 2)" },
		{ "(5)", mark_tuple("", Array{ 5 }), "" },
		{ "Some(5,)", Dictionary{ { RONMarks::SOME, 5 } }, "Some(5)" },
		{ "Some(None)", Dictionary{ { RONMarks::SOME, Variant() } }, "" },
		{ "r#Some(5)", mark_tuple("Some", Array{ 5 }), "" },
		{ "Enemy(hp:12)", mark_struct("Enemy", "hp", 12), "Enemy(\n    hp: 12,\n)" },
		{ "(\n    r#max-hp: 12,\n)", mark_struct("", "max-hp", 12), "" },
		{ "(inf: None)", mark_struct("", "inf", Variant()), "(\n    r#inf: None,\n)" },
		{ "[\n    Fire(\n        at: (1, 2),\n    ),\n    {},\n]", Array{ mark_struct("Fire", "at", mark_tuple("", Array{ 1, 2 })), Dictionary() }, "" },
		// Ranges.
		{ "3..5", mark_range(3, 5, false), "" },
		{ "3..=5", mark_range(3, 5, true), "" },
		{ "3..", mark_range(3, Variant(), false), "" },
		{ "..5", mark_range(Variant(), 5, false), "" },
		{ "..=5", mark_range(Variant(), 5, true), "" },
		{ "..", mark_range(Variant(), Variant(), false), "" },
		{ "3...5", mark_range(3, 0.5, false), "3..0.5" },
		{ "0.0..inf", mark_range(0.0, Math::INF, false), "" },
		{ "0..18446744073709551615", mark_range(0, big_int, false), "" },
		// Texts, characters and bytes.
		{ "\"\\u{1F600}\"", String::chr(0x1F600), "\"" + String::chr(0x1F600) + "\"" },
		{ "\"\\xE2\\x82\\xAC\"", String::chr(0x20AC), "\"" + String::chr(0x20AC) + "\"" },
		{ "\"a\\\n    b\\n\\\"\\\\\"", "ab\n\"\\", "\"ab\\n\\\"\\\\\"" },
		{ "r##\"a\"#b\"##", "a\"#b", "\"a\\\"#b\"" },
		{ "'x'", Dictionary{ { RONMarks::CHARACTER, "x" } }, "" },
		{ "'\\''", Dictionary{ { RONMarks::CHARACTER, "'" } }, "" },
		{ "'''", Dictionary{ { RONMarks::CHARACTER, "'" } }, "'\\''" },
		{ "b\"raw\\xff\"", PackedByteArray{ 'r', 'a', 'w', 0xFF }, "" },
		// Maps: keys of every kind, and a real map with a mark as its key, alone and inside another.
		{ "{\n    3: 1,\n    3.0: 2,\n    Up: 3,\n    (1, 2): 4,\n    None: 5,\n    \"$schema\": 6,\n}",
				Dictionary{ { 3, 1 }, { 3.0, 2 }, { Dictionary{ { RONMarks::UNIT, "Up" } }, 3 }, { mark_tuple("", Array{ 1, 2 }), 4 }, { Variant(), 5 }, { "$schema", 6 } }, "" },
		{ "{\n    \"$map\": 1,\n}", wrapped_map, "" },
		{ "{\n    \"$some\": {\n        \"$map\": 1,\n    },\n}", Dictionary{ { RONMarks::MAP, Dictionary{ { RONMarks::SOME, wrapped_map } } } }, "" },
		// Comments, and a scene of the Bevy engine.
		{ "/* a /* b */ c */ 5 // d", 5, "5" },
		{ "(\n    entities: {\n        4294967293: (\n            components: {\n                \"bevy_transform::Transform\": (\n                    scale: (1.0, 1.0, 1.0),\n                ),\n            },\n        ),\n    },\n)",
				mark_struct("", "entities", Dictionary{ { int64_t(4294967293), mark_struct("", "components", Dictionary{ { "bevy_transform::Transform", mark_struct("", "scale", mark_tuple("", Array{ 1.0, 1.0, 1.0 })) } }) } }), "" },
	};
	for (const auto &c : forms) {
		CAPTURE(c.text);
		const Ref<DataResult> read = RONDeserializer::try_deserialize(c.text);
		CAPTURE(read->get_error_message());
		CHECK(read->is_ok());
		CHECK(read->get_value().hash_compare(c.data));
		CHECK(RONSerializer::serialize(read->get_value()) == (c.written.is_empty() ? c.text : c.written));
	}

	// The extensions: the resource shows them, and with this one `Some(hp: 5)` stands for `Some((hp: 5))`.
	const String unwrapped = "#![enable(unwrap_variant_newtypes)]\nSome(\n    hp: 5,\n)";
	Ref<RON> ron;
	ron.instantiate();
	ron->set_text(unwrapped);
	CHECK(int64_t(ron->get_extensions()) == int64_t(RONOptions::EXTENSION_UNWRAP_VARIANT_NEWTYPES));
	CHECK(ron->get_data().hash_compare(mark_struct("Some", "hp", 5)));
	CHECK(Dictionary(ron->get_data()).is_read_only());
	Ref<RONOptions> options;
	options.instantiate();
	options->set_extensions(ron->get_extensions());
	CHECK(RONSerializer::serialize(ron->get_data(), options) == unwrapped);
}

TEST_CASE("[RON] A wrong text gives its line and changes nothing, extreme nesting is an error") {
	const struct {
		String text;
		int line;
		int column; // 0: not compared.
	} mistakes[] = {
		{ "", 1, 1 },
		{ "// nothing\n", 2, 1 },
		{ "5 /* open", 1, 3 },
		{ "(\n  hp: 1,\n  hp: 2,\n)", 3, 3 },
		{ "[\n  300u8]", 2, 3 },
		{ "(\n  max-hp: 5)", 2, 3 },
		{ "(5, a: 4)", 1, 6 },
		{ "[1,\n  (2]", 2, 5 },
		{ "[1, 2", 1, 1 },
		{ "1\n2", 2, 1 },
		{ "..=", 1, 1 },
		{ "#![enable(magic)]\n1", 1, 11 },
		{ "Some(hp: 5)", 1, 1 },
		{ "\"\\u{D800}\"", 1, 0 },
		{ "0x1" + String("0").repeat(32), 1, 1 },
	};
	Array target;
	target.push_back("old");
	for (const auto &c : mistakes) {
		CAPTURE(c.text);
		const Ref<DataResult> result = RONDeserializer::try_deserialize_into(c.text, target);
		CHECK(result->get_error() == ERR_PARSE_ERROR);
		CHECK_FALSE(result->get_error_message().is_empty());
		CHECK(result->get_error_line() == c.line);
		if (c.column > 0) {
			CHECK(result->get_error_column() == c.column);
		}
	}
	// A right text with another value than the target takes.
	const struct {
		String text;
		Variant target;
		Variant type;
		String message; // Empty: not compared.
	} misfits[] = {
		{ "\n(1, 2)", target, Variant::ARRAY, "" },
		{ "\n\"a,b\"", target, Variant::ARRAY, "" },
		{ "\nNone", target, Variant::ARRAY, "" },
		{ "\n[(hp: 1)]", Ref<Resource>(memnew(Resource)), "Resource", "The file holds a list, the target takes one value. Read it into a typed Array." },
	};
	for (const auto &c : misfits) {
		CAPTURE(c.text);
		const Ref<DataResult> results[] = { RONDeserializer::try_deserialize_into(c.text, c.target), RONDeserializer::try_deserialize(c.text, c.type) };
		for (const Ref<DataResult> &result : results) {
			CHECK(result->get_error() == ERR_INVALID_DATA);
			CHECK(result->get_error_line() == 2);
			CHECK((c.message.is_empty() || result->get_error_message() == c.message));
		}
	}
	CHECK(target.size() == 1);
	CHECK(target[0] == Variant("old"));
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	const Ref<DataResult> wrong_element = RONDeserializer::try_deserialize_into("[\n1,\n[],\n]", numbers);
	CHECK(wrong_element->get_error_line() == 3);
	CHECK(wrong_element->get_error_variable() == "[1]");
	CHECK(numbers.is_empty());

	// A key twice: the last one counts, and the result says so.
	const Ref<DataResult> twice = RONDeserializer::try_deserialize("{\"a\": 1, \"a\": 2}");
	CHECK(twice->get_value().hash_compare(Dictionary{ { "a", 2 } }));
	CHECK(twice->get_warnings().size() == 1);

	// The same limits for reading and writing.
	CHECK(RONDeserializer::try_deserialize(nest(100000))->get_error() == ERR_PARSE_ERROR);
	for (const int over : { 0, 1 }) {
		CAPTURE(over);
		const int depth = RONMarks::MAX_DEPTH + over;
		CHECK(RONDeserializer::try_deserialize(nest(depth))->is_ok() == (over == 0));
		CHECK(RONSerializer::try_serialize(nest_lists(depth))->is_ok() == (over == 0));
		const int key_depth = 31 + over;
		CHECK(RONDeserializer::try_deserialize("{" + nest(key_depth) + ": 1}")->is_ok() == (over == 0));
		Dictionary map;
		map[nest_lists(key_depth)] = 1;
		CHECK(RONSerializer::try_serialize(map)->is_ok() == (over == 0));
	}
	Array itself;
	itself.push_back(itself);
	itself.push_back(itself);
	CHECK(RONSerializer::try_serialize(itself)->get_error() == ERR_INVALID_DATA);
	itself.clear();
}

TEST_CASE("[SceneTree][RON] A save that fails leaves the old file, a save over a file keeps its top") {
	TestFailedSaves::check_failed_save("failed_save.ron", [](const String &p_path) { return RONSerializer::serialize_to_file(p_path, 1); });

	// Small dictionaries built wrong. The entries of the list before them are written already.
	const Variant wrong_values[] = {
		Dictionary{ { RONMarks::TUPLE, "Fire" } },
		Dictionary{ { RONMarks::TUPLE, "Fire" }, { RONMarks::VALUES, 5 } },
		Dictionary{ { RONMarks::TUPLE, "Fire" }, { RONMarks::VALUES, Array() }, { "hp", 1 } },
		Dictionary{ { RONMarks::UNIT, "Up" }, { RONMarks::SOME, 1 } },
		Dictionary{ { RONMarks::UNIT, "no name" } },
		Dictionary{ { RONMarks::CHARACTER, "ab" } },
		Dictionary{ { RONMarks::RANGE, Array{ 3, 5 } } },
		Dictionary{ { RONMarks::RANGE, Array{ 3 } }, { RONMarks::INCLUSIVE, false } },
		mark_range(3, Variant(), true),
		Dictionary{ { RONMarks::BIG_INT, "12x" } },
		Dictionary{ { RONMarks::MAP, 1 } },
	};
	const String path = TestUtils::get_temp_path("save.ron");
	TestFailedSaves::store_text(path, "old");
	for (const Variant &wrong : wrong_values) {
		CAPTURE(wrong);
		const Array enemies{ 1, 2, mark_struct("Enemy", "attack", wrong), 4 };
		const Ref<LoadRequest> request = RONSerializer::request_serialize_to_file(path, enemies);
		wait_for_request(request);
		const Ref<DataResult> results[] = { request->get_result(), RONSerializer::try_serialize_to_file(path, enemies) };
		for (const Ref<DataResult> &result : results) {
			REQUIRE(result.is_valid());
			CHECK(result->get_error() == ERR_INVALID_DATA);
			CHECK(result->get_error_variable() == "[2].attack");
		}
		CHECK(TestFailedSaves::has_text(path, "old"));
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}

	// What the top of the old file holds stays. Two files are longer than the part that is read first, which ends inside a character.
	const String top = "#![enable(unwrap_newtypes)]\n#![type = \"game::Enemy\"]\n#![schema = \"enemy.ron\"]\n";
	const String long_text = String::chr(0x20AC).repeat(30000);
	const String list = "[\n    1,\n    2,\n]";
	const struct {
		String old_text;
		String kept;
		int warnings;
	} tops[] = {
		{ "// Mine.\n" + top + "5", top, 0 },
		{ "// " + long_text + "\n" + top + "5", top, 0 },
		{ top + "\"" + long_text + "\"", top, 0 },
		{ top + "[1, 2", top, 0 }, // Broken behind the top.
		{ "// Only a comment.\n", "", 0 },
		{ "", "", 0 },
		{ "#![enable(unwrap_newtypes\n5", "", 1 },
	};
	for (const auto &c : tops) {
		CAPTURE(c.old_text.substr(0, 60));
		TestFailedSaves::store_text(path, c.old_text);
		const Ref<DataResult> saved = RONSerializer::try_serialize_to_file(path, Array{ 1, 2 });
		CHECK(saved->is_ok());
		CHECK(saved->get_warnings().size() == c.warnings);
		CHECK(TestFailedSaves::has_text(path, c.kept + list));
	}

	// The same in the background, then a load into a list. A broken file leaves the list.
	TestFailedSaves::store_text(path, top + "5");
	wait_for_request(RONSerializer::request_serialize_to_file(path, Array{ 1, 2 }));
	CHECK(TestFailedSaves::has_text(path, top + list));
	Array target;
	wait_for_request(RONDeserializer::request_deserialize_from_file_into(path, target));
	CHECK(Variant(target).hash_compare(Array{ 1, 2 }));
	TestFailedSaves::store_text(path, "[1,\n  (2]");
	const Ref<LoadRequest> broken = RONDeserializer::request_deserialize_from_file_into(path, target);
	wait_for_request(broken);
	REQUIRE(broken->get_result().is_valid());
	CHECK(broken->get_result()->get_error_line() == 2);
	CHECK(target.size() == 2);
	DirAccess::remove_file_or_error(path);
	CHECK(RONDeserializer::try_deserialize_from_file(path)->get_error() == ERR_FILE_NOT_FOUND);

	// Two saves in the background right after each other: the second keeps the top of the first. Its value needs the mapper.
	Ref<RONOptions> options;
	options.instantiate();
	options->set_extensions(RONOptions::EXTENSION_UNWRAP_NEWTYPES);
	const Ref<LoadRequest> first = RONSerializer::request_serialize_to_file(path, 5, options);
	const Ref<LoadRequest> second = RONSerializer::request_serialize_to_file(path, Vector2i(4, 2));
	wait_for_request(first);
	wait_for_request(second);
	CHECK(TestFailedSaves::has_text(path, "#![enable(unwrap_newtypes)]\n(4, 2)"));
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[RON] An own class comes back in its form, what it cannot give back is an error with the variable") {
	GDREGISTER_CLASS(RonTestEnemy);
	GDREGISTER_CLASS(RonTestPet);
	GDREGISTER_CLASS(RonTestNode);
	constexpr DataMapperOptions::NameStyle IN_PASCAL = DataMapperOptions::NAME_CASE_PASCAL;
	constexpr DataMapperOptions::NameStyle AS_DECLARED = DataMapperOptions::NAME_CASE_AS_DECLARED;
	constexpr uint32_t UNWRAP_VARIANTS = RONMarks::UNWRAP_VARIANT_NEWTYPES;

	// One field of the file, and how a save writes it. An error: a word of its message instead.
	const struct {
		const char *variable;
		String text;
		String written; // Empty: as it was.
		String error = "";
		DataMapperOptions::NameStyle enum_case = IN_PASCAL;
		bool is_vector_fields = false;
		bool is_enum_number = false;
		uint32_t extensions = 0;
	} cases[] = {
		{ "state", "MoveLeft", "" },
		{ "state", "MOVE_LEFT", "", "", AS_DECLARED },
		{ "state", "1", "", "", IN_PASCAL, false, true },
		{ "weak_to", "[\n        Ice,\n        Fire,\n    ]", "" },
		{ "flags", "[\n        Fire,\n        Ice,\n    ]", "" },
		{ "loot", "{\n        Ice: 3,\n    }", "" },
		{ "position", "(4, -2)", "" },
		{ "position", "(\n        x: 4,\n        y: -2,\n    )", "", "", IN_PASCAL, true },
		{ "area", "(0.3, 1.5, 2.0, 1e20)", "(0.3, 1.5, 2, 1.0e+20)" },
		{ "tint", "\"#ff0000ff\"", "" },
		{ "raw", "b\"raw\\xff\"", "" },
		{ "speed", "12", "" },
		{ "speed", "12.0", "12" },
		{ "speed", "0.3", "" },
		{ "title", "\"None\"", "" },
		{ "attack", "Fire(5.0)", "" },
		{ "attack", "Some(None)", "" },
		{ "any_map", "{\n        Up: 1,\n        3: 2,\n    }", "" },
		{ "any_map", "Some(5)", "" },
		{ "pet", "None", "" },
		// Whatever a variable takes, it takes as an optional value too.
		{ "hp", "Some(5)", "5" },
		{ "state", "Some(MoveLeft)", "MoveLeft" },
		{ "position", "Some((4, 2))", "(4, 2)" },
		{ "weak_to", "Some([Ice])", "[\n        Ice,\n    ]" },
		{ "loot", "Some({Ice: 3})", "{\n        Ice: 3,\n    }" },
		{ "pet", "Some(Wolf(hp: 3))", "Wolf(\n        hp: 3,\n    )" },
		{ "pet", "Some(hp: 3)", "(\n        hp: 3,\n    )", "", IN_PASCAL, false, false, UNWRAP_VARIANTS },
		{ "hp", "(5)", "5", "", IN_PASCAL, false, false, RONMarks::UNWRAP_NEWTYPES },
		// An object without fields.
		{ "pet", "Wolf()", "Wolf(\n        hp: 1,\n    )" },
		{ "pet", "()", "" },
		// Errors.
		{ "hp", "None", "", "None" },
		{ "hp", "Fire(5)", "", "Fire(5)" },
		{ "hp", "Some(None)", "", "Some(None)" },
		{ "hp", "Some(Some(5))", "", "Some(Some(5))" },
		{ "hp", "(5)", "", "EXTENSION_UNWRAP_NEWTYPES" },
		{ "hp", "18446744073709551615", "", "18446744073709551615" },
		{ "hp", "3..5", "", "3..5" },
		{ "hp", "()", "", "()" },
		{ "hp", "\"5\"", "", "\"5\"" },
		{ "title", "'x'", "", "'x'" },
		{ "title", "Up", "", "Up" },
		{ "weak_to", "(Fire, Ice)", "", "(Fire, Ice)" },
		{ "weak_to", "\"Fire,Ice\"", "", "\"Fire,Ice\"" },
		{ "position", "[4, 2]", "", "[..." },
		{ "position", "(4.5, 2)", "", "(4.5, 2)" },
		{ "position", "(x: 4, y: 2)", "", "VECTOR_FORM_FIELDS" },
		{ "position", "(4, 2)", "", "VECTOR_FORM_TUPLE", IN_PASCAL, true },
		{ "state", "MOVE_LEFT", "", "\"MOVE_LEFT\" would be saved as \"MoveLeft\". Set RONOptions.enum_case to NAME_CASE_AS_DECLARED." },
		{ "state", "MoveLeft", "", "NAME_CASE_PASCAL", AS_DECLARED },
		{ "state", "Move_Left", "", "leave the type" },
		{ "state", "Down", "", "no constant" },
		{ "state", "1", "", "ENUM_FORM_NUMBER" },
		{ "state", "Up", "", "ENUM_FORM_NAME", IN_PASCAL, false, true },
		{ "pet", "{\"hp\": 12}", "", "map" },
		{ "pet", "Up", "", "Up" },
		{ "target", "\"Label\"", "", "another class" },
	};
	RonTestNode *node = memnew(RonTestNode);
	Node *label = memnew(Node);
	label->set_name("Label");
	node->add_child(label);
	for (const auto &c : cases) {
		CAPTURE(c.variable);
		CAPTURE(c.text);
		const String variable = c.variable;
		const Ref<RONOptions> options = select_variable(variable == "pet" ? (c.text == "()" ? "pet.nothing" : "pet.hp") : variable);
		options->set_enum_case(c.enum_case);
		options->set_vector_form(c.is_vector_fields ? RONOptions::VECTOR_FORM_FIELDS : RONOptions::VECTOR_FORM_TUPLE);
		options->set_extensions(int64_t(c.extensions));
		options->get_mapping()->set_enum_form(c.is_enum_number ? DataMapperOptions::ENUM_FORM_NUMBER : DataMapperOptions::ENUM_FORM_NAME);
		const bool is_node = variable == "target";
		const Variant enemy = is_node ? Variant(node) : Variant(Ref<RonTestEnemy>(memnew(RonTestEnemy)));
		const Ref<RONOptions> shown = is_node ? options : Ref<RONOptions>();
		const String before = RONSerializer::serialize(enemy, shown);
		const Ref<DataResult> read = RONDeserializer::try_deserialize_into(RONEmitter::get_extension_lines(c.extensions) + "(" + variable + ": " + c.text + ")", enemy, options);
		CAPTURE(read->get_error_message());
		if (!c.error.is_empty()) {
			CHECK(read->get_error() == ERR_INVALID_DATA);
			CHECK(read->get_error_variable() == variable);
			CHECK(read->get_error_message().contains(c.error));
			CHECK(RONSerializer::serialize(enemy, shown) == before);
			CHECK_FALSE(enemy.get_validated_object()->has_meta("ron_name"));
			continue;
		}
		CHECK(read->is_ok());
		CHECK(RONSerializer::serialize(enemy, options) == RONEmitter::get_extension_lines(c.extensions | RONMarks::IMPLICIT_SOME) + "(\n    " + variable + ": " + (c.written.is_empty() ? c.text : c.written) + ",\n)");
	}

	// A list on its own has no implicit_some at its top, so the save could not give `Some(5)` back.
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	CHECK(RONDeserializer::try_deserialize_into("[Some(5)]", numbers)->get_error_variable() == "[0]");

	// The names of objects, and a field the class does not have.
	const Ref<RONOptions> options = select_variable("hp");
	Array enemies;
	enemies.set_typed(Variant::OBJECT, "RonTestEnemy", Variant());
	const String top = "#![enable(implicit_some)]\n";
	const String fire = "    Fire(\n        hp: 1,\n        armor: Some(3),\n    ),\n";
	CHECK(RONDeserializer::deserialize_into("[Fire(hp: 1, armor: Some(3))]", enemies, options) == OK);
	CHECK(RONSerializer::serialize(enemies, options) == top + "[\n" + fire + "]");

	const auto make = [](bool p_is_pet, const Variant &p_name) {
		const Ref<RonTestEnemy> made = p_is_pet ? Ref<RonTestEnemy>(memnew(RonTestPet)) : Ref<RonTestEnemy>(memnew(RonTestEnemy));
		if (p_name.get_type() != Variant::NIL) {
			made->set_meta("ron_name", p_name);
		}
		return Variant(made);
	};
	const Variant fresh = make(false, Variant());
	const Variant fresh_pet = make(true, Variant());
	const Variant named = make(false, "Fire");
	const Variant unnamed = make(false, "");
	Timer *outside = memnew(Timer);
	node->set("target", outside);
	options->get_mapping()->get_selection()->set_properties({ "hp", "target" });
	const struct {
		Variant value;
		uint32_t extensions;
		int warnings; // -1: an error.
		String place;
	} rows[] = {
		{ unnamed, RONMarks::EXPLICIT_STRUCT_NAMES, -1, "" },
		{ named, RONMarks::EXPLICIT_STRUCT_NAMES, 0, "" },
		{ Array{ named, fresh_pet }, 0, -1, "[1]" }, // Beside it in the list.
		{ Array{ mark_tuple("Ice", Array{ 5 }), fresh_pet }, 0, -1, "[1]" },
		{ Dictionary{ { "a", Array{ fresh } }, { "b", named } }, 0, -1, "[a][0]" }, // Of its class.
		{ Dictionary{ { "a", fresh }, { "b", unnamed } }, 0, 0, "" },
		{ Dictionary{ { "a", fresh_pet }, { "b", named } }, 0, 1, "" },
		{ Dictionary{ { "a", fresh_pet }, { "b", enemies[0] } }, 0, 1, "" },
		{ Array{ named, enemies[0] }, 0, 1, "" }, // It may lack `armor`.
		{ Array{ fresh, fresh_pet }, 0, 0, "" },
		// Nodes without a path, and two keys that are written the same way.
		{ node, 0, -1, "target" },
		{ Array{ node }, 0, -1, "[0].target" },
		{ Dictionary{ { "a", 1 }, { NodePath("a"), 2 } }, 0, -1, "[a]" },
		{ Dictionary{ { Vector2(1, 2), 1 }, { Vector2i(1, 2), 2 } }, 0, -1, "[(1, 2)]" },
		{ Dictionary{ { 5, 1 }, { Dictionary{ { RONMarks::BIG_INT, "5" } }, 2 } }, 0, -1, "" },
	};
	const String path = TestUtils::get_temp_path("names.ron");
	for (const auto &row : rows) {
		CAPTURE(RONSerializer::try_serialize(row.value)->get_error_message());
		TestFailedSaves::store_text(path, "old");
		options->set_extensions(int64_t(row.extensions));
		const Ref<DataResult> saved = RONSerializer::try_serialize_to_file(path, row.value, options);
		CHECK(saved->get_error() == (row.warnings < 0 ? ERR_INVALID_DATA : OK));
		CHECK(saved->get_error_variable() == row.place);
		CHECK(saved->get_warnings().size() == MAX(row.warnings, 0));
		CHECK(TestFailedSaves::has_text(path, "old") == (row.warnings < 0));
	}

	memdelete(outside);
	memdelete(node);

	// explicit_struct_names, also from the file that is saved over: a vector with fields has no name.
	options->set_extensions(0);
	TestFailedSaves::store_text(path, "#![enable(explicit_struct_names)]\n5");
	CHECK(RONSerializer::try_serialize_to_file(path, unnamed, options)->get_error() == ERR_INVALID_DATA);
	const Ref<RONOptions> with_fields = select_variable("position");
	CHECK(RONSerializer::try_serialize_to_file(path, named, with_fields)->is_ok());
	with_fields->set_vector_form(RONOptions::VECTOR_FORM_FIELDS);
	CHECK(RONSerializer::try_serialize_to_file(path, named, with_fields)->get_error_variable() == "position");
	DirAccess::remove_file_or_error(path);
}

TEST_CASE("[RON] A save in the background needs the names that the file asks for only after the call") {
	GDREGISTER_CLASS(RonTestEnemy);
	const String path = TestUtils::get_temp_path("late_names.ron");
	Ref<RONOptions> explicit_names;
	explicit_names.instantiate();
	explicit_names->set_extensions(RONOptions::EXTENSION_EXPLICIT_STRUCT_NAMES);
	const Ref<RONOptions> with_fields = select_variable("position");
	with_fields->set_vector_form(RONOptions::VECTOR_FORM_FIELDS);
	const struct {
		String name;
		Ref<RONOptions> options;
		Error error;
	} cases[] = {
		{ "", select_variable("hp"), ERR_INVALID_DATA },
		{ "Fire", select_variable("hp"), OK },
		{ "Fire", with_fields, ERR_INVALID_DATA }, // A vector with fields has no name.
	};
	for (const auto &c : cases) {
		CAPTURE(c.name);
		DirAccess::remove_file_or_error(path);
		const Ref<RonTestEnemy> enemy = memnew(RonTestEnemy);
		enemy->set_meta("ron_name", c.name);
		// The file is not there yet when the second save is called.
		const Ref<LoadRequest> first = RONSerializer::request_serialize_to_file(path, 5, explicit_names);
		const Ref<LoadRequest> second = RONSerializer::request_serialize_to_file(path, enemy, c.options);
		wait_for_request(first);
		wait_for_request(second);
		REQUIRE(second->get_result().is_valid());
		CHECK(second->get_result()->get_error() == c.error);
		CHECK(TestFailedSaves::has_text(path, "#![enable(explicit_struct_names)]\n5") == (c.error != OK));
	}
	DirAccess::remove_file_or_error(path);
}

} // namespace TestRON
