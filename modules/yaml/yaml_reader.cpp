/**************************************************************************/
/*  yaml_reader.cpp                                                       */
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

#include "yaml_reader.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

bool YAMLReader::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
	}
	eof = true;
	value_pending = false;
	return false;
}

// The end of the first document: says so once when more documents follow.
void YAMLReader::_finish() {
	eof = true;
	if (more_documents && !more_warned && !documents_read) {
		more_warned = true;
		warnings.push_back("The file has more documents, only the first was read.");
	}
}

// Picks the records of the first document.
bool YAMLReader::_select(const Variant &p_document) {
	Variant top = p_document;
	const String entry_name = options->get_entry_name();
	if (!entry_name.is_empty()) {
		if (top.get_type() != Variant::DICTIONARY) {
			return _fail(ERR_DOES_NOT_EXIST, vformat("The top of the file is no mapping, it has no entry \"%s\".", entry_name));
		}
		const Dictionary map = top;
		if (!map.has(entry_name)) {
			return _fail(ERR_DOES_NOT_EXIST, vformat("The file has no entry \"%s\".", entry_name));
		}
		top = map[entry_name];
	}
	if (top.get_type() == Variant::ARRAY) {
		mode = MODE_LIST;
		records = top;
		return true;
	}
	if (top.get_type() == Variant::NIL && entry_name.is_empty()) {
		// An empty file has no records.
		mode = MODE_LIST;
		return true;
	}
	if (byte_size > MAX_RECORD_SIZE) {
		return _fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.");
	}
	mode = MODE_VALUE;
	single = top;
	value_pending = true;
	return true;
}

// The text of the file as FileAccess::get_as_utf8_string() gives it; a file of ASCII is widened without the UTF-8 decoder.
static String _read_text(const Ref<FileAccess> &p_file) {
	const uint64_t length = p_file->get_length();
	Vector<uint8_t> bytes;
	bytes.resize(length + 1);
	uint8_t *data = bytes.ptrw();
	ERR_FAIL_COND_V(p_file->get_buffer(data, length) != length, String());
	data[length] = 0;
	bool plain = true;
	for (uint64_t i = 0; i < length; i++) {
		plain &= uint8_t(data[i] - 1) < 0x7F;
	}
	String text;
	if (!plain) {
		text.append_utf8((const char *)data, length);
		return text;
	}
	text.resize_uninitialized(length + 1);
	char32_t *out = text.ptrw();
	for (uint64_t i = 0; i <= length; i++) {
		out[i] = data[i];
	}
	return text;
}

Error YAMLReader::_open(const String &p_path, const String *p_text, const Ref<YAMLOptions> &p_options) {
	options = YAMLOptions::resolve(p_options);
	path = p_path;
	String text;
	if (p_text) {
		text = *p_text;
		byte_size = text.utf8().length();
	} else {
		Error open_error = OK;
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &open_error);
		if (file.is_null()) {
			error = open_error == OK ? ERR_CANT_OPEN : open_error;
			error_message = vformat("Cannot open \"%s\".", p_path);
			eof = true;
			return error;
		}
		byte_size = int64_t(file->get_length());
		text = _read_text(file);
	}
	opened = true;
	YAMLText::ParseResult parsed;
	YAMLText::parse(text, parsed);
	warnings = parsed.warnings;
	if (parsed.error != OK) {
		_fail(parsed.error, parsed.message);
		error_line = parsed.line;
		error_column = parsed.column;
		return error;
	}
	documents = parsed.documents;
	more_documents = documents.size() > 1;
	if (_select(documents[0])) {
		if (mode == MODE_LIST && records.is_empty()) {
			_finish();
		}
	}
	return error;
}

Ref<YAMLReader> YAMLReader::open(const String &p_path, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLReader> reader;
	reader.instantiate();
	reader->_open(p_path, nullptr, p_options);
	return reader;
}

Ref<YAMLReader> YAMLReader::open_text(const String &p_text, const Ref<YAMLOptions> &p_options) {
	Ref<YAMLReader> reader;
	reader.instantiate();
	reader->_open(String(), &p_text, p_options);
	return reader;
}

Variant YAMLReader::read_record() {
	if (!opened || eof || error != OK) {
		return Variant();
	}
	consumed = true;
	if (mode == MODE_VALUE) {
		if (!value_pending) {
			return Variant();
		}
		value_pending = false;
		_finish();
		return single;
	}
	if (mode != MODE_LIST || record_index >= records.size()) {
		_finish();
		return Variant();
	}
	const Variant record = records[record_index++];
	if (record_index >= records.size()) {
		_finish();
	}
	return record;
}

Array YAMLReader::read_records(int p_count) {
	Array result;
	for (int i = 0; i < p_count && !eof; i++) {
		const Variant record = read_record();
		if (error != OK) {
			break;
		}
		result.push_back(record);
	}
	return result;
}

// Every document whole, as plain values; `options.name` and `options.layout` are not applied.
Array YAMLReader::read_documents() {
	if (!opened || error != OK) {
		return Array();
	}
	if (consumed || documents_read) {
		if (error == OK) {
			error = ERR_UNAVAILABLE;
			error_message = "read_documents() works on a reader that has read no record.";
		}
		return Array();
	}
	documents_read = true;
	consumed = true;
	eof = true;
	return documents;
}

bool YAMLReader::read_document(Variant &r_value) {
	if (error != OK) {
		return false;
	}
	if (mode == MODE_VALUE) {
		r_value = read_record();
		return error == OK;
	}
	Array rest;
	while (!eof) {
		const Variant record = read_record();
		if (error != OK) {
			return false;
		}
		rest.push_back(record);
	}
	r_value = rest;
	return error == OK;
}

Ref<DataResult> YAMLReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, error_column, error_variable, warnings);
}

void YAMLReader::close() {
	opened = false;
	eof = true;
	value_pending = false;
	documents = Array();
	records = Array();
	single = Variant();
}

void YAMLReader::_bind_methods() {
	ClassDB::bind_static_method("YAMLReader", D_METHOD("open", "path", "options"), &YAMLReader::open, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &YAMLReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &YAMLReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &YAMLReader::read_records);
	ClassDB::bind_method(D_METHOD("read_documents"), &YAMLReader::read_documents);
	ClassDB::bind_method(D_METHOD("is_eof"), &YAMLReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &YAMLReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &YAMLReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &YAMLReader::close);
}
