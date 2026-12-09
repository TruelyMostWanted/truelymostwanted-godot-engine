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
// [str name if HAS_NAMES], u8 Variant.Type (0 = any), u8 flags (INT32, FLOAT32, NULLABLE, KEY).
// Version 1.1 adds the column flag KEY (the key column of the table); 1.0 readers keep the unknown flag.
// Row-major body: per row [absent bitmap over the nullable columns], then the present cells.
// Column-major body: per column [absent bitmap over the rows if nullable], then the present cells.
// Cells: INT i64 (i32 with INT32), FLOAT f64 (f32 with FLOAT32), BOOL u8, STRING str, other types u32 length +
// encode_variant() (no objects, also not nested). str is u32 length + UTF-8. Bitmaps: bit i in byte i / 8, lowest bit
// first, set = absent. A table without columns has no rows. Bytes after the body of a file with a row count are ignored.
// RAW layout: u32 row_count, then per row every cell in the order of the expected columns, INT i32 and FLOAT f32.
//
// Reading never trusts a count: every count is checked against the bytes left before anything is allocated for it. The
// cells are decoded from a reused chunk buffer straight into the sink (typed setters), never through a FileAccess call per
// cell or a Variant per cell.

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/templates/local_vector.h"

#include <cfloat>

namespace DataTableBinary {

static constexpr uint8_t MAGIC[4] = { 'G', 'D', 'T', 'B' };
static constexpr uint16_t VERSION_MAJOR = 1;
static constexpr uint16_t VERSION_MINOR = 1;
static constexpr uint32_t STREAMED = 0xFFFFFFFF;
static constexpr int64_t INDEX_STEP = 1024;
// The largest file written into memory (a PackedByteArray of int32 size); a file written row by row has no limit.
static constexpr uint64_t MAX_WRITE_SIZE = INT32_MAX;

enum : uint32_t {
	FLAG_COLUMN_MAJOR = 1,
	FLAG_HAS_ABSENT = 2,
	FLAG_HAS_NAMES = 4,
};

enum : uint8_t {
	COLUMN_INT32 = 1,
	COLUMN_FLOAT32 = 2,
	COLUMN_NULLABLE = 4,
	// The key column (DataTable.key_column); the first of two flagged columns wins.
	COLUMN_KEY = 8,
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

// An object anywhere in the value (encode_variant() would write nested objects as IDs).
static bool has_object(const Variant &p_value, int p_depth = 0) {
	if (p_depth > 256) {
		return true;
	}
	switch (p_value.get_type()) {
		case Variant::OBJECT:
			return true;
		case Variant::ARRAY: {
			const Array array = p_value;
			for (const Variant &element : array) {
				if (has_object(element, p_depth + 1)) {
					return true;
				}
			}
		} break;
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			for (const KeyValue<Variant, Variant> &entry : dictionary) {
				if (has_object(entry.key, p_depth + 1) || has_object(entry.value, p_depth + 1)) {
					return true;
				}
			}
		} break;
		default:
			break;
	}
	return false;
}

// A double as a float without undefined behavior: out of range becomes infinity.
static float to_float(double p_value) {
	if (p_value > FLT_MAX) {
		return INFINITY;
	}
	if (p_value < -FLT_MAX) {
		return -INFINITY;
	}
	return float(p_value);
}

// Writing.

struct Writer {
	LocalVector<uint8_t> data;
	// With a file the data is stored at the end of a row once it holds FLUSH_SIZE bytes: the file has no size limit.
	Ref<FileAccess> file;
	// Set when the file would get larger than MAX_WRITE_SIZE; nothing is written after it.
	bool overflow = false;
	uint8_t spare[8] = {};

	static constexpr uint32_t FLUSH_SIZE = 65536;
	void flush(bool p_force) {
		if (file.is_valid() && !overflow && (p_force || data.size() >= FLUSH_SIZE) && !data.is_empty()) {
			file->store_buffer(data.ptr(), data.size());
			data.clear();
		}
	}

