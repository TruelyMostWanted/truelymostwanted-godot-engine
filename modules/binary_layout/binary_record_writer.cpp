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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"
#include "scene/main/load_request_data.h"

// The files background saves write now, with the number of saves (two may write the same file).
static Mutex saving_mutex;
static HashMap<String, int> saving_files;

// `user://` and the full path are the same file.
static String _saving_key(const String &p_path) {
	return ProjectSettings::get_singleton()->globalize_path(p_path).simplify_path();
}

void BinaryRecordWriter::begin_background_save(const String &p_path) {
	const String key = _saving_key(p_path);
	MutexLock lock(saving_mutex);
	saving_files[key]++;
}

void BinaryRecordWriter::end_background_save(const String &p_path) {
	const String key = _saving_key(p_path);
	MutexLock lock(saving_mutex);
	int *count = saving_files.getptr(key);
	if (count && --(*count) <= 0) {
		saving_files.erase(key);
	}
}

static bool _is_saving(const String &p_path) {
	const String key = _saving_key(p_path);
	MutexLock lock(saving_mutex);
	return saving_files.has(key);
}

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
	if (DataRequests::is_writing(p_path)) {
		Ref<BinaryRecordWriter> writer;
		writer.instantiate();
		writer->_fail(ERR_BUSY, vformat("\"%s\" is being saved in the background.", p_path));
		return writer;
	}
	return open_for_request(p_path, p_layout);
}

