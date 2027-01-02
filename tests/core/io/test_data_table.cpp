/**************************************************************************/
/*  test_data_table.cpp                                                   */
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

#include "tests/core/io/test_data_table_files.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_table)

#include "core/io/data_operation.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/resource_format_binary.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "tests/signal_watcher.h"

namespace TestDataTable {

// Units: id (int), name (String), hp (int); Knight has no hp.
static Ref<DataTable> make_units() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("name", Variant::STRING);
	table->add_column("hp", Variant::INT);
	table->add_row(Dictionary{ { "id", 1 }, { "name", "Archer" }, { "hp", 40 } });
	table->add_row(Dictionary{ { "id", 2 }, { "name", "Knight" } });
	table->add_row(Dictionary{ { "id", 3 }, { "name", "Mage" }, { "hp", 30 } });
	return table;
}

TEST_CASE("[DataTable] Columns come from the schema") {
	Ref<DataTable> table;
	table.instantiate();
	// No schema until the first column (the property default is null).
	CHECK(table->get_layout().is_null());
	CHECK(table->get_column_count() == 0);
	CHECK(table->validate()->is_ok());
	table->add_column("id", Variant::INT);
	CHECK(table->get_layout().is_valid());
	table->add_column("any");
	table->add_column("name", Variant::STRING, 1);
	CHECK(table->get_column_count() == 3);
	CHECK(table->get_column_name(1) == StringName("name"));
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_column_type(2) == Variant::NIL);
	CHECK(table->find_column("any") == 2);
	CHECK(table->find_column("missing") == -1);
	CHECK(table->get_layout()->get_columns().size() == 3);
	CHECK(table->get_layout()->find_column("name") == 1);

	table->rename_column(2, "value");
	CHECK(table->find_column("value") == 2);
	CHECK(table->get_layout()->find_column("value") == 2);
	table->remove_column(1);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_layout()->get_columns().size() == 2);

	ERR_PRINT_OFF;
	table->add_column("id", Variant::INT);
	table->add_column(StringName(), Variant::INT);
	table->add_column("node", Variant::OBJECT);
	table->rename_column(1, "id");
	ERR_PRINT_ON;
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_name(1) == StringName("value"));

	// null removes all columns; the next column creates a new schema.
	table->set_layout(Ref<DataLayout>());
	CHECK(table->get_layout().is_null());
	CHECK(table->get_column_count() == 0);
	table->add_column("id", Variant::INT);
	CHECK(table->get_layout().is_valid());
	CHECK(table->get_column_count() == 1);
}

TEST_CASE("[DataTable] Rows, cells and absent cells") {
	Ref<DataTable> table = make_units();
	CHECK(table->get_row_count() == 3);
	CHECK(table->has_cell(0, 2));
	CHECK_FALSE(table->has_cell(1, 2));
	CHECK(table->get_cell(1, 2) == Variant());
	CHECK(table->get_cell(0, 1) == Variant("Archer"));

	const Dictionary knight = table->get_row(1);
	CHECK(knight.size() == 2);
	CHECK_FALSE(knight.has("hp"));
	CHECK(int(knight["id"]) == 2);

	// Values are converted to the column type.
	table->set_cell(1, 2, "55");
	CHECK(table->get_cell(1, 2).get_type() == Variant::INT);
	CHECK(int(table->get_cell(1, 2)) == 55);
	table->set_cell(1, 2, 56.0);
	CHECK(table->get_cell(1, 2) == Variant(56));
	ERR_PRINT_OFF;
	table->set_cell(1, 2, "many");
	table->set_cell(1, 2, 56.5);
	ERR_PRINT_ON;
	CHECK(table->get_cell(1, 2) == Variant(56));

	table->erase_cell(1, 2);
	CHECK_FALSE(table->has_cell(1, 2));

	// Inserting and removing rows keeps the absent cells with their rows.
	table->insert_row(0, Dictionary{ { "name", "Scout" } });
	CHECK(table->get_row_count() == 4);
	CHECK_FALSE(table->has_cell(0, 0));
	CHECK(table->has_cell(1, 2));
	CHECK_FALSE(table->has_cell(2, 2));
	CHECK(table->has_cell(3, 2));
	table->remove_rows(0, 2);
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_cell(0, 1) == Variant("Knight"));
	CHECK_FALSE(table->has_cell(0, 2));
	CHECK(table->get_cell(1, 2) == Variant(30));

	// set_row() replaces the row: keys it does not have become absent.
	table->set_row(1, Dictionary{ { "id", 9 }, { "hp", 31 } });
	CHECK(table->get_cell(1, 0) == Variant(9));
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->get_cell(1, 2) == Variant(31));

	ERR_PRINT_OFF;
	table->add_row(Dictionary{ { "id", 10 }, { "unknown", true } });
	table->remove_rows(2, 5);
	table->insert_row(9);
	ERR_PRINT_ON;
	CHECK(table->get_row_count() == 3);
	CHECK(table->get_cell(2, 0) == Variant(10));
}

