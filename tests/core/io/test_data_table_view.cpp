/**************************************************************************/
/*  test_data_table_view.cpp                                              */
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

TEST_FORCE_LINK(test_data_table_view)

#include "core/config/project_settings.h"
#include "core/io/data_table.h"
#include "core/io/data_table_view.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, json, parquet.

#ifdef MODULE_PARQUET_ENABLED
#include "modules/parquet/parquet_serializer.h"
#endif

namespace TestDataTableView {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static const char *NAMES[] = { "banana", "Apple", "apple", "\303\251clair",
	"zebra", "common_prefix_b", "common_prefix_a", "common_prefix_a", "common_pre", "Zulu", "common_prefix_a2", "mango" };
static constexpr int NAME_COUNT = 12;

// id, name (many ties, some names share their first 8 bytes), score (every 7th cell empty: absent) and ratio.
[[maybe_unused]] static String write_table(const String &p_name, int p_rows) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("id,name,score,ratio\n");
	for (int row = 0; row < p_rows; row++) {
		const String score = row % 7 == 3 ? String() : itos((row * 37) % 101);
		file->store_string(vformat("%d,%s,%s,%s\n", row, String::utf8(NAMES[(row * 5) % NAME_COUNT]), score, String::num((row * 13) % 17 * 0.5)));
	}
	return path;
}

// The same rows as write_table() as a .gdtable (a CSV view is read-only); `r_table` is the table the file holds.
static Ref<DataTable> make_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("name", Variant::STRING);
	table->add_column("score", Variant::INT);
	table->add_column("ratio", Variant::FLOAT);
	for (int row = 0; row < p_rows; row++) {
		Dictionary values;
		values["id"] = row;
		values["name"] = String::utf8(NAMES[(row * 5) % NAME_COUNT]);
		if (row % 7 != 3) {
			values["score"] = (row * 37) % 101;
		}
		values["ratio"] = (row * 13) % 17 * 0.5;
		table->add_row(values);
	}
	return table;
}

static String write_gdtable(const String &p_name, int p_rows, Ref<DataTable> *r_table = nullptr) {
	const String path = TestUtils::get_temp_path(p_name);
	const Ref<DataTable> table = make_table(p_rows);
	REQUIRE(table->save(path) == OK);
	if (r_table) {
		*r_table = table;
	}
	return path;
}

static void wait_ready(const Ref<DataTableView> &p_view, bool p_threaded) {
	for (int i = 0; i < 200000 && p_view->is_loading(); i++) {
		if (p_threaded) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(100);
		} else {
			p_view->step();
		}
	}
	REQUIRE(p_view->get_state() == DataTableView::STATE_READY);
}

static Ref<DataTableView> open_view(const String &p_path, bool p_threaded = false, int p_page_size = 100) {
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(p_threaded);
	view->set_page_size(p_page_size);
	REQUIRE(view->open(p_path) == OK);
	wait_ready(view, p_threaded);
	return view;
}

// The hidden file a save writes first.
static String save_temp_of(const String &p_path) {
	return p_path.get_base_dir().path_join("." + p_path.get_file().get_basename() + ".view-save." + p_path.get_extension());
}

// The row ids of the whole view, page by page.
static Vector<int> collect_ids(const Ref<DataTableView> &p_view) {
	Vector<int> ids;
	for (int page = 0; page < p_view->get_page_count(); page++) {
		p_view->set_page(page);
		for (int row = 0; row < p_view->get_page_size(); row++) {
			const int id = p_view->get_row_id(row);
			if (id < 0) {
				break;
			}
			ids.push_back(id);
		}
	}
	return ids;
}

