/**************************************************************************/
/*  toon_writer.cpp                                                       */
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

#include "toon_writer.h"

#include "toon_text.h"

#include "core/io/data_mapper.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

Error TOONWriter::_fail(Error p_error, const String &p_message, const String &p_variable) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_variable = p_variable;
	}
	return error;
}

Error TOONWriter::_print_error() {
	if (error != OK && !error_printed) {
		error_printed = true;
		ERR_PRINT("TOONWriter: " + error_message);
	}
	return error;
}

Ref<DataResult> TOONWriter::to_plain(const Variant &p_value, const Ref<TOONOptions> &p_options, bool &r_needs_copy) {
	if (TOONPrinter::is_too_deep(p_value, 1)) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, vformat("The value is nested deeper than %d levels, or it holds itself.", TOONText::MAX_DEPTH));
	}
	const Ref<DataResult> mapped = DataMapper::get_singleton()->to_values_for_save(p_value, p_options->get_mapping(), r_needs_copy);
	if (mapped->get_error() != ERR_CYCLIC_LINK) {
		return mapped;
	}
	return DataResult::create(Variant(), ERR_INVALID_DATA, mapped->get_error_message(), 0, 0, mapped->get_error_variable(), mapped->get_warnings());
}

Ref<TOONWriter> TOONWriter::open_for_request(const String &p_path, const Ref<TOONOptions> &p_options) {
	Ref<TOONWriter> writer = open_text(p_options);
	writer->path = p_path;
	if (p_path.is_empty()) {
		writer->_fail(ERR_FILE_CANT_WRITE, "The path of the file is empty.");
	}
	return writer;
}

Ref<TOONWriter> TOONWriter::open_text(const Ref<TOONOptions> &p_options) {
	Ref<TOONWriter> writer;
	writer.instantiate();
	writer->options = TOONOptions::resolve(p_options);
	writer->name = writer->options->get_entry_name();
	return writer;
}

Ref<TOONWriter> TOONWriter::open(const String &p_path, const Ref<TOONOptions> &p_options) {
	Ref<TOONWriter> writer = open_for_request(p_path, p_options);
	if (DataRequests::is_writing(p_path)) {
		writer->_fail(ERR_BUSY, DataRequests::get_busy_message(p_path));
	}
	return writer;
}

bool TOONWriter::_check(const Variant &p_value, const String &p_where, int p_level) {
	if (TOONPrinter::check(p_value, p_where, p_level, report)) {
		return true;
	}
	_fail(ERR_INVALID_DATA, report.error, report.variable);
	return false;
}

Error TOONWriter::add_record(const Variant &p_plain) {
	if (error == OK && _check(p_plain, name + "[" + itos(records.size()) + "]", name.is_empty() ? 2 : 3)) {
		records.push_back(p_plain);
		shape.add(p_plain);
	}
	return error;
}

Error TOONWriter::set_value(const Variant &p_plain) {
	if (error == OK && _check(p_plain, name, name.is_empty() ? 1 : 2)) {
		is_list = false;
		records.push_back(p_plain);
	}
	return error;
}

Error TOONWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V_MSG(state != STATE_COLLECTING, ERR_UNCONFIGURED, "TOONWriter: the writer is closed.");
	if (error == OK) {
		bool needs_copy = false;
		const Ref<DataResult> plain = to_plain(p_record, options, needs_copy);
		if (!plain->is_ok()) {
			_fail(plain->get_error(), plain->get_error_message(), plain->get_error_variable());
		} else if (add_record(plain->get_value()) == OK && needs_copy) {
			// The game may still change a part of it.
			records[records.size() - 1] = plain->get_value().duplicate(true);
		}
	}
	return _print_error();
}

Error TOONWriter::write_records(const Array &p_records) {
	ERR_FAIL_COND_V_MSG(state != STATE_COLLECTING, ERR_UNCONFIGURED, "TOONWriter: the writer is closed.");
	for (const Variant &record : p_records) {
		if (write_record(record) != OK) {
			break;
		}
	}
	return error;
}

