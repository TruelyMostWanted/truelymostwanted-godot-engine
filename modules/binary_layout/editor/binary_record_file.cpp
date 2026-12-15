/**************************************************************************/
/*  binary_record_file.cpp                                                */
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

#include "binary_record_file.h"

#include "../binary_record_codec.h"
#include "../binary_record_reader.h"
#include "../binary_record_writer.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "editor/data/editor_data_document.h"

// BinaryRecordFile

void BinaryRecordFile::_bind_methods() {
	// For the Tables dock, which reaches the module through ClassDB.
	ClassDB::bind_method(D_METHOD("get_file_size"), &BinaryRecordFile::get_file_size);
	ClassDB::bind_method(D_METHOD("set_layout", "layout", "path"), &BinaryRecordFile::set_layout, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_layout"), &BinaryRecordFile::get_layout);
	ClassDB::bind_method(D_METHOD("get_layout_path"), &BinaryRecordFile::get_layout_path);
	ClassDB::bind_method(D_METHOD("read_records"), &BinaryRecordFile::read_records);
	ClassDB::bind_method(D_METHOD("is_readable"), &BinaryRecordFile::is_readable);
	ClassDB::bind_method(D_METHOD("get_read_error"), &BinaryRecordFile::get_read_error);
	ClassDB::bind_method(D_METHOD("is_modified"), &BinaryRecordFile::is_modified);
	ClassDB::bind_method(D_METHOD("is_changed_on_disk"), &BinaryRecordFile::is_changed_on_disk);
	ClassDB::bind_method(D_METHOD("save_records"), &BinaryRecordFile::save_records_bind);
}

int64_t BinaryRecordFile::get_file_size() const {
	const String path = get_path();
	return path.is_empty() || !FileAccess::exists(path) ? 0 : int64_t(FileAccess::get_size(path));
}

void BinaryRecordFile::_stamp() {
	const String path = get_path();
	const bool exists = !path.is_empty() && FileAccess::exists(path);
	read_time = exists ? FileAccess::get_modified_time(path) : 0;
	read_size = exists ? int64_t(FileAccess::get_size(path)) : -1;
}

bool BinaryRecordFile::is_changed_on_disk() const {
	const String path = get_path();
	if (!read || path.is_empty()) {
		return false;
	}
	const bool exists = FileAccess::exists(path);
	return (exists ? int64_t(FileAccess::get_size(path)) : -1) != read_size || (exists ? FileAccess::get_modified_time(path) : 0) != read_time;
}

void BinaryRecordFile::set_layout(const Ref<BinaryLayout> &p_layout, const String &p_path) {
	layout = p_layout;
	layout_path = p_layout.is_valid() ? p_path : String();
	read = false;
	read_error = String();
	records.clear();
	saved_records.clear();
	emit_changed();
}

Error BinaryRecordFile::read_records() {
	read = false;
	read_error = String();
	records.clear();
	saved_records.clear();
	if (layout.is_null()) {
		return ERR_UNCONFIGURED;
	}
	_stamp();
	const Ref<BinaryRecordReader> reader = BinaryRecordReader::open(get_path(), layout);
	Ref<DataResult> result = reader.is_valid() ? reader->get_result() : Ref<DataResult>();
	if (reader.is_null() || !reader->is_open() || (result.is_valid() && !result->is_ok())) {
		read_error = result.is_valid() ? result->get_error_message() : String("The file cannot be read with this layout.");
		return ERR_FILE_CORRUPT;
	}
	const int64_t count = reader->get_record_count();
	ERR_FAIL_COND_V(count > INT32_MAX, ERR_OUT_OF_MEMORY);
	const Array read_records = reader->read_records(int(count));
	result = reader->get_result();
	if (result.is_valid() && !result->is_ok()) {
		read_error = result->get_error_message();
		return ERR_FILE_CORRUPT;
	}
	records = read_records;
	saved_records = records.duplicate(true);
	read = true;
	return OK;
}

bool BinaryRecordFile::is_readable() {
	if (!read && read_error.is_empty() && layout.is_valid()) {
		read_records();
	}
	return read;
}

const Array &BinaryRecordFile::get_records() {
	is_readable();
	return records;
}

Error BinaryRecordFile::set_records(const Array &p_records, String &r_message) {
	ERR_FAIL_COND_V(!is_readable(), ERR_UNCONFIGURED);
	BinaryRecordPlan plan;
	if (plan.make(layout, r_message) != OK) {
		return ERR_INVALID_DATA;
	}
	LocalVector<uint8_t> bytes;
	for (int i = 0; i < p_records.size(); i++) {
		const Dictionary record = p_records[i];
		for (const Variant &key : record.get_key_list()) {
			const int index = plan.find(String(key));
			if (index < 0) {
				r_message = vformat("The layout has no field %s.", String(key));
				return ERR_INVALID_DATA;
			}
			const BinaryLayout::Field &field = plan.fields[index];
			bytes.resize(field.size);
			memset(bytes.ptr(), 0, bytes.size());
			String reason;
			if (BinaryRecordCodec::encode_field(field, record[key], plan.truncate, bytes.ptr(), reason) != OK) {
				r_message = vformat("Row %d: %s", i + 1, reason);
				return ERR_INVALID_DATA;
			}
		}
	}
	records = p_records.duplicate(true);
	emit_changed();
	return OK;
}

Error BinaryRecordFile::save_records(String &r_message) {
	if (!is_readable()) {
		r_message = layout.is_null() ? String("The file has no BinaryLayout.") : read_error;
		return ERR_UNCONFIGURED;
	}
	if (is_changed_on_disk()) {
		r_message = "The file changed on disk since it was read; saving would overwrite that change. Undo the edits to read it again.";
		return ERR_FILE_CANT_WRITE;
	}
	const Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open(get_path(), layout);
	Error err = writer.is_valid() ? writer->write_records(records) : ERR_CANT_CREATE;
	if (writer.is_valid()) {
		const Error closed = writer->close(); // Renames the temp file on success, deletes it after an error.
		err = err == OK ? closed : err;
		const Ref<DataResult> result = writer->get_result();
		r_message = result.is_valid() ? result->get_error_message() : String();
	}
	if (err != OK) {
		return err;
	}
	saved_records = records.duplicate(true);
	_stamp();
	emit_changed();
	return OK;
}

String BinaryRecordFile::save_records_bind() {
	String message;
	const Error err = save_records(message);
	return err == OK ? String() : (message.is_empty() ? String(error_names[err]) : message);
}

// ResourceFormatLoaderBinaryRecordFile

Ref<Resource> ResourceFormatLoaderBinaryRecordFile::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = FileAccess::exists(p_path) ? OK : ERR_FILE_NOT_FOUND;
	}
	if (!FileAccess::exists(p_path)) {
		return Ref<Resource>();
	}
	if (!FileAccess::exists(BinaryRecordFile::get_default_layout_path(p_path))) {
		if (r_error) {
			*r_error = ERR_FILE_UNRECOGNIZED; // No layout file next to it: an ordinary file.
		}
		return Ref<Resource>();
	}
	// Nothing is read here: the records are read with the layout when the table asks.
	Ref<BinaryRecordFile> file;
	file.instantiate();
	file->set_path_cache(p_original_path.is_empty() ? p_path : p_original_path);
	const String layout_path = BinaryRecordFile::get_default_layout_path(file->get_path());
	if (ResourceLoader::exists(layout_path, "BinaryLayout")) {
		const Ref<BinaryLayout> layout = ResourceLoader::load(layout_path, "BinaryLayout");
		if (layout.is_valid()) {
			file->set_layout(layout, layout_path);
		}
	}
	return file;
}