static Vector<int> to_vector(const PackedInt32Array &p_array) {
	Vector<int> result;
	for (const int value : p_array) {
		result.push_back(value);
	}
	return result;
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableView] Indexes the file and fills the page table") {
	for (const bool threaded : { false, true }) {
		const String path = write_table("view_pages.csv", 1050);
		Ref<DataTableView> view = open_view(path, threaded, 100);
		CHECK(view->get_row_count() == 1050);
		CHECK(view->get_page_count() == 11);
		const Ref<DataTable> table = view->get_table();
		REQUIRE(table.is_valid());
		CHECK(table->get_column_count() == 4);
		CHECK(table->get_column_type(0) == Variant::INT);
		CHECK(table->get_column_type(3) == Variant::FLOAT);
		CHECK(table->get_row_count() == 100);
		CHECK(int(table->get_cell(0, 0)) == 0);
		view->set_page(10);
		CHECK(table->get_row_count() == 50);
		CHECK(int(table->get_cell(0, 0)) == 1000);
		CHECK(int(table->get_cell(49, 0)) == 1049);
		CHECK(view->get_row_id(49) == 1049);
		CHECK(view->get_row_id(50) == -1);
		view->set_page(3);
		CHECK(int(table->get_cell(5, 0)) == 305);
		CHECK_FALSE(table->has_cell(4, 2)); // Row 304: every 7th score (row % 7 == 3) is absent.
		CHECK(table->has_cell(8, 2)); // Row 308 has one.
		view->set_page_size(50);
		CHECK(view->get_page() == 6); // The page with the same first row.
		CHECK(int(table->get_cell(0, 0)) == 300);
		view->close();
		CHECK(view->get_state() == DataTableView::STATE_CLOSED);
	}
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableView] Sorts like DataTable.get_sorted_rows()") {
	const String path = write_table("view_sort.csv", 700);
	const Ref<DataTable> full = make_table(700); // The rows of write_table().
	for (const bool threaded : { false, true }) {
		Ref<DataTableView> view = open_view(path, threaded, 64);
		// The int column with absent cells, the string column with ties and equal prefixes, the float column.
		for (const int column : { 2, 1, 3, 0 }) {
			for (const DataTable::SortOrder order : { DataTable::SORT_ORDER_ASCENDING, DataTable::SORT_ORDER_DESCENDING }) {
				CHECK(view->sort(column, order) == OK);
				wait_ready(view, threaded);
				CHECK(view->get_page() == 0);
				CHECK(collect_ids(view) == to_vector(full->get_sorted_rows(column, order)));
			}
		}
		CHECK(view->sort(-1) == OK);
		CHECK(view->get_row_id(5) == 5);
	}
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableView] Filters rows and sorts the matches") {
	const String path = write_table("view_filter.csv", 400);
	const Ref<DataTable> full = make_table(400);
	Ref<DataTableView> view = open_view(path, false, 50);
	CHECK(view->filter("Common_PREFIX_a", 1, false) == OK);
	wait_ready(view, false);
	Vector<int> expected;
	for (int row = 0; row < full->get_row_count(); row++) {
		if (String(full->get_cell(row, 1)).containsn("Common_PREFIX_a")) {
			expected.push_back(row);
		}
	}
	CHECK(view->get_row_count() == expected.size());
	CHECK(collect_ids(view) == expected);
	CHECK(view->filter("Common_PREFIX_a", 1, true) == OK);
	wait_ready(view, false);
	CHECK(view->get_row_count() == 0);
	CHECK(view->get_table()->get_row_count() == 0);
	// Any column: the text "37" appears in ids and scores.
	CHECK(view->filter("37", DataTableView::FILTER_ALL_COLUMNS, false) == OK);
	wait_ready(view, false);
	int matches = 0;
	for (int row = 0; row < full->get_row_count(); row++) {
		for (int column = 0; column < 4; column++) {
			if (full->has_cell(row, column) && String(full->get_cell(row, column)).contains("37")) {
				matches++;
				break;
			}
		}
	}
	CHECK(view->get_row_count() == matches);
	CHECK(view->sort(0, DataTable::SORT_ORDER_DESCENDING) == OK);
	wait_ready(view, false);
	const Vector<int> ids = collect_ids(view);
	for (int i = 1; i < ids.size(); i++) {
		CHECK(ids[i - 1] > ids[i]);
	}
	CHECK(view->filter("") == OK);
	CHECK(view->sort(-1) == OK);
	CHECK(view->get_row_count() == 400);
}
#endif // MODULE_CSV_ENABLED

static void check_same_rows(const Ref<DataTableView> &p_view, const Ref<DataTable> &p_expected) {
	const Ref<DataTable> table = p_view->get_table();
	CHECK(p_view->get_row_count() == p_expected->get_row_count());
	for (int page = 0; page < p_view->get_page_count(); page++) {
		p_view->set_page(page);
		for (int row = 0; row < table->get_row_count(); row++) {
			const int view_row = page * p_view->get_page_size() + row;
			for (int column = 0; column < p_expected->get_column_count(); column++) {
				CHECK(table->has_cell(row, column) == p_expected->has_cell(view_row, column));
				if (table->has_cell(row, column) && p_expected->has_cell(view_row, column)) {
					CHECK(table->get_cell(row, column) == p_expected->get_cell(view_row, column));
				}
			}
		}
	}
}

TEST_CASE("[DataTableView] Edits, saves and keeps row ids across the save") {
	Ref<DataTable> expected;
	const String path = write_gdtable("view_edit.gdtable", 60, &expected);
	REQUIRE(expected.is_valid());
	Ref<DataTableView> view = open_view(path, false, 20);
	const Ref<DataTable> table = view->get_table();
	CHECK_FALSE(view->is_modified());

	// A cell edit, an inserted row before page row 2, then two rows of the page removed.
	CHECK(view->set_cell(3, 2, 999) == OK);
	CHECK(int(table->get_cell(3, 2)) == 999);
	expected->set_cell(3, 2, 999);
	Dictionary inserted;
	inserted["id"] = 1000;
	inserted["name"] = "inserted";
	const int inserted_id = view->insert_row(2, inserted);
	CHECK(inserted_id == 60);
	expected->insert_row(2, inserted);
	const PackedInt32Array removed = view->remove_rows(PackedInt32Array({ 5, 6 }));
	CHECK(removed == PackedInt32Array({ 4, 5 }));
	expected->remove_rows(5, 2);
	CHECK(view->is_modified());
	CHECK(view->get_row_count() == expected->get_row_count());
	for (int page = 0; page < view->get_page_count(); page++) {
		view->set_page(page);
		for (int row = 0; row < table->get_row_count(); row++) {
			const int view_row = page * 20 + row;
			for (int column = 0; column < 4; column++) {
				CHECK(table->has_cell(row, column) == expected->has_cell(view_row, column));
				if (table->has_cell(row, column)) {
					CHECK(table->get_cell(row, column) == expected->get_cell(view_row, column));
				}
			}
		}
	}
	// Undo of the removal at its view rows (the operations of an undo history).
	view->set_page(0);
	CHECK(view->restore_rows(removed, PackedInt32Array({ 5, 6 })) == OK);
	CHECK(view->get_row_count() == 61);
	CHECK(view->remove_rows(PackedInt32Array({ 5, 6 })) == removed);

	// A sort scan sees the edits: the edited score and the inserted row.
	CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
	wait_ready(view, false);
	CHECK(view->get_row_id(0) == 3);
	CHECK(int(view->get_table()->get_cell(0, 2)) == 999);
	CHECK(view->sort(-1) == OK);
	CHECK(view->get_row_count() == expected->get_row_count());

	// Save: the file has the edits, the ids are renumbered and the ids of the first generation translate.
	CHECK(view->save() == OK);
	wait_ready(view, false);
	CHECK_FALSE(view->is_modified());
	CHECK(view->get_generation() == 1);
	CHECK(view->get_row_count() == expected->get_row_count());
	{
		const Ref<DataTableView> saved = open_view(path, false, 20);
		check_same_rows(saved, expected);
	}
	CHECK(view->translate_row_id(0, 0) == 0);
	CHECK(view->translate_row_id(60, 0) == 2); // The inserted row.
	CHECK(view->translate_row_id(2, 0) == 3);
	CHECK(view->translate_row_id(4, 0) == -1); // Removed and saved.
	CHECK(view->translate_row_id(6, 0) == 5);
	view->set_page(0);
	CHECK(int(view->get_table()->get_cell(2, 0)) == 1000);

	// A removed and saved row comes back as a new row; the old id finds it through the alias.
	const Dictionary row_four = expected->get_row(4);
	const int revived = view->insert_row_at(view->get_row_count(), row_four);
	CHECK(revived == view->get_row_count() - 1);
	view->register_row_alias(4, 0, revived);
	CHECK(view->translate_row_id(4, 0) == revived);
	CHECK_FALSE(FileAccess::exists(save_temp_of(path)));
}

