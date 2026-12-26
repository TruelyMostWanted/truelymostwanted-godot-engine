/**************************************************************************/
/*  parquet_encoding.cpp                                                  */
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

#include "parquet_encoding.h"

#include "core/io/compression.h"
#include "core/io/marshalls.h"
#include "core/io/zip_io.h"
#include "core/templates/a_hash_map.h"
#include "core/templates/hashfuncs.h"

#include <zlib.h>

enum ParquetPageType {
	PAGE_TYPE_DATA = 0,
	PAGE_TYPE_DICTIONARY = 2,
	PAGE_TYPE_DATA_V2 = 3,
};

static constexpr int64_t MAX_DICTIONARY_SIZE = 1024 * 1024;
// Bytes that cannot be made smaller grow a little.
static constexpr int64_t MAX_PACKED_SIZE = ParquetFormat::MAX_BLOCK_SIZE + 1024 * 1024;
static constexpr int64_t MAX_PAGE_VALUES = ParquetFormat::MAX_BLOCK_SIZE / 8;
static constexpr int64_t FIRST_HEAD_SIZE = 4096;
static constexpr int64_t MAX_HEAD_SIZE = 1024 * 1024;

// ParquetColumnValues

void ParquetColumnValues::reset(Variant::Type p_type, uint32_t p_size) {
	type = p_type;
	present.clear();
	bools.clear();
	ints.clear();
	floats.clear();
	texts.clear();
	byte_arrays.clear();
	present.resize_initialized(p_size);
	switch (type) {
		case Variant::BOOL: {
			bools.resize_initialized(p_size);
		} break;
		case Variant::INT: {
			ints.resize_initialized(p_size);
		} break;
		case Variant::FLOAT: {
			floats.resize_initialized(p_size);
		} break;
		case Variant::STRING: {
			texts.resize_initialized(p_size);
		} break;
		case Variant::PACKED_BYTE_ARRAY: {
			byte_arrays.resize_initialized(p_size);
		} break;
		default: {
		} break;
	}
}

Error ParquetColumnValues::append(const Variant &p_value) {
	const Variant::Type value_type = p_value.get_type();
	const bool is_there = value_type != Variant::NIL;
	switch (type) {
		case Variant::BOOL: {
			if (is_there && value_type != Variant::BOOL) {
				return ERR_INVALID_DATA;
			}
			bools.push_back(uint8_t(is_there && bool(p_value) ? 1 : 0));
		} break;
		case Variant::INT: {
			if (is_there && value_type != Variant::INT) {
				return ERR_INVALID_DATA;
			}
			ints.push_back(is_there ? int64_t(p_value) : 0);
		} break;
		case Variant::FLOAT: {
			if (is_there && value_type != Variant::FLOAT && value_type != Variant::INT) {
				return ERR_INVALID_DATA;
			}
			floats.push_back(is_there ? double(p_value) : 0.0);
		} break;
		case Variant::STRING: {
			if (is_there && value_type != Variant::STRING && value_type != Variant::STRING_NAME && value_type != Variant::NODE_PATH) {
				return ERR_INVALID_DATA;
			}
			texts.push_back(is_there ? String(p_value) : String());
		} break;
		case Variant::PACKED_BYTE_ARRAY: {
			if (is_there && value_type != Variant::PACKED_BYTE_ARRAY) {
				return ERR_INVALID_DATA;
			}
			byte_arrays.push_back(is_there ? PackedByteArray(p_value) : PackedByteArray());
		} break;
		default: {
			return ERR_INVALID_DATA;
		} break;
	}
	present.push_back(uint8_t(is_there ? 1 : 0));
	return OK;
}

Variant ParquetColumnValues::get_value(uint32_t p_index) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_index, present.size(), Variant());
	if (present[p_index] == 0) {
		return Variant();
	}
	switch (type) {
		case Variant::BOOL: {
			return bools[p_index] != 0;
		} break;
		case Variant::INT: {
			return ints[p_index];
		} break;
		case Variant::FLOAT: {
			return floats[p_index];
		} break;
		case Variant::STRING: {
			return texts[p_index];
		} break;
		case Variant::PACKED_BYTE_ARRAY: {
			return byte_arrays[p_index];
		} break;
		default: {
		} break;
	}
	return Variant();
}

// Packing. Three numberings meet here: ours, the one of `Compression` and the one in the file. Never cast between them.

static Compression::Mode _get_mode(ParquetOptions::CompressionKind p_compression) {
	return p_compression == ParquetOptions::COMPRESSION_GZIP ? Compression::MODE_GZIP : Compression::MODE_ZSTD;
}

static bool _pack(ParquetOptions::CompressionKind p_compression, const LocalVector<uint8_t> &p_body, LocalVector<uint8_t> &r_packed) {
	const Compression::Mode mode = _get_mode(p_compression);
	const int64_t limit = Compression::get_max_compressed_buffer_size(p_body.size(), mode);
	if (limit <= 0 || limit > INT32_MAX) {
		return false;
	}
	r_packed.resize_uninitialized(uint32_t(limit));
	// A failure of zstd is a large positive number where `size_t` has 32 bits.
	const int64_t size = Compression::compress(r_packed.ptr(), p_body.ptr(), p_body.size(), mode);
	if (size <= 0 || size > limit) {
		return false;
	}
	r_packed.resize_uninitialized(uint32_t(size));
	if (mode == Compression::MODE_GZIP && size > 9) {
		// The operating system: unknown, so that every platform writes the same bytes.
		r_packed[9] = 255;
	}
	return true;
}

