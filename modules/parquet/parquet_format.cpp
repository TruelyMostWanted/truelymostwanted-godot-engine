/**************************************************************************/
/*  parquet_format.cpp                                                    */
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

#include "parquet_format.h"

#include "parquet_options.h"

#include "core/io/marshalls.h"
#include "core/templates/hash_set.h"

static constexpr char PARQUET_MAGIC[4] = { 'P', 'A', 'R', '1' };
static constexpr int64_t FILE_END_SIZE = 8;
// Our entry in the list of keys and texts at the end of a file.
static constexpr char GROUP_SIZE_KEY[] = "truely.records_per_group";

enum ParquetPhysicalType {
	PHYSICAL_BOOLEAN = 0,
	PHYSICAL_INT64 = 2,
	PHYSICAL_DOUBLE = 5,
	PHYSICAL_BYTE_ARRAY = 6,
};

enum ParquetRepetition {
	REPETITION_REQUIRED = 0,
	REPETITION_OPTIONAL = 1,
	REPETITION_REPEATED = 2,
};

static constexpr int LOGICAL_TEXT = 1;
static constexpr int CONVERTED_TEXT = 0;

// The names of the format, by their number in the file.
static constexpr const char *PHYSICAL_NAMES[] = { "BOOLEAN", "INT32", "INT64", "INT96", "FLOAT", "DOUBLE", "BYTE_ARRAY", "FIXED_LEN_BYTE_ARRAY" };
static constexpr const char *LOGICAL_NAMES[] = { nullptr, "STRING", "MAP", "LIST", "ENUM", "DECIMAL", "DATE", "TIME", "TIMESTAMP", nullptr, "INTEGER", "UNKNOWN", "JSON", "BSON", "UUID", "FLOAT16", "VARIANT", "GEOMETRY", "GEOGRAPHY" };
static constexpr const char *CONVERTED_NAMES[] = { "UTF8", "MAP", "MAP_KEY_VALUE", "LIST", "ENUM", "DECIMAL", "DATE", "TIME_MILLIS", "TIME_MICROS", "TIMESTAMP_MILLIS", "TIMESTAMP_MICROS", "UINT_8", "UINT_16", "UINT_32", "UINT_64", "INT_8", "INT_16", "INT_32", "INT_64", "JSON", "BSON", "INTERVAL" };
static constexpr const char *COMPRESSION_NAMES[] = { "UNCOMPRESSED", "SNAPPY", "GZIP", "LZO", "BROTLI", "LZ4", "ZSTD", "LZ4_RAW" };
static constexpr const char *ENCODING_NAMES[] = { "PLAIN", nullptr, "PLAIN_DICTIONARY", "RLE", "BIT_PACKED", "DELTA_BINARY_PACKED", "DELTA_LENGTH_BYTE_ARRAY", "DELTA_BYTE_ARRAY", "RLE_DICTIONARY", "BYTE_STREAM_SPLIT" };

template <int N>
static String _name_of(const char *const (&p_names)[N], int p_number) {
	return p_number >= 0 && p_number < N && p_names[p_number] ? String(p_names[p_number]) : itos(p_number);
}

// The types that are read and written.
struct ParquetTypeRow {
	Variant::Type value_type;
	int physical_type;
	int logical_type;
};
static constexpr ParquetTypeRow TYPE_ROWS[] = {
	{ Variant::BOOL, PHYSICAL_BOOLEAN, 0 },
	{ Variant::INT, PHYSICAL_INT64, 0 },
	{ Variant::FLOAT, PHYSICAL_DOUBLE, 0 },
	{ Variant::STRING, PHYSICAL_BYTE_ARRAY, LOGICAL_TEXT },
	{ Variant::PACKED_BYTE_ARRAY, PHYSICAL_BYTE_ARRAY, 0 },
};

static const ParquetTypeRow *_find_type(int p_value_type) {
	for (const ParquetTypeRow &row : TYPE_ROWS) {
		if (row.value_type == p_value_type) {
			return &row;
		}
	}
	return nullptr;
}

// The number in the file of each `ParquetOptions::CompressionKind`.
static constexpr int FILE_COMPRESSIONS[] = { 0, 6, 2 };
static_assert(ParquetOptions::COMPRESSION_NONE == 0 && ParquetOptions::COMPRESSION_ZSTD == 1 && ParquetOptions::COMPRESSION_GZIP == 2);

// -1 if it cannot be unpacked.
static int _find_compression(int p_file_number) {
	for (int i = 0; i < int(std_size(FILE_COMPRESSIONS)); i++) {
		if (FILE_COMPRESSIONS[i] == p_file_number) {
			return i;
		}
	}
	return -1;
}

void ParquetFooter::clear() {
	columns.clear();
	groups.clear();
	record_count = 0;
	records_per_group = 0;
	unreadable.clear();
	unpacked_sizes.clear();
}

// ParquetThriftReader

bool ParquetThriftReader::_take(uint64_t p_count, const uint8_t *&r_bytes) {
	if (failed || p_count > size - position) {
		fail();
		return false;
	}
	r_bytes = data + position;
	position += p_count;
	return true;
}

void ParquetThriftReader::seek(uint64_t p_position) {
	if (p_position > size) {
		fail();
	} else {
		position = p_position;
	}
}

void ParquetThriftReader::fail(const String &p_message) {
	if (!failed) {
		failed = true;
		message = p_message.is_empty() ? vformat("wrong bytes at %d", int64_t(position)) : p_message;
	}
}

