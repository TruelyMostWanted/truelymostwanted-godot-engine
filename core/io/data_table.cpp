/**************************************************************************/
/*  data_table.cpp                                                        */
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

#include "data_table.h"

#include "core/core_string_names.h"
#include "core/io/data_operation.h"
#include "core/io/data_table_reader.h"
#include "core/io/number_text.h"
#include "core/io/resource_format_binary.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"
#include "core/variant/variant_utility.h"

#include <thirdparty/grisu2/grisu2.h>

// Inserts `p_count` default values at `p_at`.
template <typename T>
static void _data_table_insert_cells(Vector<T> &r_data, int p_at, int p_count) {
	const int old_size = r_data.size();
	r_data.resize(old_size + p_count);
	T *w = r_data.ptrw();
	for (int i = old_size - 1; i >= p_at; i--) {
		w[i + p_count] = w[i];
	}
	for (int i = 0; i < p_count; i++) {
		w[p_at + i] = T();
	}
}

template <typename T>
static void _data_table_remove_cells(Vector<T> &r_data, int p_at, int p_count) {
	const int old_size = r_data.size();
	T *w = r_data.ptrw();
	for (int i = p_at + p_count; i < old_size; i++) {
		w[i - p_count] = w[i];
	}
	r_data.resize(old_size - p_count);
}

template <typename T>
static void _data_table_reset_cell(Vector<T> &r_data, int p_row) {
	r_data.write[p_row] = T();
}

template <typename T>
static void _data_table_resize(Vector<T> &r_data, int p_rows) {
	r_data.resize_initialized(p_rows);
}

static void _data_table_insert_cells(StringColumn &r_data, int p_at, int p_count) {
	r_data.insert_rows(p_at, p_count);
}

static void _data_table_remove_cells(StringColumn &r_data, int p_at, int p_count) {
	r_data.remove_rows(p_at, p_count);
}

static void _data_table_reset_cell(StringColumn &r_data, int p_row) {
	r_data.set(p_row, nullptr, 0);
}

static void _data_table_resize(StringColumn &r_data, int p_rows) {
	r_data.resize(p_rows);
}

// Absent cells of a column: one bit per row, allocated with the first absent cell (empty: every cell present),
// plus the number of set bits. Bits past the last row are always 0.
static bool _data_table_get_bit(const LocalVector<uint64_t> &p_bits, int p_row) {
	return (p_bits[p_row >> 6] >> (p_row & 63)) & 1;
}

static void _data_table_set_bit(LocalVector<uint64_t> &r_bits, int p_row, bool p_value) {
	const uint64_t mask = uint64_t(1) << (p_row & 63);
	if (p_value) {
		r_bits[p_row >> 6] |= mask;
	} else {
		r_bits[p_row >> 6] &= ~mask;
	}
}

// Grows the bitset to hold `p_rows` rows; new words are 0.
static void _data_table_reserve_bits(LocalVector<uint64_t> &r_bits, int p_rows) {
	const uint32_t words = uint32_t((p_rows + 63) / 64);
	if (r_bits.size() < words) {
		r_bits.resize_initialized(words);
	}
}

// Inserts `p_count` absent rows at `p_at` into a column of `p_old_rows` rows. O(p_count) when appending.
static void _data_table_insert_absent(LocalVector<uint64_t> &r_bits, int &r_absent_count, int p_at, int p_count, int p_old_rows) {
	_data_table_reserve_bits(r_bits, p_old_rows + p_count);
	if (r_absent_count > 0) {
		for (int row = p_old_rows - 1; row >= p_at; row--) {
			_data_table_set_bit(r_bits, row + p_count, _data_table_get_bit(r_bits, row));
		}
	}
	for (int row = p_at; row < p_at + p_count; row++) {
		_data_table_set_bit(r_bits, row, true);
	}
	r_absent_count += p_count;
}

static void _data_table_remove_absent(LocalVector<uint64_t> &r_bits, int &r_absent_count, int p_at, int p_count, int p_old_rows) {
	if (r_absent_count == 0) {
		return;
	}
	for (int row = p_at; row < p_at + p_count; row++) {
		if (_data_table_get_bit(r_bits, row)) {
			r_absent_count--;
		}
	}
	for (int row = p_at; row < p_old_rows - p_count; row++) {
		_data_table_set_bit(r_bits, row, _data_table_get_bit(r_bits, row + p_count));
	}
	for (int row = MAX(p_at, p_old_rows - p_count); row < p_old_rows; row++) {
		_data_table_set_bit(r_bits, row, false);
	}
}

// DataTableColumn.coerce(), and any data value as text in a String column.
static bool _data_table_convert(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	if (DataTable::coerce(p_type, p_value, r_value)) {
		return true;
	}
	if (p_type == Variant::STRING && DataTable::is_data_type(p_value.get_type())) {
		r_value = DataTable::value_to_text(p_value);
		return true;
	}
	return false;
}

static bool _data_field_is_array_type(Variant::Type p_type) {
	return p_type == Variant::ARRAY || (p_type >= Variant::PACKED_BYTE_ARRAY && p_type <= Variant::PACKED_VECTOR4_ARRAY);
}

String DataTable::value_to_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::FLOAT: {
			// The shortest text that reads back as the same double.
			const double number = p_value;
			if (Math::is_nan(number)) {
				return "nan";
			}
			if (Math::is_inf(number)) {
				return number > 0 ? "inf" : "-inf";
			}
			return String::num_scientific(number);
		}
		case Variant::BOOL:
		case Variant::INT:
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return String(p_value);
		default:
			return VariantUtilityFunctions::var_to_str(p_value);
	}
}

bool DataTable::coerce(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	const Variant::Type value_type = p_value.get_type();
	if (p_type == Variant::NIL || value_type == p_type) {
		r_value = p_value;
		return true;
	}
	if (value_type == Variant::STRING || value_type == Variant::STRING_NAME) {
		return text_to_type(p_type, p_value, r_value);
	}
	if (p_type == Variant::INT && value_type == Variant::FLOAT) {
		const double number = p_value;
		if (Math::is_finite(number) && number == Math::floor(number)) {
			r_value = (int64_t)number;
			return true;
		}
		return false;
	}
	if (p_type == Variant::FLOAT && value_type == Variant::INT) {
		r_value = (double)(int64_t)p_value;
		return true;
	}
	if (_data_field_is_array_type(p_type) && _data_field_is_array_type(value_type)) {
		r_value = VariantUtilityFunctions::type_convert(p_value, p_type);
		return true;
	}
	return false;
}

bool DataTable::text_to_type(Variant::Type p_type, const String &p_text, Variant &r_value) {
	switch (p_type) {
		case Variant::NIL:
		case Variant::STRING:
			r_value = p_text;
			return true;
		case Variant::STRING_NAME:
			r_value = StringName(p_text);
			return true;
		case Variant::NODE_PATH:
			r_value = NodePath(p_text);
			return true;
		default:
			break;
	}
	const String text = p_text.strip_edges();
	switch (p_type) {
		case Variant::BOOL: {
			const String lower = text.to_lower();
			if (lower == "true" || lower == "1" || lower == "false" || lower == "0") {
				r_value = lower == "true" || lower == "1";
				return true;
			}
			return false;
		}
		case Variant::INT:
			if (text.is_valid_int()) {
				// to_int() clamps a number beyond 64 bits to a limit: only a limit needs the digit count.
				const int64_t number = NumberText::to_int(text);
				if ((number != INT64_MAX && number != INT64_MIN) || NumberText::int_fits(text)) {
					r_value = number;
					return true;
				}
			}
			return false;
		case Variant::FLOAT:
			if (text.is_valid_float()) {
				// Beyond double (`1e999`) the text does not convert (#721).
				double number = 0.0;
				if (!NumberText::to_float(text, number)) {
					return false;
				}
				r_value = number;
				return true;
			}
			if (text == "inf" || text == "-inf") {
				r_value = text == "inf" ? Math::INF : -Math::INF;
				return true;
			}
			if (text == "nan") {
				r_value = Math::NaN;
				return true;
			}
			return false;
		default: {
			// Other types in Godot syntax ("Vector2(1, 2)"), as written by value_to_text().
			const Variant parsed = VariantUtilityFunctions::str_to_var(text);
			if (parsed.get_type() == Variant::STRING || parsed.get_type() == Variant::STRING_NAME) {
				return false;
			}
			return coerce(p_type, parsed, r_value);
		}
	}
}

bool DataTable::is_data_type(Variant::Type p_type) {
	return p_type >= Variant::NIL && p_type < Variant::VARIANT_MAX && p_type != Variant::OBJECT && p_type != Variant::RID && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL;
}

bool DataTable::convert_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	return _data_table_convert(p_type, p_value, r_value);
}

// Orders values of one type by `<`, other values by type; used by sort_rows().
static bool _data_table_less(const Variant &p_a, const Variant &p_b) {
	Variant result;
	bool valid = false;
	Variant::evaluate(Variant::OP_LESS, p_a, p_b, result, valid);
	if (valid) {
		return result.booleanize();
	}
	return p_a.get_type() < p_b.get_type();
}

struct DataTableRowOrder {
	const LocalVector<Variant> *keys = nullptr;
	const LocalVector<uint8_t> *present = nullptr;
	bool descending = false;

	// Absent cells last in both orders; equal keys keep their row order (stable).
	bool operator()(int32_t p_a, int32_t p_b) const {
		const bool has_a = (*present)[p_a] != 0;
		const bool has_b = (*present)[p_b] != 0;
		if (has_a != has_b) {
			return has_a;
		}
		if (has_a) {
			const Variant &key_a = (*keys)[p_a];
			const Variant &key_b = (*keys)[p_b];
			if (_data_table_less(key_a, key_b)) {
				return !descending;
			}
			if (_data_table_less(key_b, key_a)) {
				return descending;
			}
		}
		return p_a < p_b;
	}
};

