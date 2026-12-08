/**************************************************************************/
/*  statistic.h                                                           */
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

// Definition of one statistic (#651): a named INT or FLOAT value such as "enemies_killed" with a default, limits and
// `increment_only`. Holds no value: `StatisticsServer` owns the values of the registered statistics.
class Statistic : public Resource {
	GDCLASS(Statistic, Resource);

public:
	enum Type {
		TYPE_INT,
		TYPE_FLOAT,
	};

private:
	StringName id;
	String display_name;
	String description;
	Type value_type = TYPE_INT;
	double default_value = 0.0;
	double min_value = -Math::INF;
	double max_value = Math::INF;
	double step = 0.0;
	bool increment_only = false;

protected:
	static void _bind_methods();

public:
	void set_id(const StringName &p_id);
	StringName get_id() const { return id; }
	void set_display_name(const String &p_display_name);
	String get_display_name() const { return display_name; }
	void set_description(const String &p_description);
	String get_description() const { return description; }
	void set_value_type(Type p_value_type);
	Type get_value_type() const { return value_type; }
	void set_default_value(double p_value);
	double get_default_value() const { return default_value; }
	void set_min_value(double p_value);
	double get_min_value() const { return min_value; }
	void set_max_value(double p_value);
	double get_max_value() const { return max_value; }
	void set_step(double p_step);
	double get_step() const { return step; }
	void set_increment_only(bool p_increment_only);
	bool is_increment_only() const { return increment_only; }

	// Converts an INT or FLOAT to the value type (FLOAT to INT truncates like int()), rounds it to a multiple of `step`
	// and clamps it into the limits.
	// False for any other type and for NaN.
	bool convert_value(const Variant &p_value, Variant &r_value) const;
	// The default value in the value type, clamped.
	Variant get_typed_default() const;
};

VARIANT_ENUM_CAST(Statistic::Type);