// A binary table with 6 columns of different types; every 9th cell of "note" and every 11th of "score" is absent.
static Ref<DataTable> make_binary_table(const String &p_path, int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("name", Variant::STRING);
	table->add_column("score", Variant::INT);
	table->add_column("ratio", Variant::FLOAT);
	table->add_column("flag", Variant::BOOL);
	table->add_column("note", Variant::STRING);
	for (int row = 0; row < p_rows; row++) {
		Dictionary values;
		values["id"] = row;
		values["name"] = vformat("name_%04d", (row * 37) % p_rows);
		if (row % 11 != 4) {
			values["score"] = (row * 53) % 1000;
		}
		values["ratio"] = (row % 17) * 0.25;
		values["flag"] = row % 3 == 0;
		if (row % 9 != 2) {
			values["note"] = vformat("note %d", row);
		}
		table->add_row(values);
	}
	REQUIRE(table->save(p_path) == OK);
	return table;
}

TEST_CASE("[DataTableView] Edits and saves a binary table row by row") {
	const String path = TestUtils::get_temp_path("view_binary.gdtable");
	const Ref<DataTable> expected = make_binary_table(path, 700);
	CHECK(DataTableView::is_pageable(path));
	Ref<DataTableView> view = open_view(path, false, 64);
	CHECK(view->get_row_count() == 700);
	// A cell, an absent cell, an inserted row and removed rows over several pages.
	CHECK(view->set_cell(5, 2, 12345) == OK);
	expected->set_cell(5, 2, 12345);
	CHECK(view->erase_cell(6, 3) == OK);
	expected->erase_cell(6, 3);
	view->set_page(3);
	Dictionary inserted;
	inserted["id"] = 9000;
	inserted["name"] = "inserted";
	inserted["ratio"] = 0.5;
	CHECK(view->insert_row(4, inserted) == 700);
	expected->insert_row(3 * 64 + 4, inserted);
	CHECK(view->remove_rows(PackedInt32Array({ 10, 11, 12 })).size() == 3);
	expected->remove_rows(3 * 64 + 10, 3);
	check_same_rows(view, expected);
	CHECK(view->save() == OK);
	CHECK(view->get_state() == DataTableView::STATE_READY); // A binary file knows its rows: no indexing.
	CHECK(view->get_generation() == 1);
	CHECK_FALSE(view->is_modified());
	CHECK_FALSE(FileAccess::exists(save_temp_of(path)));
	CHECK_FALSE(FileAccess::exists(save_temp_of(path) + ".tmp"));
	check_same_rows(view, expected);
	check_same_rows(open_view(path, false, 50), expected); // The file holds the same rows.
	// The sort and filter of the view stay across a save.
	CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
	wait_ready(view, false);
	CHECK(view->filter("name_01", 1) == OK);
	wait_ready(view, false);
	const int filtered_rows = view->get_row_count();
	CHECK(filtered_rows > 0);
	CHECK(view->set_cell(0, 2, 77) == OK);
	CHECK(view->save() == OK);
	wait_ready(view, false);
	CHECK(view->get_sort_column() == 2);
	CHECK(view->get_sort_order() == DataTable::SORT_ORDER_DESCENDING);
	CHECK(view->get_filter_text() == "name_01");
	CHECK(view->get_row_count() == filtered_rows);
	view->close();
}

