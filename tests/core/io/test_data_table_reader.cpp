/**************************************************************************/
/*  test_data_table_reader.cpp                                            */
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

TEST_FORCE_LINK(test_data_table_reader)

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_reader.h"
#include "core/io/data_table_view.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, json.

namespace TestDataTableReader {

// Removes its temp file at the end of the scope, also when a REQUIRE fails.
struct TempFile {
	String path;
	explicit TempFile(const String &p_name) :
			path(TestUtils::get_temp_path(p_name)) {}
	~TempFile() {
		if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
	}
};

static int live_cursors() {
	return DataTableRowCursor::live_count.get();
}

[[maybe_unused]] static String write_file(const String &p_name, const PackedByteArray &p_bytes) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
	return path;
}

// Writes the rows of a table as a JSON list of records; an absent cell has no entry.
[[maybe_unused]] static void write_json(const String &p_path, const Array &p_records) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(JSON::stringify(p_records, "", false));
}

[[maybe_unused]] static Ref<DataTable> make_numbers(int p_count) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	table->add_column("text", Variant::STRING);
	for (int i = 0; i < p_count; i++) {
		table->add_row(i % 7 == 0 ? Dictionary{ { "n", i } } : Dictionary{ { "n", i }, { "text", itos(i) } });
	}
	return table;
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableReader] JSON rows stream, seek back and forward") {
	const TempFile temp("numbers.json");
	const String path = temp.path;
	write_json(path, make_numbers(3000)->get_rows());
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->is_open());
	CHECK(reader->get_row_count() == -1); // Known at the end.
	CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
	CHECK(reader->read_row() == Dictionary{ { "n", 1 }, { "text", "1" } });
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	REQUIRE(columns.size() == 2);
	CHECK(Ref<DataLayoutColumn>(columns[0])->get_name() == StringName("n"));
	CHECK(reader->read_rows(Ref<DataTable>(memnew(DataTable)), 3) == OK);
	CHECK(reader->get_row_index() == 5);
	CHECK(reader->seek_row(2500) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 2500 }, { "text", "2500" } });
	CHECK(reader->seek_row(1) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 1 }, { "text", "1" } });
	CHECK(reader->seek_row(2999) == OK);
	CHECK_FALSE(reader->is_eof());
	CHECK(reader->read_row() == Dictionary{ { "n", 2999 }, { "text", "2999" } });
	CHECK(reader->is_eof());
	CHECK(reader->get_row_count() == 3000);
	CHECK(reader->read_row().is_empty());
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(3001) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->is_open());
	CHECK(reader->get_row_index() == 3000);
	CHECK(live_cursors() == 1);
	reader->close();
	CHECK_FALSE(reader->is_open());
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[DataTableReader] Freed mid-file and a bad file release the file") {
	const TempFile temp("mid.json");
	const String path = temp.path;
	write_json(path, make_numbers(10)->get_rows());
	{
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK_FALSE(reader->read_row().is_empty());
		CHECK(live_cursors() == 1);
	}
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);

	const String bad = write_file("bad.json", String("NOPE").to_utf8_buffer());
	Ref<DataTableReader> reader;
	reader.instantiate();
	ERR_PRINT_OFF;
	CHECK(reader->open(bad) == ERR_CANT_OPEN);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(reader->is_eof());
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(bad) == OK);
}

