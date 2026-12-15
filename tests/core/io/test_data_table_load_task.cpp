/**************************************************************************/
/*  test_data_table_load_task.cpp                                         */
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

TEST_FORCE_LINK(test_data_table_load_task)

#include "core/config/project_settings.h"
#include "core/io/data_table.h"
#include "core/io/data_table_load_task.h"
#include "core/io/data_table_reader.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, json.

namespace TestDataTableLoadTask {

// `p_rows` rows "n,v" with n = row and v = row * 2; row `p_float_row` has v = "1.5" (-1: none).
[[maybe_unused]] static String write_numbers(const String &p_name, int p_rows, int p_float_row = -1) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("n,v\n");
	for (int row = 0; row < p_rows; row++) {
		file->store_string(row == p_float_row ? vformat("%d,1.5\n", row) : vformat("%d,%d\n", row, row * 2));
	}
	return path;
}

// The calls of on_chunk and on_end (static: callable_mp needs an Object).
struct LoadEnd {
	static inline int calls = 0;
	static inline Error error = FAILED;
	static inline int chunks = 0;
	static void on_end(Error p_error) {
		calls++;
		error = p_error;
	}
	static void on_chunk(int p_rows) { chunks++; }
	LoadEnd() {
		calls = 0;
		error = FAILED;
		chunks = 0;
	}
};

[[maybe_unused]] static Ref<DataTableReader> open_reader(const String &p_path) {
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(p_path) == OK);
	return reader;
}

// Runs the deferred hand-overs until the task ends (worker path) or steps it (frame path).
[[maybe_unused]] static void wait_for(const Ref<DataTableLoadTask> &p_task) {
	for (int i = 0; i < 100000 && LoadEnd::calls == 0; i++) {
		if (p_task->is_threaded()) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(100);
		} else {
			p_task->step();
		}
	}
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableReader] read_rows() appends rows to a table in steps") {
	const String path = write_numbers("read_rows.csv", 10);
	Ref<DataTableReader> reader = open_reader(path);
	Ref<DataTable> table;
	table.instantiate();
	CHECK(reader->read_rows(table, 4) == OK);
	CHECK(table->get_row_count() == 4);
	CHECK(table->get_column_count() == 2);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(reader->read_rows(table, 100) == ERR_FILE_EOF);
	CHECK(table->get_row_count() == 10);
	CHECK(int(table->get_cell(9, 1)) == 18);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[DataTableReader] widen_type()") {
	CHECK(DataTableReader::widen_type(Variant::VARIANT_MAX, Variant::INT) == Variant::INT);
	CHECK(DataTableReader::widen_type(Variant::INT, Variant::FLOAT) == Variant::FLOAT);
	CHECK(DataTableReader::widen_type(Variant::FLOAT, Variant::STRING) == Variant::STRING);
	CHECK(DataTableReader::widen_type(Variant::BOOL, Variant::STRING) == Variant::STRING);
	CHECK(DataTableReader::widen_type(Variant::INT, Variant::DICTIONARY) == Variant::NIL);
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableLoadTask] The project setting and check_path()") {
	CHECK(ProjectSettings::get_singleton()->has_setting("filesystem/data_tables/document_limit_mb"));
	CHECK(DataTableLoadTask::get_document_limit() == 4 * 1024 * 1024);
	const String path = write_numbers("check_path.csv", 1);
	CHECK(DataTableLoadTask::check_path(path) == OK);
	CHECK(DataTableLoadTask::check_path(path + ".missing") == ERR_FILE_NOT_FOUND);
	const String text = TestUtils::get_temp_path("check_path.txt");
	Ref<FileAccess> file = FileAccess::open(text, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file.unref();
	CHECK(DataTableLoadTask::check_path(text) == ERR_FILE_UNRECOGNIZED);
}
#endif // MODULE_CSV_ENABLED