// `Compression` prints when gzip bytes are broken, this does not.
static bool _unpack_gzip(const uint8_t *p_packed, uint64_t p_packed_size, uint8_t *r_bytes, uint64_t p_size) {
	z_stream stream = {};
	stream.zalloc = zipio_alloc;
	stream.zfree = zipio_free;
	if (inflateInit2(&stream, 15 + 16) != Z_OK) {
		return false;
	}
	stream.next_in = const_cast<Bytef *>(p_packed);
	stream.avail_in = uInt(p_packed_size);
	stream.next_out = r_bytes;
	stream.avail_out = uInt(p_size);
	const int result = inflate(&stream, Z_FINISH);
	const uint64_t written = p_size - stream.avail_out;
	inflateEnd(&stream);
	return result == Z_STREAM_END && written == p_size;
}

static bool _unpack(uint8_t p_compression, const uint8_t *p_packed, uint64_t p_packed_size, uint8_t *r_bytes, uint64_t p_size) {
	if (p_packed_size == 0) {
		return false;
	}
	if (p_compression == ParquetOptions::COMPRESSION_GZIP) {
		return _unpack_gzip(p_packed, p_packed_size, r_bytes, p_size);
	}
	return Compression::decompress(r_bytes, int64_t(p_size), p_packed, int64_t(p_packed_size), Compression::MODE_ZSTD) == int64_t(p_size);
}

// Writing

static void _append_bytes(LocalVector<uint8_t> &r_bytes, const uint8_t *p_source, uint32_t p_size) {
	if (p_size > 0) {
		const uint32_t old_size = r_bytes.size();
		r_bytes.resize_uninitialized(old_size + p_size);
		memcpy(r_bytes.ptr() + old_size, p_source, p_size);
	}
}

// The bits the largest number needs.
static int _get_width(uint32_t p_largest) {
	int width = 0;
	while (width < 32 && (p_largest >> width) != 0) {
		width++;
	}
	return width;
}

// 8 or more equal numbers as one run, the others packed in groups of 8. Only the last group is filled up with zeros.
template <typename T>
static void _append_runs(const T *p_numbers, uint32_t p_count, int p_width, LocalVector<uint8_t> &r_bytes) {
	ParquetThriftWriter writer(r_bytes);
	uint32_t packed_from = 0;
	uint32_t i = 0;
	const auto append_packed = [&](uint32_t p_to) {
		if (p_to == packed_from) {
			return;
		}
		const uint32_t groups = (p_to - packed_from + 7) / 8;
		writer.write_varint((uint64_t(groups) << 1) | 1);
		uint64_t buffer = 0;
		int bits = 0;
		for (uint32_t k = 0; k < groups * 8; k++) {
			const uint64_t number = packed_from + k < p_to ? uint64_t(p_numbers[packed_from + k]) : 0;
			buffer |= number << bits;
			bits += p_width;
			while (bits >= 8) {
				r_bytes.push_back(uint8_t(buffer & 0xFF));
				buffer >>= 8;
				bits -= 8;
			}
		}
	};
	while (i < p_count) {
		uint32_t run = 1;
		while (run < p_count - i && p_numbers[i + run] == p_numbers[i]) {
			run++;
		}
		if (run < 8) {
			i += MIN(8U, p_count - i);
			continue;
		}
		append_packed(i);
		writer.write_varint(uint64_t(run) << 1);
		for (int shift = 0; shift < p_width; shift += 8) {
			r_bytes.push_back(uint8_t((uint32_t(p_numbers[i]) >> shift) & 0xFF));
		}
		i += run;
		packed_from = i;
	}
	append_packed(p_count);
}

// Appends the header and the packed body of one page.
static Error _append_page(ParquetPageType p_type, uint32_t p_value_count, ParquetEncoding p_encoding, const LocalVector<uint8_t> &p_body, ParquetOptions::CompressionKind p_compression, LocalVector<uint8_t> &r_bytes, int64_t &r_unpacked_size, String &r_message) {
	if (int64_t(p_body.size()) > ParquetFormat::MAX_BLOCK_SIZE) {
		r_message = vformat("a page would take %d bytes, at most %d MiB are allowed", int64_t(p_body.size()), ParquetFormat::MAX_BLOCK_SIZE / (1024 * 1024));
		return ERR_OUT_OF_MEMORY;
	}
	LocalVector<uint8_t> packed;
	if (p_compression != ParquetOptions::COMPRESSION_NONE && !_pack(p_compression, p_body, packed)) {
		r_message = "the values could not be packed";
		return FAILED;
	}
	const LocalVector<uint8_t> &body = p_compression == ParquetOptions::COMPRESSION_NONE ? p_body : packed;
	if (uint64_t(r_bytes.size()) + body.size() + FIRST_HEAD_SIZE > uint64_t(INT32_MAX)) {
		r_message = "the values of one group take more than 2 GiB";
		return ERR_OUT_OF_MEMORY;
	}

	const uint32_t head_place = r_bytes.size();
	ParquetThriftWriter writer(r_bytes);
	writer.write_i32(1, p_type);
	writer.write_i32(2, int32_t(p_body.size()));
	writer.write_i32(3, int32_t(body.size()));
	writer.write_i32(4, int32_t(uint32_t(crc32(0, body.ptr(), body.size()))));
	writer.begin_struct(p_type == PAGE_TYPE_DICTIONARY ? 7 : 5);
	writer.write_i32(1, int32_t(p_value_count));
	writer.write_i32(2, p_encoding);
	if (p_type == PAGE_TYPE_DATA) {
		writer.write_i32(3, ENCODING_RLE);
		writer.write_i32(4, ENCODING_RLE);
	}
	writer.end_struct();
	writer.end_struct();
	r_unpacked_size += int64_t(r_bytes.size() - head_place) + p_body.size();
	_append_bytes(r_bytes, body.ptr(), body.size());
	return OK;
}

