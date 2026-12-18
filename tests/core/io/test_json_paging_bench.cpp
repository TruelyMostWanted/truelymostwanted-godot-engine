/**************************************************************************/
/*  test_json_paging_bench.cpp                                            */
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

TEST_FORCE_LINK(test_json_paging_bench)

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_utils.h"

// Paged load of a large JSON file through the row cursor of the .json ending (what the Tables dock and DataTableReader use):
// the first page, a jump to the middle, and the full read. Skipped in normal runs, start it with --no-skip. Does nothing unless
// BENCH879_JSON is set (the number of records, 100000 for the issue). Prints one `BENCH879` line per run and a median line.
namespace TestJsonPagingBench {

// Counts what a cursor delivers; keeps no cells.
class CountingSink : public DataTableRowSink {
public:
	HashMap<StringName, int> columns;
	int64_t rows = 0;
	int64_t cells = 0;
	int64_t number_sum = 0;

	virtual int add_column(const StringName &p_name, Variant::Type p_type) override {
		const int *found = columns.getptr(p_name);
		if (found) {
			return *found;
		}
		const int index = columns.size();
		columns.insert(p_name, index);
		return index;
	}
	virtual void add_row() override { rows++; }
	virtual void set_cell(int p_column, const Variant &p_value) override {
		cells++;
		if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
			number_sum += int64_t(double(p_value));
		}
	}
};

static const char *CATEGORIES[] = { "weapon", "armor", "potion", "tool", "food" };

static void write_file(const String &p_path, int p_records) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	String chunk = "[\n";
	for (int i = 0; i < p_records; i++) {
		chunk += vformat("{\"Id\": %d, \"Name\": \"Item number %d\", \"Price\": %s, \"Stackable\": %s, \"Weight\": %s, \"Count\": %d, \"Category\": \"%s\", \"Level\": %d, \"Description\": \"A longer description text for item %d with some words.\"}%s\n",
				i, i, String::num(i * 0.25 + 1.5), (i % 3) == 0 ? "true" : "false", String::num((i % 97) * 0.125), i % 99, CATEGORIES[i % 5], i % 50, i, i + 1 < p_records ? "," : "");
		if (i % 1000 == 999) {
			file->store_string(chunk);
			chunk = String();
		}
	}
	file->store_string(chunk + "]\n");
}

static double ms_since(uint64_t p_start) {
	return (OS::get_singleton()->get_ticks_usec() - p_start) / 1000.0;
}

static Error read_rows(DataTableRowCursor *p_cursor, DataTableCodecContext &r_context, CountingSink &r_sink, int64_t p_count) {
	for (int64_t i = 0; i < p_count; i++) {
		const Error err = p_cursor->read_row(r_sink, r_context);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

TEST_CASE("[Bench879] Paged load of a large JSON file (only with BENCH879_JSON set)" * doctest::skip()) {
	OS *os = OS::get_singleton();
	const int records = os->get_environment("BENCH879_JSON").to_int();
	if (records <= 0) {
		return;
	}
	const int page = 100;
	const String path = TestUtils::get_temp_path("bench879_paging.json");
	write_file(path, records);
	const DataTableRowCursorOpen open = DataTable::get_row_cursor_opener(path);
	REQUIRE(open != nullptr);

	LocalVector<double> first_samples, middle_samples, full_samples;
	int64_t checksum = 0;
	for (int run = 0; run < 3; run++) {
		DataTableCodecContext context;
		CountingSink first_sink;
		uint64_t start = os->get_ticks_usec();
		DataTableRowCursor *cursor = open(path, context);
		REQUIRE(cursor != nullptr);
		REQUIRE(read_rows(cursor, context, first_sink, page) == OK);
		const double first_ms = ms_since(start);

		CountingSink middle_sink;
		start = os->get_ticks_usec();
		REQUIRE(cursor->seek_row(records / 2, context) == OK);
		REQUIRE(read_rows(cursor, context, middle_sink, page) == OK);
		const double middle_ms = ms_since(start);
		memdelete(cursor);

		CountingSink full_sink;
		start = os->get_ticks_usec();
		cursor = open(path, context);
		REQUIRE(cursor != nullptr);
		while (!cursor->is_eof()) {
			const Error err = cursor->read_row(full_sink, context);
			if (err == ERR_FILE_EOF) {
				break;
			}
			REQUIRE(err == OK);
		}
		const double full_ms = ms_since(start);
		memdelete(cursor);

		CHECK(full_sink.rows == records);
		CHECK(middle_sink.rows == page);
		checksum = full_sink.rows * 1000000 + full_sink.cells + full_sink.number_sum % 1000 + first_sink.cells + middle_sink.cells;
		print_line(vformat("BENCH879 run=%d records=%d first_page_ms=%.1f middle_page_ms=%.1f full_read_ms=%.1f cells=%d", run, records, first_ms, middle_ms, full_ms, full_sink.cells));
		first_samples.push_back(first_ms);
		middle_samples.push_back(middle_ms);
		full_samples.push_back(full_ms);
	}
	first_samples.sort();
	middle_samples.sort();
	full_samples.sort();
	print_line(vformat("BENCH879 median first_page_ms=%.1f middle_page_ms=%.1f full_read_ms=%.1f checksum=%d", first_samples[1], middle_samples[1], full_samples[1], checksum));
	DirAccess::remove_absolute(path);
}

} // namespace TestJsonPagingBench