bool ParquetThriftReader::next_field(ParquetThriftField &r_field) {
	const uint8_t *head = nullptr;
	if (!_take(1, head) || *head == PARQUET_THRIFT_STOP) {
		return false;
	}
	const int step = *head >> 4;
	const int64_t id = step > 0 ? r_field.id + step : read_i64();
	r_field.type = *head & 0x0F;
	if (r_field.type == PARQUET_THRIFT_STOP || r_field.type > PARQUET_THRIFT_UUID || id < INT16_MIN || id > INT16_MAX) {
		fail();
	}
	if (failed) {
		return false;
	}
	r_field.id = int16_t(id);
	if (id >= 0 && id < 32) {
		r_field.seen |= 1U << id;
	}
	return true;
}

void ParquetThriftReader::require(const ParquetThriftField &p_field, std::initializer_list<int> p_ids) {
	for (const int id : p_ids) {
		if (!p_field.has(id)) {
			fail(vformat("the required field %d is missing before %d", id, int64_t(position)));
			return;
		}
	}
}

bool ParquetThriftReader::expect(const ParquetThriftField &p_field, ParquetThriftType p_type) {
	if (p_field.type != p_type) {
		fail(vformat("the field %d has the wrong type at %d", int(p_field.id), int64_t(position)));
	}
	return !failed;
}

uint64_t ParquetThriftReader::read_varint() {
	uint64_t value = 0;
	for (int shift = 0; shift < 70; shift += 7) {
		const uint8_t *byte = nullptr;
		if (!_take(1, byte)) {
			return 0;
		}
		if (shift == 63 && *byte > 1) {
			break;
		}
		value |= uint64_t(*byte & 0x7F) << shift;
		if ((*byte & 0x80) == 0) {
			return value;
		}
	}
	fail();
	return 0;
}

int64_t ParquetThriftReader::read_i64() {
	const uint64_t value = read_varint();
	return int64_t((value >> 1) ^ ((value & 1) != 0 ? UINT64_MAX : 0));
}

int32_t ParquetThriftReader::read_i32() {
	const int64_t value = read_i64();
	if (value < INT32_MIN || value > INT32_MAX) {
		fail();
		return 0;
	}
	return int32_t(value);
}

int64_t ParquetThriftReader::read_i64(const ParquetThriftField &p_field) {
	return expect(p_field, PARQUET_THRIFT_I64) ? read_i64() : 0;
}

int32_t ParquetThriftReader::read_i32(const ParquetThriftField &p_field) {
	return expect(p_field, PARQUET_THRIFT_I32) ? read_i32() : 0;
}

bool ParquetThriftReader::read_bool(const ParquetThriftField &p_field) {
	if (p_field.type == PARQUET_THRIFT_FALSE) {
		return false;
	}
	return expect(p_field, PARQUET_THRIFT_TRUE);
}

String ParquetThriftReader::read_text(const ParquetThriftField &p_field) {
	if (!expect(p_field, PARQUET_THRIFT_BINARY)) {
		return String();
	}
	const uint64_t length = read_varint();
	const uint8_t *bytes = nullptr;
	if (!_take(length, bytes)) {
		return String();
	}
	if (length > uint64_t(INT32_MAX) || !ParquetFormat::is_valid_text(bytes, length)) {
		fail(vformat("the text before %d is not valid UTF-8", int64_t(position)));
		return String();
	}
	return String::utf8(reinterpret_cast<const char *>(bytes), int(length));
}

uint64_t ParquetThriftReader::_read_list_head(uint8_t &r_item_type) {
	const uint8_t *head = nullptr;
	if (!_take(1, head)) {
		return 0;
	}
	r_item_type = *head & 0x0F;
	const uint64_t count = (*head >> 4) == 15 ? read_varint() : uint64_t(*head >> 4);
	// Every item takes at least one byte.
	if (count > size - position) {
		fail();
	}
	return failed ? 0 : count;
}

uint64_t ParquetThriftReader::read_list(const ParquetThriftField &p_field, ParquetThriftType p_item_type) {
	if (!expect(p_field, PARQUET_THRIFT_LIST)) {
		return 0;
	}
	uint8_t item_type = PARQUET_THRIFT_STOP;
	const uint64_t count = _read_list_head(item_type);
	if (count > 0 && item_type != p_item_type) {
		fail();
		return 0;
	}
	return count;
}

void ParquetThriftReader::skip(const ParquetThriftField &p_field) {
	_skip(p_field.type, 0, false);
}

