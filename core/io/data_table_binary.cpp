/**************************************************************************/
/*  data_table_binary.cpp                                                 */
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

// DataTable.FORMAT_BINARY: the .gdtable file format (little-endian).
//
// Header: char[4] "GDTB", u16 version_major, u16 version_minor, u32 flags (COLUMN_MAJOR, HAS_ABSENT, HAS_NAMES),
// u32 column_count, u32 row_count (STREAMED: the rows end at the end of the file), str table_name, then per column
// [str name if HAS_NAMES], u8 Variant.Type (0 = any), u8 flags (INT32, FLOAT32, NULLABLE).
// Row-major body: per row [absent bitmap over the nullable columns], then the present cells.
// Column-major body: per column [absent bitmap over the rows if nullable], then the present cells.
// Cells: INT i64 (i32 with INT32), FLOAT f64 (f32 with FLOAT32), BOOL u8, STRING str, other types u32 length +
// encode_variant() (no objects). str is u32 length + UTF-8. Bitmaps: bit i in byte i / 8, lowest bit first, set = absent.
// RAW layout: u32 row_count, then per row every cell in the order of the expected columns, INT i32 and FLOAT f32.

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/file_access.h"
#include "core/io/file_access_memory.h"
#include "core/io/marshalls.h"
#include "core/templates/local_vector.h"

namespace DataTableBinary {

static constexpr uint8_t MAGIC[4] = { 'G', 'D', 'T', 'B' };
static constexpr uint16_t VERSION_MAJOR = 1;
static constexpr uint16_t VERSION_MINOR = 0;
static constexpr uint32_t STREAMED = 0xFFFFFFFF;
static constexpr int64_t INDEX_STEP = 1024;

enum : uint32_t {
	FLAG_COLUMN_MAJOR = 1,
	FLAG_HAS_ABSENT = 2,
	FLAG_HAS_NAMES = 4,
};

enum : uint8_t {
	COLUMN_INT32 = 1,
	COLUMN_FLOAT32 = 2,
	COLUMN_NULLABLE = 4,
};

struct Column {
	StringName name;
	Variant::Type type = Variant::NIL;
	uint8_t flags = 0;
};

static bool is_number(const Variant &p_value) {
	const Variant::Type type = p_value.get_type();
	return type == Variant::INT || type == Variant::FLOAT || type == Variant::BOOL;
}

static bool is_bit_set(const uint8_t *p_bits, int64_t p_index) {
	return p_bits[p_index / 8] & (1 << (p_index % 8));
}

// Writing.

struct Writer {
	LocalVector<uint8_t> data;

	// The returned pointer is valid until the next write.
	uint8_t *grow(uint32_t p_size) {
		const uint32_t start = data.size();
		data.resize(start + p_size);
		return data.ptr() + start;
	}
	void put_8(uint8_t p_value) { data.push_back(p_value); }
	void put_16(uint16_t p_value) { encode_uint16(p_value, grow(2)); }
	void put_32(uint32_t p_value) { encode_uint32(p_value, grow(4)); }
	void put_64(uint64_t p_value) { encode_uint64(p_value, grow(8)); }
	void put_string(const String &p_text) {
		const CharString utf8 = p_text.utf8();
		put_32(utf8.length());
		memcpy(grow(utf8.length()), utf8.get_data(), utf8.length());
	}
	// A bitmap of `p_count` bits, all clear; returns the offset of its first byte.
	uint32_t put_bitmap(int64_t p_count) {
		const uint32_t start = data.size();
		const uint32_t size = (p_count + 7) / 8;
		memset(grow(size), 0, size);
		return start;
	}

