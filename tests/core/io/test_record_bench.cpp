/**************************************************************************/
/*  test_record_bench.cpp                                                 */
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

TEST_FORCE_LINK(test_record_bench)

#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/os/os.h"

// Load benchmark of #597: the full load (TestDataTableFiles::load_table()) per format and row count. Skipped in normal runs, start it with --no-skip. Does nothing unless BENCH597_MODE
// is set. Modes: GEN (write items_<rows>.<format> into BENCH597_DIR), LOAD (median of 5 loads per file, ms).
// BENCH597_FORMATS and BENCH597_ROWS are comma separated lists.
namespace TestRecordBench {

static Ref<DataTable> make_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->set_row_name("Item");
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Price", Variant::FLOAT);
	table->add_column("Stackable", Variant::BOOL);
	table->add_column("Weight", Variant::FLOAT);
	table->add_column("Count", Variant::INT);
	table->add_column("Category", Variant::STRING);
	table->add_column("Rarity", Variant::STRING);
	table->add_column("Level", Variant::INT);
	table->add_column("Description", Variant::STRING);
	static const char *categories[] = { "weapon", "armor", "potion", "tool", "food" };
	static const char *rarities[] = { "common", "uncommon", "rare", "epic" };
	for (int i = 0; i < p_rows; i++) {
		table->add_row(Dictionary{
				{ "Id", i },
				{ "Name", vformat("Item number %d, \"special\"", i) },
				{ "Price", i * 0.25 + 1.5 },
				{ "Stackable", (i % 3) == 0 },
				{ "Weight", (i % 97) * 0.125 },
				{ "Count", i % 99 },
				{ "Category", categories[i % 5] },
				{ "Rarity", rarities[i % 4] },
				{ "Level", i % 50 },
				{ "Description", vformat("A longer description text for item %d with some words.", i) } });
	}
	return table;
}

TEST_CASE("[Bench597] Load benchmark (only with BENCH597_MODE set)" * doctest::skip()) {
	OS *os = OS::get_singleton();
	const String mode = os->get_environment("BENCH597_MODE");
	if (mode.is_empty()) {
		return;
	}
	const String dir = os->get_environment("BENCH597_DIR");
	const Vector<String> formats = (os->get_environment("BENCH597_FORMATS").is_empty() ? String("csv,json,ini,xml,yaml,toml") : os->get_environment("BENCH597_FORMATS")).split(",");
	const Vector<String> rows_list = (os->get_environment("BENCH597_ROWS").is_empty() ? String("10000,100000") : os->get_environment("BENCH597_ROWS")).split(",");
	for (const String &rows_text : rows_list) {
		const int rows = rows_text.to_int();
		Ref<DataTable> source;
		if (mode == "GEN") {
			source = make_table(rows);
		}
		for (const String &format : formats) {
			const String path = vformat("%s/items_%d.%s", dir, rows, format);
			if (mode == "GEN") {
				CHECK(source->save(path) == OK);
				continue;
			}
			LocalVector<double> samples;
			int64_t checksum = 0;
			for (int run = 0; run < 6; run++) {
				const uint64_t start = os->get_ticks_usec();
				const Ref<DataTable> table = TestDataTableFiles::read_table(path);
				REQUIRE(table.is_valid());
				const double ms = (os->get_ticks_usec() - start) / 1000.0;
				if (run > 0) {
					samples.push_back(ms);
				}
				checksum = table->get_row_count() * 1000 + table->get_column_count();
				for (int r = 0; r < table->get_row_count(); r += 997) {
					checksum += String(table->get_cell(r, 1)).length() + int64_t(double(table->get_cell(r, 2)) * 4);
				}
			}
			samples.sort();
			const double mib = double(FileAccess::get_size(path)) / (1024.0 * 1024.0);
			print_line(vformat("BENCH597 format=%s rows=%d size_mib=%.2f median_ms=%.1f min_ms=%.1f checksum=%d", format, rows, mib, samples[samples.size() / 2], samples[0], checksum));
		}
	}
}

} // namespace TestRecordBench
