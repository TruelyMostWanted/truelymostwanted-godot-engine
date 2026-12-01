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
#include "core/io/file_access.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "tests/test_utils.h"

namespace TestDataTableView {

static const char *NAMES[] = { "banana", "Apple", "apple", "\xC3\xA9"
														   "clair",
	"zebra", "common_prefix_b", "common_prefix_a", "common_prefix_a", "common_pre", "Zulu", "common_prefix_a2", "mango" };
static constexpr int NAME_COUNT = 12;

// id, name (many ties, some names share their first 8 bytes), score (every 7th cell empty: absent) and ratio.
static String write_table(const String &p_name, int p_rows) {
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

TEST_CASE("[DataTableView] Sorts like DataTable.get_sorted_rows()") {
	const String path = write_table("view_sort.csv", 700);
	const Ref<DataTable> full = DataTable::load_table(path);
	REQUIRE(full.is_valid());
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

TEST_CASE("[DataTableView] Filters rows and sorts the matches") {
	const String path = write_table("view_filter.csv", 400);
	const Ref<DataTable> full = DataTable::load_table(path);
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

TEST_CASE("[DataTableView] Edits, saves and keeps row ids across the save") {
	const String path = write_table("view_edit.csv", 60);
	const Ref<DataTable> expected = DataTable::load_table(path);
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
	const Ref<DataTable> saved = DataTable::load_table(path);
	REQUIRE(saved.is_valid());
	CHECK(saved->to_text(DataTable::FORMAT_CSV) == expected->to_text(DataTable::FORMAT_CSV));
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
	CHECK_FALSE(FileAccess::exists(path.get_basename() + ".view-save.csv"));
}

TEST_CASE("[DataTableView] The budget setting and which files page") {
	CHECK(ProjectSettings::get_singleton()->has_setting("application/data_tables/memory_budget_mb"));
	CHECK(DataTableView::get_memory_budget() == int64_t(256) * 1024 * 1024);
	const String path = write_table("view_budget.csv", 20);
	CHECK(DataTableView::is_pageable(path));
	CHECK_FALSE(DataTableView::is_pageable(TestUtils::get_temp_path("view_budget.yaml")));
	CHECK(DataTableView::estimate_table_bytes(path) == FileAccess::get_size(path) * DataTableView::TEXT_MEMORY_FACTOR);
	CHECK(DataTableView::estimate_table_bytes(path + ".missing") == -1);
	CHECK_FALSE(DataTableView::needs_view(path));
	ProjectSettings::get_singleton()->set_setting("application/data_tables/memory_budget_mb", 0);
	CHECK_FALSE(DataTableView::needs_view(path)); // 0 never pages.
	ProjectSettings::get_singleton()->set_setting("application/data_tables/memory_budget_mb", 256);
	Ref<DataTableView> view;
	view.instantiate();
	CHECK(view->open(path + ".missing") == ERR_FILE_NOT_FOUND);
	CHECK(view->open(TestUtils::get_temp_path("view_budget.yaml")) == ERR_FILE_NOT_FOUND);
	CHECK(view->get_state() == DataTableView::STATE_CLOSED);
	ERR_PRINT_OFF;
	CHECK(view->sort(0) == ERR_UNCONFIGURED);
	ERR_PRINT_ON;
}

} // namespace TestDataTableView
