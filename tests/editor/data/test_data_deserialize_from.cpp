/**************************************************************************/
/*  test_data_deserialize_from.cpp                                        */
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

TEST_FORCE_LINK(test_data_deserialize_from)

#ifdef TOOLS_ENABLED

#include "core/io/data_mapper_options.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/property_selection.h"
#include "core/object/class_db.h"
#include "core/object/method_bind.h"
#include "core/variant/typed_array.h"
#include "editor/data/data_deserialize_from_dialog.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_request.h"
#include "editor/data/editor_data_document.h"
#include "editor/settings/editor_settings.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/path_2d.h"
#include "scene/main/node_records.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, xml.

#if defined(MODULE_JSON_ENABLED) && defined(MODULE_CSV_ENABLED)
namespace TestDataDeserializeFrom {

class DeserializeFromTestItem : public Resource {
	GDCLASS(DeserializeFromTestItem, Resource);

	String item_name;
	int64_t hp = 10;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &DeserializeFromTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &DeserializeFromTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &DeserializeFromTestItem::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &DeserializeFromTestItem::get_hp);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_hp(int64_t p_value) { hp = p_value; }
	int64_t get_hp() const { return hp; }
};

static Array _make_items(int p_count) {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(DeserializeFromTestItem);
		registered = true;
	}
	Array items;
	items.set_typed(Variant::OBJECT, "DeserializeFromTestItem", Variant());
	for (int i = 0; i < p_count; i++) {
		Ref<DeserializeFromTestItem> item;
		item.instantiate();
		item->set_item_name(vformat("item_%d", i));
		item->set_hp(i);
		items.push_back(item);
	}
	return items;
}