TEST_CASE("[DataTable] Columns are packed arrays") {
	Ref<DataTable> table = make_units();
	table->add_column("alive", Variant::BOOL);
	table->add_column("speed", Variant::FLOAT);
	table->add_column("tint", Variant::COLOR);
	table->add_column("extra");
	table->set_cell(0, 3, true);
	table->set_cell(2, 4, 1);
	table->set_cell(2, 5, Color(1, 0, 0));
	table->set_cell(1, 6, Vector2i(1, 2));

	const Variant hp = table->get_column_values(2);
	REQUIRE(hp.get_type() == Variant::PACKED_INT64_ARRAY);
	const PackedInt64Array hp_values = hp;
	CHECK(hp_values == PackedInt64Array{ 40, 0, 30 });
	CHECK(table->get_column_values(1).get_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(table->get_column_values(3) == Variant(PackedByteArray{ 1, 0, 0 }));
	CHECK(table->get_column_values(4) == Variant(PackedFloat64Array{ 0.0, 0.0, 1.0 }));
	const Array tints = table->get_column_values(5);
	CHECK(tints[2] == Variant(Color(1, 0, 0)));
	CHECK(tints[0] == Variant());
	const Array extras = table->get_column_values(6);
	CHECK(extras[1] == Variant(Vector2i(1, 2)));

	// A column without a fixed type keeps null as a value of its own.
	table->set_cell(0, 6, Variant());
	CHECK(table->has_cell(0, 6));
	CHECK_FALSE(table->has_cell(2, 6));
}

// SignalWatcher supports at most three arguments; cells_changed has four.
static LocalVector<Vector4i> cells_changed_events;

static void record_cells_changed(int p_row, int p_column, int p_row_count, int p_column_count) {
	cells_changed_events.push_back(Vector4i(p_row, p_column, p_row_count, p_column_count));
}

TEST_CASE("[DataTable] Signals") {
	Ref<DataTable> table = make_units();
	cells_changed_events.clear();
	table->connect("cells_changed", callable_mp_static(&record_cells_changed));
	SIGNAL_WATCH(table.ptr(), "rows_inserted");
	SIGNAL_WATCH(table.ptr(), "rows_removed");
	SIGNAL_WATCH(table.ptr(), "columns_changed");

	table->set_cell(1, 2, 50);
	REQUIRE(cells_changed_events.size() == 1);
	CHECK(cells_changed_events[0] == Vector4i(1, 2, 1, 1));

	table->add_row();
	Array insert_args;
	insert_args.push_back(Array({ 3, 1 }));
	SIGNAL_CHECK("rows_inserted", insert_args);

	table->remove_rows(0, 2);
	Array remove_args;
	remove_args.push_back(Array({ 0, 2 }));
	SIGNAL_CHECK("rows_removed", remove_args);

	table->add_column("level", Variant::INT);
	Array no_args;
	no_args.push_back(Array());
	SIGNAL_CHECK("columns_changed", no_args);

	// Erasing an absent cell changes nothing.
	table->erase_cell(1, 3);
	CHECK(cells_changed_events.size() == 1);

	table->sort_rows(0);
	REQUIRE(cells_changed_events.size() == 2);
	CHECK(cells_changed_events[1] == Vector4i(0, 0, 2, 4));

	table->disconnect("cells_changed", callable_mp_static(&record_cells_changed));
	cells_changed_events.clear();
	SIGNAL_UNWATCH(table.ptr(), "rows_inserted");
	SIGNAL_UNWATCH(table.ptr(), "rows_removed");
	SIGNAL_UNWATCH(table.ptr(), "columns_changed");
}

TEST_CASE("[DataTable] Column type changes and schema changes") {
	Ref<DataTable> table = make_units();
	Ref<DataResult> validation = table->set_column_type(2, Variant::STRING);
	CHECK(validation->is_ok());
	CHECK(table->get_cell(0, 2) == Variant("40"));
	CHECK_FALSE(table->has_cell(1, 2));

	// "Archer" does not convert to int: the cells become absent and are reported.
	validation = table->set_column_type(1, Variant::INT);
	CHECK_FALSE(validation->is_ok());
	REQUIRE(validation->get_warnings().size() == 3);
	CHECK(validation->get_warnings()[0].contains("column \"name\""));
	CHECK_FALSE(table->has_cell(0, 1));
	CHECK(table->get_layout()->get_column("name")->get_value_type() == Variant::INT);

	// A field edited directly retypes its column.
	table->get_layout()->get_column("id")->set_value_type(Variant::FLOAT);
	CHECK(table->get_column_type(0) == Variant::FLOAT);
	CHECK(table->get_cell(2, 0) == Variant(3.0));

	// Fields added or removed in the schema add or remove columns; cells follow their field.
	Ref<DataLayoutColumn> level;
	level.instantiate();
	level->set_name("level");
	level->set_value_type(Variant::INT);
	Ref<DataLayout> schema = table->get_layout();
	TypedArray<DataLayoutColumn> more = schema->get_columns();
	more.push_back(level);
	schema->set_columns(more);
	CHECK(table->get_column_count() == 4);
	CHECK_FALSE(table->has_cell(0, 3));
	more = schema->get_columns();
	more.remove_at(1);
	schema->set_columns(more);
	CHECK(table->get_column_count() == 3);
	CHECK(table->get_column_name(1) == StringName("hp"));
	CHECK(table->get_cell(0, 1) == Variant("40"));

	// A new schema keeps the cells of fields with the same name.
	Ref<DataLayout> shared = TestDataTableFiles::layout_from_types(Dictionary{ { "hp", (int)Variant::INT }, { "id", (int)Variant::INT } });
	table->set_layout(shared);
	CHECK(table->get_layout() == shared);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_name(0) == StringName("hp"));
	CHECK(table->get_cell(0, 0) == Variant(40));
	CHECK(table->get_cell(2, 1) == Variant(3));

	// Two tables can share a schema.
	Ref<DataTable> other;
	other.instantiate();
	other->set_layout(shared);
	table->add_column("name", Variant::STRING);
	CHECK(other->get_column_count() == 3);
}

TEST_CASE("[DataTable] Find and sort rows") {
	Ref<DataTable> table = make_units();
	table->add_row(Dictionary{ { "id", 4 }, { "name", "Rogue" }, { "hp", 30 } });
	CHECK(table->find_rows(2, 30) == PackedInt32Array{ 2, 3 });
	CHECK(table->find_rows(2, "40") == PackedInt32Array{ 0 });
	CHECK(table->find_rows(2, "none").is_empty());

	// The order without changing the data (for views).
	CHECK(table->get_sorted_rows(2) == PackedInt32Array{ 2, 3, 0, 1 });
	CHECK(table->get_sorted_rows(2, DataTable::SORT_ORDER_DESCENDING) == PackedInt32Array{ 0, 2, 3, 1 });
	CHECK(table->get_column_values(0) == Variant(PackedInt64Array{ 1, 2, 3, 4 }));

	// Stable, absent cells last.
	table->sort_rows(2);
	CHECK(table->get_column_values(0) == Variant(PackedInt64Array{ 3, 4, 1, 2 }));
	CHECK_FALSE(table->has_cell(3, 2));
	CHECK(table->get_cell(0, 1) == Variant("Mage"));
	table->sort_rows(2, DataTable::SORT_ORDER_DESCENDING);
	CHECK(table->get_column_values(0) == Variant(PackedInt64Array{ 1, 3, 4, 2 }));
	table->sort_rows(1);
	CHECK(table->get_column_values(1) == Variant(PackedStringArray{ "Archer", "Knight", "Mage", "Rogue" }));
	CHECK(table->get_cell(0, 2) == Variant(40));
}

