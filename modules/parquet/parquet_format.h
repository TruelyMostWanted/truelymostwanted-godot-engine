/**************************************************************************/
/*  parquet_format.h                                                      */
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

#pragma once

#include "core/io/file_access.h"
#include "core/string/string_name.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

#include <initializer_list>

// The end of a Parquet file (#2219): which columns and groups it has and where their bytes are.

// A top-level field of the table. A field with fields or lists inside is one column that cannot be read.
struct ParquetColumn {
	StringName name;
	// A `Variant::Type`; 0 = the engine cannot read this column.
	uint8_t value_type = 0;
	// The number of the type in the file.
	uint8_t physical_type = 0;
	// The field of `LogicalType` in the file (1 = text); 0 = none.
	uint8_t logical_type = 0;
	bool can_be_missing = false;
};

// The values of one column in one group. Places count from the start of the file.
struct ParquetColumnPart {
	int64_t values_offset = 0;
	// 0 = no dictionary.
	int64_t dictionary_offset = 0;
	int64_t packed_size = 0;
	int64_t value_count = 0;
	// A `ParquetOptions::CompressionKind`, not the number in the file.
	uint8_t compression = 0;
};

struct ParquetGroup {
	int64_t first_record = 0;
	int64_t record_count = 0;
	// One part per column. Empty (all 0) if the column is nested, encrypted, in another file or packed in an unknown way,
	// and in a group without records.
	LocalVector<ParquetColumnPart> parts;
};

// The last 8 bytes of the file. Read and written byte by byte, never by a cast (little-endian on every platform).
struct ParquetFileEnd {
	uint32_t footer_size = 0;
	char magic[4] = {};
};

// The sizes of the data model; pointers have 4 bytes on the web.
static_assert(sizeof(void *) != 8 || sizeof(ParquetColumn) == 16);
static_assert(sizeof(void *) != 8 || sizeof(ParquetColumnPart) == 40);
static_assert(sizeof(void *) != 8 || sizeof(ParquetGroup) == 32);
static_assert(sizeof(ParquetFileEnd) == 8);

struct ParquetFooter {
	LocalVector<ParquetColumn> columns;
	LocalVector<ParquetGroup> groups;
	int64_t record_count = 0;
	// The group size of the writer, stored in the entry `truely.records_per_group`; 0 = the file has no valid one.
	int32_t records_per_group = 0;
	// Per column why it cannot be read, as the end of a sentence (`holds nested values`); empty = it can be read.
	LocalVector<String> unreadable;
	// Only for writing: the size of each part before it was packed, group after group.
	LocalVector<int64_t> unpacked_sizes;

	void clear();
};

// How the values of a page are stored, by the number in the file.
enum ParquetEncoding {
	ENCODING_PLAIN = 0,
	ENCODING_PLAIN_DICTIONARY = 2,
	ENCODING_RLE = 3,
	ENCODING_BIT_PACKED = 4,
	ENCODING_RLE_DICTIONARY = 8,
};

// The compact protocol of Apache Thrift, in which a Parquet file stores its footer and the headers of its pages.
enum ParquetThriftType : uint8_t {
	PARQUET_THRIFT_STOP = 0,
	PARQUET_THRIFT_TRUE = 1,
	PARQUET_THRIFT_FALSE = 2,
	PARQUET_THRIFT_I8 = 3,
	PARQUET_THRIFT_I16 = 4,
	PARQUET_THRIFT_I32 = 5,
	PARQUET_THRIFT_I64 = 6,
	PARQUET_THRIFT_DOUBLE = 7,
	PARQUET_THRIFT_BINARY = 8,
	PARQUET_THRIFT_LIST = 9,
	PARQUET_THRIFT_SET = 10,
	PARQUET_THRIFT_MAP = 11,
	PARQUET_THRIFT_STRUCT = 12,
	PARQUET_THRIFT_UUID = 13,
};

// The current field of a struct that is being read; one per struct, because the numbers count on from field to field.
struct ParquetThriftField {
	int16_t id = 0;
	// A bool has no byte of its own: the type says the value.
	uint8_t type = PARQUET_THRIFT_STOP;
	uint32_t seen = 0;

	bool has(int p_id) const { return (seen & (1U << p_id)) != 0; }
};

// Reads bytes nobody can trust. After the first failure every call returns 0 or false, so a caller checks once at the end.
class ParquetThriftReader {
	static constexpr int MAX_DEPTH = 32;

	const uint8_t *data = nullptr;
	uint64_t size = 0;
	uint64_t position = 0;
	bool failed = false;
	String message;