void ParquetThriftReader::_skip(uint8_t p_type, int p_depth, bool p_in_list) {
	if (p_depth > MAX_DEPTH) {
		fail(vformat("the values at %d are nested too deep", int64_t(position)));
		return;
	}
	const uint8_t *bytes = nullptr;
	switch (p_type) {
		case PARQUET_THRIFT_TRUE:
		case PARQUET_THRIFT_FALSE: {
			// Only in a list a bool has a byte.
			if (p_in_list) {
				_take(1, bytes);
			}
		} break;
		case PARQUET_THRIFT_I8: {
			_take(1, bytes);
		} break;
		case PARQUET_THRIFT_I16:
		case PARQUET_THRIFT_I32:
		case PARQUET_THRIFT_I64: {
			read_varint();
		} break;
		case PARQUET_THRIFT_DOUBLE: {
			_take(8, bytes);
		} break;
		case PARQUET_THRIFT_BINARY: {
			_take(read_varint(), bytes);
		} break;
		case PARQUET_THRIFT_LIST:
		case PARQUET_THRIFT_SET: {
			uint8_t item_type = PARQUET_THRIFT_STOP;
			const uint64_t count = _read_list_head(item_type);
			for (uint64_t i = 0; i < count && !failed; i++) {
				_skip(item_type, p_depth + 1, true);
			}
		} break;
		case PARQUET_THRIFT_MAP: {
			const uint64_t count = read_varint();
			if (count == 0 || !_take(1, bytes)) {
				break;
			}
			const uint8_t types = *bytes;
			for (uint64_t i = 0; i < count && !failed; i++) {
				_skip(types >> 4, p_depth + 1, true);
				_skip(types & 0x0F, p_depth + 1, true);
			}
		} break;
		case PARQUET_THRIFT_STRUCT: {
			ParquetThriftField field;
			while (next_field(field)) {
				_skip(field.type, p_depth + 1, false);
			}
		} break;
		case PARQUET_THRIFT_UUID: {
			_take(16, bytes);
		} break;
		default: {
			fail();
		} break;
	}
}

// ParquetThriftWriter

ParquetThriftWriter::ParquetThriftWriter(LocalVector<uint8_t> &r_bytes) :
		bytes(r_bytes) {
	last_ids.push_back(0);
}

void ParquetThriftWriter::_write_field(int p_id, uint8_t p_type) {
	int &last_id = last_ids[last_ids.size() - 1];
	const int step = p_id - last_id;
	if (step >= 1 && step <= 15) {
		bytes.push_back(uint8_t((step << 4) | p_type));
	} else {
		bytes.push_back(p_type);
		write_i64(p_id);
	}
	last_id = p_id;
}

void ParquetThriftWriter::write_varint(uint64_t p_value) {
	while (p_value >= 0x80) {
		bytes.push_back(uint8_t((p_value & 0x7F) | 0x80));
		p_value >>= 7;
	}
	bytes.push_back(uint8_t(p_value));
}

void ParquetThriftWriter::write_i64(int64_t p_value) {
	write_varint((uint64_t(p_value) << 1) ^ (p_value < 0 ? UINT64_MAX : 0));
}

void ParquetThriftWriter::write_text(const CharString &p_text) {
	write_varint(uint64_t(p_text.length()));
	for (int i = 0; i < p_text.length(); i++) {
		bytes.push_back(uint8_t(p_text[i]));
	}
}

void ParquetThriftWriter::write_i32(int p_id, int32_t p_value) {
	_write_field(p_id, PARQUET_THRIFT_I32);
	write_i64(p_value);
}

void ParquetThriftWriter::write_i64(int p_id, int64_t p_value) {
	_write_field(p_id, PARQUET_THRIFT_I64);
	write_i64(p_value);
}

void ParquetThriftWriter::write_bool(int p_id, bool p_value) {
	_write_field(p_id, p_value ? PARQUET_THRIFT_TRUE : PARQUET_THRIFT_FALSE);
}

void ParquetThriftWriter::write_text(int p_id, const CharString &p_text) {
	_write_field(p_id, PARQUET_THRIFT_BINARY);
	write_text(p_text);
}

void ParquetThriftWriter::begin_list(int p_id, ParquetThriftType p_item_type, uint32_t p_count) {
	_write_field(p_id, PARQUET_THRIFT_LIST);
	if (p_count < 15) {
		bytes.push_back(uint8_t((p_count << 4) | p_item_type));
	} else {
		bytes.push_back(uint8_t(0xF0 | p_item_type));
		write_varint(p_count);
	}
}

void ParquetThriftWriter::begin_struct(int p_id) {
	_write_field(p_id, PARQUET_THRIFT_STRUCT);
	begin_item();
}

void ParquetThriftWriter::begin_item() {
	last_ids.push_back(0);
}

void ParquetThriftWriter::end_struct() {
	bytes.push_back(uint8_t(PARQUET_THRIFT_STOP));
	last_ids.resize(last_ids.size() - 1);
}

// Reading the footer

// One entry of the flat list that describes the table, depth first.
struct ParquetSchemaElement {
	String name;
	// -1 = not in the file; 0 has a meaning in all of them.
	int physical_type = -1;
	int repetition = -1;
	int converted_type = -1;
	int logical_type = 0;
	int children = 0;
};

// A leaf of the table: every group has one chunk per leaf, also for the leaves inside a nested column.
struct ParquetSchemaLeaf {
	uint32_t column = 0;
	int physical_type = 0;
	bool nested = false;
};

// What a group says about one leaf.
struct ParquetChunkInfo {
	int physical_type = 0;
	int compression = 0;
	int64_t value_count = 0;
	int64_t packed_size = 0;
	int64_t values_offset = 0;
	int64_t dictionary_offset = 0;
	int first_encoding = -1;
	int unknown_encoding = -1;
	bool has_value_encoding = false;
	bool has_metadata = false;
	bool encrypted = false;
	bool in_other_file = false;
};

// A number that names something; never negative.
static int _read_enum(ParquetThriftReader &r_reader, const ParquetThriftField &p_field) {
	const int number = r_reader.read_i32(p_field);
	if (number < 0) {
		r_reader.fail();
		return 0;
	}
	return number;
}

