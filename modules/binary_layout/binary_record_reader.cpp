/**************************************************************************/
/*  binary_record_reader.cpp                                              */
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

#include "binary_record_reader.h"

#include "core/io/file_access_memory.h"
#include "core/object/class_db.h"

void BinaryRecordReader::_fail(Error p_error, const String &p_message, int64_t p_record, int p_column) {
	if (error == OK) {
		error = p_error;
		message = p_message;
		error_line = int(MIN(p_record, int64_t(INT32_MAX)));
		error_column = p_column;
	}
}

void BinaryRecordReader::_start(const Ref<FileAccess> &p_file, const Ref<BinaryLayout> &p_layout) {
	String reason;
	const Error layout_error = plan.make(p_layout, reason);
	if (layout_error != OK) {
		_fail(layout_error, reason, 0, 0);
		return;
	}
	const uint64_t length = p_file->get_length();
	if (length % plan.record_size != 0) {
		_fail(ERR_FILE_CORRUPT, vformat("The file has %d bytes; a record has %d bytes, so %d bytes are left over (a file of another layout?).", int64_t(length), int64_t(plan.record_size), int64_t(length % plan.record_size)), 0, 0);
		return;
	}
	file = p_file;
	record_count = int64_t(length / plan.record_size);
	opened = true;
}

Ref<BinaryRecordReader> BinaryRecordReader::open(const String &p_path, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordReader> reader;
	reader.instantiate();
	Error open_error = OK;
	Ref<FileAccess> opened_file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (opened_file.is_null()) {
		reader->_fail(open_error == OK ? ERR_FILE_CANT_OPEN : open_error, vformat("Cannot open \"%s\".", p_path), 0, 0);
		return reader;
	}
	reader->_start(opened_file, p_layout);
	return reader;
}

Ref<BinaryRecordReader> BinaryRecordReader::open_bytes(const PackedByteArray &p_bytes, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordReader> reader;
	reader.instantiate();
	reader->backing = p_bytes;
	Ref<FileAccessMemory> memory;
	memory.instantiate();
	// A memory file without data is an error for FileAccessMemory: no bytes need an address too.
	static const uint8_t no_bytes = 0;
	memory->open_custom(reader->backing.is_empty() ? &no_bytes : reader->backing.ptr(), reader->backing.size());
	reader->_start(memory, p_layout);
	return reader;
}

// Reads whole blocks, from the start of the block of `p_record`. In record order a block is one record.
bool BinaryRecordReader::_fill(int64_t p_record) {
	const int64_t first = plan.get_block(p_record, record_count).first;
	const int64_t per_chunk = MAX(plan.block_records, CHUNK_SIZE / int64_t(plan.record_size) / plan.block_records * plan.block_records);
	const int64_t count = MIN(per_chunk, record_count - first);
	const uint64_t bytes = uint64_t(count) * plan.record_size;
	chunk.resize(bytes);
	file->seek(uint64_t(first) * plan.record_size);
	if (file->get_buffer(chunk.ptr(), bytes) != bytes) {
		chunk_count = 0;
		_fail(ERR_FILE_CORRUPT, "The file ends inside a record (it changed while it was read).", p_record + 1, 0);
		return false;
	}
	chunk_first = first;
	chunk_count = count;
	return true;
}

Error BinaryRecordReader::seek_record(int64_t p_index) {
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The BinaryRecordReader is not open.");
	if (p_index < 0 || p_index > record_count) {
		return ERR_PARAMETER_RANGE_ERROR;
	}
	record_index = p_index;
	return OK;
}

Variant BinaryRecordReader::read_record() {
	if (!opened || error != OK || record_index >= record_count) {
		return Variant();
	}
	if (record_index < chunk_first || record_index >= chunk_first + chunk_count) {
		if (!_fill(record_index)) {
			return Variant();
		}
	}
	const BinaryRecordPlan::Block block = plan.get_block(record_index, record_count);
	const uint64_t chunk_start = uint64_t(chunk_first) * plan.record_size;
	Dictionary record;
	LocalVector<uint8_t> present; // Per OBJECT field: whether the object is there.
	present.resize(plan.fields.size());
	for (uint32_t i = 0; i < plan.fields.size(); i++) {
		const BinaryLayout::Field &field = plan.fields[i];
		present[i] = 0;
		const int owner = plan.owner[i];
		if (owner >= 0 && !present[owner]) {
			continue; // The fields of an absent object are left out and not checked.
		}
		Variant value;
		String reason;
		const Error err = BinaryRecordCodec::decode_field(field, chunk.ptr() + (plan.get_place(field, record_index, block) - chunk_start), value, reason);
		if (err != OK) {
			_fail(err, reason, record_index + 1, int(field.offset) + 1);
			return Variant();
		}
		if (field.kind == BinaryLayout::FIELD_OBJECT) {
			present[i] = value.get_type() != Variant::NIL;
		}
		record[plan.names[i]] = value;
	}
	record_index++;
	return record;
}

Array BinaryRecordReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		const Variant record = read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool BinaryRecordReader::is_eof() const {
	return !opened || error != OK || record_index >= record_count;
}

Ref<DataResult> BinaryRecordReader::get_result() const {
	return DataResult::create(Variant(), error, message, error_line, error_column);
}

void BinaryRecordReader::close() {
	file.unref();
	chunk.reset();
	chunk_count = 0;
	opened = false;
}

void BinaryRecordReader::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordReader", D_METHOD("open", "path", "layout"), &BinaryRecordReader::open);
	ClassDB::bind_method(D_METHOD("is_open"), &BinaryRecordReader::is_open);
	ClassDB::bind_method(D_METHOD("get_record_count"), &BinaryRecordReader::get_record_count);
	ClassDB::bind_method(D_METHOD("seek_record", "index"), &BinaryRecordReader::seek_record);
	ClassDB::bind_method(D_METHOD("get_record_index"), &BinaryRecordReader::get_record_index);
	ClassDB::bind_method(D_METHOD("read_record"), &BinaryRecordReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &BinaryRecordReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &BinaryRecordReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_result"), &BinaryRecordReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &BinaryRecordReader::close);
}
