/**************************************************************************/
/*  test_data_table_schema.cpp                                            */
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

TEST_FORCE_LINK(test_data_table_schema)

#include "core/io/csv_format.h"
#include "core/io/data_table_schema.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/os/os.h"

#include "modules/modules_enabled.gen.h" // For gdscript.

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace TestDataTableSchema {

static Ref<DataTableColumn> make_field(const StringName &p_name, Variant::Type p_type) {
	Ref<DataTableColumn> field;
	field.instantiate();
	field->set_column_name(p_name);
	field->set_value_type(p_type);
	return field;
}

// Items schema: id (int, unique, required), name (String, not empty), rarity (enum), hp (0..100), code (pattern).
static Ref<DataTableSchema> make_item_schema() {
	Ref<DataTableSchema> schema;
	schema.instantiate();
	Ref<DataTableColumn> id = make_field("id", Variant::INT);
	id->set_required(true);
	id->set_unique(true);
	schema->add_column(id);
	Ref<DataTableColumn> item_name = make_field("name", Variant::STRING);
	item_name->set_allow_empty(false);
	schema->add_column(item_name);
	Ref<DataTableColumn> rarity = make_field("rarity", Variant::STRING);
	rarity->set_enum_values(PackedStringArray{ "common", "rare" });
	schema->add_column(rarity);
	Ref<DataTableColumn> hp = make_field("hp", Variant::INT);
	hp->set_range(0, 100);
	hp->set_default_value(10);
	schema->add_column(hp);
	Ref<DataTableColumn> code = make_field("code", Variant::STRING);
	code->set_pattern("[A-Z]{2}[0-9]+");
	schema->add_column(code);
	return schema;
}

static bool has_issue(const Ref<DataTableValidation> &p_validation, DataTableValidation::IssueKind p_kind, const StringName &p_field, int p_row = DataTableValidation::POSITION_NONE) {
	for (int i = 0; i < p_validation->get_issue_count(); i++) {
		if (p_validation->get_issue_kind(i) == p_kind && p_validation->get_issue_column_name(i) == p_field && p_validation->get_issue_row(i) == p_row) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[DataTableSchema] DataTableColumn hint parsing and text conversion") {
	Ref<DataTableColumn> field = make_field("hp", Variant::INT);
	field->set_range(0, 100);
	CHECK(field->get_hint() == PROPERTY_HINT_RANGE);
	String message;
	CHECK(field->check_hint(50, message) == DataTableValidation::ISSUE_KIND_MAX);
	CHECK(field->check_hint(101, message) == DataTableValidation::ISSUE_KIND_OUT_OF_RANGE);
	field->set_hint_string("0,100,1,or_greater");
	CHECK(field->check_hint(101, message) == DataTableValidation::ISSUE_KIND_MAX);

	Ref<DataTableColumn> level = make_field("level", Variant::INT);
	level->set_hint(PROPERTY_HINT_ENUM);
	level->set_hint_string("Low,High:5,Top");
	CHECK(level->check_hint(0, message) == DataTableValidation::ISSUE_KIND_MAX);
	CHECK(level->check_hint(6, message) == DataTableValidation::ISSUE_KIND_MAX);
	CHECK(level->check_hint(1, message) == DataTableValidation::ISSUE_KIND_NOT_IN_ENUM);

	Variant value;
	CHECK(field->convert_text(" 42 ", value));
	CHECK(value == Variant(42));
	CHECK_FALSE(field->convert_text("4x", value));
	CHECK(DataTableColumn::text_to_type(Variant::VECTOR2, "Vector2(1, 2)", value));
	CHECK(value == Variant(Vector2(1, 2)));
	CHECK(DataTableColumn::text_to_type(Variant::BOOL, "TRUE", value));
	CHECK(value == Variant(true));
	// JSON numbers are floats: a float without fraction is a valid int.
	CHECK(DataTableColumn::coerce(Variant::INT, 3.0, value));
	CHECK(value.get_type() == Variant::INT);
	CHECK_FALSE(DataTableColumn::coerce(Variant::INT, 3.5, value));
	CHECK(DataTableColumn::value_to_text(Vector2(1, 2)) == "Vector2(1, 2)");
}

TEST_CASE("[DataTableSchema] create_from_dictionary() and field access") {
	Dictionary nested;
	nested["x"] = Variant::INT;
	Dictionary shape;
	shape["name"] = Variant::STRING;
	shape["pos"] = nested;
	shape["tags"] = Array{ Variant::STRING };
	Ref<DataTableSchema> schema = DataTableSchema::create_from_dictionary(shape);
	REQUIRE(schema->get_columns().size() == 3);
	CHECK(schema->find_column("pos") == 1);
	CHECK(schema->get_column("name")->is_required());
	CHECK(schema->get_column("pos")->get_schema()->get_column("x")->get_value_type() == Variant::INT);
	CHECK(schema->get_column("tags")->get_element_type() == Variant::STRING);
	CHECK(schema->convert_value("name", "abc") == Variant("abc"));
	schema->remove_column(0);
	CHECK(schema->find_column("name") == -1);
}

TEST_CASE("[DataTableSchema] Dictionary validation reports every issue kind with field and path") {
	Ref<DataTableSchema> schema = make_item_schema();
	Dictionary data;
	data["name"] = "";
	data["rarity"] = "epic";
	data["hp"] = 150;
	data["code"] = "x1";
	data["colour"] = "red";
	Ref<DataTableValidation> result = schema->validate(data);
	CHECK_FALSE(result->is_valid());
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_MISSING_COLUMN, "id"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED, "name"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_NOT_IN_ENUM, "rarity"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_OUT_OF_RANGE, "hp"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_PATTERN_MISMATCH, "code"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_UNKNOWN_COLUMN, "colour"));
	CHECK(result->get_issue_count() == 6);

	data.erase("colour");
	data["id"] = "abc";
	result = schema->validate(data);
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "id"));
	CHECK_FALSE(has_issue(result, DataTableValidation::ISSUE_KIND_UNKNOWN_COLUMN, "colour"));

	schema->set_extra_columns(DataTableSchema::EXTRA_COLUMN_POLICY_ALLOW);
	data["colour"] = "red";
	CHECK_FALSE(has_issue(schema->validate(data), DataTableValidation::ISSUE_KIND_UNKNOWN_COLUMN, "colour"));
}

