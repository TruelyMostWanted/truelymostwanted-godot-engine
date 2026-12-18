/**************************************************************************/
/*  test_data_table_binary.cpp                                            */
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

TEST_FORCE_LINK(test_data_table_binary)

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, json.

namespace TestDataTableBinary {

// Typed columns, a nested column, an absent cell, an int beyond 32 bits and a float beyond 32 bits.
static Ref<DataTable> make_items() {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name("Items");
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_column("Price", Variant::FLOAT);
	table->add_column("Stackable", Variant::BOOL);
	table->add_column("Tags", Variant::ARRAY);
	table->add_column("Big", Variant::INT);
	table->add_column("Exact", Variant::FLOAT);
	table->add_row(Dictionary{ { "Id", 1 }, { "Name", String::utf8("Sw\xC3\xB6rd") }, { "Price", 12.5 }, { "Stackable", false }, { "Tags", Array{ "weapon" } }, { "Big", int64_t(1) << 40 }, { "Exact", 0.1 } });
	table->add_row(Dictionary{ { "Id", 2 }, { "Name", "Potion" }, { "Price", 2.25 }, { "Stackable", true }, { "Tags", Array{ "consumable", "red" } }, { "Big", -5 }, { "Exact", 1.0 / 3.0 } });
	table->add_row(Dictionary{ { "Id", 3 }, { "Name", "" }, { "Stackable", false }, { "Tags", Array() }, { "Big", 0 }, { "Exact", 2.0 } });
	return table;
}

static void check_same(const Ref<DataTable> &p_table, const Ref<DataTable> &p_expected) {
	REQUIRE(p_table.is_valid());
	REQUIRE(p_table->get_column_count() == p_expected->get_column_count());
	REQUIRE(p_table->get_row_count() == p_expected->get_row_count());
	CHECK(p_table->get_table_name() == p_expected->get_table_name());
	for (int column = 0; column < p_expected->get_column_count(); column++) {
		CHECK(p_table->get_column_name(column) == p_expected->get_column_name(column));
		CHECK(p_table->get_column_type(column) == p_expected->get_column_type(column));
		for (int row = 0; row < p_expected->get_row_count(); row++) {
			CHECK(p_table->has_cell(row, column) == p_expected->has_cell(row, column));
			CHECK(p_table->get_cell(row, column) == p_expected->get_cell(row, column));
		}
	}
}

// The bytes of a table in a layout, and back (through a temp file: the in-memory forms are gone).
static PackedByteArray to_bytes(const Ref<DataTable> &p_table, bool p_column_major = false) {
	const String path = TestUtils::get_temp_path("binary_bytes.gdtable");
	if (p_table->save(path, p_column_major) != OK) {
		DirAccess::remove_absolute(path);
		return PackedByteArray(); // A table the format refuses has no bytes.
	}
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(path);
	DirAccess::remove_absolute(path);
	return bytes;
}

static Ref<DataTable> from_bytes(const PackedByteArray &p_bytes, const Ref<DataLayout> &p_schema = Ref<DataLayout>()) {
	const String path = TestUtils::get_temp_path("binary_bytes.gdtable");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(p_bytes);
	}
	const Ref<DataTable> table = TestDataTableFiles::load_table(path, p_schema);
	DirAccess::remove_absolute(path);
	return table;
}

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

TEST_CASE("[DataTable][Binary] Round trip in both table layouts, without a schema") {
	const Ref<DataTable> items = make_items();
	CHECK(DataTable::get_format_from_path("res://items.gdtable") == DataTable::FORMAT_BINARY);
	check_same(from_bytes(to_bytes(items)), items);
	check_same(from_bytes(to_bytes(items, true)), items);
}