TEST_CASE("[DataTableView] A failed save keeps the file and the edits") {
	const String path = TestUtils::get_temp_path("view_save_fail.gdtable");
	make_binary_table(path, 120);
	const Vector<uint8_t> before = FileAccess::get_file_as_bytes(path);
	Ref<DataTableView> view = open_view(path, false, 50);
	CHECK(view->set_cell(2, 2, 777) == OK);
	// A folder where the writer wants its file: the write fails.
	const String blocked = save_temp_of(path) + ".tmp";
	REQUIRE(DirAccess::make_dir_absolute(blocked) == OK);
	ERR_PRINT_OFF;
	CHECK(view->save() != OK);
	ERR_PRINT_ON;
	CHECK(view->get_state() == DataTableView::STATE_READY);
	CHECK(view->is_modified());
	CHECK(view->get_generation() == 0);
	CHECK(FileAccess::get_file_as_bytes(path) == before);
	CHECK(int(view->get_table()->get_cell(2, 2)) == 777);
	CHECK_FALSE(FileAccess::exists(save_temp_of(path)));
	// The view still works: when the way is free the save succeeds.
	DirAccess::remove_absolute(blocked);
	CHECK(view->save() == OK);
	CHECK(view->get_generation() == 1);
	CHECK(int(open_view(path, false, 50)->get_table()->get_cell(2, 2)) == 777);
	CHECK_FALSE(FileAccess::exists(save_temp_of(path) + ".tmp"));
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableView] Pages a JSON file, also a dictionary of records") {
	for (const bool threaded : { false, true }) {
		const String path = TestUtils::get_temp_path("view_records.json");
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			file->store_string("[\n");
			for (int row = 0; row < 300; row++) {
				file->store_string(vformat("{\"id\": %d, \"name\": \"n%03d\", \"score\": %d}%s\n", row, (row * 7) % 300, row % 13, row < 299 ? "," : ""));
			}
			file->store_string("]\n");
		}
		Ref<DataTableView> view = open_view(path, threaded, 40);
		CHECK(view->get_row_count() == 300);
		CHECK(view->get_page_count() == 8);
		view->set_page(2);
		CHECK(int(view->get_table()->get_cell(0, 0)) == 80);
		CHECK(String(view->get_table()->get_cell(1, 1)) == "n267");
		view->close();
	}

	// A dictionary of records: the keys are the key column of the page table.
	const String keyed_path = TestUtils::get_temp_path("view_keyed.json");
	{
		Ref<FileAccess> file = FileAccess::open(keyed_path, FileAccess::WRITE);
		file->store_string("{\n");
		for (int row = 0; row < 120; row++) {
			file->store_string(vformat("\"key_%03d\": {\"x\": %d, \"label\": \"l%d\"}%s\n", row, row, row, row < 119 ? "," : ""));
		}
		file->store_string("}\n");
	}
	Ref<DataTableView> view = open_view(keyed_path, false, 30);
	CHECK(view->get_row_count() == 120);
	view->set_page(1);
	CHECK(view->get_table()->get_key_column() != StringName());
	CHECK(int(view->get_table()->get_cell(3, view->get_table()->find_column("x"))) == 33);
}
#endif // MODULE_JSON_ENABLED

TEST_CASE("[DataTableView] A keyed .gdtable keeps its key column across a save") {
	const String path = TestUtils::get_temp_path("view_keyed.gdtable");
	{
		Ref<DataTable> table;
		table.instantiate();
		table->add_column("Key", Variant::STRING);
		table->add_column("x", Variant::INT);
		table->add_column("label", Variant::STRING);
		for (int row = 0; row < 120; row++) {
			table->add_row(Dictionary{ { "Key", vformat("key_%03d", row) }, { "x", row }, { "label", vformat("l%d", row) } });
		}
		table->set_key_column("Key");
		REQUIRE(table->save(path) == OK);
	}
	Ref<DataTableView> view = open_view(path, false, 30);
	view->set_page(1);
	CHECK(view->get_table()->get_key_column() == StringName("Key"));
	CHECK(view->set_cell(3, view->get_table()->find_column("x"), 4242) == OK);
	CHECK(view->save() == OK);
	wait_ready(view, false);
	Ref<DataTableView> reopened = open_view(path, false, 40);
	CHECK(reopened->get_table()->get_key_column() == StringName("Key"));
	CHECK(reopened->get_row_count() == 120);
	CHECK(int(reopened->get_table()->get_cell(33, reopened->get_table()->find_column("x"))) == 4242);
}

#ifdef MODULE_PARQUET_ENABLED
TEST_CASE("[DataTableView] Pages, sorts and filters a Parquet file, read-only (REQ-19)") {
	const String path = TestUtils::get_temp_path("view_rows.parquet");
	const Ref<DataTable> source = make_table(700);
	REQUIRE(ParquetSerializer::serialize_to_file(path, source) == OK);
	CHECK(DataTableView::is_pageable(path));
	for (const bool threaded : { false, true }) {
		Ref<DataTableView> view = open_view(path, threaded, 100);
		CHECK(view->is_read_only());
		CHECK(view->get_row_count() == 700);
		CHECK(view->get_table()->get_column_types() == source->get_column_types());
		view->set_page(3);
		CHECK(view->get_table()->get_row(5) == source->get_row(305));
		CHECK_FALSE(view->get_table()->has_cell(4, 2)); // Row 304 has no score.

		CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
		wait_ready(view, threaded);
		Vector<int> sorted_ids;
		for (const int32_t row : source->get_sorted_rows(2, DataTable::SORT_ORDER_DESCENDING)) {
			sorted_ids.push_back(row);
		}
		CHECK(collect_ids(view) == sorted_ids);
		CHECK(view->filter("mango", 1) == OK);
		wait_ready(view, threaded);
		CHECK(view->get_row_count() == source->find_rows(1, "mango").size());

		ERR_PRINT_OFF;
		CHECK(view->set_cell(0, 0, 5) == ERR_UNAVAILABLE);
		CHECK(view->save() == ERR_UNAVAILABLE);
		ERR_PRINT_ON;
		view->close();
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTableView] A shown Parquet file can be written again and deleted, no page mixes two files (REQ-20, REQ-24)") {
	const String path = TestUtils::get_temp_path("view_released.parquet");
	const Ref<DataTable> source = make_table(700);
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(100); // Every page of the view needs the file.
	REQUIRE(ParquetSerializer::serialize_to_file(path, source, options) == OK);
	const bool safe_save = FileAccess::is_backup_save_enabled();
	FileAccess::set_backup_save(true); // As in the editor: Windows lets nobody write a file that is read.
	Ref<DataTableView> view = open_view(path);
	view->set_page(3);
	CHECK(view->get_table()->get_row(5) == source->get_row(305)); // Opened again for this page.
	CHECK(view->get_row_values(605) == source->get_row(605));

	CHECK(ParquetSerializer::serialize_to_file(path, make_table(650), options) == OK);
	ERR_PRINT_OFF;
	view->set_page(5);
	CHECK(view->get_table()->get_row_count() == 0);
	view->set_page(4);
	CHECK(view->get_table()->get_row_count() == 0);
	ERR_PRINT_ON;
	REQUIRE(view->open(path) == OK);
	CHECK(view->get_row_count() == 650);
	CHECK(DirAccess::remove_absolute(path) == OK);
	view->close();
	FileAccess::set_backup_save(safe_save);
}

