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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_table_binary)

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_reader.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For sqlite.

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

static Ref<SerializerOptions> layout(SerializerOptions::BinaryLayout p_layout) {
	Ref<SerializerOptions> options;
	options.instantiate();
	options->set_binary_layout(p_layout);
	return options;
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

static PackedByteArray to_bytes(const Ref<DataTable> &p_table, SerializerOptions::BinaryLayout p_layout = SerializerOptions::BINARY_LAYOUT_ROWS) {
	return p_table->to_bytes(DataTable::FORMAT_BINARY, layout(p_layout));
}

static Ref<DataTable> from_bytes(const PackedByteArray &p_bytes, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), SerializerOptions::BinaryLayout p_layout = SerializerOptions::BINARY_LAYOUT_ROWS) {
	return DataTable::create_from_bytes(p_bytes, DataTable::FORMAT_BINARY, p_schema, layout(p_layout));
}

static String write_file(const String &p_name, const PackedByteArray &p_bytes) {
	const String path = TestUtils::get_temp_path(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
	return path;
}

TEST_CASE("[DataTable][Binary] Round trip in both table layouts, without a schema") {
	const Ref<DataTable> items = make_items();
	CHECK(DataTable::get_format_from_path("res://items.gdtable") == DataTable::FORMAT_BINARY);
	CHECK(items->get_format_issue(DataTable::FORMAT_BINARY).is_empty());
	check_same(from_bytes(to_bytes(items)), items);
	check_same(from_bytes(to_bytes(items, SerializerOptions::BINARY_LAYOUT_COLUMNS)), items);
}

TEST_CASE("[DataTable][Binary] Header, version and 32-bit columns") {
	const PackedByteArray bytes = to_bytes(make_items());
	REQUIRE(bytes.size() > 20);
	CHECK(bytes[0] == 'G');
	CHECK(bytes[1] == 'D');
	CHECK(bytes[2] == 'T');
	CHECK(bytes[3] == 'B');
	CHECK(decode_uint16(bytes.ptr() + 4) == 1);
	CHECK(decode_uint16(bytes.ptr() + 6) == 0);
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
	PackedByteArray columns = to_bytes(items, SerializerOptions::BINARY_LAYOUT_COLUMNS);
	encode_uint32(0xFFFFFFFF, columns.ptrw() + 16);
	ERR_PRINT_OFF;
	CHECK(from_bytes(columns).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] RAW layout: count, then the cells; read with a schema") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("Id", Variant::INT);
	table->add_column("Name", Variant::STRING);
	table->add_row(Dictionary{ { "Id", 7 }, { "Name", "ab" } });
	const PackedByteArray bytes = to_bytes(table, SerializerOptions::BINARY_LAYOUT_RAW);
	const PackedByteArray expected = { 1, 0, 0, 0, 7, 0, 0, 0, 2, 0, 0, 0, 'a', 'b' };
	CHECK(bytes == expected);
	check_same(from_bytes(bytes, table->get_schema(), SerializerOptions::BINARY_LAYOUT_RAW), table);

	ERR_PRINT_OFF;
	CHECK(from_bytes(bytes, Ref<DataTableSchema>(), SerializerOptions::BINARY_LAYOUT_RAW).is_null());
	table->set_cell(0, 0, int64_t(1) << 40);
	CHECK(to_bytes(table, SerializerOptions::BINARY_LAYOUT_RAW).is_empty());
	ERR_PRINT_ON;
}

TEST_CASE("[DataTable][Binary] Save and load by extension") {
	const Ref<DataTable> items = make_items();
	const String path = TestUtils::get_temp_path("items.gdtable");
	REQUIRE(items->save(path) == OK);
	check_same(DataTable::load_table(path), items);
	REQUIRE(items->save(path, layout(SerializerOptions::BINARY_LAYOUT_COLUMNS)) == OK);
	check_same(DataTable::load_table(path), items);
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
	for (const SerializerOptions::BinaryLayout file_layout : { SerializerOptions::BINARY_LAYOUT_ROWS, SerializerOptions::BINARY_LAYOUT_COLUMNS }) {
		const String path = TestUtils::get_temp_path("numbers.gdtable");
		REQUIRE(make_numbers(3000)->save(path, layout(file_layout)) == OK);
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK(reader->is_open());
		CHECK(reader->get_row_count() == 3000);
		const TypedArray<DataTableColumn> columns = reader->get_columns();
		REQUIRE(columns.size() == 2);
		CHECK(Ref<DataTableColumn>(columns[0])->get_column_name() == StringName("n"));
		CHECK(Ref<DataTableColumn>(columns[0])->get_value_type() == Variant::INT);
		CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
		CHECK(reader->read_row() == Dictionary{ { "n", 1 }, { "text", "1" } });
		CHECK(reader->read_rows(3).size() == 3);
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
		CHECK(reader->seek_row(3001) != OK);
		ERR_PRINT_ON;
		reader->close();
		CHECK_FALSE(reader->is_open());
		CHECK(DirAccess::remove_absolute(path) == OK);
	}
}

TEST_CASE("[DataTableReader] Freed mid-file and a bad header release the file") {
	const String path = TestUtils::get_temp_path("mid.gdtable");
	REQUIRE(make_numbers(10)->save(path) == OK);
	{
		Ref<DataTableReader> reader;
		reader.instantiate();
		REQUIRE(reader->open(path) == OK);
		CHECK_FALSE(reader->read_row().is_empty());
	}
	CHECK(DirAccess::remove_absolute(path) == OK);

	const String bad = write_file("bad.gdtable", PackedByteArray({ 'N', 'O', 'P', 'E', 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
	Ref<DataTableReader> reader;
	reader.instantiate();
	ERR_PRINT_OFF;
	CHECK(reader->open(bad) == ERR_CANT_OPEN);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(reader->is_eof());
	CHECK(DirAccess::remove_absolute(bad) == OK);
}

TEST_CASE("[DataTableReader] A read error closes the reader") {
	PackedByteArray bytes = to_bytes(make_numbers(10));
	const String path = write_file("truncated.gdtable", bytes.slice(0, bytes.size() - 2));
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	ERR_PRINT_OFF;
	CHECK(reader->read_rows(20).size() == 9);
	ERR_PRINT_ON;
	CHECK_FALSE(reader->is_open());
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[DataTableReader] CSV streams through CSVReader, typed by a schema") {
	const PackedByteArray text = String("Id,Name\n1,Sword\n2,7\n").to_utf8_buffer();
	const String path = write_file("reader.csv", text);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == -1);
	CHECK(reader->read_row() == Dictionary{ { "Id", 1 }, { "Name", "Sword" } });
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 }, { "Name", 7 } });
	CHECK(reader->is_eof());

	Ref<DataTableSchema> schema;
	schema.instantiate();
	Ref<DataTableColumn> name;
	name.instantiate();
	name->set_column_name("Name");
	name->set_value_type(Variant::STRING);
	schema->add_column(name);
	REQUIRE(reader->open(path, Ref<SerializerOptions>(), schema) == OK);
	CHECK(reader->seek_row(1) == OK);
	CHECK(reader->read_row() == Dictionary{ { "Id", 2 }, { "Name", "7" } });
	reader.unref();
	CHECK(DirAccess::remove_absolute(path) == OK);
}