TEST_CASE("[DataTable] Records round trip") {
	Array records;
	records.push_back(Dictionary{ { "id", 1 }, { "name", "Archer" }, { "speed", 1.5 } });
	records.push_back(Dictionary{ { "id", 2 }, { "speed", 2 }, { "tag", "x" } });
	records.push_back(Dictionary{ { "id", 3 }, { "tag", 7 }, { "note", Variant() } });
	Ref<DataTable> table = DataTable::create_from_records(records);
	CHECK(table->get_column_count() == 5);
	CHECK(table->get_column_name(3) == StringName("tag"));
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_column_type(1) == Variant::STRING);
	// int and float values together: a Variant column, so every value keeps its type.
	CHECK(table->get_column_type(2) == Variant::NIL);
	CHECK(table->get_column_type(3) == Variant::NIL);
	CHECK(table->get_column_type(4) == Variant::NIL);
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->has_cell(2, 4));

	const Array result = table->get_rows();
	REQUIRE(result.size() == 3);
	const Dictionary second = result[1];
	CHECK(second.size() == 3);
	CHECK(second["speed"].get_type() == Variant::INT);
	CHECK(second["speed"] == Variant(2));
	const Dictionary first = result[0];
	CHECK(first["speed"] == Variant(1.5));
	const Dictionary third = result[2];
	CHECK(third.has("note"));
	CHECK(third["tag"] == Variant(7));
	CHECK_FALSE(third.has("speed"));

	// Keys that are not Strings (YAML, TOML) become String column names and keep their cells.
	Array int_keys;
	int_keys.push_back(Dictionary{ { 1, "x" }, { 2, true } });
	Ref<DataTable> numbered = DataTable::create_from_records(int_keys);
	CHECK(numbered->get_column_name(0) == StringName("1"));
	CHECK(numbered->get_cell(0, 0) == Variant("x"));
	CHECK(numbered->get_cell(0, 1) == Variant(true));
}

static Ref<DataTable> make_mixed_units() {
	Ref<DataTable> table = make_units();
	table->add_column("extra");
	table->add_column("alive", Variant::BOOL);
	table->add_column("speed", Variant::FLOAT);
	table->set_cell(2, 3, Vector2(1, 2));
	table->set_cell(0, 4, true);
	table->set_cell(1, 4, false);
	table->set_cell(0, 5, 1.5);
	return table;
}

static void check_mixed_units(const Ref<DataTable> &p_copy, const Ref<DataTable> &p_table) {
	REQUIRE(p_copy.is_valid());
	CHECK(p_copy->get_column_count() == 6);
	CHECK(p_copy->get_row_count() == 3);
	CHECK(p_copy->get_rows() == p_table->get_rows());
	CHECK_FALSE(p_copy->has_cell(1, 2));
	CHECK(p_copy->get_cell(2, 3) == Variant(Vector2(1, 2)));
	CHECK(p_copy->get_cell(0, 4) == Variant(true));
	CHECK(p_copy->get_cell(1, 4) == Variant(false));
	CHECK_FALSE(p_copy->has_cell(2, 4));
	CHECK(p_copy->get_cell(0, 5) == Variant(1.5));
}

TEST_CASE("[DataTable] Stored data survives a copy") {
	Ref<DataTable> table = make_mixed_units();
	check_mixed_units(table->duplicate(true), table);
	check_mixed_units(table->duplicate(false), table);
}

TEST_CASE("[DataTable] Stored data survives save and load") {
	Ref<DataTable> table = make_mixed_units();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = "user://test_data_table.tres";
	REQUIRE(ResourceSaver::save(table, path) == OK);
	Ref<DataTable> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	check_mixed_units(loaded, table);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTable] A shallow copy does not share the table's own schema") {
	Ref<DataTable> table = make_units();
	Ref<DataTable> copy = table->duplicate(false);
	REQUIRE(copy.is_valid());
	CHECK(copy->get_layout() != table->get_layout());
	copy->add_column("level", Variant::INT);
	copy->rename_column(0, "key");
	CHECK(table->get_column_count() == 3);
	CHECK(table->get_column_name(0) == StringName("id"));

	// A schema saved in a file is shared on purpose.
	Ref<DataLayout> shared = TestDataTableFiles::layout_from_types(Dictionary{ { "id", (int)Variant::INT } });
	shared->set_path_cache("res://shared_units_schema.tres");
	table->set_layout(shared);
	Ref<DataTable> shared_copy = table->duplicate(false);
	CHECK(shared_copy->get_layout() == shared);
}

TEST_CASE("[DataTable] Absent cells across many rows") {
	// More than one 64-bit word of absent bits: forward fill, insert and remove in the middle.
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	for (int i = 0; i < 130; i++) {
		table->add_row(Dictionary{ { "id", i } });
	}
	table->add_column("hp", Variant::INT);
	for (int i = 0; i < 130; i += 2) {
		table->set_cell(i, 1, i);
	}
	CHECK(table->has_cell(64, 1));
	CHECK_FALSE(table->has_cell(65, 1));
	table->insert_row(1, Dictionary{ { "id", -1 } });
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->has_cell(3, 1));
	CHECK(table->has_cell(129, 1));
	CHECK_FALSE(table->has_cell(130, 1));
	table->remove_rows(0, 70);
	CHECK(table->get_row_count() == 61);
	// Row 70 (id 69, odd) is now row 0; row 71 (id 70) is row 1.
	CHECK_FALSE(table->has_cell(0, 1));
	CHECK(table->get_cell(1, 1) == Variant(70));
	CHECK(table->find_rows(1, 128) == PackedInt32Array{ 59 });
	table->erase_cell(1, 1);
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->has_cell(3, 1));
}

TEST_CASE("[DataTable] Names, columns and column types") {
	Ref<DataTable> table;
	table.instantiate();
	CHECK(table->get_table_name() == StringName());
	CHECK(table->get_row_name() == StringName());
	table->set_table_name("Items");
	table->set_row_name("Item");
	CHECK(table->get_table_name() == StringName("Items"));
	CHECK(table->get_row_name() == StringName("Item"));
	CHECK(table->get_columns().is_empty());

	table->add_columns(Dictionary{ { "id", Variant::INT }, { "name", Variant::STRING } });
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_types() == Dictionary{ { "id", Variant::INT }, { "name", Variant::STRING } });

	// Nothing is added if one column fails: a duplicate, or a type that is not a data type.
	ERR_PRINT_OFF;
	table->add_columns(Dictionary{ { "hp", Variant::INT }, { "id", Variant::FLOAT } });
	table->add_columns(Dictionary{ { "hp", Variant::INT }, { "node", Variant::RID } });
	ERR_PRINT_ON;
	CHECK(table->get_column_count() == 2);

	// The columns are the schema's; a copy of the list, setting it keeps cells of columns whose name survives.
	table->add_row(Dictionary{ { "id", 1 }, { "name", "Sword" } });
	TypedArray<DataLayoutColumn> columns = table->get_columns();
	REQUIRE(columns.size() == 2);
	CHECK(Ref<DataLayoutColumn>(columns[0])->get_name() == StringName("id"));
	columns.remove_at(0);
	CHECK(table->get_column_count() == 2);
	Ref<DataLayoutColumn> price;
	price.instantiate();
	price->set_name("price");
	price->set_value_type(Variant::FLOAT);
	columns.push_back(price);
	table->set_columns(columns);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_layout()->get_columns().size() == 2);
	CHECK(table->get_row(0) == Dictionary{ { "name", "Sword" } });

	// A table without schema creates its own.
	Ref<DataTable> other;
	other.instantiate();
	other->set_columns(columns);
	REQUIRE(other->get_layout().is_valid());
	CHECK(other->find_column("price") == 1);
}