TEST_CASE("[DataTableView] The values of a row say when the file cannot be read (#3091)") {
	const String path = TestUtils::get_temp_path("view_unread_row.parquet");
	const Ref<DataTable> source = make_table(700);
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(100);
	REQUIRE(ParquetSerializer::serialize_to_file(path, source, options) == OK);
	Ref<DataTableView> view = open_view(path);
	Dictionary values;
	CHECK(view->read_row_values(305, values) == OK);
	CHECK(values == source->get_row(305));
	CHECK(view->read_row_values(699, values) == OK); // The last one: the reader is at its end.
	CHECK(values == source->get_row(699));

	CHECK(DirAccess::remove_absolute(path) == OK);
	ERR_PRINT_OFF;
	CHECK(view->read_row_values(5, values) != OK);
	ERR_PRINT_ON;
	CHECK(values.is_empty());
}

TEST_CASE("[DataTableView] The changes of cells are read and put back, also to the value of the file (REQ-23, REQ-25)") {
	const String path = TestUtils::get_temp_path("view_cell_changes.parquet");
	const Ref<DataTable> source = make_table(300); // id, name, score, ratio.
	REQUIRE(ParquetSerializer::serialize_to_file(path, source) == OK);
	Ref<DataTableView> view = open_view(path, false, 100);
	const Ref<DataTable> table = view->get_table();
	REQUIRE(view->set_keep_changes(true) == OK);
	const PackedInt32Array ids = { 1, 2, 205 };
	const PackedInt32Array columns = { 2, 1, 2 };
	const Array before = view->get_cell_changes(ids, columns);
	CHECK(before == Array({ Variant(), Variant(), Variant() }));

	// Another value, an erased cell, a cell of another page.
	Array changes;
	changes.push_back(Array({ 5000 }));
	changes.push_back(Array());
	changes.push_back(Array({ 7000 }));
	REQUIRE(view->set_cell_changes(ids, columns, changes) == OK);
	CHECK(int(table->get_cell(1, 2)) == 5000);
	CHECK_FALSE(table->has_cell(2, 1));
	CHECK(int(view->get_row_values(205)["score"]) == 7000);
	CHECK(view->get_cell_changes(ids, columns) == changes);

	// One value does not fit: none is set.
	Array wrong;
	wrong.push_back(Array({ 1 }));
	wrong.push_back(Array({ "name" }));
	wrong.push_back(Array({ "many" }));
	CHECK(view->set_cell_changes(ids, columns, wrong) == ERR_INVALID_DATA);
	CHECK(view->get_cell_changes(ids, columns) == changes);

	// Back: nothing is left to save.
	REQUIRE(view->set_cell_changes(ids, columns, before) == OK);
	CHECK(table->get_cell(1, 2) == source->get_cell(1, 2));
	CHECK(table->get_cell(2, 1) == source->get_cell(2, 1));
	CHECK_FALSE(view->is_modified());
	view->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTableView] Changed columns keep their cells by the id of the column (REQ-23, REQ-25)") {
	const String path = TestUtils::get_temp_path("view_columns.parquet");
	const Ref<DataTable> source = make_table(300); // id, name, score, ratio.
	REQUIRE(ParquetSerializer::serialize_to_file(path, source) == OK);
	for (const bool threaded : { false, true }) {
		Ref<DataTableView> view = open_view(path, threaded, 100);
		const Ref<DataTable> table = view->get_table();
		REQUIRE(view->set_keep_changes(true) == OK);
		CHECK(view->set_row_cell(205, 2, 5000) == OK); // On another page.
		CHECK(view->set_row_cell(0, 2, "many") == ERR_INVALID_DATA);
		CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
		wait_ready(view, threaded);
		CHECK(view->get_row_id(0) == 205);

		// score in front as `points`, `name` gone, a new column.
		const LocalVector<ChangedColumn> before = view->get_changed_columns();
		REQUIRE(before.size() == 4);
		const int32_t new_id = view->make_column_id();
		CHECK(new_id == 4);
		LocalVector<ChangedColumn> columns;
		columns.push_back({ "points", 2, Variant::INT });
		columns.push_back({ "id", 0, Variant::STRING });
		columns.push_back({ "rare", new_id, Variant::BOOL });
		columns.push_back({ "ratio", 3, Variant::FLOAT });
		REQUIRE(view->set_changed_columns(columns) == OK);
		CHECK(table->get_column_name(0) == StringName("points"));
		CHECK(view->get_sort_column() == 0);
		CHECK(int(table->get_cell(0, 0)) == 5000);
		CHECK(table->get_cell(0, 1) == Variant("205"));
		CHECK_FALSE(table->has_cell(0, 2));
		CHECK(view->set_row_cell(205, 2, true) == OK);
		CHECK(view->filter("true", 2) == OK);
		wait_ready(view, threaded);
		CHECK(collect_ids(view) == Vector<int>({ 205 }));
		CHECK(view->get_row_values(205) == Dictionary({ { "points", 5000 }, { "id", "205" }, { "rare", true }, { "ratio", source->get_cell(205, 3) } }));

		// Back: the filter goes with its column, the cells are those of before.
		REQUIRE(view->set_changed_columns(before) == OK);
		wait_ready(view, threaded);
		CHECK(view->get_filter_text().is_empty());
		CHECK(view->get_row_count() == 300);
		CHECK(view->get_changes().columns.is_empty());
		CHECK(table->get_column_types() == source->get_column_types());
		CHECK(view->sort(-1) == OK);
		wait_ready(view, threaded);
		view->set_page(2);
		CHECK(int(table->get_cell(5, 2)) == 5000);
		CHECK(table->get_cell(6, 1) == source->get_cell(206, 1));
		CHECK(view->make_column_id() == 5);

		LocalVector<ChangedColumn> twice = view->get_changed_columns();
		twice[1].name = "id";
		CHECK(view->set_changed_columns(twice) == ERR_ALREADY_EXISTS);
		CHECK(view->save() == ERR_UNAVAILABLE);
		view->close();
	}
	DirAccess::remove_absolute(path);
}
#endif // MODULE_PARQUET_ENABLED