TEST_CASE("[DataTableSchema] Options limit the issues") {
	Ref<DataTableSchema> schema = make_item_schema();
	Dictionary data;
	data["hp"] = 500;
	data["code"] = "?";
	Ref<DataTableValidationOptions> options;
	options.instantiate();
	options->set_stop_on_first(true);
	CHECK(schema->validate(data, options)->get_issue_count() == 1);
	options->set_stop_on_first(false);
	options->set_max_issues(2);
	CHECK(schema->validate(data, options)->get_issue_count() == 2);
}

TEST_CASE("[DataTableSchema] JSON records, nested schemas and arrays") {
	const String json = R"([
	{"id": 1, "name": "Sword", "stats": {"atk": 5}, "tags": ["a", "b"], "drops": [{"item": "gold", "count": 3}]},
	{"id": 1, "name": "Axe", "stats": {"atk": "high"}, "tags": [1], "drops": [{"item": "gem", "count": "many"}]}
])";
	Dictionary stats;
	stats["atk"] = Variant::INT;
	Dictionary drop;
	drop["item"] = Variant::STRING;
	drop["count"] = Variant::INT;
	Dictionary shape;
	shape["id"] = Variant::INT;
	shape["name"] = Variant::STRING;
	shape["stats"] = stats;
	shape["tags"] = Array{ Variant::STRING };
	shape["drops"] = Array{ drop };
	Ref<DataTableSchema> schema = DataTableSchema::create_from_dictionary(shape);
	schema->get_column("id")->set_unique(true);

	Ref<DataTableValidation> result = schema->validate(JSON::parse_string(json));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_DUPLICATE_KEY, "id", 1));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "atk", 1));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "tags", 1));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "count", 1));
	CHECK(result->get_issue_count() == 4);
	CHECK(result->get_invalid_rows() == PackedInt32Array{ 1 });
	bool found_path = false;
	for (int i = 0; i < result->get_issue_count(); i++) {
		found_path = found_path || result->get_issue_path(i) == "1/drops/0/count";
	}
	CHECK(found_path);

	// Lines for JSON from the text.
	result->resolve_lines(json);
	for (int i = 0; i < result->get_issue_count(); i++) {
		CHECK(result->get_issue_line(i) == 3);
	}
}