TEST_CASE("[DataTable][Binary] Header, version and 32-bit columns") {
	const PackedByteArray bytes = to_bytes(make_items());
	REQUIRE(bytes.size() > 20);
	CHECK(bytes[0] == 'G');
	CHECK(bytes[1] == 'D');
	CHECK(bytes[2] == 'T');
	CHECK(bytes[3] == 'B');
	CHECK(decode_uint16(bytes.ptr() + 4) == 1);
	CHECK(decode_uint16(bytes.ptr() + 6) == 1); // 1.1 adds the key column flag.
	CHECK(decode_uint32(bytes.ptr() + 8) == (2u | 4u)); // HAS_ABSENT, HAS_NAMES.
	CHECK(decode_uint32(bytes.ptr() + 12) == 7);
	CHECK(decode_uint32(bytes.ptr() + 16) == 3);

	// Id and Price fit 32 bits, Big and Exact do not: smaller than 64-bit Id and Price.
	Ref<DataTable> wide;
	wide.instantiate();
	wide->add_column("Id", Variant::INT);
	wide->add_row(Dictionary{ { "Id", int64_t(1) << 40 } });
	Ref<DataTable> narrow;
	narrow.instantiate();
	narrow->add_column("Id", Variant::INT);
	narrow->add_row(Dictionary{ { "Id", 7 } });
	CHECK(to_bytes(wide).size() == to_bytes(narrow).size() + 4);
}

TEST_CASE("[DataTable][Binary] A higher major version is refused, a higher minor version is read") {
	const Ref<DataTable> items = make_items();
	PackedByteArray bytes = to_bytes(items);
	encode_uint16(9, bytes.ptrw() + 6);
	check_same(from_bytes(bytes), items);
	encode_uint16(2, bytes.ptrw() + 4);
	ERR_PRINT_OFF;
	CHECK(from_bytes(bytes).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] Corrupt and truncated files fail cleanly") {
	const PackedByteArray bytes = to_bytes(make_items());
	ERR_PRINT_OFF;
	CHECK(from_bytes(PackedByteArray()).is_null());
	CHECK(from_bytes(bytes.slice(0, 30)).is_null());
	CHECK(from_bytes(bytes.slice(0, bytes.size() - 1)).is_null());
	PackedByteArray huge = bytes;
	encode_uint32(0x7FFFFFFF, huge.ptrw() + 12);
	CHECK(from_bytes(huge).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] Streamed row count: the rows end at the end of the file") {
	const Ref<DataTable> items = make_items();
	PackedByteArray bytes = to_bytes(items);
	encode_uint32(0xFFFFFFFF, bytes.ptrw() + 16);
	check_same(from_bytes(bytes), items);
	PackedByteArray columns = to_bytes(items, true);
	encode_uint32(0xFFFFFFFF, columns.ptrw() + 16);
	ERR_PRINT_OFF;
	CHECK(from_bytes(columns).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] Save and load by extension") {
	const Ref<DataTable> items = make_items();
	const TempFile temp("items.gdtable");
	const String path = temp.path;
	REQUIRE(items->save(path) == OK);
	check_same(TestDataTableFiles::load_table(path), items);
	REQUIRE(items->save(path, true) == OK);
	check_same(TestDataTableFiles::load_table(path), items);
	CHECK(DirAccess::remove_absolute(path) == OK);
}

static Ref<DataTable> make_numbers(int p_count) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	table->add_column("text", Variant::STRING);
	for (int i = 0; i < p_count; i++) {
		table->add_row(i % 7 == 0 ? Dictionary{ { "n", i } } : Dictionary{ { "n", i }, { "text", itos(i) } });
	}
	return table;
}