Variant DataTable::Column::get(int p_row) const {
	switch (type) {
		case Variant::INT:
			return ints[p_row];
		case Variant::FLOAT:
			return floats[p_row];
		case Variant::STRING:
			return texts.get(p_row);
		case Variant::STRING_NAME:
			return StringName(texts.get(p_row));
		case Variant::BOOL:
			return bools[p_row] != 0;
		default:
			return values[p_row];
	}
}

void DataTable::Column::set(int p_row, const Variant &p_value) {
	switch (type) {
		case Variant::INT:
			ints.write[p_row] = p_value.operator int64_t();
			break;
		case Variant::FLOAT:
			floats.write[p_row] = p_value.operator double();
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			texts.set(p_row, p_value.operator String());
			break;
		case Variant::BOOL:
			bools.write[p_row] = p_value.operator bool() ? 1 : 0;
			break;
		default:
			values.write[p_row] = p_value;
			break;
	}
}

// A byte of a text that reads as the same character. NUL and everything beyond ASCII may read differently than written (a byte
// order mark is skipped, broken UTF-8 replaced), so these texts are compared as StringColumn::get() reads them.
static _FORCE_INLINE_ bool _data_table_is_plain(char p_byte) {
	return uint8_t(p_byte) - 1u < 0x7f;
}

uint32_t DataTable::Column::hash_key(const Variant &p_key) const {
	switch (type) {
		case Variant::INT:
			return hash_one_uint64(p_key.operator int64_t());
		case Variant::STRING:
		case Variant::STRING_NAME:
			return hash_fmix32(p_key.operator String().hash());
		default:
			return hash_fmix32(p_key.hash());
	}
}

bool DataTable::Column::has_key(int p_row, const Variant &p_key) const {
	switch (type) {
		case Variant::INT:
			return ints[p_row] == p_key.operator int64_t();
		case Variant::STRING:
		case Variant::STRING_NAME: {
			const String key = p_key;
			const char32_t *chars = key.get_data();
			const char *text = texts.get_ptr(p_row);
			const uint32_t length = texts.get_length(p_row);
			for (uint32_t i = 0; i < length; i++) {
				if (!_data_table_is_plain(text[i])) {
					return texts.get(p_row) == key;
				}
				if (chars[i] != char32_t(text[i])) { // Also at the end of a shorter key, its last character is 0.
					return false;
				}
			}
			return length == uint32_t(key.length());
		}
		default:
			return get(p_row).hash_compare(p_key);
	}
}

Variant DataTable::Column::get_data() const {
	switch (type) {
		case Variant::INT:
			return ints;
		case Variant::FLOAT:
			return floats;
		case Variant::STRING: {
			PackedStringArray result;
			result.resize(texts.size());
			String *w = result.ptrw();
			for (uint32_t i = 0; i < texts.size(); i++) {
				w[i] = texts.get(i);
			}
			return result;
		}
		case Variant::STRING_NAME: {
			Array result;
			result.reserve(texts.size());
			for (uint32_t i = 0; i < texts.size(); i++) {
				result.push_back(StringName(texts.get(i)));
			}
			return result;
		}
		case Variant::BOOL:
			return bools;
		default: {
			Array result;
			result.resize(values.size());
			for (int i = 0; i < values.size(); i++) {
				result[i] = values[i];
			}
			return result;
		}
	}
}

// Storage.

int DataTable::_get_row_count() const {
	return row_count;
}

Variant DataTable::_get_cell(int p_row, int p_column) const {
	return columns[p_column].get(p_row);
}

bool DataTable::_has_cell(int p_row, int p_column) const {
	const Column &column = columns[p_column];
	return column.absent_count == 0 || !_data_table_get_bit(column.absent_bits, p_row);
}

void DataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	if (p_column == key_rows_column && p_row < key_rows_count) {
		// The same key again (set_row() writes the whole row) changes nothing. Only for the types of a key: an Array can be
		// the same one with other content.
		if (!is_key_type(p_value.get_type()) || !_has_cell(p_row, p_column) || !columns[p_column].has_key(p_row, p_value)) {
			_key_rows_changed();
		}
	}
	Column &column = columns[p_column];
	column.set(p_row, p_value);
	if (column.absent_count > 0 && _data_table_get_bit(column.absent_bits, p_row)) {
		_data_table_set_bit(column.absent_bits, p_row, false);
		column.absent_count--;
	}
}

void DataTable::_erase_cell(int p_row, int p_column) {
	if (p_column == key_rows_column && p_row < key_rows_count) {
		_key_rows_changed();
	}
	Column &column = columns[p_column];
	column.visit([&](auto &r_data) { _data_table_reset_cell(r_data, p_row); });
	_data_table_reserve_bits(column.absent_bits, row_count);
	if (!_data_table_get_bit(column.absent_bits, p_row)) {
		_data_table_set_bit(column.absent_bits, p_row, true);
		column.absent_count++;
	}
}

void DataTable::_insert_rows(int p_row, int p_count) {
	if (p_row < key_rows_count) {
		_key_rows_changed(); // Rows at the end change no number: the next search enters them.
	}
	for (Column &column : columns) {
		column.visit([&](auto &r_data) { _data_table_insert_cells(r_data, p_row, p_count); });
		_data_table_insert_absent(column.absent_bits, column.absent_count, p_row, p_count, row_count);
	}
	row_count += p_count;
}

void DataTable::_remove_rows(int p_row, int p_count) {
	if (p_row < key_rows_count) {
		const int left = MAX(p_row, key_rows_count - p_count); // The entered rows that stay.
		const bool gap = p_row > 0 && p_row + p_count < key_rows_straight; // Straight rows before and behind: these need places now.
		// Repeated: the next row with a removed key becomes the first one. Or no row is left, or far too few for the list. Or nobody
		// searched during the last removals: a new list later is cheaper than one more pass for each of them.
		constexpr int MOST_REMOVALS = 8;
		if (gap || key_rows_repeated || left == 0 || uint64_t(left) * 8 < key_rows.size() || key_rows_removals == MOST_REMOVALS) {
			_key_rows_changed();
		} else {
			// The removed rows become -1, the later ones move up. Without a branch, so the compiler can do several at once.
			const int32_t first = p_row + 1;
			const int32_t last = p_row + p_count;
			for (int32_t &row : key_rows) {
				row = (row - (p_count & -int32_t(row > last))) | -int32_t(int(row >= first) & int(row <= last));
			}
			key_rows_removals += key_rows.is_empty() ? 0 : 1; // Only straight rows: no pass, so they can stay.
			key_rows_count = left;
			// Removed from the front, the other straight rows stay straight: their first key goes up as their rows go down.
			key_rows_straight = p_row == 0 ? MAX(0, key_rows_straight - p_count) : MIN(key_rows_straight, p_row);
		}
	}
	for (Column &column : columns) {
		column.visit([&](auto &r_data) { _data_table_remove_cells(r_data, p_row, p_count); });
		_data_table_remove_absent(column.absent_bits, column.absent_count, p_row, p_count, row_count);
	}
	row_count -= p_count;
}

void DataTable::_insert_column(int p_column) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.visit([&](auto &r_data) { _data_table_resize(r_data, row_count); });
	column.absent_bits.clear();
	_data_table_reserve_bits(column.absent_bits, row_count);
	for (int row = 0; row < row_count; row++) {
		_data_table_set_bit(column.absent_bits, row, true);
	}
	column.absent_count = row_count;
}

void DataTable::_remove_column(int p_column) {
	_key_rows_changed();
	Column &column = columns[p_column];
	column.ints.clear();
	column.floats.clear();
	column.texts.clear();
	column.bools.clear();
	column.values.clear();
	column.absent_bits.clear();
	column.absent_count = 0;
}

// Text columns written out of row order hold unused bytes and an end per row, appended ones spare capacity: back to
// one exact block.
void DataTable::_compact_texts() {
	for (Column &column : columns) {
		if (column.texts.needs_compaction()) {
			column.texts.compact();
		}
	}
}

// Columns.

void DataTable::_key_rows_changed() const {
	key_rows.reset(); // Rarely dropped, so a table nobody searches again keeps no memory.
	key_rows_column = -1;
	key_rows_count = 0;
	key_rows_straight = 0;
	key_rows_used = 0;
	key_rows_removals = 0;
	key_rows_repeated = false;
}

// The row of a key, or -1 and the free place for it.
int DataTable::_find_key(const Column &p_column, const Variant &p_key, uint32_t &r_place) const {
	if (key_rows_straight > 0) {
		// Only an int column has such rows. Unsigned: the distance of two far keys does not overflow.
		const uint64_t row = uint64_t(p_key.operator int64_t()) - uint64_t(p_column.ints[0]);
		if (row < uint64_t(key_rows_straight)) {
			return int(row);
		}
	}
	const uint32_t size = key_rows.size();
	if (size == 0) {
		return -1;
	}
	// The upper bits of the product: any size works, not only a power of two.
	r_place = (uint64_t(p_column.hash_key(p_key)) * size) >> 32;
	while (key_rows[r_place] != 0) {
		const int row = key_rows[r_place] - 1;
		if (row >= 0 && p_column.has_key(row, p_key)) {
			return row;
		}
		r_place = r_place + 1 == size ? 0 : r_place + 1;
	}
	return -1;
}