	Error put_cell(const Column &p_column, const Variant &p_value, String &r_error) {
		switch (p_column.type) {
			case Variant::INT: {
				if (!is_number(p_value)) {
					r_error = vformat("'%s' in the INT column '%s' is no number.", p_value, p_column.name);
					return ERR_INVALID_DATA;
				}
				const int64_t value = p_value;
				if (!(p_column.flags & COLUMN_INT32)) {
					put_64(uint64_t(value));
				} else if (value >= INT32_MIN && value <= INT32_MAX) {
					put_32(uint32_t(int32_t(value)));
				} else {
					r_error = vformat("%d in the column '%s' does not fit into 32 bits.", value, p_column.name);
					return ERR_INVALID_DATA;
				}
			} break;
			case Variant::FLOAT: {
				if (!is_number(p_value)) {
					r_error = vformat("'%s' in the FLOAT column '%s' is no number.", p_value, p_column.name);
					return ERR_INVALID_DATA;
				}
				if (p_column.flags & COLUMN_FLOAT32) {
					encode_float(float(double(p_value)), grow(4));
				} else {
					encode_double(double(p_value), grow(8));
				}
			} break;
			case Variant::BOOL: {
				if (!is_number(p_value)) {
					r_error = vformat("'%s' in the BOOL column '%s' is no bool.", p_value, p_column.name);
					return ERR_INVALID_DATA;
				}
				put_8(bool(p_value) ? 1 : 0);
			} break;
			case Variant::STRING: {
				put_string(p_value);
			} break;
			default: {
				if (p_value.get_type() == Variant::OBJECT) {
					r_error = vformat("The column '%s' holds an object; the binary format stores no objects.", p_column.name);
					return ERR_INVALID_DATA;
				}
				int length = 0;
				const Error err = encode_variant(p_value, nullptr, length, false);
				if (err != OK) {
					r_error = vformat("A cell of the column '%s' cannot be encoded.", p_column.name);
					return err;
				}
				put_32(length);
				encode_variant(p_value, grow(length), length, false);
			} break;
		}
		return OK;
	}
};

// The RAW layout has no absent cells: an absent cell is written as the default of its column type.
static Variant default_of(Variant::Type p_type) {
	Variant value;
	if (p_type != Variant::NIL) {
		Callable::CallError error;
		Variant::construct(p_type, value, nullptr, 0, error);
	}
	return value;
}

static Error write_bytes(const DataTableRowSource &p_source, DataTableCodecContext &r_context, PackedByteArray &r_bytes) {
	const SerializerOptions::BinaryLayout layout = r_context.options->get_binary_layout();
	const bool raw = layout == SerializerOptions::BINARY_LAYOUT_RAW;
	const int column_count = p_source.get_column_count();
	const int row_count = p_source.get_row_count();
	LocalVector<Column> columns;
	columns.resize(column_count);
	LocalVector<int> nullable;
	uint32_t flags = FLAG_HAS_NAMES | (layout == SerializerOptions::BINARY_LAYOUT_COLUMNS ? FLAG_COLUMN_MAJOR : 0);
	Variant value;
	for (int column = 0; column < column_count; column++) {
		Column &info = columns[column];
		info.name = p_source.get_column_name(column);
		info.type = p_source.get_column_type(column);
		if (raw) {
			info.flags = COLUMN_INT32 | COLUMN_FLOAT32;
			continue;
		}
		// Numbers are 32-bit only when no value changes.
		bool int32 = info.type == Variant::INT;
		bool float32 = info.type == Variant::FLOAT;
		for (int row = 0; row < row_count; row++) {
			if (!p_source.get_cell(row, column, value)) {
				info.flags |= COLUMN_NULLABLE;
			} else if (int32 && is_number(value)) {
				const int64_t number = value;
				int32 = number >= INT32_MIN && number <= INT32_MAX;
			} else if (float32 && is_number(value)) {
				const double number = value;
				float32 = double(float(number)) == number || Math::is_nan(number);
			}
		}
		info.flags |= (int32 ? COLUMN_INT32 : 0) | (float32 ? COLUMN_FLOAT32 : 0);
		if (info.flags & COLUMN_NULLABLE) {
			flags |= FLAG_HAS_ABSENT;
			nullable.push_back(column);
		}
	}

	Writer writer;
	if (raw) {
		writer.put_32(row_count);
	} else {
		memcpy(writer.grow(4), MAGIC, 4);
		writer.put_16(VERSION_MAJOR);
		writer.put_16(VERSION_MINOR);
		writer.put_32(flags);
		writer.put_32(column_count);
		writer.put_32(row_count);
		writer.put_string(String(r_context.table_name));
		for (const Column &info : columns) {
			writer.put_string(String(info.name));
			writer.put_8(uint8_t(info.type));
			writer.put_8(info.flags);
		}
	}

	Error err = OK;
	if (flags & FLAG_COLUMN_MAJOR) {
		for (int column = 0; column < column_count && err == OK; column++) {
			if (columns[column].flags & COLUMN_NULLABLE) {
				const uint32_t start = writer.put_bitmap(row_count);
				for (int row = 0; row < row_count; row++) {
					if (!p_source.get_cell(row, column, value)) {
						writer.data[start + row / 8] |= 1 << (row % 8);
					}
				}
			}
			for (int row = 0; row < row_count && err == OK; row++) {
				if (p_source.get_cell(row, column, value)) {
					err = writer.put_cell(columns[column], value, r_context.error);
				}
			}
		}
	} else {
		for (int row = 0; row < row_count && err == OK; row++) {
			if (!nullable.is_empty()) {
				const uint32_t start = writer.put_bitmap(nullable.size());
				for (uint32_t i = 0; i < nullable.size(); i++) {
					if (!p_source.get_cell(row, nullable[i], value)) {
						writer.data[start + i / 8] |= 1 << (i % 8);
					}
				}
			}
			for (int column = 0; column < column_count && err == OK; column++) {
				if (p_source.get_cell(row, column, value)) {
					err = writer.put_cell(columns[column], value, r_context.error);
				} else if (raw) {
					err = writer.put_cell(columns[column], default_of(columns[column].type), r_context.error);
				}
			}
		}
	}
	if (err != OK) {
		return err;
	}
	r_bytes.resize(writer.data.size());
	memcpy(r_bytes.ptrw(), writer.data.ptr(), writer.data.size());
	return OK;
}

// Reading.

// Reads the rows one at a time from its file (row-major and RAW). The column-major layout spreads a row over the file:
// it is read whole at open, and the file is closed then.
class Cursor : public DataTableRowCursor {
	Ref<FileAccess> file;
	LocalVector<Column> columns;
	// The columns with a bit in the bitmap of a row.
	LocalVector<int> nullable;
	int64_t row_count = -1;
	int64_t row = 0;
	// Row-major: the file offsets of rows 0, INDEX_STEP, 2 * INDEX_STEP, ... that were reached.
	LocalVector<uint64_t> index;
	// Column-major: the cells per column; `absent` is the bitmap of a nullable column, empty otherwise.
	LocalVector<LocalVector<Variant>> cells;
	LocalVector<LocalVector<uint8_t>> absent;