TEST_CASE("[DataTableSchema] CSV validation by header with rows, columns and lines") {
	Ref<CSV> csv;
	csv.instantiate();
	// Row 1 has a quoted cell over two lines, so row 2 starts on line 5.
	REQUIRE(csv->parse("id,name,rarity,hp,code,extra\n1,Sword,common,10,AB1,x\n2,\"Big\nAxe\",rare,500,AB2,\n2,,epic,x,ab,\n", true) == OK);
	Ref<DataTableSchema> schema = make_item_schema();
	Ref<DataTableValidationOptions> options;
	options.instantiate();
	options->set_keep_positions(true);
	Ref<DataTableValidation> result = csv->validate(schema, options);

	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_UNKNOWN_COLUMN, "extra"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_OUT_OF_RANGE, "hp", 1));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_DUPLICATE_KEY, "id", 2));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED, "name", 2));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_NOT_IN_ENUM, "rarity", 2));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "hp", 2));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_PATTERN_MISMATCH, "code", 2));
	CHECK(result->get_issue_count() == 7);
	for (int i = 0; i < result->get_issue_count(); i++) {
		const int row = result->get_issue_row(i);
		const int expected_line = row == DataTableValidation::POSITION_NONE ? 1 : (row == 1 ? 3 : 5);
		CHECK(result->get_issue_line(i) == expected_line);
		if (result->get_issue_column_name(i) == StringName("hp")) {
			CHECK(result->get_issue_column(i) == 3);
		}
	}
	// No lines without keep_positions.
	CHECK(csv->validate(schema)->get_issue_line(0) == DataTableValidation::POSITION_NONE);

	// A missing required column.
	csv->parse("name\nSword\n");
	CHECK(has_issue(csv->validate(schema), DataTableValidation::ISSUE_KIND_MISSING_COLUMN, "id"));
	// A parse error is the only issue.
	ERR_PRINT_OFF;
	csv->parse("id\n\"open\n");
	ERR_PRINT_ON;
	result = csv->validate(schema);
	REQUIRE(result->get_issue_count() == 1);
	CHECK(result->get_issue_kind(0) == DataTableValidation::ISSUE_KIND_PARSE_ERROR);
}

TEST_CASE("[DataTableSchema] CSV typed rows and columns") {
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse("id,name,hp\n1,Sword,20\n2,Axe,\n") == OK);
	Ref<DataTableSchema> schema = make_item_schema();
	const Dictionary row = csv->get_typed_row(1, schema);
	CHECK(row["id"] == Variant(2));
	CHECK(row["hp"] == Variant(10)); // Empty cell: default_value.
	CHECK(csv->get_typed_column(0, schema) == Variant(PackedInt64Array{ 1, 2 }));
	CHECK(csv->get_typed_column(1, schema).get_type() == Variant::PACKED_STRING_ARRAY);

	Dictionary values;
	values["id"] = 3;
	values["name"] = "Bow";
	values["hp"] = 30.0;
	CHECK(csv->append_typed_row(values, schema) == OK);
	CHECK(csv->get_row(2) == PackedStringArray{ "3", "Bow", "30" });
	values["hp"] = "lots";
	CHECK(csv->append_typed_row(values, schema) == ERR_INVALID_DATA);
	CHECK(csv->get_row_count() == 3);
}

TEST_CASE("[DataTableSchema] INI sections as fields, template for every section, lines") {
	Ref<INI> ini;
	ini.instantiate();
	REQUIRE(ini->parse("[goblin]\nhp=10\nname=\"Gob\"\n\n[orc]\nhp=\"strong\"\n", true) == OK);
	Dictionary section;
	section["hp"] = Variant::INT;
	section["name"] = Variant::STRING;
	Ref<DataTableColumn> every_section = make_field("section", Variant::DICTIONARY);
	every_section->set_schema(DataTableSchema::create_from_dictionary(section));
	Ref<DataTableSchema> schema;
	schema.instantiate();
	schema->set_extra_columns(DataTableSchema::EXTRA_COLUMN_POLICY_MATCH_TEMPLATE);
	schema->set_extra_column_template(every_section);

	Ref<DataTableValidationOptions> options;
	options.instantiate();
	options->set_keep_positions(true);
	Ref<DataTableValidation> result = ini->validate(schema, options);
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_MISSING_COLUMN, "name"));
	CHECK(has_issue(result, DataTableValidation::ISSUE_KIND_TYPE_MISMATCH, "hp"));
	REQUIRE(result->get_issue_count() == 2);
	for (int i = 0; i < result->get_issue_count(); i++) {
		if (result->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_TYPE_MISMATCH) {
			CHECK(result->get_issue_path(i) == "orc/hp");
			CHECK(result->get_issue_line(i) == 6);
		} else {
			CHECK(result->get_issue_path(i) == "orc");
			CHECK(result->get_issue_line(i) == 5);
		}
	}
}

