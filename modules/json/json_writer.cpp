/**************************************************************************/
/*  json_writer.cpp                                                       */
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

#include "json_writer.h"

#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

void JSONWriter::put(const uint8_t *p_bytes, int p_count) {
	for (int i = 0; i < p_count; i++) {
		buffer.push_back(p_bytes[i]);
	}
	if (!text_mode && buffer.size() >= BUFFER_SIZE) {
		_flush();
	}
}

void JSONWriter::_put(const String &p_ascii) {
	const CharString chars = p_ascii.utf8();
	put((const uint8_t *)chars.get_data(), chars.length());
}

void JSONWriter::_put_char(char p_char) {
	put((const uint8_t *)&p_char, 1);
}

void JSONWriter::_put_string(const String &p_text) {
	const CharString chars = p_text.utf8();
	_put_char('"');
	for (int i = 0; i < chars.length(); i++) {
		const uint8_t c = uint8_t(chars[i]);
		switch (c) {
			case '"':
				_put("\\\"");
				break;
			case '\\':
				_put("\\\\");
				break;
			case '\n':
				_put("\\n");
				break;
			case '\r':
				_put("\\r");
				break;
			case '\t':
				_put("\\t");
				break;
			case '\b':
				_put("\\b");
				break;
			case '\f':
				_put("\\f");
				break;
			default:
				if (c < 0x20) {
					_put(vformat("\\u%04x", int(c)));
				} else {
					put(&c, 1);
				}
		}
	}
	_put_char('"');
}

void JSONWriter::_put_newline(int p_depth) {
	if (compact) {
		return;
	}
	_put_char('\n');
	for (int i = 0; i < p_depth; i++) {
		_put(indent);
	}
}

void JSONWriter::_put_entry_prefix(const String &p_key) {
	if (!first_entry) {
		_put_char(',');
	}
	first_entry = false;
	_put_newline(1);
	_put_string(p_key);
	_put(compact ? ":" : ": ");
}

void JSONWriter::_flush() {
	if (file.is_valid() && buffer.size() > 0) {
		file->store_buffer(buffer.ptr(), buffer.size());
		written += buffer.size();
		buffer.clear();
	}
}

bool JSONWriter::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
	}
	_abort();
	return false;
}

void JSONWriter::_abort() {
	file.unref();
	if (source.is_valid()) {
		source->close();
		source.unref();
	}
	if (opened && !text_mode && !temp_path.is_empty()) {
		Ref<DirAccess> dir = DirAccess::create_for_path(temp_path);
		if (dir.is_valid() && dir->file_exists(temp_path)) {
			dir->remove(temp_path);
		}
	}
	opened = false;
}

bool JSONWriter::_is_simple(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::ARRAY:
		case Variant::DICTIONARY:
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY:
			return false;
		default:
			return true;
	}
}

bool JSONWriter::_write_value(const Variant &p_value, int p_depth) {
	if (p_depth > MAX_DEPTH) {
		return _fail(ERR_INVALID_DATA, "The value is nested deeper than 512 levels.");
	}
	switch (p_value.get_type()) {
		case Variant::NIL:
			_put("null");
			return true;
		case Variant::BOOL:
			_put(bool(p_value) ? "true" : "false");
			return true;
		case Variant::INT:
			_put(itos(int64_t(p_value)));
			return true;
		case Variant::FLOAT: {
			const double number = p_value;
			if (!Math::is_finite(number)) {
				_put("null");
				return true;
			}
			String text = String::num_scientific(number);
			if (!text.contains_char('.') && !text.contains_char('e')) {
				text += ".0";
			}
			_put(text);
			return true;
		}
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			_put_string(String(p_value));
			return true;
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_value;
			if (dictionary.is_empty()) {
				_put("{}");
				return true;
			}
			const Array keys = dictionary.keys();
			bool simple = true;
			for (int i = 0; i < keys.size() && simple; i++) {
				simple = _is_simple(dictionary[keys[i]]);
			}
			_put_char('{');
			if (simple && !compact) {
				_put_char(' ');
			}
			for (int i = 0; i < keys.size(); i++) {
				if (i > 0) {
					_put_char(',');
					if (simple && !compact) {
						_put_char(' ');
					}
				}
				if (!simple) {
					_put_newline(p_depth + 1);
				}
				_put_string(String(keys[i]));
				_put(compact ? ":" : ": ");
				if (!_write_value(dictionary[keys[i]], p_depth + 1)) {
					return false;
				}
			}
			if (simple) {
				if (!compact) {
					_put_char(' ');
				}
			} else {
				_put_newline(p_depth);
			}
			_put_char('}');
			return true;
		}
		case Variant::ARRAY:
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY: {
			const Array array = p_value;
			if (array.is_empty()) {
				_put("[]");
				return true;
			}
			bool simple = true;
			for (int i = 0; i < array.size() && simple; i++) {
				simple = _is_simple(array[i]);
			}
			_put_char('[');
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					_put_char(',');
					if (simple && !compact) {
						_put_char(' ');
					}
				}
				if (!simple) {
					_put_newline(p_depth + 1);
				}
				if (!_write_value(array[i], p_depth + 1)) {
					return false;
				}
			}
			if (!simple) {
				_put_newline(p_depth);
			}
			_put_char(']');
			return true;
		}
		default:
			_put_string(String(p_value));
			return true;
	}
}

