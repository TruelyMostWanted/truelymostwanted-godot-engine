/**************************************************************************/
/*  data_table_row_ranges.h                                               */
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

#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// A set of row indices kept as sorted, non-touching, inclusive ranges and a count. Select all is one range, a
// shift selection in an unsorted view is one range, so the cost of every call depends on the number of ranges and
// never on the number of rows (except remove_where() and set_visible(), which read the hidden-row flags once).
class DataTableRowRanges {
public:
	struct Range {
		int first = 0;
		int last = 0; // Inclusive.

		_FORCE_INLINE_ int size() const { return last - first + 1; }
	};

private:
	LocalVector<Range> ranges;
	int total = 0;

	// The first range whose last row is at or after p_row.
	int _lower(int p_row) const {
		int low = 0;
		int high = int(ranges.size());
		while (low < high) {
			const int mid = (low + high) / 2;
			if (ranges[mid].last < p_row) {
				low = mid + 1;
			} else {
				high = mid;
			}
		}
		return low;
	}

	// Replaces ranges [p_from, p_to) by p_count ranges (0, 1 or 2).
	void _replace(int p_from, int p_to, const Range *p_items, int p_count) {
		const int old_size = int(ranges.size());
		const int new_size = old_size - (p_to - p_from) + p_count;
		if (new_size > old_size) {
			ranges.resize(new_size);
			for (int i = old_size - 1; i >= p_to; i--) {
				ranges[i + new_size - old_size] = ranges[i];
			}
		} else if (new_size < old_size) {
			for (int i = p_to; i < old_size; i++) {
				ranges[i - (old_size - new_size)] = ranges[i];
			}
			ranges.resize(new_size);
		}
		for (int i = 0; i < p_count; i++) {
			ranges[p_from + i] = p_items[i];
		}
	}

public:
	int get_count() const { return total; }
	bool is_empty() const { return total == 0; }
	int get_range_count() const { return int(ranges.size()); }
	Range get_range(int p_index) const { return ranges[p_index]; }

	void clear() {
		ranges.clear();
		total = 0;
	}

	bool has(int p_row) const {
		const int i = _lower(p_row);
		return i < int(ranges.size()) && ranges[i].first <= p_row;
	}

	// How many of the rows p_first..p_last (inclusive) are in the set.
	int count_range(int p_first, int p_last) const {
		int count = 0;
		for (int i = _lower(p_first); i < int(ranges.size()) && ranges[i].first <= p_last; i++) {
			count += MIN(ranges[i].last, p_last) - MAX(ranges[i].first, p_first) + 1;
		}
		return count;
	}

	// Adds rows p_first..p_last (inclusive), merging with the ranges it touches.
	void add_range(int p_first, int p_last) {
		if (p_first > p_last) {
			return;
		}
		const int from = _lower(p_first - 1);
		int to = from;
		Range merged = { p_first, p_last };
		while (to < int(ranges.size()) && ranges[to].first <= p_last + 1) {
			merged.first = MIN(merged.first, ranges[to].first);
			merged.last = MAX(merged.last, ranges[to].last);
			total -= ranges[to].size();
			to++;
		}
		total += merged.size();
		_replace(from, to, &merged, 1);
	}

	void remove_range(int p_first, int p_last) {
		if (p_first > p_last) {
			return;
		}
		const int from = _lower(p_first);
		int to = from;
		Range keep[2];
		int keep_count = 0;
		while (to < int(ranges.size()) && ranges[to].first <= p_last) {
			const Range range = ranges[to];
			total -= MIN(range.last, p_last) - MAX(range.first, p_first) + 1;
			if (range.first < p_first) {
				keep[keep_count++] = { range.first, p_first - 1 };
			}
			if (range.last > p_last) {
				keep[keep_count++] = { p_last + 1, range.last };
			}
			to++;
		}
		if (to > from) {
			_replace(from, to, keep, keep_count);
		}
	}

	void add(int p_row) { add_range(p_row, p_row); }
	void remove(int p_row) { remove_range(p_row, p_row); }