TEST_CASE("[Editor][DataDeserializeFrom] Array of 2 with a file of 3: Replace gives 3, Append gives 5 (#869 D2)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	REQUIRE(format != nullptr);
	const String path = "user://deserialize_from_d2.json";
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	PackedStringArray written;
	String message;
	REQUIRE(DataSerializeBackend::write_files(*format, path, _make_items(3), options, Ref<Resource>(), true, false, written, message) == OK);
	const Array current = _make_items(2);
	const Ref<DataResult> result = DataSerializeBackend::read_file(*format, path, current, options, Ref<Resource>());
	REQUIRE(result.is_valid());
	CHECK_MESSAGE(result->is_ok(), result->get_error_message());
	const Array loaded = result->get_value();
	CHECK(Array(DataDeserializeFromDialog::apply_mode(current, loaded, false)).size() == 3);
	CHECK(Array(DataDeserializeFromDialog::apply_mode(current, loaded, true)).size() == 5);
	for (const String &file : written) {
		DirAccess::remove_absolute(file);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataDeserializeFrom] A value that does not fit is found with its record and variable (#869 D3)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	REQUIRE(format != nullptr);
	// The dialog passes the current value (a typed Array) as the type: the empty typed Array registers the test class too.
	const Array current = _make_items(0);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	Dictionary good;
	good["item_name"] = "a";
	good["hp"] = 1;
	Dictionary bad_row;
	bad_row["item_name"] = "b";
	bad_row["hp"] = Array();
	Array records;
	records.push_back(good);
	records.push_back(bad_row);
	Vector<DataDeserializeFromDialog::BadValue> bad;
	HashSet<String> unknown;
	DataDeserializeFromDialog::collect_bad(records, current, options, bad, unknown);
	REQUIRE(bad.size() == 1);
	CHECK(bad[0].record == 1);
	CHECK(bad[0].variable == "hp");
	CHECK(!bad[0].message.is_empty());
	// Bug 39: the note of a flat row points at the file line of its row.
	CHECK(DataDeserializeFromDialog::get_bad_line(true, String(), records, 1, "hp") == 3);
}

TEST_CASE("[Editor][DataDeserializeFrom] A bad value in a nested file names the real line of that value (#869 D3, bug 39)") {
	// Decision of 2026-12-15 in #821: every bad value names its own line, not line 0 and not the line of the first one.
	Dictionary first;
	first["item_name"] = "a";
	first["hp"] = 1;
	Dictionary second;
	second["item_name"] = "b";
	second["hp"] = 2;
	Array records;
	records.push_back(first);
	records.push_back(second);
	const char *names[] = { "JSON", "YAML", "TOML", "XML", "INI" };
	// The line of `hp` of the second record in the text the format writes for these records.
	const int lines[] = { 3, 4, 7, 4, 7 };
	for (int i = 0; i < 5; i++) {
		const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(names[i]);
		if (format == nullptr) {
			continue;
		}
		bool ok = false;
		Variant a0 = records, a1 = Ref<Resource>();
		const Variant *argv[2] = { &a0, &a1 };
		Callable::CallError call_error;
		const Ref<DataResult> written = ClassDB::get_method(format->prefix + "Serializer", "try_serialize")->call(nullptr, argv, 2, call_error);
		ok = written.is_valid() && written->is_ok();
		REQUIRE_MESSAGE(ok, names[i]);
		const String text = written->get_value();
		CHECK_MESSAGE(DataDeserializeFromDialog::get_bad_line(false, text, records, 1, "hp") == lines[i], names[i], "\n", text);
		// The first record has its own line, before the second.
		const int line_first = DataDeserializeFromDialog::get_bad_line(false, text, records, 0, "hp");
		CHECK_MESSAGE(line_first > 0, names[i]);
		CHECK_MESSAGE(line_first < lines[i], names[i]);
	}

	// A record without the variable does not shift the count; a value, a longer name and a missing key are no key.
	const String json = "[\n{\"item_name\": \"hp\"},\n{\"hp_max\": 1, \"hp\": [],\n\"other\": 2}\n]";
	Array uneven;
	uneven.push_back(Dictionary({ { "item_name", "hp" } }));
	uneven.push_back(Dictionary({ { "hp_max", 1 }, { "hp", Array() }, { "other", 2 } }));
	CHECK(DataDeserializeFromDialog::get_bad_line(false, json, uneven, 1, "hp") == 3);
	CHECK(DataDeserializeFromDialog::get_bad_line(false, json, uneven, 1, "other") == 4);
	CHECK(DataDeserializeFromDialog::get_bad_line(false, json, uneven, 0, "hp") == 0);
	CHECK(DataDeserializeFromDialog::get_bad_line(false, json, uneven, 5, "hp") == 0);

	// A picked list: the search starts at the list, the same key in an earlier list is not counted.
	const String named = "{\n\"a\": [{\"hp\": 1}],\n\"b\": [\n{\"hp\": 2},\n{\"hp\": \"x\"}\n]\n}";
	Array list_b;
	list_b.push_back(Dictionary({ { "hp", 2 } }));
	list_b.push_back(Dictionary({ { "hp", "x" } }));
	CHECK(DataDeserializeFromDialog::get_bad_line(false, named, list_b, 1, "hp", "b") == 5);
	CHECK(DataDeserializeFromDialog::find_key_line("<record>\n\t<hp>3</hp>\n</record>", "hp", 0) == 2);
}

TEST_CASE("[Editor][DataDeserializeFrom] Several named lists: the picker lists them and picking one reads that list (#869 D4)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	REQUIRE(format != nullptr);
	const String text = "{\"a\":[{\"item_name\":\"x\",\"hp\":1}],\"b\":[{\"item_name\":\"y\",\"hp\":2},{\"item_name\":\"z\",\"hp\":3}],\"c\":\"no list\"}";
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	const Ref<DataResult> plain = DataSerializeBackend::read_plain_text(*format, text, options);
	REQUIRE(plain.is_valid());
	const PackedStringArray names = DataDeserializeFromDialog::get_list_names(plain->get_value());
	CHECK(names == PackedStringArray({ "a", "b" }));
	CHECK(DataDeserializeFromDialog::get_list_index(names, "b") == 1);
	CHECK(DataDeserializeFromDialog::get_list_index(names, "") == 0);
	options->set("name", "b");
	const Ref<DataResult> picked = DataSerializeBackend::read_plain_text(*format, text, options);
	REQUIRE(picked.is_valid());
	const Array rows = picked->get_value();
	CHECK(rows.size() == 2);
	if (rows.size() == 2) {
		CHECK(Dictionary(rows[0]).get("item_name", "") == "y");
	}
}

TEST_CASE("[Editor][DataDeserializeFrom] A node tree: rows without a node create nothing and change only the found node (#869 D5)") {
	Node2D *source = memnew(Node2D);
	Node2D *source_child = memnew(Node2D);
	source_child->set_name("Child");
	source->add_child(source_child);
	source_child->set_position(Vector2(5, 5));
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties(PackedStringArray({ "position" }));
	TypedArray<Dictionary> records = NodeRecords::collect(source, selection);
	Dictionary missing;
	missing["node_path"] = "Missing";
	missing["type"] = "Node2D";
	records.push_back(missing);

	Node2D *target = memnew(Node2D);
	Node2D *target_child = memnew(Node2D);
	target_child->set_name("Child");
	target->add_child(target_child);
	const int children_before = target->get_child_count();

	DataResult plan_result;
	const Vector<NodeRecords::Change> changes = NodeRecords::plan_apply(target, Array(records), NodeRecords::make_settings(Ref<DataMapperOptions>(), selection), &plan_result);
	CHECK(target->get_child_count() == children_before);
	CHECK(target->get_node_or_null(NodePath("Missing")) == nullptr);
	CHECK(!changes.is_empty());
	for (const NodeRecords::Change &change : changes) {
		CHECK(change.object == target_child->get_instance_id());
		CHECK(change.property == StringName("position"));
	}
	// TODO(#869 D5): the reported row note and "only selection.properties written" are dialog/selection-level: playtest.

	memdelete(source);
	memdelete(target);
}

TEST_CASE("[Editor][DataDeserializeFrom] A resource with no variable change gives no changes, one edited value gives one (#869 D6)") {
	Ref<DeserializeFromTestItem> holder;
	holder.instantiate();
	holder->set_item_name("a");
	holder->set_hp(1);
	Ref<DeserializeFromTestItem> same;
	same.instantiate();
	same->set_item_name("a");
	same->set_hp(1);
	CHECK(DataDeserializeFromDialog::get_resource_changes(holder.ptr(), same.ptr()).is_empty());

	Ref<DeserializeFromTestItem> edited;
	edited.instantiate();
	edited->set_item_name("a");
	edited->set_hp(2);
	const Vector<NodeRecords::Change> changes = DataDeserializeFromDialog::get_resource_changes(holder.ptr(), edited.ptr());
	REQUIRE(changes.size() == 1);
	CHECK(changes[0].property == StringName("hp"));
}

TEST_CASE("[Editor][DataDeserializeFrom] A read stores the format memory with only last_dir and the file memory with list_name and used (#869 M7)") {
	const Dictionary format_memory = DataDeserializeFromDialog::make_format_memory(Dictionary(), "user://folder");
	CHECK(format_memory.get("last_dir", "") == "user://folder");
	CHECK(!format_memory.has("list_name"));
	CHECK(!format_memory.has("used"));

	const String path = "user://deserialize_from_m7.json";
	EditorSettings *settings = EditorSettings::get_singleton();
	REQUIRE(settings != nullptr);
	const Dictionary files_before = settings->get_project_metadata(DataTransferMemory::SECTION, "files", Dictionary());
	DataTransferMemory::store_file(path, "JSON", DataDeserializeFromDialog::make_file_memory(DataTransferMemory::load_file(path, "JSON"), "b"));
	const Dictionary stored = DataTransferMemory::load_file(path, "JSON");
	CHECK(stored.get("list_name", "") == "b");
	CHECK(int64_t(stored.get("used", 0)) > 0);
	settings->set_project_metadata(DataTransferMemory::SECTION, "files", files_before);
	// TODO(#869 M7): "failed read and Cancel store nothing" is in _confirmed (reached only with pending.valid): playtest.
}

TEST_CASE("[Editor][DataDeserializeFrom] A file that is not UTF-8 is found without a console line (#879)") {
	const String path = TestUtils::get_temp_path("deserialize_latin1.csv");
	const auto store = [&](const PackedByteArray &p_bytes) {
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(p_bytes);
	};
	store({ 'n', '\n', 0xE4, 0xF6, '\n' }); // Latin-1.
	CHECK(EditorDataDocument::is_not_utf8(path));
	store({ 0xFF, 0xFE, 'n', 0, '\n', 0 }); // UTF-16.
	CHECK(EditorDataDocument::is_not_utf8(path));
	store({ 0xEF, 0xBB, 0xBF, 'n', '\n', 0xC3, 0xA4, '\n' }); // UTF-8 with a byte order mark.
	CHECK_FALSE(EditorDataDocument::is_not_utf8(path));
	store({});
	CHECK_FALSE(EditorDataDocument::is_not_utf8(path));
	DirAccess::remove_absolute(path);
	CHECK_FALSE(EditorDataDocument::is_not_utf8(path));
}

TEST_CASE("[Editor][SceneTree][DataDeserializeFrom] A resource property without a value takes a file when its class is known (#879)") {
	Path2D *path = memnew(Path2D);
	CHECK(DataDeserializeFromDialog::get_empty_resource_class(path, "curve") == "Curve2D");
	CHECK_MESSAGE(DataDeserializeFromDialog::get_empty_resource_class(path, "material") == "", "Several classes: none is predictable.");
	CHECK(DataDeserializeFromDialog::get_empty_resource_class(path, "position") == "");
	CHECK(DataDeserializeFromDialog::get_empty_resource_class(path, "no_such_property") == "");
	CHECK(DataDeserializeFromDialog::get_empty_resource_class(nullptr, "curve") == "");
	Ref<Curve2D> curve;
	curve.instantiate();
	path->set_curve(curve);
	CHECK_MESSAGE(DataDeserializeFromDialog::get_empty_resource_class(path, "curve") == "", "A property with a value is changed, not created.");
	memdelete(path);
}

} // namespace TestDataDeserializeFrom

#endif // MODULE_JSON_ENABLED && MODULE_CSV_ENABLED

#endif // TOOLS_ENABLED