TEST_CASE("[DataTableSchema] XML attributes and child elements as fields") {
	Ref<XML> xml;
	xml.instantiate();
	REQUIRE(xml->parse("<items><item id=\"1\"><name>Sword</name></item><item id=\"x\"/></items>") == OK);
	Dictionary item;
	item["id"] = Variant::INT;
	Ref<DataTableSchema> schema = DataTableSchema::create_from_dictionary(item);
	schema->get_column("id")->set_required(true);
	Ref<DataTableColumn> name_field = make_field("name", Variant::STRING);
	schema->add_column(name_field);
	Ref<DataTableColumn> items = make_field("item", Variant::ARRAY);
	items->set_element_schema(schema);
	Ref<DataTableSchema> root;
	root.instantiate();
	root->add_column(items);
	Ref<DataTableValidation> result = xml->validate(root);
	REQUIRE(result->get_issue_count() == 1);
	CHECK(result->get_issue_kind(0) == DataTableValidation::ISSUE_KIND_TYPE_MISMATCH);
	CHECK(result->get_issue_path(0) == "item/1/id");
}

TEST_CASE("[DataTableSchema] resolve_lines() for many JSON records, in and out of order") {
	// One record per line: record n is on line n + 2.
	String json = "[\n";
	for (int i = 0; i < 2990; i++) {
		json += vformat("{\"id\": %d, \"hp\": %d},\n", i, i % 3 == 0 ? 500 : 5);
	}
	json += "{\"id\": 2990, \"hp\": 5}\n]";
	Dictionary shape;
	shape["id"] = Variant::INT;
	shape["hp"] = Variant::INT;
	Ref<DataTableSchema> schema = DataTableSchema::create_from_dictionary(shape);
	schema->get_column("hp")->set_range(0, 100);

	Ref<DataTableValidation> result = schema->validate(JSON::parse_string(json));
	REQUIRE(result->get_issue_count() == 997);
	// Issues out of order and a key that is not in the text.
	result->add_issue(DataTableValidation::ISSUE_KIND_OUT_OF_RANGE, "x", "hp", "3/hp", 3);
	result->add_issue(DataTableValidation::ISSUE_KIND_MISSING_COLUMN, "x", "mana", "4/mana", 4);
	result->add_issue(DataTableValidation::ISSUE_KIND_OUT_OF_RANGE, "x", "hp", "5000/hp", 5000);

	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	result->resolve_lines(json);
	MESSAGE(vformat("Lines of 1000 issues resolved in %d ms.", OS::get_singleton()->get_ticks_msec() - start));
	bool lines_match = true;
	for (int i = 0; i < 997; i++) {
		lines_match = lines_match && result->get_issue_line(i) == result->get_issue_row(i) + 2;
	}
	CHECK(lines_match);
	CHECK(result->get_issue_line(997) == 5);
	CHECK(result->get_issue_line(998) == DataTableValidation::POSITION_NONE);
	CHECK(result->get_issue_line(999) == DataTableValidation::POSITION_NONE);
}

TEST_CASE("[DataTableSchema] Many CSV rows validate") {
	String text = "id,name,hp\n";
	for (int i = 0; i < 20000; i++) {
		text += vformat("%d,Item %d,%d\n", i, i, i % 100);
	}
	Ref<CSV> csv;
	csv.instantiate();
	REQUIRE(csv->parse(text) == OK);
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	Ref<DataTableValidation> result = csv->validate(make_item_schema());
	MESSAGE(vformat("20000 rows validated in %d ms.", OS::get_singleton()->get_ticks_msec() - start));
	CHECK(result->is_valid());
}

