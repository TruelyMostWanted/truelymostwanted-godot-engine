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

#include "core/config/project_settings.h"
#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/io/data_mapper_options.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/property_selection.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/method_bind.h"
#include "core/object/undo_redo.h"
#include "core/variant/typed_array.h"
#include "editor/data/data_deserialize_from_dialog.h"
#include "editor/data/data_serialize_as_dialog.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_serialize_settings_popup.h"
#include "editor/data/data_transfer_request.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/docks/node_records_dialog.h"
#include "editor/settings/editor_settings.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/spin_box.h"
#include "scene/main/node_records.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For json.

#ifdef MODULE_JSON_ENABLED
#include "modules/json/json_deserializer.h"
#endif // MODULE_JSON_ENABLED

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

class SerializeBackendTestChoice : public Resource {
	GDCLASS(SerializeBackendTestChoice, Resource);

	int attack = 0;
	int64_t hp = 10;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_attack", "value"), &SerializeBackendTestChoice::set_attack);
		ClassDB::bind_method(D_METHOD("get_attack"), &SerializeBackendTestChoice::get_attack);
		ClassDB::bind_method(D_METHOD("set_hp", "value"), &SerializeBackendTestChoice::set_hp);
		ClassDB::bind_method(D_METHOD("get_hp"), &SerializeBackendTestChoice::get_hp);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "attack", PROPERTY_HINT_ENUM, "Up,Down"), "set_attack", "get_attack");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "hp"), "set_hp", "get_hp");
	}

public:
	void set_attack(int p_value) { attack = p_value; }
	int get_attack() const { return attack; }
	void set_hp(int64_t p_value) { hp = p_value; }
	int64_t get_hp() const { return hp; }
};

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

// Runs a memory test on empty `data_transfer` metadata and puts the metadata of the project back afterwards.
struct MemoryScope {
	EditorSettings *settings = EditorSettings::get_singleton();
	Variant files;
	Variant formats;
	MemoryScope() {
		if (settings) {
			files = settings->get_project_metadata(DataTransferMemory::SECTION, "files", Dictionary());
			formats = settings->get_project_metadata(DataTransferMemory::SECTION, "formats", Dictionary());
			settings->set_project_metadata(DataTransferMemory::SECTION, "files", Dictionary());
			settings->set_project_metadata(DataTransferMemory::SECTION, "formats", Dictionary());
		}
	}
	~MemoryScope() {
		if (settings) {
			settings->set_project_metadata(DataTransferMemory::SECTION, "files", files);
			settings->set_project_metadata(DataTransferMemory::SECTION, "formats", formats);
		}
	}
};

TEST_CASE("[Editor][DataTransferMemory] At most 256 files are remembered, the oldest use goes first (#868 M8)") {
	MemoryScope scope;
	if (!scope.settings) {
		return;
	}
	for (int i = 0; i < DataTransferMemory::MAX_FILES; i++) {
		DataTransferMemory::store_file(vformat("res://data/file_%d.json", i), "JSON", Dictionary());
	}
	DataTransferMemory::store_file("res://data/file_0.json", "JSON", Dictionary()); // Used again: now the newest.
	DataTransferMemory::store_file("res://data/file_new.json", "JSON", Dictionary());
	const Dictionary files = scope.settings->get_project_metadata(DataTransferMemory::SECTION, "files", Dictionary());
	CHECK(files.size() == DataTransferMemory::MAX_FILES);
	CHECK(files.has("res://data/file_new.json"));
	CHECK(files.has("res://data/file_0.json"));
	CHECK_FALSE(files.has("res://data/file_1.json")); // The oldest use.
	CHECK(files.has("res://data/file_2.json"));
}

TEST_CASE("[Editor][DataTransferMemory] The Tree dock layouts of a file are remembered and move with it (#810)") {
	MemoryScope scope;
	if (!scope.settings) {
		return;
	}
	Dictionary layouts;
	layouts["unit"] = "res://data/unit_data_layout.tres";
	DataTransferMemory::store_tree_layouts("res://data/units.toml", layouts);
	DataTransferMemory::store_file("res://data/units.toml", "TOML", Dictionary());
	// Project metadata: the editor writes it to `.godot/editor/` and a restart reads it back.
	const Dictionary back = DataTransferMemory::load_tree_layouts("res://data/units.toml");
	CHECK(String(back.get("unit", String())) == "res://data/unit_data_layout.tres");
	CHECK(DataTransferMemory::find_format_for_file("res://data/units.toml") == "TOML");
	DataTransferMemory::store_tree_layouts("res://data/units.toml", layouts); // Newer than TOML: still no format.
	CHECK(DataTransferMemory::find_format_for_file("res://data/units.toml") == "TOML");

	DataTransferMemory::paths_moved("res://data/", "res://moved/");
	CHECK(DataTransferMemory::load_tree_layouts("res://data/units.toml").is_empty());
	const Dictionary moved = DataTransferMemory::load_tree_layouts("res://moved/units.toml");
	CHECK(String(moved.get("unit", String())) == "res://moved/unit_data_layout.tres");

	DataTransferMemory::store_tree_layouts("res://moved/units.toml", Dictionary()); // "none" for every node.
	CHECK(DataTransferMemory::load_tree_layouts("res://moved/units.toml").is_empty());
}

TEST_CASE("[Editor][DataTransferMemory] A moved file or folder takes its memory along (#868 M9)") {
	MemoryScope scope;
	if (!scope.settings) {
		return;
	}
	Dictionary memory;
	memory["layout"] = "res://data/items_data_layout.tres";
	DataTransferMemory::store_file("res://data/items.json", "JSON", memory);
	Dictionary format;
	format["last_dir"] = "res://data/sub";
	DataTransferMemory::store_format("JSON", format);

	DataTransferMemory::paths_moved("res://data/", "res://moved/");
	CHECK(DataTransferMemory::load_file("res://data/items.json", "JSON").is_empty());
	const Dictionary moved = DataTransferMemory::load_file("res://moved/items.json", "JSON");
	CHECK(String(moved.get("layout", String())) == "res://moved/items_data_layout.tres");
	CHECK(String(DataTransferMemory::load_format("JSON").get("last_dir", String())) == "res://moved/sub");

	// A file of the same prefix that is not inside the folder stays.
	DataTransferMemory::store_file("res://moved_other.json", "JSON", Dictionary());
	DataTransferMemory::paths_moved("res://moved/items.json", "res://items.json");
	CHECK_FALSE(DataTransferMemory::load_file("res://items.json", "JSON").is_empty());
	CHECK_FALSE(DataTransferMemory::load_file("res://moved_other.json", "JSON").is_empty());
}

TEST_CASE("[Editor][DataTransferMemory] Two formats of one file: the newest use is taken (#868 M10)") {
	MemoryScope scope;
	if (!scope.settings) {
		return;
	}
	CHECK(DataTransferMemory::find_format_for_file("res://data/items.yml").is_empty()); // No memory: the first of the order.
	Dictionary older;
	older["used"] = 100;
	Dictionary newer;
	newer["used"] = 200;
	Dictionary per_file;
	per_file["YAML"] = newer;
	per_file["JSON"] = older;
	Dictionary files;
	files["res://data/items.yml"] = per_file;
	scope.settings->set_project_metadata(DataTransferMemory::SECTION, "files", files);
	CHECK(DataTransferMemory::find_format_for_file("res://data/items.yml") == "YAML");
	per_file["JSON"] = Dictionary({ { "used", 300 } });
	files["res://data/items.yml"] = per_file;
	scope.settings->set_project_metadata(DataTransferMemory::SECTION, "files", files);
	CHECK(DataTransferMemory::find_format_for_file("res://data/items.yml") == "JSON");
}