TEST_CASE("[DataTable] Rows in bulk") {
	Ref<DataTable> table = make_units();
	SignalWatcher::get_singleton()->watch_signal(table.ptr(), "rows_inserted");
	SignalWatcher::get_singleton()->watch_signal(table.ptr(), "rows_removed");

	TypedArray<Dictionary> rows;
	rows.push_back(Dictionary{ { "id", 4 }, { "name", "Rogue" } });
	rows.push_back(Dictionary{ { "id", 5 }, { "name", "Bard" }, { "hp", 20 } });
	table->add_rows(rows);
	CHECK(table->get_row_count() == 5);
	Array inserted_at_end;
	inserted_at_end.push_back(Array({ 3, 2 }));
	SIGNAL_CHECK("rows_inserted", inserted_at_end);

	TypedArray<Dictionary> first;
	first.push_back(Dictionary{ { "id", 0 }, { "name", "Page" } });
	table->insert_rows(0, first);
	CHECK(int(table->get_cell(0, 0)) == 0);
	CHECK(int(table->get_cell(1, 0)) == 1);
	Array inserted_at_start;
	inserted_at_start.push_back(Array({ 0, 1 }));
	SIGNAL_CHECK("rows_inserted", inserted_at_start);

	table->insert_rows(2, TypedArray<Dictionary>());
	SIGNAL_CHECK_FALSE("rows_inserted");

	// rows: the records, absent cells left out; setting them replaces every row.
	const TypedArray<Dictionary> records = table->get_rows();
	REQUIRE(records.size() == 6);
	CHECK(Dictionary(records[0]) == Dictionary{ { "id", 0 }, { "name", "Page" } });
	CHECK(table->get("rows") == Variant(records));
	table->set_rows(rows);
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_rows() == rows);

	table->clear_rows();
	CHECK(table->get_row_count() == 0);
	CHECK(table->get_column_count() == 3);
	Array removed;
	removed.push_back(Array({ 0, 6 }));
	removed.push_back(Array({ 0, 2 }));
	SIGNAL_CHECK("rows_removed", removed);

	SignalWatcher::get_singleton()->unwatch_signal(table.ptr(), "rows_inserted");
	SignalWatcher::get_singleton()->unwatch_signal(table.ptr(), "rows_removed");
}

TEST_CASE("[DataTable] find_row() by the key column") {
	Ref<DataTable> table = make_units();
	ERR_PRINT_OFF;
	CHECK(table->find_row(1) == -1); // No key column.
	table->get_layout()->set_key_column("missing");
	CHECK(table->find_row(1) == -1);
	ERR_PRINT_ON;

	table->get_layout()->set_key_column("id");
	CHECK(table->find_row(1) == 0);
	CHECK(table->find_row(3) == 2);
	CHECK(table->find_row("2") == 1); // Converted to the column type.
	CHECK(table->find_row(9) == -1);

	// Every change invalidates the index.
	table->set_cell(0, 0, 7);
	CHECK(table->find_row(1) == -1);
	CHECK(table->find_row(7) == 0);
	table->insert_row(0, Dictionary{ { "id", 8 }, { "name", "Page" } });
	CHECK(table->find_row(7) == 1);
	table->remove_rows(0);
	CHECK(table->find_row(7) == 0);
	table->sort_rows(0, DataTable::SORT_ORDER_DESCENDING);
	CHECK(table->find_row(7) == 0);
	CHECK(table->find_row(2) == 2);
	table->erase_cell(0, 0);
	CHECK(table->find_row(7) == -1);

	// The first row of a repeated key wins; another key column takes effect at once.
	table->set_cell(0, 0, 2);
	CHECK(table->find_row(2) == 0);
	table->get_layout()->set_key_column("name");
	CHECK(table->find_row("Mage") == 1);
}

TEST_CASE("[DataTable] String and StringName columns as UTF-8 text") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("text", Variant::STRING);
	table->add_column("id", Variant::STRING_NAME);
	table->add_row(Dictionary{ { "text", String(U"GrÃ¼ÃŸe ðŸ™‚") }, { "id", StringName("sword") } });
	table->add_row(Dictionary{ { "text", "" } });
	table->add_row(Dictionary{ { "text", "last" }, { "id", "shield" } });
	CHECK(table->get_cell(0, 0) == Variant(String(U"GrÃ¼ÃŸe ðŸ™‚")));
	CHECK(table->get_cell(0, 1).get_type() == Variant::STRING_NAME);
	CHECK(table->get_cell(0, 1) == Variant(StringName("sword")));
	CHECK(table->has_cell(1, 0));
	CHECK_FALSE(table->has_cell(1, 1));
	CHECK(table->get_cell(2, 1) == Variant(StringName("shield")));

	// Longer texts in the middle, rows moved and removed.
	table->set_cell(1, 0, "a longer text in the middle");
	table->sort_rows(0);
	CHECK(table->get_column_values(0) == Variant(PackedStringArray({ String(U"GrÃ¼ÃŸe ðŸ™‚"), "a longer text in the middle", "last" })));
	CHECK(table->get_column_values(1) == Variant(Array({ StringName("sword"), StringName(), StringName("shield") })));
	table->remove_rows(0);
	table->insert_row(1, Dictionary{ { "text", "inserted" } });
	CHECK(table->get_column_values(0) == Variant(PackedStringArray({ "a longer text in the middle", "inserted", "last" })));

	// Retyped columns keep their texts.
	table->set_column_type(1, Variant::STRING);
	CHECK_FALSE(table->has_cell(0, 1));
	CHECK(table->get_cell(2, 1) == Variant("shield"));
}