Error JSONWriter::_open(const String &p_path, const Ref<JSONOptions> &p_options, bool p_text) {
	options = JSONOptions::resolve(p_options);
	indent = options->get_indent();
	compact = indent.is_empty();
	entry_name = options->get_entry_name();
	text_mode = p_text;
	path = p_path;
	opened = true;
	if (!text_mode) {
		temp_path = path + ".tmp";
		Error open_error = OK;
		file = FileAccess::open(temp_path, FileAccess::WRITE, &open_error);
		if (file.is_null()) {
			opened = false;
			error = open_error == OK ? ERR_FILE_CANT_WRITE : open_error;
			error_message = vformat("Cannot write \"%s\".", temp_path);
			return error;
		}
	}
	if (entry_name.is_empty()) {
		return OK;
	}
	_put_char('{');
	if (!text_mode && FileAccess::exists(path)) {
		source = JSONReader::open_entries(path);
		if (source->get_error() != OK) {
			_fail(ERR_INVALID_DATA, vformat("\"%s\" is no JSON object, it is left as it is: %s", path, source->get_error_message()));
			return error;
		}
		String key;
		while (true) {
			const int entry = source->read_entry_key(key);
			if (entry < 0) {
				_fail(ERR_INVALID_DATA, vformat("\"%s\" is no valid JSON object, it is left as it is: %s", path, source->get_error_message()));
				return error;
			}
			if (entry == 0) {
				source->close();
				source.unref();
				break;
			}
			if (key == entry_name) {
				if (!source->copy_value(nullptr)) {
					_fail(ERR_INVALID_DATA, vformat("\"%s\" is no valid JSON object, it is left as it is: %s", path, source->get_error_message()));
					return error;
				}
				break;
			}
			_put_entry_prefix(key);
			if (!source->copy_value(this)) {
				_fail(ERR_INVALID_DATA, vformat("\"%s\" is no valid JSON object, it is left as it is: %s", path, source->get_error_message()));
				return error;
			}
		}
	}
	_put_entry_prefix(entry_name);
	return OK;
}

Ref<JSONWriter> JSONWriter::open(const String &p_path, const Ref<JSONOptions> &p_options) {
	Ref<JSONWriter> writer;
	writer.instantiate();
	if (DataRequests::is_writing(p_path)) {
		writer->error = ERR_BUSY;
		writer->error_message = vformat("\"%s\" is being saved in the background.", p_path);
		return writer;
	}
	writer->_open(p_path, p_options, false);
	return writer;
}

Ref<JSONWriter> JSONWriter::open_for_request(const String &p_path, const Ref<JSONOptions> &p_options) {
	Ref<JSONWriter> writer;
	writer.instantiate();
	writer->_open(p_path, p_options, false);
	return writer;
}

Ref<JSONWriter> JSONWriter::open_text(const Ref<JSONOptions> &p_options) {
	Ref<JSONWriter> writer;
	writer.instantiate();
	writer->_open(String(), p_options, true);
	return writer;
}

Error JSONWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V_MSG(!opened && error == OK, ERR_UNCONFIGURED, "The JSONWriter is closed.");
	if (error != OK) {
		return error;
	}
	if (state == STATE_DOCUMENT) {
		_fail(ERR_INVALID_PARAMETER, "A document was written already, no records can follow.");
		return error;
	}
	if (state == STATE_EMPTY) {
		_put_char('[');
		state = STATE_LIST;
	}
	if (count > 0) {
		_put_char(',');
	}
	_put_newline(_base_depth() + 1);
	count++;
	if (!_write_value(p_record, _base_depth() + 1)) {
		return error;
	}
	return OK;
}

Error JSONWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		const Error err = write_record(p_records[i]);
		if (err != OK) {
			return err;
		}
	}
	return error;
}

Error JSONWriter::write_document(const Variant &p_value) {
	ERR_FAIL_COND_V_MSG(!opened && error == OK, ERR_UNCONFIGURED, "The JSONWriter is closed.");
	if (error != OK) {
		return error;
	}
	if (state != STATE_EMPTY) {
		_fail(ERR_INVALID_PARAMETER, "A value was written already.");
		return error;
	}
	state = STATE_DOCUMENT;
	_write_value(p_value, _base_depth());
	return error;
}

Error JSONWriter::_finish() {
	if (state == STATE_EMPTY) {
		_put("[]");
	} else if (state == STATE_LIST) {
		if (count > 0) {
			_put_newline(_base_depth());
		}
		_put_char(']');
	}
	if (!entry_name.is_empty()) {
		if (source.is_valid()) {
			String key;
			while (true) {
				const int entry = source->read_entry_key(key);
				if (entry < 0) {
					_fail(ERR_INVALID_DATA, vformat("\"%s\" is no valid JSON object, it is left as it is: %s", path, source->get_error_message()));
					return error;
				}
				if (entry == 0) {
					break;
				}
				_put_entry_prefix(key);
				if (!source->copy_value(this)) {
					_fail(ERR_INVALID_DATA, vformat("\"%s\" is no valid JSON object, it is left as it is: %s", path, source->get_error_message()));
					return error;
				}
			}
			source->close();
			source.unref();
		}
		_put_newline(0);
		_put_char('}');
	}
	_put_char('\n');
	return OK;
}

Error JSONWriter::close_temp() {
	if (error != OK) {
		return error;
	}
	if (!opened) {
		return OK;
	}
	if (_finish() != OK) {
		return error;
	}
	if (text_mode) {
		opened = false;
		return OK;
	}
	_flush();
	if (FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
		return error;
	}
	opened = false;
	return OK;
}

Error JSONWriter::close() {
	if (!opened || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot rename \"%s\" to \"%s\".", temp_path, path));
	}
	return error;
}

String JSONWriter::get_text() const {
	return String::utf8((const char *)buffer.ptr(), buffer.size());
}

JSONWriter::~JSONWriter() {
	if (opened) {
		_abort();
	}
}

void JSONWriter::_bind_methods() {
	ClassDB::bind_static_method("JSONWriter", D_METHOD("open", "path", "options"), &JSONWriter::open, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &JSONWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &JSONWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &JSONWriter::close);
}