TEST_CASE("[DataTableSchema] create_from_resource describes the stored properties") {
	// The sample is a DataTableSchema: an enum, a typed array of resources, a nested resource and a packed array.
	Ref<DataTableSchema> sample;
	sample.instantiate();
	sample->add_column(make_field("id", Variant::INT));
	const Ref<DataTableSchema> schema = DataTableSchema::create_from_resource(sample);
	REQUIRE(schema.is_valid());
	CHECK(schema->get_extra_columns() == DataTableSchema::EXTRA_COLUMN_POLICY_ALLOW);

	const Ref<DataTableColumn> extra = schema->get_column("extra_columns");
	REQUIRE(extra.is_valid());
	CHECK(extra->get_value_type() == Variant::STRING); // Enums are written as names.
	CHECK(extra->get_hint() == PROPERTY_HINT_ENUM);
	const Ref<DataTableColumn> columns = schema->get_column("columns");
	REQUIRE(columns.is_valid());
	CHECK(columns->get_value_type() == Variant::ARRAY);
	REQUIRE(columns->get_element_schema().is_valid());
	CHECK(columns->get_element_schema()->get_column("name").is_valid());
	const Ref<DataTableColumn> field_template = schema->get_column("extra_column_template");
	REQUIRE(field_template.is_valid());
	CHECK(field_template->get_value_type() == Variant::NIL); // Not set: an object or a path.
	CHECK(schema->get_column("resource_name").is_null());
	CHECK(schema->get_column("resource_local_to_scene").is_null());
	CHECK(schema->get_column("file_patterns")->get_value_type() == Variant::PACKED_STRING_ARRAY);
	CHECK_FALSE(schema->get_column("columns")->is_required());

	// Without enums as names the enum stays a number.
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_enums_as_names(false);
	CHECK(DataTableSchema::create_from_resource(sample, options)->get_column("extra_columns")->get_value_type() == Variant::INT);

	// Data as the text formats write it validates; an unknown enum name does not.
	Dictionary data;
	data["type"] = "DataTableSchema";
	data["extra_columns"] = "Allow";
	CHECK(schema->validate(data)->is_valid());
	data["extra_columns"] = "Maybe";
	CHECK_FALSE(schema->validate(data)->is_valid());
}

TEST_CASE("[DataTableSchema] create_from_class() of an engine class or a typed array") {
	const Ref<DataTableSchema> schema = DataTableSchema::create_from_class("DataTableColumn");
	REQUIRE(schema.is_valid());
	// Stored properties in declaration order, without the properties of Resource.
	CHECK(schema->find_column("name") == 0);
	CHECK(schema->find_column("type") == 1);
	CHECK(schema->find_column("resource_name") == -1);
	CHECK(schema->find_column("script") == -1);
	// An enum stays an int column with the enum hint.
	const Ref<DataTableColumn> type = schema->get_column("type");
	CHECK(type->get_value_type() == Variant::INT);
	CHECK(type->get_hint() == PROPERTY_HINT_ENUM);
	CHECK(type->get_hint_string().contains("String"));
	CHECK(schema->get_column("required")->get_value_type() == Variant::BOOL);
	// A resource property is a path.
	const Ref<DataTableColumn> nested = schema->get_column("schema");
	CHECK(nested->get_value_type() == Variant::STRING);
	CHECK(nested->get_hint() == PROPERTY_HINT_FILE_PATH);

	// The element type of an empty typed array gives the same columns.
	const Ref<DataTableSchema> from_array = DataTableSchema::create_from_class(TypedArray<DataTableColumn>());
	REQUIRE(from_array.is_valid());
	CHECK(from_array->get_columns().size() == schema->get_columns().size());

	// Internal storage properties are not columns.
	const Ref<DataTableSchema> table_schema = DataTableSchema::create_from_class("DataTable");
	REQUIRE(table_schema.is_valid());
	CHECK(table_schema->find_column("_data") == -1);

	ERR_PRINT_OFF;
	CHECK(DataTableSchema::create_from_class("NoSuchClass").is_null());
	CHECK(DataTableSchema::create_from_class(Array()).is_null());
	CHECK(DataTableSchema::create_from_class(42).is_null());
	ERR_PRINT_ON;
}