// `LogicalType` is a struct with one field; its number is the type.
static int _read_logical_type(ParquetThriftReader &r_reader, const ParquetThriftField &p_field) {
	int type = 0;
	if (r_reader.expect(p_field, PARQUET_THRIFT_STRUCT)) {
		ParquetThriftField field;
		while (r_reader.next_field(field)) {
			type = field.id > 0 && field.id < 255 ? field.id : 255;
			r_reader.skip(field);
		}
	}
	return type;
}

static ParquetSchemaElement _read_schema_element(ParquetThriftReader &r_reader) {
	ParquetSchemaElement element;
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		switch (field.id) {
			case 1: {
				element.physical_type = _read_enum(r_reader, field);
			} break;
			case 3: {
				element.repetition = _read_enum(r_reader, field);
			} break;
			case 4: {
				element.name = r_reader.read_text(field);
			} break;
			case 5: {
				element.children = _read_enum(r_reader, field);
			} break;
			case 6: {
				element.converted_type = _read_enum(r_reader, field);
			} break;
			case 10: {
				element.logical_type = _read_logical_type(r_reader, field);
			} break;
			default: {
				r_reader.skip(field);
			} break;
		}
	}
	r_reader.require(field, { 4 });
	return element;
}

// Sets the types of a column without fields inside. Returns why it cannot be read, or an empty text.
static String _set_column_type(const ParquetSchemaElement &p_element, ParquetColumn &r_column) {
	int logical_type = p_element.logical_type;
	if (logical_type == 0 && p_element.converted_type == CONVERTED_TEXT) {
		logical_type = LOGICAL_TEXT;
	}
	r_column.physical_type = uint8_t(MIN(p_element.physical_type, 255));
	r_column.logical_type = uint8_t(logical_type);

	String type_name;
	if (logical_type > LOGICAL_TEXT) {
		type_name = _name_of(LOGICAL_NAMES, logical_type);
	} else if (logical_type == 0 && p_element.converted_type >= 0) {
		type_name = _name_of(CONVERTED_NAMES, p_element.converted_type);
	} else {
		for (const ParquetTypeRow &row : TYPE_ROWS) {
			if (row.physical_type == p_element.physical_type && row.logical_type == logical_type) {
				r_column.value_type = uint8_t(row.value_type);
				return String();
			}
		}
		type_name = _name_of(PHYSICAL_NAMES, p_element.physical_type);
	}
	return "holds values of the type " + type_name;
}

// Turns the flat list into one column per field of the table and the list of leaves.
static void _make_columns(ParquetThriftReader &r_reader, const LocalVector<ParquetSchemaElement> &p_schema, ParquetFooter &r_footer, LocalVector<ParquetSchemaLeaf> &r_leaves) {
	if (p_schema.is_empty()) {
		r_reader.fail("the list of columns is empty");
		return;
	}
	HashSet<StringName> names;
	uint32_t next = 1;
	for (int i = 0; i < p_schema[0].children; i++) {
		if (next >= p_schema.size()) {
			break;
		}
		const ParquetSchemaElement &top = p_schema[next];
		const bool nested = top.children > 0 || top.repetition == REPETITION_REPEATED;
		ParquetColumn column;
		column.name = top.name;
		column.can_be_missing = top.repetition != REPETITION_REQUIRED;

		// The field and all fields inside it.
		int64_t open = 1;
		while (open > 0 && next < p_schema.size()) {
			const ParquetSchemaElement &element = p_schema[next++];
			open += int64_t(element.children) - 1;
			if (element.repetition < 0 || element.repetition > REPETITION_REPEATED || (element.children == 0 && element.physical_type < 0)) {
				r_reader.fail(vformat("the column \"%s\" is not described completely", element.name));
				return;
			}
			if (element.children == 0) {
				r_leaves.push_back({ r_footer.columns.size(), element.physical_type, nested });
			}
		}
		if (open > 0) {
			// Fields are missing at the end of the list.
			next = 0;
			break;
		}

		String reason;
		if (nested) {
			column.logical_type = uint8_t(top.logical_type);
			reason = "holds nested values";
		} else {
			reason = _set_column_type(top, column);
		}
		if (names.has(column.name)) {
			if (reason.is_empty()) {
				reason = "has the name of another column";
			}
		} else {
			names.insert(column.name);
		}
		r_footer.columns.push_back(column);
		r_footer.unreadable.push_back(reason);
	}
	if (next != p_schema.size() || r_footer.columns.size() != uint32_t(p_schema[0].children)) {
		r_reader.fail("the list of columns does not have the length it says");
	}
}