	void set_all(int p_rows) {
		clear();
		if (p_rows > 0) {
			ranges.push_back({ 0, p_rows - 1 });
			total = p_rows;
		}
	}

	// Rows p_row.. moved up by p_count; the inserted rows are not selected.
	void insert_rows(int p_row, int p_count) {
		if (p_count <= 0) {
			return;
		}
		int i = _lower(p_row);
		if (i < int(ranges.size()) && ranges[i].first < p_row) {
			const Range tail = { p_row + p_count, ranges[i].last + p_count };
			ranges[i].last = p_row - 1;
			ranges.insert(i + 1, tail);
			i += 2;
		}
		for (; i < int(ranges.size()); i++) {
			ranges[i].first += p_count;
			ranges[i].last += p_count;
		}
	}

	// Rows p_row..p_row + p_count - 1 removed, later rows move down. Returns how many selected rows went.
	int remove_rows(int p_row, int p_count) {
		if (p_count <= 0) {
			return 0;
		}
		const int before = total;
		remove_range(p_row, p_row + p_count - 1);
		int i = _lower(p_row);
		const int first_moved = i;
		for (; i < int(ranges.size()); i++) {
			ranges[i].first -= p_count;
			ranges[i].last -= p_count;
		}
		if (first_moved > 0 && first_moved < int(ranges.size()) && ranges[first_moved - 1].last + 1 >= ranges[first_moved].first) {
			ranges[first_moved - 1].last = ranges[first_moved].last;
			ranges.remove_at(first_moved);
		}
		return before - total;
	}

	// Drops the rows flagged in p_hidden (one flag per row; may be shorter than the rows). Returns how many went.
	int remove_where(const LocalVector<uint8_t> &p_hidden) {
		if (p_hidden.is_empty() || total == 0) {
			return 0;
		}
		const int before = total;
		LocalVector<Range> kept;
		total = 0;
		for (const Range &range : ranges) {
			int run = -1;
			for (int row = range.first; row <= range.last; row++) {
				const bool hidden = row < int(p_hidden.size()) && p_hidden[row];
				if (!hidden && run < 0) {
					run = row;
				} else if (hidden && run >= 0) {
					kept.push_back({ run, row - 1 });
					total += row - run;
					run = -1;
				}
			}
			if (run >= 0) {
				kept.push_back({ run, range.last });
				total += range.last - run + 1;
			}
		}
		ranges = kept;
		return before - total;
	}

	// Replaces the set by the rows 0..p_rows - 1 that are not flagged in p_hidden (empty: all rows).
	void set_visible(int p_rows, const LocalVector<uint8_t> &p_hidden) {
		clear();
		int run = -1;
		for (int row = 0; row < p_rows && !p_hidden.is_empty(); row++) {
			const bool hidden = row < int(p_hidden.size()) && p_hidden[row];
			if (!hidden && run < 0) {
				run = row;
			} else if (hidden && run >= 0) {
				ranges.push_back({ run, row - 1 });
				total += row - run;
				run = -1;
			}
		}
		if (p_hidden.is_empty()) {
			set_all(p_rows);
		} else if (run >= 0) {
			ranges.push_back({ run, p_rows - 1 });
			total += p_rows - run;
		}
	}

	// Writes the rows in ascending order into p_out (get_count() entries).
	void get_rows(int32_t *p_out) const {
		int index = 0;
		for (const Range &range : ranges) {
			for (int row = range.first; row <= range.last; row++) {
				p_out[index++] = row;
			}
		}
	}

	// Adds the rows in p_rows (any order, duplicates allowed); p_rows is sorted in place.
	// Not inlined: with a list of known size GCC -O3 reports the insertion sort as undefined (-Waggressive-loop-optimizations).
	_NO_INLINE_ void add_rows(LocalVector<int32_t> &r_rows) {
		r_rows.sort();
		int i = 0;
		while (i < int(r_rows.size())) {
			int j = i;
			while (j + 1 < int(r_rows.size()) && r_rows[j + 1] <= r_rows[j] + 1) {
				j++;
			}
			add_range(r_rows[i], r_rows[j]);
			i = j + 1;
		}
	}
};
