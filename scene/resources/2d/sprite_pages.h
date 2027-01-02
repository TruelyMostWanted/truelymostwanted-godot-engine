/**************************************************************************/
/*  sprite_pages.h                                                        */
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

#include "core/os/memory.h"
#include "core/templates/local_vector.h"

#include <type_traits>

// Values by the number of a sprite, in pages of 16. Numbers are never given twice, so a plain list would grow with every
// sprite that ever existed. Here only the pages with a sprite exist, and a page is freed with its last one.
// A value keeps its address until it is removed.
template <typename T>
class SpritePages {
	static_assert(std::is_trivially_destructible_v<T>, "A removed value stays in its page until the page is freed.");

	static constexpr uint32_t NUMBER_SHIFT = 4;
	static constexpr uint32_t VALUES_PER_PAGE = 1 << NUMBER_SHIFT;

	struct Page {
		T values[VALUES_PER_PAGE];
		uint16_t used = 0; // One bit per value: who is there. Never 0, except while a value is added or removed.
	};

	struct Entry {
		uint32_t number = 0; // The number of the sprite / 16.
		Page *page = nullptr; // Null: its last sprite was removed. The entry stays for a while, so the others keep their places.
	};

	LocalVector<Entry> entries; // Sorted by number.
	uint32_t empty_entries = 0;
	uint32_t count = 0;

	// The place of the page, or the place where it belongs if there is none.
	uint32_t _find_place(uint32_t p_number) const {
		const Entry *ptr = entries.ptr();
		if (entries.is_empty() || p_number <= ptr[0].number) {
			return 0;
		}
		const uint32_t end = entries.size() - 1;
		if (p_number > ptr[end].number) {
			return end + 1;
		}
		// No number is there twice, so counted from the front the page is here or before it, and counted from the end it is
		// here or behind it. The first is exact if no page is missing in front of it, the second if none is missing behind it.
		uint32_t high = MIN(p_number - ptr[0].number, end);
		if (ptr[high].number == p_number) {
			return high;
		}
		const uint32_t from_end = ptr[end].number - p_number;
		uint32_t low = from_end < end ? end - from_end : 0;
		if (ptr[low].number == p_number) {
			return low;
		}
		while (low < high) {
			const uint32_t middle = low + (high - low) / 2;
			if (ptr[middle].number < p_number) {
				low = middle + 1;
			} else {
				high = middle;
			}
		}
		return low;
	}

	T *_find(int32_t p_sprite) const {
		const uint32_t number = (uint32_t)p_sprite >> NUMBER_SHIFT; // A negative one is behind the last page.
		const uint32_t place = _find_place(number);
		if (place >= entries.size() || entries[place].number != number || !entries[place].page) {
			return nullptr;
		}
		Page &page = *entries[place].page;
		const uint32_t slot = (uint32_t)p_sprite & (VALUES_PER_PAGE - 1);
		return page.used & (1 << slot) ? &page.values[slot] : nullptr;
	}

	void _remove_empty_entries() {
		LocalVector<Entry> kept; // A new list, so its memory shrinks too.
		kept.reserve(entries.size() - empty_entries);
		for (const Entry &entry : entries) {
			if (entry.page) {
				kept.push_back(entry);
			}
		}
		entries = std::move(kept);
		empty_entries = 0;
	}

	template <typename V>
	struct ItemOf {
		int32_t sprite;
		V &value;
	};

	template <typename V>
	class IteratorOf {
		const Entry *entry = nullptr;
		const Entry *end = nullptr;
		uint32_t slot = 0;

		_FORCE_INLINE_ void _go_to_used() {
			while (entry != end) {
				if (entry->page) {
					for (; slot < VALUES_PER_PAGE; slot++) {
						if (entry->page->used & (1 << slot)) {
							return;
						}
					}
				}
				slot = 0;
				entry++;
			}
		}