// One value as it is stored. Compared by its bytes, so -0.0 stays apart from 0.0 and NaN is found again.
struct ParquetStoredValue {
	const uint8_t *bytes = nullptr;
	uint32_t size = 0;

	bool operator==(const ParquetStoredValue &p_other) const { return size == p_other.size && memcmp(bytes, p_other.bytes, size) == 0; }
	static uint32_t hash(const ParquetStoredValue &p_value) { return hash_murmur3_buffer(p_value.bytes, int(p_value.size)); }
};

// All values that are there, one after the other; `ends` has the end of each. Not for bool, it has no whole bytes.
struct ParquetStoredValues {
	LocalVector<uint8_t> bytes;
	LocalVector<uint32_t> ends;

	uint32_t get_start(uint32_t p_index) const { return p_index == 0 ? 0 : ends[p_index - 1]; }
	ParquetStoredValue get(uint32_t p_index) const { return { bytes.ptr() + get_start(p_index), ends[p_index] - get_start(p_index) }; }
	uint32_t size() const { return ends.size(); }
};

static Error _store_values(const ParquetColumnValues &p_values, ParquetStoredValues &r_stored, int64_t &r_wrong_record, String &r_message) {
	const bool has_length = p_values.type == Variant::STRING || p_values.type == Variant::PACKED_BYTE_ARRAY;
	for (uint32_t i = 0; i < p_values.size(); i++) {
		if (p_values.present[i] == 0) {
			continue;
		}
		CharString text;
		uint8_t number[8];
		const uint8_t *source = number;
		uint64_t size = 8;
		if (p_values.type == Variant::INT) {
			encode_uint64(uint64_t(p_values.ints[i]), number);
		} else if (p_values.type == Variant::FLOAT) {
			encode_double(p_values.floats[i], number);
		} else if (p_values.type == Variant::STRING) {
			text = p_values.texts[i].utf8();
			source = reinterpret_cast<const uint8_t *>(text.get_data());
			size = uint64_t(text.length());
			if (!ParquetFormat::is_valid_text(source, size)) {
				r_wrong_record = i;
				r_message = "the text has a character that cannot be stored";
				return ERR_INVALID_DATA;
			}
		} else {
			source = p_values.byte_arrays[i].ptr();
			size = uint64_t(p_values.byte_arrays[i].size());
		}
		if (size + 4 > uint64_t(ParquetFormat::MAX_BLOCK_SIZE)) {
			r_wrong_record = i;
			r_message = vformat("the value has %d bytes, at most %d MiB are allowed", int64_t(size), ParquetFormat::MAX_BLOCK_SIZE / (1024 * 1024));
			return ERR_OUT_OF_MEMORY;
		}
		if (r_stored.bytes.size() + size + 4 > uint64_t(INT32_MAX)) {
			r_wrong_record = i;
			r_message = "the values of one group take more than 2 GiB";
			return ERR_OUT_OF_MEMORY;
		}
		if (has_length) {
			uint8_t length[4];
			encode_uint32(uint32_t(size), length);
			_append_bytes(r_stored.bytes, length, 4);
		}
		_append_bytes(r_stored.bytes, source, uint32_t(size));
		r_stored.ends.push_back(r_stored.bytes.size());
	}
	return OK;
}

// The different values in the order they appear, and per value the number of its entry. False if that is not smaller.
static bool _make_dictionary(const ParquetStoredValues &p_stored, LocalVector<uint8_t> &r_dictionary, uint32_t &r_entry_count, LocalVector<uint32_t> &r_numbers) {
	AHashMap<ParquetStoredValue, uint32_t, ParquetStoredValue> entries;
	r_numbers.reserve(p_stored.size());
	for (uint32_t i = 0; i < p_stored.size(); i++) {
		const ParquetStoredValue value = p_stored.get(i);
		const uint32_t *known = entries.getptr(value);
		if (known) {
			r_numbers.push_back(*known);
			continue;
		}
		if (int64_t(r_dictionary.size()) + value.size > MAX_DICTIONARY_SIZE) {
			return false;
		}
		const uint32_t number = entries.size();
		entries.insert(value, number);
		r_numbers.push_back(number);
		_append_bytes(r_dictionary, value.bytes, value.size);
	}
	r_entry_count = entries.size();
	if (r_entry_count == 0) {
		return false;
	}
	// The size before packing decides, so that it does not depend on the compression.
	LocalVector<uint8_t> trial;
	int64_t unpacked_size = 0;
	String message;
	if (_append_page(PAGE_TYPE_DICTIONARY, r_entry_count, ENCODING_PLAIN, r_dictionary, ParquetOptions::COMPRESSION_NONE, trial, unpacked_size, message) != OK) {
		return false;
	}
	trial.push_back(0); // The width.
	_append_runs(r_numbers.ptr(), r_numbers.size(), _get_width(r_entry_count - 1), trial);
	return trial.size() < p_stored.bytes.size();
}

