/**************************************************************************/
/*  test_data_serialize_backend.cpp                                       */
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

TEST_FORCE_LINK(test_data_serialize_backend)

#ifdef TOOLS_ENABLED

#include "core/io/data_mapper_options.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/property_selection.h"
#include "core/object/class_db.h"
#include "core/object/method_bind.h"
#include "core/variant/typed_array.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_request.h"
#include "scene/2d/node_2d.h"
#include "scene/main/node_records.h"

namespace TestDataSerializeBackend {

class SerializeBackendTestItem : public Resource {
	GDCLASS(SerializeBackendTestItem, Resource);

	String item_name;
	int64_t hp = 10;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &SerializeBackendTestItem::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &SerializeBackendTestItem::get_item_name);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &SerializeBackendTestItem::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &SerializeBackendTestItem::get_hp);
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
		GDREGISTER_CLASS(SerializeBackendTestItem);
		registered = true;
	}
	Array items;
	items.set_typed(Variant::OBJECT, "SerializeBackendTestItem", Variant());
	for (int i = 0; i < p_count; i++) {
		Ref<SerializeBackendTestItem> item;
		item.instantiate();
		item->set_item_name(vformat("item_%d", i));
		item->set_hp(i);
		items.push_back(item);
	}
	return items;
}

static Ref<Resource> _new_json_options() {
	return Ref<Resource>(Object::cast_to<Resource>(ClassDB::instantiate("JSONOptions")));
}

TEST_CASE("[Editor][DataSerializeBackend] Formats come in the fixed order") {
	const Vector<DataSerializeBackend::Format> &formats = DataSerializeBackend::get_formats();
	for (const DataSerializeBackend::Format &format : formats) {
		CHECK(DataSerializeBackend::find_format(format.name) != nullptr);
		CHECK(!format.ending.is_empty());
	}
	if (formats.size() > 1) {
		CHECK(formats[0].name == "JSON");
	}
	CHECK(DataSerializeBackend::find_format("No Such Format") == nullptr);
}

TEST_CASE("[Editor][DataSerializeBackend] Names and sizes") {
	CHECK(DataSerializeBackend::get_default_name("res://data/Items.tres") == "items");
	CHECK(DataSerializeBackend::get_default_name(String()) == "data");
	CHECK(DataSerializeBackend::human_size(100) == "100 B");
	CHECK(DataSerializeBackend::human_size(38 * 1024) == "38 KiB");
	CHECK(DataSerializeBackend::human_size(1) == "1 B");
}

TEST_CASE("[Editor][DataSerializeBackend] Record class, source text and variables") {
	const Array items = _make_items(3);
	CHECK(DataSerializeBackend::get_record_class(items) == "SerializeBackendTestItem");
	CHECK(DataSerializeBackend::describe_source("items.tres", "Entries", items) == U"items.tres · Entries (Array[SerializeBackendTestItem], size 3)");
	const Vector<String> variables = DataSerializeBackend::get_variables(items);
	CHECK(variables.has("item_name"));
	CHECK(variables.has("hp"));
	ERR_PRINT_OFF;
	CHECK(DataSerializeBackend::get_variables(Variant(5)).is_empty());
	ERR_PRINT_ON;

	// One object and a Dictionary have variables too, without errors (#868).
	const Vector<String> object_variables = DataSerializeBackend::get_variables(items[0]);
	CHECK(object_variables.has("item_name"));
	CHECK(object_variables.has("hp"));
	Dictionary record;
	record["name"] = "Sword";
	record["count"] = 2;
	const Vector<String> record_variables = DataSerializeBackend::get_variables(record);
	CHECK(record_variables.size() == 2);
	CHECK(record_variables.has("count"));
}

TEST_CASE("[Editor][DataSerializeBackend] JSON plan lists the data and the layout file") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	if (!format) {
		return;
	}
	const Array items = _make_items(4);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	Vector<DataSerializeBackend::PlannedFile> files;
	String message;
	CHECK(DataSerializeBackend::plan_files(*format, "user://plan_items.json", items, options, Ref<Resource>(), true, true, files, message) == OK);
	REQUIRE(files.size() == 2);
	CHECK(files[0].path == "user://plan_items.json");
	CHECK(!files[0].is_layout);
	CHECK(files[1].is_layout);
	CHECK(files[1].path.contains("_data_layout"));
	files.clear();
	CHECK(DataSerializeBackend::plan_files(*format, "user://plan_items.json", items, options, Ref<Resource>(), true, false, files, message) == OK);
	CHECK(files.size() == 1);
}