#if defined(MODULE_CSV_ENABLED) && defined(MODULE_JSON_ENABLED)
TEST_CASE("[DataTableView] A CSV or JSON file is read-only, a .gdtable file is not") {
	const String csv_path = write_table("view_readonly.csv", 30);
	const String json_path = TestUtils::get_temp_path("view_readonly.json");
	{
		Ref<FileAccess> file = FileAccess::open(json_path, FileAccess::WRITE);
		file->store_string("[{\"id\": 1, \"name\": \"a\"}, {\"id\": 2, \"name\": \"b\"}]\n");
	}
	for (const String &path : { csv_path, json_path }) {
		const Vector<uint8_t> before = FileAccess::get_file_as_bytes(path);
		Ref<DataTableView> view = open_view(path, false, 10);
		CHECK(view->is_read_only());
		ERR_PRINT_OFF;
		CHECK(view->set_cell(0, 0, 5) == ERR_UNAVAILABLE);
		CHECK(view->set_row_cell(0, 0, 5) == ERR_UNAVAILABLE);
		CHECK(view->insert_row(0) == -1);
		CHECK(view->remove_rows(PackedInt32Array({ 0 })).is_empty());
		CHECK(view->save() == ERR_UNAVAILABLE);
		ERR_PRINT_ON;
		CHECK_FALSE(view->is_modified());
		// Paging, sort, filter and search stay.
		CHECK(view->sort(0, DataTable::SORT_ORDER_DESCENDING) == OK);
		wait_ready(view, false);
		CHECK(view->filter("a", 1, false) == OK);
		wait_ready(view, false);
		CHECK(view->get_row_count() > 0);
		view->close();
		CHECK(FileAccess::get_file_as_bytes(path) == before);
		CHECK_FALSE(FileAccess::exists(save_temp_of(path)));
	}
	Ref<DataTableView> binary = open_view(write_gdtable("view_readonly.gdtable", 30), false, 10);
	CHECK_FALSE(binary->is_read_only());
	CHECK(binary->set_cell(0, 0, 5) == OK);
}
#endif // MODULE_CSV_ENABLED && MODULE_JSON_ENABLED

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableView] An indexing pass that fails ends in the error state") {
	const String path = TestUtils::get_temp_path("view_broken.json");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		String text = "[";
		for (int row = 0; row < 500; row++) {
			text += vformat("{\"a\": %d, \"b\": \"x\"},", row);
		}
		file->store_string(text + "{\"a\": 5, \"b\": ");
	}
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	ERR_PRINT_OFF;
	const Error err = view->open(path);
	for (int i = 0; err == OK && i < 100000 && view->is_loading(); i++) {
		view->step();
	}
	ERR_PRINT_ON;
	if (err == OK) {
		CHECK(view->get_state() == DataTableView::STATE_ERROR);
		CHECK(view->get_row_count() == 0);
		CHECK(view->get_table()->get_row_count() == 0);
		ERR_PRINT_OFF;
		CHECK(view->save() == ERR_UNAVAILABLE);
		CHECK(view->sort(0) == ERR_UNAVAILABLE);
		ERR_PRINT_ON;
		CHECK(view->set_row_cell(0, 0, 1) == ERR_UNAVAILABLE);
		view->close();
		CHECK(view->get_state() == DataTableView::STATE_CLOSED);
	}
}
#endif // MODULE_JSON_ENABLED

