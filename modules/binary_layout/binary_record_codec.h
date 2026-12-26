/**************************************************************************/
/*  binary_record_codec.h                                                 */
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

#include "binary_layout.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// The bytes of a record, shared by the reader and the writer (#859): a copy of the fields of a layout taken when a file is
// opened, so that a later change of the layout does not move the offsets of an open file; and the encoding of one field.
struct BinaryRecordPlan {
	// The block of a record: its first record and how many records it holds (the last block of a file is shorter).
	struct Block {
		int64_t first = 0;
		int64_t count = 0;
	};

	LocalVector<BinaryLayout::Field> fields;
	// The OBJECT field that owns a field (`reward` owns `reward.gold`), else -1. A field of an absent object is not stored.
	LocalVector<int> owner;
	// The names as texts: the keys of the records.
	LocalVector<String> names;
	HashMap<String, int> exact;
	HashMap<String, int> normal;
	uint64_t record_size = 0;
	// `records_per_block` in field order; 1 in record order, so that one formula places the values of both orders.
	int64_t block_records = 1;
	bool truncate = false;

	// Takes the fields of `p_layout`. ERR_UNCONFIGURED (null or empty layout), ERR_INVALID_DATA (a field without a name),
	// ERR_OUT_OF_MEMORY (a record above 16 MiB, in field order a block above 64 MiB).
	Error make(const Ref<BinaryLayout> &p_layout, String &r_message);
	// The field a key of a record names: the exact name, else any of the four cases. -1 if none.
	int find(const String &p_key) const;
	// The block of the record in a file of `p_total` records.
	Block get_block(int64_t p_record, int64_t p_total) const;
	// The place of the value in the file, in bytes; `p_block` is the block of the record.
	uint64_t get_place(const BinaryLayout::Field &p_field, int64_t p_record, const Block &p_block) const;
};

namespace BinaryRecordCodec {
// Writes `p_value` into the bytes of the field at `p_destination` (already zero). ERR_INVALID_DATA with the reason in `r_message`
// when the value does not fit (never clamped).
Error encode_field(const BinaryLayout::Field &p_field, const Variant &p_value, bool p_truncate, uint8_t *p_destination, String &r_message);
// Reads the field from `p_source`. ERR_INVALID_DATA for a bad bool byte, a text that is no UTF-8 or a uint64 above int64.
Error decode_field(const BinaryLayout::Field &p_field, const uint8_t *p_source, Variant &r_value, String &r_message);
} //namespace BinaryRecordCodec