	// The only place that hands out bytes.
	bool _take(uint64_t p_count, const uint8_t *&r_bytes);
	uint64_t _read_list_head(uint8_t &r_item_type);
	void _skip(uint8_t p_type, int p_depth, bool p_in_list);

public:
	bool is_failed() const { return failed; }
	String get_message() const { return message; }
	uint64_t get_position() const { return position; }
	void seek(uint64_t p_position);
	// Keeps the first reason.
	void fail(const String &p_message = String());

	// The next field of a struct; false at its end and after a failure.
	bool next_field(ParquetThriftField &r_field);
	// Fails unless all these fields (below 32) were in the struct.
	void require(const ParquetThriftField &p_field, std::initializer_list<int> p_ids);
	// Fails unless the field has this type.
	bool expect(const ParquetThriftField &p_field, ParquetThriftType p_type);

	uint64_t read_varint();
	int64_t read_i64();
	int32_t read_i32();
	int64_t read_i64(const ParquetThriftField &p_field);
	int32_t read_i32(const ParquetThriftField &p_field);
	bool read_bool(const ParquetThriftField &p_field);
	// Text a `String` can hold, else a failure; never prints.
	String read_text(const ParquetThriftField &p_field);
	// The next bytes as they are; null after a failure.
	const uint8_t *read_bytes(uint64_t p_count) {
		const uint8_t *bytes = nullptr;
		return _take(p_count, bytes) ? bytes : nullptr;
	}
	// The number of items, at most the bytes left. Never reserve it: an item in memory is larger than one in the file.
	uint64_t read_list(const ParquetThriftField &p_field, ParquetThriftType p_item_type);
	void skip(const ParquetThriftField &p_field);

	ParquetThriftReader(const uint8_t *p_data, uint64_t p_size) :
			data(p_data), size(p_size) {}
};

// Appends one struct to `bytes`: its fields in rising order, then `end_struct()`.
class ParquetThriftWriter {
	LocalVector<uint8_t> &bytes;
	// The last field number of each open struct.
	LocalVector<int> last_ids;

	void _write_field(int p_id, uint8_t p_type);

public:
	void write_varint(uint64_t p_value);
	void write_i64(int64_t p_value);
	void write_text(const CharString &p_text);

	void write_i32(int p_id, int32_t p_value);
	void write_i64(int p_id, int64_t p_value);
	void write_bool(int p_id, bool p_value);
	void write_text(int p_id, const CharString &p_text);
	// The items follow: `write_i64()` for numbers, `write_text()`, or `begin_item()` for structs.
	void begin_list(int p_id, ParquetThriftType p_item_type, uint32_t p_count);
	void begin_struct(int p_id);
	void begin_item();
	void end_struct();

	explicit ParquetThriftWriter(LocalVector<uint8_t> &r_bytes);
};

namespace ParquetFormat {
// The largest footer, page and dictionary that is read.
inline constexpr int64_t MAX_BLOCK_SIZE = 64 * 1024 * 1024;

// A column as this engine writes it. `value_type` stays 0 for a type that has no column type.
ParquetColumn make_column(const StringName &p_name, Variant::Type p_type, bool p_can_be_missing = true);
// The name in the format; the number if it has none.
String get_encoding_name(int p_encoding);
// True for UTF-8 that a `String` takes without printing or losing something; a zero byte would end the text.
bool is_valid_text(const uint8_t *p_bytes, uint64_t p_size);

// Reads the columns and groups. A column the engine cannot read is no error: `unreadable` has the reason.
// ERR_FILE_UNRECOGNIZED (no Parquet file), ERR_FILE_CORRUPT (cut or broken), ERR_OUT_OF_MEMORY (a footer above 64 MiB).
// On an error the footer is empty and `r_message` has the reason, without the path.
Error read_file_end(const Ref<FileAccess> &p_file, ParquetFooter &r_footer, String &r_message);
// A number for the size of the file and the bytes read_file_end() reads: another number is another file.
uint32_t hash_file_end(const Ref<FileAccess> &p_file);
// Appends footer, footer size and magic. The caller writes the magic at the start of the file.
// ERR_INVALID_PARAMETER for a column type or compression that is not written, for a name that is no valid text and when the
// numbers of parts and columns differ; ERR_OUT_OF_MEMORY for a footer that could not be read again. Then nothing is appended.
Error encode_file_end(const ParquetFooter &p_footer, LocalVector<uint8_t> &r_bytes);
} //namespace ParquetFormat