void ResourceFormatLoaderBinaryRecordFile::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("bin");
}

bool ResourceFormatLoaderBinaryRecordFile::handles_type(const String &p_type) const {
	return p_type == "BinaryRecordFile";
}

String ResourceFormatLoaderBinaryRecordFile::get_resource_type(const String &p_path) const {
	return recognize_path(p_path) ? "BinaryRecordFile" : String();
}

bool ResourceFormatLoaderBinaryRecordFile::recognize_path(const String &p_path, const String &p_for_type) const {
	return ResourceFormatLoader::recognize_path(p_path, p_for_type) && FileAccess::exists(BinaryRecordFile::get_default_layout_path(p_path));
}

// BinaryRecordTable

Variant::Type BinaryRecordTable::get_kind_type(BinaryLayout::FieldKind p_kind) {
	switch (p_kind) {
		case BinaryLayout::FIELD_FLOAT32:
		case BinaryLayout::FIELD_FLOAT64:
			return Variant::FLOAT;
		case BinaryLayout::FIELD_BOOL:
		case BinaryLayout::FIELD_OBJECT: // Its presence: true or empty.
			return Variant::BOOL;
		case BinaryLayout::FIELD_TEXT:
			return Variant::STRING;
		case BinaryLayout::FIELD_VECTOR2:
			return Variant::VECTOR2;
		case BinaryLayout::FIELD_VECTOR3:
			return Variant::VECTOR3;
		case BinaryLayout::FIELD_COLOR:
			return Variant::COLOR;
		default:
			return Variant::INT;
	}
}

void BinaryRecordTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	BinaryRecordFile *file = Object::cast_to<BinaryRecordFile>(p_resource.ptr());
	if (!file || file->get_file_size() > EditorDataDocument::get_max_file_size() || !file->is_readable()) {
		return; // Too large to read here, no layout, or one that does not read the file: the dock says why.
	}
	Location found;
	found.kind = SNAME("binary");
	found.name = file->get_path().get_file().get_basename();
	found.row_count = file->get_records().size();
	r_locations.push_back(found);
}

void BinaryRecordTable::_load() {
	BinaryRecordFile *file = Object::cast_to<BinaryRecordFile>(resource.ptr());
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	BinaryRecordPlan plan;
	String message;
	if (file && file->is_readable() && plan.make(file->get_layout(), message) == OK) {
		for (uint32_t i = 0; i < plan.fields.size(); i++) {
			names.push_back(plan.names[i]);
			types.push_back(get_kind_type(BinaryLayout::FieldKind(plan.fields[i].kind)));
		}
	}
	_fill(names, types, file ? file->get_records() : Array());
}

void BinaryRecordTable::_commit() {
	BinaryRecordFile *file = Object::cast_to<BinaryRecordFile>(resource.ptr());
	ERR_FAIL_NULL(file);
	Array rows;
	for (int row = 0; row < table->get_row_count(); row++) {
		Dictionary record;
		for (int column = 0; column < table->get_column_count(); column++) {
			if (table->has_cell(row, column)) {
				record[table->get_column_name(column)] = table->get_cell(row, column);
			}
		}
		rows.push_back(record);
	}
	writing = true;
	const Error err = file->set_records(rows, last_error_message);
	writing = false;
	if (err != OK) {
		last_error = err; // The table shows the records again: the refused value goes back.
		reload_after_commit = true;
	} else {
		last_error_message = String();
	}
}
