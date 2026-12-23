/**************************************************************************/
/*  test_data_file_baseline.cpp                                           */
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

TEST_FORCE_LINK(test_data_file_baseline)

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/os/memory.h"
#include "core/os/os.h"
#include "core/variant/variant_parser.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For yaml, toml.

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table.h"
#endif

// Files as 0.3.2 reads and writes them, per format (#879, stage 7): what loading, the kept text and saving give, and the size,
// time and memory of a load. Only public ways are used (ResourceLoader, ResourceSaver, the property `data`), so the cases stay when
// the classes behind INI, CSV, XML, TOML and YAML change.
namespace TestDataFileBaseline {

struct Sample {
	const char *format;
	const char *ending;
	const char *text; // Written by hand, with a comment where the format has one.
	const char *written; // What 0.3.2 wrote for the same data (a game keeps no text).
	const char *data; // The property `data` as var_to_str() without line breaks.
};

static const Sample samples[] = {
	{ "INI", "ini", "; the window\n[video]\nwidth=800\ntitle=\"My Game\"\nvsync=true\n\n[audio]\nvolume=-6.5\n",
			"[video]\nwidth=800\ntitle=\"My Game\"\nvsync=true\n\n[audio]\nvolume=-6.5\n",
			"{\"audio\": {\"volume\": \"-6.5\"},\"video\": {\"title\": \"My Game\",\"vsync\": \"true\",\"width\": \"800\"}}" },
	{ "CSV", "csv", "id,name,note\n1,Ann,\"a, b\"\n007,Bob,\n",
			"id,name,note\n1,Ann,\"a, b\"\n007,Bob,\n",
			"[{\"id\": \"1\",\"name\": \"Ann\",\"note\": \"a, b\"}, {\"id\": \"007\",\"name\": \"Bob\",\"note\": \"\"}]" },
	{ "CSV", "tsv", "id\tname\n1\tAnn\n2\tBob, the second\n",
			"id\tname\n1\tAnn\n2\tBob, the second\n",
			"[{\"id\": \"1\",\"name\": \"Ann\"}, {\"id\": \"2\",\"name\": \"Bob, the second\"}]" },
	{ "XML", "xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- the level -->\n<level name=\"one\">\n\t<spawn x=\"4\"/>\n\t<title>Go &amp; win</title>\n</level>\n",
			"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- the level -->\n<level name=\"one\">\n\t<spawn x=\"4\"/>\n\t<title>Go &amp; win</title>\n</level>\n",
			"{\"attributes\": {\"name\": \"one\"},\"children\": [{\"attributes\": {\"x\": \"4\"},\"children\": [],\"name\": \"spawn\",\"text\": \"\"}, {\"attributes\": {},\"children\": [\"Go & win\"],\"name\": \"title\",\"text\": \"Go & win\"}],\"name\": \"level\",\"text\": \"\"}" },
#ifdef MODULE_TOML_ENABLED
	{ "TOML", "toml", "# the server\ntitle = \"My Game\"\n\n[server]\nport = 8080\nratio = 0.5\nnames = [\"a\", \"b\"]\n\n[[items]]\nid = 1\n\n[[items]]\nid = 2\n",
			"title = \"My Game\"\n\n[server]\nport = 8080\nratio = 0.5\nnames = [\"a\", \"b\"]\n\n[[items]]\nid = 1\n\n[[items]]\nid = 2\n",
			"{\"items\": [{\"id\": 1}, {\"id\": 2}],\"server\": {\"names\": [\"a\", \"b\"],\"port\": 8080,\"ratio\": 0.5},\"title\": \"My Game\"}" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "yaml", "# the server\ntitle: My Game\nserver:\n  port: 8080\n  ratio: 0.5\n  names: [a, b]\nitems:\n  - id: 1\n  - id: 2\n",
			"title: My Game\nserver:\n  port: 8080\n  ratio: 0.5\n  names:\n    - a\n    - b\nitems:\n  - id: 1\n  - id: 2\n",
			"{\"items\": [{\"id\": 1}, {\"id\": 2}],\"server\": {\"names\": [\"a\", \"b\"],\"port\": 8080,\"ratio\": 0.5},\"title\": \"My Game\"}" },
	{ "YAML", "yml", "- 1\n- two\n",
			"- 1\n- two\n",
			"[1, \"two\"]" },
#endif
};

static void write_bytes(const String &p_path, const String &p_text) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

static String one_line(const Variant &p_value) {
	String text;
	VariantWriter::write_to_string(p_value, text);
	return text.replace("\n", "");
}

// The editor keeps the text of a data file; the games do not.
class EditorHint {
	const bool before = Engine::get_singleton()->is_editor_hint();

public:
	EditorHint() {
#ifdef TOOLS_ENABLED // Else the hint stays false.
		Engine::get_singleton()->set_editor_hint(true);
#endif // TOOLS_ENABLED
	}
	~EditorHint() { Engine::get_singleton()->set_editor_hint(before); }
};

static String save_in_editor(const Sample &p_sample, const String &p_text) {
	const String path = TestUtils::get_temp_path("baseline." + String(p_sample.ending));
	write_bytes(path, p_text);
	const String target = TestUtils::get_temp_path("baseline_saved." + String(p_sample.ending));
	{
		const EditorHint hint;
		const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		CHECK(file.is_valid());
		if (file.is_valid()) {
			CHECK(ResourceSaver::save(file, target) == OK);
		}
	}
	const String saved = FileAccess::get_file_as_string(target);
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(target);
	return saved;
}

TEST_CASE("[DataFileBaseline] Every data file loads as its class, with its values") {
	for (const Sample &sample : samples) {
		if (!ClassDB::class_exists(sample.format)) {
			continue; // The module is off.
		}
		CAPTURE(sample.ending);
		for (const char *text : { sample.text, sample.written }) {
			const String path = TestUtils::get_temp_path("baseline." + String(sample.ending));
			write_bytes(path, text);
			const Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
			DirAccess::remove_absolute(path);
			REQUIRE(file.is_valid());
			CHECK(file->get_class() == sample.format);
			CHECK(one_line(file->get("data")) == sample.data);
		}
	}
}

// Before the new classes (#879) a byte order mark is lost on saving, and a game writes the text again from `data`.
TEST_CASE("[DataFileBaseline] The editor saves a loaded file byte by byte, with both line breaks") {
	for (const Sample &sample : samples) {
		if (!ClassDB::class_exists(sample.format)) {
			continue;
		}
		CAPTURE(sample.ending);
		const String text = sample.text;
		CHECK(save_in_editor(sample, text) == text);
		CHECK(save_in_editor(sample, text.replace("\n", "\r\n")) == text.replace("\n", "\r\n"));
	}
}

static String make_text(const String &p_format, int64_t p_bytes) {
	PackedStringArray chunks;
	int64_t size = 0;
	if (p_format == "CSV") {
		chunks.push_back("id,name,hp,speed,note\n");
	} else if (p_format == "XML") {
		chunks.push_back("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<items>\n");
	}
	for (int i = 0; size < p_bytes; i++) {
		String record;
		if (p_format == "CSV") {
			record = vformat("%d,Item number %d,%d,%d.5,Some words about the item %d\n", i, i, i % 100, i % 10, i);
		} else if (p_format == "INI") {
			record = vformat("[item_%d]\nid=%d\nname=\"Item number %d\"\nhp=%d\nspeed=%d.5\n\n", i, i, i, i % 100, i % 10);
		} else if (p_format == "XML") {
			record = vformat("\t<item id=\"%d\" hp=\"%d\">\n\t\t<name>Item number %d</name>\n\t\t<speed>%d.5</speed>\n\t</item>\n", i, i % 100, i, i % 10);
		} else if (p_format == "TOML") {
			record = vformat("[[items]]\nid = %d\nname = \"Item number %d\"\nhp = %d\nspeed = %d.5\n\n", i, i, i % 100, i % 10);
		} else {
			record = vformat("- id: %d\n  name: Item number %d\n  hp: %d\n  speed: %d.5\n", i, i, i % 100, i % 10);
		}
		size += record.length();
		chunks.push_back(record);
	}
	if (p_format == "XML") {
		chunks.push_back("</items>\n");
	}
	return String().join(chunks);
}

static int64_t mark_read_only(Variant &p_value) {
	int64_t count = 0;
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_value;
		for (const KeyValue<Variant, Variant> &entry : dictionary) {
			Variant value = entry.value;
			count += mark_read_only(value);
		}
		dictionary.make_read_only();
		return count + 1;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array array = p_value;
		for (int i = 0; i < array.size(); i++) {
			Variant value = array[i];
			count += mark_read_only(value);
		}
		array.make_read_only();
		return count + 1;
	}
	return 0;
}