Ref<BinaryRecordWriter> BinaryRecordWriter::open_for_request(const String &p_path, const Ref<BinaryLayout> &p_layout) {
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

Ref<BinaryRecordWriter> BinaryRecordWriter::open_existing(const String &p_path, const Ref<BinaryLayout> &p_layout) {
	Ref<BinaryRecordWriter> writer;
	writer.instantiate();
	writer->overwrite_mode = true;
	writer->path = p_path;
	writer->existing_error = writer->_open_existing(p_layout);
	return writer;
}

Error BinaryRecordWriter::_open_existing(const Ref<BinaryLayout> &p_layout) {
	if (_begin(p_layout) != OK) {
		return error;
	}
	if (_is_saving(path) || DataRequests::is_writing(path)) {
		_fail(ERR_BUSY, vformat("A background save still writes \"%s\".", path));
		return error;
	}
	file = FileAccess::open(path, FileAccess::READ_WRITE);
	if (file.is_null()) {
		// The platforms give different codes for a read-only file, and a file in the PCK is never opened for writing.
		if (FileAccess::exists(path)) {
			_fail(ERR_FILE_CANT_WRITE, vformat("Cannot open \"%s\" for writing, it is read-only.", path));
		} else {
			_fail(ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", path));
		}
		return error;
	}
	const uint64_t length = file->get_length();
	if (length % plan.record_size != 0) {
		file.unref();
		_fail(ERR_FILE_CORRUPT, vformat("The file has %d bytes, records of %d bytes do not fit", int64_t(length), int64_t(plan.record_size)));
		return error;
	}
	record_count = int64_t(length / plan.record_size);
	opened = true;
	return OK;
}

// Keeps the last error for get_result() and prints it. The writer goes on.
Error BinaryRecordWriter::_refuse_value(Error p_error, const String &p_message) {
	error = p_error;
	message = vformat("Overwriting in \"%s\": %s", path, p_message);
	ERR_PRINT(message);
	return p_error;
}

Error BinaryRecordWriter::overwrite_value(int64_t p_index, const String &p_field, const Variant &p_value) {
	// The state of a writer from open() stays: its close() still puts the file in place.
	ERR_FAIL_COND_V_MSG(!overwrite_mode, ERR_UNAVAILABLE, "BinaryRecordWriter.overwrite_value() needs a writer from open_existing().");
	if (existing_error != OK) {
		return existing_error;
	}
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The BinaryRecordWriter is not open.");
	if (p_index < 0 || p_index >= record_count) {
		return _refuse_value(ERR_PARAMETER_RANGE_ERROR, vformat("the record %d is outside the file, it has %d records. Nothing was written.", p_index, record_count));
	}
	const int field_index = plan.find(p_field);
	if (field_index < 0) {
		return _refuse_value(ERR_DOES_NOT_EXIST, vformat("the layout has no field \"%s\". Nothing was written.", p_field));
	}
	const BinaryLayout::Field &field = plan.fields[field_index];
	const String label = vformat("\"%s\" in record %d: ", plan.names[field_index], p_index);
	if (field.kind == BinaryLayout::FIELD_OBJECT) {
		return _refuse_value(ERR_INVALID_PARAMETER, label + "the presence of an object cannot be overwritten, its fields would have to change too. Nothing was written.");
	}
	if (p_value.get_type() == Variant::NIL) {
		return _refuse_value(ERR_INVALID_DATA, label + "the value is null. Nothing was written.");
	}
	const BinaryRecordPlan::Block record_block = plan.get_block(p_index, record_count);
	for (int owner = plan.owner[field_index]; owner >= 0; owner = plan.owner[owner]) {
		file->seek(plan.get_place(plan.fields[owner], p_index, record_block));
		if (file->get_8() != 1) {
			return _refuse_value(ERR_INVALID_DATA, label + vformat("the object \"%s\" is not there. Nothing was written.", plan.names[owner]));
		}
	}
	if (field.kind == BinaryLayout::FIELD_TEXT && !plan.truncate && (p_value.is_string() || p_value.get_type() == Variant::NODE_PATH)) {
		const int length = String(p_value).utf8().length();
		if (length > int(field.size)) {
			return _refuse_value(ERR_INVALID_DATA, label + vformat("the text has %d bytes, the field has %d. Nothing was written.", length, int(field.size)));
		}
	}
	memset(record_bytes.ptr(), 0, field.size); // The rest of a shorter text is zero bytes.
	String reason;
	const Error err = BinaryRecordCodec::encode_field(field, p_value, plan.truncate, record_bytes.ptr(), reason);
	if (err != OK) {
		return _refuse_value(err, label + reason + " Nothing was written.");
	}
	file->seek(plan.get_place(field, p_index, record_block));
	bool stored = file->store_buffer(record_bytes.ptr(), field.size);
	file->flush();
	// A few bytes reach the disk only in flush(), which returns nothing: storing no bytes reads the error flag of the file again.
	stored = file->store_buffer(record_bytes.ptr(), 0) && stored;
	if (!stored || file->get_error() != OK) {
		disk_error = ERR_FILE_CANT_WRITE;
		return _refuse_value(disk_error, label + "the value cannot be written to the disk.");
	}
	return OK;
}

void BinaryRecordWriter::_flush() {
	if (memory_mode || file.is_null() || pending.is_empty()) {
		return;
	}
	if (!file->store_buffer(pending.ptr(), pending.size())) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}
	written += pending.size();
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
	ERR_FAIL_COND_V_MSG(overwrite_mode, ERR_UNAVAILABLE, "A BinaryRecordWriter from open_existing() cannot add records.");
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
	ERR_FAIL_COND_V_MSG(overwrite_mode, ERR_UNAVAILABLE, "A BinaryRecordWriter from open_existing() cannot add records.");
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

Error BinaryRecordWriter::close_temp() {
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
	if (FileAccess::close_temp(file, temp_path, written) != OK) {
		_fail(ERR_FILE_CANT_WRITE, vformat("Cannot write \"%s\".", temp_path));
	}
	return error;
}

Error BinaryRecordWriter::close() {
	if (overwrite_mode) {
		opened = false;
		file.unref(); // Every value is on the disk already.
		return existing_error != OK ? existing_error : disk_error;
	}
	if (!opened || close_temp() != OK || memory_mode) {
		return error;
	}
	if (FileAccess::replace_with_temp(temp_path, path) != OK) {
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
	if (opened && !memory_mode && !overwrite_mode) {
		_discard();
	}
}

void BinaryRecordWriter::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordWriter", D_METHOD("open", "path", "layout"), &BinaryRecordWriter::open);
	ClassDB::bind_static_method("BinaryRecordWriter", D_METHOD("open_existing", "path", "layout"), &BinaryRecordWriter::open_existing);
	ClassDB::bind_method(D_METHOD("is_open"), &BinaryRecordWriter::is_open);
	ClassDB::bind_method(D_METHOD("write_record", "record"), &BinaryRecordWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &BinaryRecordWriter::write_records);
	ClassDB::bind_method(D_METHOD("overwrite_value", "index", "field", "value"), &BinaryRecordWriter::overwrite_value);
	ClassDB::bind_method(D_METHOD("close"), &BinaryRecordWriter::close);
	ClassDB::bind_method(D_METHOD("get_result"), &BinaryRecordWriter::get_result);
}
