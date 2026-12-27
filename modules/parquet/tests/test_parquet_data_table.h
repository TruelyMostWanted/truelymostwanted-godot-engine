/**************************************************************************/
/*  test_parquet_data_table.h                                             */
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

#include "test_parquet.h"

#include "core/io/data_table_reader.h"
#include "core/io/data_table_view.h"

#ifdef TOOLS_ENABLED
#include "core/io/resource_loader.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/settings/editor_command_palette.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#endif

// The rows of a .parquet file through DataTableReader and DataTableView (parquet_row_cursor.cpp, #2225).
namespace TestParquetDataTable {

struct ParquetRowFile {
	String path;

	explicit ParquetRowFile(const PackedByteArray &p_bytes) {
		path = TestUtils::get_temp_path("parquet_row_cursor.parquet");
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(p_bytes);
	}
	~ParquetRowFile() { DirAccess::remove_absolute(path); }
};

// The messages that are printed, warnings too.
struct PrintedTexts {
	PackedStringArray texts;
	ErrorHandlerList handler;

	static void add(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_explanation, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<PrintedTexts *>(p_self)->texts.push_back(String::utf8(p_explanation && p_explanation[0] ? p_explanation : p_error));
	}
	PrintedTexts() {
		handler.errfunc = add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~PrintedTexts() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static Ref<DataTableReader> open_reader(const String &p_path) {
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(p_path) == OK);
	return reader;
}

TEST_CASE("[Parquet][RowCursor] Columns, types, rows and missing values (REQ-12, REQ-19)") {
	const int cursors = DataTableRowCursor::live_count.get();
	{
		const ParquetRowFile file(ParquetSerializer::serialize(TestParquet::make_drops()));
		const Ref<DataTableReader> reader = open_reader(file.path);
		CHECK(reader->get_row_count() == 3);
		const TypedArray<DataLayoutColumn> columns = reader->get_columns();
		REQUIRE(columns.size() == 3);
		CHECK(Ref<DataLayoutColumn>(columns[0])->get_name() == "item_name");
		CHECK(Ref<DataLayoutColumn>(columns[0])->get_value_type() == Variant::STRING);
		CHECK(Ref<DataLayoutColumn>(columns[1])->get_value_type() == Variant::INT);
		Array rows;
		while (!reader->is_eof()) {
			rows.push_back(reader->read_row());
		}
		CHECK(rows == TestParquet::make_drops());

		CHECK(reader->seek_row(0) == OK);
		const Array pages = reader->read_columns(10);
		REQUIRE(pages.size() == 3);
		CHECK(pages[1] == Variant(PackedInt64Array({ 3, 0, 7 })));
		CHECK(reader->get_absent_cells(1) == PackedInt64Array({ 2 })); // Bit 1: the second row.
		CHECK(reader->get_absent_cells(2).is_empty());

		CHECK(reader->seek_row(0) == OK);
		Ref<DataTable> table;
		table.instantiate();
		reader->read_rows(table);
		REQUIRE(table->get_row_count() == 3);
		CHECK_FALSE(table->has_cell(1, 1));
		CHECK(table->get_cell(2, 0) == Variant("Axe"));
	}
	CHECK(DataTableRowCursor::live_count.get() == cursors);
}

TEST_CASE("[Parquet][RowCursor] Jumps to any row, over the borders of groups (REQ-5, REQ-13)") {
	const ParquetRowFile file(ParquetSerializer::serialize(TestParquet::make_many_drops(1000), TestParquet::make_writer_options(70)));
	const Ref<DataTableReader> reader = open_reader(file.path);
	for (const int row : { 999, 0, 69, 70, 500, 139, 140, 71 }) {
		INFO(row);
		CHECK(reader->seek_row(row) == OK);
		CHECK(reader->get_row_index() == row);
		CHECK(reader->read_row()["level"] == Variant(row));
	}
	CHECK(reader->seek_row(1000) == OK);
	CHECK(reader->is_eof());
	CHECK(reader->seek_row(3) == OK);
	{
		PrintedTexts printed;
		CHECK(reader->seek_row(1001) == ERR_PARAMETER_RANGE_ERROR);
		CHECK(printed.texts.size() == 1);
	}
	CHECK(reader->read_row()["level"] == Variant(3)); // The reader stays at its row.
}

TEST_CASE("[Parquet][RowCursor] A column that cannot be read stays empty, a warning names it (REQ-26)") {
	const ParquetRowFile file(TestParquet::make_unreadable_file({ "tags", true, 6, 0, 0, "" }));
	PrintedTexts printed;
	const Ref<DataTableReader> reader = open_reader(file.path);
	REQUIRE(printed.texts.size() == 1);
	CHECK(printed.texts[0].contains("column \"tags\" holds nested values."));
	printed.texts.clear();
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	REQUIRE(columns.size() == 2);
	CHECK(Ref<DataLayoutColumn>(columns[1])->get_name() == "tags");
	CHECK(Ref<DataLayoutColumn>(columns[1])->get_value_type() == Variant::NIL);
	CHECK(reader->read_row() == Dictionary{ { "level", 3 } });
	CHECK(reader->seek_row(0) == OK);
	const Array pages = reader->read_columns(5);
	REQUIRE(pages.size() == 2);
	CHECK(pages[0] == Variant(PackedInt64Array({ 3, 7 })));
	CHECK(reader->get_absent_cells(1) == PackedInt64Array({ 3 }));

	// The same name twice: the table has the first one.
	const ParquetRowFile twice(TestParquet::make_unreadable_file({ "level", false, 2, 0, 0, "" }));
	const Ref<DataTableReader> second = open_reader(twice.path);
	CHECK(printed.texts.size() == 1);
	CHECK(second->get_columns().size() == 1);
	CHECK(second->read_row() == Dictionary{ { "level", 3 } });
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Parquet][FileDataTable] A column that cannot be read makes the file view only (REQ-26)") {
	const ParquetRowFile file(TestParquet::make_unreadable_file({ "tags", true, 6, 0, 0, "" }));
	const PrintedTexts printed;
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	REQUIRE(view->open(file.path) == OK);
	Ref<FileDataTable> table;
	table.instantiate();
	CHECK(table->use_view(view) == ERR_UNAVAILABLE);
	CHECK(table->get_last_error_message() == "View only: the column \"tags\" holds nested values, which the engine cannot read. Saving would lose this column.");
	CHECK(table->get_row_count() == 2);
	Array changes;
	changes.push_back(Array({ 5 }));
	CHECK(view->set_cell_changes(PackedInt32Array({ 0 }), PackedInt32Array({ 0 }), changes) == ERR_UNAVAILABLE);
	CHECK(table->remove_column(1) == ERR_UNAVAILABLE);
	CHECK(table->start_save() != OK);
	CHECK_FALSE(table->is_job_running());