static void _read_chunk_metadata(ParquetThriftReader &r_reader, ParquetChunkInfo &r_chunk) {
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		switch (field.id) {
			case 1: {
				r_chunk.physical_type = _read_enum(r_reader, field);
			} break;
			case 2: {
				const uint64_t count = r_reader.read_list(field, PARQUET_THRIFT_I32);
				for (uint64_t i = 0; i < count && !r_reader.is_failed(); i++) {
					const int encoding = r_reader.read_i32();
					if (i == 0) {
						r_chunk.first_encoding = encoding;
					}
					if (encoding == ENCODING_PLAIN || encoding == ENCODING_PLAIN_DICTIONARY || encoding == ENCODING_RLE_DICTIONARY) {
						r_chunk.has_value_encoding = true;
					} else if (encoding < 0) {
						r_reader.fail();
					} else if (encoding != ENCODING_RLE && encoding != ENCODING_BIT_PACKED && r_chunk.unknown_encoding < 0) {
						r_chunk.unknown_encoding = encoding;
					}
				}
			} break;
			case 3: {
				if (r_reader.expect(field, PARQUET_THRIFT_LIST)) {
					r_reader.skip(field);
				}
			} break;
			case 4: {
				r_chunk.compression = _read_enum(r_reader, field);
			} break;
			case 5: {
				r_chunk.value_count = r_reader.read_i64(field);
			} break;
			case 6: {
				r_reader.read_i64(field);
			} break;
			case 7: {
				r_chunk.packed_size = r_reader.read_i64(field);
			} break;
			case 9: {
				r_chunk.values_offset = r_reader.read_i64(field);
			} break;
			case 11: {
				r_chunk.dictionary_offset = r_reader.read_i64(field);
			} break;
			default: {
				r_reader.skip(field);
			} break;
		}
	}
	r_reader.require(field, { 1, 2, 3, 4, 5, 6, 7, 9 });
}

static ParquetChunkInfo _read_chunk(ParquetThriftReader &r_reader) {
	ParquetChunkInfo chunk;
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		switch (field.id) {
			case 1: {
				chunk.in_other_file = true;
				r_reader.skip(field);
			} break;
			case 2: {
				r_reader.read_i64(field);
			} break;
			case 3: {
				if (r_reader.expect(field, PARQUET_THRIFT_STRUCT)) {
					chunk.has_metadata = true;
					_read_chunk_metadata(r_reader, chunk);
				}
			} break;
			case 8:
			case 9: {
				chunk.encrypted = true;
				r_reader.skip(field);
			} break;
			default: {
				r_reader.skip(field);
			} break;
		}
	}
	r_reader.require(field, { 2 });
	if (!chunk.encrypted && !chunk.in_other_file) {
		r_reader.require(field, { 3 });
	}
	return chunk;
}

// Why the values of the chunk cannot be read, or an empty text.
static String _get_chunk_reason(const ParquetChunkInfo &p_chunk) {
	if (p_chunk.encrypted) {
		return "is encrypted";
	}
	if (p_chunk.in_other_file) {
		return "is stored in another file";
	}
	if (_find_compression(p_chunk.compression) < 0) {
		return "uses the compression " + _name_of(COMPRESSION_NAMES, p_chunk.compression);
	}
	if (p_chunk.unknown_encoding >= 0) {
		return "uses the encoding " + ParquetFormat::get_encoding_name(p_chunk.unknown_encoding);
	}
	if (!p_chunk.has_value_encoding) {
		return p_chunk.first_encoding >= 0 ? "uses the encoding " + ParquetFormat::get_encoding_name(p_chunk.first_encoding) : String("names no encoding");
	}
	return String();
}

// True if the bytes of the chunk lie between the magic at the start and the footer.
static bool _is_place_valid(const ParquetChunkInfo &p_chunk, int64_t p_data_end) {
	if (p_chunk.dictionary_offset < 0 || (p_chunk.dictionary_offset > 0 && p_chunk.dictionary_offset >= p_chunk.values_offset)) {
		return false;
	}
	const int64_t start = p_chunk.dictionary_offset > 0 ? p_chunk.dictionary_offset : p_chunk.values_offset;
	if (start < int64_t(sizeof(PARQUET_MAGIC)) || start > p_data_end) {
		return false;
	}
	return p_chunk.packed_size > 0 && p_chunk.packed_size <= p_data_end - start && p_chunk.values_offset - start < p_chunk.packed_size;
}

static void _read_group(ParquetThriftReader &r_reader, const LocalVector<ParquetSchemaLeaf> &p_leaves, int64_t p_data_end, int64_t p_first_record, ParquetFooter &r_footer) {
	LocalVector<ParquetChunkInfo> chunks;
	ParquetGroup group;
	group.first_record = p_first_record;
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		switch (field.id) {
			case 1: {
				const uint64_t count = r_reader.read_list(field, PARQUET_THRIFT_STRUCT);
				chunks.clear();
				for (uint64_t i = 0; i < count && !r_reader.is_failed(); i++) {
					chunks.push_back(_read_chunk(r_reader));
				}
			} break;
			case 2: {
				r_reader.read_i64(field);
			} break;
			case 3: {
				group.record_count = r_reader.read_i64(field);
			} break;
			default: {
				r_reader.skip(field);
			} break;
		}
	}
	r_reader.require(field, { 1, 2, 3 });
	const int group_number = int(r_footer.groups.size()) + 1;
	if (chunks.size() != p_leaves.size()) {
		r_reader.fail(vformat("group %d has %d columns, the table has %d", group_number, int64_t(chunks.size()), int64_t(p_leaves.size())));
	}
	if (group.record_count < 0 || group.record_count > r_footer.record_count - p_first_record) {
		r_reader.fail(vformat("group %d has a wrong number of records", group_number));
	}
	if (r_reader.is_failed()) {
		return;
	}

	group.parts.resize(r_footer.columns.size());
	for (uint32_t i = 0; i < chunks.size(); i++) {
		const ParquetChunkInfo &chunk = chunks[i];
		const ParquetSchemaLeaf &leaf = p_leaves[i];
		const String column_name = r_footer.columns[leaf.column].name;
		if (chunk.has_metadata && chunk.physical_type != leaf.physical_type) {
			r_reader.fail(vformat("the column \"%s\" has another type in group %d", column_name, group_number));
			return;
		}
		if (leaf.nested) {
			continue;
		}
		String &reason = r_footer.unreadable[leaf.column];
		if (reason.is_empty()) {
			reason = _get_chunk_reason(chunk);
		}
		if (chunk.encrypted || chunk.in_other_file) {
			continue;
		}
		if (chunk.value_count != group.record_count) {
			r_reader.fail(vformat("the column \"%s\" has a wrong number of values in group %d", column_name, group_number));
			return;
		}
		if (group.record_count == 0) {
			continue;
		}
		if (!_is_place_valid(chunk, p_data_end)) {
			r_reader.fail(vformat("the column \"%s\" has a wrong place in group %d", column_name, group_number));
			return;
		}
		const int compression = _find_compression(chunk.compression);
		if (compression < 0) {
			continue;
		}
		ParquetColumnPart &part = group.parts[leaf.column];
		part.values_offset = chunk.values_offset;
		part.dictionary_offset = chunk.dictionary_offset;
		part.packed_size = chunk.packed_size;
		part.value_count = chunk.value_count;
		part.compression = uint8_t(compression);
	}
	r_footer.groups.push_back(std::move(group));
}

