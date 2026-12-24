/**************************************************************************/
/*  toml_writer.cpp                                                       */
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

#include "toml_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "scene/main/load_request_data.h"

Error TOMLWriter::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
	}
	return error;
}

void TOMLWriter::_begin(const Ref<TOMLOptions> &p_options, const String &p_path) {
	options = TOMLOptions::resolve(p_options);
	emitter.blank_line = options->is_blank_line();
	name = options->get_entry_name();
	name_set = !name.is_empty();
	if (!name_set) {
		name = p_path.get_file().get_basename();
		if (name.is_empty()) {
			name = "records";
		}
	}
	key = TOMLText::format_key(name);
}

Ref<TOMLWriter> TOMLWriter::open(const String &p_path, const Ref<TOMLOptions> &p_options) {
	if (DataRequests::is_writing(p_path)) {
		Ref<TOMLWriter> writer;
		writer.instantiate();
		writer->_fail(ERR_BUSY, vformat("\"%s\" is being saved in the background.", p_path));
		return writer;
	}
	return open_for_request(p_path, p_options);
}

Ref<TOMLWriter> TOMLWriter::open_for_request(const String &p_path, const Ref<TOMLOptions> &p_options) {
	Ref<TOMLWriter> writer;
	writer.instantiate();
	writer->path = p_path;
	writer->_begin(p_options, p_path);
	if (writer->name_set && FileAccess::exists(p_path)) {
		Dictionary tree;
		String message;
		int line = 0;
		int column = 0;
		writer->old_text = FileAccess::get_file_as_string(p_path);
		if (TOMLText::parse(writer->old_text, tree, message, line, column) != OK) {
			writer->_fail(ERR_INVALID_DATA, vformat("The old file \"%s\" is not valid TOML (line %d): %s", p_path, line, message));
			return writer;
		}
		writer->has_old = true;
	}
	writer->temp_path = p_path + ".tmp";
	Error err = OK;
	writer->file = FileAccess::open(writer->temp_path, FileAccess::WRITE, &err);
	if (err != OK) {
		writer->file.unref();
		writer->_fail(err == ERR_FILE_NOT_FOUND || err == ERR_FILE_BAD_PATH ? ERR_FILE_CANT_WRITE : err, vformat("Cannot write \"%s\".", p_path));
	}
	return writer;
}

Ref<TOMLWriter> TOMLWriter::open_text(const Ref<TOMLOptions> &p_options) {
	Ref<TOMLWriter> writer;
	writer.instantiate();
	writer->text_mode = true;
	writer->_begin(p_options, String());
	return writer;
}

Error TOMLWriter::_flush(bool p_force) {
	// With an old file the text stays in memory until close() composes it with the other entries.
	if (text_mode || file.is_null() || (has_old && !p_force)) {
		return error;
	}
	if (emitter.text.length() < TOMLText::CHUNK_SIZE && !p_force) {
		return error;
	}
	if (!emitter.text.is_empty()) {
		const CharString utf8 = emitter.text.utf8();
		file->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
		written += utf8.length();
		emitter.text = String();
		if (file->get_error() != OK) {
			return _fail(ERR_FILE_CANT_WRITE, "Cannot write the file.");
		}
	}
	return error;
}