TEST_CASE("[DataTableReader] Binary rows stream, seek back and forward") {
	for (const bool column_major : { false, true }) {
		const TempFile temp("numbers.gdtable");
		const String path = temp.path;
		REQUIRE(make_numbers(3000)->save(path, column_major) == OK);
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK(reader->is_open());
		CHECK(reader->get_row_count() == 3000);
		const TypedArray<DataLayoutColumn> columns = reader->get_columns();
		REQUIRE(columns.size() == 2);
		CHECK(Ref<DataLayoutColumn>(columns[0])->get_name() == StringName("n"));
		CHECK(Ref<DataLayoutColumn>(columns[0])->get_value_type() == Variant::INT);
		CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
		CHECK(reader->read_row() == Dictionary{ { "n", 1 }, { "text", "1" } });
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
}

TEST_CASE("[DataTableReader] Freed mid-file and a bad header release the file") {
	const TempFile temp("mid.gdtable");
	const String path = temp.path;
	REQUIRE(make_numbers(10)->save(path) == OK);
	{
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK_FALSE(reader->read_row().is_empty());
		CHECK(live_cursors() == 1);
	}
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);

	const String bad = write_file("bad.gdtable", PackedByteArray({ 'N', 'O', 'P', 'E', 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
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
	PackedByteArray bytes = to_bytes(make_numbers(10));
	const String path = write_file("truncated.gdtable", bytes.slice(0, bytes.size() - 2));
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
	CHECK(reader->seek_row(10) == ERR_FILE_CORRUPT);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(live_cursors() == 0);
	CHECK(DirAccess::remove_absolute(path) == OK);
}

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

TEST_CASE("[DataTable][Binary] Counts of corrupt files are checked before anything is allocated") {
	ERR_PRINT_OFF;
	// No columns, but 0xFFFFFFFE rows.
	const PackedByteArray empty_columns = { 'G', 'D', 'T', 'B', 1, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0xFE, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	CHECK(from_bytes(empty_columns).is_null());
	// Column-major with a row count far beyond the cells.
	PackedByteArray columns = to_bytes(make_items(), true);
	encode_uint32(0x7FFFFFFF, columns.ptrw() + 16);
	CHECK(from_bytes(columns).is_null());
	encode_uint32(200, columns.ptrw() + 16);
	CHECK(from_bytes(columns).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] A truncated variant length and an unsupported column type fail") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Tags", Variant::ARRAY);
	table->add_row(Dictionary{ { "Tags", Array{ "a" } } });
	PackedByteArray bytes = to_bytes(table);
	int length = 0;
	REQUIRE(encode_variant(Array{ "a" }, nullptr, length) == OK);
	encode_uint32(0xFFFFFFF0, bytes.ptrw() + bytes.size() - length - 4);
	ERR_PRINT_OFF;
	CHECK(from_bytes(bytes).is_null());
	ERR_PRINT_ON;

	// The type byte of the first column: header 20, empty table name 4, name "Tags" 8.
	bytes = to_bytes(table);
	REQUIRE(bytes[32] == Variant::ARRAY);
	ERR_PRINT_OFF;
	bytes.set(32, 200);
	CHECK(from_bytes(bytes).is_null());
	bytes.set(32, Variant::OBJECT);
	CHECK(from_bytes(bytes).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] Objects are refused, also nested") {
	const Ref<RefCounted> object = memnew(RefCounted);
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Value", Variant::NIL);
	table->add_row(Dictionary{ { "Value", Array{ 1, object } } });
	ERR_PRINT_OFF;
	CHECK(to_bytes(table).is_empty());
	table->set_cell(0, 0, Dictionary{ { "inner", Dictionary{ { "deep", object } } } });
	CHECK(to_bytes(table).is_empty());
	ERR_PRINT_ON;
	table->set_cell(0, 0, Array{ 1, "two" });
	const Ref<DataTable> read = from_bytes(to_bytes(table));
	REQUIRE(read.is_valid());
	CHECK(read->get_cell(0, 0) == Variant(Array{ 1, "two" }));
}

TEST_CASE("[DataTableReader] A streamed file: seeking after the end keeps the row") {
	PackedByteArray bytes = to_bytes(make_numbers(5));
	encode_uint32(0xFFFFFFFF, bytes.ptrw() + 16);
	const TempFile temp("streamed.gdtable");
	const String path = write_file("streamed.gdtable", bytes);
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

TEST_CASE("[DataTable][Binary][Resource] ResourceSaver and ResourceLoader round trip a .gdtable file") {
	const Ref<DataTable> items = make_items();
	const TempFile temp("resource_items.gdtable");
	CHECK(ResourceSaver::save(items, temp.path) == OK);
	CHECK(FileAccess::exists(temp.path));
	CHECK(ResourceLoader::get_resource_type(temp.path) == "DataTable");
	CHECK(ResourceLoader::exists(temp.path, "DataTable"));
	Error err = FAILED;
	const Ref<DataTable> loaded = ResourceLoader::load(temp.path, "", ResourceFormatLoader::CACHE_MODE_IGNORE, &err);
	CHECK(err == OK);
	check_same(loaded, items);
	// The file is the one DataTable.save() writes.
	CHECK(FileAccess::get_file_as_bytes(temp.path) == to_bytes(items));
}

TEST_CASE("[DataTable][Binary][Resource] The extension is recognized by the loader and the saver") {
	List<String> extensions;
	ResourceLoader::get_recognized_extensions_for_type("DataTable", &extensions);
	CHECK(extensions.find("gdtable") != nullptr);
	extensions.clear();
	const Ref<DataTable> table = make_items();
	ResourceSaver::get_recognized_extensions(table, &extensions);
	CHECK(extensions.find("gdtable") != nullptr);
	CHECK(ResourceLoader::get_resource_type("res://missing.gdtable") == "DataTable");
	CHECK(ResourceLoader::get_resource_type("res://missing.csv") != "DataTable");
}

TEST_CASE("[DataTable][Binary][Resource] A file that is no table fails to load") {
	const TempFile temp("bad_table.gdtable");
	REQUIRE(!write_file("bad_table.gdtable", String("not a table").to_utf8_buffer()).is_empty());
	Error err = OK;
	ERR_PRINT_OFF;
	const Ref<Resource> loaded = ResourceLoader::load(temp.path, "", ResourceFormatLoader::CACHE_MODE_IGNORE, &err);
	ERR_PRINT_ON;
	CHECK(loaded.is_null());
	CHECK(err != OK);
}

// Cells and columns that span the chunk buffer of the reader (64 KiB and less), absent cells of every type, a text larger
// than a chunk.
static Ref<DataTable> make_wide(int p_count) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("text", Variant::STRING);
	table->add_column("flag", Variant::BOOL);
	table->add_column("value", Variant::FLOAT);
	table->add_column("tags", Variant::ARRAY);
	for (int i = 0; i < p_count; i++) {
		Dictionary row;
		row["id"] = i;
		if (i % 5 != 1) {
			row["text"] = i == 7 ? String("x").repeat(100000) : String::utf8("T\xC3\xA4g ").repeat(i % 40);
		}
		if (i % 3 != 0) {
			row["flag"] = i % 2 == 0;
		}
		if (i % 4 != 2) {
			row["value"] = i * 0.5;
		}
		if (i % 6 == 5) {
			row["tags"] = Array{ i, "t" };
		}
		table->add_row(row);
	}
	return table;
}

TEST_CASE("[DataTable][Binary] Cells that span the read buffer, in both layouts, from a file and from bytes") {
	const Ref<DataTable> wide = make_wide(3000);
	for (const bool column_major : { false, true }) {
		const TempFile temp("wide.gdtable");
		REQUIRE(wide->save(temp.path, column_major) == OK);
		check_same(TestDataTableFiles::load_table(temp.path), wide);
		check_same(from_bytes(to_bytes(wide, column_major)), wide);

		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(temp.path) == OK);
		for (int row = 0; row < 3000; row++) {
			CHECK(reader->read_row() == wide->get_row(row));
		}
		CHECK(reader->is_eof());
		for (const int row : { 2999, 0, 1500, 7, 8, 1024, 1023, 2048 }) {
			REQUIRE(reader->seek_row(row) == OK);
			CHECK(reader->read_row() == wide->get_row(row));
		}
		reader.unref();
		CHECK(live_cursors() == 0);
	}
}

TEST_CASE("[DataTable][Binary] Every shorter file fails cleanly, in both layouts") {
	const Ref<DataTable> items = make_items();
	for (const bool column_major : { false, true }) {
		const PackedByteArray bytes = to_bytes(items, column_major);
		ERR_PRINT_OFF;
		for (int size = 0; size < bytes.size(); size++) {
			CHECK(from_bytes(bytes.slice(0, size)).is_null());
		}
		ERR_PRINT_ON;
		check_same(from_bytes(bytes), items);
	}
}

TEST_CASE("[DataTable][Binary] A schema of another type converts the cells of the file") {
	Ref<DataTable> types;
	types.instantiate();
	types->add_column("n", Variant::STRING);
	types->add_column("text", Variant::STRING);
	for (const bool column_major : { false, true }) {
		const Ref<DataTable> table = from_bytes(to_bytes(make_numbers(20), column_major), types->get_layout());
		REQUIRE(table.is_valid());
		REQUIRE(table->get_row_count() == 20);
		CHECK(table->get_column_type(0) == Variant::STRING);
		CHECK(table->get_cell(3, 0) == Variant("3"));
		CHECK(table->get_cell(3, 1) == Variant("3"));
		CHECK_FALSE(table->has_cell(7, 1));
		CHECK(table->get_cell(19, 0) == Variant("19"));
	}
}

TEST_CASE("[DataTableReader] read_row_cells() reuses its buffers") {
	const TempFile temp("cells.gdtable");
	REQUIRE(make_numbers(10)->save(temp.path) == OK);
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
	CHECK((*present)[1] == 0); // Row 0 has no text.
	REQUIRE(reader->read_row_cells(cells, present) == OK);
	CHECK(cells == first);
	CHECK((*cells)[0] == Variant(1));
	CHECK((*cells)[1] == Variant("1"));
	CHECK((*present)[1] == 1);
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

TEST_CASE("[DataTableReader] read_each_into() reuses one object in every format") {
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
	int formats_tested = 0;
	for (int format = 0; format < DataTable::FORMAT_MAX; format++) {
		const DataTableCodec *codec = DataTable::get_codec(DataTable::Format(format));
		if (codec == nullptr) {
			continue;
		}
		const TempFile temp("flyweight." + String(codec->extensions).get_slicec(',', 0));
		REQUIRE(table->save(temp.path) == OK);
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
		formats_tested++;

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
	}
	flyweight_stop_after = -1;
	// Binary is the only DataTable codec (the text formats and SQLite have row cursors only).
	CHECK(formats_tested == 1);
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
	const TempFile temp("flyweight_error.gdtable");
	REQUIRE(table->save(temp.path) == OK);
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
	for (const char *extension : { "gdtable", "json" }) {
#ifndef MODULE_JSON_ENABLED
		if (String(extension) == "json") {
			continue; // No row cursor without the module.
		}
#endif // MODULE_JSON_ENABLED
		const TempFile temp(String("columns.") + extension);
		if (String(extension) == "json") {
			Array records;
			for (int row = 0; row < table->get_row_count(); row++) {
				Dictionary record;
				for (int column = 0; column < table->get_column_count(); column++) {
					if (table->has_cell(row, column)) {
						record[String(table->get_column_name(column))] = column == 4 ? Variant(String(table->get_cell(row, column))) : table->get_cell(row, column);
					}
				}
				records.push_back(record);
			}
			Ref<FileAccess> file = FileAccess::open(temp.path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(JSON::stringify(records, "", false));
		} else {
			REQUIRE(table->save(temp.path) == OK);
		}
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
}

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

TEST_CASE("[DataTable][Binary] A .gdtable 1.0 file loads and the key flag is version 1.1") {
	Ref<DataTable> armor = DataTable::create_matrix(Array{ "Fire", "Ice" }, PackedStringArray{ "Plate", "Leather" }, Variant::FLOAT, 1.0, "Damage");
	armor->set_value("Fire", "Plate", 0.5);
	PackedByteArray bytes = to_bytes(armor);
	REQUIRE(bytes.size() > 8);
	CHECK(bytes[6] == 1); // Minor version.
	bytes.set(6, 0);
	const Ref<DataTable> old = from_bytes(bytes);
	REQUIRE(old.is_valid());
	CHECK(old->get_row_count() == 2);
}

TEST_CASE("[DataTable][Binary] Two key flags in a .gdtable file: the first wins") {
	const Ref<DataTable> levels = DataTable::create_matrix(Array{ 1, 2 }, PackedStringArray{ "hp" }, Variant::INT, 5, "Level", Variant::INT);
	REQUIRE(levels.is_valid());
	PackedByteArray bytes = to_bytes(levels);
	// The column header is: length (4 bytes), name, type (1 byte), flags (1 byte). Flag the `hp` column as a key too.
	const uint8_t name[] = { 'h', 'p' };
	int flags_at = -1;
	for (int i = 4; i + 4 < bytes.size() && flags_at == -1; i++) {
		if (bytes[i] == name[0] && bytes[i + 1] == name[1] && bytes[i - 4] == 2 && bytes[i - 3] == 0) {
			flags_at = i + 3;
		}
	}
	REQUIRE(flags_at != -1);
	bytes.set(flags_at, bytes[flags_at] | 8); // COLUMN_KEY.
	const Ref<DataTable> back = from_bytes(bytes);
	REQUIRE(back.is_valid());
	CHECK(back->get_key_column() == StringName("Level"));
	CHECK(back->find_row(2) == 1);
}

TEST_CASE("[DataTableReader] Typed cells of a .gdtable file give the same table as cells read one by one") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_columns(Dictionary{ { "i", Variant::INT }, { "f", Variant::FLOAT }, { "b", Variant::BOOL }, { "s", Variant::STRING }, { "n", Variant::STRING_NAME }, { "v", Variant::VECTOR2 }, { "any", Variant::NIL }, { "none", Variant::INT } });
	table->add_row(Dictionary{ { "i", 1 }, { "f", 1.5 }, { "b", true }, { "s", String::utf8("Gr\xC3\xB6\xC3\x9Fi") }, { "n", "name" }, { "v", Vector2(1, 2) }, { "any", 7 } });
	table->add_row(Dictionary());
	table->add_row(Dictionary{ { "s", "" }, { "any", "text" } });
	table->add_row(Dictionary{ { "i", -3 }, { "f", 0.0 }, { "b", false }, { "n", "" }, { "v", Vector2() }, { "any", Array{ 1, "x" } } });
	const String path = TestUtils::get_temp_path("typed_cells.gdtable");
	const Ref<DataLayout> layout = TestDataTableFiles::layout_from_types(Dictionary{ { "i", Variant::FLOAT }, { "f", Variant::STRING }, { "s", Variant::INT }, { "n", Variant::STRING }, { "any", Variant::INT } });
	for (const bool column_major : { false, true }) {
		REQUIRE(table->save(path, column_major) == OK);
		for (const int step : { 1, 3, 10 }) {
			const Ref<DataTable> back = TestDataTableFiles::read_table_both_ways(path, step);
			if (step >= table->get_row_count()) {
				check_same(back, table); // In smaller steps the mixed column becomes text before its Array comes.
			}
			const Ref<DataTable> typed = TestDataTableFiles::read_table_both_ways(path, step, layout);
			CHECK(typed->get_row_count() == 4);
		}
	}
	DirAccess::remove_absolute(path);
}

TEST_CASE("[DataTableReader] A column name twice in a .gdtable file: both columns go into one, the last cell wins") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_columns(Dictionary{ { "ab", Variant::INT }, { "cd", Variant::INT } });
	table->add_rows({ Dictionary{ { "ab", 1 }, { "cd", 2 } }, Dictionary{ { "ab", 5 } } });
	PackedByteArray bytes = to_bytes(table);
	int renamed = 0;
	for (int i = 4; i + 1 < bytes.size(); i++) {
		if (bytes[i] == 'c' && bytes[i + 1] == 'd' && bytes[i - 4] == 2) {
			bytes.set(i, 'a');
			bytes.set(i + 1, 'b');
			renamed++;
		}
	}
	REQUIRE(renamed == 1);
	const TempFile file("name_twice.gdtable");
	REQUIRE(write_file("name_twice.gdtable", bytes) == file.path);
	const Ref<DataTable> back = TestDataTableFiles::read_table_both_ways(file.path, 10);
	REQUIRE(back->get_row_count() == 2);
	CHECK(back->get_column_count() == 1);
	CHECK(back->get_cell(0, 0) == Variant(2));
	CHECK(back->get_cell(1, 0) == Variant(5));
	back->add_row();
	CHECK_FALSE(back->has_cell(2, 0));
}

} // namespace TestDataTableBinary