TEST_CASE("[DataTableView] A cancelled scan leaves the page, sort and filter as they were") {
	const String path = write_gdtable("view_cancel.gdtable", 3000);
	Ref<DataTableView> view = open_view(path, false, 100);
	CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
	wait_ready(view, false);
	view->set_page(2);
	const int id_before = view->get_row_id(5);
	const Variant cell_before = view->get_table()->get_cell(5, 0);
	CHECK(int(cell_before) == id_before);
	// A new sort and a filter, cancelled before they end.
	CHECK(view->sort(1, DataTable::SORT_ORDER_ASCENDING) == OK);
	CHECK(view->filter("apple", 1, false) == OK);
	CHECK(view->get_state() == DataTableView::STATE_SCANNING);
	view->cancel();
	CHECK(view->get_state() == DataTableView::STATE_READY);
	CHECK(view->get_sort_column() == 2);
	CHECK(view->get_sort_order() == DataTable::SORT_ORDER_DESCENDING);
	CHECK(view->get_filter_text() == "");
	CHECK(view->get_page() == 2);
	CHECK(view->get_row_count() == 3000);
	CHECK(view->get_row_id(5) == id_before);
	CHECK(int(view->get_table()->get_cell(5, 0)) == id_before); // The page shows the rows of get_row_id().
	// A script edit after the cancel changes the row it names.
	CHECK(view->set_cell(5, 1, "edited") == OK);
	CHECK(String(view->get_table()->get_cell(5, 1)) == "edited");
	CHECK(String(view->get_row_values(id_before)["name"]) == "edited");
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableView] A cancel ends in the same state with exact causes on and off") {
	const String path = write_table("view_cancel_causes.csv", 3000); // A .gdtable knows its row count: it is not indexed.
	for (const bool enabled : { true, false }) {
		for (const bool threaded : { true, false }) {
			SpecificErrors specific_errors(enabled);
			ErrorDetector errors;
			// While indexing: the view closes.
			Ref<DataTableView> indexing;
			indexing.instantiate();
			indexing->set_threaded(threaded);
			REQUIRE(indexing->open(path) == OK);
			REQUIRE(indexing->get_state() == DataTableView::STATE_INDEXING);
			indexing->cancel();
			CHECK(indexing->get_state() == DataTableView::STATE_CLOSED);

			// While scanning: the view is ready with the order from before.
			Ref<DataTableView> scanning = open_view(path, threaded);
			REQUIRE(scanning->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
			REQUIRE(scanning->get_state() == DataTableView::STATE_SCANNING);
			scanning->cancel();
			CHECK(scanning->get_state() == DataTableView::STATE_READY);
			CHECK(scanning->get_sort_column() == -1);
			CHECK(scanning->get_row_count() == 3000);

			// The canceled workers end on their own and change nothing.
			for (int i = 0; i < 100; i++) {
				MessageQueue::get_singleton()->flush();
				OS::get_singleton()->delay_usec(1000);
			}
			CHECK(indexing->get_state() == DataTableView::STATE_CLOSED);
			CHECK(scanning->get_state() == DataTableView::STATE_READY);
			CHECK_FALSE(errors.has_error);
		}
	}
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[DataTableView] NaN sorts last and values without a number order by their type") {
	const String path = TestUtils::get_temp_path("view_nan.gdtable");
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("ratio", Variant::FLOAT);
	table->add_column("pos", Variant::VECTOR2);
	for (int row = 0; row < 400; row++) {
		Dictionary values;
		values["id"] = row;
		values["ratio"] = row % 5 == 0 ? Math::NaN : double((row * 31) % 97) - 20.0;
		if (row % 6 != 1) {
			values["pos"] = Vector2((row * 7) % 13, (row * 3) % 5);
		}
		table->add_row(values);
	}
	REQUIRE(table->save(path) == OK);
	Ref<DataTableView> view = open_view(path, false, 50);
	for (const DataTable::SortOrder order : { DataTable::SORT_ORDER_ASCENDING, DataTable::SORT_ORDER_DESCENDING }) {
		CHECK(view->sort(1, order) == OK);
		wait_ready(view, false);
		const Vector<int> ids = collect_ids(view);
		REQUIRE(ids.size() == 400);
		bool in_nan = false;
		double previous = 0.0;
		int previous_id = -1;
		for (int i = 0; i < ids.size(); i++) {
			const double ratio = table->get_cell(ids[i], 1);
			if (Math::is_nan(ratio)) {
				in_nan = true;
				if (previous_id >= 0 && Math::is_nan(double(table->get_cell(previous_id, 1)))) {
					CHECK(previous_id < ids[i]); // Ties by row id.
				}
			} else {
				CHECK_FALSE(in_nan); // NaN rows are last in both orders.
				if (i > 0 && !Math::is_nan(double(table->get_cell(previous_id, 1)))) {
					CHECK((order == DataTable::SORT_ORDER_ASCENDING ? previous <= ratio : previous >= ratio));
				}
				previous = ratio;
			}
			previous_id = ids[i];
		}
	}
	// A column of Vector2: compared as Variants; absent cells are last.
	for (const DataTable::SortOrder order : { DataTable::SORT_ORDER_ASCENDING, DataTable::SORT_ORDER_DESCENDING }) {
		CHECK(view->sort(2, order) == OK);
		wait_ready(view, false);
		const Vector<int> ids = collect_ids(view);
		REQUIRE(ids.size() == 400);
		Vector2 previous;
		bool has_previous = false;
		bool absent_seen = false;
		for (const int id : ids) {
			if (!table->has_cell(id, 2)) {
				absent_seen = true;
				continue;
			}
			CHECK_FALSE(absent_seen);
			const Vector2 value = table->get_cell(id, 2);
			if (has_previous) {
				const bool less = value.x < previous.x || (value.x == previous.x && value.y < previous.y);
				const bool greater = value.x > previous.x || (value.x == previous.x && value.y > previous.y);
				CHECK((order == DataTable::SORT_ORDER_ASCENDING ? !less : !greater));
			}
			previous = value;
			has_previous = true;
		}
	}
}

TEST_CASE("[DataTableView] Text sorts with long shared prefixes stay in a small budget") {
	// Names that share their first 18 bytes, with duplicates: the first 8 bytes tie for every row.
	const String path = TestUtils::get_temp_path("view_prefix.gdtable");
	Ref<DataTable> full;
	full.instantiate();
	full->add_column("id", Variant::INT);
	full->add_column("name", Variant::STRING);
	for (int row = 0; row < 2500; row++) {
		Dictionary values;
		values["id"] = row;
		values["name"] = vformat("https://example.org/item/%04d%s", (row * 7919) % 1500, row % 50 == 0 ? "/a_very_long_tail_that_goes_on_and_on_and_on_to_make_more_passes" : "");
		full->add_row(values);
	}
	REQUIRE(full->save(path) == OK);
	for (const int64_t budget : { int64_t(0), int64_t(2500) * 8, int64_t(2500) * 24 }) {
		Ref<DataTableView> view = open_view(path, false, 500);
		view->set_refine_budget(budget); // 0: the default, a quarter of the memory budget.
		for (const DataTable::SortOrder order : { DataTable::SORT_ORDER_ASCENDING, DataTable::SORT_ORDER_DESCENDING }) {
			CHECK(view->sort(1, order) == OK);
			wait_ready(view, false);
			CHECK(collect_ids(view) == to_vector(full->get_sorted_rows(1, order)));
		}
		// An inserted row and an edited cell take part in the passes.
		Dictionary inserted;
		inserted["id"] = 9999;
		inserted["name"] = "https://example.org/item/0100";
		const int inserted_id = view->insert_row_at(0, inserted);
		CHECK(view->set_row_cell(7, 1, "https://example.org/item/0100/x") == OK);
		CHECK(view->sort(1, DataTable::SORT_ORDER_ASCENDING) == OK);
		wait_ready(view, false);
		const Vector<int> ids = collect_ids(view);
		CHECK(ids.size() == 2501);
		int position = -1;
		for (int i = 0; i < ids.size(); i++) {
			if (ids[i] == inserted_id) {
				position = i;
			}
		}
		REQUIRE(position > 0);
		const String name_before = String(view->get_row_values(ids[position - 1])["name"]);
		CHECK(name_before <= String("https://example.org/item/0100"));
		view->close();
	}
}