TEST_CASE("[DataTableReader] Other formats are read once, read_into() sets properties") {
	const String path = TestUtils::get_temp_path("reader.json");
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("column_name", Variant::STRING);
	table->add_column("Count", Variant::INT);
	table->add_row(Dictionary{ { "column_name", "Hp" }, { "Count", 3 } });
	REQUIRE(table->save(path) == OK);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == 1);
	Ref<DataTableColumn> target;
	target.instantiate();
	CHECK(reader->read_into(target.ptr()) == OK);
	CHECK(target->get_column_name() == StringName("Hp"));
	CHECK(reader->read_into(target.ptr()) == ERR_FILE_EOF);
	reader->close();
	CHECK(DirAccess::remove_absolute(path) == OK);
}

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[DataTableReader] SQLite steps through the table") {
	const String path = TestUtils::get_temp_path("reader.db");
	DirAccess::remove_absolute(path);
	REQUIRE(make_numbers(20)->save(path) == OK);
	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open(path) == OK);
	CHECK(reader->get_row_count() == 20);
	CHECK(reader->read_row() == Dictionary{ { "n", 0 } });
	CHECK(reader->seek_row(15) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 15 }, { "text", "15" } });
	reader.unref();
	CHECK(DirAccess::remove_absolute(path) == OK);
}
#endif // MODULE_SQLITE_ENABLED

// A codec whose cursor counts its instances and cannot seek: the reader opens it again and skips forward.
static int live_cursors = 0;

class CountingCursor : public DataTableRowCursor {
	int64_t row = 0;

public:
	CountingCursor() { live_cursors++; }
	virtual ~CountingCursor() override { live_cursors--; }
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
	const DataTableCodec *existing = DataTable::get_codec(DataTable::FORMAT_TOML);
	const DataTableCodec saved = existing ? *existing : DataTableCodec();
	DataTableCodec counting;
	counting.extensions = "counting";
	counting.open_cursor = &open_counting_cursor;
	DataTable::register_codec(DataTable::FORMAT_TOML, counting);

	Ref<DataTableReader> reader;
	reader.instantiate();
	REQUIRE(reader->open("user://rows.counting") == OK);
	CHECK(live_cursors == 1);
	CHECK(reader->read_rows(3).size() == 3);
	CHECK(reader->seek_row(1) == OK);
	CHECK(live_cursors == 1);
	CHECK(reader->get_row_index() == 1);
	CHECK(reader->read_row() == Dictionary{ { "n", 1 } });
	CHECK(reader->seek_row(4) == OK);
	CHECK(reader->read_row() == Dictionary{ { "n", 4 } });
	ERR_PRINT_OFF;
	CHECK(reader->seek_row(6) == ERR_PARAMETER_RANGE_ERROR);
	ERR_PRINT_ON;
	REQUIRE(reader->open("user://again.counting") == OK);
	CHECK(live_cursors == 1);
	reader->close();
	CHECK(live_cursors == 0);
	ERR_PRINT_OFF;
	CHECK(reader->open("user://bad.counting") == ERR_CANT_OPEN);
	ERR_PRINT_ON;
	CHECK(live_cursors == 0);
	REQUIRE(reader->open("user://rows.counting") == OK);
	reader.unref();
	CHECK(live_cursors == 0);

	if (existing) {
		DataTable::register_codec(DataTable::FORMAT_TOML, saved);
	} else {
		DataTable::unregister_codec(DataTable::FORMAT_TOML);
	}
}

} // namespace TestDataTableBinary
