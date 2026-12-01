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
#include "core/io/file_access.h"
#include "core/io/record_reader.h"
#include "core/io/xml_reader.h"
#include "core/os/os.h"
#include "tests/core/io/bench576.h"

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

// ---- #576: variants A, A+, A++, A+++ and libraries, sizes 1 to 100,000, one process per format and variant ----

// Windowed read of the file (A++ and A+++): chunks of `p_window` bytes, scanned up to the last complete record.
static size_t window_boundary(const String &p_format, const char *d, size_t n) {
	if (p_format == "csv") {
		for (size_t i = n; i > 0; i--) {
			if (d[i - 1] == '\n') {
				return i;
			}
		}
	} else if (p_format == "json") {
		for (size_t i = n; i > 0; i--) {
			if (d[i - 1] == '}') {
				return i;
			}
		}
	} else if (p_format == "ini" || p_format == "toml") {
		for (size_t i = n; i >= 2; i--) {
			if (d[i - 1] == '\n' && d[i - 2] == '\n') {
				return i;
			}
		}
	} else if (p_format == "yaml") {
		for (size_t i = n; i >= 5; i--) {
			if (d[i - 5] == '\n' && d[i - 4] == ' ' && d[i - 3] == ' ' && d[i - 2] == '-' && d[i - 1] == ' ') {
				return i - 4;
			}
		}
	} else {
		for (size_t i = n; i >= 7; i--) {
			if (d[i - 1] == '>' && memcmp(d + i - 7, "</Item>", 7) == 0) {
				return i;
			}
		}
	}
	return 0;
}

template <bool SIMD>
static int run_window(const String &p_format, const String &p_path, size_t p_window, Bench576::ColumnarSink *p_columns, Bench576::NullSink *p_nulls, LocalVector<char> &r_buffer) {
	using namespace Bench576;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return 3;
	}
	DataTableRowSink *s = p_columns != nullptr ? static_cast<DataTableRowSink *>(p_columns) : static_cast<DataTableRowSink *>(p_nulls);
	const size_t total = file->get_length();
	size_t have = 0;
	bool first = true;
	while (true) {
		const size_t want = MIN(p_window, total - file->get_position());
		if (r_buffer.size() < have + want + 16) {
			r_buffer.resize(have + want + 16);
		}
		file->get_buffer((uint8_t *)r_buffer.ptr() + have, want);
		have += want;
		const bool last = file->get_position() >= total;
		size_t use = have;
		if (!last) {
			use = window_boundary(p_format, r_buffer.ptr(), have);
			if (use == 0) {
				continue; // no complete record yet: read more
			}
		}
		if (SIMD && !validate_utf8(r_buffer.ptr(), use)) {
			return 4;
		}
		const char *d = r_buffer.ptr();
		if (p_format == "csv") {
			scan_csv<true>(d, use, s, first);
		} else if (p_format == "json") {
			scan_json<true, SIMD>(d, use, s);
		} else if (p_format == "ini") {
			scan_lines<true, KIND_INI, SIMD>(d, use, s);
		} else if (p_format == "xml") {
			scan_xml<true>(d, use, s, first ? 0 : 1);
		} else if (p_format == "yaml") {
			scan_lines<true, KIND_YAML, SIMD>(d, use, s);
		} else {
			scan_lines<true, KIND_TOML, SIMD>(d, use, s);
		}
		first = false;
		if (last) {
			break;
		}
		memmove(r_buffer.ptr(), r_buffer.ptr() + use, have - use);
		have -= use;
	}
	return 0;
}