	// The returned pointer is valid until the next write. On overflow: `spare` for small sizes, else null.
	uint8_t *grow(uint64_t p_size) {
		if (overflow || data.size() + p_size > MAX_WRITE_SIZE) {
			overflow = true;
			return p_size <= sizeof(spare) ? spare : nullptr;
		}
		const uint32_t start = data.size();
		data.resize(start + p_size);
		return data.ptr() + start;
	}
	void put_8(uint8_t p_value) { *grow(1) = p_value; }
	void put_16(uint16_t p_value) { encode_uint16(p_value, grow(2)); }
	void put_32(uint32_t p_value) { encode_uint32(p_value, grow(4)); }
	void put_64(uint64_t p_value) { encode_uint64(p_value, grow(8)); }
	void put_string(const String &p_text) {
		const CharString utf8 = p_text.utf8();
		put_32(utf8.length());
		uint8_t *target = grow(utf8.length());
		if (target != nullptr && utf8.length() > 0) {
			memcpy(target, utf8.get_data(), utf8.length());
		}
	}
	// A bitmap of `p_count` bits, all clear; returns the offset of its first byte.
	uint32_t put_bitmap(int64_t p_count) {
		const uint32_t start = data.size();
		const uint64_t size = (p_count + 7) / 8;
		uint8_t *target = grow(size);
		if (target != nullptr && !overflow) {
			memset(target, 0, size);
		}
		return start;
	}
	void set_bit(uint32_t p_start, int64_t p_index) {
		if (!overflow) {
			data[p_start + p_index / 8] |= 1 << (p_index % 8);
		}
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
					encode_float(to_float(double(p_value)), grow(4));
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
				if (has_object(p_value)) {
					r_error = vformat("A cell of the column '%s' holds an object; the binary format stores no objects.", p_column.name);
					return ERR_INVALID_DATA;
				}
				int length = 0;
				const Error err = encode_variant(p_value, nullptr, length, false);
				if (err != OK) {
					r_error = vformat("A cell of the column '%s' cannot be encoded.", p_column.name);
					return err;
				}
				put_32(length);
				uint8_t *target = grow(length);
				if (target != nullptr && !overflow) {
					encode_variant(p_value, target, length, false);
				}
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

// Writes the table into `r_writer`: into memory (up to MAX_WRITE_SIZE), or with a file in the writer row by row. Reads every
// row of the source in order, twice at most (the number sizes first, then the cells), so a source that streams its rows
// (the paged view of the Data Table) reads its file twice, not once per column.
static Error write_table(const DataTableRowSource &p_source, DataTableCodecContext &r_context, Writer &r_writer) {
	const SerializerOptions::TableLayout layout = r_context.options->get_binary_layout();
	const bool raw = layout == SerializerOptions::TABLE_LAYOUT_RAW;
	const int column_count = p_source.get_column_count();
	// A table without columns has no rows in the file.
	const int row_count = column_count > 0 ? p_source.get_row_count() : 0;
	LocalVector<Column> columns;
	columns.resize(column_count);
	LocalVector<int> nullable;
	uint32_t flags = FLAG_HAS_NAMES | (layout == SerializerOptions::TABLE_LAYOUT_COLUMNS ? uint32_t(FLAG_COLUMN_MAJOR) : 0u);
	Variant value;
	// Numbers are 32-bit only when no value changes.
	LocalVector<uint8_t> int32;
	LocalVector<uint8_t> float32;
	int32.resize(column_count);
	float32.resize(column_count);
	for (int column = 0; column < column_count; column++) {
		Column &info = columns[column];
		info.name = p_source.get_column_name(column);
		info.type = p_source.get_column_type(column);
		if (info.type == Variant::OBJECT) {
			r_context.error = vformat("The column '%s' holds objects; the binary format stores no objects.", info.name);
			return ERR_INVALID_DATA;
		}
		int32[column] = info.type == Variant::INT;
		float32[column] = info.type == Variant::FLOAT;
		if (raw) {
			info.flags = COLUMN_INT32 | COLUMN_FLOAT32;
		}
	}
	if (!raw) {
		for (int row = 0; row < row_count; row++) {
			for (int column = 0; column < column_count; column++) {
				if (!p_source.get_cell(row, column, value)) {
					columns[column].flags |= COLUMN_NULLABLE;
				} else if (int32[column] && is_number(value)) {
					const int64_t number = value;
					int32[column] = number >= INT32_MIN && number <= INT32_MAX;
				} else if (float32[column] && is_number(value)) {
					const double number = value;
					float32[column] = Math::is_nan(number) || Math::is_inf(number) || (Math::abs(number) <= FLT_MAX && double(float(number)) == number);
				}
			}
		}
		for (int column = 0; column < column_count; column++) {
			Column &info = columns[column];
			info.flags |= (int32[column] ? COLUMN_INT32 : 0) | (float32[column] ? COLUMN_FLOAT32 : 0) | (info.name == r_context.key_column ? COLUMN_KEY : 0);
			if (info.flags & COLUMN_NULLABLE) {
				flags |= FLAG_HAS_ABSENT;
				nullable.push_back(column);
			}
		}
	}

	Writer &writer = r_writer;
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
		// A column after the other: the whole file is in memory (r_writer has no file).
		for (int column = 0; column < column_count && err == OK && !writer.overflow; column++) {
			if (columns[column].flags & COLUMN_NULLABLE) {
				const uint32_t start = writer.put_bitmap(row_count);
				for (int row = 0; row < row_count; row++) {
					if (!p_source.get_cell(row, column, value)) {
						writer.set_bit(start, row);
					}
				}
			}
			for (int row = 0; row < row_count && err == OK && !writer.overflow; row++) {
				if (p_source.get_cell(row, column, value)) {
					err = writer.put_cell(columns[column], value, r_context.error);
				}
			}
		}
	} else {
		for (int row = 0; row < row_count && err == OK && !writer.overflow; row++) {
			if (!nullable.is_empty()) {
				const uint32_t start = writer.put_bitmap(nullable.size());
				for (uint32_t i = 0; i < nullable.size(); i++) {
					if (!p_source.get_cell(row, nullable[i], value)) {
						writer.set_bit(start, i);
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
			writer.flush(false);
		}
	}
	if (err != OK) {
		return err;
	}
	if (writer.overflow) {
		r_context.error = writer.file.is_valid() ? "A row is larger than 2 GiB as a binary file." : "The table is larger than 2 GiB as a binary file.";
		return ERR_OUT_OF_MEMORY;
	}
	return OK;
}

static Error write_bytes(const DataTableRowSource &p_source, DataTableCodecContext &r_context, PackedByteArray &r_bytes) {
	Writer writer;
	const Error err = write_table(p_source, r_context, writer);
	if (err != OK) {
		return err;
	}
	r_bytes.resize(writer.data.size());
	if (!writer.data.is_empty()) {
		memcpy(r_bytes.ptrw(), writer.data.ptr(), writer.data.size());
	}
	return OK;
}

// Writes the file row by row through a small buffer (any size, also over 2 GiB), to `<path>.tmp` and renamed. The
// columns layout needs the whole file in memory: it stays below 2 GiB.
static Error write_file(const DataTableRowSource &p_source, DataTableCodecContext &r_context, const String &p_path) {
	const String temp_path = p_path + ".tmp";
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(temp_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		r_context.error = vformat("Cannot open \"%s\" for writing.", temp_path);
		return err;
	}
	const bool whole = r_context.options->get_binary_layout() == SerializerOptions::TABLE_LAYOUT_COLUMNS;
	Writer writer;
	if (!whole) {
		writer.file = file;
	}
	err = write_table(p_source, r_context, writer);
	if (err == OK) {
		if (whole) {
			file->store_buffer(writer.data.ptr(), writer.data.size());
		} else {
			writer.flush(true);
		}
	}
	writer.file.unref();
	file->flush();
	const Error file_error = file->get_error();
	file.unref();
	if (err == OK && file_error != OK && file_error != ERR_FILE_EOF) {
		r_context.error = vformat("Cannot write \"%s\".", temp_path);
		err = ERR_FILE_CANT_WRITE;
	}
	if (err != OK) {
		DirAccess::remove_absolute(temp_path);
		return err;
	}
	if (DirAccess::rename_absolute(temp_path, p_path) != OK) {
		DirAccess::remove_absolute(temp_path);
		r_context.error = vformat("Cannot rename \"%s\" to \"%s\".", temp_path, p_path);
		return ERR_FILE_CANT_WRITE;
	}
	return OK;
}

// Reading.

// A forward reader with bounds checks over a file, through one reused chunk buffer, or over memory. A read first asks
// ensure() for the bytes it needs; the pointer is valid until the next ensure(), read(), skip() or seek().
class Stream {
	static constexpr uint32_t DEFAULT_CHUNK = 65536;

	Ref<FileAccess> file;
	LocalVector<uint8_t> buffer;
	// The bytes at `data` are the file from `base` on (a file: the buffer, memory: the whole input).
	const uint8_t *data = nullptr;
	uint64_t base = 0;
	uint64_t size = 0;
	uint64_t pos = 0;
	// The end of what may be read, as an offset.
	uint64_t end = 0;
	uint32_t chunk = DEFAULT_CHUNK;

	bool _fill(uint64_t p_size) {
		if (file.is_null() || p_size > remaining()) {
			return false;
		}
		const uint64_t keep = size - pos;
		if (keep > 0 && pos > 0) {
			memmove(buffer.ptr(), buffer.ptr() + pos, keep);
		}
		base += pos;
		pos = 0;
		size = keep;
		const uint64_t capacity = MAX(uint64_t(chunk), p_size);
		if (buffer.size() < capacity) {
			buffer.resize(capacity);
		}
		data = buffer.ptr();
		const uint64_t want = MIN(buffer.size() - keep, end - (base + keep));
		file->seek(base + keep);
		size = keep + file->get_buffer(buffer.ptr() + keep, want);
		return size >= p_size;
	}

public:
	void open_file(const Ref<FileAccess> &p_file, uint64_t p_begin, uint64_t p_end, uint32_t p_chunk = DEFAULT_CHUNK) {
		file = p_file;
		buffer.reset();
		data = nullptr;
		base = p_begin;
		size = 0;
		pos = 0;
		end = p_end;
		chunk = p_chunk;
	}

	void open_memory(const uint8_t *p_data, uint64_t p_size, uint64_t p_begin, uint64_t p_end) {
		file = Ref<FileAccess>();
		buffer.reset();
		data = p_data;
		base = 0;
		size = p_size;
		pos = p_begin;
		end = p_end;
	}

	void reset() {
		file = Ref<FileAccess>();
		buffer.reset();
		data = nullptr;
		base = size = pos = end = 0;
	}

	void set_end(uint64_t p_end) { end = p_end; }
	_FORCE_INLINE_ uint64_t tell() const { return base + pos; }
	_FORCE_INLINE_ uint64_t remaining() const { return end - tell(); }
	_FORCE_INLINE_ bool ensure(uint64_t p_size) { return size - pos >= p_size || _fill(p_size); }
	_FORCE_INLINE_ const uint8_t *ptr() const { return data + pos; }
	_FORCE_INLINE_ void advance(uint64_t p_size) { pos += p_size; }

	// `p_offset` must not be after the end.
	void seek(uint64_t p_offset) {
		if (p_offset >= base && p_offset - base <= size) {
			pos = p_offset - base;
		} else {
			base = p_offset;
			size = 0;
			pos = 0;
		}
	}

	bool skip(uint64_t p_size) {
		if (p_size > remaining()) {
			return false;
		}
		seek(tell() + p_size);
		return true;
	}

	// Copies `p_size` bytes, however many chunks they span.
	bool read(uint8_t *r_target, uint64_t p_size) {
		if (p_size > remaining()) {
			return false;
		}
		while (p_size > 0) {
			if (size == pos && !_fill(1)) {
				return false;
			}
			const uint64_t count = MIN(p_size, size - pos);
			memcpy(r_target, data + pos, count);
			pos += count;
			r_target += count;
			p_size -= count;
		}
		return true;
	}
};

// The result of reading a cell: its bytes end before the file does, or they are no value.
enum CellResult {
	CELL_OK,
	CELL_ENDS,
	CELL_BAD,
};

// The size of a cell of a fixed-width column, 0 for the others (u32 length + bytes).
static uint64_t fixed_size(const Column &p_column) {
	switch (p_column.type) {
		case Variant::INT:
			return (p_column.flags & COLUMN_INT32) ? 4 : 8;
		case Variant::FLOAT:
			return (p_column.flags & COLUMN_FLOAT32) ? 4 : 8;
		case Variant::BOOL:
			return 1;
		default:
			return 0;
	}
}

// Reads the next cell of `p_column` and gives it to the sink as column `p_index`; a null sink skips it. Text goes to the
// sink as the bytes in the buffer, numbers as they are: no Variant, no allocation.
static CellResult read_cell(Stream &r_stream, const Column &p_column, int p_index, DataTableRowSink *r_sink) {
	const uint64_t width = fixed_size(p_column);
	if (width > 0) {
		if (!r_stream.ensure(width)) {
			return CELL_ENDS;
		}
		if (r_sink != nullptr) {
			const uint8_t *cell = r_stream.ptr();
			switch (p_column.type) {
				case Variant::INT:
					r_sink->set_int(p_index, width == 4 ? int64_t(int32_t(decode_uint32(cell))) : int64_t(decode_uint64(cell)));
					break;
				case Variant::FLOAT:
					r_sink->set_float(p_index, width == 4 ? double(decode_float(cell)) : decode_double(cell));
					break;
				default:
					r_sink->set_bool(p_index, cell[0] != 0);
					break;
			}
		}
		r_stream.advance(width);
		return CELL_OK;
	}
	if (!r_stream.ensure(4)) {
		return CELL_ENDS;
	}
	const uint32_t length = decode_uint32(r_stream.ptr());
	if (length > r_stream.remaining() - 4) {
		return CELL_ENDS;
	}
	if (r_sink == nullptr) {
		return r_stream.skip(4 + uint64_t(length)) ? CELL_OK : CELL_ENDS;
	}
	if (!r_stream.ensure(4 + uint64_t(length))) {
		return CELL_ENDS;
	}
	const uint8_t *cell = r_stream.ptr() + 4;
	if (p_column.type == Variant::STRING) {
		r_sink->set_text(p_index, (const char *)cell, length);
	} else {
		Variant value;
		if (length > INT32_MAX || decode_variant(value, cell, int(length), nullptr, false) != OK) {
			return CELL_BAD;
		}
		r_sink->set_cell(p_index, value);
	}
	r_stream.advance(4 + uint64_t(length));
	return CELL_OK;
}

// The number of absent rows in [p_from, p_to) of a bitmap (empty: none).
static int64_t count_absent(const LocalVector<uint8_t> &p_bits, int64_t p_from, int64_t p_to) {
	int64_t count = 0;
	if (!p_bits.is_empty()) {
		for (int64_t row = p_from; row < p_to; row++) {
			count += is_bit_set(p_bits.ptr(), row) ? 1 : 0;
		}
	}
	return count;
}

// Reads the rows one at a time from the file or the memory, through chunk buffers of a few KiB: memory is bounded by the
// columns, not by the rows.
// Row-major and RAW: one stream over the rows. Column-major: one stream per column, so a row decodes its cells from the
// column blocks without reading the file whole.
class Cursor : public DataTableRowCursor {
	// A column of a column-major file: its cells, which rows are absent, and where the cells of every INDEX_STEP-th row start.
	struct Part {
		Stream stream;
		LocalVector<uint8_t> absent;
		LocalVector<uint64_t> index;
	};

	Ref<FileAccess> file;
	const uint8_t *memory = nullptr;
	uint64_t length = 0;
	LocalVector<Column> columns;
	// The columns with a bit in the bitmap of a row (row-major), and the bitmap of the row being read.
	LocalVector<int> nullable;
	LocalVector<uint8_t> bitmap;
	int64_t row_count = -1;
	int64_t row = 0;
	bool column_major = false;
	Stream stream;
	// Row-major: the file offsets of rows 0, INDEX_STEP, 2 * INDEX_STEP, ... that were reached.
	LocalVector<uint64_t> index;
	LocalVector<Part> parts;

	static Error _fail(DataTableCodecContext &r_context, const String &p_message, Error p_error = ERR_FILE_CORRUPT) {
		r_context.error = p_message;
		return p_error;
	}

	Error _cell_error(CellResult p_result, int p_column, DataTableCodecContext &r_context) const {
		if (p_result == CELL_ENDS) {
			return _fail(r_context, vformat("The file ends inside row %d.", row));
		}
		return _fail(r_context, vformat("A cell of the column '%s' in row %d cannot be decoded (objects are not read).", columns[p_column].name, row));
	}

	void _open_stream(Stream &r_stream, uint64_t p_begin, uint32_t p_chunk) const {
		if (file.is_valid()) {
			r_stream.open_file(file, p_begin, length, p_chunk);
		} else {
			r_stream.open_memory(memory, length, p_begin, length);
		}
	}

	Error _get_string(String &r_text, DataTableCodecContext &r_context) {
		if (!stream.ensure(4)) {
			return _fail(r_context, "The file ends inside the header.");
		}
		const uint32_t size = decode_uint32(stream.ptr());
		if (size > stream.remaining() - 4 || !stream.ensure(4 + uint64_t(size))) {
			return _fail(r_context, "The file ends inside the header.");
		}
		r_text = String::utf8((const char *)stream.ptr() + 4, size);
		stream.advance(4 + uint64_t(size));
		return OK;
	}

	// The next row of a row-major or RAW body; a null sink skips it.
	Error _read_streamed_row(DataTableRowSink *r_sink, DataTableCodecContext &r_context) {
		if (row % INDEX_STEP == 0 && uint64_t(row / INDEX_STEP) == index.size()) {
			index.push_back(stream.tell());
		}
		if (!bitmap.is_empty()) {
			if (!stream.ensure(bitmap.size())) {
				return _fail(r_context, vformat("The file ends inside row %d.", row));
			}
			memcpy(bitmap.ptr(), stream.ptr(), bitmap.size());
			stream.advance(bitmap.size());
		}
		if (r_sink) {
			r_sink->add_row();
		}
		uint32_t next_nullable = 0;
		for (uint32_t column = 0; column < columns.size(); column++) {
			if (next_nullable < nullable.size() && nullable[next_nullable] == int(column)) {
				const bool is_absent = is_bit_set(bitmap.ptr(), next_nullable);
				next_nullable++;
				if (is_absent) {
					continue;
				}
			}
			const CellResult result = read_cell(stream, columns[column], column, r_sink);
			if (result != CELL_OK) {
				return _cell_error(result, column, r_context);
			}
		}
		row++;
		return OK;
	}

	bool _is_absent(const Part &p_part, int64_t p_row) const {
		return !p_part.absent.is_empty() && is_bit_set(p_part.absent.ptr(), p_row);
	}

	// The next row of a column-major body.
	Error _read_column_row(DataTableRowSink *r_sink, DataTableCodecContext &r_context) {
		if (r_sink) {
			r_sink->add_row();
		}
		for (uint32_t column = 0; column < columns.size(); column++) {
			Part &part = parts[column];
			if (_is_absent(part, row)) {
				continue;
			}
			const CellResult result = read_cell(part.stream, columns[column], column, r_sink);
			if (result != CELL_OK) {
				return _cell_error(result, column, r_context);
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
		if (!stream.ensure(4)) {
			return _fail(r_context, "The file has no row count.");
		}
		row_count = decode_uint32(stream.ptr());
		stream.advance(4);
		// Every RAW row has a byte at least.
		if (uint64_t(row_count) > stream.remaining()) {
			return _fail(r_context, "The row count is larger than the file.");
		}
		return OK;
	}

	Error _read_header(DataTableCodecContext &r_context) {
		if (!stream.ensure(24) || memcmp(stream.ptr(), MAGIC, 4) != 0) {
			return _fail(r_context, "The file is no .gdtable file (no GDTB header).", ERR_FILE_UNRECOGNIZED);
		}
		const uint16_t major = decode_uint16(stream.ptr() + 4);
		const uint16_t minor = decode_uint16(stream.ptr() + 6);
		if (major > VERSION_MAJOR) {
			return _fail(r_context, vformat("The file is .gdtable version %d.%d; this build reads version %d.", major, minor, VERSION_MAJOR), ERR_FILE_UNRECOGNIZED);
		}
		const uint32_t flags = decode_uint32(stream.ptr() + 8);
		const uint32_t column_count = decode_uint32(stream.ptr() + 12);
		const uint32_t rows = decode_uint32(stream.ptr() + 16);
		stream.advance(20);
		String text;
		Error err = _get_string(text, r_context);
		if (err != OK) {
			return err;
		}
		if (!text.is_empty()) {
			r_context.table_name = text;
		}
		const bool names = flags & FLAG_HAS_NAMES;
		if (uint64_t(column_count) * (names ? 6 : 2) > stream.remaining()) {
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
			if (!stream.ensure(2)) {
				return _fail(r_context, "The file ends inside the columns.");
			}
			columns[i].name = text;
			const uint8_t type = stream.ptr()[0];
			if (type >= Variant::VARIANT_MAX || type == Variant::OBJECT) {
				return _fail(r_context, vformat("The column '%s' has the unsupported type %d.", text, type));
			}
			columns[i].type = Variant::Type(type);
			columns[i].flags = stream.ptr()[1];
			stream.advance(2);
			if ((columns[i].flags & COLUMN_KEY) && r_context.key_column == StringName() && DataTable::is_key_type(columns[i].type)) {
				r_context.key_column = columns[i].name;
			}
			if ((flags & FLAG_HAS_ABSENT) && (columns[i].flags & COLUMN_NULLABLE)) {
				nullable.push_back(i);
			}
		}
		if (rows == STREAMED) {
			if (flags & FLAG_COLUMN_MAJOR) {
				return _fail(r_context, "A column-major file needs its row count.");
			}
			if (column_count == 0) {
				return _fail(r_context, "A streamed file needs columns.");
			}
			return OK;
		}
		row_count = rows;
		// A table without columns has no rows. A row-major row has a byte at least (a bitmap or a cell); a column-major
		// column a bit per row at least (the bitmap); each column is checked again when it is opened.
		const uint64_t limit = column_count == 0 ? 0 : ((flags & FLAG_COLUMN_MAJOR) ? stream.remaining() * 8 : stream.remaining());
		if (uint64_t(rows) > limit) {
			return _fail(r_context, "The row count is larger than the file.");
		}
		column_major = flags & FLAG_COLUMN_MAJOR;
		return column_major ? _open_columns(r_context) : OK;
	}

	// Finds where every column of a column-major file starts and ends: fixed-width cells by arithmetic, the others by
	// reading their lengths. A column that is longer than the file fails here, before any row is read.
	Error _open_columns(DataTableCodecContext &r_context) {
		const uint32_t count = columns.size();
		parts.resize(count);
		const uint32_t chunk = CLAMP((1u << 20) / MAX(count, 1u), 4096u, 65536u);
		uint64_t offset = stream.tell();
		uint32_t next_nullable = 0;
		for (uint32_t column = 0; column < count; column++) {
			Part &part = parts[column];
			_open_stream(part.stream, offset, chunk);
			uint64_t present = row_count;
			if (next_nullable < nullable.size() && nullable[next_nullable] == int(column)) {
				next_nullable++;
				part.absent.resize((row_count + 7) / 8);
				if (!part.stream.read(part.absent.ptr(), part.absent.size())) {
					return _fail(r_context, vformat("The file ends inside the column '%s'.", columns[column].name));
				}
				present -= count_absent(part.absent, 0, row_count);
			}
			const uint64_t start = part.stream.tell();
			const uint64_t width = fixed_size(columns[column]);
			if (width > 0) {
				if (present * width > part.stream.remaining()) {
					return _fail(r_context, vformat("The cells of the column '%s' are larger than the file.", columns[column].name));
				}
				uint64_t before = 0;
				for (int64_t first = 0; first < row_count; first += INDEX_STEP) {
					part.index.push_back(start + before * width);
					before += uint64_t(MIN(int64_t(INDEX_STEP), row_count - first) - count_absent(part.absent, first, MIN(first + INDEX_STEP, row_count)));
				}
				offset = start + present * width;
			} else {
				for (int64_t i = 0; i < row_count; i++) {
					if (i % INDEX_STEP == 0) {
						part.index.push_back(part.stream.tell());
					}
					if (!_is_absent(part, i) && read_cell(part.stream, columns[column], 0, nullptr) != CELL_OK) {
						return _fail(r_context, vformat("The cells of the column '%s' are larger than the file.", columns[column].name));
					}
				}
				offset = part.stream.tell();
			}
			part.stream.set_end(offset);
			part.stream.seek(start);
		}
		return OK;
	}

public:
	// Reads from `p_file`, or from the `p_size` bytes at `p_data` (which must outlive the cursor).
	Error open(const Ref<FileAccess> &p_file, const uint8_t *p_data, uint64_t p_size, DataTableCodecContext &r_context) {
		file = p_file;
		memory = p_data;
		length = p_file.is_valid() ? p_file->get_length() : p_size;
		_open_stream(stream, 0, 65536);
		const bool raw = r_context.options->get_binary_layout() == SerializerOptions::TABLE_LAYOUT_RAW;
		const Error err = raw ? _read_raw_header(r_context) : _read_header(r_context);
		if (err != OK) {
			close();
		} else if (!column_major) {
			index.push_back(stream.tell());
			bitmap.resize((nullable.size() + 7) / 8);
		}
		return err;
	}

	void close() {
		file = Ref<FileAccess>();
		memory = nullptr;
		stream.reset();
		parts.clear();
		bitmap.reset();
		index.clear();
		row_count = 0;
		row = 0;
	}

	virtual int get_column_count() const override { return columns.size(); }
	virtual StringName get_column_name(int p_column) const override { return columns[p_column].name; }
	virtual Variant::Type get_column_type(int p_column) const override { return columns[p_column].type; }
	virtual int64_t get_row_count() const override { return row_count; }

	virtual bool is_eof() const override {
		if (row_count >= 0) {
			return row >= row_count;
		}
		return stream.remaining() == 0;
	}

	virtual Error read_row(DataTableRowSink &r_sink, DataTableCodecContext &r_context) override {
		if (is_eof()) {
			return ERR_FILE_EOF;
		}
		return column_major ? _read_column_row(&r_sink, r_context) : _read_streamed_row(&r_sink, r_context);
	}

	// A row after the end is ERR_PARAMETER_RANGE_ERROR and keeps the current row; an error of the file is returned as is.
	virtual Error seek_row(int64_t p_row, DataTableCodecContext &r_context) override {
		if (p_row < 0 || (row_count >= 0 && p_row > row_count)) {
			return _fail(r_context, vformat("Row %d is outside the %d rows.", p_row, row_count), ERR_PARAMETER_RANGE_ERROR);
		}
		if (column_major) {
			// Every column jumps to the closest indexed row, then skips its cells up to the row.
			for (uint32_t column = 0; column < columns.size() && p_row != row; column++) {
				Part &part = parts[column];
				const int64_t entry = MIN(p_row / INDEX_STEP, int64_t(part.index.size()) - 1);
				part.stream.seek(part.index[entry]);
				for (int64_t i = entry * INDEX_STEP; i < p_row; i++) {
					if (!_is_absent(part, i)) {
						const CellResult result = read_cell(part.stream, columns[column], 0, nullptr);
						if (result != CELL_OK) {
							row = i;
							return _cell_error(result, column, r_context);
						}
					}
				}
			}
			row = p_row;
			return OK;
		}
		const int64_t start = row;
		// Jump back, or forward past a whole step, to the closest indexed row; then skip.
		const int64_t entry = MIN(p_row / INDEX_STEP, int64_t(index.size()) - 1);
		if (p_row < row || entry * INDEX_STEP > row) {
			stream.seek(index[entry]);
			row = entry * INDEX_STEP;
		}
		while (row < p_row) {
			if (is_eof()) {
				// A streamed file ended before the row: back to where the cursor was.
				const Error err = seek_row(start, r_context);
				if (err != OK) {
					return err;
				}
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
	virtual void set_int(int p_column, int64_t p_value) override { sink.set_int(indices[p_column], p_value); }
	virtual void set_float(int p_column, double p_value) override { sink.set_float(indices[p_column], p_value); }
	virtual void set_bool(int p_column, bool p_value) override { sink.set_bool(indices[p_column], p_value); }
	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override { sink.set_text(indices[p_column], p_utf8, p_length); }
	virtual void reserve_rows(int64_t p_rows) override { sink.reserve_rows(p_rows); }

	explicit MappedSink(DataTableRowSink &p_sink) :
			sink(p_sink) {}
};

static Error read_all(const Ref<FileAccess> &p_file, const uint8_t *p_data, uint64_t p_size, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Cursor cursor;
	Error err = cursor.open(p_file, p_data, p_size, r_context);
	if (err != OK) {
		return err;
	}
	MappedSink mapped(r_sink);
	for (int column = 0; column < cursor.get_column_count(); column++) {
		mapped.indices.push_back(r_sink.add_column(cursor.get_column_name(column), cursor.get_column_type(column)));
	}
	if (cursor.get_row_count() >= 0) {
		// A row has a byte at least: a count beyond the file is no reason to reserve.
		r_sink.reserve_rows(MIN(cursor.get_row_count(), int64_t(p_file.is_valid() ? p_file->get_length() : p_size)));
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
	return read_all(file, nullptr, 0, r_context, r_sink);
}

static Error read_bytes(const PackedByteArray &p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	return read_all(Ref<FileAccess>(), p_bytes.ptr(), p_bytes.size(), r_context, r_sink);
}

static DataTableRowCursor *open_cursor(const String &p_path, DataTableCodecContext &r_context) {
	Error err = OK;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &err);
	if (file.is_null()) {
		r_context.error = vformat("Cannot open \"%s\".", p_path);
		return nullptr;
	}
	Cursor *cursor = memnew(Cursor);
	if (cursor->open(file, nullptr, 0, r_context) != OK) {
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
	binary.write_file = &DataTableBinary::write_file;
	binary.read_file = &DataTableBinary::read_file;
	binary.open_cursor = &DataTableBinary::open_cursor;
	register_codec(FORMAT_BINARY, binary);
}
