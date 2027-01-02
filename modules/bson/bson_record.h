/**************************************************************************/
/*  bson_record.h                                                         */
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

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// The bytes of one BSON record, https://bsonspec.org/spec.html (#3221). A file holds record after record without a header.
// Nothing here trusts a length of the file: each one is checked against the bytes that are left before it is used. Nothing prints.
namespace BSONRecord {

// The record itself is the first level.
constexpr int MAX_DEPTH = 512;
// The length of a record and its end.
constexpr int64_t MIN_SIZE = 5;

// What one call over many records reports. The caller sets `record` and `offset` before each of them.
struct Report {
	int64_t record = 1; // Its number in the file, the first is 1.
	int64_t offset = 0; // Its first byte in the file.

	Error error = OK;
	String message; // With the number of the record, the byte of the file and the field.
	String field; // `player.items[2].name`

	// The fields that stand twice in a record: the first ones with their place, and how many there are.
	static constexpr int MAX_DOUBLE_FIELDS = 100;
	PackedStringArray double_fields;
	int64_t double_field_count = 0;

	PackedStringArray get_warnings() const;
};

// Checks the first 4 bytes of a record: `p_available` is how many bytes are left in the file, more than `p_bytes` needs to hold.
Error get_size(const uint8_t *p_bytes, int64_t p_available, Report &r_report, int64_t &r_size);
// Reads the record at the start of `p_bytes`. `r_record` and `r_size` are unchanged after an error.
Error read(const uint8_t *p_bytes, int64_t p_available, Report &r_report, Dictionary &r_record, int64_t &r_size);
// `p_record` holds plain values as the DataMapper gives them, with dates and bytes. `r_bytes` holds this record alone.
Error write(const Dictionary &p_record, Report &r_report, LocalVector<uint8_t> &r_bytes);

// Whether the Dictionary stands for a type Godot does not have, such as `{"$oid": "..."}`, also when its content is wrong: it is
// a value, no record. False for `{"$document": {...}}`, a plain record that has one of these keys.
bool is_mark(const Dictionary &p_fields);
// For `DataMapper::Settings::open_record`: the fields of a wrapped record. A mark fits into no typed variable: the text says so.
String open_record(Dictionary &r_fields);

} // namespace BSONRecord