	uint64_t _remaining() const { return file->get_length() - file->get_position(); }

	static Error _fail(DataTableCodecContext &r_context, const String &p_message, Error p_error = ERR_FILE_CORRUPT) {
		r_context.error = p_message;
		return p_error;
	}

	Error _get_bytes(LocalVector<uint8_t> &r_bytes, uint64_t p_size, DataTableCodecContext &r_context) {
		if (p_size > _remaining()) {
			return _fail(r_context, vformat("The file ends inside row %d.", row));
		}
		r_bytes.resize(p_size);
		file->get_buffer(r_bytes.ptr(), p_size);
		return OK;
	}

	Error _get_string(String &r_text, DataTableCodecContext &r_context) {
		if (_remaining() < 4) {
			return _fail(r_context, vformat("The file ends inside row %d.", row));
		}
		LocalVector<uint8_t> utf8;
		const Error err = _get_bytes(utf8, file->get_32(), r_context);
		r_text = err == OK ? String::utf8((const char *)utf8.ptr(), utf8.size()) : String();
		return err;
	}

	Error _get_cell(const Column &p_column, Variant &r_value, DataTableCodecContext &r_context) {
		const bool int32 = p_column.flags & COLUMN_INT32;
		const bool float32 = p_column.flags & COLUMN_FLOAT32;
		uint64_t size = 4;
		if (p_column.type == Variant::INT) {
			size = int32 ? 4 : 8;
		} else if (p_column.type == Variant::FLOAT) {
			size = float32 ? 4 : 8;
		} else if (p_column.type == Variant::BOOL) {
			size = 1;
		}
		if (_remaining() < size) {
			return _fail(r_context, vformat("The file ends inside row %d.", row));
		}
		switch (p_column.type) {
			case Variant::INT:
				r_value = int32 ? int64_t(int32_t(file->get_32())) : int64_t(file->get_64());
				return OK;
			case Variant::FLOAT:
				r_value = float32 ? double(file->get_float()) : file->get_double();
				return OK;
			case Variant::BOOL:
				r_value = file->get_8() != 0;
				return OK;
			case Variant::STRING: {
				String text;
				const Error err = _get_string(text, r_context);
				r_value = text;
				return err;
			}
			default:
				break;
		}
		LocalVector<uint8_t> buffer;
		const Error err = _get_bytes(buffer, file->get_32(), r_context);
		if (err != OK) {
			return err;
		}
		if (decode_variant(r_value, buffer.ptr(), buffer.size(), nullptr, false) != OK) {
			return _fail(r_context, vformat("A cell of the column '%s' in row %d cannot be decoded (objects are not read).", p_column.name, row));
		}
		return OK;
	}