TEST_CASE("[Editor][DataSerializeBackend] Nested lists: CSV writes a file per list with the parent index, INI a section per record (#868 S5)") {
	Array items;
	for (int i = 0; i < 2; i++) {
		Dictionary weapon;
		weapon["name"] = vformat("sword_%d", i);
		Dictionary effect;
		effect["kind"] = "fire";
		effect["power"] = i + 1;
		weapon["effects"] = Array({ effect });
		items.push_back(weapon);
	}
	const String folder = "user://serialize_nested";
	DirAccess::make_dir_recursive_absolute(folder);
	if (const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV")) {
		const Ref<Resource> options = DataSerializeBackend::create_options(*csv);
		PackedStringArray written;
		String message;
		CHECK_MESSAGE(DataSerializeBackend::write_files(*csv, folder.path_join("weapons.csv"), items, options, Ref<Resource>(), true, false, written, message) == OK, message);
		CHECK(written.size() == 2); // weapons.csv and the list of effects.
		bool parent = false;
		for (const String &file : written) {
			if (file != folder.path_join("weapons.csv")) {
				parent = FileAccess::get_file_as_string(file).get_slicec('\n', 0).contains("parent");
			}
		}
		CHECK(parent);
	}
	if (const DataSerializeBackend::Format *ini = DataSerializeBackend::find_format("INI")) {
		const Ref<Resource> options = DataSerializeBackend::create_options(*ini);
		DataSerializeBackend::set_field(options, "name", "weapons");
		PackedStringArray written;
		String message;
		CHECK_MESSAGE(DataSerializeBackend::write_files(*ini, folder.path_join("weapons.ini"), items, options, Ref<Resource>(), true, false, written, message) == OK, message);
		const String text = FileAccess::get_file_as_string(folder.path_join("weapons.ini"));
		CHECK_MESSAGE(text.contains("[weapons/0]"), text);
		CHECK(text.contains("[weapons/1]"));
		// Deserialize From into a Dictionary property passes the Dictionary as the target: one Dictionary (#810 decision).
		// Unnamed, as the dialog reads a file into a Dictionary property.
		const Ref<DataResult> read = DataSerializeBackend::read_file(*ini, folder.path_join("weapons.ini"), Dictionary(), DataSerializeBackend::create_options(*ini), Ref<Resource>());
		REQUIRE(read.is_valid());
		CHECK_MESSAGE(read->is_ok(), read->get_error_message());
		CHECK(read->get_value().get_type() == Variant::DICTIONARY);
	}
	for (const String &file : DirAccess::get_files_at(folder)) {
		DirAccess::remove_absolute(folder.path_join(file));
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

TEST_CASE("[Editor][DataSerializeBackend] The planned size is the size of the written file in every format (#810 S12)") {
	const Array items = _make_items(3);
	const String folder = "user://serialize_planned_size";
	DirAccess::make_dir_recursive_absolute(folder);
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (format.binary) {
			continue; // Binary Layout needs a picked BinaryLayout.
		}
		const Ref<Resource> options = DataSerializeBackend::create_options(format);
		const String path = folder.path_join("items." + format.ending);
		// Round 0: a new file without a list name. Round 1: a new file with a list name. Round 2 reopens that file: it exists,
		// and the named list merges into it.
		PackedStringArray written;
		for (int round = 0; round < 3; round++) {
			if (round == 1) {
				DirAccess::remove_absolute(path);
				DataSerializeBackend::set_field(options, "name", "Items");
			}
			Vector<DataSerializeBackend::PlannedFile> planned;
			String message;
			REQUIRE(DataSerializeBackend::plan_files(format, path, items, options, Ref<Resource>(), true, true, planned, message) == OK);
			written.clear();
			CHECK_MESSAGE(DataSerializeBackend::write_files(format, path, items, options, Ref<Resource>(), true, true, written, message) == OK, message);
			CHECK_MESSAGE(planned.size() == written.size(), format.name);
			for (const DataSerializeBackend::PlannedFile &file : planned) {
				CHECK_MESSAGE(FileAccess::get_size(file.path) == file.size, vformat("%s round %d: %s", format.name, round, file.path.get_file()));
			}
		}
		for (const String &file : written) {
			DirAccess::remove_absolute(file);
		}
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[Editor][DataSerializeBackend] A list name the file cannot take is refused by the plan, not first by the write (#810 S12)") {
	const Array items = _make_items(2);
	const String folder = "user://serialize_planned_refusal";
	DirAccess::make_dir_recursive_absolute(folder);
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (!format.has_name) {
			continue;
		}
		// The file holds a list at its top; then the same file gets a list name.
		const Ref<Resource> options = DataSerializeBackend::create_options(format);
		const String path = folder.path_join("items." + format.ending);
		PackedStringArray written;
		String message;
		REQUIRE(DataSerializeBackend::write_files(format, path, items, options, Ref<Resource>(), true, false, written, message) == OK);
		const int64_t size_before = FileAccess::get_size(path);
		DataSerializeBackend::set_field(options, "name", "Items");
		Vector<DataSerializeBackend::PlannedFile> planned;
		String plan_message;
		ERR_PRINT_OFF;
		const Error plan_error = DataSerializeBackend::plan_files(format, path, items, options, Ref<Resource>(), true, false, planned, plan_message);
		String write_message;
		PackedStringArray written_again;
		const Error write_error = DataSerializeBackend::write_files(format, path, items, options, Ref<Resource>(), true, false, written_again, write_message);
		ERR_PRINT_ON;
		CHECK_MESSAGE((plan_error == OK) == (write_error == OK), format.name);
		CHECK_MESSAGE(plan_message == write_message, format.name);
		if (write_error != OK) {
			CHECK_MESSAGE(FileAccess::get_size(path) == size_before, format.name);
		} else if (!planned.is_empty()) {
			CHECK_MESSAGE(FileAccess::get_size(path) == planned[0].size, format.name);
		}
		DirAccess::remove_absolute(path);
	}
	DirAccess::remove_absolute(folder);
}

// The names of the items in a list, in order.
static PackedStringArray _item_names(const Array &p_values) {
	PackedStringArray names;
	for (const Variant &value : p_values) {
		const SerializeBackendTestItem *item = Object::cast_to<SerializeBackendTestItem>(value);
		names.push_back(item ? item->get_item_name() : String("<not an item>"));
	}
	return names;
}

TEST_CASE("[Editor][DataSerializeBackend] Deserialize From previews the records of a file in every format (#810 D1)") {
	const Array items = _make_items(3);
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (format.binary) {
			continue; // Binary Layout needs a picked BinaryLayout.
		}
		const String path = "user://deserialize_preview." + format.ending;
		const Ref<Resource> options = DataSerializeBackend::create_options(format);
		PackedStringArray written;
		String message;
		REQUIRE(DataSerializeBackend::write_files(format, path, items, options, Ref<Resource>(), true, false, written, message) == OK);
		// The type is the typed Array of the property, as the dialog passes it; a class name stands for one object.
		const Array type = _make_items(0);
		const Ref<DataResult> result = DataSerializeBackend::read_file(format, path, type, options, Ref<Resource>());
		REQUIRE(result.is_valid());
		CHECK_MESSAGE(result->is_ok(), vformat("%s: %s", format.name, result->get_error_message()));
		const PackedStringArray names = _item_names(result->get_value());
		CHECK_MESSAGE(names == PackedStringArray({ "item_0", "item_1", "item_2" }), format.name);
		// The same records as the call in code.
		const StringName deserializer = format.prefix + "Deserializer";
		if (ClassDB::get_method(deserializer, "try_deserialize_from_file_into")) {
			Array target = _make_items(0);
			Variant a0 = path, a1 = target, a2 = options;
			const Variant *argv[3] = { &a0, &a1, &a2 };
			Callable::CallError error;
			const Ref<DataResult> into = ClassDB::get_method(deserializer, "try_deserialize_from_file_into")->call(nullptr, argv, 3, error);
			REQUIRE(into.is_valid());
			CHECK_MESSAGE(into->is_ok(), format.name);
			CHECK_MESSAGE(_item_names(target) == names, format.name);
		}
		for (const String &file : written) {
			DirAccess::remove_absolute(file);
		}
	}
}

TEST_CASE("[Editor][DataSerializeBackend] The menu offers the formats whose module is registered (#810 S2)") {
	// The menu asks ClassDB (decision of 2026-12-11): a format shows when its `<Prefix>Serializer` is registered, in the fixed order.
	const char *names[] = { "JSON", "YAML", "TOML", "TOON", "RON", "XML", "INI", "CSV", "Binary Layout", "Parquet" };
	const char *prefixes[] = { "JSON", "YAML", "TOML", "TOON", "RON", "XML", "INI", "CSV", "BinaryRecord", "Parquet" };
	int last = -1;
	for (int i = 0; i < 10; i++) {
		const DataSerializeBackend::Format *format = DataSerializeBackend::find_format(names[i]);
		CHECK_MESSAGE((format != nullptr) == ClassDB::class_exists(String(prefixes[i]) + "Serializer"), names[i]);
		if (format) {
			const int index = int(format - DataSerializeBackend::get_formats().ptr());
			CHECK_MESSAGE(index > last, names[i]);
			last = index;
		}
	}
	CHECK(DataSerializeBackend::get_formats().size() == last + 1);
}

TEST_CASE("[Editor][DataSerializeBackend][Parquet] Serialize As plans and writes one Parquet file, Deserialize From names its columns (#2228)") {
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("Parquet");
	if (!format) {
		return; // Built without the module.
	}
	CHECK_FALSE(format->has_text());
	CHECK(DataSerializeAsDialog::shows_key(*format));
	CHECK(DataSerializeAsDialog::shows_settings(*format));
	const String path = TestUtils::get_temp_path("serialize_drops.parquet");
	Ref<Resource> options = DataSerializeBackend::create_options(*format);
	REQUIRE(options.is_valid());
	const Array items = _make_items(3);

	// Data and DataLayout ticked, as the dialog opens: still one file.
	Vector<DataSerializeBackend::PlannedFile> plan;
	PackedStringArray written;
	String message;
	REQUIRE(DataSerializeBackend::write_files(*format, path, items, options, Ref<Resource>(), true, true, written, message) == OK);
	CHECK(written == PackedStringArray({ path }));
	CHECK_FALSE(FileAccess::exists(path.get_basename() + "_data_layout.parquet"));
	REQUIRE(DataSerializeBackend::plan_files(*format, path, items, options, Ref<Resource>(), true, true, plan, message) == OK);
	REQUIRE(plan.size() == 1);
	CHECK(plan[0].content == "3 records, 2 columns");
	CHECK(plan[0].size == int64_t(FileAccess::get_size(path)));
	CHECK_FALSE(DataSerializeBackend::has_no_records(*format, path, options));
	const Ref<DataResult> read = DataSerializeBackend::read_file(*format, path, _make_items(0), options, Ref<Resource>());
	REQUIRE(read.is_valid());
	REQUIRE(read->is_ok());
	CHECK(_item_names(read->get_value()) == PackedStringArray({ "item_0", "item_1", "item_2" }));

	SUBCASE("The settings of the export reach the file") {
		options->set("compression", 0);
		written.clear();
		REQUIRE(DataSerializeBackend::write_files(*format, path, _make_items(500), options, Ref<Resource>(), true, true, written, message) == OK);
		const uint64_t plain_size = FileAccess::get_size(path);
		options->set("compression", 1);
		written.clear();
		REQUIRE(DataSerializeBackend::write_files(*format, path, _make_items(500), options, Ref<Resource>(), true, true, written, message) == OK);
		CHECK(FileAccess::get_size(path) < plain_size);
	}

	SUBCASE("A list of objects inside is refused with the way out, the old file stays") {
		const PackedByteArray before = FileAccess::get_file_as_bytes(path);
		Dictionary effect;
		effect["power"] = 3;
		Dictionary shop_item;
		shop_item["item_name"] = "Sword";
		shop_item["effects"] = Array({ effect });
		Array shop;
		shop.push_back(shop_item);
		plan.clear();
		CHECK(DataSerializeBackend::plan_files(*format, path, shop, options, Ref<Resource>(), true, true, plan, message) != OK);
		CHECK(plan.is_empty());
		CHECK(DataSerializeAsDialog::get_refusal(*format, message) == "\"effects\" is a list of objects. Parquet holds one flat table.\nLeave the variable out in Settings, or save as JSON.");
		CHECK(DataSerializeAsDialog::get_refusal(*format, "The disk is full.") == "The disk is full.");
		CHECK(DataSerializeAsDialog::get_refusal(*format, "Writing Parquet: \"tags\" in record 1 is a list of lists.") == "Writing Parquet: \"tags\" in record 1 is a list of lists.");
		written.clear();
		CHECK(DataSerializeBackend::write_files(*format, path, shop, options, Ref<Resource>(), true, true, written, message) != OK);
		CHECK(written.is_empty());
		message = "Writing \"res://drops.parquet\": \"effects\" in record 2 is a list of objects. Parquet holds one flat table: leave it out, or use JSON or SQLite."; // Of a call that got the file.
		CHECK(DataSerializeAsDialog::get_refusal(*format, message) == "\"effects\" is a list of objects. Parquet holds one flat table.\nLeave the variable out in Settings, or save as JSON.");
		CHECK(FileAccess::get_file_as_bytes(path) == before);
	}

	SUBCASE("Each column has its variable, its missing values or is skipped") {
		Array drops;
		for (int i = 0; i < 3; i++) {
			Dictionary drop;
			drop["item_name"] = vformat("item_%d", i);
			if (i != 1) {
				drop["hp"] = i;
			}
			drop["found_in"] = "Cave";
			drops.push_back(drop);
		}
		written.clear();
		REQUIRE(DataSerializeBackend::write_files(*format, path, drops, options, Ref<Resource>(), true, true, written, message) == OK);
		const Vector<DataSerializeBackend::FileColumn> columns = DataSerializeBackend::get_file_columns(*format, path);
		REQUIRE(columns.size() == 3);
		const Variant item = _make_items(1)[0];
		const char *names[] = { "item_name", "hp", "found_in" };
		const char *variables[] = { "item_name", "hp", "" };
		const char *notes[] = { "", "1 missing, keeps the default", "skipped, no such variable" };
		for (int i = 0; i < 3; i++) {
			CHECK(columns[i].name == names[i]);
			const String variable = DataDeserializeFromDialog::find_variable(item, columns[i].name);
			CHECK(variable == variables[i]);
			CHECK(DataDeserializeFromDialog::get_column_note(columns[i], variable, true) == notes[i]);
		}
		CHECK(DataDeserializeFromDialog::find_variable(Dictionary(), "found_in") == "found_in"); // A plain record takes all.
		const Ref<DataResult> loaded = DataSerializeBackend::read_file(*format, path, _make_items(0), options, Ref<Resource>());
		REQUIRE(loaded->is_ok());
		const Ref<SerializeBackendTestItem> second = Array(loaded->get_value())[1];
		REQUIRE(second.is_valid());
		CHECK(second->get_hp() == 10); // The default of the class.
	}

	SUBCASE("A file without records is empty, a file that is no Parquet gives the error of the reader") {
		written.clear();
		REQUIRE(DataSerializeBackend::write_files(*format, path, _make_items(0), options, Ref<Resource>(), true, true, written, message) == OK);
		CHECK(DataSerializeBackend::has_no_records(*format, path, options));
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("no parquet");
		file.unref();
		CHECK_FALSE(DataSerializeBackend::has_no_records(*format, path, options));
		CHECK(DataSerializeBackend::get_file_columns(*format, path).is_empty());
		const Ref<DataResult> broken = DataSerializeBackend::read_plain(*format, path, options);
		REQUIRE(broken.is_valid());
		CHECK_FALSE(broken->is_ok());
	}
	DirAccess::remove_absolute(path);
}

// The plain values of `p_value` (objects as Dictionaries), as a read without a type gives them back.
static Variant _plain_of(const Variant &p_value) {
	return DataMapper::get_singleton()->to_values(p_value);
}

TEST_CASE("[Editor][DataSerializeBackend] Serialize As writes the bytes of the call in code and reads every kind of value back equal (#810 S3)") {
	Dictionary sword;
	sword["name"] = "Sword";
	sword["damage"] = 12;
	Array untyped;
	untyped.push_back(sword.duplicate());
	untyped.push_back(sword.duplicate());
	Dictionary nested;
	Array weapons;
	weapons.push_back(sword.duplicate());
	nested["weapons"] = weapons;
	nested["gold"] = 30;
	Array numbers;
	numbers.set_typed(Variant::INT, StringName(), Variant());
	numbers.push_back(1);
	numbers.push_back(2);
	numbers.push_back(3);
	const Array items = _make_items(3);
	// A node target writes the records of its tree, as the dialog collects them.
	Node2D *root = memnew(Node2D);
	root->set_name("Level");
	Node2D *player = memnew(Node2D);
	player->set_name("Player");
	player->set_position(Vector2(3, 4));
	root->add_child(player);
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties(PackedStringArray({ "position" }));
	const Array records = NodeRecords::collect(root, selection, NodeRecords::SCOPE_SELF_AND_DESCENDANTS);

	const Variant values[] = { items, untyped, nested, numbers, items[0], records };
	const char *kinds[] = { "Array[Item]", "untyped Array", "nested Dictionary", "Array[int]", "Resource", "Node" };
	// The type the Deserialize From dialog reads with: the current value of a list, the class of a resource; none for the rest.
	const Variant types[] = { _make_items(0), Variant(), Variant(), numbers, "SerializeBackendTestItem", Variant() };
	const String folder_a = "user://serialize_bytes_a";
	const String folder_b = "user://serialize_bytes_b";
	DirAccess::make_dir_recursive_absolute(folder_a);
	DirAccess::make_dir_recursive_absolute(folder_b);
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (format.binary) {
			continue; // Covered with a picked BinaryLayout by S13.
		}
		for (int i = 0; i < 6; i++) {
			const String label = vformat("%s, %s", format.name, kinds[i]);
			const Ref<Resource> options = DataSerializeBackend::create_options(format);
			const String path_a = folder_a.path_join("data." + format.ending);
			const String path_b = folder_b.path_join("data." + format.ending);
			PackedStringArray written;
			String message;
			// Data and DataLayout ticked, as the dialog opens (S11).
			const Error err = DataSerializeBackend::write_files(format, path_a, values[i], options, Ref<Resource>(), true, true, written, message);
			Variant a0 = path_b, a1 = values[i], a2 = options;
			const Variant *argv[3] = { &a0, &a1, &a2 };
			Callable::CallError call_error;
			const Ref<DataResult> direct = ClassDB::get_method(format.prefix + "Serializer", "try_serialize_to_file")->call(nullptr, argv, 3, call_error);
			REQUIRE_MESSAGE(direct.is_valid(), label);
			// The dialog refuses what the call refuses, with its message.
			CHECK_MESSAGE((err == OK) == direct->is_ok(), label, ": ", message);
			if (!direct->is_ok()) {
				String refusal = direct->get_error_message();
				if (format.name == "Parquet") {
					// The dialog refuses while it plans in memory: its message names the format, the one of the call names the file.
					const String place = vformat("Writing \"%s\": ", path_b);
					CHECK_MESSAGE(refusal.begins_with(place), label, ": ", refusal);
					refusal = "Writing Parquet: " + refusal.trim_prefix(place);
				}
				CHECK_MESSAGE(message == refusal, label);
			} else if (err == OK) {
				CHECK_MESSAGE(FileAccess::get_file_as_bytes(path_a) == FileAccess::get_file_as_bytes(path_b), label);
				const Ref<DataResult> back = types[i].get_type() == Variant::NIL ? DataSerializeBackend::read_plain(format, path_a, options) : DataSerializeBackend::read_file(format, path_a, types[i], options, Ref<Resource>());
				REQUIRE_MESSAGE(back.is_valid(), label);
				CHECK_MESSAGE(back->is_ok(), label, ": ", back->get_error_message());
				if (i == 5 && back->is_ok()) {
					// The dialog applies the records of a node tree to the nodes: the types come from the properties.
					player->set_position(Vector2());
					const Ref<DataResult> applied = NodeRecords::apply(root, back->get_value());
					CHECK_MESSAGE(applied->is_ok(), label, ": ", applied->get_error_message());
					CHECK_MESSAGE(player->get_position() == Vector2(3, 4), label);
				} else {
					const Variant expected = _plain_of(values[i]);
					const Variant got = _plain_of(back->get_value());
					CHECK_MESSAGE(got == expected, label, ": ", got, " != ", expected);
				}
			}
			for (const String &folder : { folder_a, folder_b }) {
				for (const String &file : DirAccess::get_files_at(folder)) {
					DirAccess::remove_absolute(folder.path_join(file));
				}
			}
		}
	}
	memdelete(root);
	DirAccess::remove_absolute(folder_a);
	DirAccess::remove_absolute(folder_b);
}