// Enters the rows that came since the last search, all of them if the column is another one.
void DataTable::_enter_keys(int p_column) const {
	if (key_rows_column != p_column) {
		_key_rows_changed();
		key_rows_column = p_column;
	}
	const Column &column = columns[p_column];
	while (key_rows_count < row_count) {
		const int row = key_rows_count;
		if (!_has_cell(row, p_column)) {
			key_rows_count++;
			continue;
		}
		// The key is the first one + the row: it needs no place. Only in an int column, others can hold anything.
		if (row == key_rows_straight && column.type == Variant::INT && uint64_t(column.ints[row]) - uint64_t(column.ints[0]) == uint64_t(row)) {
			key_rows_straight++;
			key_rows_count++;
			continue;
		}
		if ((uint64_t(key_rows_used) + 1) * 4 > uint64_t(key_rows.size()) * 3) {
			// Three of four places are taken, also by removed rows: a new list with 1.5 places per key, and all keys but the
			// straight ones again.
			const uint64_t keys = row_count - key_rows_straight - column.absent_count;
			key_rows.reset();
			key_rows.resize_initialized(MAX(keys + keys / 2, uint64_t(16)));
			key_rows_used = 0;
			key_rows_count = key_rows_straight;
			key_rows_repeated = false;
			continue;
		}
		const Variant key = column.get(row);
		uint32_t place = 0;
		if (_find_key(column, key, place) == -1) {
			key_rows[place] = row + 1;
			key_rows_used++;
		} else {
			key_rows_repeated = true; // The key keeps its first row.
		}
		key_rows_count++;
	}
}

void DataTable::_layout_changed() {
	_key_rows_changed(); // The key column may have changed.
	if (updating_layout) {
		return;
	}
	const Ref<DataResult> result = _sync_columns(true);
	if (!result->is_ok()) {
		WARN_PRINT(result->get_error_message());
	}
}

// A field edited directly (in the Inspector, or through DataLayout.columns) retypes or renames its column.
void DataTable::_field_changed() {
	if (updating_layout) {
		return;
	}
	for (const Column &column : columns) {
		if (column.field.is_valid() && column.field->get_value_type() != column.type) {
			_layout_changed();
			return;
		}
	}
	_emit_columns_changed();
}

void DataTable::_watch_field(const Ref<DataLayoutColumn> &p_field, bool p_watch) {
	if (p_field.is_null()) {
		return;
	}
	const Callable callable = callable_mp(this, &DataTable::_field_changed);
	const bool connected = p_field->is_connected(CoreStringName(changed), callable);
	if (p_watch && !connected) {
		p_field->connect_changed(callable);
	} else if (!p_watch && connected) {
		p_field->disconnect_changed(callable);
	}
}

void DataTable::_emit_columns_changed() {
	_key_rows_changed();
	emit_signal(SNAME("columns_changed"));
	emit_changed();
}

void DataTable::_insert_field(int p_column, const Ref<DataLayoutColumn> &p_field) {
	if (layout.is_null()) {
		// The table's own layout, created with the first column (the property default stays null).
		Ref<DataLayout> own;
		own.instantiate();
		updating_layout = true;
		set_layout(own);
		updating_layout = false;
	}
	TypedArray<DataLayoutColumn> fields = layout->get_columns();
	fields.insert(p_column, p_field);
	updating_layout = true;
	layout->set_columns(fields);
	updating_layout = false;
	Column column;
	column.field = p_field;
	column.type = p_field->get_value_type();
	columns.insert(p_column, column);
	_insert_column(p_column);
	_watch_field(p_field, true);
}

DataTable::ColumnCells DataTable::_take_cells(int p_column) const {
	ColumnCells cells;
	cells.field = columns[p_column].field;
	cells.name = get_column_name(p_column);
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		if (_has_cell(row, p_column)) {
			cells.rows.push_back(row);
			cells.values.push_back(_get_cell(row, p_column));
		}
	}
	return cells;
}

// A result for the cells that did not convert: ok if none, else ERR_INVALID_DATA with the first reason; every reason is a warning.
static Ref<DataResult> _misfit_result(const PackedStringArray &p_misfits) {
	if (p_misfits.is_empty()) {
		return DataResult::create(Variant(), OK);
	}
	return DataResult::create(Variant(), ERR_INVALID_DATA, vformat("%d cells of the table do not convert to the new type of their column.", p_misfits.size()), 0, 0, String(), p_misfits);
}

void DataTable::_restore_cells(int p_column, const ColumnCells &p_cells, PackedStringArray &r_misfits) {
	const Variant::Type column_type = columns[p_column].type;
	for (uint32_t i = 0; i < p_cells.rows.size(); i++) {
		Variant typed;
		if (_data_table_convert(column_type, p_cells.values[i], typed)) {
			_set_cell(p_cells.rows[i], p_column, typed);
		} else {
			r_misfits.push_back(vformat("Row %d, column \"%s\": the value %s does not convert to %s.", p_cells.rows[i] + 1, p_cells.name, DataTable::value_to_text(p_cells.values[i]), Variant::get_type_name(column_type)));
		}
	}
}

// Brings the columns in line with the schema's fields: retypes columns whose field type changed, and rebuilds
// all columns if fields were added, removed or moved (cells follow their field, or a field of the same name).
// p_layout_changed: with the same columns too the layout is another one, e.g. its key column.
Ref<DataResult> DataTable::_sync_columns(bool p_layout_changed) {
	PackedStringArray misfits;
	const TypedArray<DataLayoutColumn> fields = layout.is_valid() ? layout->get_columns() : TypedArray<DataLayoutColumn>();
	bool same_fields = (int)columns.size() == fields.size();
	for (int i = 0; same_fields && i < fields.size(); i++) {
		same_fields = columns[i].field == Ref<DataLayoutColumn>(fields[i]);
	}
	if (same_fields) {
		bool retyped = false;
		for (int i = 0; i < get_column_count(); i++) {
			const Ref<DataLayoutColumn> &field = columns[i].field;
			const Variant::Type field_type = field.is_valid() ? field->get_value_type() : Variant::NIL;
			if (field_type == columns[i].type) {
				continue;
			}
			const ColumnCells cells = _take_cells(i);
			_remove_column(i);
			columns[i].type = field_type;
			_insert_column(i);
			_restore_cells(i, cells, misfits);
			retyped = true;
		}
		if (retyped || p_layout_changed) {
			_emit_columns_changed();
		}
		return _misfit_result(misfits);
	}

	LocalVector<ColumnCells> old_cells;
	for (int i = 0; i < get_column_count(); i++) {
		old_cells.push_back(_take_cells(i));
	}
	while (!columns.is_empty()) {
		const int last = get_column_count() - 1;
		_remove_column(last);
		_watch_field(columns[last].field, false);
		columns.remove_at(last);
	}
	for (int i = 0; i < fields.size(); i++) {
		Column column;
		column.field = fields[i];
		column.type = column.field.is_valid() ? column.field->get_value_type() : Variant::NIL;
		columns.push_back(column);
		_insert_column(i);
		_watch_field(column.field, true);
		ColumnCells *source = nullptr;
		for (ColumnCells &cells : old_cells) {
			if (!cells.restored && cells.field == column.field) {
				source = &cells;
				break;
			}
		}
		for (ColumnCells &cells : old_cells) {
			if (source == nullptr && column.field.is_valid() && !cells.restored && cells.name == column.field->get_name()) {
				source = &cells;
			}
		}
		if (source) {
			source->restored = true;
			_restore_cells(i, *source, misfits);
		}
	}
	_emit_columns_changed();
	return _misfit_result(misfits);
}

void DataTable::set_layout(const Ref<DataLayout> &p_layout) {
	if (p_layout == layout) {
		return;
	}
	if (layout.is_valid()) {
		layout->disconnect_changed(callable_mp(this, &DataTable::_layout_changed));
	}
	layout = p_layout;
	if (layout.is_valid()) {
		layout->connect_changed(callable_mp(this, &DataTable::_layout_changed));
	}
	_layout_changed();
}

void DataTable::set_table_name(const StringName &p_name) {
	table_name = p_name;
	emit_changed();
}

void DataTable::set_row_name(const StringName &p_name) {
	row_name = p_name;
	emit_changed();
}

void DataTable::set_columns(const TypedArray<DataLayoutColumn> &p_columns) {
	HashSet<StringName> names;
	for (int i = 0; i < p_columns.size(); i++) {
		const Ref<DataLayoutColumn> column = p_columns[i];
		ERR_FAIL_COND_MSG(column.is_null(), vformat("The column %d is null.", i));
		ERR_FAIL_COND_MSG(names.has(column->get_name()), vformat("The column name \"%s\" is used twice.", column->get_name()));
		names.insert(column->get_name());
	}
	if (layout.is_null()) {
		Ref<DataLayout> own;
		own.instantiate();
		updating_layout = true;
		set_layout(own);
		updating_layout = false;
	}
	layout->set_columns(p_columns.duplicate());
}

TypedArray<DataLayoutColumn> DataTable::get_columns() const {
	return layout.is_valid() ? TypedArray<DataLayoutColumn>(layout->get_columns().duplicate()) : TypedArray<DataLayoutColumn>();
}

StringName DataTable::get_column_name(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), StringName());
	const Ref<DataLayoutColumn> &field = columns[p_column].field;
	return field.is_valid() ? field->get_name() : StringName();
}

Variant::Type DataTable::get_column_type(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant::NIL);
	return columns[p_column].type;
}

int DataTable::find_column(const StringName &p_name) const {
	for (int i = 0; i < get_column_count(); i++) {
		if (get_column_name(i) == p_name) {
			return i;
		}
	}
	return -1;
}

