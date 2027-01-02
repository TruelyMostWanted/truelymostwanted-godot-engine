/**************************************************************************/
/*  toon_reader.cpp                                                       */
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

#include "toon_reader.h"

#include "toon_text.h"

#include "core/object/class_db.h"
#include "core/variant/dictionary.h"

void TOONReader::_fail(Error p_error, const String &p_message, int p_line, int p_column) {
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	error_column = p_column;
}

// A list of records, or an empty list.
static bool _toon_is_record_list(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	for (const Variant &element : Array(p_value)) {
		if (element.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

void TOONReader::_load(const String &p_text, const Ref<TOONOptions> &p_options) {
	const Ref<TOONOptions> options = TOONOptions::resolve(p_options);
	const String name = options->get_entry_name();
	TOONText::ParseOptions parse_options;
	parse_options.check_counts = options->is_checking_counts();
	parse_options.record_name = name;
	TOONText::ParseResult parsed;
	TOONText::parse(p_text, parse_options, parsed);
	warnings = parsed.warnings;
	warning_count = parsed.warning_count;
	if (parsed.error != OK) {
		_fail(parsed.error, parsed.message, parsed.line, parsed.column);
		return;
	}
	value = parsed.data;
	value_line = parsed.value_line;
	record_lines = parsed.record_lines;
	if (!name.is_empty()) {
		if (value.get_type() != Variant::DICTIONARY || !Dictionary(value).has(name)) {
			value = Variant();
			_fail(ERR_DOES_NOT_EXIST, vformat("The file has no entry \"%s\".", name));
			return;
		}
		value = Dictionary(value)[name];
	} else if (value.get_type() == Variant::DICTIONARY && Dictionary(value).size() == 1) {
		has_only_list = Dictionary(value).get_value_at_index(0).get_type() == Variant::ARRAY;
	}
	opened = true;
	if (parsed.top == TOONText::ParseResult::TOP_EMPTY) {
		return; // No record.
	}
	if (value.get_type() == Variant::ARRAY) {
		records = value;
	} else if (has_only_list && _toon_is_record_list(get_value(true))) {
		records = get_value(true);
	} else {
		records.push_back(value);
	}
}

Ref<TOONReader> TOONReader::open(const String &p_path, const Ref<TOONOptions> &p_options) {
	Ref<TOONReader> reader;
	reader.instantiate();
	String text;
	TOONText::ParseResult read;
	if (TOONText::read_file(p_path, text, read) != OK) {
		reader->_fail(read.error, read.message, read.line, read.column);
		return reader;
	}
	reader->_load(text, p_options);
	return reader;
}

Ref<TOONReader> TOONReader::open_text(const String &p_text, const Ref<TOONOptions> &p_options) {
	Ref<TOONReader> reader;
	reader.instantiate();
	reader->_load(p_text, p_options);
	return reader;
}

Variant TOONReader::read_record() {
	return is_eof() ? Variant() : records[next_record++];
}

Array TOONReader::read_records(int p_count) {
	Array result;
	for (int i = 0; i < p_count && !is_eof(); i++) {
		result.push_back(read_record());
	}
	return result;
}

Ref<DataResult> TOONReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, error_column, String(), warnings);
}

void TOONReader::close() {
	opened = false;
	value = Variant();
	records = Array(); // Not clear(): the list may be a value the caller has.
	next_record = 0;
}

Variant TOONReader::get_value(bool p_as_list) const {
	return p_as_list && has_only_list && value.get_type() == Variant::DICTIONARY ? Dictionary(value).get_value_at_index(0) : value;
}

int TOONReader::get_record_line(int p_record, bool p_as_list) const {
	// The lines are those of the list then, not of its name.
	const bool has_lines = p_as_list || !has_only_list;
	return has_lines && p_record >= 0 && p_record < record_lines.size() ? record_lines[p_record] : value_line;
}

void TOONReader::_bind_methods() {
	ClassDB::bind_static_method("TOONReader", D_METHOD("open", "path", "options"), &TOONReader::open, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &TOONReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &TOONReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &TOONReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &TOONReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &TOONReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &TOONReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &TOONReader::close);
}