TEST_CASE("[DataTable] Text columns after erase, small batches, clear and a resource round trip") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("text", Variant::STRING);
	table->add_column("id", Variant::STRING_NAME);
	for (int i = 0; i < 20; i++) {
		table->add_row(Dictionary{ { "text", vformat("text %d", i) }, { "id", StringName(vformat("id%d", i)) } });
	}
	table->erase_cell(3, 0);
	table->erase_cell(4, 1);
	table->insert_rows(5, TypedArray<Dictionary>({ Dictionary{ { "text", "small batch" } } }));
	CHECK_FALSE(table->has_cell(3, 0));
	CHECK_FALSE(table->has_cell(4, 1));
	CHECK(table->get_cell(5, 0) == Variant("small batch"));
	CHECK(table->get_cell(6, 0) == Variant("text 5"));

	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = "user://test_data_table_text.res";
	REQUIRE(ResourceSaver::save(table, path) == OK);
	Ref<DataTable> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_row_count() == 21);
	for (int row = 0; row < 21; row++) {
		for (int column = 0; column < 2; column++) {
			CHECK(loaded->has_cell(row, column) == table->has_cell(row, column));
			CHECK(loaded->get_cell(row, column) == table->get_cell(row, column));
		}
	}
	CHECK(loaded->get_cell(6, 1).get_type() == Variant::STRING_NAME);

	table->clear_rows();
	CHECK(table->get_row_count() == 0);
	table->add_row(Dictionary{ { "text", "again" } });
	CHECK(table->get_cell(0, 0) == Variant("again"));
	CHECK(table->get_column_values(0) == Variant(PackedStringArray({ "again" })));
}

// The stored data of a text column (#534): [UTF-8 bytes, offsets], no String per cell.
static Ref<DataTable> make_text_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("text", Variant::STRING);
	table->add_column("id", Variant::STRING_NAME);
	table->add_column("n", Variant::INT);
	const String texts[] = { "", "ab", String::utf8("Ã¤Ã¶"), String::utf8("â¬ uro"), String::utf8("ð") };
	for (int i = 0; i < p_rows; i++) {
		table->add_row(Dictionary{ { "text", texts[i % 5] }, { "id", StringName(texts[(i + 1) % 5]) }, { "n", i } });
	}
	return table;
}

// A resource that reads the data of its table while a save reads its properties: the data as the saver gets it.
class DataTableSaveProbe : public Resource {
	GDCLASS(DataTableSaveProbe, Resource);

public:
	Ref<DataTable> table;
	mutable Array seen; // _get_data() of the table at the time of the last save (empty if never saved).
	mutable bool was_saving = false;

	void set_table(const Ref<DataTable> &p_table) { table = p_table; }
	Ref<DataTable> get_table() const { return table; }
	void set_probe(const Array &) {}
	Array get_probe() const {
		was_saving = ResourceFormatSaverBinary::is_saving();
		if (table.is_valid()) {
			seen = table->call("_get_data");
		}
		return seen;
	}
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_table", "table"), &DataTableSaveProbe::set_table);
		ClassDB::bind_method(D_METHOD("get_table"), &DataTableSaveProbe::get_table);
		ClassDB::bind_method(D_METHOD("set_probe", "probe"), &DataTableSaveProbe::set_probe);
		ClassDB::bind_method(D_METHOD("get_probe"), &DataTableSaveProbe::get_probe);
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "table", PROPERTY_HINT_RESOURCE_TYPE, "DataTable"), "set_table", "get_table");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "probe", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_probe", "get_probe");
	}
};

// _get_data() of the table as a binary save reads it.
static Array get_binary_data(const Ref<DataTable> &p_table) {
	if (!ClassDB::class_exists("DataTableSaveProbe")) {
		GDREGISTER_CLASS(DataTableSaveProbe);
	}
	Ref<DataTableSaveProbe> probe;
	probe.instantiate();
	probe->table = p_table;
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String path = "user://test_data_table_probe.res";
	REQUIRE(ResourceSaver::save(probe, path) == OK);
	DirAccess::remove_absolute(path);
	CHECK(probe->was_saving);
	return probe->seen;
}

TEST_CASE("[DataTable] Text columns are stored as UTF-8 bytes and offsets") {
	Ref<DataTable> table = make_text_table(10);
	table->erase_cell(2, 0);
	table->erase_cell(3, 1);
	// Saved through the binary saver: a Resource subclass in this test hooks the property read.
	const Array data = get_binary_data(table);
	REQUIRE(data.size() == 10);
	const Array cells = data[2];
	REQUIRE(cells.size() == 2);
	CHECK(cells[0].get_type() == Variant::PACKED_BYTE_ARRAY);
	CHECK(cells[1].get_type() == Variant::PACKED_INT32_ARRAY);
	CHECK(PackedInt32Array(cells[1]).size() == 11);
	CHECK(data[5].get_type() == Variant::ARRAY);
	CHECK(data[8].get_type() == Variant::PACKED_INT64_ARRAY);

	Ref<DataTable> copy = make_text_table(0);
	copy->call("_set_data", data);
	REQUIRE(copy->get_row_count() == 10);
	for (int row = 0; row < 10; row++) {
		for (int column = 0; column < 3; column++) {
			CHECK(copy->has_cell(row, column) == table->has_cell(row, column));
			CHECK(copy->get_cell(row, column) == table->get_cell(row, column));
		}
	}
	CHECK(copy->get_cell(1, 1).get_type() == Variant::STRING_NAME);
	copy->set_cell(2, 0, "again after load");
	CHECK(copy->get_cell(2, 0) == Variant("again after load"));
}

