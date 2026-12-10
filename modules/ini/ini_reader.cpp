/**************************************************************************/
/*  ini_reader.cpp                                                        */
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

#include "ini_reader.h"

#include "core/object/class_db.h"

void INIReader::_fail(Error p_error, const String &p_message, int p_line) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_line = p_line;
	}
	eof = true;
	has_pending = false;
}

void INIReader::_warn(int p_line, const String &p_message) {
	warnings.push_back(vformat("Line %d: %s", p_line, p_message));
}

void INIReader::_start(const Ref<INIOptions> &p_options) {
	options = INIOptions::resolve(p_options);
	const String name = options->get_entry_name();
	if (!name.is_empty()) {
		LocalVector<INIText::Segment> segments;
		String message;
		if (!INIText::split_path(name, '/', segments, message)) {
			_fail(ERR_INVALID_PARAMETER, vformat("The name \"%s\" is not valid: %s", name, message), 0);
			return;
		}
		for (const INIText::Segment &segment : segments) {
			name_path.push_back(segment.text);
		}
	}
	opened = true;
}

Ref<INIReader> INIReader::open(const String &p_path, const Ref<INIOptions> &p_options) {
	Ref<INIReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	if (reader->error != OK) {
		return reader;
	}
	const Error err = reader->source.open_file(p_path);
	if (err != OK) {
		reader->opened = false;
		reader->_fail(err, vformat("Cannot open \"%s\": %s", p_path, error_names[err]), 0);
	}
	return reader;
}

Ref<INIReader> INIReader::open_text(const String &p_text, const Ref<INIOptions> &p_options) {
	Ref<INIReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	if (reader->error == OK) {
		reader->source.open_text(p_text);
	}
	return reader;
}

bool INIReader::_next_record(Dictionary &r_record) {
	if (!opened || (eof && !has_pending) || error != OK) {
		return false;
	}
	const bool named = !name_path.is_empty();
	bool in_record = false;
	String label;
	LocalVector<INIText::Segment> sub;
	Dictionary record;
	int64_t size = 0;
	if (has_pending) {
		has_pending = false;
		in_record = true;
		label = pending_label;
	}
	String line;
	while (true) {
		bool too_long = false;
		if (!source.read_line(line, INIText::MAX_RECORD_SIZE, too_long)) {
			if (too_long) {
				_fail(ERR_OUT_OF_MEMORY, "A line is longer than 16 MiB.", source.get_line() + 1);
				return false;
			}
			break;
		}
		const int number = source.get_line();
		size += line.length() + 1;
		if (size > INIText::MAX_RECORD_SIZE) {
			_fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.", number);
			return false;
		}
		String head;
		String value;
		String message;
		const INIText::LineKind kind = INIText::classify(line, head, value, message);
		if (kind == INIText::LINE_SKIP) {
			continue;
		}
		if (kind == INIText::LINE_ERROR) {
			_fail(ERR_PARSE_ERROR, message, number);
			return false;
		}
		if (kind == INIText::LINE_SECTION) {
			LocalVector<INIText::Segment> path;
			if (!INIText::split_path(head, '/', path, message)) {
				_fail(ERR_PARSE_ERROR, vformat("The section [%s] is not valid: %s", head, message), number);
				return false;
			}
			seen_section = true;
			uint32_t first = 0;
			bool foreign = false;
			if (named) {
				if (path.size() <= name_path.size()) {
					foreign = true;
				}
				for (uint32_t i = 0; !foreign && i < name_path.size(); i++) {
					foreign = path[i].text != name_path[i];
				}
				first = name_path.size();
			}
			if (foreign) {
				skip_entries = true;
				if (in_record) {
					r_record = record;
					record_count++;
					last_label = label;
					return true;
				}
				continue;
			}
			skip_entries = false;
			const String section_label = path[first].text;
			LocalVector<INIText::Segment> section_sub;
			for (uint32_t i = first + 1; i < path.size(); i++) {
				section_sub.push_back(path[i]);
			}
			if (section_sub.is_empty()) {
				if (labels.has(section_label)) {
					_fail(ERR_INVALID_DATA, vformat("The section [%s] is there twice.", head), number);
					return false;
				}
				labels.insert(section_label);
				if (has_top_keys && !top_warned) {
					top_warned = true;
					_warn(number, "The keys before the first section are not read in a file with sections.");
				}
				if (in_record) {
					has_pending = true;
					pending_label = section_label;
					r_record = record;
					record_count++;
					last_label = label;
					return true;
				}
				in_record = true;
				label = section_label;
				sub.clear();
				continue;
			}
			if (!in_record || section_label != label) {
				_fail(ERR_PARSE_ERROR, vformat("The section [%s] must follow its record [%s] before the next record.", head, section_label), number);
				return false;
			}
			sub.clear();
			for (const INIText::Segment &segment : section_sub) {
				sub.push_back(segment);
			}
			bool replaced = false;
			if (!INIText::place_value(record, sub, Variant(), true, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
			continue;
		}
		// An entry.
		if (skip_entries) {
			continue;
		}
		LocalVector<INIText::Segment> key;
		if (!INIText::split_path(head, '.', key, message)) {
			_fail(ERR_PARSE_ERROR, vformat("The key \"%s\" is not valid: %s", head, message), number);
			return false;
		}
		LocalVector<INIText::Segment> full;
		for (const INIText::Segment &segment : sub) {
			full.push_back(segment);
		}
		for (const INIText::Segment &segment : key) {
			full.push_back(segment);
		}
		bool replaced = false;
		const String text = INIText::decode_value(value);
		if (in_record) {
			if (!INIText::place_value(record, full, text, false, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
		} else if (!named && !seen_section) {
			if (!INIText::place_value(top_keys, full, text, false, replaced, message)) {
				_fail(ERR_INVALID_DATA, message, number);
				return false;
			}
			has_top_keys = true;
		} else {
			continue;
		}
		if (replaced) {
			_warn(number, vformat("The key \"%s\" is there twice, the last one counts.", head));
		}
	}
	eof = true;
	if (in_record) {
		r_record = record;
		record_count++;
		last_label = label;
		return true;
	}
	if (!named && has_top_keys && record_count == 0 && labels.is_empty()) {
		r_record = top_keys;
		single = true;
		record_count++;
		last_label = String();
		return true;
	}
	if (named && record_count == 0) {
		_fail(ERR_DOES_NOT_EXIST, vformat("The file has no sections of \"%s\".", options->get_entry_name()), source.get_line());
	}
	return false;
}

Variant INIReader::read_record() {
	Dictionary record;
	if (!_next_record(record)) {
		return Variant();
	}
	return record;
}

Array INIReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		Dictionary record;
		if (!_next_record(record)) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool INIReader::read_entry(String &r_key, Variant &r_value) {
	Dictionary record;
	if (!_next_record(record)) {
		return false;
	}
	r_key = last_label;
	r_value = record;
	return true;
}

Ref<DataResult> INIReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, 0, String(), warnings);
}

void INIReader::close() {
	source.close();
	opened = false;
	eof = true;
	has_pending = false;
	labels.clear();
}

void INIReader::_bind_methods() {
	ClassDB::bind_static_method("INIReader", D_METHOD("open", "path", "options"), &INIReader::open, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &INIReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &INIReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &INIReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &INIReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &INIReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &INIReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &INIReader::close);
}

INIReader::~INIReader() {
	close();
}