[[maybe_unused]] static Ref<DataTableLoadTask> start_task(const String &p_path, const Ref<DataTable> &p_table, bool p_threaded) {
	Ref<DataTableLoadTask> task;
	task.instantiate();
	REQUIRE(task->start(p_path, Ref<DataLayout>(), p_table, callable_mp_static(&LoadEnd::on_chunk), callable_mp_static(&LoadEnd::on_end), p_threaded) == OK);
	return task;
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableLoadTask] Loads in chunks and widens a column late") {
	const String path = write_numbers("widen.csv", 10000, 9000);
	const bool threaded = GENERATE(true, false);
	CAPTURE(threaded);
	Ref<DataTable> table;
	table.instantiate();
	LoadEnd end;
	Ref<DataTableLoadTask> task = start_task(path, table, threaded);
	CHECK(task->is_loading());
	CHECK(task->is_reading_file());
	ERR_PRINT_OFF;
	CHECK(task->start(path, Ref<DataLayout>(), table, Callable(), Callable()) == ERR_BUSY);
	ERR_PRINT_ON;
	wait_for(task);
	CHECK(end.calls == 1);
	CHECK(end.error == OK);
	CHECK(end.chunks >= 3);
	CHECK_FALSE(task->is_loading());
	CHECK_FALSE(task->is_reading_file());
	CHECK(task->get_progress() == 1.0f);
	CHECK(table->get_row_count() == 10000);
	CHECK(table->get_column_type(0) == Variant::INT);
	CHECK(table->get_column_type(1) == Variant::FLOAT);
	CHECK(double(table->get_cell(9000, 1)) == 1.5);
	CHECK(double(table->get_cell(10, 1)) == 20.0);
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableLoadTask] JSON opens on the first step, widens INT to STRING and keeps absent cells") {
	// 6000 records: "v" is absent in every 10th record and a String from record 5000 (a later chunk).
	const String path = TestUtils::get_temp_path("chunks.json");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[");
		for (int row = 0; row < 6000; row++) {
			String record = vformat("{\"n\":%d", row);
			if (row % 10 != 0) {
				record += row >= 5000 ? vformat(",\"v\":\"x%d\"", row) : vformat(",\"v\":%d", row);
			}
			file->store_string((row > 0 ? "," : "") + record + "}");
		}
		file->store_string("]");
	}
	const bool threaded = GENERATE(true, false);
	CAPTURE(threaded);
	Ref<DataTable> table;
	table.instantiate();
	LoadEnd end;
	Ref<DataTableLoadTask> task = start_task(path, table, threaded);
	wait_for(task);
	CHECK(end.error == OK);
	CHECK(end.chunks >= 2);
	REQUIRE(table->get_row_count() == 6000);
	const int v = table->find_column("v");
	REQUIRE(v != -1);
	CHECK(table->get_column_type(v) == Variant::STRING);
	CHECK(String(table->get_cell(1, v)) == "1");
	CHECK(String(table->get_cell(5001, v)) == "x5001");
	CHECK_FALSE(table->has_cell(0, v));
	CHECK_FALSE(table->has_cell(5990, v));
	CHECK(table->has_cell(5991, v));
}
#endif // MODULE_JSON_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableLoadTask] A read error mid-load keeps the rows before it") {
	const String path = write_numbers("broken.csv", 6000);
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ_WRITE);
		REQUIRE(file.is_valid());
		file->seek_end();
		file->store_string("\"not closed,1");
	}
	const bool threaded = GENERATE(true, false);
	CAPTURE(threaded);
	Ref<DataTable> table;
	table.instantiate();
	LoadEnd end;
	ERR_PRINT_OFF;
	Ref<DataTableLoadTask> task = start_task(path, table, threaded);
	wait_for(task);
	ERR_PRINT_ON;
	CHECK(end.calls == 1);
	CHECK(end.error != OK);
	CHECK(end.error != ERR_SKIP);
	CHECK(table->get_row_count() == 6000);
	CHECK(int(table->get_cell(5999, 0)) == 5999);
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableLoadTask] Cancel and free while loading") {
	const String path = write_numbers("cancel.csv", 50000);
	Ref<DataTable> table;
	table.instantiate();
	LoadEnd end;
	Ref<DataTableLoadTask> task;
	task.instantiate();
	REQUIRE(task->start(path, Ref<DataLayout>(), table, Callable(), callable_mp_static(&LoadEnd::on_end)) == OK);
	const ObjectID id = task->get_instance_id();
	task->cancel();
	CHECK(end.calls == 1);
	CHECK(end.error == ERR_SKIP);
	CHECK_FALSE(task->is_loading());
	// The running chunk task keeps the object alive and is not waited for; its chunk is dropped.
	task.unref();
	for (int i = 0; i < 100000 && ObjectDB::get_instance(id) != nullptr; i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	CHECK(ObjectDB::get_instance(id) == nullptr);
	CHECK(table->get_row_count() < 50000);
}
#endif // MODULE_CSV_ENABLED

} // namespace TestDataTableLoadTask