static Error _append_column(const ParquetColumn &p_column, const ParquetColumnValues &p_values, ParquetOptions::CompressionKind p_compression, int64_t p_place, LocalVector<uint8_t> &r_bytes, ParquetColumnPart &r_part, int64_t &r_unpacked_size, int64_t &r_wrong_record, String &r_message) {
	const uint32_t start = r_bytes.size();
	const uint32_t count = p_values.size();
	const bool is_bool = p_values.type == Variant::BOOL;
	ParquetStoredValues stored;
	LocalVector<uint8_t> dictionary;
	LocalVector<uint32_t> numbers;
	uint32_t entry_count = 0;
	bool has_dictionary = false;
	if (!is_bool) {
		const Error error = _store_values(p_values, stored, r_wrong_record, r_message);
		if (error != OK) {
			return error;
		}
		has_dictionary = _make_dictionary(stored, dictionary, entry_count, numbers);
	}
	if (has_dictionary) {
		r_part.dictionary_offset = p_place;
		const Error error = _append_page(PAGE_TYPE_DICTIONARY, entry_count, ENCODING_PLAIN, dictionary, p_compression, r_bytes, r_unpacked_size, r_message);
		if (error != OK) {
			return error;
		}
	}
	r_part.values_offset = p_place + (r_bytes.size() - start);

	LocalVector<uint8_t> body;
	uint32_t record = 0;
	// Counts only the values that are there.
	uint32_t value = 0;
	while (record < count) {
		const uint32_t first_record = record;
		const uint32_t first_value = value;
		int64_t size = 0;
		while (record < count && record - first_record < ParquetPages::MAX_PAGE_RECORDS) {
			if (p_values.present[record] != 0) {
				// Bits and numbers of a dictionary stay below the size with this many records.
				if (!is_bool && !has_dictionary) {
					const int64_t value_size = stored.get(value).size;
					if (record > first_record && size + value_size > ParquetPages::PAGE_VALUE_SIZE) {
						break;
					}
					size += value_size;
				}
				value++;
			}
			record++;
		}

		body.clear();
		if (p_column.can_be_missing) {
			body.resize_initialized(4);
			_append_runs(p_values.present.ptr() + first_record, record - first_record, 1, body);
			encode_uint32(body.size() - 4, body.ptr());
		}
		if (is_bool) {
			const uint32_t bits_place = body.size();
			body.resize_initialized(bits_place + (value - first_value + 7) / 8);
			uint32_t bit = 0;
			for (uint32_t i = first_record; i < record; i++) {
				if (p_values.present[i] != 0) {
					body[bits_place + bit / 8] |= uint8_t((p_values.bools[i] != 0 ? 1 : 0) << (bit % 8));
					bit++;
				}
			}
		} else if (has_dictionary) {
			const int width = _get_width(entry_count - 1);
			body.push_back(uint8_t(width));
			_append_runs(numbers.ptr() + first_value, value - first_value, width, body);
		} else if (value > first_value) {
			const uint32_t from = stored.get_start(first_value);
			_append_bytes(body, stored.bytes.ptr() + from, stored.ends[value - 1] - from);
		}
		const Error error = _append_page(PAGE_TYPE_DATA, record - first_record, has_dictionary ? ENCODING_RLE_DICTIONARY : ENCODING_PLAIN, body, p_compression, r_bytes, r_unpacked_size, r_message);
		if (error != OK) {
			r_wrong_record = first_record;
			return error;
		}
	}
	r_part.packed_size = r_bytes.size() - start;
	r_part.value_count = count;
	r_part.compression = uint8_t(p_compression);
	return OK;
}

Error ParquetPages::encode_column(const ParquetColumn &p_column, const ParquetColumnValues &p_values, ParquetOptions::CompressionKind p_compression, int64_t p_place, LocalVector<uint8_t> &r_bytes, ParquetColumnPart &r_part, int64_t &r_unpacked_size, int64_t &r_wrong_record, String &r_message) {
	r_part = ParquetColumnPart();
	r_unpacked_size = 0;
	r_wrong_record = -1;
	r_message = String();
	const bool is_known = p_values.type == Variant::BOOL || p_values.type == Variant::INT || p_values.type == Variant::FLOAT || p_values.type == Variant::STRING || p_values.type == Variant::PACKED_BYTE_ARRAY;
	if (!is_known || p_column.value_type != p_values.type) {
		r_message = "the values do not have the type of the column";
		return ERR_INVALID_PARAMETER;
	}
	// A place of 0 means that there is no dictionary.
	if (p_place < 4 || p_compression < ParquetOptions::COMPRESSION_NONE || p_compression > ParquetOptions::COMPRESSION_GZIP) {
		r_message = "the place or the compression is wrong";
		return ERR_INVALID_PARAMETER;
	}
	if (p_values.size() == 0) {
		return OK;
	}
	if (!p_column.can_be_missing) {
		const int64_t missing = p_values.present.find(0);
		if (missing >= 0) {
			r_wrong_record = missing;
			r_message = "the value is missing, but the column needs one in every record";
			return ERR_INVALID_DATA;
		}
	}
	const uint32_t start = r_bytes.size();
	const Error error = _append_column(p_column, p_values, p_compression, p_place, r_bytes, r_part, r_unpacked_size, r_wrong_record, r_message);
	if (error != OK) {
		r_bytes.resize(start);
		r_part = ParquetColumnPart();
		r_unpacked_size = 0;
	}
	return error;
}