TEST_CASE("[Editor][DataDeserializeFrom] Only the values that the rules of RON refuse are marked as wrong (#3288)") {
	const DataSerializeBackend::Format *ron = DataSerializeBackend::find_format("RON");
	if (!ron) {
		return; // Without the ron module.
	}
	GDREGISTER_CLASS(SerializeBackendTestChoice);
	const Ref<Resource> options = DataSerializeBackend::create_options(*ron);
	const Ref<DataResult> plain = DataSerializeBackend::read_plain_text(*ron, "[(attack: Up, hp: 1), (attack: Down, hp: \"no\"), (attack: Left, hp: 2)]", options);
	REQUIRE(plain.is_valid());
	REQUIRE(plain->is_ok());
	Array current;
	current.set_typed(Variant::OBJECT, "SerializeBackendTestChoice", Variant());

	Vector<DataDeserializeFromDialog::BadValue> bad;
	HashSet<String> unknown;
	DataDeserializeFromDialog::collect_bad(plain->get_value(), current, options, bad, unknown, EditorDataFormats::get_singleton()->get_format("RON"));
	REQUIRE(bad.size() == 2);
	CHECK(bad[0].record == 1);
	CHECK(bad[0].variable == "hp");
	CHECK(bad[1].record == 2);
	CHECK(bad[1].variable == "attack");
	CHECK(unknown.is_empty());
}