void DataTable::add_column(const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND_MSG(p_name == StringName(), "A column needs a name.");
	ERR_FAIL_COND_MSG(find_column(p_name) != -1, vformat("The table already has a column \"%s\".", p_name));
	ERR_FAIL_COND_MSG(!DataTable::is_data_type(p_type), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	const int at = p_at < 0 ? get_column_count() : p_at;
	ERR_FAIL_INDEX(at, get_column_count() + 1);
	Ref<DataLayoutColumn> field;
	field.instantiate();
	field->set_name(p_name);
	field->set_value_type(p_type);
	_insert_field(at, field);
	_emit_columns_changed();
}

void DataTable::add_columns(const Dictionary &p_columns) {
	HashSet<StringName> names;
	for (const KeyValue<Variant, Variant> &entry : p_columns) {
		ERR_FAIL_COND_MSG(entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME, "The keys of the dictionary must be column names (String).");
		const StringName column_name = entry.key;
		ERR_FAIL_COND_MSG(column_name == StringName(), "A column needs a name.");
		ERR_FAIL_COND_MSG(find_column(column_name) != -1 || names.has(column_name), vformat("The table already has a column \"%s\".", column_name));
		ERR_FAIL_COND_MSG(entry.value.get_type() != Variant::INT || !DataTable::is_data_type(Variant::Type(int(entry.value))), vformat("The type of column \"%s\" must be a data type of Variant.Type.", column_name));
		names.insert(column_name);
	}
	if (p_columns.is_empty()) {
		return;
	}
	for (const KeyValue<Variant, Variant> &entry : p_columns) {
		Ref<DataLayoutColumn> column;
		column.instantiate();
		column->set_name(entry.key);
		column->set_value_type(Variant::Type(int(entry.value)));
		_insert_field(get_column_count(), column);
	}
	_emit_columns_changed();
}

Dictionary DataTable::get_column_types() const {
	Dictionary types;
	for (int column = 0; column < get_column_count(); column++) {
		types[String(get_column_name(column))] = int(columns[column].type);
	}
	return types;
}

void DataTable::remove_column(int p_column) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	_remove_column(p_column);
	_watch_field(columns[p_column].field, false);
	columns.remove_at(p_column);
	updating_layout = true;
	TypedArray<DataLayoutColumn> remaining = layout->get_columns();
	remaining.remove_at(p_column);
	layout->set_columns(remaining);
	updating_layout = false;
	_emit_columns_changed();
}

void DataTable::rename_column(int p_column, const StringName &p_name) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	ERR_FAIL_COND_MSG(p_name == StringName(), "A column needs a name.");
	ERR_FAIL_COND_MSG(columns[p_column].field.is_null(), "The column has no field in the layout.");
	const int existing = find_column(p_name);
	ERR_FAIL_COND_MSG(existing != -1 && existing != p_column, vformat("The table already has a column \"%s\".", p_name));
	if (existing == p_column) {
		return;
	}
	_key_rows_changed();
	const bool key = get_key_column() == get_column_name(p_column);
	if (layout.is_valid() && !layout->is_built_in()) {
		_own_layout(); // A shared schema keeps its column names.
	}
	updating_layout = true;
	columns[p_column].field->set_name(p_name);
	if (key) {
		layout->set_key_column(p_name);
	}
	updating_layout = false;
	_emit_columns_changed();
}

Ref<DataResult> DataTable::set_column_type(int p_column, Variant::Type p_type) {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Ref<DataResult>());
	ERR_FAIL_COND_V_MSG(columns[p_column].field.is_null(), Ref<DataResult>(), "The column has no field in the layout.");
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataResult>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	updating_layout = true;
	columns[p_column].field->set_value_type(p_type);
	updating_layout = false;
	return _sync_columns();
}

// Rows.

int DataTable::get_row_count() const {
	return _get_row_count();
}

// Sets the cells of the row that `p_values` has (keys are column names); the others are erased if
// `p_erase_missing` is set. Returns false if a key is not a column (ignored; the callers report it once).
bool DataTable::_write_row(int p_row, const Dictionary &p_values, bool p_erase_missing) {
	int matched = 0;
	for (int column = 0; column < get_column_count(); column++) {
		const Variant *value = p_values.getptr(String(get_column_name(column)));
		Variant typed;
		if (value != nullptr) {
			matched++;
			if (_data_table_convert(columns[column].type, *value, typed)) {
				_set_cell(p_row, column, typed);
				continue;
			}
			ERR_PRINT(vformat("The value %s does not convert to the type %s of column \"%s\".", DataTable::value_to_text(*value), Variant::get_type_name(columns[column].type), get_column_name(column)));
		}
		if (p_erase_missing && _has_cell(p_row, column)) {
			_erase_cell(p_row, column);
		}
	}
	return matched == p_values.size();
}

void DataTable::add_row(const Dictionary &p_values) {
	insert_row(get_row_count(), p_values);
}

void DataTable::add_rows(const TypedArray<Dictionary> &p_rows) {
	insert_rows(get_row_count(), p_rows);
}

void DataTable::insert_rows(int p_at, const TypedArray<Dictionary> &p_rows) {
	ERR_FAIL_INDEX(p_at, get_row_count() + 1);
	const int count = p_rows.size();
	if (count == 0) {
		return;
	}
	const int rows = get_row_count();
	_insert_rows(p_at, count);
	if (get_row_count() != rows + count) {
		return; // The source refused the rows (it printed why).
	}
	for (Column &column : columns) {
		if (rows > 0) {
			column.texts.reserve_bytes((uint32_t)MIN(uint64_t(column.texts.get_byte_count()) / rows * count, uint64_t(INT32_MAX)));
		}
	}
	int unknown_keys = 0;
	for (int i = 0; i < count; i++) {
		unknown_keys += _write_row(p_at + i, p_rows[i], false) ? 0 : 1;
	}
	if (count * 2 >= rows) {
		_compact_texts(); // Amortized: only for a batch at least half the size of the table.
	}
	if (unknown_keys > 0) {
		ERR_PRINT(vformat("%d rows have keys that are not columns of the table; they were ignored.", unknown_keys));
	}
	emit_signal(SNAME("rows_inserted"), p_at, count);
	emit_changed();
}

void DataTable::append_chunk(const DataTableChunk &p_chunk, const LocalVector<int> &p_columns) {
	ERR_FAIL_COND(p_columns.size() != p_chunk.columns.size());
	if (p_chunk.rows == 0) {
		return;
	}
	const int at = get_row_count();
	_insert_rows(at, p_chunk.rows);
	if (get_row_count() != at + p_chunk.rows) {
		return; // The source refused the rows (it printed why).
	}
	Variant typed;
	for (uint32_t i = 0; i < p_columns.size(); i++) {
		const int column = p_columns[i];
		if (column == -1) {
			continue; // A column without a name.
		}
		ERR_CONTINUE(column < 0 || column >= get_column_count());
		const DataTableChunk::Cells &cells = p_chunk.columns[i];
		const Variant::Type type = columns[column].type;
		for (int row = 0; row < p_chunk.rows; row++) {
			if (row < (int)cells.present.size() && cells.present[row] && _data_table_convert(type, cells.values[row], typed)) {
				_set_cell(at + row, column, typed);
			}
		}
	}
	if (p_chunk.rows * 2 >= at) {
		_compact_texts();
	}
	emit_signal(SNAME("rows_inserted"), at, p_chunk.rows);
	emit_changed();
}

void DataTable::append_batch(const DataTableRowBatch &p_batch, const LocalVector<int> &p_columns) {
	ERR_FAIL_COND(p_columns.size() != p_batch.columns.size());
	if (p_batch.rows == 0) {
		return;
	}
	const int at = get_row_count();
	const int count = p_batch.rows;
	_insert_rows(at, count);
	// Two columns of a file can be one column of the table (a name twice): the cells of the later one go over
	// those of the first, cell by cell.
	LocalVector<uint8_t> filled;
	filled.resize_initialized(get_column_count());
	Variant typed;
	for (uint32_t i = 0; i < p_columns.size(); i++) {
		if (p_columns[i] == -1) {
			continue; // A column without a name.
		}
		ERR_CONTINUE(p_columns[i] < 0 || p_columns[i] >= get_column_count());
		const bool first = !filled[p_columns[i]];
		filled[p_columns[i]] = 1;
		Column &column = columns[p_columns[i]];
		const DataTableRowBatch::Cells &cells = p_batch.columns[i];
		const uint8_t *present = cells.present.ptr();
		if (!first || !cells.is_typed() || cells.type != column.type) {
			for (int row = 0; row < count; row++) {
				if (present[row] && _data_table_convert(column.type, cells.get(row), typed)) {
					_set_cell(at + row, p_columns[i], typed);
				}
			}
			continue;
		}
		switch (column.type) {
			case Variant::INT:
				memcpy(column.ints.ptrw() + at, cells.ints.ptr(), sizeof(int64_t) * count);
				break;
			case Variant::FLOAT:
				memcpy(column.floats.ptrw() + at, cells.floats.ptr(), sizeof(double) * count);
				break;
			case Variant::BOOL:
				memcpy(column.bools.ptrw() + at, cells.bools.ptr(), count);
				break;
			default:
				column.texts.resize(at); // The empty rows of _insert_rows().
				column.texts.append_rows(cells.texts);
				break;
		}
		for (int row = 0; row < count; row++) {
			if (present[row]) {
				_data_table_set_bit(column.absent_bits, at + row, false);
				column.absent_count--;
			}
		}
	}
	if (count * 2 >= at) {
		_compact_texts();
	}
	emit_signal(SNAME("rows_inserted"), at, count);
	emit_changed();
}

void DataTable::insert_row(int p_row, const Dictionary &p_values) {
	ERR_FAIL_INDEX(p_row, get_row_count() + 1);
	const int rows = get_row_count();
	_insert_rows(p_row, 1);
	if (get_row_count() != rows + 1) {
		return; // The source refused the row (it printed why), for example a row that is not at its end.
	}
	if (!_write_row(p_row, p_values, false)) {
		ERR_PRINT("Some keys of the row are not columns of the table; they were ignored.");
	}
	emit_signal(SNAME("rows_inserted"), p_row, 1);
	emit_changed();
}