TEST_CASE("[DataTable] Text columns keep the readable layout for text formats, the byte layout for .res") {
	Ref<DataTable> table = make_text_table(10);
	const Array text_data = table->call("_get_data");
	CHECK(text_data[2].get_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(text_data[5].get_type() == Variant::ARRAY);

	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	const String res_path = "user://test_data_table_layout.res";
	const String tres_path = "user://test_data_table_layout.tres";
	REQUIRE(ResourceSaver::save(table, res_path) == OK);
	REQUIRE(ResourceSaver::save(table, tres_path) == OK);
	CHECK_FALSE(ResourceFormatSaverBinary::is_saving());
	const String tres_text = FileAccess::get_file_as_string(tres_path);
	CHECK(tres_text.contains("PackedStringArray("));
	CHECK_FALSE(tres_text.contains("PackedByteArray("));
	for (const String &path : { res_path, tres_path }) {
		Ref<DataTable> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		REQUIRE(loaded->get_row_count() == 10);
		CHECK(loaded->get_column_values(0) == table->get_column_values(0));
		CHECK(loaded->get_column_values(1) == table->get_column_values(1));
	}
}

TEST_CASE("[DataTable] A binary save uses the byte layout, also for a table inside another resource") {
	Ref<DataTable> table = make_text_table(10);
	const Array data = get_binary_data(table);
	REQUIRE(data.size() == 10);
	CHECK(Array(data[2])[0].get_type() == Variant::PACKED_BYTE_ARRAY);
	CHECK(Array(data[5])[0].get_type() == Variant::PACKED_BYTE_ARRAY);
	CHECK(data[8].get_type() != Variant::ARRAY);

	// The table as a sub-resource of another resource, saved to .res and loaded again.
	Ref<DataTableSaveProbe> probe;
	probe.instantiate();
	probe->table = table;
	const String path = "user://test_data_table_sub.res";
	REQUIRE(ResourceSaver::save(probe, path) == OK);
	Ref<DataTableSaveProbe> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->table.is_valid());
	CHECK(loaded->table->get_column_values(0) == table->get_column_values(0));
	CHECK(loaded->table->get_column_values(1) == table->get_column_values(1));

	// A failed save leaves the query false; so does a save that is not binary.
	ERR_PRINT_OFF;
	CHECK(ResourceSaver::save(probe, "user://no_such_folder_534/x.res") != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(ResourceFormatSaverBinary::is_saving());
	CHECK(table->call("_get_data").operator Array()[2].get_type() == Variant::PACKED_STRING_ARRAY);
}

TEST_CASE("[DataTable] Text columns: 0 rows, a whole absent column, old layout, bad offsets") {
	Ref<DataTable> empty = make_text_table(0);
	Ref<DataTable> loaded = make_text_table(3);
	loaded->call("_set_data", empty->call("_get_data"));
	CHECK(loaded->get_row_count() == 0);

	Ref<DataTable> table = make_text_table(4);
	for (int row = 0; row < 4; row++) {
		table->erase_cell(row, 0);
	}
	Ref<DataTable> copy = make_text_table(0);
	copy->call("_set_data", table->call("_get_data"));
	for (int row = 0; row < 4; row++) {
		CHECK_FALSE(copy->has_cell(row, 0));
		CHECK(copy->get_cell(row, 1) == table->get_cell(row, 1));
	}

	// Old layout: a PackedStringArray, or an Array of StringNames.
	Array old;
	old.push_back(2);
	old.push_back(StringName("text"));
	old.push_back(PackedStringArray({ "x", String::utf8("Ã¤") }));
	old.push_back(PackedInt32Array());
	old.push_back(StringName("id"));
	old.push_back(Array({ StringName("a"), StringName("b") }));
	old.push_back(PackedInt32Array({ 1 }));
	Ref<DataTable> old_table = make_text_table(0);
	old_table->call("_set_data", old);
	REQUIRE(old_table->get_row_count() == 2);
	CHECK(old_table->get_cell(1, 0) == Variant(String::utf8("Ã¤")));
	CHECK(old_table->get_cell(0, 1) == Variant(StringName("a")));
	CHECK_FALSE(old_table->has_cell(1, 1));

	// Bad offsets: the column is dropped (cells absent), the other columns load.
	const PackedByteArray bytes = String("abcd").to_utf8_buffer();
	const PackedInt32Array bad_offsets[] = { PackedInt32Array({ 0, 3, 2, 4 }), PackedInt32Array({ 0, 2, 9 }), PackedInt32Array({ 1, 2, 4 }), PackedInt32Array({ 0, 4 }), PackedInt32Array({ 0, -1, 4 }) };
	for (const PackedInt32Array &offsets : bad_offsets) {
		Array bad;
		bad.push_back(2);
		bad.push_back(StringName("text"));
		bad.push_back(Array({ bytes, offsets }));
		bad.push_back(PackedInt32Array());
		bad.push_back(StringName("n"));
		bad.push_back(PackedInt64Array({ 7, 8 }));
		bad.push_back(PackedInt32Array());
		Ref<DataTable> bad_table = make_text_table(0);
		ERR_PRINT_OFF;
		bad_table->call("_set_data", bad);
		ERR_PRINT_ON;
		REQUIRE(bad_table->get_row_count() == 2);
		CHECK(bad_table->get_cell(1, 2) == Variant(8));
		CHECK(bad_table->get_column_values(0) == Variant(PackedStringArray({ "", "" })));
	}
}

TEST_CASE("[DataTable] 20k text rows round trip through .res and .tres") {
	Ref<DataTable> table = make_text_table(20000);
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	for (const String &path : { String("user://test_data_table_20k.res"), String("user://test_data_table_20k.tres") }) {
		REQUIRE(ResourceSaver::save(table, path) == OK);
		Ref<DataTable> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		REQUIRE(loaded->get_row_count() == 20000);
		CHECK(loaded->get_cell(19999, 0) == table->get_cell(19999, 0));
		CHECK(loaded->get_cell(10003, 1) == table->get_cell(10003, 1));
		CHECK(loaded->get_column_values(0) == table->get_column_values(0));
		CHECK(loaded->get_column_values(1) == table->get_column_values(1));
	}
}

TEST_CASE("[DataTable] find_row() sees every kind of change, also without signals") {
	Ref<DataTable> table = make_units();
	table->get_layout()->set_key_column("id");
	CHECK(table->find_row(1) == 0);

	table->set_block_signals(true);
	table->set_cell(0, 0, 10);
	table->set_block_signals(false);
	CHECK(table->find_row(1) == -1);
	CHECK(table->find_row(10) == 0);

	table->set_row(0, Dictionary{ { "id", 11 }, { "name", "Page" } });
	CHECK(table->find_row(11) == 0);

	// Renaming the key column renames the key with it, the rows are still found.
	table->rename_column(0, "key");
	CHECK(table->get_key_column() == StringName("key"));
	CHECK(table->find_row(11) == 0);
	table->rename_column(0, "id");
	CHECK(table->find_row(11) == 0);

	// The key is converted to the type of the column.
	CHECK(table->set_column_type(0, Variant::STRING)->is_ok());
	CHECK(table->find_row("11") == 0);
	CHECK(table->set_column_type(0, Variant::INT)->is_ok());
	CHECK(table->find_row(11) == 0);

	TypedArray<DataLayoutColumn> columns = table->get_columns();
	columns.reverse();
	table->set_columns(columns);
	CHECK(table->find_row(11) == 0);
	CHECK(table->find_row(2) == 1);

	// A copy has its own index; loading stored data replaces it.
	Ref<DataTable> copy = table->duplicate(true);
	copy->set_cell(0, copy->find_column("id"), 5);
	CHECK(copy->find_row(5) == 0);
	CHECK(table->find_row(11) == 0);
	table->set("_data", copy->get("_data"));
	CHECK(table->find_row(5) == 0);
	CHECK(table->find_row(11) == -1);

	// Another schema decides the key.
	Ref<DataLayout> other = table->get_layout()->duplicate(true);
	other->set_key_column("name");
	table->set_layout(other);
	CHECK(table->find_row("Page") == 0);
}

TEST_CASE("[DataTable] find_row() after changes inside and outside the key column, and after an operation and its undo") {
	SUBCASE("Changes inside and outside the key column") {
		Ref<DataTable> table = make_units();
		table->set_key_column("id");
		table->add_row(Dictionary{ { "id", 2 }, { "name", "Second" }, { "hp", 5 } });
		CHECK(table->find_row(2) == 1); // The first row of a repeated key.

		// Other cells leave the keys as they are.
		table->set_value(2, "hp", 9);
		table->erase_cell(0, 2);
		table->set_column_values(2, PackedInt64Array{ 1, 2, 3, 4 });
		table->set_row(1, Dictionary{ { "id", 2 }, { "name", "Knight" } });
		CHECK(table->find_row(1) == 0);
		CHECK(table->find_row(2) == 1);
		CHECK(table->get_value(3, "hp") == Variant(3));

		// A repeated key that changes: the next row with it is the first one, and back.
		table->set_cell(1, 0, 20);
		CHECK(table->find_row(2) == 3);
		CHECK(table->find_row(20) == 1);
		table->set_cell(0, 0, 2);
		CHECK(table->find_row(2) == 0);
		CHECK(table->find_row(1) == -1);
		table->erase_cell(0, 0);
		CHECK(table->find_row(2) == 3);
		table->set_cell(0, 0, 0); // An absent cell holds 0 inside, but is no key before.
		CHECK(table->find_row(0) == 0);

		// Moved, new and removed rows.
		table->sort_rows(0, DataTable::SORT_ORDER_DESCENDING); // 20, 3, 2, 0
		CHECK(table->find_row(20) == 0);
		CHECK(table->find_row(0) == 3);
		table->insert_row(0, Dictionary{ { "id", 3 } });
		CHECK(table->find_row(3) == 0);
		table->remove_rows(0);
		CHECK(table->find_row(3) == 1);
		table->set_column_values(0, PackedInt64Array{ 7, 8, 7, 9 });
		CHECK(table->find_row(7) == 0);
		CHECK(table->find_row(3) == -1);

		// A new column before the key column moves it, another key column has other keys.
		table->add_column("level", Variant::INT, 0);
		table->set_cell(3, 0, 7);
		CHECK(table->find_row(7) == 0);
		table->get_layout()->set_block_signals(true);
		table->get_layout()->set_key_column("level");
		table->get_layout()->set_block_signals(false);
		CHECK(table->find_row(7) == 3);
	}

	SUBCASE("An operation and its undo") {
		Ref<DataTable> table = make_units();
		table->set_key_column("id");
		CHECK(table->find_row(3) == 2);

		const Ref<DataOperation> keys = DataOperation::set_cells(PackedInt32Array{ 0, 2 }, PackedInt32Array{ 0, 0 }, Array{ 3, 1 });
		CHECK(table->apply_operation(keys) == OK);
		CHECK(table->find_row(3) == 0);
		CHECK(table->find_row(1) == 2);
		CHECK(table->revert_operation(keys) == OK);
		CHECK(table->find_row(3) == 2);
		CHECK(table->find_row(1) == 0);
	}
}

TEST_CASE("[DataTable] find_row() tells number, text and untyped keys apart") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_columns(Dictionary{ { "number", Variant::INT }, { "text", Variant::STRING }, { "name", Variant::STRING_NAME }, { "any", Variant::NIL } });
	const String umlaut = String::utf8("Gr\xc3\xb6\xc3\x9f");
	table->add_row(Dictionary{ { "number", -1 }, { "text", "Ab" }, { "name", "Ab" }, { "any", 1 } });
	table->add_row(Dictionary{ { "number", 0 }, { "text", "BA" }, { "name", "BA" }, { "any", 1.0 } }); // "Ab" and "BA" have the same hash.
	table->add_row(Dictionary{ { "number", INT64_MAX }, { "text", "" }, { "name", umlaut }, { "any", "a" } });
	table->add_row(Dictionary{ { "number", 7 }, { "text", umlaut }, { "name", "" }, { "any", StringName("a") } });
	table->add_row(Dictionary{ { "number", 7 }, { "text", umlaut }, { "name", "A" } });
	table->add_row(Dictionary{ { "text", String::chr(0xfeff) + "abc" } }); // The byte order mark is gone when the cell is read.

	table->set_key_column("number");
	CHECK(table->find_row(-1) == 0);
	CHECK(table->find_row(0.0) == 1);
	CHECK(table->find_row(0.5) == -1);
	CHECK(table->find_row(INT64_MAX) == 2);
	CHECK(table->find_row("7") == 3);

	table->set_key_column("text");
	CHECK(table->find_row("Ab") == 0);
	CHECK(table->find_row(StringName("BA")) == 1);
	CHECK(table->find_row("") == 2);
	CHECK(table->find_row(umlaut) == 3);
	CHECK(table->find_row("A") == -1);
	CHECK(table->find_row("Abc") == -1);
	CHECK(table->find_row("Gr") == -1);
	CHECK(table->find_row("abc") == 5);

	table->set_key_column("name");
	CHECK(table->find_row("BA") == 1);
	CHECK(table->find_row(StringName(umlaut)) == 2);
	CHECK(table->find_row("") == 3);
	CHECK(table->find_row("A") == 4);

	table->set_key_column("any");
	CHECK(table->find_row(1) == 0);
	CHECK(table->find_row(1.0) == 1);
	CHECK(table->find_row("a") == 2);
	CHECK(table->find_row(StringName("a")) == 3);
	CHECK(table->find_row("1") == -1);
	CHECK(table->find_row(Variant()) == -1); // An absent cell is no key.
}

