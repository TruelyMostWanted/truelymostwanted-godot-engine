/**************************************************************************/
/*  data_result.h                                                         */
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

#include "core/object/ref_counted.h"
#include "core/variant/variant.h"

// What every `try_` call of the data files returns: the value, or the error with its place (#829).
// Line and column are 1-based, 0 = none. `variable` is the path of the failing variable (`objectives[2].reward.gold`).
class DataResult : public RefCounted {
	GDCLASS(DataResult, RefCounted);

	Variant value;
	Error error = OK;
	String message;
	int line = 0;
	int column = 0;
	String variable;
	PackedStringArray warnings;

protected:
	static void _bind_methods();

public:
	static Ref<DataResult> create(const Variant &p_value, Error p_error, const String &p_message = String(), int p_line = 0, int p_column = 0, const String &p_variable = String(), const PackedStringArray &p_warnings = PackedStringArray());

	bool is_ok() const { return error == OK; }
	Variant get_value() const { return value; }
	Error get_error() const { return error; }
	String get_error_message() const { return message; }
	int get_error_line() const { return line; }
	int get_error_column() const { return column; }
	String get_error_variable() const { return variable; }
	PackedStringArray get_warnings() const { return warnings; }

	// For the mapper: fills a result in place.
	void set_data(const Variant &p_value, Error p_error, const String &p_message, const String &p_variable, const PackedStringArray &p_warnings);
};