	// The next row of a row-major or RAW body; a null sink skips it.
	Error _read_streamed_row(DataTableRowSink *r_sink, DataTableCodecContext &r_context) {
		if (row % INDEX_STEP == 0 && uint64_t(row / INDEX_STEP) == index.size()) {
			index.push_back(file->get_position());
		}
		LocalVector<uint8_t> bitmap;
		if (!nullable.is_empty()) {
			const Error err = _get_bytes(bitmap, (nullable.size() + 7) / 8, r_context);
			if (err != OK) {
				return err;
			}
		}
		if (r_sink) {
			r_sink->add_row();
		}
		uint32_t next_nullable = 0;
		Variant value;
		for (uint32_t column = 0; column < columns.size(); column++) {
			if (next_nullable < nullable.size() && nullable[next_nullable] == int(column)) {
				const bool is_absent = is_bit_set(bitmap.ptr(), next_nullable);
				next_nullable++;
				if (is_absent) {
					continue;
				}
			}
			const Error err = _get_cell(columns[column], value, r_context);
			if (err != OK) {
				return err;
			}
			if (r_sink) {
				r_sink->set_cell(column, value);
			}
		}
		row++;
		return OK;
	}

	Error _read_raw_header(DataTableCodecContext &r_context) {
		if (r_context.expected_columns.is_empty()) {
			return _fail(r_context, "The RAW layout has no header: it needs a schema or a class for its columns.", ERR_INVALID_PARAMETER);
		}
		for (const KeyValue<Variant, Variant> &entry : r_context.expected_columns) {
			Column column;
			column.name = entry.key;
			column.type = Variant::Type(int(entry.value));
			column.flags = COLUMN_INT32 | COLUMN_FLOAT32;
			columns.push_back(column);
		}
		if (_remaining() < 4) {
			return _fail(r_context, "The file has no row count.");
		}
		row_count = file->get_32();
		return OK;
	}