// The number in an entry with the group size; 0 = not valid.
static int32_t _parse_group_size(const uint8_t *p_text, uint64_t p_size) {
	int64_t number = 0;
	for (uint64_t i = 0; i < p_size; i++) {
		if (!is_digit(char32_t(p_text[i]))) {
			return 0;
		}
		number = number * 10 + (p_text[i] - '0');
		if (number > ParquetOptions::MAX_RECORDS_PER_GROUP) {
			return 0;
		}
	}
	return int32_t(number);
}

// The entries belong to any program: they are compared as bytes, because their text can be broken or very long.
static void _read_entries(ParquetThriftReader &r_reader, const ParquetThriftField &p_field, ParquetFooter &r_footer) {
	const uint64_t count = r_reader.read_list(p_field, PARQUET_THRIFT_STRUCT);
	for (uint64_t i = 0; i < count && !r_reader.is_failed(); i++) {
		bool is_group_size = false;
		int32_t group_size = 0;
		ParquetThriftField field;
		while (r_reader.next_field(field)) {
			if ((field.id != 1 && field.id != 2) || field.type != PARQUET_THRIFT_BINARY) {
				r_reader.skip(field);
				continue;
			}
			const uint64_t size = r_reader.read_varint();
			const uint8_t *bytes = r_reader.read_bytes(size);
			if (!bytes) {
				return;
			}
			if (field.id == 1) {
				is_group_size = size == sizeof(GROUP_SIZE_KEY) - 1 && memcmp(bytes, GROUP_SIZE_KEY, size) == 0;
			} else {
				group_size = _parse_group_size(bytes, size);
			}
		}
		if (is_group_size && r_footer.records_per_group == 0) {
			r_footer.records_per_group = group_size;
		}
	}
}

// `p_data_end` is the place of the footer in the file.
static void _read_footer(ParquetThriftReader &r_reader, int64_t p_data_end, ParquetFooter &r_footer) {
	LocalVector<ParquetSchemaElement> schema;
	// The groups need the columns and the number of records, so they are read last.
	ParquetThriftField groups_field;
	uint64_t groups_position = 0;
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		switch (field.id) {
			case 1: {
				r_reader.read_i32(field);
			} break;
			case 2: {
				const uint64_t count = r_reader.read_list(field, PARQUET_THRIFT_STRUCT);
				schema.clear();
				for (uint64_t i = 0; i < count && !r_reader.is_failed(); i++) {
					schema.push_back(_read_schema_element(r_reader));
				}
			} break;
			case 3: {
				r_footer.record_count = r_reader.read_i64(field);
			} break;
			case 4: {
				groups_field = field;
				groups_position = r_reader.get_position();
				r_reader.skip(field);
			} break;
			case 5: {
				_read_entries(r_reader, field, r_footer);
			} break;
			default: {
				r_reader.skip(field);
			} break;
		}
	}
	r_reader.require(field, { 1, 2, 3, 4 });
	if (r_footer.record_count < 0) {
		r_reader.fail("the number of records is wrong");
	}
	if (r_reader.is_failed()) {
		return;
	}
	LocalVector<ParquetSchemaLeaf> leaves;
	_make_columns(r_reader, schema, r_footer, leaves);

	r_reader.seek(groups_position);
	const uint64_t group_count = r_reader.read_list(groups_field, PARQUET_THRIFT_STRUCT);
	int64_t first_record = 0;
	for (uint64_t i = 0; i < group_count && !r_reader.is_failed(); i++) {
		_read_group(r_reader, leaves, p_data_end, first_record, r_footer);
		if (!r_reader.is_failed()) {
			first_record += r_footer.groups[r_footer.groups.size() - 1].record_count;
		}
	}
	if (first_record != r_footer.record_count) {
		r_reader.fail("the groups do not hold all records");
	}
	for (uint32_t i = 0; i < r_footer.columns.size(); i++) {
		if (!r_footer.unreadable[i].is_empty()) {
			r_footer.columns[i].value_type = 0;
		}
	}
}