TEST_CASE("[DataTableReader] A read error closes the reader") {
	const PackedByteArray bytes = JSON::stringify(make_numbers(10)->get_rows(), "", false).to_utf8_buffer();
	const String path = write_file("truncated.json", bytes.slice(0, bytes.size() - 2)); // The last row has no end.
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	Ref<DataTable> rows;
	rows.instantiate();
	ERR_PRINT_OFF;
	CHECK(reader->read_rows(rows, 20) != OK);
	ERR_PRINT_ON;
	CHECK(rows->get_row_count() == 9);
	CHECK_FALSE(reader->is_open());
	CHECK(live_cursors() == 0);

	// A seek that cannot read the file up to the row closes the reader.
	REQUIRE(reader->open(path) == OK);
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(10) == ERR_PARSE_ERROR);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);
}
#endif // MODULE_JSON_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[DataTableReader] CSV streams through the row cursor of its module, typed by a layout") {
	const PackedByteArray text = String("Id,Name\n1,Sword\n2,7\n").to_utf8_buffer();
	const TempFile temp("reader.csv");
	const String path = write_file("reader.csv", text);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == -1);
	CHECK(reader->read_row() == Dictionary{ { "Id", 1 }, { "Name", "Sword" } });
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 }, { "Name", 7 } });
	CHECK(reader->is_eof());

	Ref<DataLayout> schema;
	schema.instantiate();
	Ref<DataLayoutColumn> name;
	name.instantiate();
	name->set_name("Name");
	name->set_value_type(Variant::STRING);
	schema->set_columns(TypedArray<DataLayoutColumn>{ name });
	REQUIRE(reader->open(path, schema) == OK);
	CHECK(reader->seek_row(1) == OK);
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 }, { "Name", "7" } });

	// After the end: the reader stays at its row.
	REQUIRE(reader->open(path) == OK);
	CHECK_FALSE(reader->read_row().is_empty());
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(5) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->is_open());
	CHECK(reader->get_row_index() == 1);
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 }, { "Name", 7 } });
	CHECK(live_cursors() == 1);
	reader.unref();
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableReader] Other formats are read once, read_object() sets properties") {
	const TempFile temp("reader.json");
	const String path = temp.path;
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[{\"name\": \"Hp\", \"Count\": 3}]\n");
	}
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == -1); // JSON streams (#537): the count is known at the end.
	Ref<DataLayoutColumn> target;
	target.instantiate();
	CHECK(reader->read_object(target.ptr()) == OK);
	CHECK(target->get_name() == StringName("Hp"));
	CHECK(reader->read_object(target.ptr()) == ERR_FILE_EOF);
	CHECK(live_cursors() == 1);
	reader->close();
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);
}
#endif // MODULE_JSON_ENABLED

// A codec whose cursor cannot seek: the reader opens it again and skips forward.
class CountingCursor : public DataTableRowCursor {
	int64_t row = 0;

public:
	virtual int get_column_count() const override { return 1; }
	virtual StringName get_column_name(int p_column) const override { return "n"; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::INT; }
	virtual int64_t get_row_count() const override { return 5; }
	virtual bool is_eof() const override { return row >= 5; }
	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		r_sink.add_row();
		r_sink.set_cell(0, row++);
		return OK;
	}
	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override { return ERR_UNAVAILABLE; }
};

static DataTableRowCursor *open_counting_cursor(const String &p_path, DataTableCodecContext &r_context) {
	CountingCursor *cursor = memnew(CountingCursor);
	if (p_path.contains("bad")) {
		memdelete(cursor);
		r_context.error = "bad file";
		return nullptr;
	}
	return cursor;
}

TEST_CASE("[DataTableReader] The reader owns its cursor; a cursor that cannot seek is opened again") {
	DataTable::register_row_cursor("counting", &open_counting_cursor);

	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open("user://rows.counting") == OK);
	CHECK(live_cursors() == 1);
	CHECK(reader->read_rows(Ref<DataTable>(memnew(DataTable)), 3) == OK);
	CHECK(reader->seek_row(1) == OK);
	CHECK(live_cursors() == 1);
	CHECK(reader->get_row_index() == 1);
	CHECK(reader->read_row() == Dictionary{ { "n", 1 } });
	CHECK(reader->seek_row(4) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 4 } });
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(6) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->is_open());
	CHECK(reader->get_row_index() == 5);
	REQUIRE(reader->open("user://again.counting") == OK);
	CHECK(live_cursors() == 1);
	reader->close();
	CHECK(live_cursors() == 0);
	ERR_PRINT_OFF;
	CHECK(reader->open("user://bad.counting") == ERR_CANT_OPEN);
	ERR_PRINT_ON;
	CHECK(live_cursors() == 0);
	REQUIRE(reader->open("user://rows.counting") == OK);
	reader.unref();
	CHECK(live_cursors() == 0);

	DataTable::unregister_row_cursor("counting");
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableReader] A streamed file: seeking after the end keeps the row") {
	const TempFile temp("streamed.json");
	const String path = temp.path;
	write_json(path, make_numbers(5)->get_rows());
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == -1);
	CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(100) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(reader->is_open());
	CHECK(reader->get_row_index() == 1);
	CHECK(reader->read_row() == Dictionary{ { "n", 1 }, { "text", "1" } });
	CHECK(reader->seek_row(4) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 4 }, { "text", "4" } });
	CHECK(reader->is_eof());
	reader.unref();
	CHECK(live_cursors() == 0);
}

