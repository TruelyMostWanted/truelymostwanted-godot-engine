/**************************************************************************/
/*  parquet_writer.cpp                                                    */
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

#include "parquet_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"

static constexpr const char *PARQUET_LAYOUT_HINT = "Name all columns in ParquetOptions.layout.";
static constexpr uint32_t MAX_MEMORY_FILE_SIZE = 0x7fffffff;
static constexpr uint32_t MAX_KNOWN_ENUM_VALUES = 1024;

// Keeps the first error. The temp file is gone at once, the old file stays.
Error ParquetWriter::_fail(Error p_error, const String &p_message, const String &p_column) {
	if (error == OK) {
		error = p_error;
		message = memory_mode ? vformat("Writing Parquet: %s", p_message) : vformat("Writing \"%s\": %s", path, p_message);
		error_column = p_column;
		opened = false;
		_discard();
		if (!silent) {
			ERR_PRINT(message);
		}
	}
	return error;
}

void ParquetWriter::_discard() {
	if (memory_mode || (file.is_null() && !has_end)) {
		return;
	}
	file.unref();
	has_end = false;
	DirAccess::remove_absolute(temp_path);
}

Error ParquetWriter::_add_column(const String &p_name, Variant::Type p_type, bool p_is_fixed) {
	const CharString name = p_name.utf8();
	if (!ParquetFormat::is_valid_text(reinterpret_cast<const uint8_t *>(name.get_data()), uint64_t(name.length()))) {
		return _fail(ERR_INVALID_DATA, vformat("the name of the column %d is no valid text.", columns.size() + 1));
	}
	column_indices.insert(p_name, columns.size());
	Column column;
	column.name = p_name;
	column.is_fixed = p_is_fixed;
	column.values.reset(p_type, p_type == Variant::NIL ? 0 : group_size);
	columns.push_back(std::move(column));
	record_values.push_back(Variant());
	return OK;
}

Error ParquetWriter::_add_layout(const Ref<DataLayout> &p_layout) {
	const TypedArray<DataLayoutColumn> layout_columns = p_layout->get_columns();
	for (int i = 0; i < layout_columns.size(); i++) {
		const Ref<DataLayoutColumn> layout_column = layout_columns[i];
		if (layout_column.is_null()) {
			continue;
		}
		const String name = layout_column->get_name();
		Variant::Type type = layout_column->get_value_type();
		switch (type) {
			case Variant::NIL: // The first group says the type.
			case Variant::BOOL:
			case Variant::INT:
			case Variant::FLOAT:
			case Variant::STRING:
			case Variant::PACKED_BYTE_ARRAY: {
			} break;
			case Variant::OBJECT:
			case Variant::DICTIONARY: {
				const DataLayoutColumn::ColumnKind kind = layout_column->get_kind();
				if (type == Variant::DICTIONARY || (kind != DataLayoutColumn::KIND_RESOURCE_PATH && kind != DataLayoutColumn::KIND_NODE_PATH)) {
					object_names.insert(name);
					continue;
				}
				type = Variant::STRING;
			} break;
			default: {
				type = Variant::STRING;
			} break;
		}
		if (column_indices.has(name)) {
			return _fail(ERR_DUPLICATE_SYMBOL, vformat("the layout has two columns \"%s\".", name), name);
		}
		const bool is_enum = type == Variant::INT && layout_column->get_kind() == DataLayoutColumn::KIND_ENUM && !layout_column->get_enum_names().is_empty();
		if (is_enum && enum_form == DataMapperOptions::ENUM_FORM_NAME) {
			type = Variant::STRING;
		}
		if (_add_column(name, type, type != Variant::NIL) != OK) {
			return error;
		}
		if (is_enum) {
			columns[columns.size() - 1].enum_info = layout_column->to_property_info();
		}
	}
	has_layout = !columns.is_empty() || !object_names.is_empty();
	return OK;
}

