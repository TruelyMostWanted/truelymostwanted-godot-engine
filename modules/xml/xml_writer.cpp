/**************************************************************************/
/*  xml_writer.cpp                                                        */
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

#include "xml_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

Error XMLWriter::_fail(Error p_error, const String &p_message, const String &p_variable) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_variable = p_variable;
	}
	return error;
}

// The name of the top element: `name`, else the file name when it is an XML name, else `records`.
void XMLWriter::_begin(const Ref<XMLOptions> &p_options) {
	options = XMLOptions::resolve(p_options);
	emitter.indent = options->get_indent();
	emitter.record_name = options->get_record_name();
	top_name = options->get_entry_name();
	if (top_name.is_empty() && !path.is_empty()) {
		const String base = path.get_file().get_basename();
		if (XMLText::is_valid_name(base)) {
			top_name = base;
		}
	}
	if (top_name.is_empty()) {
		top_name = "records";
	}
}

Ref<XMLWriter> XMLWriter::open(const String &p_path, const Ref<XMLOptions> &p_options) {
	if (DataRequests::is_writing(p_path)) {
		Ref<XMLWriter> writer;
		writer.instantiate();
		writer->_fail(ERR_BUSY, DataRequests::get_busy_message(p_path));
		return writer;
	}
	return open_for_request(p_path, p_options);
}

Ref<XMLWriter> XMLWriter::open_for_request(const String &p_path, const Ref<XMLOptions> &p_options) {
	Ref<XMLWriter> writer;
	writer.instantiate();
	writer->path = p_path;
	writer->_begin(p_options);
	writer->temp_path = p_path + ".tmp";
	Error err = OK;
	writer->file = FileAccess::open(writer->temp_path, FileAccess::WRITE, &err);
	if (err != OK) {
		writer->file.unref();
		writer->_fail(err == ERR_FILE_NOT_FOUND || err == ERR_FILE_BAD_PATH ? ERR_FILE_CANT_WRITE : err, vformat("Cannot write \"%s\".", p_path));
	}
	return writer;
}

Ref<XMLWriter> XMLWriter::open_text(const Ref<XMLOptions> &p_options) {
	Ref<XMLWriter> writer;
	writer.instantiate();
	writer->text_mode = true;
	writer->_begin(p_options);
	return writer;
}

Error XMLWriter::_flush(bool p_force) {
	if (text_mode || file.is_null()) {
		return error;
	}
	if (emitter.text.length() < XMLText::CHUNK_SIZE && !p_force) {
		return error;
	}
	if (!emitter.text.is_empty()) {
		const CharString utf8 = emitter.text.utf8();
		file->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
		written += utf8.length();
		emitter.text = String();
		if (file->get_error() != OK) {
			return _fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
		}
	}
	return error;
}

Error XMLWriter::_check_emitter() {
	if (emitter.error != OK) {
		return _fail(emitter.error, emitter.error_message, emitter.error_variable);
	}
	return error;
}

bool XMLWriter::_to_record(const Variant &p_value, Variant &r_record) {
	if (p_value.get_type() != Variant::OBJECT) {
		r_record = p_value;
		return true;
	}
	bool needs_copy = false;
	const Ref<DataResult> result = DataMapper::get_singleton()->to_values_for_save(p_value, options->get_mapping(), needs_copy, true);
	if (!result->is_ok()) {
		_fail(result->get_error(), result->get_error_message(), result->get_error_variable());
		return false;
	}
	r_record = result->get_value();
	return true;
}

Error XMLWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V(!text_mode && file.is_null() && error == OK, ERR_UNCONFIGURED);
	if (error != OK) {
		return error;
	}
	if (closed || document_written) {
		return _fail(ERR_UNCONFIGURED, "The file is closed or holds one document.");
	}
	Variant record;
	if (!_to_record(p_record, record)) {
		return error;
	}
	if (!top_open) {
		emitter.emit_declaration();
		emitter.emit_open(top_name, 0);
		top_open = true;
	}
	emitter.new_line();
	emitter.emit_element(emitter.record_name, record, 1);
	record_count++;
	if (_check_emitter() != OK) {
		return error;
	}
	return _flush(false);
}

Error XMLWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return error;
}

Error XMLWriter::write_document(const Variant &p_value) {
	ERR_FAIL_COND_V(!text_mode && file.is_null() && error == OK, ERR_UNCONFIGURED);
	if (error != OK) {
		return error;
	}
	if (closed || top_open || document_written) {
		return _fail(ERR_UNCONFIGURED, "The file is closed or already has content.");
	}
	Variant record;
	if (!_to_record(p_value, record)) {
		return error;
	}
	emitter.emit_declaration();
	emitter.emit_element(top_name, record, 0);
	document_written = true;
	if (_check_emitter() != OK) {
		return error;
	}
	return _flush(false);
}

Error XMLWriter::close_temp() {
	if (closed) {
		return error;
	}
	if (error == OK) {
		if (document_written) {
			// Complete.
		} else if (top_open) {
			emitter.new_line();
			emitter.emit_close(top_name, 0);
		} else {
			emitter.emit_declaration();
			emitter.emit_empty(top_name, 0);
		}
		emitter.text += "\n";
	}
	closed = true;
	if (text_mode) {
		return error;
	}
	if (error == OK) {
		_flush(true);
	}
	if (error == OK && FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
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

Error XMLWriter::close() {
	if (closed || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
	}
	return error;
}

void XMLWriter::_bind_methods() {
	ClassDB::bind_static_method("XMLWriter", D_METHOD("open", "path", "options"), &XMLWriter::open, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &XMLWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &XMLWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &XMLWriter::close);
}

XMLWriter::~XMLWriter() {
	if (!closed && !text_mode) {
		error = ERR_UNCONFIGURED; // Not closed: the temp file goes, the old file stays.
		close();
	}
}