TEST_CASE("[DataTableReader] read_row_cells() reuses its buffers") {
	const TempFile temp("cells.json");
	write_json(temp.path, Array{ Dictionary{ { "n", 0 }, { "text", "0" } }, Dictionary{ { "n", 1 } } });
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(temp.path) == OK);
	const LocalVector<Variant> *cells = nullptr;
	const LocalVector<uint8_t> *present = nullptr;
	REQUIRE(reader->read_row_cells(cells, present) == OK);
	const LocalVector<Variant> *first = cells;
	CHECK(present->size() == cells->size());
	CHECK((*present)[0] == 1);
	CHECK((*cells)[0] == Variant(0));
	CHECK((*cells)[1] == Variant("0"));
	CHECK((*present)[1] == 1);
	REQUIRE(reader->read_row_cells(cells, present) == OK);
	CHECK(cells == first);
	CHECK((*cells)[0] == Variant(1));
	CHECK((*present)[1] == 0); // Row 1 has no text.
}

static Vector<String> flyweight_names;
static Vector<bool> flyweight_required;
static Vector<String> flyweight_texts;
static Object *flyweight_object = nullptr;
static int flyweight_stop_after = -1;
static bool flyweight_same = true;

static bool record_flyweight(Object *p_target) {
	flyweight_same = flyweight_same && (flyweight_object == nullptr || flyweight_object == p_target);
	flyweight_object = p_target;
	flyweight_names.push_back(String(p_target->get("name")));
	flyweight_required.push_back(bool(p_target->get("required")));
	flyweight_texts.push_back(String(p_target->get("description")));
	return flyweight_stop_after >= 0 && flyweight_names.size() >= flyweight_stop_after;
}

// The object that read_each_into() fills in the tests below.
class FlyweightRecord : public RefCounted {
	GDCLASS(FlyweightRecord, RefCounted);

	String record_name;
	bool required = false;
	String description;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_name", "name"), &FlyweightRecord::set_record_name);
		ClassDB::bind_method(D_METHOD("get_name"), &FlyweightRecord::get_record_name);
		ClassDB::bind_method(D_METHOD("set_required", "required"), &FlyweightRecord::set_required);
		ClassDB::bind_method(D_METHOD("is_required"), &FlyweightRecord::is_required);
		ClassDB::bind_method(D_METHOD("set_description", "description"), &FlyweightRecord::set_description);
		ClassDB::bind_method(D_METHOD("get_description"), &FlyweightRecord::get_description);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "set_name", "get_name");
		ADD_PROPERTY(PropertyInfo(Variant::BOOL, "required"), "set_required", "is_required");
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "description"), "set_description", "get_description");
	}

public:
	void set_record_name(const String &p_name) { record_name = p_name; }
	String get_record_name() const { return record_name; }
	void set_required(bool p_required) { required = p_required; }
	bool is_required() const { return required; }
	void set_description(const String &p_description) { description = p_description; }
	String get_description() const { return description; }
};