Ref<ParquetWriter> ParquetWriter::_open(const String &p_path, const Ref<ParquetOptions> &p_options, bool p_memory_mode, bool p_silent) {
	Ref<ParquetWriter> writer;
	writer.instantiate();
	writer->path = p_path;
	writer->memory_mode = p_memory_mode;
	writer->silent = p_silent;
	// Copied: a change of the options while the file is open has no effect.
	const Ref<ParquetOptions> options = ParquetOptions::resolve(p_options);
	writer->records_per_group = uint32_t(options->get_records_per_group());
	writer->footer.records_per_group = int32_t(writer->records_per_group);
	writer->compression = options->get_compression();
	writer->enum_form = options->get_mapping()->get_enum_form();
	const Ref<DataLayout> layout = options->get_layout();
	if (layout.is_valid() && writer->_add_layout(layout) != OK) {
		return writer;
	}
	if (!p_memory_mode) {
		writer->temp_path = p_path + ".tmp";
		Error open_error = OK;
		writer->file = FileAccess::open(writer->temp_path, FileAccess::WRITE, &open_error);
		if (writer->file.is_null()) {
			writer->_fail(open_error == OK ? ERR_FILE_CANT_WRITE : open_error, vformat("cannot open \"%s\" for writing.", writer->temp_path));
			return writer;
		}
	}
	for (const char letter : { 'P', 'A', 'R', '1' }) {
		writer->buffer.push_back(uint8_t(letter));
	}
	writer->opened = true;
	return writer;
}

Ref<ParquetWriter> ParquetWriter::open(const String &p_path, const Ref<ParquetOptions> &p_options) {
	return _open(p_path, p_options, false, false);
}

Ref<ParquetWriter> ParquetWriter::open_silent(const String &p_path, const Ref<ParquetOptions> &p_options) {
	return _open(p_path, p_options, false, true);
}

Ref<ParquetWriter> ParquetWriter::open_bytes(const Ref<ParquetOptions> &p_options) {
	return _open(String(), p_options, true, true);
}

// The value as one of the five types of a column, or null. False for a nested value, with the end of a sentence.
bool ParquetWriter::_to_plain(const Variant &p_value, Variant &r_plain, String &r_reason) {
	switch (p_value.get_type()) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::STRING:
		case Variant::PACKED_BYTE_ARRAY: {
			r_plain = p_value;
		} break;
		case Variant::OBJECT: {
			if (!p_value.is_null()) {
				r_reason = "is an object";
				return false;
			}
			r_plain = Variant();
		} break;
		case Variant::DICTIONARY: {
			r_reason = "is a Dictionary";
			return false;
		} break;
		case Variant::ARRAY: {
			const Array list = p_value;
			for (int i = 0; i < list.size(); i++) {
				const Variant::Type type = list[i].get_type();
				if (type == Variant::DICTIONARY || type == Variant::OBJECT) {
					r_reason = "is a list of objects";
					return false;
				}
				if (type == Variant::ARRAY) {
					r_reason = "is a list of lists";
					return false;
				}
			}
			r_plain = DataMapper::list_to_text(list);
		} break;
		default: {
			r_plain = String(p_value);
		} break;
	}
	return true;
}

// Replaces a number or a name by the form the column stores. A number without a name stays a number, as in `DataMapper`.
Error ParquetWriter::_convert_enum(Column &r_column, Variant &r_value) {
	const Variant::Type type = r_value.get_type();
	if (type != Variant::INT && type != Variant::STRING) {
		return OK;
	}
	const HashMap<Variant, Variant, HashMapHasherDefault, StringLikeVariantComparator>::ConstIterator known = r_column.enum_values.find(r_value);
	if (known) {
		r_value = known->value;
		return OK;
	}
	const DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings;
	settings.enum_form = enum_form;
	settings.text = true; // A name and a number go into the same column of texts.
	Ref<DataResult> result;
	result.instantiate();
	Variant stored = mapper->plain_to_value(r_value, r_column.enum_info, settings, r_column.name, result.ptr());
	if (result->is_ok() && enum_form == DataMapperOptions::ENUM_FORM_NAME) {
		stored = String(mapper->value_to_plain(stored, r_column.enum_info, settings, r_column.name, result.ptr()));
	}
	if (!result->is_ok()) {
		return _fail(result->get_error(), vformat("\"%s\" in record %d: %s", r_column.name, record_count + 1, result->get_error_message()), r_column.name);
	}
	if (r_column.enum_values.size() < MAX_KNOWN_ENUM_VALUES) {
		r_column.enum_values.insert(r_value, stored);
	}
	r_value = stored;
	return OK;
}