static int run_variant(const String &p_format, const String &p_variant, bool p_parse, const String &p_path, LocalVector<char> &r_buffer, int64_t &r_rows, int64_t &r_sum) {
	using namespace Bench576;
	if (p_variant == "Atable") {
		const Ref<DataTable> table = DataTable::load_table(p_path);
		r_rows = table.is_valid() ? table->get_row_count() : -1;
		return table.is_valid() ? 0 : 1;
	}
	ColumnarSink columns;
	NullSink nulls;
	DataTableRowSink *sink = p_parse ? static_cast<DataTableRowSink *>(&nulls) : static_cast<DataTableRowSink *>(&columns);
	if (p_variant == "A") {
		Ref<RecordReader> reader = open_reader(p_format, p_path);
		if (reader.is_null()) {
			return 1;
		}
		while (reader->read_into(*sink) == OK) {
		}
		r_rows = p_parse ? nulls.rows : columns.rows;
		r_sum = p_parse ? nulls.sum : (int64_t)columns.ints[0].size();
		return reader->get_error() == OK ? 0 : 2;
	}
	if (p_variant.begins_with("A++w") || p_variant.begins_with("A+++w")) {
		const bool simd = p_variant.begins_with("A+++w");
		const String w = p_variant.substr(p_variant.find("w") + 1);
		const size_t window = w == "64k" ? 65536 : 1048576;
		const int code = simd ? run_window<true>(p_format, p_path, window, p_parse ? nullptr : &columns, p_parse ? &nulls : nullptr, r_buffer) : run_window<false>(p_format, p_path, window, p_parse ? nullptr : &columns, p_parse ? &nulls : nullptr, r_buffer);
		r_rows = p_parse ? nulls.rows : columns.rows;
		r_sum = p_parse ? nulls.sum : (int64_t)columns.ints[0].size();
		return code;
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return 3;
	}
	const size_t n = file->get_length();
	r_buffer.resize(n + 128);
	file->get_buffer((uint8_t *)r_buffer.ptr(), n);
	memset(r_buffer.ptr() + n, 0, 128);
	char *d = r_buffer.ptr();
	const bool dom_parse_only = p_parse && (p_variant == "yyjson" || p_variant == "pugixml" || p_variant == "rapidyaml" || p_variant == "tomlpp");
	int result = 0;
	if (p_variant == "A+" || p_variant == "A++" || p_variant == "A+++") {
		if (p_variant == "A+++" && !validate_utf8(d, n)) {
			return 4;
		}
		if (p_variant == "A+") {
			if (p_format == "csv") {
				scan_csv<false>(d, n, sink);
			} else if (p_format == "json") {
				scan_json<false>(d, n, sink);
			} else if (p_format == "ini") {
				scan_lines<false, KIND_INI>(d, n, sink);
			} else if (p_format == "xml") {
				scan_xml<false>(d, n, sink);
			} else if (p_format == "yaml") {
				scan_lines<false, KIND_YAML>(d, n, sink);
			} else {
				scan_lines<false, KIND_TOML>(d, n, sink);
			}
		} else if (p_variant == "A++") {
			if (p_format == "csv") {
				scan_csv<true>(d, n, sink);
			} else if (p_format == "json") {
				scan_json<true>(d, n, sink);
			} else if (p_format == "ini") {
				scan_lines<true, KIND_INI>(d, n, sink);
			} else if (p_format == "xml") {
				scan_xml<true>(d, n, sink);
			} else if (p_format == "yaml") {
				scan_lines<true, KIND_YAML>(d, n, sink);
			} else {
				scan_lines<true, KIND_TOML>(d, n, sink);
			}
		} else {
			if (p_format == "csv") {
				scan_csv<true>(d, n, sink);
			} else if (p_format == "json") {
				scan_json<true, true>(d, n, sink);
			} else if (p_format == "ini") {
				scan_lines<true, KIND_INI, true>(d, n, sink);
			} else if (p_format == "xml") {
				scan_xml<true>(d, n, sink);
			} else if (p_format == "yaml") {
				scan_lines<true, KIND_YAML, true>(d, n, sink);
			} else {
				scan_lines<true, KIND_TOML, true>(d, n, sink);
			}
		}
	} else if (p_variant == "yyjson") {
		result = run_yyjson(d, n, sink, dom_parse_only);
	} else if (p_variant == "simdjson") {
		result = run_simdjson(d, n, sink, false);
	} else if (p_variant == "rapidjson") {
		result = run_rapidjson(d, n, sink, false);
	} else if (p_variant == "pugixml") {
		result = run_pugixml(d, n, sink, dom_parse_only);
	} else if (p_variant == "expat") {
		result = run_expat(d, n, sink, false);
	} else if (p_variant == "rapidyaml") {
		result = run_rapidyaml(d, n, sink, dom_parse_only);
	} else if (p_variant == "tomlpp") {
		result = run_tomlpp(d, n, sink, dom_parse_only);
	} else if (p_variant == "inih") {
		result = run_inih(d, n, sink, false);
	} else {
		return 9;
	}
	r_rows = p_parse ? nulls.rows : columns.rows;
	r_sum = p_parse ? nulls.sum : (int64_t)columns.ints[0].size();
	return result;
}

TEST_CASE("[Bench576] Parser benchmark series (only with BENCH576_MODE set)") {
	OS *os = OS::get_singleton();
	const String mode = os->get_environment("BENCH576_MODE");
	if (mode.is_empty()) {
		return;
	}
	const String format = os->get_environment("BENCH576_FORMAT");
	const String variant = os->get_environment("BENCH576_VARIANT");
	const String dir = os->get_environment("BENCH576_DIR");
	Vector<int> sizes_list;
	const String sizes_env = os->get_environment("BENCH576_SIZES");
	for (const String &part : (sizes_env.is_empty() ? String("1,10,100,1000,5000,10000,50000,100000") : sizes_env).split(",")) {
		sizes_list.push_back(part.to_int());
	}
	const int *sizes = sizes_list.ptr();
	const int size_count = sizes_list.size();
	if (mode == "GEN") {
		for (int index = 0; index < size_count; index++) {
			const int rows = sizes[index];
			CHECK(make_table(rows)->save(vformat("%s/items_%d.%s", dir, rows, format)) == OK);
		}
		return;
	}
	const bool parse = mode == "P";
	const double baseline = peak_mb();
	LocalVector<char> buffer;
	for (int index = 0; index < size_count; index++) {
		const int rows = sizes[index];
		const String path = vformat("%s/items_%d.%s", dir, rows, format);
		const int iterations = rows <= 100 ? 1000 : rows == 1000 ? 100
				: rows == 5000									 ? 20
				: rows == 10000									 ? 10
				: rows == 50000									 ? 3
																 : 1;
		LocalVector<double> samples;
		int64_t seen = 0, sum = 0;
		int code = 0;
		for (int run = 0; run < 6; run++) {
			const uint64_t start = os->get_ticks_usec();
			for (int i = 0; i < iterations; i++) {
				code = run_variant(format, variant, parse, path, buffer, seen, sum);
			}
			if (run > 0) {
				samples.push_back((os->get_ticks_usec() - start) / 1000.0 / iterations);
			}
		}
		samples.sort();
		print_line(vformat("BENCH576 format=%s variant=%s mode=%s rows=%d median_ms=%.4f rows_seen=%d code=%d peak_mb=%.1f baseline_mb=%.1f", format, variant, mode, rows, samples[2], seen, code, peak_mb(), baseline));
	}
}

} // namespace TestParserBench
