/**************************************************************************/
/*  toml_reader.cpp                                                       */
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

#include "toml_reader.h"

#include "toml_text.h"

#include "core/io/file_access.h"
#include "core/io/text_load.h"
#include "core/object/class_db.h"

void TOMLReader::_fail(Error p_error, const String &p_message, int p_line, int p_column) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_line = p_line;
		error_column = p_column;
	}
	eof = true;
	opened = false;
	records.clear();
}

// An array of tables, or an empty array: its elements are the records.
static bool _is_toml_table_list(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array array = p_value;
	for (int i = 0; i < array.size(); i++) {
		if (array[i].get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

void TOMLReader::_load(const String &p_text, const Ref<TOMLOptions> &p_options) {
	options = TOMLOptions::resolve(p_options);
	Dictionary top;
	String message;
	int line = 0;
	int column = 0;
	const String name = options->get_entry_name();
	TOMLText::RecordLines lines;
	lines.name = name;
	if (TOMLText::parse(p_text, top, message, line, column, &line_count, &lines) != OK) {
		line_count = p_text.count("\n") + 1;
		_fail(ERR_PARSE_ERROR, message, line, column);
		return;
	}
	value_line = lines.value_line;
	record_lines = lines.records;
	if (!name.is_empty()) {
		if (!top.has(name)) {
			_fail(ERR_DOES_NOT_EXIST, vformat("The file has no entry \"%s\".", name));
			return;
		}
		const Variant entry = top[name];
		if (_is_toml_table_list(entry)) {
			records = Array(entry).duplicate();
		} else {
			records.push_back(entry);
			single = true;
		}
	} else if (top.size() == 1 && _is_toml_table_list(top.get_value_at_index(0))) {
		records = Array(top.get_value_at_index(0)).duplicate();
	} else if (!top.is_empty()) {
		records.push_back(top);
		single = true;
		record_lines = lines.top;
	}
	opened = true;
	eof = records.is_empty();
}

Ref<TOMLReader> TOMLReader::open(const String &p_path, const Ref<TOMLOptions> &p_options) {
	Ref<TOMLReader> reader;
	reader.instantiate();
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &err);
	if (file.is_null()) {
		reader->_fail(err, vformat("Cannot open \"%s\": %s", p_path, error_names[err == ERR_FILE_IS_DIRECTORY || err == ERR_FILE_NO_PERMISSION || err == ERR_FILE_ALREADY_IN_USE ? pick_specific_error(ERR_FILE_CANT_OPEN, err) : err]));
		return reader;
	}
	if (file->get_length() > TOMLText::MAX_FILE_SIZE) {
		reader->_fail(ERR_OUT_OF_MEMORY, "The file is larger than 256 MiB.");
		return reader;
	}
	const String text = TextLoad::file_as_text(file);
	file.unref();
	reader->_load(text, p_options);
	return reader;
}

Ref<TOMLReader> TOMLReader::open_text(const String &p_text, const Ref<TOMLOptions> &p_options) {
	Ref<TOMLReader> reader;
	reader.instantiate();
	reader->_load(p_text, p_options);
	return reader;
}

Variant TOMLReader::read_record() {
	if (!opened || next_record >= records.size()) {
		eof = true;
		return Variant();
	}
	const Variant record = records[next_record++];
	eof = next_record >= records.size();
	return record;
}

Array TOMLReader::read_records(int p_count) {
	Array result;
	for (int i = 0; i < p_count && opened && next_record < records.size(); i++) {
		result.push_back(read_record());
	}
	return result;
}

Ref<DataResult> TOMLReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, error_column, String(), warnings);
}

void TOMLReader::close() {
	opened = false;
	eof = true;
	records.clear();
}

void TOMLReader::_bind_methods() {
	ClassDB::bind_static_method("TOMLReader", D_METHOD("open", "path", "options"), &TOMLReader::open, DEFVAL(Ref<TOMLOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &TOMLReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &TOMLReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &TOMLReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &TOMLReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &TOMLReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &TOMLReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &TOMLReader::close);
}

TOMLReader::~TOMLReader() {
	close();
}