	public:
		_FORCE_INLINE_ ItemOf<V> operator*() const {
			return { (int32_t)((entry->number << NUMBER_SHIFT) | slot), entry->page->values[slot] };
		}
		_FORCE_INLINE_ IteratorOf &operator++() {
			slot++;
			_go_to_used();
			return *this;
		}
		_FORCE_INLINE_ bool operator!=(const IteratorOf &p_other) const { return entry != p_other.entry || slot != p_other.slot; }

		IteratorOf(const Entry *p_entry, const Entry *p_end) :
				entry(p_entry), end(p_end) {
			_go_to_used();
		}
	};

public:
	using Item = ItemOf<T>;
	using ConstItem = ItemOf<const T>;

	// Null if there is none.
	_FORCE_INLINE_ T *find(int32_t p_sprite) { return _find(p_sprite); }
	_FORCE_INLINE_ const T *find(int32_t p_sprite) const { return _find(p_sprite); }

	// The value of this sprite, a new one if there is none.
	T &add(int32_t p_sprite) {
		const uint32_t number = (uint32_t)p_sprite >> NUMBER_SHIFT;
		const uint32_t place = _find_place(number);
		if (place == entries.size() || entries[place].number != number) {
			Entry entry;
			entry.number = number;
			entries.insert(place, entry);
			empty_entries++;
		}
		Page *&page = entries[place].page;
		if (!page) {
			page = memnew(Page);
			empty_entries--;
		}
		const uint32_t slot = (uint32_t)p_sprite & (VALUES_PER_PAGE - 1);
		if (!(page->used & (1 << slot))) {
			page->used |= 1 << slot;
			page->values[slot] = T();
			count++;
		}
		return page->values[slot];
	}

	// Does nothing if there is none.
	void remove(int32_t p_sprite) {
		const uint32_t number = (uint32_t)p_sprite >> NUMBER_SHIFT;
		const uint32_t place = _find_place(number);
		if (place >= entries.size() || entries[place].number != number || !entries[place].page) {
			return;
		}
		Page *&page = entries[place].page;
		const uint32_t bit = 1 << ((uint32_t)p_sprite & (VALUES_PER_PAGE - 1));
		if (!(page->used & bit)) {
			return;
		}
		page->used &= ~bit;
		count--;
		if (page->used == 0) {
			memdelete(page);
			page = nullptr;
			empty_entries++;
			if (empty_entries > entries.size() / 2) {
				_remove_empty_entries();
			}
		}
	}

	void clear() {
		for (const Entry &entry : entries) {
			if (entry.page) {
				memdelete(entry.page);
			}
		}
		entries.reset();
		empty_entries = 0;
		count = 0;
	}

	_FORCE_INLINE_ uint32_t size() const { return count; }
	_FORCE_INLINE_ bool is_empty() const { return count == 0; }
	// For the unit tests: how many pages are listed, with the empty ones.
	uint32_t get_entry_count() const { return entries.size(); }

	// From the lowest number to the highest. Nothing may be added or removed meanwhile.
	_FORCE_INLINE_ IteratorOf<T> begin() { return IteratorOf<T>(entries.ptr(), entries.ptr() + entries.size()); }
	_FORCE_INLINE_ IteratorOf<T> end() { return IteratorOf<T>(entries.ptr() + entries.size(), entries.ptr() + entries.size()); }
	_FORCE_INLINE_ IteratorOf<const T> begin() const { return IteratorOf<const T>(entries.ptr(), entries.ptr() + entries.size()); }
	_FORCE_INLINE_ IteratorOf<const T> end() const { return IteratorOf<const T>(entries.ptr() + entries.size(), entries.ptr() + entries.size()); }

	void operator=(SpritePages &&p_from) {
		if (this == &p_from) {
			return;
		}
		clear();
		entries = std::move(p_from.entries);
		SWAP(empty_entries, p_from.empty_entries); // Both are 0 here.
		SWAP(count, p_from.count);
	}

	SpritePages() {}
	SpritePages(const SpritePages &) = delete;
	void operator=(const SpritePages &) = delete;
	~SpritePages() { clear(); }
};
