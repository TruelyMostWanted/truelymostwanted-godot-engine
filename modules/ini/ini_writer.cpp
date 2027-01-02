/**************************************************************************/
/*  ini_writer.cpp                                                        */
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

#include "ini_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

Error INIWriter::_fail(Error p_error) {
	if (error == OK) {
		error = p_error;
	}
	return error;
}

void INIWriter::_begin(const Ref<INIOptions> &p_options) {
	options = INIOptions::resolve(p_options);
	emitter.blank_line = options->is_blank_line();
	const String name = options->get_entry_name();
	if (name.is_empty()) {
		return;
	}
	LocalVector<INIText::Segment> segments;
	String message;
	if (!INIText::split_path(name, '/', segments, message)) {
		ERR_PRINT(vformat("INIWriter: the name \"%s\" is not valid: %s", name, message));
		_fail(ERR_INVALID_PARAMETER);
		return;
	}
	for (const INIText::Segment &segment : segments) {
		name_path.push_back(segment.text);
		label_prefix += INIText::format_name(segment.text) + "/";
	}
}

Ref<INIWriter> INIWriter::open(const String &p_path, const Ref<INIOptions> &p_options) {
	if (DataRequests::is_writing(p_path)) {
		Ref<INIWriter> writer;
		writer.instantiate();
		writer->_fail(ERR_BUSY);
		return writer;
	}
	return open_for_request(p_path, p_options);
}

Ref<INIWriter> INIWriter::open_for_request(const String &p_path, const Ref<INIOptions> &p_options) {
	Ref<INIWriter> writer;
	writer.instantiate();
	writer->path = p_path;
	writer->_begin(p_options);
	if (writer->error != OK) {
		return writer;
	}
	writer->temp_path = p_path + ".tmp";
	Error err = OK;
	writer->file = FileAccess::open(writer->temp_path, FileAccess::WRITE, &err);
	if (err != OK) {
		writer->file.unref();
		writer->_fail(err == ERR_FILE_NOT_FOUND || err == ERR_FILE_BAD_PATH ? ERR_FILE_CANT_WRITE : err);
		return writer;
	}
	if (!writer->name_path.is_empty() && FileAccess::exists(p_path)) {
		if (writer->old_file.open_file(p_path) == OK) {
			writer->has_old = true;
		}
	}
	return writer;
}

Ref<INIWriter> INIWriter::open_text(const Ref<INIOptions> &p_options) {
	Ref<INIWriter> writer;
	writer.instantiate();
	writer->text_mode = true;
	writer->_begin(p_options);
	return writer;
}

bool INIWriter::_in_name(const String &p_head) const {
	LocalVector<INIText::Segment> parts;
	String message;
	if (!INIText::split_path(p_head, '/', parts, message) || parts.size() <= name_path.size()) {
		return false;
	}
	for (uint32_t i = 0; i < name_path.size(); i++) {
		if (parts[i].text != name_path[i]) {
			return false;
		}
	}
	return true;
}

// Copies the old file up to the first section of the name (its header is dropped), or on to the end. Lines of the block are dropped.
void INIWriter::_copy(bool p_stop_at_block) {
	if (!has_old) {
		return;
	}
	String line;
	bool too_long = false;
	while (old_file.read_line(line, INIText::MAX_RECORD_SIZE, too_long)) {
		String head;
		String value;
		String message;
		const INIText::LineKind kind = INIText::classify(line, head, value, message);
		if (kind == INIText::LINE_SECTION) {
			in_block = _in_name(head);
			if (in_block) {
				if (p_stop_at_block && !block_seen) {
					block_seen = true;
					return;
				}
				block_seen = true;
				continue;
			}
		}
		if (in_block) {
			continue;
		}
		if (separator_pending && emitter.blank_line && !emitter.last_blank) {
			emitter.append("\n");
		}
		separator_pending = false;
		emitter.append(line + "\n");
		_flush(false);
	}
	has_old = false;
	old_file.close();
}

Error INIWriter::_flush(bool p_force) {
	if (text_mode || file.is_null()) {
		return error;
	}
	if (emitter.text.length() < INIText::CHUNK_SIZE && !p_force) {
		return error;
	}
	if (!emitter.text.is_empty()) {
		const CharString utf8 = emitter.text.utf8();
		file->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
		written += utf8.length();
		emitter.text = String();
		if (file->get_error() != OK) {
			return _fail(ERR_FILE_CANT_WRITE);
		}
	}
	return error;
}

Error INIWriter::_prepare() {
	if (error != OK) {
		return error;
	}
	if (closed) {
		return _fail(ERR_UNCONFIGURED);
	}
	if (has_old && !block_seen && record_index == 0) {
		_copy(true);
		if (block_seen) {
			// The block goes where its first section was.
			return error;
		}
		// No block in the old file: the records are appended after what was copied.
	}
	return error;
}

bool INIWriter::_to_record(const Variant &p_value, Dictionary &r_record) {
	switch (p_value.get_type()) {
		case Variant::DICTIONARY:
			r_record = p_value;
			return true;
		case Variant::OBJECT: {
			bool needs_copy = false;
			const Ref<DataResult> result = DataMapper::get_singleton()->to_values_for_save(p_value, options->get_mapping(), needs_copy, true);
			if (!result->is_ok()) {
				ERR_PRINT(vformat("INIWriter: %s", result->get_error_message()));
				_fail(result->get_error());
				return false;
			}
			if (result->get_value().get_type() != Variant::DICTIONARY) {
				r_record["value"] = result->get_value();
				return true;
			}
			r_record = result->get_value();
			return true;
		}
		default:
			r_record["value"] = p_value;
			return true;
	}
}

Error INIWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V(!text_mode && file.is_null() && error == OK, ERR_UNCONFIGURED);
	if (_prepare() != OK) {
		return error;
	}
	Dictionary record;
	if (!_to_record(p_record, record)) {
		return error;
	}
	INIText::emit_record(emitter, label_prefix + itos(record_index), record, true);
	record_index++;
	return _flush(false);
}

Error INIWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return error;
}

Error INIWriter::write_document(const Variant &p_value) {
	if (!name_path.is_empty()) {
		return write_record(p_value);
	}
	if (_prepare() != OK) {
		return error;
	}
	Dictionary record;
	if (!_to_record(p_value, record)) {
		return error;
	}
	INIText::emit_record(emitter, String(), record, false);
	record_index++;
	return _flush(false);
}

Error INIWriter::close_temp() {
	if (closed) {
		return error;
	}
	if (error == OK && has_old) {
		if (!block_seen) {
			_copy(true);
		}
		separator_pending = block_seen && record_index > 0;
		_copy(false);
	}
	closed = true;
	if (text_mode) {
		return error;
	}
	if (error == OK) {
		_flush(true);
	}
	old_file.close();
	if (error == OK && FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE);
	}
	file.unref();
	if (error != OK && !temp_path.is_empty()) {
		Ref<DirAccess> dir = DirAccess::create_for_path(temp_path);
		if (dir.is_valid() && FileAccess::exists(temp_path)) {
			dir->remove(temp_path);
		}
	}
	return error;
}

Error INIWriter::close() {
	if (closed || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE);
	}
	return error;
}

void INIWriter::_bind_methods() {
	ClassDB::bind_static_method("INIWriter", D_METHOD("open", "path", "options"), &INIWriter::open, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &INIWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &INIWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &INIWriter::close);
}

INIWriter::~INIWriter() {
	if (!closed && !text_mode) {
		error = ERR_UNCONFIGURED; // Not closed: the temp file goes, the old file stays.
		close();
	}
}