// Reading. All bytes go through `ParquetThriftReader::read_bytes()`, which checks the rest.

static Error _fail_page(const ParquetPageReader::Page &p_page, const String &p_reason, String &r_message, Error p_error = ERR_FILE_CORRUPT) {
	r_message = vformat("the page at %d %s", p_page.place, p_reason);
	return p_error;
}

// What the headers of the three kinds of pages say about their values.
struct ParquetPageCounts {
	int value_count = 0;
	int encoding = 0;
	int level_encoding = ENCODING_RLE;
	int missing_count = -1;
	int levels_size = -1;
	int repeated_size = 0;
	bool is_packed = true;
	bool is_there = false;
};

static void _read_counts(ParquetThriftReader &r_reader, const ParquetThriftField &p_field, ParquetPageType p_type, ParquetPageCounts &r_counts) {
	if (!r_reader.expect(p_field, PARQUET_THRIFT_STRUCT)) {
		return;
	}
	r_counts = ParquetPageCounts();
	r_counts.is_there = true;
	ParquetThriftField field;
	while (r_reader.next_field(field)) {
		if (field.id == 1) {
			r_counts.value_count = r_reader.read_i32(field);
		} else if (p_type == PAGE_TYPE_DATA_V2) {
			switch (field.id) {
				case 2: {
					r_counts.missing_count = r_reader.read_i32(field);
				} break;
				case 4: {
					r_counts.encoding = r_reader.read_i32(field);
				} break;
				case 5: {
					r_counts.levels_size = r_reader.read_i32(field);
				} break;
				case 6: {
					r_counts.repeated_size = r_reader.read_i32(field);
				} break;
				case 7: {
					r_counts.is_packed = r_reader.read_bool(field);
				} break;
				default: {
					r_reader.skip(field);
				} break;
			}
		} else if (field.id == 2) {
			r_counts.encoding = r_reader.read_i32(field);
		} else if (field.id == 3 && p_type == PAGE_TYPE_DATA) {
			r_counts.level_encoding = r_reader.read_i32(field);
		} else {
			r_reader.skip(field);
		}
	}
	if (p_type == PAGE_TYPE_DATA_V2) {
		r_reader.require(field, { 1, 2, 3, 4, 5, 6 });
	} else if (p_type == PAGE_TYPE_DATA) {
		r_reader.require(field, { 1, 2, 3, 4 });
	} else {
		r_reader.require(field, { 1, 2 });
	}
}

