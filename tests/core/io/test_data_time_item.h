/**************************************************************************/
/*  test_data_time_item.h                                                 */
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

#include "core/math/date_time.h"
#include "core/math/time_span.h"
#include "core/object/class_db.h"
#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

// An object with a duration and a date, for the tests of the DataMapper and of every data format. RefCounted: an engine
// Resource class would be stored as its path. The defaults are not empty: a value that gets lost on the way is seen.
class DataTimeItem : public RefCounted {
	GDCLASS(DataTimeItem, RefCounted);

	TimeSpan wait = TimeSpan::from_microseconds(1);
	DateTime at = DateTime::from_unix_microseconds(1);

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_wait", "wait"), &DataTimeItem::set_wait);
		ClassDB::bind_method(D_METHOD("get_wait"), &DataTimeItem::get_wait);
		ClassDB::bind_method(D_METHOD("set_at", "at"), &DataTimeItem::set_at);
		ClassDB::bind_method(D_METHOD("get_at"), &DataTimeItem::get_at);
		ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "wait"), "set_wait", "get_wait");
		ADD_PROPERTY(PropertyInfo(Variant::DATE_TIME, "at"), "set_at", "get_at");
	}

public:
	// 2026-12-24T17:30:00Z.
	static constexpr int64_t EVENT = 1798133400000000;

	void set_wait(const TimeSpan &p_wait) { wait = p_wait; }
	TimeSpan get_wait() const { return wait; }
	void set_at(const DateTime &p_at) { at = p_at; }
	DateTime get_at() const { return at; }

	static Ref<DataTimeItem> create(const TimeSpan &p_wait, const DateTime &p_at) {
		Ref<DataTimeItem> item;
		item.instantiate();
		item->set_wait(p_wait);
		item->set_at(p_at);
		return item;
	}

	// Two records: 4 hours and a date, then minus 2 hours and an empty date.
	static TypedArray<DataTimeItem> create_records() {
		if (!ClassDB::class_exists("DataTimeItem")) {
			GDREGISTER_CLASS(DataTimeItem);
		}
		TypedArray<DataTimeItem> items;
		items.push_back(create(TimeSpan::from_hours(4), DateTime::from_unix_microseconds(EVENT)));
		items.push_back(create(TimeSpan::from_hours(-2), DateTime()));
		return items;
	}

	// Whether `p_items` holds the values of create_records().
	static bool are_records(const TypedArray<DataTimeItem> &p_items) {
		if (p_items.size() != 2) {
			return false;
		}
		const Ref<DataTimeItem> first = p_items[0];
		const Ref<DataTimeItem> second = p_items[1];
		return first.is_valid() && second.is_valid() &&
				first->get_wait() == TimeSpan::from_hours(4) && first->get_at() == DateTime::from_unix_microseconds(EVENT) &&
				second->get_wait() == TimeSpan::from_hours(-2) && second->get_at().is_empty();
	}
};