bool TOMLWriter::_to_record(const Variant &p_value, Dictionary &r_record) {
	switch (p_value.get_type()) {
		case Variant::DICTIONARY:
			r_record = p_value;
			return true;
		case Variant::OBJECT: {
			const Ref<DataResult> result = DataMapper::get_singleton()->try_to_values(p_value, options->get_mapping());
			if (!result->is_ok()) {
				_fail(result->get_error(), result->get_error_message());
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

Error TOMLWriter::write_record(const Variant &p_record) {
	ERR_FAIL_COND_V(!text_mode && file.is_null() && error == OK, ERR_UNCONFIGURED);
	if (error != OK) {
		return error;
	}
	if (closed || document_written) {
		return _fail(ERR_UNCONFIGURED, "The writer is closed or holds a single record.");
	}
	Dictionary record;
	if (!_to_record(p_record, record)) {
		return error;
	}
	if (!emitter.write_list_record(key, name + "[" + itos(record_index) + "]", record)) {
		return _fail(ERR_INVALID_DATA, emitter.error);
	}
	record_index++;
	return _flush(false);
}

Error TOMLWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return error;
}

Error TOMLWriter::write_document(const Variant &p_value) {
	ERR_FAIL_COND_V(!text_mode && file.is_null() && error == OK, ERR_UNCONFIGURED);
	if (error != OK) {
		return error;
	}
	if (closed || document_written || record_index > 0) {
		return _fail(ERR_UNCONFIGURED, "The writer is closed or holds a list.");
	}
	Dictionary record;
	if (!_to_record(p_value, record)) {
		return error;
	}
	if (!emitter.write_table(name_set ? key : String(), record)) {
		return _fail(ERR_INVALID_DATA, emitter.error);
	}
	document_written = true;
	return _flush(false);
}

// The old file with the entry of the name replaced by the new text.
String TOMLWriter::_compose() {
	const bool empty_list = record_index == 0 && !document_written;
	String block = emitter.text;
	if (empty_list) {
		if (!name_set) {
			return String();
		}
		block = key + " = []\n";
	}
	if (!has_old) {
		return block;
	}
	LocalVector<TOMLText::Statement> statements;
	TOMLText::split_statements(old_text, statements);
	String before;
	String after;
	String *current = &before;
	String pending;
	bool placed = false;
	bool header_seen = false;
	bool in_block = false;
	for (const TOMLText::Statement &statement : statements) {
		if (statement.kind == TOMLText::Statement::OTHER) {
			pending += statement.text;
			continue;
		}
		if (statement.kind == TOMLText::Statement::HEADER) {
			header_seen = true;
			if (statement.first == name) {
				if (!in_block) {
					*current += pending; // The comment lines directly above the entry stay.
				}
				pending = String();
				in_block = true;
				if (!placed && !empty_list) {
					placed = true;
					current = &after;
				}
				continue;
			}
			*current += pending;
			pending = String();
			in_block = false;
			if (!placed && empty_list) {
				placed = true;
				current = &after;
			}
			*current += statement.text;
			continue;
		}
		if (header_seen && in_block) {
			pending = String();
			continue; // A value of the replaced entry.
		}
		*current += pending;
		pending = String();
		if (!header_seen && statement.first == name) {
			continue; // The entry as a top key: the new text goes to the end or to the first header.
		}
		*current += statement.text;
	}
	if (!in_block) {
		*current += pending;
	}
	String result = before;
	if (!result.is_empty() && !empty_list && options->is_blank_line() && !result.ends_with("\n\n")) {
		result += "\n";
	}
	result += block;
	if (!after.is_empty() && options->is_blank_line() && !block.ends_with("\n\n") && !after.begins_with("\n")) {
		result += "\n";
	}
	return result + after;
}

Error TOMLWriter::close_temp() {
	if (closed) {
		return error;
	}
	closed = true;
	if (error == OK) {
		if (text_mode) {
			final_text = _compose();
			return error;
		}
		if (has_old) {
			emitter.text = _compose();
		} else if (record_index == 0 && !document_written) {
			emitter.text = _compose();
		}
		_flush(true);
	}
	if (text_mode) {
		return error;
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

Error TOMLWriter::close() {
	if (closed || close_temp() != OK || text_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", path));
	}
	return error;
}

void TOMLWriter::_bind_methods() {
	ClassDB::bind_static_method("TOMLWriter", D_METHOD("open", "path", "options"), &TOMLWriter::open, DEFVAL(Ref<TOMLOptions>()));
	ClassDB::bind_method(D_METHOD("write_record", "record"), &TOMLWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &TOMLWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &TOMLWriter::close);
}

TOMLWriter::~TOMLWriter() {
	if (!closed && !text_mode) {
		error = ERR_UNCONFIGURED; // Not closed: the temp file goes, the old file stays.
		close();
	}
}