static double ms_since(uint64_t p_start) {
	return (OS::get_singleton()->get_ticks_usec() - p_start) / 1000.0;
}

// One format and size per process, so the peak is the one of this load: BENCH879_DATA=<class>:<bytes>, with --no-skip.
TEST_CASE("[Bench879] Load of one data file (only with BENCH879_DATA set)" * doctest::skip()) {
	const String setting = OS::get_singleton()->get_environment("BENCH879_DATA");
	if (setting.is_empty()) {
		return;
	}
	const String format = setting.get_slicec(':', 0);
	const int64_t bytes = setting.get_slicec(':', 1).to_int();
	REQUIRE(ClassDB::class_exists(format));
	const String path = TestUtils::get_temp_path("bench879." + format.to_lower());
	write_bytes(path, make_text(format, bytes));

	const uint64_t before_empty = Memory::get_mem_usage();
	Object *empty = ClassDB::instantiate(format);
	const uint64_t empty_size = Memory::get_mem_usage() - before_empty;
	memdelete(empty);

	const uint64_t before = Memory::get_mem_usage();
	Ref<Resource> file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(file.is_valid());
	const int64_t after = int64_t(Memory::get_mem_usage()) - int64_t(before);
	const int64_t peak = int64_t(Memory::get_mem_max_usage()) - int64_t(before);

	LocalVector<double> times;
	for (int run = 0; run < 5; run++) {
		file.unref();
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		times.push_back(ms_since(start));
	}
	times.sort();

	Variant data = file->get("data");
	const uint64_t mark_memory = Memory::get_mem_usage();
	uint64_t start = OS::get_singleton()->get_ticks_usec();
	const int64_t containers = mark_read_only(data);
	const double mark_ms = ms_since(start);
	const int64_t mark_bytes = int64_t(Memory::get_mem_usage()) - int64_t(mark_memory);

	const Vector<uint8_t> raw = FileAccess::get_file_as_bytes(path);
	start = OS::get_singleton()->get_ticks_usec();
	const String decoded = String::utf8((const char *)raw.ptr(), raw.size());
	const double decode_ms = ms_since(start);
	print_line(vformat("BENCH879 %s file=%d empty=%d load_ms=%.2f (%.2f..%.2f) memory=%d peak=%d containers=%d mark_ms=%.2f mark_bytes=%d decode_ms=%.2f text_bytes=%d", format, raw.size(), empty_size, times[2], times[0], times[4], after, peak, containers, mark_ms, mark_bytes, decode_ms, int64_t(decoded.length()) * 4));
	DirAccess::remove_absolute(path);

#ifdef TOOLS_ENABLED
	// One cell edit of the Tables dock, from the cell to the new text of the file.
	if (OS::get_singleton()->get_environment("BENCH879_EDIT").to_int() > 0) {
		file.unref();
		const EditorHint hint;
		write_bytes(path, make_text(format, bytes));
		file = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DirAccess::remove_absolute(path);
		const Vector<FileDataTable::Location> locations = FileDataTable::find(file);
		REQUIRE(locations.size() > 0);
		const Ref<FileDataTable> table = FileDataTable::create(file, locations[0]);
		REQUIRE(table.is_valid());
		LocalVector<double> edits;
		for (int run = 0; run < 5; run++) {
			start = OS::get_singleton()->get_ticks_usec();
			table->get_table()->set_cell(1, 1, 1000 + run); // A text or a number column.
			table->flush();
			edits.push_back(ms_since(start));
		}
		edits.sort();
		print_line(vformat("BENCH879 %s edit file=%d rows=%d edit_ms=%.2f (%.2f..%.2f)", format, bytes, table->get_row_count(), edits[2], edits[0], edits[4]));
	}
#endif
}

} // namespace TestDataFileBaseline