TEST_CASE("[DataTable] find_row() in a table that grows and shrinks, also with a repeated key and without a search in between") {
	SUBCASE("One key in every row") {
		Ref<DataTable> table;
		table.instantiate();
		table->add_columns(Dictionary{ { "id", Variant::INT }, { "kind", Variant::STRING } });
		table->set_key_column("id");
		CHECK(table->find_row(0) == -1); // No rows.
		TypedArray<Dictionary> rows;
		for (int i = 0; i < 5000; i++) {
			rows.push_back(Dictionary{ { "id", i * 1024 }, { "kind", "same" } });
		}
		table->add_rows(rows);
		int wrong = 0;
		for (int i = 0; i < 5000; i++) {
			wrong += table->find_row(i * 1024) == i && table->find_row(i * 1024 + 1) == -1 ? 0 : 1;
		}
		CHECK(wrong == 0);
		table->set_key_column("kind");
		CHECK(table->find_row("same") == 0);
		CHECK(table->find_row("other") == -1);
		table->set_key_column("id");
		table->remove_rows(1, 4998);
		CHECK(table->find_row(4999 * 1024) == 1);
		CHECK(table->find_row(1024) == -1);
		table->clear_rows();
		CHECK(table->find_row(0) == -1);
	}

	SUBCASE("A key in two rows, one of them removed or new") {
		Ref<DataTable> table = make_units();
		table->set_key_column("name");
		table->add_row(Dictionary{ { "name", "Archer" } });
		CHECK(table->find_row("Archer") == 0);
		table->remove_rows(0);
		CHECK(table->find_row("Archer") == 2);
		table->add_row(Dictionary{ { "name", "Archer" } });
		CHECK(table->find_row("Archer") == 2);
		CHECK(table->find_row("Mage") == 1);
	}

	SUBCASE("Many removals without a search in between") {
		for (const bool text : { false, true }) {
			Ref<DataTable> table;
			table.instantiate();
			table->add_column("id", text ? Variant::STRING : Variant::INT);
			table->set_key_column("id");
			const auto key = [&](int p_number) { return text ? Variant("k" + itos(p_number)) : Variant(p_number * 7); };
			for (int i = 0; i < 100; i++) {
				table->add_row(Dictionary{ { "id", key(i) } });
			}
			// Below, at and above the eight removals that keep the search table.
			int first = 0;
			int last = 99;
			int wrong = 0;
			for (const int count : { 7, 8, 9, 20 }) {
				for (const bool front : { false, true }) {
					CHECK(table->find_row(key(last)) == last - first);
					for (int i = 0; i < count; i++) {
						table->remove_rows(front ? 0 : table->get_row_count() - 1);
					}
					first += front ? count : 0;
					last -= front ? 0 : count;
					for (int i = 0; i < 100; i++) {
						wrong += table->find_row(key(i)) == (i < first || i > last ? -1 : i - first) ? 0 : 1;
					}
				}
			}
			CHECK(wrong == 0);
		}
	}
}