ParquetColumn ParquetFormat::make_column(const StringName &p_name, Variant::Type p_type, bool p_can_be_missing) {
	ParquetColumn column;
	column.name = p_name;
	column.can_be_missing = p_can_be_missing;
	const ParquetTypeRow *row = _find_type(p_type);
	if (row) {
		column.value_type = uint8_t(row->value_type);
		column.physical_type = uint8_t(row->physical_type);
		column.logical_type = uint8_t(row->logical_type);
	}
	return column;
}

String ParquetFormat::get_encoding_name(int p_encoding) {
	return _name_of(ENCODING_NAMES, p_encoding);
}

bool ParquetFormat::is_valid_text(const uint8_t *p_bytes, uint64_t p_size) {
	uint64_t i = 0;
	while (i < p_size) {
		const uint8_t first = p_bytes[i++];
		if (first == 0) {
			return false;
		}
		if (first < 0x80) {
			continue;
		}
		// The range of the second byte shuts out long forms, surrogates and numbers above U+10FFFF.
		uint8_t low = 0x80;
		uint8_t high = 0xBF;
		uint64_t more = 0;
		if (first >= 0xC2 && first <= 0xDF) {
			more = 1;
		} else if (first >= 0xE0 && first <= 0xEF) {
			more = 2;
			low = first == 0xE0 ? 0xA0 : 0x80;
			high = first == 0xED ? 0x9F : 0xBF;
		} else if (first >= 0xF0 && first <= 0xF4) {
			more = 3;
			low = first == 0xF0 ? 0x90 : 0x80;
			high = first == 0xF4 ? 0x8F : 0xBF;
		} else {
			return false;
		}
		if (more > p_size - i) {
			return false;
		}
		for (; more > 0; more--) {
			const uint8_t byte = p_bytes[i++];
			if (byte < low || byte > high) {
				return false;
			}
			low = 0x80;
			high = 0xBF;
		}
	}
	return true;
}

uint32_t ParquetFormat::hash_file_end(const Ref<FileAccess> &p_file) {
	const int64_t length = int64_t(p_file->get_length());
	uint8_t bytes[FILE_END_SIZE] = {};
	if (length < FILE_END_SIZE) {
		return 0;
	}
	p_file->seek(uint64_t(length - FILE_END_SIZE));
	p_file->get_buffer(bytes, FILE_END_SIZE);
	const int64_t footer_size = decode_uint32(bytes);
	if (footer_size > MIN(length - FILE_END_SIZE, int64_t(MAX_BLOCK_SIZE))) {
		return 0;
	}
	LocalVector<uint8_t> footer_bytes;
	footer_bytes.resize_uninitialized(uint32_t(footer_size));
	p_file->seek(uint64_t(length - FILE_END_SIZE - footer_size));
	const uint64_t count = p_file->get_buffer(footer_bytes.ptr(), uint64_t(footer_size));
	return hash_murmur3_buffer(footer_bytes.ptr(), int(count), hash_murmur3_one_64(uint64_t(length)));
}

Error ParquetFormat::read_file_end(const Ref<FileAccess> &p_file, ParquetFooter &r_footer, String &r_message) {
	r_footer.clear();
	ERR_FAIL_COND_V(p_file.is_null(), ERR_INVALID_PARAMETER);

	const int64_t length = int64_t(p_file->get_length());
	uint8_t bytes[FILE_END_SIZE] = {};
	const int64_t magic_size = sizeof(PARQUET_MAGIC);
	if (length >= magic_size) {
		p_file->seek(0);
		p_file->get_buffer(bytes, magic_size);
	}
	if (memcmp(bytes, PARQUET_MAGIC, magic_size) != 0) {
		r_message = "it is no Parquet file";
		return ERR_FILE_UNRECOGNIZED;
	}

	ParquetFileEnd file_end;
	const int64_t smallest = magic_size + FILE_END_SIZE;
	if (length >= smallest) {
		p_file->seek(uint64_t(length - FILE_END_SIZE));
		if (p_file->get_buffer(bytes, FILE_END_SIZE) == uint64_t(FILE_END_SIZE)) {
			file_end.footer_size = decode_uint32(bytes);
			memcpy(file_end.magic, bytes + 4, magic_size);
		}
	}
	if (memcmp(file_end.magic, PARQUET_MAGIC, magic_size) != 0) {
		r_message = "the end of the file is missing";
		return ERR_FILE_CORRUPT;
	}
	if (file_end.footer_size == 0 || int64_t(file_end.footer_size) > length - smallest) {
		r_message = vformat("the list of columns cannot have %d bytes in a file of %d bytes", int64_t(file_end.footer_size), length);
		return ERR_FILE_CORRUPT;
	}
	if (int64_t(file_end.footer_size) > MAX_BLOCK_SIZE) {
		const int64_t mib = 1024 * 1024;
		r_message = vformat("the list of columns takes %d MiB, at most %d MiB are allowed", (int64_t(file_end.footer_size) + mib - 1) / mib, MAX_BLOCK_SIZE / mib);
		return ERR_OUT_OF_MEMORY;
	}

	const int64_t data_end = length - FILE_END_SIZE - int64_t(file_end.footer_size);
	LocalVector<uint8_t> footer_bytes;
	footer_bytes.resize_uninitialized(file_end.footer_size);
	p_file->seek(uint64_t(data_end));
	if (p_file->get_buffer(footer_bytes.ptr(), file_end.footer_size) != file_end.footer_size) {
		r_message = "the end of the file is missing";
		return ERR_FILE_CORRUPT;
	}
	ParquetThriftReader reader(footer_bytes.ptr(), footer_bytes.size());
	_read_footer(reader, data_end, r_footer);
	if (reader.is_failed()) {
		r_footer.clear();
		r_message = "the list of columns is broken: " + reader.get_message();
		return ERR_FILE_CORRUPT;
	}
	return OK;
}