	// Two columns of one name: the table shows one of them, Save would lose the other.
	const ParquetRowFile twice(TestParquet::make_unreadable_file({ "level", false, 2, 0, 0, "" }));
	REQUIRE(view->open(twice.path) == OK);
	Ref<FileDataTable> second;
	second.instantiate();
	CHECK(second->use_view(view) == ERR_UNAVAILABLE);
	CHECK(second->get_last_error_message().contains("level"));
	view->close();
}
#endif // TOOLS_ENABLED

TEST_CASE("[Parquet][RowCursor] A file that cannot be opened or is broken (REQ-15)") {
	const int cursors = DataTableRowCursor::live_count.get();
	const PackedByteArray good = ParquetSerializer::serialize(TestParquet::make_drops());
	Ref<DataTableReader> reader;
	reader.instantiate();
	PrintedTexts printed;
	for (const PackedByteArray &bytes : { String("no table").to_utf8_buffer(), good.slice(0, good.size() - 9) }) {
		const ParquetRowFile file(bytes);
		CHECK(reader->open(file.path) == ERR_CANT_OPEN);
		CHECK_FALSE(reader->is_open());
		CHECK(printed.texts.size() == 1);
		printed.texts.clear();
	}
	PackedByteArray broken = good;
	for (int i = 4; i < 12; i++) {
		broken.write[i] = 0xff;
	}
	const ParquetRowFile file(broken);
	CHECK(reader->open(file.path) == OK);
	CHECK(reader->read_row().is_empty());
	CHECK(printed.texts.size() == 1);
	CHECK_FALSE(reader->is_open());
	CHECK(DataTableRowCursor::live_count.get() == cursors);
}

TEST_CASE("[Parquet][RowCursor] The view warns once, also after a sort (REQ-19, REQ-26)") {
	const ParquetRowFile file(TestParquet::make_unreadable_file({ "tags", true, 6, 0, 0, "" }));
	PrintedTexts printed;
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	REQUIRE(view->open(file.path) == OK);
	CHECK(view->is_read_only());
	CHECK(view->get_row_count() == 2);
	CHECK(view->sort(0, DataTable::SORT_ORDER_DESCENDING) == OK);
	for (int i = 0; i < 1000 && view->is_loading(); i++) {
		view->step();
	}
	REQUIRE(view->get_state() == DataTableView::STATE_READY);
	CHECK(view->get_table()->get_cell(0, 0) == Variant(7));
	CHECK(printed.texts.size() == 1);
	view->close();
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Parquet][FileDataTablesDock][SceneTree][Editor] A column that cannot be read is view only, a bar says why (REQ-26)") {
	const ParquetRowFile file(TestParquet::make_unreadable_file({ "tags", true, 6, 0, 0, "" }));
	PrintedTexts printed;
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	FileDataTablesDock *dock = memnew(FileDataTablesDock);
	SceneTree::get_singleton()->get_root()->add_child(dock);
	dock->edit_paged(ResourceLoader::load(file.path, "", ResourceFormatLoader::CACHE_MODE_IGNORE));
	MessageQueue::get_singleton()->flush();

	const String reason = "View only: the column \"tags\" holds nested values, which the engine cannot read. Saving would lose this column.";
	CHECK(dock->get_alert_text() == reason);
	CHECK(dock->get_page_text() == "Page 1 of 1 | 2 rows");
	const Ref<FileDataTable> table = dock->get_shown_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_cell(1, 0) == Variant(7)); // The other columns are shown.
	const int tags = table->find_column("tags");
	REQUIRE(tags >= 0);
	CHECK_FALSE(table->has_cell(0, tags));
	const TypedArray<Node> buttons = dock->find_children("*", "Button", true, false);
	int locked = 0;
	for (int i = 0; i < buttons.size(); i++) {
		const Button *button = Object::cast_to<Button>(buttons[i]);
		locked += button->get_tooltip_text() == reason && button->is_disabled(); // Edit Mode.
	}
	CHECK(locked == 1);

	memdelete(dock);
	MessageQueue::get_singleton()->flush();
	if (EditorCommandPalette::get_singleton()) {
		memdelete(EditorCommandPalette::get_singleton()); // Made by the dock shortcut.
	}
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}
#endif // TOOLS_ENABLED

} // namespace TestParquetDataTable
