/**************************************************************************/
/*  data_result.cpp                                                       */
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

#include "data_result.h"

#include "core/object/class_db.h"

Ref<DataResult> DataResult::create(const Variant &p_value, Error p_error, const String &p_message, int p_line, int p_column, const String &p_variable, const PackedStringArray &p_warnings) {
	Ref<DataResult> result;
	result.instantiate();
	result->value = p_error == OK ? p_value : Variant();
	result->error = p_error;
	result->message = p_message;
	result->line = p_line;
	result->column = p_column;
	result->variable = p_variable;
	result->warnings = p_warnings;
	return result;
}

void DataResult::set_data(const Variant &p_value, Error p_error, const String &p_message, const String &p_variable, const PackedStringArray &p_warnings) {
	value = p_error == OK ? p_value : Variant();
	error = p_error;
	message = p_message;
	variable = p_variable;
	warnings = p_warnings;
}

void DataResult::_bind_methods() {
	ClassDB::bind_static_method("DataResult", D_METHOD("create", "value", "error", "message", "line", "column", "variable", "warnings"), &DataResult::create, DEFVAL(String()), DEFVAL(0), DEFVAL(0), DEFVAL(String()), DEFVAL(PackedStringArray()));

	ClassDB::bind_method(D_METHOD("is_ok"), &DataResult::is_ok);
	ClassDB::bind_method(D_METHOD("get_value"), &DataResult::get_value);
	ClassDB::bind_method(D_METHOD("get_error"), &DataResult::get_error);
	ClassDB::bind_method(D_METHOD("get_error_message"), &DataResult::get_error_message);
	ClassDB::bind_method(D_METHOD("get_error_line"), &DataResult::get_error_line);
	ClassDB::bind_method(D_METHOD("get_error_column"), &DataResult::get_error_column);
	ClassDB::bind_method(D_METHOD("get_error_variable"), &DataResult::get_error_variable);
	ClassDB::bind_method(D_METHOD("get_warnings"), &DataResult::get_warnings);
}