TEST_CASE("[Editor][DataSerializeBackend] Only the planned layout file is written next to the data") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("TOML");
	if (!format) {
		return;
	}
	const String folder = "user://serialize_layout_files";
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join("items.toml");
	const Array items = _make_items(3);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	DataSerializeBackend::set_field(options, "name", "Items");
	Vector<DataSerializeBackend::PlannedFile> plan;
	String message;
	REQUIRE(DataSerializeBackend::plan_files(*format, path, items, options, Ref<Resource>(), true, true, plan, message) == OK);
	PackedStringArray written;
	CHECK(DataSerializeBackend::write_files(*format, path, items, options, Ref<Resource>(), true, true, written, message) == OK);
	int layouts = 0;
	for (const String &file : DirAccess::get_files_at(folder)) {
		if (file.get_basename().ends_with("_data_layout")) {
			layouts++;
			CHECK_MESSAGE(written.has(folder.path_join(file)), file); // No stray `items.Items_data_layout.toml` (#868).
		}
	}
	CHECK(layouts == 1);
	for (const String &file : DirAccess::get_files_at(folder)) {
		DirAccess::remove_absolute(folder.path_join(file));
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[Editor][DataSerializeBackend] Serialize As names the planned files that exist already (#868)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	if (!format) {
		return;
	}
	const String folder = "user://serialize_overwrite";
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join("items.json");
	const Array items = _make_items(2);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	Vector<DataSerializeBackend::PlannedFile> plan;
	String message;
	REQUIRE(DataSerializeBackend::plan_files(*format, path, items, options, Ref<Resource>(), true, true, plan, message) == OK);
	CHECK(DataSerializeBackend::get_existing_files(plan).is_empty());
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[]");
	}
	const PackedStringArray existing = DataSerializeBackend::get_existing_files(plan);
	REQUIRE(existing.size() == 1);
	CHECK(existing[0] == path);
	for (const String &file : DirAccess::get_files_at(folder)) {
		DirAccess::remove_absolute(folder.path_join(file));
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[Editor][DataSerializeBackend] An empty file or one without records has no records to deserialize (#868)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	if (!format) {
		return;
	}
	const String path = "user://deserialize_empty.json";
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	const String texts[] = { "", "  \n", "[]", "{}", R"({"items": []})" };
	for (const String &text : texts) {
		{
			const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(text);
		}
		CHECK_MESSAGE(DataSerializeBackend::has_no_records(*format, path, options), text);
	}
	const String full[] = { R"([{"id": 1}])", R"({"hp": 100})" };
	for (const String &text : full) {
		{
			const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(text);
		}
		CHECK_FALSE_MESSAGE(DataSerializeBackend::has_no_records(*format, path, options), text);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataSerializeBackend] Data off and DataLayout on plans only the layout file; both off plan nothing (#868 S9)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("JSON");
	if (!format) {
		return;
	}
	const Array items = _make_items(2);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	Vector<DataSerializeBackend::PlannedFile> files;
	String message;
	REQUIRE(DataSerializeBackend::plan_files(*format, "user://plan_layout_only.json", items, options, Ref<Resource>(), false, true, files, message) == OK);
	REQUIRE(files.size() == 1);
	CHECK(files[0].is_layout);
	REQUIRE(DataSerializeBackend::plan_files(*format, "user://plan_layout_only.json", items, options, Ref<Resource>(), false, false, files, message) == OK);
	CHECK(files.is_empty());
}

// A BinaryLayout of a class, made through ClassDB: the module may be off.
static Ref<Resource> _binary_layout_of(const String &p_class) {
	const MethodBind *method = ClassDB::get_method("BinaryLayout", "create_from_class");
	if (!method) {
		return Ref<Resource>();
	}
	Variant type = p_class;
	Variant mapping = Ref<Resource>();
	const Variant *argv[2] = { &type, &mapping };
	Callable::CallError error;
	return method->call(nullptr, argv, 2, error);
}

TEST_CASE("[Editor][DataSerializeBackend] Binary Layout writes the records of a node tree with a layout made from them (#868 no. 19)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("Binary Layout");
	const MethodBind *from_data_layout = ClassDB::get_method("BinaryLayout", "create_from_data_layout");
	if (!format || !from_data_layout) {
		return;
	}
	Node *root = memnew(Node);
	root->set_name("Level");
	for (int i = 0; i < 2; i++) {
		Node2D *child = memnew(Node2D);
		child->set_name(vformat("Spawn%d", i));
		child->set_position(Vector2(i * 10, 5));
		root->add_child(child);
	}
	Ref<PropertySelection> selection; // As the dialog names them: the ticked class and variable.
	selection.instantiate();
	selection->set_classes(PackedStringArray({ "Node2D" }));
	selection->set_properties(PackedStringArray({ "position" }));
	const TypedArray<Dictionary> records = NodeRecords::collect(root, selection, NodeRecords::SCOPE_CHILDREN);
	REQUIRE(records.size() == 2);
	// As the dialog does when no layout is picked: the flat columns of the records, made binary.
	const Ref<DataLayout> source = DataSerializeBackend::make_binary_source_layout(records);
	REQUIRE(source.is_valid());
	CHECK_FALSE(source->get_columns().is_empty());
	const Variant layout_arg = source;
	const Variant *args[1] = { &layout_arg };
	Callable::CallError error;
	ERR_PRINT_OFF; // The warning that names the left-out `script` (no script on the nodes: type Nil).
	const Ref<Resource> layout = from_data_layout->call(nullptr, args, 1, error);
	ERR_PRINT_ON;
	CHECK(layout.is_valid());
	if (layout.is_null()) {
		memdelete(root);
		return;
	}
	CHECK(int(layout->call("find_field", "script")) < 0);
	CHECK(int(layout->call("find_field", "position.x")) >= 0);
	CHECK(int(layout->call("find_field", "position.y")) >= 0);

	const String folder = "user://serialize_binary_nodes";
	DirAccess::make_dir_recursive_absolute(folder);
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	PackedStringArray written;
	String message;
	CHECK_MESSAGE(DataSerializeBackend::write_files(*format, folder.path_join("spawns.bin"), records, options, layout, true, true, written, message) == OK, message);
	CHECK(FileAccess::exists(folder.path_join("spawns.bin")));
	for (const String &file : DirAccess::get_files_at(folder)) {
		DirAccess::remove_absolute(folder.path_join(file));
	}
	DirAccess::remove_absolute(folder);
	memdelete(root);
}

TEST_CASE("[Editor][DataSerializeBackend] Binary Layout writes a Resource, a Dictionary and a typed array with the picked layout (#868 S13)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("Binary Layout");
	if (!format) {
		return;
	}
	const Array items = _make_items(3);
	const Ref<Resource> layout = _binary_layout_of("SerializeBackendTestItem");
	if (layout.is_null()) {
		return;
	}
	const Ref<Resource> options = DataSerializeBackend::create_options(*format);
	Vector<DataSerializeBackend::PlannedFile> plan;
	String message;
	CHECK(DataSerializeBackend::plan_files(*format, "user://binary_none.bin", items, options, Ref<Resource>(), true, true, plan, message) == ERR_UNCONFIGURED);
	CHECK_FALSE(message.is_empty()); // No layout picked: the write is blocked with a reason.

	Dictionary record;
	record["item_name"] = "Sword";
	record["hp"] = 2;
	const String folder = "user://serialize_binary_targets";
	DirAccess::make_dir_recursive_absolute(folder);
	const Variant targets[] = { items, items[0], record };
	for (const Variant &target : targets) {
		const String path = folder.path_join("items.bin");
		PackedStringArray written;
		CHECK_MESSAGE(DataSerializeBackend::write_files(*format, path, target, options, layout, true, true, written, message) == OK, message);
		CHECK(FileAccess::exists(path));
		CHECK(FileAccess::exists(folder.path_join("items_binary_layout.tres")));
		for (const String &file : DirAccess::get_files_at(folder)) {
			DirAccess::remove_absolute(folder.path_join(file));
		}
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[Editor][DataTransferMemory] The selection of the mapping survives the memory") {
	if (!ClassDB::class_exists("JSONOptions")) {
		return;
	}
	Ref<Resource> options = _new_json_options();
	REQUIRE(options.is_valid());
	Ref<DataMapperOptions> mapping = options->get("mapping");
	REQUIRE(mapping.is_valid());
	Ref<PropertySelection> selection;
	selection.instantiate();
	PackedStringArray chosen;
	chosen.push_back("hp");
	selection->set_properties(chosen);
	mapping->set_selection(selection);

	const Dictionary stored = DataTransferMemory::options_to_dict(options);
	REQUIRE(stored.has("mapping"));
	CHECK(Dictionary(stored["mapping"]).has("selection_properties"));

	Ref<Resource> fresh = _new_json_options();
	DataTransferMemory::options_from_dict(fresh, stored);
	Ref<DataMapperOptions> fresh_mapping = fresh->get("mapping");
	REQUIRE(fresh_mapping.is_valid());
	REQUIRE(fresh_mapping->get_selection().is_valid());
	CHECK(fresh_mapping->get_selection()->get_properties() == chosen);

	// No selection: nothing is stored.
	mapping->set_selection(Ref<PropertySelection>());
	CHECK(!Dictionary(DataTransferMemory::options_to_dict(options)["mapping"]).has("selection_properties"));
}

TEST_CASE("[Editor][DataTransferMemory] Unknown keys are skipped") {
	if (!ClassDB::class_exists("JSONOptions")) {
		return;
	}
	Ref<Resource> options = _new_json_options();
	Dictionary values;
	values["indent"] = "  ";
	values["no_such_option"] = 1;
	ERR_PRINT_OFF;
	DataTransferMemory::options_from_dict(options, values);
	ERR_PRINT_ON;
	CHECK(String(options->get("indent")) == "  ");
}

} // namespace TestDataSerializeBackend

#endif // TOOLS_ENABLED