void DataTable::remove_rows(int p_row, int p_count) {
	ERR_FAIL_COND(p_count < 0);
	ERR_FAIL_COND_MSG(p_row < 0 || p_row + p_count > get_row_count(), vformat("Rows %d to %d are out of range (%d rows).", p_row, p_row + p_count - 1, get_row_count()));
	if (p_count == 0) {
		return;
	}
	_remove_rows(p_row, p_count);
	emit_signal(SNAME("rows_removed"), p_row, p_count);
	emit_changed();
}

void DataTable::clear_rows() {
	remove_rows(0, get_row_count());
}

Dictionary DataTable::get_row(int p_row) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), Dictionary());
	Dictionary row;
	for (int column = 0; column < get_column_count(); column++) {
		if (_has_cell(p_row, column)) {
			row[String(get_column_name(column))] = _get_cell(p_row, column);
		}
	}
	return row;
}

void DataTable::set_row(int p_row, const Dictionary &p_values) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	if (!_write_row(p_row, p_values, true)) {
		ERR_PRINT("Some keys of the row are not columns of the table; they were ignored.");
	}
	emit_signal(SNAME("cells_changed"), p_row, 0, 1, get_column_count());
	emit_changed();
}

void DataTable::set_rows(const TypedArray<Dictionary> &p_rows) {
	clear_rows();
	add_rows(p_rows);
}

TypedArray<Dictionary> DataTable::get_rows() const {
	TypedArray<Dictionary> records;
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		records.push_back(get_row(row));
	}
	return records;
}

// Cells.

Variant DataTable::get_cell(int p_row, int p_column) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), Variant());
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant());
	if (!_has_cell(p_row, p_column)) {
		return Variant();
	}
	return _get_cell(p_row, p_column);
}

void DataTable::set_cell(int p_row, int p_column, const Variant &p_value) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	ERR_FAIL_INDEX(p_column, get_column_count());
	Variant typed;
	ERR_FAIL_COND_MSG(!_data_table_convert(columns[p_column].type, p_value, typed), vformat("The value %s does not convert to the type %s of column \"%s\".", DataTable::value_to_text(p_value), Variant::get_type_name(columns[p_column].type), get_column_name(p_column)));
	_set_cell(p_row, p_column, typed);
	emit_signal(SNAME("cells_changed"), p_row, p_column, 1, 1);
	emit_changed();
}

bool DataTable::has_cell(int p_row, int p_column) const {
	ERR_FAIL_INDEX_V(p_row, get_row_count(), false);
	ERR_FAIL_INDEX_V(p_column, get_column_count(), false);
	return _has_cell(p_row, p_column);
}

void DataTable::erase_cell(int p_row, int p_column) {
	ERR_FAIL_INDEX(p_row, get_row_count());
	ERR_FAIL_INDEX(p_column, get_column_count());
	if (!_has_cell(p_row, p_column)) {
		return;
	}
	_erase_cell(p_row, p_column);
	emit_signal(SNAME("cells_changed"), p_row, p_column, 1, 1);
	emit_changed();
}

Variant DataTable::get_column_values(int p_column) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), Variant());
	return columns[p_column].get_data();
}

PackedInt64Array DataTable::get_absent_cells(int p_column) const {
	PackedInt64Array bits;
	ERR_FAIL_INDEX_V(p_column, get_column_count(), bits);
	const Column &column = columns[p_column];
	if (column.absent_count > 0) {
		bits.resize((row_count + 63) / 64);
		for (int word = 0; word < bits.size(); word++) {
			bits.write[word] = int64_t(column.absent_bits[word]);
		}
	}
	return bits;
}

Error DataTable::set_column_values(int p_column, const Variant &p_values, const PackedInt64Array &p_absent) {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), ERR_INVALID_PARAMETER);
	Column &column = columns[p_column];
	Variant::Type expected = Variant::ARRAY;
	switch (column.type) {
		case Variant::INT:
			expected = Variant::PACKED_INT64_ARRAY;
			break;
		case Variant::FLOAT:
			expected = Variant::PACKED_FLOAT64_ARRAY;
			break;
		case Variant::BOOL:
			expected = Variant::PACKED_BYTE_ARRAY;
			break;
		case Variant::STRING:
			expected = Variant::PACKED_STRING_ARRAY;
			break;
		default:
			break;
	}
	ERR_FAIL_COND_V_MSG(p_values.get_type() != expected, ERR_INVALID_PARAMETER, vformat("Column \"%s\" has the type %s: its values are a %s, not a %s.", get_column_name(p_column), Variant::get_type_name(column.type), Variant::get_type_name(expected), Variant::get_type_name(p_values.get_type())));
	int count = 0;
	switch (column.type) {
		case Variant::INT:
			count = PackedInt64Array(p_values).size();
			break;
		case Variant::FLOAT:
			count = PackedFloat64Array(p_values).size();
			break;
		case Variant::BOOL:
			count = PackedByteArray(p_values).size();
			break;
		case Variant::STRING:
			count = PackedStringArray(p_values).size();
			break;
		default:
			count = Array(p_values).size();
			break;
	}
	ERR_FAIL_COND_V_MSG(row_count != 0 && count != row_count, ERR_PARAMETER_RANGE_ERROR, vformat("The table has %d rows, the values of column \"%s\" are %d.", row_count, get_column_name(p_column), count));
	ERR_FAIL_COND_V_MSG(p_absent.size() != 0 && p_absent.size() < (count + 63) / 64, ERR_PARAMETER_RANGE_ERROR, vformat("The absent cells of %d rows need %d words, not %d.", count, (count + 63) / 64, p_absent.size()));
	const int old_rows = row_count;
	if (old_rows == 0 && count > 0) {
		_insert_rows(0, count);
		ERR_FAIL_COND_V(row_count != count, ERR_UNAVAILABLE);
	}
	if (p_column == key_rows_column) {
		_key_rows_changed();
	}
	switch (column.type) {
		case Variant::INT:
			column.ints = PackedInt64Array(p_values);
			break;
		case Variant::FLOAT:
			column.floats = PackedFloat64Array(p_values);
			break;
		case Variant::BOOL:
			column.bools = PackedByteArray(p_values);
			break;
		case Variant::STRING: {
			const PackedStringArray texts = p_values;
			column.texts.clear();
			for (int row = 0; row < count; row++) {
				column.texts.append(texts[row]);
			}
			break;
		}
		case Variant::STRING_NAME: {
			const Array names = p_values;
			column.texts.clear();
			for (int row = 0; row < count; row++) {
				column.texts.append(String(names[row]));
			}
			break;
		}
		default: {
			const Array cells = p_values;
			column.values.resize(count);
			for (int row = 0; row < count; row++) {
				column.values.write[row] = cells[row];
			}
			break;
		}
	}
	column.absent_bits.clear();
	column.absent_count = 0;
	if (p_absent.size() > 0) {
		_data_table_reserve_bits(column.absent_bits, count);
		for (int row = 0; row < count; row++) {
			if ((uint64_t(p_absent[row >> 6]) >> (row & 63)) & 1) {
				column.visit([&](auto &r_data) { _data_table_reset_cell(r_data, row); });
				_data_table_set_bit(column.absent_bits, row, true);
				column.absent_count++;
			}
		}
	}
	if (old_rows == 0 && count > 0) {
		emit_signal(SNAME("rows_inserted"), 0, count);
	}
	emit_signal(SNAME("cells_changed"), 0, p_column, count, 1);
	emit_changed();
	return OK;
}

PackedInt32Array DataTable::find_rows(int p_column, const Variant &p_value) const {
	PackedInt32Array result;
	ERR_FAIL_INDEX_V(p_column, get_column_count(), result);
	Variant typed;
	if (!_data_table_convert(columns[p_column].type, p_value, typed)) {
		return result;
	}
	const int rows = get_row_count();
	for (int row = 0; row < rows; row++) {
		if (_has_cell(row, p_column) && _get_cell(row, p_column) == typed) {
			result.push_back(row);
		}
	}
	return result;
}

int DataTable::find_row(const Variant &p_key) const {
	const StringName key_name = layout.is_valid() ? layout->get_key_column() : StringName();
	ERR_FAIL_COND_V_MSG(key_name == StringName(), -1, "The layout has no key_column.");
	const int key_column = find_column(key_name);
	ERR_FAIL_COND_V_MSG(key_column == -1, -1, vformat("The key column \"%s\" is not a column of the table.", key_name));
	Variant typed;
	if (!_data_table_convert(columns[key_column].type, p_key, typed)) {
		return -1;
	}
	if (key_rows_column != key_column || key_rows_count < row_count) {
		_enter_keys(key_column);
	}
	if (key_rows_removals > 0) { // Written only after a removal: several threads may search at once after one search.
		key_rows_removals = 0;
	}
	uint32_t place = 0;
	return _find_key(columns[key_column], typed, place);
}

void DataTable::_own_layout() {
	if (layout.is_null()) {
		Ref<DataLayout> own;
		own.instantiate();
		updating_layout = true;
		set_layout(own);
		updating_layout = false;
	} else if (!layout->is_built_in()) {
		set_layout(layout->duplicate(true));
	}
}

void DataTable::set_key_column(const StringName &p_column) {
	if (p_column != StringName()) {
		const int column = find_column(p_column);
		ERR_FAIL_COND_MSG(column == -1, vformat("The table has no column \"%s\".", p_column));
		ERR_FAIL_COND_MSG(!is_key_type(columns[column].type), vformat("The column \"%s\" is %s; a key column is String or int.", p_column, Variant::get_type_name(columns[column].type)));
	}
	if (get_key_column() == p_column) {
		return;
	}
	_own_layout();
	updating_layout = true;
	layout->set_key_column(p_column);
	updating_layout = false;
	_emit_columns_changed(); // Views show the key column as the row header.
}