Error ParquetWriter::_append_value(Column &r_column, const Variant &p_value, const Dictionary &p_record) {
	ParquetColumnValues &values = r_column.values;
	const Variant::Type type = p_value.get_type();
	if (values.type == Variant::NIL) {
		if (type == Variant::NIL) {
			return OK;
		}
		values.reset(type, group_size);
	} else if (values.type == Variant::INT && type == Variant::FLOAT && !r_column.is_fixed) {
		// Whole numbers and floats together become floats.
		values.floats.reserve(values.ints.size() + 1);
		for (const int64_t number : values.ints) {
			values.floats.push_back(double(number));
		}
		values.ints.clear();
		values.type = Variant::FLOAT;
	}
	if (values.append(p_value) != OK) {
		// The value as it was given: a Color is a text by now.
		const Variant::Type given_type = p_record.get(String(r_column.name), p_value).get_type();
		String reason = vformat("\"%s\" in record %d has the type %s, the column holds %s.", r_column.name, record_count + 1, Variant::get_type_name(given_type), Variant::get_type_name(values.type));
		if (values.type == Variant::INT && type == Variant::FLOAT && !has_layout) {
			reason += String(" ") + PARQUET_LAYOUT_HINT;
		}
		return _fail(ERR_INVALID_DATA, reason, r_column.name);
	}
	return OK;
}

Error ParquetWriter::write_record(const Dictionary &p_record) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The ParquetWriter is not open.");
	const int64_t number = record_count + 1;
	for (Variant &value : record_values) {
		value = Variant();
	}
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		const String name = entry.key;
		const HashMap<String, uint32_t>::ConstIterator found = column_indices.find(name);
		if (!found && has_layout && !object_names.has(name)) {
			if (unknown_count++ == 0) {
				unknown_first_name = name;
				unknown_first_record = number;
			}
			continue;
		}
		if (!found && !has_layout && !footer.groups.is_empty()) {
			return _fail(ERR_INVALID_DATA, vformat("record %d has a new column \"%s\". %s", number, name, PARQUET_LAYOUT_HINT), name);
		}
		Variant plain;
		String reason;
		if (!_to_plain(entry.value, plain, reason)) {
			return _fail(ERR_INVALID_DATA, vformat("\"%s\" in record %d %s. Parquet holds one flat table: leave it out, or use JSON or SQLite.", name, number, reason), name);
		}
		uint32_t index = columns.size();
		if (found) {
			index = found->value;
		} else if (has_layout) {
			// An object of the layout that is null: nothing to store.
			if (plain.get_type() == Variant::NIL) {
				continue;
			}
			return _fail(ERR_INVALID_DATA, vformat("\"%s\" in record %d has the type %s, the layout has an object there.", name, number, Variant::get_type_name(entry.value.get_type())), name);
		} else if (_add_column(name, Variant::NIL, false) != OK) {
			return error;
		}
		if (columns[index].enum_info.hint != PROPERTY_HINT_NONE && _convert_enum(columns[index], plain) != OK) {
			return error;
		}
		record_values[index] = plain;
	}
	for (uint32_t i = 0; i < columns.size(); i++) {
		if (_append_value(columns[i], record_values[i], p_record) != OK) {
			return error;
		}
	}
	record_count = number;
	group_size++;
	return group_size >= records_per_group ? _write_group() : OK;
}

Error ParquetWriter::write_records(const Array &p_records) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V_MSG(!opened, ERR_UNCONFIGURED, "The ParquetWriter is not open.");
	for (int i = 0; i < p_records.size(); i++) {
		if (p_records[i].get_type() != Variant::DICTIONARY) {
			return _fail(ERR_INVALID_DATA, vformat("record %d is no Dictionary.", record_count + 1));
		}
		if (write_record(p_records[i]) != OK) {
			return error;
		}
	}
	return OK;
}

Error ParquetWriter::_flush() {
	if (memory_mode) {
		// The bytes go out as one PackedByteArray.
		return buffer.size() > MAX_MEMORY_FILE_SIZE ? _fail(ERR_OUT_OF_MEMORY, "the file is larger than 2 GiB.") : OK;
	}
	if (!buffer.is_empty() && !file->store_buffer(buffer.ptr(), buffer.size())) {
		return _fail(ERR_FILE_CANT_WRITE, vformat("cannot write \"%s\".", temp_path));
	}
	flushed_size += buffer.size();
	buffer.clear();
	return OK;
}

