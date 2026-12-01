/**************************************************************************/
/*  test_parser_bench.cpp                                                 */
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

TEST_FORCE_LINK(test_parser_bench)

#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/io/record_reader.h"
#include "core/io/xml_reader.h"
#include "core/os/os.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/yaml_records.h"
#endif
#ifdef MODULE_TOML_ENABLED
#include "modules/toml/toml_records.h"
#endif

#ifdef WINDOWS_ENABLED
#include <windows.h>

#include <psapi.h>
#endif

// Parser benchmark of #566 (measures today's readers). Does nothing unless BENCH566_MODE is set; see the work folder of the
// issue for the driver. Modes: G (write the 10-column table), S (scan records), P (parse into a counting sink), L (DataTable load).
namespace TestParserBench {

class CountingSink : public DataTableRowSink {
public:
	int64_t checksum = 0;
	int64_t rows = 0;
	int columns = 0;
	HashMap<StringName, int> names;
	virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override {
		HashMap<StringName, int>::Iterator it = names.find(p_name);
		if (it) {
			return it->value;
		}
		names.insert(p_name, columns);
		return columns++;
	}
	virtual void add_row() override { rows++; }
	virtual void set_cell(int p_column, const Variant &p_value) override { checksum += (int64_t)String(p_value).length() + p_column; }
	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override { checksum += (int64_t)p_length + p_column + (p_length ? p_utf8[0] : 0); }
};

static double peak_mb() {
#ifdef WINDOWS_ENABLED
	PROCESS_MEMORY_COUNTERS counters;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
		return counters.PeakWorkingSetSize / (1024.0 * 1024.0);
	}
#endif
	return 0;
}

static Ref<RecordReader> open_reader(const String &p_format, const String &p_path) {
	if (p_format == "csv") {
		return CSVReader::open(p_path);
	} else if (p_format == "json") {
		return JSONReader::open(p_path);
	} else if (p_format == "ini") {
		return INIReader::open(p_path);
	} else if (p_format == "xml") {
		return XMLReader::open(p_path);
	}
#ifdef MODULE_YAML_ENABLED
	if (p_format == "yaml") {
		return YAMLReader::open(p_path);
	}
#endif
#ifdef MODULE_TOML_ENABLED
	if (p_format == "toml") {
		return TOMLReader::open(p_path);
	}
#endif
	return Ref<RecordReader>();
}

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

TEST_CASE("[Bench566] Parser benchmark (only with BENCH566_MODE set)") {
	OS *os = OS::get_singleton();
	const String mode = os->get_environment("BENCH566_MODE");
	if (mode.is_empty()) {
		return;
	}
	const String format = os->get_environment("BENCH566_FORMAT");
	const String path = os->get_environment("BENCH566_FILE");
	const int rows = os->get_environment("BENCH566_ROWS").is_empty() ? 100000 : os->get_environment("BENCH566_ROWS").to_int();
	if (mode == "G") {
		const Ref<DataTable> table = make_table(rows);
		CHECK(table->save(path) == OK);
		print_line(vformat("BENCH566 gen format=%s rows=%d", format, rows));
		return;
	}
	const double baseline = peak_mb();
	String times;
	int64_t checksum = 0;
	LocalVector<double> samples;
	for (int run = 0; run < 4; run++) {
		const uint64_t start = os->get_ticks_usec();
		if (mode == "S" || mode == "P") {
			Ref<RecordReader> reader = open_reader(format, path);
			REQUIRE(reader.is_valid());
			if (mode == "S") {
				reader->skip_records(INT32_MAX);
				checksum = reader->get_record_index();
			} else {
				CountingSink sink;
				while (reader->read_into(sink) == OK) {
				}
				checksum = sink.checksum + sink.rows;
			}
			CHECK(reader->get_error() == OK);
		} else {
			const Ref<DataTable> table = DataTable::load_table(path);
			REQUIRE(table.is_valid());
			checksum = table->get_row_count() * 1000 + table->get_column_count();
			for (int r = 0; r < table->get_row_count(); r += 997) {
				checksum += String(table->get_cell(r, 1)).length();
			}
		}
		const double ms = (os->get_ticks_usec() - start) / 1000.0;
		if (run > 0) {
			samples.push_back(ms);
		}
		times += vformat(" %.1f", ms);
	}
	samples.sort();
	print_line(vformat("BENCH566 format=%s mode=%s rows=%d median_ms=%.1f runs_ms=[%s ] checksum=%d peak_mb=%.1f baseline_mb=%.1f", format, mode, rows, samples[1], times, checksum, peak_mb(), baseline));
}

} // namespace TestParserBench
