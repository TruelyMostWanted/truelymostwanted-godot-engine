/**************************************************************************/
/*  parquet_encoding.h                                                    */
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

#include "parquet_format.h"
#include "parquet_options.h"

// The pages of a column of a Parquet file (#2220): packing the values of one group and reading them back page by page.

// The values of one column: a slot per record, also for a missing one (0, `false` or empty). Only the list of `type` is used.
struct ParquetColumnValues {
	Variant::Type type = Variant::NIL;
	// Per record 1 = there, 0 = missing.
	LocalVector<uint8_t> present;
	LocalVector<uint8_t> bools;
	LocalVector<int64_t> ints;
	LocalVector<double> floats;
	LocalVector<String> texts;
	LocalVector<PackedByteArray> byte_arrays;

	uint32_t size() const { return present.size(); }
	// Empties all lists, then makes `p_size` missing slots of the type.
	void reset(Variant::Type p_type, uint32_t p_size = 0);
	// Null = missing. ERR_INVALID_DATA for a value the type does not take, then nothing is added.
	Error append(const Variant &p_value);
	// Null if it is missing.
	Variant get_value(uint32_t p_index) const;
};

namespace ParquetPages {
// The bytes of values in a page that is written; a larger single value gets its own page.
inline constexpr int64_t PAGE_VALUE_SIZE = 1024 * 1024;
inline constexpr uint32_t MAX_PAGE_RECORDS = 131072;

// Appends the pages of one group to `r_bytes`. `p_place` is the place in the file where they start (4 or later).
// `r_unpacked_size` is the size before packing, with the page headers as in `packed_size`. No values: nothing is appended.
// ERR_INVALID_PARAMETER (wrong type or place), ERR_INVALID_DATA (a value is missing in a column that needs all, or a text is no
// valid UTF-8), ERR_OUT_OF_MEMORY (a page above 64 MiB, a part above 2 GiB), FAILED (packing failed). Then nothing is appended,
// `r_message` has the reason and `r_wrong_record` the record in the group, or -1.
Error encode_column(const ParquetColumn &p_column, const ParquetColumnValues &p_values, ParquetOptions::CompressionKind p_compression, int64_t p_place, LocalVector<uint8_t> &r_bytes, ParquetColumnPart &r_part, int64_t &r_unpacked_size, int64_t &r_wrong_record, String &r_message);
} //namespace ParquetPages

// Reads one column of one group, page by page. It keeps its own place in the file, so many readers can share one `FileAccess`.
// Errors: ERR_FILE_CORRUPT (broken), ERR_UNAVAILABLE (an encoding that is not read), ERR_OUT_OF_MEMORY (a page or dictionary above
// 64 MiB). `r_message` has the reason, without path and column; for ERR_UNAVAILABLE it is the end of a sentence, as in
// `ParquetFooter::unreadable`.
class ParquetPageReader {
public:
	// What the header of a page says.
	struct Page {
		int type = 0;
		int encoding = 0;
		int64_t value_count = 0;
		// -1 = the header does not say it.
		int64_t missing_count = -1;
		// Of the levels in front of the packed bytes (V2); -1 = they are inside the body (V1).
		int64_t levels_size = -1;
		int64_t unpacked_size = 0;
		int64_t packed_size = 0;
		uint32_t checksum = 0;
		bool has_checksum = false;
		bool is_packed = false;
		// Places in the file.
		int64_t place = 0;
		int64_t body_place = 0;
	};

private:
	Ref<FileAccess> file;
	ParquetColumn column;
	ParquetColumnPart part;
	// Of the next page and of the bytes behind the last one.
	int64_t place = 0;
	int64_t end = 0;
	int64_t next_record = 0;
	bool is_first_page = true;

	Page page;
	int64_t first_record = 0;
	bool has_page = false;

	Page dictionary_page;
	bool has_dictionary = false;
	bool is_dictionary_read = false;
	ParquetColumnValues dictionary;

	Error _read_head(Page &r_page, String &r_message) const;
	Error _read_body(const Page &p_page, LocalVector<uint8_t> &r_body, String &r_message) const;
	Error _read_dictionary(String &r_message);

public:
	// ERR_INVALID_PARAMETER without a file or for a column that cannot be read.
	Error open(const Ref<FileAccess> &p_file, const ParquetColumn &p_column, const ParquetColumnPart &p_part, String &r_message);
	// Goes to the next page and reads only its header. ERR_FILE_EOF after the last one.
	Error next_page(String &r_message);
	// The first record of the page, counted from the start of the group, and the number of its records.
	int64_t get_first_record() const { return first_record; }
	int64_t get_record_count() const { return has_page ? page.value_count : 0; }
	// Unpacks the page: one slot per record. On an error `r_values` is empty. ERR_UNCONFIGURED without a page.
	Error read_page(ParquetColumnValues &r_values, String &r_message);
};