	Error _read_header(DataTableCodecContext &r_context) {
		uint8_t magic[4] = {};
		if (_remaining() < 20 || file->get_buffer(magic, 4) != 4 || memcmp(magic, MAGIC, 4) != 0) {
			return _fail(r_context, "The file is no .gdtable file (no GDTB header).", ERR_FILE_UNRECOGNIZED);
		}
		const uint16_t major = file->get_16();
		const uint16_t minor = file->get_16();
		if (major > VERSION_MAJOR) {
			return _fail(r_context, vformat("The file is .gdtable version %d.%d; this build reads version %d.", major, minor, VERSION_MAJOR), ERR_FILE_UNRECOGNIZED);
		}
		const uint32_t flags = file->get_32();
		const uint32_t column_count = file->get_32();
		const uint32_t rows = file->get_32();
		String text;
		Error err = _get_string(text, r_context);
		if (err != OK) {
			return err;
		}
		if (!text.is_empty()) {
			r_context.table_name = text;
		}
		const bool names = flags & FLAG_HAS_NAMES;
		if (uint64_t(column_count) * (names ? 6 : 2) > _remaining()) {
			return _fail(r_context, "The column count is larger than the file.");
		}
		const Array expected_names = r_context.expected_columns.keys();
		columns.resize(column_count);
		for (uint32_t i = 0; i < column_count; i++) {
			if (names) {
				err = _get_string(text, r_context);
				if (err != OK) {
					return err;
				}
			} else {
				text = int(i) < expected_names.size() ? String(expected_names[i]) : vformat("column_%d", i + 1);
			}
			if (_remaining() < 2) {
				return _fail(r_context, "The file ends inside the columns.");
			}
			columns[i].name = text;
			const uint8_t type = file->get_8();
			if (type >= Variant::VARIANT_MAX || type == Variant::OBJECT) {
				return _fail(r_context, vformat("The column '%s' has the unknown type %d.", text, type));
			}
			columns[i].type = Variant::Type(type);
			columns[i].flags = file->get_8();
			if ((flags & FLAG_HAS_ABSENT) && (columns[i].flags & COLUMN_NULLABLE)) {
				nullable.push_back(i);
			}
		}
		if (rows == STREAMED) {
			if (flags & FLAG_COLUMN_MAJOR) {
				return _fail(r_context, "A column-major file needs its row count.");
			}
			return OK;
		}
		row_count = rows;
		if (column_count > 0 && uint64_t(rows) > _remaining() * 8) {
			return _fail(r_context, "The row count is larger than the file.");
		}
		return (flags & FLAG_COLUMN_MAJOR) ? _read_columns(r_context) : OK;
	}

	Error _read_columns(DataTableCodecContext &r_context) {
		cells.resize(columns.size());
		absent.resize(columns.size());
		for (uint32_t column = 0; column < columns.size(); column++) {
			cells[column].resize(row_count);
			if (!nullable.is_empty() && nullable.has(int(column))) {
				const Error err = _get_bytes(absent[column], (row_count + 7) / 8, r_context);
				if (err != OK) {
					return err;
				}
			}
			for (row = 0; row < row_count; row++) {
				if (absent[column].is_empty() || !is_bit_set(absent[column].ptr(), row)) {
					const Error err = _get_cell(columns[column], cells[column][row], r_context);
					if (err != OK) {
						return err;
					}
				}
			}
		}
		row = 0;
		file.unref();
		return OK;
	}

public:
	Error open(const Ref<FileAccess> &p_file, DataTableCodecContext &r_context) {
		file = p_file;
		const bool raw = r_context.options->get_binary_layout() == SerializerOptions::BINARY_LAYOUT_RAW;
		const Error err = raw ? _read_raw_header(r_context) : _read_header(r_context);
		if (err != OK) {
			close();
		} else if (file.is_valid()) {
			index.push_back(file->get_position());
		}
		return err;
	}

	void close() {
		file.unref();
		cells.clear();
		absent.clear();
		index.clear();
	}

	virtual int get_column_count() const override { return columns.size(); }
	virtual StringName get_column_name(int p_column) const override { return columns[p_column].name; }
	virtual Variant::Type get_column_type(int p_column) const override { return columns[p_column].type; }
	virtual int64_t get_row_count() const override { return row_count; }

