/**************************************************************************/
/*  clock_calendar.cpp                                                    */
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

#include "clock_calendar.h"

#include "core/object/class_db.h"

void ClockCalendar::_update_days_per_year() {
	int64_t total = 0;
	for (int i = 0; i < days_per_month.size(); i++) {
		total += days_per_month[i];
	}
	days_per_year = total;
}

void ClockCalendar::set_hours_per_day(int p_hours) {
	ERR_FAIL_COND_MSG(p_hours < 1, "Hours per day must be at least 1.");
	if (hours_per_day == p_hours) {
		return;
	}
	hours_per_day = p_hours;
	emit_changed();
}

int ClockCalendar::get_hours_per_day() const {
	return hours_per_day;
}

void ClockCalendar::set_minutes_per_hour(int p_minutes) {
	ERR_FAIL_COND_MSG(p_minutes < 1, "Minutes per hour must be at least 1.");
	if (minutes_per_hour == p_minutes) {
		return;
	}
	minutes_per_hour = p_minutes;
	emit_changed();
}

int ClockCalendar::get_minutes_per_hour() const {
	return minutes_per_hour;
}

void ClockCalendar::set_days_per_month(const PackedInt32Array &p_days) {
	ERR_FAIL_COND_MSG(p_days.is_empty(), "A calendar needs at least one month.");
	for (int i = 0; i < p_days.size(); i++) {
		ERR_FAIL_COND_MSG(p_days[i] < 1, "Every month needs at least one day.");
	}
	days_per_month = p_days;
	_update_days_per_year();
	emit_changed();
}

PackedInt32Array ClockCalendar::get_days_per_month() const {
	return days_per_month;
}

void ClockCalendar::set_month_names(const PackedStringArray &p_names) {
	month_names = p_names;
	emit_changed();
}

PackedStringArray ClockCalendar::get_month_names() const {
	return month_names;
}

void ClockCalendar::set_weekday_names(const PackedStringArray &p_names) {
	weekday_names = p_names;
	emit_changed();
}

PackedStringArray ClockCalendar::get_weekday_names() const {
	return weekday_names;
}

void ClockCalendar::split_days(int64_t p_days, int64_t &r_year, int &r_month, int &r_day, int &r_weekday) const {
	const int64_t year_index = floor_div(p_days, days_per_year);
	int64_t day_in_year = p_days - year_index * days_per_year;
	r_year = year_index + 1;
	int month = 0;
	while (month < days_per_month.size() - 1 && day_in_year >= days_per_month[month]) {
		day_in_year -= days_per_month[month];
		month++;
	}
	r_month = month + 1;
	r_day = (int)day_in_year + 1;
	const int64_t weekdays = get_weekday_count();
	r_weekday = (int)(p_days - floor_div(p_days, weekdays) * weekdays);
}

int64_t ClockCalendar::days_from_date(int64_t p_year, int p_month, int p_day) const {
	int64_t days = (p_year - 1) * days_per_year;
	for (int month = 0; month < p_month - 1 && month < days_per_month.size(); month++) {
		days += days_per_month[month];
	}
	return days + p_day - 1;
}

void ClockCalendar::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_hours_per_day", "hours"), &ClockCalendar::set_hours_per_day);
	ClassDB::bind_method(D_METHOD("get_hours_per_day"), &ClockCalendar::get_hours_per_day);
	ClassDB::bind_method(D_METHOD("set_minutes_per_hour", "minutes"), &ClockCalendar::set_minutes_per_hour);
	ClassDB::bind_method(D_METHOD("get_minutes_per_hour"), &ClockCalendar::get_minutes_per_hour);
	ClassDB::bind_method(D_METHOD("set_days_per_month", "days"), &ClockCalendar::set_days_per_month);
	ClassDB::bind_method(D_METHOD("get_days_per_month"), &ClockCalendar::get_days_per_month);
	ClassDB::bind_method(D_METHOD("set_month_names", "names"), &ClockCalendar::set_month_names);
	ClassDB::bind_method(D_METHOD("get_month_names"), &ClockCalendar::get_month_names);
	ClassDB::bind_method(D_METHOD("set_weekday_names", "names"), &ClockCalendar::set_weekday_names);
	ClassDB::bind_method(D_METHOD("get_weekday_names"), &ClockCalendar::get_weekday_names);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "hours_per_day", PROPERTY_HINT_RANGE, "1,1000,1,or_greater"), "set_hours_per_day", "get_hours_per_day");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "minutes_per_hour", PROPERTY_HINT_RANGE, "1,1000,1,or_greater"), "set_minutes_per_hour", "get_minutes_per_hour");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "days_per_month"), "set_days_per_month", "get_days_per_month");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "month_names"), "set_month_names", "get_month_names");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "weekday_names"), "set_weekday_names", "get_weekday_names");
}

ClockCalendar::ClockCalendar() {
	const int gregorian[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	for (int i = 0; i < 12; i++) {
		days_per_month.push_back(gregorian[i]);
	}
	_update_days_per_year();
}
