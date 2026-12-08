/**************************************************************************/
/*  achievement_condition.h                                               */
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

#include "core/io/resource.h"
#include "core/variant/binder_common.h"

// One condition of an Achievement (#652): the value of a statistic of StatisticsServer compared with `value`, such as
// "enemies_killed >= 500". An achievement unlocks when all (or any) of its conditions are met.
class AchievementCondition : public Resource {
	GDCLASS(AchievementCondition, Resource);

public:
	enum Comparison {
		EQUAL,
		NOT_EQUAL,
		LESS_THAN,
		LESS_EQUAL,
		GREATER_THAN,
		GREATER_EQUAL,
	};

private:
	StringName statistic;
	Comparison compare = GREATER_EQUAL;
	double value = 0.0;

protected:
	static void _bind_methods();

public:
	void set_statistic(const StringName &p_statistic);
	StringName get_statistic() const { return statistic; }
	void set_compare(Comparison p_compare);
	Comparison get_compare() const { return compare; }
	void set_value(double p_value);
	double get_value() const { return value; }

	// True when `p_current` compared with `value` holds.
	bool is_met(double p_current) const;

	// Names of the Comparison constants in achievements.json ("greater_equal"); -1 for an unknown name.
	static const char *get_compare_name(Comparison p_compare);
	static int find_compare(const String &p_name);
};

VARIANT_ENUM_CAST(AchievementCondition::Comparison);