#ifdef MODULE_GDSCRIPT_ENABLED
TEST_CASE("[DataTableSchema] create_from_class() of a script") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> script = memnew(GDScript);
	script->set_source_code(R"(
extends Resource
enum Rarity { COMMON, RARE }
@export var id: int
@export var title: String
@export var rarity: Rarity
@export_range(0, 100) var hp: int = 10
@export var icon: Texture2D
@export var tags: Array[String]
var scratch: int
)");
	ERR_PRINT_OFF;
	const Error error = script->reload();
	ERR_PRINT_ON;
	REQUIRE(error == OK);

	const Ref<DataTableSchema> schema = DataTableSchema::create_from_class(script);
	REQUIRE(schema.is_valid());
	const TypedArray<DataTableColumn> columns = schema->get_columns();
	REQUIRE(columns.size() == 6);
	const char *names[] = { "id", "title", "rarity", "hp", "icon", "tags" };
	for (int index = 0; index < 6; index++) {
		CHECK(Ref<DataTableColumn>(columns[index])->get_column_name() == StringName(names[index]));
	}
	const Ref<DataTableColumn> rarity = schema->get_column("rarity");
	CHECK(rarity->get_value_type() == Variant::INT);
	CHECK(rarity->get_hint() == PROPERTY_HINT_ENUM);
	CHECK(schema->get_column("hp")->get_hint() == PROPERTY_HINT_RANGE);
	CHECK(schema->get_column("icon")->get_value_type() == Variant::STRING);
	CHECK(schema->get_column("tags")->get_element_type() == Variant::STRING);
}
TEST_CASE("[DataTableSchema] create_from_class() of a derived script and of a typed array of it") {
	GDScriptLanguage::get_singleton()->init();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String base_path = "user://test_data_table_schema_base.gd";
	{
		Ref<FileAccess> file = FileAccess::open(base_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("extends Resource\n@export var id: int\n@export var resource_id: int\n");
	}
	Ref<GDScript> derived = memnew(GDScript);
	derived->set_source_code(R"(
extends "user://test_data_table_schema_base.gd"
@export var extra: String
@export_enum("A", "B") var kind: String
@export var list: Array[Resource]
)");
	ERR_PRINT_OFF;
	REQUIRE(derived->reload() == OK);
	ERR_PRINT_ON;

	const Ref<DataTableSchema> schema = DataTableSchema::create_from_class(derived);
	REQUIRE(schema.is_valid());
	// Base members first; a script may export a name that starts with resource_.
	const TypedArray<DataTableColumn> columns = schema->get_columns();
	REQUIRE(columns.size() == 5);
	const char *names[] = { "id", "resource_id", "extra", "kind", "list" };
	for (int idx = 0; idx < 5; idx++) {
		CHECK(Ref<DataTableColumn>(columns[idx])->get_column_name() == StringName(names[idx]));
	}
	CHECK(schema->get_column("kind")->get_value_type() == Variant::STRING);
	CHECK(schema->get_column("kind")->get_hint() == PROPERTY_HINT_ENUM);
	// An array of resources keeps its elements as paths.
	CHECK(schema->get_column("list")->get_element_type() == Variant::STRING);
	CHECK(schema->get_column("list")->get_element_schema().is_null());

	// An empty typed array of the script gives the same columns.
	Array typed;
	typed.set_typed(Variant::OBJECT, "Resource", derived);
	const Ref<DataTableSchema> from_array = DataTableSchema::create_from_class(typed);
	REQUIRE(from_array.is_valid());
	CHECK(from_array->get_columns().size() == 5);
	CHECK(from_array->find_column("extra") == 2);

	DirAccess::remove_absolute(base_path);
}
#endif // MODULE_GDSCRIPT_ENABLED

TEST_CASE("[DataTableSchema] key_column") {
	Ref<DataTableSchema> schema;
	schema.instantiate();
	CHECK(schema->get_key_column() == StringName());
	schema->set_key_column("id");
	CHECK(schema->get_key_column() == StringName("id"));
	CHECK(schema->get("key_column") == Variant(StringName("id")));
}

} // namespace TestDataTableSchema