StringName DataTable::get_key_column() const {
	return layout.is_valid() ? layout->get_key_column() : StringName();
}

Variant DataTable::get_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_default) const {
	const int row = find_row(p_row_key);
	const int column = find_column(p_column);
	if (row == -1 || column == -1 || !_has_cell(row, column)) {
		return p_default;
	}
	return _get_cell(row, column);
}

bool DataTable::has_value(const Variant &p_row_key, const StringName &p_column) const {
	const int row = find_row(p_row_key);
	const int column = find_column(p_column);
	return row != -1 && column != -1 && _has_cell(row, column);
}

void DataTable::set_value(const Variant &p_row_key, const StringName &p_column, const Variant &p_value) {
	const StringName key_name = get_key_column();
	ERR_FAIL_COND_MSG(key_name == StringName(), "The table has no key_column.");
	const int key_column = find_column(key_name);
	ERR_FAIL_COND_MSG(key_column == -1, vformat("The key column \"%s\" is not a column of the table.", key_name));
	int column = find_column(p_column);
	if (column == -1) {
		ERR_FAIL_COND_MSG(!matrix, vformat("The table has no column \"%s\".", p_column));
		add_column(p_column, matrix_type);
		column = find_column(p_column);
		ERR_FAIL_COND(column == -1);
	}
	int row = find_row(p_row_key);
	if (row == -1) {
		Variant key;
		ERR_FAIL_COND_MSG(!_data_table_convert(columns[key_column].type, p_row_key, key), vformat("The key \"%s\" does not convert to the type of the key column.", String(p_row_key)));
		Dictionary record;
		record[key_name] = key;
		add_row(record);
		row = get_row_count() - 1;
	}
	set_cell(row, column, p_value);
}

Ref<DataTable> DataTable::create_matrix(const Array &p_row_keys, const PackedStringArray &p_column_keys, Variant::Type p_type, const Variant &p_default, const StringName &p_key_column, Variant::Type p_key_type) {
	const StringName key_name = p_key_column == StringName() ? StringName(DataTableCodecContext::KEY_COLUMN) : p_key_column;
	ERR_FAIL_COND_V_MSG(!is_key_type(p_key_type) || p_key_type == Variant::NIL, Ref<DataTable>(), vformat("%s cannot be a key type; a key column is String or int.", Variant::get_type_name(p_key_type)));
	ERR_FAIL_COND_V_MSG(!DataTable::is_data_type(p_type), Ref<DataTable>(), vformat("%s is not a data type.", Variant::get_type_name(p_type)));
	ERR_FAIL_COND_V_MSG(p_column_keys.has(key_name), Ref<DataTable>(), vformat("The column key \"%s\" is the name of the key column.", key_name));
	TypedArray<DataLayoutColumn> fields;
	Ref<DataLayoutColumn> key_field;
	key_field.instantiate();
	key_field->set_name(key_name);
	key_field->set_value_type(p_key_type);
	fields.push_back(key_field);
	for (const String &name : p_column_keys) {
		Ref<DataLayoutColumn> field;
		field.instantiate();
		field->set_name(name);
		field->set_value_type(p_type);
		fields.push_back(field);
	}
	Ref<DataLayout> own;
	own.instantiate();
	own->set_columns(fields);
	own->set_key_column(key_name);
	Ref<DataTable> table;
	table.instantiate();
	table->set_layout(own);
	table->matrix = true; // set_value() adds a column of the matrix type for an unknown column key.
	table->matrix_type = p_type;
	TypedArray<Dictionary> records;
	for (const Variant &row_key : p_row_keys) {
		Dictionary record;
		record[key_name] = row_key;
		if (p_default.get_type() != Variant::NIL) {
			for (const String &name : p_column_keys) {
				record[name] = p_default;
			}
		}
		records.push_back(record);
	}
	table->add_rows(records);
	return table;
}

PackedInt32Array DataTable::get_sorted_rows(int p_column, SortOrder p_order) const {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), PackedInt32Array());
	ERR_FAIL_INDEX_V(int(p_order), SORT_ORDER_DESCENDING + 1, PackedInt32Array());
	const int rows = get_row_count();
	LocalVector<Variant> keys;
	LocalVector<uint8_t> key_present;
	keys.resize(rows);
	key_present.resize(rows);
	for (int row = 0; row < rows; row++) {
		key_present[row] = _has_cell(row, p_column) ? 1 : 0;
		if (key_present[row]) {
			keys[row] = _get_cell(row, p_column);
		}
	}
	PackedInt32Array order;
	order.resize(rows);
	int32_t *order_ptr = order.ptrw();
	for (int row = 0; row < rows; row++) {
		order_ptr[row] = row;
	}
	SortArray<int32_t, DataTableRowOrder> sorter;
	sorter.compare.keys = &keys;
	sorter.compare.present = &key_present;
	sorter.compare.descending = p_order == SORT_ORDER_DESCENDING;
	sorter.sort(order_ptr, rows);
	return order;
}

void DataTable::sort_rows(int p_column, SortOrder p_order) {
	ERR_FAIL_INDEX(p_column, get_column_count());
	ERR_FAIL_INDEX(int(p_order), SORT_ORDER_DESCENDING + 1);
	const int rows = get_row_count();
	const int column_count = get_column_count();
	if (rows < 2) {
		return;
	}
	const PackedInt32Array order = get_sorted_rows(p_column, p_order);
	// Snapshot of all cells, row by row.
	LocalVector<Variant> cells;
	LocalVector<uint8_t> present;
	cells.resize(rows * column_count);
	present.resize(rows * column_count);
	for (int row = 0; row < rows; row++) {
		for (int column = 0; column < column_count; column++) {
			const int index = row * column_count + column;
			present[index] = _has_cell(row, column) ? 1 : 0;
			if (present[index]) {
				cells[index] = _get_cell(row, column);
			}
		}
	}

	// Rewrite in place through _set_cell() and _erase_cell(), so sources keep their rows (no remove and insert).
	for (int row = 0; row < rows; row++) {
		const int source = order[row] * column_count;
		for (int column = 0; column < column_count; column++) {
			if (present[source + column]) {
				_set_cell(row, column, cells[source + column]);
			} else if (present[row * column_count + column]) {
				_erase_cell(row, column);
			}
		}
	}
	emit_signal(SNAME("cells_changed"), 0, 0, rows, column_count);
	emit_changed();
}