Error ParquetFormat::encode_file_end(const ParquetFooter &p_footer, LocalVector<uint8_t> &r_bytes) {
	const uint32_t column_count = p_footer.columns.size();
	LocalVector<const ParquetTypeRow *> types;
	LocalVector<CharString> names;
	for (const ParquetColumn &column : p_footer.columns) {
		const ParquetTypeRow *type = _find_type(column.value_type);
		const CharString name = String(column.name).utf8();
		if (!type || !is_valid_text(reinterpret_cast<const uint8_t *>(name.get_data()), uint64_t(name.length()))) {
			return ERR_INVALID_PARAMETER;
		}
		types.push_back(type);
		names.push_back(name);
	}
	if (p_footer.unpacked_sizes.size() != uint64_t(p_footer.groups.size()) * column_count) {
		return ERR_INVALID_PARAMETER;
	}
	for (const ParquetGroup &group : p_footer.groups) {
		if (group.parts.size() != column_count) {
			return ERR_INVALID_PARAMETER;
		}
		for (const ParquetColumnPart &part : group.parts) {
			if (part.compression >= std_size(FILE_COMPRESSIONS)) {
				return ERR_INVALID_PARAMETER;
			}
		}
	}

	const uint32_t start = r_bytes.size();
	ParquetThriftWriter writer(r_bytes);
	writer.write_i32(1, 1); // Version.
	writer.begin_list(2, PARQUET_THRIFT_STRUCT, column_count + 1);
	writer.begin_item();
	writer.write_text(4, "schema");
	writer.write_i32(5, int32_t(column_count));
	writer.end_struct();
	for (uint32_t i = 0; i < column_count; i++) {
		writer.begin_item();
		writer.write_i32(1, types[i]->physical_type);
		writer.write_i32(3, p_footer.columns[i].can_be_missing ? REPETITION_OPTIONAL : REPETITION_REQUIRED);
		writer.write_text(4, names[i]);
		if (types[i]->logical_type == LOGICAL_TEXT) {
			writer.write_i32(6, CONVERTED_TEXT);
			writer.begin_struct(10);
			writer.begin_struct(LOGICAL_TEXT);
			writer.end_struct();
			writer.end_struct();
		}
		writer.end_struct();
	}
	writer.write_i64(3, p_footer.record_count);

	writer.begin_list(4, PARQUET_THRIFT_STRUCT, p_footer.groups.size());
	uint32_t part_index = 0;
	for (const ParquetGroup &group : p_footer.groups) {
		int64_t unpacked_size = 0;
		writer.begin_item();
		writer.begin_list(1, PARQUET_THRIFT_STRUCT, column_count);
		for (uint32_t i = 0; i < column_count; i++) {
			const ParquetColumnPart &part = group.parts[i];
			const bool has_dictionary = part.dictionary_offset > 0;
			writer.begin_item();
			writer.write_i64(2, 0); // The old place of the metadata, not used any more.
			writer.begin_struct(3);
			writer.write_i32(1, types[i]->physical_type);
			writer.begin_list(2, PARQUET_THRIFT_I32, has_dictionary ? 3 : 2);
			writer.write_i64(ENCODING_PLAIN);
			writer.write_i64(ENCODING_RLE);
			if (has_dictionary) {
				writer.write_i64(ENCODING_RLE_DICTIONARY);
			}
			writer.begin_list(3, PARQUET_THRIFT_BINARY, 1);
			writer.write_text(names[i]);
			writer.write_i32(4, FILE_COMPRESSIONS[part.compression]);
			writer.write_i64(5, part.value_count);
			writer.write_i64(6, p_footer.unpacked_sizes[part_index]);
			writer.write_i64(7, part.packed_size);
			writer.write_i64(9, part.values_offset);
			if (has_dictionary) {
				writer.write_i64(11, part.dictionary_offset);
			}
			writer.end_struct();
			writer.end_struct();
			unpacked_size += p_footer.unpacked_sizes[part_index++];
		}
		writer.write_i64(2, unpacked_size);
		writer.write_i64(3, group.record_count);
		writer.end_struct();
	}
	if (p_footer.records_per_group > 0) {
		writer.begin_list(5, PARQUET_THRIFT_STRUCT, 1);
		writer.begin_item();
		writer.write_text(1, GROUP_SIZE_KEY);
		writer.write_text(2, itos(p_footer.records_per_group).utf8());
		writer.end_struct();
	}
	writer.write_text(6, "truely-godot-engine");
	writer.end_struct();

	const uint32_t footer_size = r_bytes.size() - start;
	if (int64_t(footer_size) > MAX_BLOCK_SIZE) {
		r_bytes.resize(start);
		return ERR_OUT_OF_MEMORY;
	}
	uint8_t size_bytes[4];
	encode_uint32(footer_size, size_bytes);
	for (const uint8_t byte : size_bytes) {
		r_bytes.push_back(byte);
	}
	for (const char letter : PARQUET_MAGIC) {
		r_bytes.push_back(uint8_t(letter));
	}
	return OK;
}