Error ParquetPageReader::_read_head(Page &r_page, String &r_message) const {
	r_page = Page();
	r_page.place = place;
	ParquetPageCounts counts;
	LocalVector<uint8_t> bytes;
	// A header does not say how long it is, and other programs store long texts in it.
	for (int64_t wanted = FIRST_HEAD_SIZE;; wanted *= 4) {
		const int64_t size = MIN(wanted, end - place);
		bytes.resize_uninitialized(uint32_t(size));
		file->seek(uint64_t(place));
		if (file->get_buffer(bytes.ptr(), uint64_t(size)) != uint64_t(size)) {
			return _fail_page(r_page, "cannot be read", r_message);
		}
		ParquetThriftReader reader(bytes.ptr(), uint64_t(size));
		ParquetThriftField field;
		ParquetPageCounts data;
		ParquetPageCounts entries;
		ParquetPageCounts data_v2;
		r_page.has_checksum = false;
		while (reader.next_field(field)) {
			switch (field.id) {
				case 1: {
					r_page.type = reader.read_i32(field);
				} break;
				case 2: {
					r_page.unpacked_size = reader.read_i32(field);
				} break;
				case 3: {
					r_page.packed_size = reader.read_i32(field);
				} break;
				case 4: {
					r_page.checksum = uint32_t(reader.read_i32(field));
					r_page.has_checksum = true;
				} break;
				case 5: {
					_read_counts(reader, field, PAGE_TYPE_DATA, data);
				} break;
				case 7: {
					_read_counts(reader, field, PAGE_TYPE_DICTIONARY, entries);
				} break;
				case 8: {
					_read_counts(reader, field, PAGE_TYPE_DATA_V2, data_v2);
				} break;
				default: {
					reader.skip(field);
				} break;
			}
		}
		reader.require(field, { 1, 2, 3 });
		if (reader.is_failed()) {
			if (size < end - place && wanted < MAX_HEAD_SIZE) {
				continue;
			}
			return _fail_page(r_page, "has a broken header: " + reader.get_message(), r_message);
		}
		r_page.body_place = place + int64_t(reader.get_position());
		counts = r_page.type == PAGE_TYPE_DATA ? data : (r_page.type == PAGE_TYPE_DICTIONARY ? entries : data_v2);
		break;
	}

	if (r_page.unpacked_size < 0 || r_page.packed_size < 0) {
		return _fail_page(r_page, "has a negative size", r_message);
	}
	const bool is_dictionary = r_page.type == PAGE_TYPE_DICTIONARY;
	const bool is_known = is_dictionary || r_page.type == PAGE_TYPE_DATA || r_page.type == PAGE_TYPE_DATA_V2;
	if (is_known) {
		if (!counts.is_there) {
			return _fail_page(r_page, "does not describe its values", r_message);
		}
		if (counts.value_count < 0) {
			return _fail_page(r_page, "has a negative number of values", r_message);
		}
		if (r_page.unpacked_size > ParquetFormat::MAX_BLOCK_SIZE || r_page.packed_size > MAX_PACKED_SIZE || counts.value_count > MAX_PAGE_VALUES) {
			return _fail_page(r_page, vformat("takes more than %d MiB", ParquetFormat::MAX_BLOCK_SIZE / (1024 * 1024)), r_message, ERR_OUT_OF_MEMORY);
		}
	}
	if (r_page.packed_size > end - r_page.body_place) {
		return _fail_page(r_page, "is longer than the column", r_message);
	}
	if (!is_known) {
		return OK;
	}

	r_page.value_count = counts.value_count;
	r_page.encoding = counts.encoding;
	r_page.is_packed = part.compression != ParquetOptions::COMPRESSION_NONE && counts.is_packed;
	if (!r_page.is_packed && r_page.packed_size != r_page.unpacked_size) {
		return _fail_page(r_page, "has two different sizes, but is not packed", r_message);
	}
	if (r_page.type == PAGE_TYPE_DATA_V2) {
		r_page.missing_count = counts.missing_count;
		r_page.levels_size = counts.levels_size;
		if (counts.repeated_size != 0 || counts.levels_size < 0 || counts.levels_size > r_page.packed_size || counts.levels_size > r_page.unpacked_size) {
			return _fail_page(r_page, "has levels of a wrong size", r_message);
		}
		if (counts.missing_count < 0 || counts.missing_count > counts.value_count) {
			return _fail_page(r_page, "has a wrong number of missing values", r_message);
		}
	}
	if (r_page.encoding != ENCODING_PLAIN && r_page.encoding != ENCODING_PLAIN_DICTIONARY && (is_dictionary || r_page.encoding != ENCODING_RLE_DICTIONARY)) {
		r_message = "uses the encoding " + ParquetFormat::get_encoding_name(r_page.encoding);
		return ERR_UNAVAILABLE;
	}
	if (r_page.type == PAGE_TYPE_DATA && column.can_be_missing && counts.level_encoding != ENCODING_RLE) {
		r_message = "uses the encoding " + ParquetFormat::get_encoding_name(counts.level_encoding);
		return ERR_UNAVAILABLE;
	}
	return OK;
}

Error ParquetPageReader::_read_body(const Page &p_page, LocalVector<uint8_t> &r_body, String &r_message) const {
	LocalVector<uint8_t> packed;
	if (p_page.packed_size > 0) {
		packed.resize_uninitialized(uint32_t(p_page.packed_size));
		file->seek(uint64_t(p_page.body_place));
		if (file->get_buffer(packed.ptr(), packed.size()) != packed.size()) {
			return _fail_page(p_page, "cannot be read", r_message);
		}
	}
	if (p_page.has_checksum && uint32_t(crc32(0, packed.ptr(), packed.size())) != p_page.checksum) {
		return _fail_page(p_page, "has changed bytes, its checksum is wrong", r_message);
	}
	if (!p_page.is_packed) {
		r_body = std::move(packed);
		return OK;
	}
	// The levels of a V2 page are never packed.
	const uint32_t levels_size = uint32_t(MAX(int64_t(0), p_page.levels_size));
	r_body.clear();
	_append_bytes(r_body, packed.ptr(), levels_size);
	r_body.resize_uninitialized(uint32_t(p_page.unpacked_size));
	// Nothing to unpack if every value of a V2 page is missing.
	if (r_body.size() > levels_size && !_unpack(part.compression, packed.ptr() + levels_size, packed.size() - levels_size, r_body.ptr() + levels_size, r_body.size() - levels_size)) {
		return _fail_page(p_page, "cannot be unpacked", r_message);
	}
	return OK;
}

// Runs and packed groups up to `p_count` numbers. False when the bytes end too early, a run is empty or a number is not below `p_limit`.
template <typename T>
static bool _read_runs(ParquetThriftReader &r_reader, int p_width, uint32_t p_count, uint32_t p_limit, T *r_numbers) {
	uint32_t done = 0;
	while (done < p_count) {
		const uint64_t head = r_reader.read_varint();
		const uint64_t length = head >> 1;
		if (r_reader.is_failed() || length == 0) {
			return false;
		}
		const uint32_t left = p_count - done;
		if ((head & 1) == 0) {
			const int byte_count = (p_width + 7) / 8;
			const uint8_t *bytes = r_reader.read_bytes(uint64_t(byte_count));
			if (r_reader.is_failed()) {
				return false;
			}
			uint32_t number = 0;
			for (int i = 0; i < byte_count; i++) {
				number |= uint32_t(bytes[i]) << (i * 8);
			}
			if (number >= p_limit) {
				return false;
			}
			const uint32_t run = uint32_t(MIN(length, uint64_t(left)));
			for (uint32_t i = 0; i < run; i++) {
				r_numbers[done + i] = T(number);
			}
			done += run;
			continue;
		}
		// Groups behind the last number are not looked at.
		const uint64_t groups = MIN(length, (uint64_t(left) + 7) / 8);
		const uint8_t *bytes = r_reader.read_bytes(groups * uint64_t(p_width));
		if (r_reader.is_failed()) {
			return false;
		}
		const uint32_t packed_count = uint32_t(MIN(groups * 8, uint64_t(left)));
		const uint64_t mask = (uint64_t(1) << p_width) - 1;
		uint64_t buffer = 0;
		int bits = 0;
		for (uint32_t i = 0; i < packed_count; i++) {
			while (bits < p_width) {
				buffer |= uint64_t(*bytes++) << bits;
				bits += 8;
			}
			const uint32_t number = uint32_t(buffer & mask);
			if (number >= p_limit) {
				return false;
			}
			buffer >>= p_width;
			bits -= p_width;
			r_numbers[done + i] = T(number);
		}
		done += packed_count;
	}
	return true;
}