TEST_CASE("[DataTable] find_row() finds the same row as a plain search after changes by chance") {
	RandomPCG random(3243);
	int wrong = 0;
	for (int round = 0; round < 60; round++) {
		const bool text = round % 3 == 2;
		const int range = round % 2 ? 12 : 200; // Few keys repeat often.
		Ref<DataTable> table;
		table.instantiate();
		table->add_column("key", text ? Variant::STRING : Variant::INT);
		table->set_key_column("key");
		const auto any_key = [&]() { return text ? Variant("k" + itos(random.rand() % range)) : Variant(int(random.rand() % range)); };
		for (int i = 1; round % 3 == 0 && i <= 30; i++) {
			table->add_row(Dictionary{ { "key", i } });
		}
		for (int i = 31; round % 6 == 0 && i <= 90; i++) { // A log: a new row, the oldest one goes.
			table->add_row(Dictionary{ { "key", i } });
			table->remove_rows(0);
			wrong += table->find_row(i) == 29 && table->find_row(i - 29) == 0 && table->find_row(i - 30) == -1 ? 0 : 1;
		}
		for (int step = 0; step < 120; step++) {
			const int rows = table->get_row_count();
			const int row = rows > 0 ? random.rand() % rows : 0;
			const int change = random.rand() % 13;
			if (rows == 0 || change < 4) {
				table->add_row(random.rand() % 10 ? Dictionary{ { "key", any_key() } } : Dictionary()); // Some without a key.
			} else if (change < 6) {
				table->remove_rows(row);
			} else if (change == 6) {
				table->remove_rows(row, 1 + random.rand() % MIN(rows - row, 5));
			} else if (change == 7) {
				table->set_cell(row, 0, any_key());
			} else if (change == 8) {
				table->erase_cell(row, 0);
			} else if (change == 11) {
				for (int i = random.rand() % 12; i >= 0 && table->get_row_count() > 0; i--) {
					table->remove_rows(random.rand() % 2 ? 0 : table->get_row_count() - 1); // Many without a search.
				}
			} else if (change < 11) {
				table->remove_rows(0, 1 + random.rand() % MIN(rows, 3)); // From the front.
			} else {
				table->insert_row(row, Dictionary{ { "key", any_key() } });
			}
			if (random.rand() % 3 == 0) {
				continue; // Several changes without a search.
			}
			for (int i = 0; i < 4; i++) {
				const Variant key = any_key();
				const PackedInt32Array found = table->find_rows(0, key);
				wrong += table->find_row(key) == (found.is_empty() ? -1 : found[0]) ? 0 : 1;
			}
		}
	}
	CHECK(wrong == 0);
}

TEST_CASE("[DataTable] find_row() with keys without a gap, at both ends") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->set_key_column("id");
	for (const int64_t key : { INT64_MAX - 2, INT64_MAX - 1, INT64_MAX, INT64_MIN, int64_t(5) }) {
		table->add_row(Dictionary{ { "id", key } });
	}
	CHECK(table->find_row(INT64_MAX) == 2);
	CHECK(table->find_row(INT64_MIN) == 3);
	CHECK(table->find_row(5) == 4);
	CHECK(table->find_row(INT64_MAX - 3) == -1); // Below the first one.
	CHECK(table->find_row(INT64_MIN + 1) == -1);
	table->remove_rows(4);
	table->remove_rows(0);
	CHECK(table->find_row(INT64_MAX - 2) == -1);
	CHECK(table->find_row(INT64_MAX) == 1);
	CHECK(table->find_row(5) == -1);
	table->clear_rows();
	CHECK(table->find_row(INT64_MAX) == -1);
	table->add_row(Dictionary{ { "id", 7 } });
	CHECK(table->find_row(7) == 0);
}

TEST_CASE("[DataTable] Bad input of the column and row setters") {
	Ref<DataTable> table = make_units();
	ERR_PRINT_OFF;
	table->add_columns(Dictionary{ { "mp", "int" } });
	table->add_columns(Dictionary{ { 1, Variant::INT } });
	CHECK(table->get_column_count() == 3);

	// Null entries and repeated names change nothing.
	TypedArray<DataLayoutColumn> columns = table->get_columns();
	TypedArray<DataLayoutColumn> with_null = columns.duplicate();
	with_null.push_back(Variant());
	table->set_columns(with_null);
	TypedArray<DataLayoutColumn> twice = columns.duplicate();
	twice.push_back(columns[0]);
	table->set_columns(twice);
	CHECK(table->get_column_count() == 3);

	// A row with a value that does not convert leaves the cell absent, a key that is not a column is ignored.
	TypedArray<Dictionary> rows;
	rows.push_back(Dictionary{ { "id", "abc" }, { "name", "x" } });
	rows.push_back(Dictionary{ { "zzz", 1 } });
	table->set_rows(rows);
	ERR_PRINT_ON;
	CHECK(table->get_row_count() == 2);
	CHECK_FALSE(table->has_cell(0, 0));
	CHECK(table->get_cell(0, 1) == Variant("x"));
	CHECK(table->get_row(1).is_empty());
}

} // namespace TestDataTable