TEST_CASE("[Editor][DataDeserializeFrom] The name and the extra fields of a RON file go to the resource, and undo takes them back (#3288)") {
	const DataSerializeBackend::Format *ron = DataSerializeBackend::find_format("RON");
	if (!ron) {
		return; // Without the ron module.
	}
	const Ref<SerializeBackendTestItem> item = _make_items(1)[0];
	item->set_meta("own", 1);
	const Ref<Resource> made = _make_items(1)[0];
	made->set_meta("own", 2); // As a script does it in `_init()`.
	UndoRedo *undo_redo = memnew(UndoRedo);
	for (const char *text : { "More(hp: 44, item_name: \"More\", extra: 5)", "(hp: 45, item_name: \"Less\")" }) {
		const Ref<DataResult> read = DataSerializeBackend::read_plain_text(*ron, text, DataSerializeBackend::create_options(*ron), "SerializeBackendTestItem");
		REQUIRE(read.is_valid());
		REQUIRE(read->is_ok());
		const Ref<Resource> loaded = read->get_value();
		loaded->set_meta("own", 2);
		undo_redo->create_action("Deserialize From");
		NodeRecordsDialog::add_apply_changes(DataDeserializeFromDialog::get_metadata_changes(item.ptr(), loaded.ptr(), made.ptr()), undo_redo);
		undo_redo->commit_action();
		const bool first = undo_redo->get_history_count() == 1;
		CHECK(item->get_meta("ron_name") == Variant(first ? "More" : ""));
		CHECK(Dictionary(item->get_meta("ron_fields")).has("extra") == first);
		CHECK(item->get_meta("own") == Variant(1));
	}
	undo_redo->undo();
	CHECK(item->get_meta("ron_name") == Variant("More"));
	undo_redo->undo();
	CHECK_FALSE(item->has_meta("ron_name"));
	CHECK_FALSE(item->has_meta("ron_fields"));
	memdelete(undo_redo);
}