// Keeps the old file around the entry: the part in front of it goes to the printer, the rest to `old_end`.
bool TOONWriter::_read_old_file() {
	const Error err = FileAccess::restore_temp(_get_temp_path(), path);
	if (err != OK) {
		_fail(err, vformat("Cannot write \"%s\".", path));
		return false;
	}
	if (name.is_empty() || !FileAccess::exists(path)) {
		return true;
	}
	String old_text;
	TOONText::ParseResult old;
	if (TOONText::read_file(path, old_text, old) == OK) {
		TOONText::ParseOptions parse_options;
		parse_options.check_counts = options->is_checking_counts();
		TOONText::parse(old_text, parse_options, old);
	}
	const String refusal = vformat("\"%s\" stays as it is: ", path);
	if (old.error != OK) {
		const String line = old.line > 0 ? vformat(" (line %d)", old.line) : String();
		_fail(old.error == ERR_PARSE_ERROR ? ERR_INVALID_DATA : old.error, refusal + old.message + line);
		return false;
	}
	if (old.top == TOONText::ParseResult::TOP_KEYED_TABLE) {
		_fail(ERR_INVALID_DATA, refusal + "the whole file is one table with a name per row, no entry can be replaced in it.");
		return false;
	}
	if (old.top != TOONText::ParseResult::TOP_ENTRIES && old.top != TOONText::ParseResult::TOP_EMPTY) {
		_fail(ERR_INVALID_DATA, refusal + "its top is no dictionary, so it has no entry with a name.");
		return false;
	}
	if (old.indent_width > 0) {
		printer.indent_width = old.indent_width;
	}
	if (old_text.contains("\r\n")) {
		printer.line_break = "\r\n";
	}

	for (const TOONText::TopEntry &entry : old.entries) {
		if (entry.key != name) {
			continue;
		}
		int line = 1;
		int begin = 0;
		for (; line < entry.first_line; line++) {
			begin = old_text.find_char('\n', begin) + 1;
		}
		int end = old_text.find_char('\n', begin);
		for (; line < entry.last_line; line++) {
			end = old_text.find_char('\n', end + 1);
		}
		printer.text = old_text.substr(0, begin);
		if (end >= 0) {
			old_end = old_text.substr(end > 0 && old_text[end - 1] == '\r' ? end - 1 : end);
		}
		return true;
	}
	printer.text = old_text;
	if (!old_text.is_empty() && !old_text.ends_with("\n")) {
		printer.text += printer.line_break;
	}
	return true;
}

// Everything in front of the first record.
bool TOONWriter::_begin() {
	if (error != OK) {
		return false;
	}
	state = STATE_WRITING;
	printer.separator = options->get_separator_char();
	printer.indent_width = options->get_indent_width();
	if (!path.is_empty()) {
		if (!_read_old_file()) {
			return false;
		}
		file = FileAccess::open(_get_temp_path(), FileAccess::WRITE);
		if (file.is_null()) {
			_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
			return false;
		}
	}
	if (is_list) {
		printer.begin_list(name, shape);
		return true;
	}
	next_record = 1;
	if (name.is_empty()) {
		printer.write_value(records[0]);
	} else {
		printer.write_entry(name, records[0]);
	}
	return true;
}

void TOONWriter::_flush(bool p_force) {
	if (file.is_null() || (!p_force && printer.text.length() < CHUNK_SIZE)) {
		return;
	}
	const CharString utf8 = printer.text.utf8();
	printer.text = String();
	file->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
	written += utf8.length();
	if (file->get_error() != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
	}
}

Error TOONWriter::write_next(int64_t &r_done, bool &r_last) {
	if (state == STATE_COLLECTING && !_begin()) {
		return error;
	}
	if (next_record < records.size()) {
		printer.write_list_element(shape, records[next_record], next_record == 0);
		next_record++;
	}
	_flush(false);
	r_done = next_record;
	r_last = next_record >= records.size();
	return error;
}

Error TOONWriter::close_temp() {
	if (state == STATE_CLOSED) {
		return error;
	}
	int64_t done = 0;
	for (bool is_last = false; !is_last && write_next(done, is_last) == OK;) {
	}
	state = STATE_CLOSED;
	records.clear();
	if (error == OK) {
		printer.text += old_end;
		_flush(true);
	}
	if (file.is_null()) {
		return error;
	}
	// It removes the temporary file when something is missing in it.
	if (error == OK) {
		if (FileAccess::close_temp(file, _get_temp_path(), written) != OK) {
			_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
		}
	} else {
		file.unref();
		FileAccess::remove_temp(_get_temp_path());
	}
	return error;
}

Error TOONWriter::finish() {
	if (state == STATE_CLOSED) {
		return error;
	}
	// A request that began after open() uses the same temporary file.
	if (!path.is_empty() && DataRequests::is_writing(path)) {
		_fail(ERR_BUSY, DataRequests::get_busy_message(path));
	}
	if (close_temp() == OK && !path.is_empty() && FileAccess::replace_with_temp(_get_temp_path(), path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
	}
	return error;
}

Error TOONWriter::close() {
	const bool was_open = state != STATE_CLOSED;
	if (finish() == OK && was_open) {
		print_lost("TOONWriter");
	}
	return _print_error();
}

Ref<DataResult> TOONWriter::get_result(const Variant &p_value) const {
	PackedStringArray warnings = report.warnings;
	if (report.warning_count > warnings.size()) {
		warnings.push_back(vformat("%d more", report.warning_count - warnings.size()));
	}
	return DataResult::create(error == OK ? p_value : Variant(), error, error_message, 0, 0, error_variable, warnings);
}

void TOONWriter::print_lost(const String &p_class) const {
	if (report.warning_count == 0) {
		return;
	}
	const String more = report.warning_count > 1 ? vformat(" %d more.", report.warning_count - 1) : String();
	WARN_PRINT(p_class + ": " + report.warnings[0] + more);
}

void TOONWriter::_bind_methods() {
	ClassDB::bind_static_method("TOONWriter", D_METHOD("open", "path", "options"), &TOONWriter::open, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &TOONWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &TOONWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &TOONWriter::close);
}

TOONWriter::~TOONWriter() {
	if (file.is_valid()) { // A request that was canceled.
		file.unref();
		FileAccess::remove_temp(_get_temp_path());
	}
}