TEST_CASE("[DataTableView] Rows inserted into a filtered view stay at their position") {
	const String path = write_gdtable("view_filter_insert.gdtable", 200);
	Ref<DataTableView> view = open_view(path, false, 20);
	CHECK(view->filter("common_prefix_a", 1, false) == OK);
	wait_ready(view, false);
	const Vector<int> before = collect_ids(view);
	REQUIRE(before.size() > 6);
	const int next_id = before[3];
	Dictionary values;
	values["id"] = 5000;
	values["name"] = "common_prefix_a_new";
	const int inserted_id = view->insert_row_at(3, values);
	CHECK(inserted_id == 200);
	// The scan of the same filter lists the row before the row it was inserted before.
	CHECK(view->filter("common_prefix_a", 1, false) == OK);
	wait_ready(view, false);
	const Vector<int> after = collect_ids(view);
	CHECK(after.size() == before.size() + 1);
	int position = -1;
	for (int i = 0; i < after.size(); i++) {
		if (after[i] == inserted_id) {
			position = i;
		}
	}
	REQUIRE(position >= 0);
	CHECK(after[position + 1] == next_id);
	// The same after a save: the file has the row there.
	CHECK(view->save() == OK);
	wait_ready(view, false);
	CHECK(view->get_filter_text() == "common_prefix_a");
	CHECK(view->get_row_count() == after.size());
	CHECK(String(view->get_table()->get_cell(position, 1)) == "common_prefix_a_new");
}

TEST_CASE("[DataTableView] Restores removed rows once and removes many rows of a sorted view") {
	const String path = write_gdtable("view_restore.gdtable", 500);
	Ref<DataTableView> view = open_view(path, false, 100);
	CHECK(view->sort(2, DataTable::SORT_ORDER_DESCENDING) == OK);
	wait_ready(view, false);
	const Vector<int> sorted = collect_ids(view);
	view->set_page(1);
	PackedInt32Array page_rows;
	for (int row = 0; row < 100; row += 2) {
		page_rows.push_back(row);
	}
	const PackedInt32Array removed = view->remove_rows(page_rows);
	REQUIRE(removed.size() == 50);
	CHECK(view->get_row_count() == 450);
	// The view rows of the ids, in one call, before they were removed.
	PackedInt32Array view_rows;
	for (int i = 0; i < removed.size(); i++) {
		view_rows.push_back(100 + i * 2);
	}
	PackedInt32Array gone;
	gone.resize(removed.size());
	gone.fill(-1);
	CHECK(view->find_view_rows(removed) == gone); // Removed: not in the view.
	CHECK(view->restore_rows(removed, view_rows) == OK);
	CHECK(view->get_row_count() == 500);
	CHECK(collect_ids(view) == sorted);
	// A second call changes nothing: the rows are not removed any more.
	CHECK(view->restore_rows(removed, view_rows) == OK);
	CHECK(view->get_row_count() == 500);
	CHECK(collect_ids(view) == sorted);
	CHECK(view->restore_rows(PackedInt32Array({ 3, 4 }), PackedInt32Array({ 0, 0 })) == OK);
	CHECK(view->get_row_count() == 500);
	CHECK(view->find_view_rows(PackedInt32Array({ sorted[0], sorted[499], 9999 })) == PackedInt32Array({ 0, 499, -1 }));
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableView] The budget setting and which files page") {
	CHECK(ProjectSettings::get_singleton()->has_setting("filesystem/data_tables/memory_budget_mb"));
	CHECK(DataTableView::get_memory_budget() == int64_t(256) * 1024 * 1024);
	const String path = write_table("view_budget.csv", 20);
	CHECK(DataTableView::is_pageable(path));
	CHECK_FALSE(DataTableView::is_pageable(TestUtils::get_temp_path("view_budget.yaml")));
	CHECK(DataTableView::estimate_table_bytes(path) == FileAccess::get_size(path) * DataTableView::TEXT_MEMORY_FACTOR);
	CHECK(DataTableView::estimate_table_bytes(path + ".missing") == -1);
	CHECK_FALSE(DataTableView::needs_view(path));
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 0);
	CHECK_FALSE(DataTableView::needs_view(path)); // 0 never pages.
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
	Ref<DataTableView> view;
	view.instantiate();
	CHECK(view->open(path + ".missing") == ERR_FILE_NOT_FOUND);
	CHECK(view->open(TestUtils::get_temp_path("view_budget.yaml")) == ERR_FILE_NOT_FOUND);
	CHECK(view->get_state() == DataTableView::STATE_CLOSED);
	ERR_PRINT_OFF;
	CHECK(view->sort(0) == ERR_UNCONFIGURED);
	ERR_PRINT_ON;
}
#endif // MODULE_CSV_ENABLED

} // namespace TestDataTableView
