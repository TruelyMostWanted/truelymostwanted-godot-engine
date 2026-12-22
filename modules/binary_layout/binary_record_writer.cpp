/**************************************************************************/
/*  binary_record_writer.cpp                                              */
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

#include "binary_record_writer.h"

#include "core/io/dir_access.h"
#include "core/object/class_db.h"

void BinaryRecordWriter::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		message = p_message;
	}
}

Error BinaryRecordWriter::_begin(const Ref<BinaryLayout> &p_layout) {
	String reason;
	const Error err = plan.make(p_layout, reason);
	if (err != OK) {
		_fail(err, reason);
		return err;
	}
	record_bytes.resize(plan.record_size);
	missing_count.resize(plan.fields.size());
	missing_first.resize(plan.fields.size());
	for (uint32_t i = 0; i < plan.fields.size(); i++) {
		missing_count[i] = 0;
		missing_first[i] = 0;
	}
	return OK;
}

Ref<BinaryRecordWriter> BinaryRecordWriter::open(const String &p_path, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordWriter> writer;
	writer.instantiate();
	writer->path = p_path;
	if (writer->_begin(p_layout) != OK) {
		return writer;
	}
	writer->temp_path = p_path + ".tmp";
	Error open_error = OK;
	writer->file = FileAccess::open(writer->temp_path, FileAccess::WRITE, &open_error);
	if (writer->file.is_null()) {
		writer->_fail(open_error == OK ? ERR_FILE_CANT_WRITE : open_error, vformat("Cannot open \"%s\" for writing.", writer->temp_path));
		return writer;
	}
	writer->opened = true;
	return writer;
}

Ref<BinaryRecordWriter> BinaryRecordWriter::open_bytes(const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordWriter> writer;
	writer.instantiate();
	writer->memory_mode = true;
	if (writer->_begin(p_layout) != OK) {
		return writer;
	}
	writer->opened = true;
	return writer;
}

void BinaryRecordWriter::_flush() {
	if (memory_mode || file.is_null() || pending.is_empty()) {
		return;
	}
	if (!file->store_buffer(pending.ptr(), pending.size())) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}
	pending.clear();
}

// Appends the collected records field by field. The block is not copied as a whole: `pending` goes to the file in between.
void BinaryRecordWriter::_write_block() {
	const uint32_t stride = record_bytes.size();
	for (const BinaryLayout::Field &field : plan.fields) {
		for (uint32_t at = field.offset; at < block.size(); at += stride) {
			const uint32_t old_size = pending.size();
			pending.resize(old_size + field.size);
			memcpy(pending.ptr() + old_size, block.ptr() + at, field.size);
			if (!memory_mode && pending.size() >= BUFFER_SIZE) {
				_flush();
				if (error != OK) {
					return;
				}
			}
		}
	}
	block.clear();
}