TEST_CASE("[DataTableReader] read_each_into() reuses one object") {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(FlyweightRecord);
	}
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_column("required", Variant::BOOL);
	table->add_column("description", Variant::STRING);
	table->add_row(Dictionary{ { "name", "Hp" }, { "required", true }, { "description", "Health" } });
	table->add_row(Dictionary{ { "name", "Mp" }, { "required", false } });
	table->add_row(Dictionary{ { "name", "Xp" }, { "required", true }, { "description", "Experience" } });
	const TempFile temp("flyweight.json");
	write_json(temp.path, table->get_rows());
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(temp.path, table->get_layout()) == OK);
	Ref<FlyweightRecord> target;
	target.instantiate();
	flyweight_names.clear();
	flyweight_required.clear();
	flyweight_texts.clear();
	flyweight_object = nullptr;
	flyweight_same = true;
	flyweight_stop_after = -1;
	CHECK(reader->read_each_into(target.ptr(), callable_mp_static(&record_flyweight)) == 3);
	CHECK(flyweight_same);
	CHECK(flyweight_object == target.ptr());
	REQUIRE(flyweight_names.size() == 3);
	CHECK(flyweight_names[0] == "Hp");
	CHECK(flyweight_names[2] == "Xp");
	CHECK(flyweight_required[0]);
	CHECK_FALSE(flyweight_required[1]);
	CHECK(flyweight_texts[0] == "Health");
	CHECK(flyweight_texts[2] == "Experience");
	// The absent description of row 1 is the value before the first row, not the one of row 0.
	CHECK(flyweight_texts[1] == "");
	CHECK(reader->is_eof());

	// A count, and the callback stopping.
	REQUIRE(reader->open(temp.path, table->get_layout()) == OK);
	flyweight_names.clear();
	CHECK(reader->read_each_into(target.ptr(), callable_mp_static(&record_flyweight), 2) == 2);
	CHECK(flyweight_names.size() == 2);
	CHECK_FALSE(reader->is_eof());
	REQUIRE(reader->open(temp.path, table->get_layout()) == OK);
	flyweight_names.clear();
	flyweight_stop_after = 1;
	CHECK(reader->read_each_into(target.ptr(), callable_mp_static(&record_flyweight)) == 1);
	CHECK(reader->get_row_index() == 1);
	flyweight_stop_after = -1;
}

#ifdef DEBUG_ENABLED
static bool callback_without_argument() {
	return false;
}
#endif // DEBUG_ENABLED

TEST_CASE("[DataTableReader] read_each_into() reports a callback that cannot be called") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_row(Dictionary{ { "name", "Hp" } });
	table->add_row(Dictionary{ { "name", "Mp" } });
	const TempFile temp("flyweight_error.json");
	write_json(temp.path, table->get_rows());
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(temp.path, table->get_layout()) == OK);
	Ref<DataLayoutColumn> target;
	target.instantiate();
#ifdef DEBUG_ENABLED
	// I can run this only in debug builds: a release build does not check the argument count of a callable_mp.
	ERR_PRINT_OFF;
	CHECK(reader->read_each_into(target.ptr(), callable_mp_static(&callback_without_argument)) == 1);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_eof());
#endif // DEBUG_ENABLED
}

TEST_CASE("[DataTableReader] read_columns() reads typed pages with absent bitmaps") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	table->add_column("f", Variant::FLOAT);
	table->add_column("b", Variant::BOOL);
	table->add_column("text", Variant::STRING);
	table->add_column("tag", Variant::STRING_NAME);
	for (int i = 0; i < 100; i++) {
		Dictionary row = { { "n", i }, { "f", i * 0.5 }, { "b", i % 2 == 0 }, { "tag", StringName("t" + itos(i)) } };
		if (i % 7 != 0) {
			row["text"] = itos(i);
		}
		table->add_row(row);
	}
	Array records;
	for (int row = 0; row < table->get_row_count(); row++) {
		Dictionary record = table->get_row(row);
		record["tag"] = String(record["tag"]);
		records.push_back(record);
	}
	const TempFile temp("columns.json");
	write_json(temp.path, records);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(temp.path, table->get_layout()) == OK);
	const Array first = reader->read_columns(64);
	REQUIRE(first.size() == 5);
	// A streamed file (JSON) lists a column when its first row has it: look the columns up by name.
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	int text_column = -1;
	int tag_column = -1;
	for (int i = 0; i < columns.size(); i++) {
		const StringName name = Ref<DataLayoutColumn>(columns[i])->get_name();
		text_column = name == StringName("text") ? i : text_column;
		tag_column = name == StringName("tag") ? i : tag_column;
	}
	REQUIRE(text_column >= 0);
	REQUIRE(tag_column >= 0);
	CHECK(first[0].get_type() == Variant::PACKED_INT64_ARRAY);
	CHECK(first[1].get_type() == Variant::PACKED_FLOAT64_ARRAY);
	CHECK(first[2].get_type() == Variant::PACKED_BYTE_ARRAY);
	CHECK(first[text_column].get_type() == Variant::PACKED_STRING_ARRAY);
	CHECK(first[tag_column].get_type() == Variant::ARRAY);
	const PackedInt64Array numbers = first[0];
	const PackedFloat64Array floats = first[1];
	const PackedByteArray flags = first[2];
	const PackedStringArray texts = first[text_column];
	const Array tags = first[tag_column];
	REQUIRE(numbers.size() == 64);
	CHECK(numbers[63] == 63);
	CHECK(floats[3] == 1.5);
	CHECK(flags[1] == 0);
	CHECK(flags[2] == 1);
	CHECK(texts[1] == "1");
	CHECK(tags[5] == Variant(StringName("t5")));
	CHECK(reader->get_absent_cells(0).is_empty());
	const PackedInt64Array absent = reader->get_absent_cells(text_column);
	REQUIRE(absent.size() == 1);
	CHECK((absent[0] & 1) == 1); // Row 0.
	CHECK(((absent[0] >> 7) & 1) == 1);
	CHECK(((absent[0] >> 1) & 1) == 0);
	CHECK(texts[0] == "");
	// The next page has the rest, then nothing.
	const Array second = reader->read_columns(64);
	const PackedInt64Array rest = second[0];
	CHECK(rest.size() == 36);
	CHECK(rest[0] == 64);
	CHECK(reader->is_eof());
	const Array none = reader->read_columns(10);
	CHECK(none.is_empty());
}
#endif // MODULE_JSON_ENABLED

