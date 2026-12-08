/**************************************************************************/
/*  achievement_condition.cpp                                             */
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

#include "achievement_condition.h"

#include "core/object/class_db.h"

static const char *const COMPARE_NAMES[] = { "equal", "not_equal", "less_than", "less_equal", "greater_than", "greater_equal" };

void AchievementCondition::set_statistic(const StringName &p_statistic) {
	statistic = p_statistic;
	emit_changed();
}

void AchievementCondition::set_compare(Comparison p_compare) {
	ERR_FAIL_INDEX(p_compare, 6);
	compare = p_compare;
	emit_changed();
}

void AchievementCondition::set_value(double p_value) {
	value = p_value;
	emit_changed();
}

bool AchievementCondition::is_met(double p_current) const {
	switch (compare) {
		case EQUAL:
			return p_current == value;
		case NOT_EQUAL:
			return p_current != value;
		case LESS_THAN:
			return p_current < value;
		case LESS_EQUAL:
			return p_current <= value;
		case GREATER_THAN:
			return p_current > value;
		case GREATER_EQUAL:
			return p_current >= value;
	}
	return false;
}

const char *AchievementCondition::get_compare_name(Comparison p_compare) {
	return COMPARE_NAMES[CLAMP(int(p_compare), 0, 5)];
}

int AchievementCondition::find_compare(const String &p_name) {
	const String name_lower = p_name.to_lower();
	for (int i = 0; i < 6; i++) {
		if (name_lower == COMPARE_NAMES[i]) {
			return i;
		}
	}
	return -1;
}

void AchievementCondition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_statistic", "statistic"), &AchievementCondition::set_statistic);
	ClassDB::bind_method(D_METHOD("get_statistic"), &AchievementCondition::get_statistic);
	ClassDB::bind_method(D_METHOD("set_compare", "compare"), &AchievementCondition::set_compare);
	ClassDB::bind_method(D_METHOD("get_compare"), &AchievementCondition::get_compare);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &AchievementCondition::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &AchievementCondition::get_value);
	ClassDB::bind_method(D_METHOD("is_met", "current"), &AchievementCondition::is_met);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "statistic"), "set_statistic", "get_statistic");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "compare", PROPERTY_HINT_ENUM, "Equal,Not Equal,Less Than,Less Equal,Greater Than,Greater Equal"), "set_compare", "get_compare");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "value"), "set_value", "get_value");

	BIND_ENUM_CONSTANT(EQUAL);
	BIND_ENUM_CONSTANT(NOT_EQUAL);
	BIND_ENUM_CONSTANT(LESS_THAN);
	BIND_ENUM_CONSTANT(LESS_EQUAL);
	BIND_ENUM_CONSTANT(GREATER_THAN);
	BIND_ENUM_CONSTANT(GREATER_EQUAL);
}