Error DataTable::apply_operation(const Ref<DataOperation> &p_operation) {
	ERR_FAIL_COND_V(p_operation.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(load_running, ERR_BUSY, "The table is loading: operations can be applied when the load ends.");
	return p_operation->apply(this);
}

Error DataTable::revert_operation(const Ref<DataOperation> &p_operation) {
	ERR_FAIL_COND_V(p_operation.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(load_running, ERR_BUSY, "The table is loading: operations can be reverted when the load ends.");
	return p_operation->revert(this);
}

// Checks the key column: every row has a key and the keys are unique. The result is ERR_INVALID_DATA with the first problem
// as message and every problem as a warning ("Row 3: ..."; rows count from 1).
Ref<DataResult> DataTable::validate() const {
	const int key_column = find_column(get_key_column());
	PackedStringArray problems;
	if (key_column != -1) {
		const StringName key_name = get_column_name(key_column);
		HashMap<Variant, int> first_rows;
		for (int row = 0; row < get_row_count(); row++) {
			if (!_has_cell(row, key_column)) {
				problems.push_back(vformat("Row %d: \"%s\": the key column needs a value in every row.", row + 1, key_name));
				continue;
			}
			const Variant key = _get_cell(row, key_column);
			const int *first = first_rows.getptr(key);
			if (first == nullptr) {
				first_rows.insert(key, row);
			} else {
				problems.push_back(vformat("Row %d: \"%s\": the key \"%s\" is already used by row %d.", row + 1, key_name, String(key), *first + 1));
			}
		}
	}
	if (problems.is_empty()) {
		return DataResult::create(Variant(), OK);
	}
	return DataResult::create(Variant(), ERR_INVALID_DATA, problems[0], 0, 0, String(get_key_column()), problems);
}

// Conversion.

Ref<DataTable> DataTable::create_from_records(const Array &p_records) {
	Ref<DataTable> table;
	table.instantiate();
	// Columns: the union of the keys in first-seen order. A column has the type of its values if all agree,
	// else it holds any Variant (so int and float values keep their type in a round trip).
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	HashMap<StringName, uint32_t> indices;
	for (const Variant &record : p_records) {
		ERR_CONTINUE_MSG(record.get_type() != Variant::DICTIONARY, "Every record must be a Dictionary.");
		const Dictionary values = record;
		for (const KeyValue<Variant, Variant> &entry : values) {
			const StringName key = String(entry.key);
			Variant::Type value_type = entry.value.get_type();
			if (!DataTable::is_data_type(value_type)) {
				value_type = Variant::NIL;
			}
			const uint32_t *index = indices.getptr(key);
			if (index == nullptr) {
				indices.insert(key, names.size());
				names.push_back(key);
				types.push_back(value_type);
				continue;
			}
			Variant::Type &column_type = types[*index];
			if (column_type == value_type) {
				continue;
			}
			column_type = Variant::NIL;
		}
	}
	for (uint32_t i = 0; i < names.size(); i++) {
		table->add_column(names[i], types[i]);
	}
	for (const Variant &record : p_records) {
		if (record.get_type() != Variant::DICTIONARY) {
			continue;
		}
		// Keys as String, the column names (YAML and TOML records can have int keys).
		Dictionary row;
		for (const KeyValue<Variant, Variant> &entry : record.operator Dictionary()) {
			row[String(entry.key)] = entry.value;
		}
		table->add_row(row);
	}
	return table;
}

// The types of cells a reader reads.

// The type of a cell text: only a text that writes back unchanged is a number or a bool (`007`, `+5`, `-0`, `TRUE` and
// texts with spaces stay STRING).
static Variant::Type _data_table_literal_type(const String &p_text) {
	if (p_text == "true" || p_text == "false") {
		return Variant::BOOL;
	}
	if (p_text.is_empty() || p_text != p_text.strip_edges() || p_text[0] == '+') {
		return Variant::STRING;
	}
	const int digits = p_text[0] == '-' ? 1 : 0;
	if (p_text.length() > digits + 1 && p_text[digits] == '0' && is_digit(p_text[digits + 1])) {
		return Variant::STRING;
	}
	if (p_text.is_valid_int()) {
		return NumberText::int_fits(p_text) && String::num_int64(p_text.to_int()) == p_text ? Variant::INT : Variant::STRING;
	}
	// `1e999` reads as inf and writes back as `inf`: text (#721).
	double number = 0.0;
	return p_text.is_valid_float() && NumberText::to_float(p_text, number) ? Variant::FLOAT : Variant::STRING;
}

// The type of a column from its cells: one type, or FLOAT for INT and FLOAT. Text cells count as the type of their literal
// (`infer_types`), mixed ones as STRING; other mixed cells make a Variant column (NIL), so each keeps its type.
static Variant::Type _data_table_infer_type(const LocalVector<Variant> &p_values, bool p_text, bool p_infer) {
	Variant::Type result = Variant::NIL;
	for (uint32_t i = 0; i < p_values.size(); i++) {
		const Variant &value = p_values[i];
		Variant::Type type = value.get_type();
		if (p_text && type == Variant::STRING) {
			type = p_infer ? _data_table_literal_type(value) : Variant::STRING;
		}
		if (!DataTable::is_data_type(type)) {
			return Variant::NIL;
		}
		if (i == 0 || result == type) {
			result = type;
			continue;
		}
		const bool numbers = (result == Variant::INT || result == Variant::FLOAT) && (type == Variant::INT || type == Variant::FLOAT);
		if (numbers && p_text) {
			result = Variant::FLOAT;
			continue;
		}
		return p_text ? Variant::STRING : Variant::NIL;
	}
	return result;
}

static bool _data_table_to_cell(Variant::Type p_type, const Variant &p_value, Variant &r_value) {
	const Variant::Type value_type = p_value.get_type();
	if ((p_type == Variant::STRING || p_type == Variant::STRING_NAME) && value_type != Variant::STRING && value_type != Variant::STRING_NAME) {
		return DataTable::coerce(p_type, DataTable::value_to_text(p_value), r_value);
	}
	return DataTable::coerce(p_type, p_value, r_value);
}

bool DataTable::convert_read_cell(Variant::Type p_type, const Variant &p_value, bool p_text, bool p_infer, Variant &r_value) {
	if (p_type == Variant::NIL) {
		const Variant::Type literal = p_text && p_infer && p_value.get_type() == Variant::STRING ? _data_table_literal_type(p_value) : Variant::NIL;
		if (literal == Variant::NIL || literal == Variant::STRING) {
			r_value = p_value;
			return true;
		}
		return _data_table_to_cell(literal, p_value, r_value);
	}
	return _data_table_to_cell(p_type, p_value, r_value);
}

Variant::Type DataTable::infer_text_type(const LocalVector<Variant> &p_texts) {
	return _data_table_infer_type(p_texts, true, true);
}

void DataTable::register_row_cursor(const String &p_endings, DataTableRowCursorOpen p_open) {
	for (const String &ending : p_endings.to_lower().split(",", false)) {
		row_cursors[ending] = p_open;
	}
}

void DataTable::unregister_row_cursor(const String &p_endings) {
	for (const String &ending : p_endings.to_lower().split(",", false)) {
		row_cursors.erase(ending);
	}
}

int DataTable::find_layout_column(const Ref<DataLayout> &p_layout, const String &p_name) {
	if (p_layout.is_null()) {
		return -1;
	}
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_valid() && column->get_name() == p_name) {
			return i;
		}
	}
	return -1;
}

DataTableRowCursorOpen DataTable::get_row_cursor_opener(const String &p_path) {
	const DataTableRowCursorOpen *found = row_cursors.getptr(p_path.get_extension().to_lower());
	return found ? *found : nullptr;
}

String DataTable::get_removed_format_error(const String &p_path) {
	if (p_path.get_extension().to_lower() != "gdtable") {
		return String();
	}
	return "The .gdtable format was removed in version 0.4.0. Convert the file with version 0.3.3: https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Migrate-From-0.3.3-To-0.4.0";
}

// Saved as [row count, then per column: name, cells, absent rows]. The cells of a String or StringName column are
// [UTF-8 bytes (PackedByteArray), offsets (PackedInt32Array, rows + 1)] (#534): no UTF-32 String per cell. Absent cells
// have length 0. This compact form is only for the binary format (.res): ResourceFormatSaverBinary::is_saving() is true
// on this thread while a binary save reads the properties (a per-thread counter, not a flag on the resource). A text
// format (.tres) keeps the readable form, one PackedStringArray or Array of the column type per column. Like every other
// column, absent cells hold the default. _set_data() loads both forms from both kinds of file. The UTF-8 is not
// validated on load; invalid bytes give replacement characters when a cell is read.
Array DataTable::_get_data() const {
	Array data;
	const int rows = get_row_count();
	data.push_back(rows);
	const bool binary = ResourceFormatSaverBinary::is_saving();
	for (int column = 0; column < get_column_count(); column++) {
		PackedInt32Array absent;
		for (int row = 0; row < rows; row++) {
			if (!_has_cell(row, column)) {
				absent.push_back(row);
			}
		}
		const Column &source = columns[column];
		Variant cells;
		if (binary && (source.type == Variant::STRING || source.type == Variant::STRING_NAME)) {
			const StringColumn &texts = source.texts;
			// Without absent rows and unused bytes the column's own buffer is the saved one: one copy.
			const bool direct = absent.is_empty() && texts.is_compact() && texts.get_waste() == 0;
			uint64_t total = 0;
			if (direct) {
				total = texts.get_byte_count();
			} else {
				for (int row = 0; row < rows; row++) {
					total += _has_cell(row, column) ? texts.get_length(row) : 0;
				}
			}
			PackedByteArray bytes;
			PackedInt32Array offsets;
			if (total > INT32_MAX) {
				ERR_PRINT(vformat("The text of column \"%s\" is over 2 GiB; it is not saved.", get_column_name(column)));
				offsets.resize(rows + 1); // Empty cells, the column keeps its place in the data.
			} else {
				bytes.resize(total);
				offsets.resize(rows + 1);
				uint8_t *bytes_w = bytes.ptrw();
				int32_t *offsets_w = offsets.ptrw();
				if (direct && total > 0) {
					memcpy(bytes_w, texts.get_ptr(0), total);
				}
				uint32_t at = 0;
				for (int row = 0; row < rows; row++) {
					offsets_w[row] = at;
					if (_has_cell(row, column)) {
						const uint32_t length = texts.get_length(row);
						if (length > 0) {
							if (!direct) {
								memcpy(bytes_w + at, texts.get_ptr(row), length);
							}
							at += length;
						}
					}
				}
				offsets_w[rows] = at;
			}
			Array pair;
			pair.push_back(bytes);
			pair.push_back(offsets);
			cells = pair;
		} else {
			cells = get_column_values(column);
		}
		data.push_back(get_column_name(column));
		data.push_back(cells);
		data.push_back(absent);
	}
	return data;
}

void DataTable::_set_data(const Array &p_data) {
	ERR_FAIL_COND_MSG(p_data.is_empty() || (p_data.size() - 1) % 3 != 0, "Invalid DataTable data.");
	const int rows = p_data[0];
	ERR_FAIL_COND(rows < 0);
	_key_rows_changed();
	if (get_row_count() > 0) {
		_remove_rows(0, get_row_count());
	}
	_insert_rows(0, rows);
	for (int i = 1; i < p_data.size(); i += 3) {
		const StringName column_name = p_data[i];
		const int column = find_column(column_name);
		ERR_CONTINUE_MSG(column == -1, vformat("The saved column \"%s\" is not in the layout; its cells are dropped.", column_name));
		const Variant::Type column_type = columns[column].type;
		const PackedInt32Array absent = p_data[i + 2];
		if ((column_type == Variant::STRING || column_type == Variant::STRING_NAME) && p_data[i + 1].get_type() == Variant::ARRAY) {
			const Array cells = p_data[i + 1];
			if (cells.size() == 2 && cells[0].get_type() == Variant::PACKED_BYTE_ARRAY && cells[1].get_type() == Variant::PACKED_INT32_ARRAY) {
				// UTF-8 bytes and offsets.
				const PackedByteArray bytes = cells[0];
				const PackedInt32Array offsets = cells[1];
				ERR_CONTINUE_MSG(offsets.size() != rows + 1 || bytes.size() > INT32_MAX, vformat("The saved text of column \"%s\" does not fit its rows; it is dropped.", column_name));
				LocalVector<uint32_t> new_offsets;
				new_offsets.resize(offsets.size());
				bool valid = true;
				for (int row = 0; row < offsets.size(); row++) {
					valid = valid && offsets[row] >= 0;
					new_offsets[row] = MAX(offsets[row], 0);
				}
				LocalVector<char> new_bytes;
				new_bytes.resize(bytes.size());
				if (!bytes.is_empty()) {
					memcpy(new_bytes.ptr(), bytes.ptr(), bytes.size());
				}
				Column &target = columns[column];
				if (!valid || !target.texts.set_compact_data(std::move(new_offsets), std::move(new_bytes))) {
					target.texts.resize(rows); // Empty cells; the rows stay absent.
					ERR_PRINT(vformat("The saved text offsets of column \"%s\" are not valid; it is dropped.", column_name));
					continue;
				}
				// Present rows lose their absent bit (inserted rows are absent).
				int absent_index = 0;
				for (int row = 0; row < rows; row++) {
					if (absent_index < absent.size() && absent[absent_index] == row) {
						absent_index++;
						continue;
					}
					if (target.absent_count > 0 && _data_table_get_bit(target.absent_bits, row)) {
						_data_table_set_bit(target.absent_bits, row, false);
						target.absent_count--;
					}
				}
				continue;
			}
		}
		// Older files: the cells as a PackedStringArray or an Array of the column type.
		const Array values = p_data[i + 1];
		ERR_CONTINUE(values.size() != rows);
		int absent_index = 0;
		for (int row = 0; row < rows; row++) {
			if (absent_index < absent.size() && absent[absent_index] == row) {
				absent_index++;
				continue;
			}
			// A bool column is saved as a PackedByteArray of 0 and 1.
			const Variant &value = values[row];
			Variant typed;
			if (column_type == Variant::BOOL && value.get_type() == Variant::INT) {
				_set_cell(row, column, (int64_t)value != 0);
			} else if (_data_table_convert(column_type, value, typed)) {
				_set_cell(row, column, typed);
			} else {
				ERR_PRINT(vformat("Saved cell %d of column \"%s\" does not convert to %s; it is absent.", row, column_name, Variant::get_type_name(column_type)));
			}
		}
	}
	_compact_texts();
}