	virtual bool is_eof() const override {
		if (row_count >= 0) {
			return row >= row_count;
		}
		return file.is_null() || file->get_position() >= file->get_length();
	}

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (is_eof()) {
			return ERR_FILE_EOF;
		}
		if (file.is_valid()) {
			return _read_streamed_row(&r_sink, r_context);
		}
		r_sink.add_row();
		for (uint32_t column = 0; column < columns.size(); column++) {
			if (absent[column].is_empty() || !is_bit_set(absent[column].ptr(), row)) {
				r_sink.set_cell(column, cells[column][row]);
			}
		}
		row++;
		return OK;
	}

	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		if (p_row < 0 || (row_count >= 0 && p_row > row_count)) {
			return _fail(r_context, vformat("Row %d is outside the %d rows.", p_row, row_count), ERR_PARAMETER_RANGE_ERROR);
		}
		if (file.is_null()) {
			row = p_row;
			return OK;
		}
		// Jump back, or forward past a whole step, to the closest indexed row; then skip.
		const int64_t entry = MIN(p_row / INDEX_STEP, int64_t(index.size()) - 1);
		if (p_row < row || entry * INDEX_STEP > row) {
			file->seek(index[entry]);
			row = entry * INDEX_STEP;
		}
		while (row < p_row) {
			if (is_eof()) {
				return _fail(r_context, vformat("Row %d is after the end of the file.", p_row), ERR_PARAMETER_RANGE_ERROR);
			}
			const Error err = _read_streamed_row(nullptr, r_context);
			if (err != OK) {
				return err;
			}
		}
		return OK;
	}
};

// Passes the cells of a cursor to a sink whose column indices may differ (repeated names).
class MappedSink : public DataTableRowSink {
	DataTableRowSink &sink;

public:
	LocalVector<int> indices;

	virtual int add_column(const StringName &p_name, Variant::Type p_type) override { return sink.add_column(p_name, p_type); }
	virtual void add_row() override { sink.add_row(); }
	virtual void set_cell(int p_column, const Variant &p_value) override { sink.set_cell(indices[p_column], p_value); }

	explicit MappedSink(DataTableRowSink &p_sink) :
			sink(p_sink) {}
};

static Error read_all(const Ref<FileAccess> &p_file, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Cursor cursor;
	Error err = cursor.open(p_file, r_context);
	if (err != OK) {
		return err;
	}
	MappedSink mapped(r_sink);
	for (int column = 0; column < cursor.get_column_count(); column++) {
		mapped.indices.push_back(r_sink.add_column(cursor.get_column_name(column), cursor.get_column_type(column)));
	}
	while (!cursor.is_eof() && err == OK) {
		err = cursor.read_row(mapped, r_context);
	}
	return err;
}

static Error read_file(const String &p_path, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Error err = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &err);
	if (file.is_null()) {
		r_context.error = vformat("Cannot open \"%s\".", p_path);
		return err;
	}
	return read_all(file, r_context, r_sink);
}

static Error read_bytes(const PackedByteArray &p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Ref<FileAccessMemory> file;
	file.instantiate();
	file->open_custom(p_bytes.ptr(), p_bytes.size());
	return read_all(file, r_context, r_sink);
}

static DataTableRowCursor *open_cursor(const String &p_path, DataTableCodecContext &r_context) {
	Error err = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &err);
	if (file.is_null()) {
		r_context.error = vformat("Cannot open \"%s\".", p_path);
		return nullptr;
	}
	Cursor *cursor = memnew(Cursor);
	if (cursor->open(file, r_context) != OK) {
		memdelete(cursor);
		return nullptr;
	}
	return cursor;
}

} //namespace DataTableBinary

void DataTable::_register_binary_codec() {
	DataTableCodec binary;
	binary.extensions = "gdtable";
	binary.read_bytes = &DataTableBinary::read_bytes;
	binary.write_bytes = &DataTableBinary::write_bytes;
	binary.read_file = &DataTableBinary::read_file;
	binary.open_cursor = &DataTableBinary::open_cursor;
	register_codec(FORMAT_BINARY, binary);
}