Error BinaryRecordWriter::write_record(const Variant &p_record) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The BinaryRecordWriter is not open.");
	if (p_record.get_type() != Variant::DICTIONARY) {
		_fail(ERR_INVALID_PARAMETER, "A record is a Dictionary of field name to value.");
		return error;
	}
	const Dictionary record = p_record;
	const int64_t number = record_count + 1;
	LocalVector<const Variant *> values;
	values.resize(plan.fields.size());
	for (uint32_t i = 0; i < values.size(); i++) {
		values[i] = nullptr;
	}
	for (const Variant &key : record.get_key_list()) {
		const int index = plan.find(String(key));
		if (index < 0) {
			if (unknown_count++ == 0) {
				unknown_first_key = String(key);
				unknown_first_record = number;
			}
			continue;
		}
		values[index] = record.getptr(key);
	}
	memset(record_bytes.ptr(), 0, record_bytes.size());
	LocalVector<uint8_t> present; // Per OBJECT field: whether the object is there.
	present.resize(plan.fields.size());
	for (uint32_t i = 0; i < plan.fields.size(); i++) {
		const BinaryLayout::Field &field = plan.fields[i];
		present[i] = 0;
		const int owner = plan.owner[i];
		if (owner >= 0 && !present[owner]) {
			continue; // The fields of an absent object are zero bytes.
		}
		if (values[i] == nullptr) {
			if (missing_count[i]++ == 0) {
				missing_first[i] = number;
			}
			continue;
		}
		String reason;
		const Error err = BinaryRecordCodec::encode_field(field, *values[i], plan.truncate, record_bytes.ptr() + field.offset, reason);
		if (err != OK) {
			_fail(err, vformat("Record %d: %s", number, reason));
			return error;
		}
		if (field.kind == BinaryLayout::FIELD_OBJECT) {
			present[i] = record_bytes[field.offset];
		}
	}
	record_count++;
	if (plan.block_records > 1) {
		const uint32_t block_size = uint32_t(plan.block_records * plan.record_size); // At most 64 MiB.
		const uint32_t used = block.size();
		const uint32_t needed = used + record_bytes.size();
		if (needed > block.get_capacity()) {
			// Grows with the records: a short file does not take the memory of a full block.
			block.reserve(MIN(block_size, MAX(needed, 2 * block.get_capacity())));
		}
		block.resize(needed);
		memcpy(block.ptr() + used, record_bytes.ptr(), record_bytes.size());
		if (needed == block_size) {
			_write_block();
		}
		return error;
	}
	const uint32_t old_size = pending.size();
	pending.resize(old_size + record_bytes.size());
	memcpy(pending.ptr() + old_size, record_bytes.ptr(), record_bytes.size());
	if (!memory_mode && pending.size() >= BUFFER_SIZE) {
		_flush();
	}
	return error;
}

Error BinaryRecordWriter::write_records(const Array &p_records) {
	for (int i = 0; i < p_records.size(); i++) {
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return error;
}

void BinaryRecordWriter::_discard() {
	if (file.is_valid()) {
		file.unref();
		DirAccess::remove_absolute(temp_path);
	}
}

Error BinaryRecordWriter::close() {
	if (!opened) {
		return error;
	}
	opened = false;
	if (error == OK) {
		_write_block(); // The last, shorter block; nothing in record order.
		_flush();
	}
	block.reset();
	if (memory_mode) {
		return error;
	}
	if (error != OK) {
		_discard();
		return error;
	}
	file->flush();
	const Error file_error = file->get_error();
	file.unref();
	if (file_error != OK && file_error != ERR_FILE_EOF) {
		DirAccess::remove_absolute(temp_path);
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
		return error;
	}
	Ref<DirAccess> dir = DirAccess::create_for_path(path);
	if (dir.is_null() || dir->rename(temp_path, path) != OK) {
		DirAccess::remove_absolute(temp_path);
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot rename \"%s\" to \"%s\".", temp_path, path));
	}
	return error;
}

PackedByteArray BinaryRecordWriter::get_bytes() const {
	PackedByteArray bytes;
	if (pending.size() > 0) {
		bytes.resize(pending.size());
		memcpy(bytes.ptrw(), pending.ptr(), pending.size());
	}
	return bytes;
}

Ref<DataResult> BinaryRecordWriter::get_result() const {
	PackedStringArray warnings;
	for (uint32_t i = 0; i < missing_count.size(); i++) {
		if (missing_count[i] > 0) {
			warnings.push_back(vformat("%d records have no value for the field \"%s\" (first: record %d); zero bytes were written.", missing_count[i], String(plan.fields[i].name), missing_first[i]));
		}
	}
	if (unknown_count > 0) {
		warnings.push_back(vformat("%d values have no field in the layout (first: \"%s\" in record %d); they were not written.", unknown_count, unknown_first_key, unknown_first_record));
	}
	return DataResult::create(Variant(), error, message, 0, 0, String(), warnings);
}

BinaryRecordWriter::~BinaryRecordWriter() {
	if (opened && !memory_mode) {
		_discard();
	}
}

void BinaryRecordWriter::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordWriter", D_METHOD("open", "path", "layout"), &BinaryRecordWriter::open);
	ClassDB::bind_method(D_METHOD("is_open"), &BinaryRecordWriter::is_open);
	ClassDB::bind_method(D_METHOD("write_record", "record"), &BinaryRecordWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &BinaryRecordWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &BinaryRecordWriter::close);
	ClassDB::bind_method(D_METHOD("get_result"), &BinaryRecordWriter::get_result);
}