// Packs the collected records column by column. From the first group on, the columns and their types stay.
Error ParquetWriter::_write_group() {
	if (footer.columns.is_empty()) {
		for (Column &column : columns) {
			if (column.values.type == Variant::NIL) {
				// Only missing values: a text column.
				column.values.reset(Variant::STRING, group_size);
			}
			column.is_fixed = true;
			footer.columns.push_back(ParquetFormat::make_column(column.name, column.values.type));
		}
	}
	if (group_size == 0) {
		return OK;
	}
	ParquetGroup group;
	group.first_record = record_count - group_size;
	group.record_count = group_size;
	for (uint32_t i = 0; i < columns.size(); i++) {
		Column &column = columns[i];
		ParquetColumnPart part;
		int64_t unpacked_size = 0;
		int64_t wrong_record = -1;
		String reason;
		const Error encode_error = ParquetPages::encode_column(footer.columns[i], column.values, compression, flushed_size + buffer.size(), buffer, part, unpacked_size, wrong_record, reason);
		if (encode_error != OK) {
			const String place = wrong_record < 0 ? vformat("column \"%s\"", column.name) : vformat("\"%s\" in record %d", column.name, group.first_record + wrong_record + 1);
			return _fail(encode_error, vformat("%s: %s.", place, reason), column.name);
		}
		group.parts.push_back(part);
		footer.unpacked_sizes.push_back(unpacked_size);
		column.values.reset(column.values.type);
		if (_flush() != OK) {
			return error;
		}
	}
	footer.groups.push_back(std::move(group));
	footer.record_count = record_count;
	group_size = 0;
	return OK;
}

Error ParquetWriter::_write_end() {
	const Error end_error = ParquetFormat::encode_file_end(footer, buffer);
	if (end_error != OK) {
		return _fail(end_error, end_error == ERR_OUT_OF_MEMORY ? "the list of columns and groups is larger than 64 MiB. Raise ParquetOptions.records_per_group." : "the end of the file cannot be written.");
	}
	return _flush();
}

Error ParquetWriter::prepare_close() {
	if (!opened || has_end) {
		return error;
	}
	if (_write_group() != OK || _write_end() != OK) {
		return error;
	}
	columns.reset();
	if (memory_mode) {
		has_end = true;
		return OK;
	}
	file->flush();
	const Error file_error = file->get_error();
	if (file_error != OK && file_error != ERR_FILE_EOF) {
		return _fail(ERR_FILE_CANT_WRITE, vformat("cannot write \"%s\".", temp_path));
	}
	file.unref();
	has_end = true;
	// flush() does not tell when the disk is full: a cut file must not replace the old one.
	if (FileAccess::get_size(temp_path) != flushed_size) {
		return _fail(ERR_FILE_CANT_WRITE, vformat("cannot write \"%s\" completely.", temp_path));
	}
	return OK;
}

Error ParquetWriter::close() {
	if (!opened || prepare_close() != OK) {
		return error;
	}
	if (!memory_mode) {
		const Ref<DirAccess> dir = DirAccess::create_for_path(path);
		if (dir.is_null() || dir->replace_file(temp_path, path) != OK) {
			return _fail(ERR_FILE_CANT_WRITE, vformat("cannot replace \"%s\" by \"%s\".", path, temp_path));
		}
	}
	has_end = false; // The temp file is the file now.
	opened = false;
	return OK;
}

PackedByteArray ParquetWriter::get_bytes() const {
	PackedByteArray bytes;
	if (memory_mode && !opened && error == OK) {
		bytes.resize(buffer.size());
		memcpy(bytes.ptrw(), buffer.ptr(), buffer.size());
	}
	return bytes;
}

Ref<DataResult> ParquetWriter::get_result() const {
	PackedStringArray warnings;
	if (unknown_count > 0) {
		warnings.push_back(vformat("%d values have no column in the layout (first: \"%s\" in record %d); they were not written.", unknown_count, unknown_first_name, unknown_first_record));
	}
	return DataResult::create(Variant(), error, message, 0, 0, error_column, warnings);
}

ParquetWriter::~ParquetWriter() {
	_discard();
}

void ParquetWriter::_bind_methods() {
	ClassDB::bind_static_method("ParquetWriter", D_METHOD("open", "path", "options"), &ParquetWriter::open, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &ParquetWriter::is_open);
	ClassDB::bind_method(D_METHOD("write_record", "record"), &ParquetWriter::write_record);
	ClassDB::bind_method(D_METHOD("write_records", "records"), &ParquetWriter::write_records);
	ClassDB::bind_method(D_METHOD("close"), &ParquetWriter::close);
	ClassDB::bind_method(D_METHOD("get_result"), &ParquetWriter::get_result);
}