TEST_CASE("[Editor][DataDeserializeFrom] A single resource comes back from every format, also below its name; a foreign file is refused (#879)") {
	Ref<SerializeBackendTestItem> item = _make_items(1)[0];
	item->set_item_name("Solo");
	item->set_hp(42);
	const String folder = "user://serialize_single";
	DirAccess::make_dir_recursive_absolute(folder);
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (format.binary) {
			continue; // Covered with a picked BinaryLayout by S13.
		}
		for (const char *entry_name : { "", "Resource", "My Gear" }) {
			const String name = entry_name;
			if (!name.is_empty() && !format.has_name) {
				continue;
			}
			if (format.name == "XML" && name.contains_char(' ')) {
				continue; // An element name has no space.
			}
			const String label = vformat("%s, name \"%s\"", format.name, name);
			const String path = folder.path_join("solo." + format.ending);
			Dictionary fields;
			if (format.has_name) {
				fields["name"] = name;
			}
			const Ref<Resource> options = DataSerializeAsDialog::resolve_options(format, true, Ref<Resource>(), fields);
			PackedStringArray written;
			String message;
			const Error err = DataSerializeBackend::write_files(format, path, item, options, Ref<Resource>(), true, true, written, message);
			REQUIRE_MESSAGE(err == OK, label, ": ", message);
			PackedStringArray names;
			// The dialog starts without a name.
			const Ref<DataResult> back = DataDeserializeFromDialog::read_resource(format, path, "SerializeBackendTestItem", DataSerializeBackend::create_options(format), Ref<Resource>(), String(), names);
			REQUIRE_MESSAGE(back.is_valid(), label);
			REQUIRE_MESSAGE(back->is_ok(), label, ": ", back->get_error_message());
			const Ref<SerializeBackendTestItem> read = back->get_value();
			if (read.is_null()) {
				FAIL_CHECK(label); // A REQUIRE does not leave the case here.
				continue;
			}
			CHECK_MESSAGE(read->get_item_name() == "Solo", label, ": ", FileAccess::get_file_as_string(path));
			CHECK_MESSAGE(read->get_hp() == 42, label);
			const Ref<DataResult> other = DataSerializeBackend::read_file(format, path, "DataMapperOptions", options, Ref<Resource>());
			const Ref<DataResult> plain = DataSerializeBackend::read_plain(format, path, options);
			if (other->is_ok()) {
				CHECK_MESSAGE(DataDeserializeFromDialog::has_no_known_variable(plain->get_value(), other->get_warnings()), label, ": ", plain->get_value());
			}
			CHECK_FALSE_MESSAGE(DataDeserializeFromDialog::has_no_known_variable(plain->get_value(), back->get_warnings()), label);
			for (const String &file : DirAccess::get_files_at(folder)) {
				DirAccess::remove_absolute(folder.path_join(file));
			}
		}
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[Editor][DataSerializeBackend] A node tree gives the records of its scope and filter; CSV names one layout file per table (#810 S7)") {
	Node2D *root = memnew(Node2D);
	root->set_name("Level");
	Node2D *player = memnew(Node2D);
	player->set_name("Player");
	root->add_child(player);
	Node *loose = memnew(Node);
	loose->set_name("Loose");
	root->add_child(loose);
	Node2D *sword = memnew(Node2D);
	sword->set_name("Sword");
	player->add_child(sword);

	const auto paths = [&](NodeRecords::Scope p_scope, const PackedStringArray &p_filter) {
		PackedStringArray found;
		const TypedArray<Dictionary> records = NodeRecords::collect(root, NodeRecordsDialog::make_selection(p_filter), p_scope);
		for (int i = 0; i < records.size(); i++) {
			found.push_back(Dictionary(records[i]).get("node_path", ""));
		}
		return found;
	};
	// A node gives a row when it has a chosen variable: `Loose` has `process_priority`, not `position`.
	const PackedStringArray all = { "c:Node2D", "c:Node", "position", "process_priority" };
	CHECK(paths(NodeRecords::SCOPE_CHILDREN, all) == PackedStringArray({ "Player", "Loose" }));
	CHECK(paths(NodeRecords::SCOPE_DESCENDANTS, all) == PackedStringArray({ "Player", "Player/Sword", "Loose" }));
	CHECK(paths(NodeRecords::SCOPE_SELF_AND_DESCENDANTS, all) == PackedStringArray({ ".", "Player", "Player/Sword", "Loose" }));
	// The class filter is "is a": Node2D keeps the Node2D nodes only.
	CHECK(paths(NodeRecords::SCOPE_SELF_AND_DESCENDANTS, { "c:Node2D", "position" }) == PackedStringArray({ ".", "Player", "Player/Sword" }));
	CHECK(paths(NodeRecords::SCOPE_SELF_AND_DESCENDANTS, { "c:Node2D", "c:Node", "position" }) == PackedStringArray({ ".", "Player", "Player/Sword" }));

	// CSV of the records: each table gets one layout file, never `nodes.loose_data_layout.loose_data_layout.csv` (bug 20).
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (csv) {
		const String folder = "user://serialize_node_tree";
		DirAccess::make_dir_recursive_absolute(folder);
		const Array records = NodeRecords::collect(root, NodeRecordsDialog::make_selection(all), NodeRecords::SCOPE_SELF_AND_DESCENDANTS);
		PackedStringArray written;
		String message;
		CHECK_MESSAGE(DataSerializeBackend::write_files(*csv, folder.path_join("nodes.csv"), records, DataSerializeBackend::create_options(*csv), Ref<Resource>(), true, true, written, message) == OK, message);
		for (const String &file : DirAccess::get_files_at(folder)) {
			CHECK_MESSAGE(file.count("_data_layout") <= 1, file);
			CHECK_MESSAGE(written.has(folder.path_join(file)), file);
			DirAccess::remove_absolute(folder.path_join(file));
		}
		DirAccess::remove_absolute(folder);
	}
	memdelete(root);
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[Editor][DataSerializeAsDialog] First open: Data and DataLayout ticked, Use Project Defaults ticked (#810 S11, M1)") {
	MemoryScope scope;
	REQUIRE(scope.settings);
	const DataSerializeBackend::Format *json = DataSerializeBackend::find_format("JSON");
	REQUIRE(json);
	DataTransferRequest request;
	request.write_data = false;
	request.write_layout = false;
	request.use_project_defaults = false;
	Ref<Resource> custom;
	Dictionary file_memory;
	DataSerializeAsDialog::load_start(*json, "res://data/new_items.json", request, custom, file_memory);
	CHECK(request.write_data);
	CHECK(request.write_layout);
	CHECK(request.use_project_defaults);
	CHECK(file_memory.is_empty());

	// Ticked, the options are the Project Settings, whatever the own values say; the Project Settings are never written.
	REQUIRE(custom.is_valid());
	const Variant indent_setting = ProjectSettings::get_singleton()->get_setting("data_files/json/indent", Variant());
	custom->set("indent", "\t\t\t");
	const Ref<Resource> resolved = DataSerializeAsDialog::resolve_options(*json, true, custom, Dictionary());
	CHECK(resolved->get("indent") == DataSerializeBackend::create_options(*json)->get("indent"));
	CHECK(DataSerializeAsDialog::resolve_options(*json, false, custom, Dictionary())->get("indent") == Variant("\t\t\t"));
	PackedStringArray written;
	String message;
	CHECK(DataSerializeBackend::write_files(*json, "user://serialize_defaults.json", _make_items(1), DataSerializeAsDialog::resolve_options(*json, false, custom, Dictionary()), Ref<Resource>(), true, false, written, message) == OK);
	CHECK(ProjectSettings::get_singleton()->get_setting("data_files/json/indent", Variant()) == indent_setting);
	for (const String &file : written) {
		DirAccess::remove_absolute(file);
	}
}

TEST_CASE("[Editor][DataSerializeAsDialog] Own values stay while ticked, come back when unticked and after a reopen (#810 M2, M3)") {
	MemoryScope scope;
	REQUIRE(scope.settings);
	const DataSerializeBackend::Format *json = DataSerializeBackend::find_format("JSON");
	REQUIRE(json);
	const String path = "res://data/items.json";
	Ref<Resource> custom = DataSerializeBackend::create_options(*json);
	custom->set("indent", "   ");
	Dictionary fields;
	fields["name"] = "Items";

	// M2: written while ticked, the own values are kept in the memory.
	DataTransferMemory::store_file(path, json->name, DataSerializeAsDialog::make_file_memory(true, custom, fields, Ref<Resource>(), String()));
	DataTransferRequest request;
	Ref<Resource> loaded;
	Dictionary file_memory;
	DataSerializeAsDialog::load_start(*json, path, request, loaded, file_memory);
	CHECK(request.use_project_defaults);
	CHECK(loaded->get("indent") == Variant("   "));
	CHECK(DataSerializeAsDialog::resolve_options(*json, false, loaded, file_memory)->get("indent") == Variant("   "));

	// M3: written unticked, the reopen starts unticked with the values and the name.
	DataTransferMemory::store_file(path, json->name, DataSerializeAsDialog::make_file_memory(false, custom, fields, Ref<Resource>(), String()));
	DataSerializeAsDialog::load_start(*json, path, request, loaded, file_memory);
	CHECK_FALSE(request.use_project_defaults);
	CHECK(loaded->get("indent") == Variant("   "));
	CHECK(file_memory.get("name", "") == Variant("Items"));
	// Another file of the same format was never changed: project defaults.
	DataSerializeAsDialog::load_start(*json, "res://data/other.json", request, loaded, file_memory);
	CHECK(request.use_project_defaults);
}
#endif // MODULE_JSON_ENABLED

// The warnings and errors printed to the console while it is alive.
struct ConsoleCollector {
	Vector<String> messages;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ConsoleCollector *>(p_self)->messages.push_back(String::utf8(p_error) + " " + String::utf8(p_message));
	}
	ConsoleCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ConsoleCollector() { remove_error_handler(&handler); }
};

TEST_CASE("[Editor][DataSerializeAsDialog] An unsaved layout is remembered as an empty path; the dialog notes it, the console stays quiet (#810 M6)") {
	// Decision of 2026-12-15 in #810: a normal Binary Layout write with the layout box unticked prints no console warning.
	const Ref<Resource> unsaved = memnew(Resource);
	Dictionary file;
	{
		ConsoleCollector console;
		file = DataSerializeAsDialog::make_file_memory(true, Ref<Resource>(), Dictionary(), unsaved, String());
		CHECK_MESSAGE(console.messages.is_empty(), String("\n").join(console.messages));
	}
	CHECK(file.get("layout", "x") == Variant(""));
	CHECK_FALSE(DataSerializeAsDialog::get_layout_note(unsaved, String()).is_empty());
	// Written next to the data, it is remembered by that path; a saved one by its own. Neither gets a note.
	file = DataSerializeAsDialog::make_file_memory(true, Ref<Resource>(), Dictionary(), unsaved, "res://data/items_binary_layout.tres");
	CHECK(file.get("layout", "") == Variant("res://data/items_binary_layout.tres"));
	CHECK(DataSerializeAsDialog::get_layout_note(unsaved, "res://data/items_binary_layout.tres").is_empty());
	const Ref<Resource> saved = memnew(Resource);
	saved->set_path_cache("res://layouts/items.tres");
	file = DataSerializeAsDialog::make_file_memory(true, Ref<Resource>(), Dictionary(), saved, String());
	CHECK(file.get("layout", "") == Variant("res://layouts/items.tres"));
	CHECK(DataSerializeAsDialog::get_layout_note(saved, String()).is_empty());
	CHECK(DataSerializeAsDialog::get_layout_note(Ref<Resource>(), String()).is_empty());

	// The whole write of the dialog: Data ticked, BinaryLayout unticked, a layout that was never saved.
	const DataSerializeBackend::Format *format = DataSerializeBackend::find_format("Binary Layout");
	const Ref<Resource> layout = format ? _binary_layout_of("SerializeBackendTestItem") : Ref<Resource>();
	if (layout.is_valid()) {
		const String path = "user://serialize_m6.bin";
		PackedStringArray written;
		String message;
		ConsoleCollector console;
		CHECK_MESSAGE(DataSerializeBackend::write_files(*format, path, _make_items(2), DataSerializeBackend::create_options(*format), layout, true, false, written, message) == OK, message);
		file = DataSerializeAsDialog::make_file_memory(false, DataSerializeBackend::create_options(*format), Dictionary(), layout, String());
		CHECK_MESSAGE(console.messages.is_empty(), String("\n").join(console.messages));
		CHECK(file.get("layout", "x") == Variant(""));
		CHECK_FALSE(FileAccess::exists("user://serialize_m6_binary_layout.tres"));
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[Editor][DataSerializeAsDialog] Name for JSON, YAML, TOML, XML, INI; entry name for an XML list; key where the options have it (#810 S15, S16)") {
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		const bool named = format.name == "JSON" || format.name == "YAML" || format.name == "TOML" || format.name == "TOON" || format.name == "XML" || format.name == "INI";
		CHECK_MESSAGE(DataSerializeAsDialog::shows_name(format) == named, format.name);
		CHECK_MESSAGE(DataSerializeAsDialog::shows_entry_name(format, DataTransferRequest::TARGET_COLLECTION) == (format.name == "XML"), format.name);
		CHECK_FALSE(DataSerializeAsDialog::shows_entry_name(format, DataTransferRequest::TARGET_RESOURCE));
		CHECK_MESSAGE(DataSerializeAsDialog::shows_key(format) == DataSerializeBackend::has_property(DataSerializeBackend::create_options(format).ptr(), "key"), format.name);
	}
	const DataSerializeBackend::Format *xml = DataSerializeBackend::find_format("XML");
	if (xml) {
		Dictionary fields;
		fields["name"] = "Inventory";
		fields["record_name"] = "Weapon";
		const Ref<Resource> options = DataSerializeAsDialog::resolve_options(*xml, true, Ref<Resource>(), fields);
		PackedStringArray written;
		String message;
		REQUIRE(DataSerializeBackend::write_files(*xml, "user://serialize_entry.xml", _make_items(2), options, Ref<Resource>(), true, false, written, message) == OK);
		const String text = FileAccess::get_file_as_string("user://serialize_entry.xml");
		CHECK(text.contains("<Inventory"));
		CHECK(text.contains("<Weapon"));
		DirAccess::remove_absolute("user://serialize_entry.xml");
	}
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (csv) {
		REQUIRE(DataSerializeAsDialog::shows_key(*csv));
		Ref<Resource> custom = DataSerializeBackend::create_options(*csv);
		Dictionary fields;
		fields["key"] = "item_name";
		// The tick does not cover the key: it reaches the options ticked or not, and the memory keeps it per file.
		CHECK(DataSerializeAsDialog::resolve_options(*csv, true, custom, fields)->get("key") == Variant("item_name"));
		CHECK(DataSerializeAsDialog::resolve_options(*csv, false, custom, fields)->get("key") == Variant("item_name"));
		CHECK(DataSerializeAsDialog::make_file_memory(true, custom, fields, Ref<Resource>(), String()).get("key", "") == Variant("item_name"));
	}
}

TEST_CASE("[Editor][DataSerializeAsDialog] Save to: the ending of the format is added, a foreign one gets a hint, no name is no file (#879)") {
	DataSerializeBackend::Format json;
	json.name = "JSON";
	json.ending = "json";
	CHECK(DataSerializeAsDialog::get_target_path(json, " res://out/noext ") == "res://out/noext.json");
	CHECK(DataSerializeAsDialog::get_target_path(json, "res://out/dot.") == "res://out/dot.json");
	CHECK(DataSerializeAsDialog::get_target_path(json, "res://v1.2/noext") == "res://v1.2/noext.json");
	CHECK(DataSerializeAsDialog::get_target_path(json, "res://out/x.txt") == "res://out/x.txt");
	CHECK(DataSerializeAsDialog::get_target_path(json, "res://out/UP.JSON") == "res://out/UP.JSON");
	for (const String &text : PackedStringArray({ "", "  ", "res://", "res://out/", "res://out/.json" })) {
		CHECK_MESSAGE(DataSerializeAsDialog::get_target_path(json, text) == "", text);
	}
	CHECK(DataSerializeAsDialog::get_ending_note(json, "res://out/UP.JSON") == "");
#ifdef MODULE_YAML_ENABLED
	DataSerializeBackend::Format yaml;
	yaml.name = "YAML";
	yaml.ending = "yaml";
	CHECK(DataSerializeAsDialog::get_ending_note(yaml, "res://out/a.yml") == "");
#endif // MODULE_YAML_ENABLED
	CHECK(DataSerializeAsDialog::get_ending_note(json, "") == "");
	CHECK(DataSerializeAsDialog::get_ending_note(json, "res://out/x.txt").contains("x.txt"));
	CHECK(DataSerializeAsDialog::get_ending_note(json, "res://out/x.yaml").contains(".json"));
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[Editor][DataSerializeBackend] A read-only target names the file and the reason and stays as it was (#879)") {
	const DataSerializeBackend::Format *json = DataSerializeBackend::find_format("JSON");
	REQUIRE(json);
	const String path = TestUtils::get_temp_path("serialize_read_only.json");
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("old");
	}
	CHECK(DataSerializeBackend::get_write_problem(path) == "");
	CHECK(DataSerializeBackend::get_write_problem(path + ".missing") == "");
	if (FileAccess::set_read_only_attribute(path, true) == OK) { // Linux has no such attribute.
		PackedStringArray written;
		String message;
		CHECK(DataSerializeBackend::write_files(*json, path, _make_items(2), _new_json_options(), Ref<Resource>(), true, true, written, message) == ERR_FILE_CANT_WRITE);
		CHECK(message.contains(path));
		CHECK(message.contains("read-only"));
		CHECK_FALSE(message.contains(".tmp"));
		CHECK(written.is_empty());
		CHECK(FileAccess::get_file_as_string(path) == "old");
		CHECK_FALSE(FileAccess::exists(path.get_basename() + "_data_layout.json"));
		FileAccess::set_read_only_attribute(path, false);
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Editor][DataSerializeBackend] The layout file keeps the type of every column for the loader (#879)") {
	const DataSerializeBackend::Format *json = DataSerializeBackend::find_format("JSON");
	REQUIRE(json);
	const String path = TestUtils::get_temp_path("layout_types.json");
	const String layout_path = path.get_basename() + "_data_layout.json";
	const Array items = _make_items(2);
	const Ref<DataLayout> expected = DataSerializeBackend::make_layout(items);
	REQUIRE(expected.is_valid());
	PackedStringArray written;
	String message;
	REQUIRE(DataSerializeBackend::write_files(*json, path, items, DataSerializeBackend::create_options(*json), Ref<Resource>(), true, true, written, message) == OK);
	const Ref<DataLayout> loaded = JSONDeserializer::load_layout(path);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_columns().size() == expected->get_columns().size());
	for (int i = 0; i < expected->get_columns().size(); i++) {
		const Ref<DataLayoutColumn> from = expected->get_columns()[i];
		const Ref<DataLayoutColumn> to = loaded->get_columns()[i];
		CHECK(to->get_name() == from->get_name());
		CHECK(to->get_value_type() == from->get_value_type());
		CHECK(to->get_kind() == from->get_kind());
	}
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(layout_path);
}

TEST_CASE("[Editor][DataSerializeSettingsPopup] Save As next to the data with the dialog fields; Load takes a copy or refuses another class (#810 M11)") {
	CHECK(DataSerializeSettingsPopup::get_default_save_path("res://data/items.json") == "res://data/items_options.tres");
	const DataSerializeBackend::Format *json = DataSerializeBackend::find_format("JSON");
	REQUIRE(json);
	Ref<Resource> shown = DataSerializeBackend::create_options(*json);
	shown->set("indent", "  ");
	Dictionary fields;
	fields["name"] = "Items";
	const Ref<Resource> resolved = DataSerializeAsDialog::resolve_options(*json, false, shown, fields);
	const String path = "user://serialize_items_options.tres";
	REQUIRE(ResourceSaver::save(DataSerializeSettingsPopup::make_saved(shown, resolved), path) == OK);

	const Ref<Resource> saved = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(saved.is_valid());
	CHECK(saved->get("name") == Variant("Items"));
	CHECK(saved->get("indent") == Variant("  "));

	// Load: the values arrive, the dialog fields stay with the dialog, nothing is linked to the file.
	Ref<Resource> custom = DataSerializeBackend::create_options(*json);
	String message;
	CHECK(DataSerializeSettingsPopup::load_into(custom, path, message) == OK);
	CHECK(custom->get("indent") == Variant("  "));
	CHECK(custom->get("name") == Variant(""));
	const Ref<Resource> mapping = custom->get("mapping");
	const Ref<Resource> loaded = ResourceLoader::load(path);
	if (mapping.is_valid() && loaded.is_valid()) {
		CHECK(mapping != Ref<Resource>(loaded->get("mapping")));
	}

	// Another class: an error line, nothing changes.
	const DataSerializeBackend::Format *yaml = DataSerializeBackend::find_format("YAML");
	if (yaml) {
		Ref<Resource> other = DataSerializeBackend::create_options(*yaml);
		const Dictionary before = DataTransferMemory::options_to_dict(other);
		CHECK(DataSerializeSettingsPopup::load_into(other, path, message) != OK);
		CHECK_FALSE(message.is_empty());
		CHECK(DataTransferMemory::options_to_dict(other) == before);
	}
	DirAccess::remove_absolute(path);
}
#endif // MODULE_JSON_ENABLED

// `Settings...` opened for the options of a format, with Use Project Defaults not ticked.
class SettingsPopupScope {
	bool embedding = false;

public:
	DataSerializeSettingsPopup *popup = nullptr;
	Ref<Resource> options;

	explicit SettingsPopupScope(const DataSerializeBackend::Format &p_format) {
		Window *root = SceneTree::get_singleton()->get_root();
		embedding = root->is_embedding_subwindows();
		root->set_embedding_subwindows(true);
		popup = memnew(DataSerializeSettingsPopup);
		root->add_child(popup);
		options = DataSerializeBackend::create_options(p_format);
		reopen(p_format);
	}

	~SettingsPopupScope() {
		memdelete(popup);
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->get_root()->set_embedding_subwindows(embedding);
	}

	void reopen(const DataSerializeBackend::Format &p_format) {
		popup->popup_for(p_format, options, false, "this file", { "item_name", "hp" });
		MessageQueue::get_singleton()->flush();
	}

	void press(Button *p_button) {
		p_button->emit_signal(SceneStringName(pressed));
		MessageQueue::get_singleton()->flush();
	}

	// The control beside the name of a property; null when it is not shown.
	Control *find(const StringName &p_property, Node *p_parent = nullptr) const {
		for (Node *child : (p_parent ? p_parent : popup->get_child(0, false))->iterate_children()) {
			const Label *label = child->get_child_count() == 2 ? Object::cast_to<Label>(child->get_child(0)) : nullptr;
			if (label && label->get_text() == String(p_property).capitalize()) {
				return Object::cast_to<Control>(child->get_child(1));
			}
			if (Control *control = find(p_property, child)) {
				return control;
			}
		}
		return nullptr;
	}

	void type(const StringName &p_property, const String &p_text) const {
		LineEdit *edit = Object::cast_to<LineEdit>(find(p_property));
		REQUIRE(edit);
		edit->set_text(p_text);
		edit->emit_signal(SceneStringName(text_changed), p_text);
	}
};

// Another value through the control, as the user gives it.
static void change_control(Control *p_control) {
	if (CheckBox *check = Object::cast_to<CheckBox>(p_control)) {
		check->set_pressed(!check->is_pressed());
	} else if (OptionButton *option = Object::cast_to<OptionButton>(p_control)) {
		const int index = (option->get_selected() + 1) % option->get_item_count();
		option->select(index);
		option->emit_signal(SceneStringName(item_selected), index);
	} else if (MenuButton *flags = Object::cast_to<MenuButton>(p_control)) {
		flags->get_popup()->emit_signal(SceneStringName(id_pressed), 0); // A tick at the first flag.
	} else if (SpinBox *spin = Object::cast_to<SpinBox>(p_control)) {
		spin->set_value(spin->get_value() < spin->get_max() ? spin->get_value() + 1 : spin->get_min());
	} else if (LineEdit *edit = Object::cast_to<LineEdit>(p_control)) {
		edit->set_text(edit->get_text() == ";" ? "|" : ";");
		edit->emit_signal(SceneStringName(text_changed), edit->get_text());
	}
}

TEST_CASE("[Editor][SceneTree][DataSerializeSettingsPopup] A typed separator reaches the options (#868)") {
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (!csv) {
		return; // Without the csv module.
	}
	SettingsPopupScope scope(*csv);
	scope.type("separator", ";");
	scope.press(scope.popup->get_ok_button());
	CHECK(scope.options->get("separator") == Variant(";"));
	scope.reopen(*csv);
	const LineEdit *edit = Object::cast_to<LineEdit>(scope.find("separator"));
	REQUIRE(edit);
	CHECK(edit->get_text() == ";");
}

TEST_CASE("[Editor][SceneTree][DataSerializeSettingsPopup] Every field changed through its control changes the options on OK (#2759)") {
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		if (DataSerializeBackend::create_options(format).is_null()) {
			continue;
		}
		CAPTURE(format.name);
		SettingsPopupScope scope(format);
		int changed = 0;
		for (const bool in_mapping : { false, true }) {
			const Ref<Resource> before = in_mapping ? Ref<Resource>(scope.options->get("mapping")) : scope.options;
			REQUIRE(before.is_valid());
			List<PropertyInfo> properties;
			before->get_property_list(&properties);
			for (const PropertyInfo &info : properties) {
				Control *control = info.name == "selection" ? nullptr : scope.find(info.name);
				if (!control) {
					continue;
				}
				CAPTURE(info.name);
				const Variant old_value = before->get(info.name);
				change_control(control);
				scope.press(scope.popup->get_ok_button());
				const Ref<Resource> after = in_mapping ? Ref<Resource>(scope.options->get("mapping")) : scope.options;
				CHECK(after->get(info.name) != old_value);
				scope.reopen(format);
				changed++;
			}
		}
		CHECK(changed >= 3); // The three of the mapping are in every format.
	}
}

TEST_CASE("[Editor][SceneTree][DataSerializeSettingsPopup] Cancel leaves the options as they were (#2759)") {
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (!csv) {
		return; // Without the csv module.
	}
	SettingsPopupScope scope(*csv);
	const Dictionary before = DataTransferMemory::options_to_dict(scope.options);
	CheckBox *header = Object::cast_to<CheckBox>(scope.find("header"));
	MenuButton *selection = Object::cast_to<MenuButton>(scope.find("selection"));
	REQUIRE(header);
	REQUIRE(selection);
	const bool was_pressed = header->is_pressed();
	header->set_pressed(!was_pressed);
	selection->get_popup()->emit_signal("id_pressed", 0);
	scope.press(scope.popup->get_cancel_button());
	CHECK(DataTransferMemory::options_to_dict(scope.options) == before);
	scope.reopen(*csv);
	header = Object::cast_to<CheckBox>(scope.find("header"));
	REQUIRE(header);
	CHECK(header->is_pressed() == was_pressed);
}

TEST_CASE("[Editor][SceneTree][DataSerializeSettingsPopup] A refused separator is named and OK waits for another one (#2759)") {
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (!csv) {
		return; // Without the csv module.
	}
	SettingsPopupScope scope(*csv);
	ERR_PRINT_OFF;
	scope.type("separator", ";;");
	ERR_PRINT_ON;
	CHECK(scope.popup->get_ok_button()->is_disabled());
	bool named = false;
	for (const Variant &node : scope.popup->find_children("*", "Label", true, false)) {
		const Label *label = Object::cast_to<Label>(node);
		named = named || (label->is_visible() && label->get_text() == "Separator does not take this value.");
	}
	CHECK(named);
	scope.type("separator", ";");
	CHECK_FALSE(scope.popup->get_ok_button()->is_disabled());
	scope.press(scope.popup->get_ok_button());
	CHECK(scope.options->get("separator") == Variant(";"));
}

TEST_CASE("[Editor][SceneTree][DataSerializeSettingsPopup] A refused separator stays named after Save As and a failed Load (#3106)") {
	const DataSerializeBackend::Format *csv = DataSerializeBackend::find_format("CSV");
	if (!csv) {
		return; // Without the csv module.
	}
	SettingsPopupScope scope(*csv);
	const auto is_named = [&]() {
		for (const Variant &node : scope.popup->find_children("*", "Label", true, false)) {
			const Label *label = Object::cast_to<Label>(node);
			if (label->is_visible() && label->get_text().contains("Separator does not take this value.")) {
				return true;
			}
		}
		return false;
	};
	const TypedArray<Node> dialogs = scope.popup->find_children("*", "EditorFileDialog", true, false); // Save As..., Load...
	REQUIRE(dialogs.size() == 2);
	const String path = TestUtils::get_temp_path("refused_separator_options.tres");
	ERR_PRINT_OFF;
	scope.type("separator", ";;");
	ERR_PRINT_ON;
	Object::cast_to<Node>(dialogs[0])->emit_signal("file_selected", path);
	CHECK(FileAccess::exists(path));
	CHECK(is_named());
	CHECK(scope.popup->get_ok_button()->is_disabled());
	DirAccess::remove_absolute(path);
	ERR_PRINT_OFF;
	Object::cast_to<Node>(dialogs[1])->emit_signal("file_selected", path); // Gone.
	ERR_PRINT_ON;
	CHECK(is_named());
	CHECK(scope.popup->get_ok_button()->is_disabled());
}

TEST_CASE("[Editor][DataSerializeAsDialog] A format without options has no Settings and passes null (#810 M12)") {
	DataSerializeBackend::Format fake;
	fake.name = "No Options";
	fake.prefix = "NoSuchFormat";
	fake.ending = "nof";
	CHECK(DataSerializeBackend::create_options(fake).is_null());
	CHECK_FALSE(DataSerializeAsDialog::shows_settings(fake));
	CHECK(DataSerializeAsDialog::resolve_options(fake, false, Ref<Resource>(), Dictionary()).is_null());
	for (const DataSerializeBackend::Format &format : DataSerializeBackend::get_formats()) {
		CHECK_MESSAGE(DataSerializeAsDialog::shows_settings(format) == DataSerializeBackend::create_options(format).is_valid(), format.name);
	}
}

TEST_CASE("[Editor][DataTransferMemory] The 0.3.2 NodeTableDialog memory is ignored, not migrated (#810 M13)") {
	MemoryScope scope;
	REQUIRE(scope.settings);
	Dictionary old_entry;
	old_entry["format"] = "JSON";
	old_entry["path"] = "res://data/nodes.json";
	scope.settings->set_project_metadata("NodeTableDialog", "0123456789abcdef", old_entry);
	CHECK(DataTransferMemory::load_format("JSON").is_empty());
	CHECK(DataTransferMemory::load_file("res://data/nodes.json", "JSON").is_empty());
	CHECK(DataTransferMemory::find_format_for_file("res://data/nodes.json").is_empty());
	CHECK(Dictionary(scope.settings->get_project_metadata(DataTransferMemory::SECTION, "files", Dictionary())).is_empty());
	scope.settings->set_project_metadata("NodeTableDialog", "0123456789abcdef", Variant());
}

} // namespace TestDataSerializeBackend

#endif // TOOLS_ENABLED