static uint32_t _count_present(const ParquetColumnValues &p_values) {
	uint32_t count = 0;
	for (const uint8_t present : p_values.present) {
		count += present;
	}
	return count;
}

// Fills the slots that are there. Null if it worked, else the reason.
static const char *_read_plain(ParquetThriftReader &r_reader, ParquetColumnValues &r_values) {
	static constexpr const char *TOO_SHORT = "has too few bytes for its values";
	const uint32_t count = _count_present(r_values);
	if (r_values.type == Variant::BOOL) {
		const uint8_t *bytes = r_reader.read_bytes((uint64_t(count) + 7) / 8);
		if (r_reader.is_failed()) {
			return TOO_SHORT;
		}
		uint32_t bit = 0;
		for (uint32_t i = 0; i < r_values.size(); i++) {
			if (r_values.present[i] != 0) {
				r_values.bools[i] = uint8_t((bytes[bit / 8] >> (bit % 8)) & 1);
				bit++;
			}
		}
		return nullptr;
	}
	if (r_values.type == Variant::INT || r_values.type == Variant::FLOAT) {
		const uint8_t *bytes = r_reader.read_bytes(uint64_t(count) * 8);
		if (r_reader.is_failed()) {
			return TOO_SHORT;
		}
		for (uint32_t i = 0; i < r_values.size(); i++) {
			if (r_values.present[i] == 0) {
				continue;
			}
			if (r_values.type == Variant::INT) {
				r_values.ints[i] = int64_t(decode_uint64(bytes));
			} else {
				r_values.floats[i] = decode_double(bytes);
			}
			bytes += 8;
		}
		return nullptr;
	}
	for (uint32_t i = 0; i < r_values.size(); i++) {
		if (r_values.present[i] == 0) {
			continue;
		}
		const uint8_t *length = r_reader.read_bytes(4);
		if (r_reader.is_failed()) {
			return TOO_SHORT;
		}
		// At most 64 MiB, because the body is not larger.
		const uint32_t size = decode_uint32(length);
		const uint8_t *bytes = r_reader.read_bytes(size);
		if (r_reader.is_failed()) {
			return TOO_SHORT;
		}
		if (size == 0) {
			continue;
		}
		if (r_values.type == Variant::PACKED_BYTE_ARRAY) {
			PackedByteArray &value = r_values.byte_arrays[i];
			value.resize_uninitialized(size);
			memcpy(value.ptrw(), bytes, size);
			continue;
		}
		if (!ParquetFormat::is_valid_text(bytes, size)) {
			return "has a text that is not valid UTF-8";
		}
		String text = String::utf8(reinterpret_cast<const char *>(bytes), int(size));
		if (size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
			// `String` takes it for a mark of the file and drops it.
			text = String::chr(0xFEFF) + text;
		}
		r_values.texts[i] = text;
	}
	return nullptr;
}

// Fills the slots that are there from the dictionary. Null if it worked, else the reason.
static const char *_read_numbers(ParquetThriftReader &r_reader, const ParquetColumnValues &p_dictionary, ParquetColumnValues &r_values) {
	const uint32_t count = _count_present(r_values);
	if (count == 0) {
		return nullptr;
	}
	const uint8_t *width = r_reader.read_bytes(1);
	if (r_reader.is_failed()) {
		return "has too few bytes for its values";
	}
	if (*width > 32) {
		return "has numbers of more than 32 bits";
	}
	LocalVector<uint32_t> numbers;
	numbers.resize_uninitialized(count);
	if (!_read_runs(r_reader, *width, count, p_dictionary.size(), numbers.ptr())) {
		return "has a wrong number for a value of its dictionary";
	}
	uint32_t next = 0;
	for (uint32_t i = 0; i < r_values.size(); i++) {
		if (r_values.present[i] == 0) {
			continue;
		}
		const uint32_t number = numbers[next++];
		switch (r_values.type) {
			case Variant::BOOL: {
				r_values.bools[i] = p_dictionary.bools[number];
			} break;
			case Variant::INT: {
				r_values.ints[i] = p_dictionary.ints[number];
			} break;
			case Variant::FLOAT: {
				r_values.floats[i] = p_dictionary.floats[number];
			} break;
			case Variant::STRING: {
				r_values.texts[i] = p_dictionary.texts[number];
			} break;
			default: {
				r_values.byte_arrays[i] = p_dictionary.byte_arrays[number];
			} break;
		}
	}
	return nullptr;
}