TEST_CASE("[DataTable] set_column_values() and get_absent_cells() round-trip typed columns") {
	Ref<DataTable> source;
	source.instantiate();
	source->add_column("n", Variant::INT);
	source->add_column("f", Variant::FLOAT);
	source->add_column("b", Variant::BOOL);
	source->add_column("text", Variant::STRING);
	source->add_column("tag", Variant::STRING_NAME);
	source->add_column("any", Variant::NIL);
	for (int i = 0; i < 70; i++) {
		Dictionary row = { { "n", i }, { "f", i * 0.25 }, { "b", i % 3 == 0 }, { "tag", StringName("t" + itos(i)) }, { "any", i } };
		if (i != 5 && i != 66) {
			row["text"] = itos(i);
		}
		source->add_row(row);
	}
	CHECK(source->get_absent_cells(0).is_empty());
	const PackedInt64Array absent = source->get_absent_cells(3);
	REQUIRE(absent.size() == 2);
	CHECK(absent[0] == (int64_t(1) << 5));
	CHECK(absent[1] == (int64_t(1) << 2));

	Ref<DataTable> copy;
	copy.instantiate();
	for (int column = 0; column < source->get_column_count(); column++) {
		copy->add_column(source->get_column_name(column), source->get_column_type(column));
	}
	for (int column = 0; column < source->get_column_count(); column++) {
		CHECK(copy->set_column_values(column, source->get_column_values(column), source->get_absent_cells(column)) == OK);
	}
	REQUIRE(copy->get_row_count() == 70);
	for (int row = 0; row < 70; row++) {
		CHECK(copy->get_row(row) == source->get_row(row));
	}
	CHECK_FALSE(copy->has_cell(5, 3));
	CHECK(copy->has_cell(6, 3));
	CHECK(copy->get_absent_cells(3) == absent);

	// Replacing clears the old absent cells; wrong types and sizes are errors.
	CHECK(copy->set_column_values(3, source->get_column_values(3)) == OK);
	CHECK(copy->has_cell(5, 3));
	ERR_PRINT_OFF;
	CHECK(copy->set_column_values(0, PackedFloat64Array()) == ERR_INVALID_PARAMETER);
	CHECK(copy->set_column_values(0, PackedInt64Array({ 1, 2 })) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(copy->set_column_values(1, source->get_column_values(1), PackedInt64Array({ 0 })) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	CHECK(copy->get_row_count() == 70);
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[DataTableReader] Typed cells of a file give the same table as cells read one by one") {
	const TempFile temp("typed_cells.json");
	const Array rows = {
		Dictionary{ { "i", 1 }, { "f", 1.5 }, { "b", true }, { "s", String::utf8("Gr\xC3\xB6\xC3\x9Fi") }, { "n", "name" }, { "v", Array{ 1, 2 } }, { "any", 7 } },
		Dictionary(),
		Dictionary{ { "s", "" }, { "any", "text" } },
		Dictionary{ { "i", -3 }, { "f", 0.5 }, { "b", false }, { "n", "" }, { "v", Array() }, { "any", Array{ 1, "x" } } },
	};
	write_json(temp.path, rows);
	const Ref<DataLayout> layout = TestDataTableFiles::layout_from_types(Dictionary{ { "i", Variant::FLOAT }, { "f", Variant::STRING }, { "s", Variant::INT }, { "n", Variant::STRING }, { "any", Variant::INT } });
	for (const int step : { 1, 3, 10 }) {
		const Ref<DataTable> back = TestDataTableFiles::read_table_both_ways(temp.path, step);
		if (step >= rows.size()) {
			CHECK(back->get_rows() == rows); // In smaller steps the mixed column becomes text before its Array comes.
		}
		const Ref<DataTable> typed = TestDataTableFiles::read_table_both_ways(temp.path, step, layout);
		CHECK(typed->get_row_count() == 4);
	}
}
#endif // MODULE_JSON_ENABLED

// Two columns of one name.
class TwiceCursor : public DataTableRowCursor {
	int row = 0;

public:
	virtual int get_column_count() const override { return 2; }
	virtual StringName get_column_name(int p_column) const override { return "ab"; }
	virtual Variant::Type get_column_type(int p_column) const override { return Variant::INT; }
	virtual int64_t get_row_count() const override { return 2; }
	virtual bool is_eof() const override { return row >= 2; }
	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		r_sink.add_row();
		r_sink.set_int(0, row == 0 ? 1 : 5);
		if (row == 0) {
			r_sink.set_int(1, 2);
		}
		row++;
		return OK;
	}
	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override { return ERR_UNAVAILABLE; }
};

static DataTableRowCursor *open_twice_cursor(const String &p_path, DataTableCodecContext &r_context) {
	return memnew(TwiceCursor);
}

TEST_CASE("[DataTableReader] A column name twice in a file: both columns go into one, the last cell wins") {
	DataTable::register_row_cursor("twice", &open_twice_cursor);
	const Ref<DataTable> back = TestDataTableFiles::read_table_both_ways("user://rows.twice", 10);
	DataTable::unregister_row_cursor("twice");
	REQUIRE(back->get_row_count() == 2);
	CHECK(back->get_column_count() == 1);
	CHECK(back->get_cell(0, 0) == Variant(2));
	CHECK(back->get_cell(1, 0) == Variant(5));
	back->add_row();
	CHECK_FALSE(back->has_cell(2, 0));
}

// Collects the printed error messages.
struct PrintedErrors {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void _add(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<PrintedErrors *>(p_self)->messages.push_back(String::utf8(p_message));
	}

	PrintedErrors() {
		handler.errfunc = _add;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~PrintedErrors() { remove_error_handler(&handler); }
};

TEST_CASE("[DataTable][Resource] An old .gdtable file gives an error that names the page with the conversion (#915)") {
	const TempFile temp("old.gdtable");
	REQUIRE(write_file("old.gdtable", PackedByteArray({ 'G', 'D', 'T', 'B', 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 })) == temp.path);
	const String page = "Migrate-From-0.3.3-To-0.4.0";
	PrintedErrors errors;
	ERR_PRINT_OFF;
	for (const char *type : { "", "DataTable" }) {
		CAPTURE(type);
		errors.messages.clear();
		Error err = OK;
		CHECK(ResourceLoader::load(temp.path, type, ResourceFormatLoader::CACHE_MODE_IGNORE, &err).is_null());
		CHECK(err == ERR_FILE_UNRECOGNIZED);
		REQUIRE(errors.messages.size() > 0);
		CHECK(errors.messages[0].contains(page));
	}

	errors.messages.clear();
	Ref<DataTableReader> reader;
	reader.instantiate();
	CHECK(reader->open(temp.path) == ERR_CANT_OPEN);
	REQUIRE(errors.messages.size() == 1);
	CHECK(errors.messages[0].contains(page));

	errors.messages.clear();
	Ref<DataTableView> view;
	view.instantiate();
	CHECK(view->open(temp.path) == ERR_FILE_UNRECOGNIZED);
	REQUIRE(errors.messages.size() == 1);
	CHECK(errors.messages[0].contains(page));
	ERR_PRINT_ON;
}

} // namespace TestDataTableReader