// The table's own schema (built-in) is copied with its fields, also by a shallow duplicate(): changing the columns
// of a copy must not change the original. A schema saved in a file stays shared.
Ref<Resource> DataTable::_duplicate(const DuplicateParams &p_params) const {
	Ref<DataTable> copy = Resource::_duplicate(p_params);
	if (copy.is_valid()) {
		copy->matrix = matrix;
		copy->matrix_type = matrix_type;
		if (layout.is_valid() && copy->layout == layout && layout->is_built_in()) {
			copy->set_layout(layout->duplicate(true));
		}
	}
	return copy;
}

void DataTable::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &DataTable::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &DataTable::get_layout);
	ClassDB::bind_method(D_METHOD("set_table_name", "name"), &DataTable::set_table_name);
	ClassDB::bind_method(D_METHOD("get_table_name"), &DataTable::get_table_name);
	ClassDB::bind_method(D_METHOD("set_row_name", "name"), &DataTable::set_row_name);
	ClassDB::bind_method(D_METHOD("get_row_name"), &DataTable::get_row_name);

	ClassDB::bind_method(D_METHOD("set_columns", "columns"), &DataTable::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &DataTable::get_columns);
	ClassDB::bind_method(D_METHOD("get_column_count"), &DataTable::get_column_count);
	ClassDB::bind_method(D_METHOD("get_column_name", "column"), &DataTable::get_column_name);
	ClassDB::bind_method(D_METHOD("get_column_type", "column"), &DataTable::get_column_type);
	ClassDB::bind_method(D_METHOD("find_column", "name"), &DataTable::find_column);
	ClassDB::bind_method(D_METHOD("add_column", "name", "type", "at"), &DataTable::add_column, DEFVAL(Variant::NIL), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_columns", "columns"), &DataTable::add_columns);
	ClassDB::bind_method(D_METHOD("get_column_types"), &DataTable::get_column_types);
	ClassDB::bind_method(D_METHOD("remove_column", "column"), &DataTable::remove_column);
	ClassDB::bind_method(D_METHOD("rename_column", "column", "name"), &DataTable::rename_column);
	ClassDB::bind_method(D_METHOD("set_column_type", "column", "type"), &DataTable::set_column_type);

	ClassDB::bind_method(D_METHOD("get_row_count"), &DataTable::get_row_count);
	ClassDB::bind_method(D_METHOD("add_row", "values"), &DataTable::add_row, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("add_rows", "rows"), &DataTable::add_rows);
	ClassDB::bind_method(D_METHOD("insert_row", "at", "values"), &DataTable::insert_row, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("insert_rows", "at", "rows"), &DataTable::insert_rows);
	ClassDB::bind_method(D_METHOD("remove_rows", "at", "count"), &DataTable::remove_rows, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("clear_rows"), &DataTable::clear_rows);
	ClassDB::bind_method(D_METHOD("get_row", "row"), &DataTable::get_row);
	ClassDB::bind_method(D_METHOD("set_row", "row", "values"), &DataTable::set_row);
	ClassDB::bind_method(D_METHOD("set_rows", "rows"), &DataTable::set_rows);
	ClassDB::bind_method(D_METHOD("get_rows"), &DataTable::get_rows);

	ClassDB::bind_method(D_METHOD("get_cell", "row", "column"), &DataTable::get_cell);
	ClassDB::bind_method(D_METHOD("set_cell", "row", "column", "value"), &DataTable::set_cell);
	ClassDB::bind_method(D_METHOD("has_cell", "row", "column"), &DataTable::has_cell);
	ClassDB::bind_method(D_METHOD("erase_cell", "row", "column"), &DataTable::erase_cell);
	ClassDB::bind_method(D_METHOD("get_column_values", "column"), &DataTable::get_column_values);

	ClassDB::bind_method(D_METHOD("get_absent_cells", "column"), &DataTable::get_absent_cells);
	ClassDB::bind_method(D_METHOD("set_column_values", "column", "values", "absent"), &DataTable::set_column_values, DEFVAL(PackedInt64Array()));

	ClassDB::bind_method(D_METHOD("find_rows", "column", "value"), &DataTable::find_rows);
	ClassDB::bind_method(D_METHOD("find_row", "key"), &DataTable::find_row);
	ClassDB::bind_method(D_METHOD("set_key_column", "column"), &DataTable::set_key_column);
	ClassDB::bind_method(D_METHOD("get_key_column"), &DataTable::get_key_column);
	ClassDB::bind_method(D_METHOD("get_value", "row_key", "column", "default"), &DataTable::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("set_value", "row_key", "column", "value"), &DataTable::set_value);
	ClassDB::bind_method(D_METHOD("has_value", "row_key", "column"), &DataTable::has_value);
	ClassDB::bind_static_method("DataTable", D_METHOD("create_matrix", "row_keys", "column_keys", "type", "default", "key_column", "key_type"), &DataTable::create_matrix, DEFVAL(Variant()), DEFVAL(StringName()), DEFVAL(Variant::STRING));
	ClassDB::bind_method(D_METHOD("sort_rows", "column", "order"), &DataTable::sort_rows, DEFVAL(SORT_ORDER_ASCENDING));
	ClassDB::bind_method(D_METHOD("get_sorted_rows", "column", "order"), &DataTable::get_sorted_rows, DEFVAL(SORT_ORDER_ASCENDING));
	ClassDB::bind_method(D_METHOD("validate"), &DataTable::validate);

	ClassDB::bind_static_method("DataTable", D_METHOD("create_from_records", "records"), &DataTable::create_from_records);
	ClassDB::bind_static_method("DataTable", D_METHOD("create_from_array", "array", "layout", "options"), &DataTable::create_from_array, DEFVAL(Ref<DataLayout>()), DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("fill_array", "target"), &DataTable::fill_array);

	ClassDB::bind_method(D_METHOD("_set_data", "data"), &DataTable::_set_data);
	ClassDB::bind_method(D_METHOD("_get_data"), &DataTable::_get_data);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "table_name"), "set_table_name", "get_table_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "row_name"), "set_row_name", "get_row_name");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "columns", PROPERTY_HINT_ARRAY_TYPE, "DataLayoutColumn", PROPERTY_USAGE_EDITOR), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rows", PROPERTY_HINT_ARRAY_TYPE, "Dictionary", PROPERTY_USAGE_NONE), "set_rows", "get_rows");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "key_column", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_key_column", "get_key_column");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_INTERNAL), "_set_data", "_get_data");

	ClassDB::bind_method(D_METHOD("apply_operation", "operation"), &DataTable::apply_operation);
	ClassDB::bind_method(D_METHOD("revert_operation", "operation"), &DataTable::revert_operation);

	ADD_SIGNAL(MethodInfo("cells_changed", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "column"), PropertyInfo(Variant::INT, "row_count"), PropertyInfo(Variant::INT, "column_count")));
	ADD_SIGNAL(MethodInfo("rows_inserted", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("rows_removed", PropertyInfo(Variant::INT, "row"), PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("columns_changed"));

	BIND_ENUM_CONSTANT(SORT_ORDER_ASCENDING);
	BIND_ENUM_CONSTANT(SORT_ORDER_DESCENDING);

	BIND_ENUM_CONSTANT(FORMAT_JSON);
	BIND_ENUM_CONSTANT(FORMAT_CSV);
	BIND_ENUM_CONSTANT(FORMAT_INI);
	BIND_ENUM_CONSTANT(FORMAT_XML);
	BIND_ENUM_CONSTANT(FORMAT_YAML);
	BIND_ENUM_CONSTANT(FORMAT_TOML);
	BIND_ENUM_CONSTANT(FORMAT_SQLITE);
	BIND_ENUM_CONSTANT(FORMAT_TOON);
	BIND_ENUM_CONSTANT(FORMAT_RON);
	BIND_ENUM_CONSTANT(FORMAT_MAX);
}

DataTable::DataTable() {
	// Every change of columns announces itself through this signal. Not cells_changed: it also comes when no key changed, and
	// the functions that write cells check the key column themselves, as _insert_rows() and _remove_rows()
	// do for rows.
	connect(SNAME("columns_changed"), callable_mp(this, &DataTable::_key_rows_changed));
}