Error ParquetPageReader::_read_dictionary(String &r_message) {
	if (is_dictionary_read) {
		return OK;
	}
	LocalVector<uint8_t> body;
	const Error error = _read_body(dictionary_page, body, r_message);
	if (error != OK) {
		return error;
	}
	dictionary.reset(Variant::Type(column.value_type), uint32_t(dictionary_page.value_count));
	for (uint8_t &present : dictionary.present) {
		present = 1;
	}
	ParquetThriftReader reader(body.ptr(), body.size());
	const char *reason = _read_plain(reader, dictionary);
	if (reason) {
		dictionary.reset(dictionary.type);
		return _fail_page(dictionary_page, reason, r_message);
	}
	is_dictionary_read = true;
	return OK;
}

Error ParquetPageReader::open(const Ref<FileAccess> &p_file, const ParquetColumn &p_column, const ParquetColumnPart &p_part, String &r_message) {
	*this = ParquetPageReader();
	r_message = String();
	if (p_file.is_null() || p_column.value_type == Variant::NIL || p_part.compression > ParquetOptions::COMPRESSION_GZIP) {
		r_message = "the column cannot be read";
		return ERR_INVALID_PARAMETER;
	}
	const int64_t start = p_part.dictionary_offset > 0 ? MIN(p_part.dictionary_offset, p_part.values_offset) : p_part.values_offset;
	const int64_t length = int64_t(p_file->get_length());
	if (start < 0 || start > length || p_part.packed_size < 0 || p_part.packed_size > length - start || p_part.value_count < 0) {
		r_message = "the values are outside the file";
		return ERR_FILE_CORRUPT;
	}
	file = p_file;
	column = p_column;
	part = p_part;
	place = start;
	end = start + p_part.packed_size;
	return OK;
}

Error ParquetPageReader::next_page(String &r_message) {
	r_message = String();
	has_page = false;
	while (place < end) {
		Page found;
		const Error error = _read_head(found, r_message);
		if (error != OK) {
			return error;
		}
		if (found.type == PAGE_TYPE_DICTIONARY) {
			if (!is_first_page) {
				return _fail_page(found, "is a dictionary behind other pages", r_message);
			}
			dictionary_page = found;
			has_dictionary = true;
		}
		const bool is_data = found.type == PAGE_TYPE_DATA || found.type == PAGE_TYPE_DATA_V2;
		if (is_data) {
			if (found.value_count > part.value_count - next_record) {
				return _fail_page(found, "has more records than the group", r_message);
			}
			if (found.encoding != ENCODING_PLAIN && !has_dictionary) {
				return _fail_page(found, "needs a dictionary, but there is none", r_message);
			}
		}
		is_first_page = false;
		place = found.body_place + found.packed_size;
		if (is_data && found.value_count > 0) {
			page = found;
			first_record = next_record;
			next_record += found.value_count;
			has_page = true;
			return OK;
		}
	}
	if (next_record != part.value_count) {
		r_message = vformat("the pages have %d records, the group has %d", next_record, part.value_count);
		return ERR_FILE_CORRUPT;
	}
	return ERR_FILE_EOF;
}

Error ParquetPageReader::read_page(ParquetColumnValues &r_values, String &r_message) {
	r_message = String();
	r_values.reset(Variant::Type(column.value_type));
	if (!has_page) {
		r_message = "there is no page";
		return ERR_UNCONFIGURED;
	}
	LocalVector<uint8_t> body;
	Error error = _read_body(page, body, r_message);
	if (error != OK) {
		return error;
	}
	if (page.encoding != ENCODING_PLAIN) {
		error = _read_dictionary(r_message);
		if (error != OK) {
			return error;
		}
	}

	ParquetThriftReader reader(body.ptr(), body.size());
	const uint32_t count = uint32_t(page.value_count);
	uint64_t levels_size = uint64_t(MAX(int64_t(0), page.levels_size));
	if (page.levels_size < 0 && column.can_be_missing) {
		const uint8_t *length = reader.read_bytes(4);
		levels_size = length ? decode_uint32(length) : 0;
	}
	const uint8_t *levels = reader.read_bytes(levels_size);
	LocalVector<uint8_t> present;
	present.resize_uninitialized(count);
	bool is_marked = !reader.is_failed();
	if (is_marked && column.can_be_missing) {
		ParquetThriftReader level_reader(levels, levels_size);
		is_marked = _read_runs(level_reader, 1, count, 2, present.ptr());
	} else {
		memset(present.ptr(), 1, count);
	}
	if (!is_marked) {
		return _fail_page(page, "has wrong marks for missing values", r_message);
	}

	r_values.reset(r_values.type, count);
	r_values.present = std::move(present);
	const char *reason = nullptr;
	if (page.missing_count >= 0 && page.missing_count != int64_t(count - _count_present(r_values))) {
		reason = "has a wrong number of missing values";
	} else if (page.encoding == ENCODING_PLAIN) {
		reason = _read_plain(reader, r_values);
	} else {
		reason = _read_numbers(reader, dictionary, r_values);
	}
	if (reason) {
		r_values.reset(r_values.type);
		return _fail_page(page, reason, r_message);
	}
	return OK;
}
