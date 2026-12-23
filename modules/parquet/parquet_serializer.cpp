/**************************************************************************/
/*  parquet_serializer.cpp                                                */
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

#include "parquet_serializer.h"

#include "parquet_request.h"
#include "parquet_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

static constexpr const char *PARQUET_FLAT_HINT = "Parquet holds one flat table: leave it out, or use JSON or SQLite.";

namespace {
// The value as one flat table, column by column. Nothing in it belongs to the caller any more.
class FlatTable {
	struct Column {
		String name;
		Variant::Type type = Variant::NIL; // NIL until something tells it.
		bool is_declared = false; // The class or the table tells the type, not the values.
		LocalVector<Variant> values; // Up to the last record that has a value.
	};

	LocalVector<Column> columns;
	HashMap<String, uint32_t> column_indices;
	HashSet<String> objects; // The names that hold an object: only its inner values are columns.
	HashSet<String> seen_warnings;
	int64_t record_count = 0;

	DataMapper::Settings settings;
	Ref<DataMapperOptions> mapping; // Holds the selection of `settings`.
	Ref<DataResult> plain_result;

	uint32_t _touch_column(const String &p_name);
	void _declare_column(const String &p_name, Variant::Type p_type);
	void _add_shape(const Dictionary &p_shape, const String &p_prefix);
	Error _set_value(const String &p_name, const Variant &p_value, int64_t p_record);
	Error _add_value(const String &p_name, const Variant &p_plain, int64_t p_record);
	Error _add_record(const Dictionary &p_plain, int64_t p_record);
	Error _to_plain(const Variant &p_value, const PropertyInfo &p_info, int64_t p_record, const String &p_name, Variant &r_plain);
	Error _add_records(const Array &p_source, const Array *p_keys, bool p_is_record_list, const String &p_key);
	Error _add_table(const Ref<DataTable> &p_table);
	Error _finish_columns();
	Error _fail(Error p_error, const String &p_message, const String &p_column = String(), int64_t p_record = -1);

public:
	Error error = OK;
	String message; // The end of a sentence; the caller puts the file in front.
	String error_column;
	int error_line = 0;
	PackedStringArray warnings;
	Ref<ParquetOptions> writer_options;

	Error collect(const Variant &p_value, const Ref<ParquetOptions> &p_options);
	int64_t get_record_count() const { return record_count; }
	Dictionary get_record(int64_t p_record) const;
	// The error as it is shown.
	Ref<DataResult> get_failure(const String &p_path) const;
};
} //namespace

Error FlatTable::_fail(Error p_error, const String &p_message, const String &p_column, int64_t p_record) {
	error = p_error;
	message = p_message;
	error_column = p_column;
	error_line = int(MIN(p_record + 1, int64_t(INT32_MAX)));
	return error;
}

Ref<DataResult> FlatTable::get_failure(const String &p_path) const {
	const String place = p_path.is_empty() ? String("Writing Parquet: ") : vformat("Writing \"%s\": ", p_path);
	return DataResult::create(Variant(), error, place + message, error_line, 0, error_column, warnings);
}

uint32_t FlatTable::_touch_column(const String &p_name) {
	const HashMap<String, uint32_t>::ConstIterator found = column_indices.find(p_name);
	if (found) {
		return found->value;
	}
	const uint32_t index = columns.size();
	Column column;
	column.name = p_name;
	columns.push_back(std::move(column));
	column_indices.insert(p_name, index);
	return index;
}

void FlatTable::_declare_column(const String &p_name, Variant::Type p_type) {
	Column &column = columns[_touch_column(p_name)];
	if (p_type == Variant::NIL || column.type == p_type) {
		return;
	}
	if (column.is_declared || column.type != Variant::NIL) {
		column.is_declared = false; // Two classes in one list say different types: the values decide.
		return;
	}
	column.type = p_type;
	column.is_declared = true;
}

void FlatTable::_add_shape(const Dictionary &p_shape, const String &p_prefix) {
	for (const KeyValue<Variant, Variant> &entry : p_shape) {
		const String name = p_prefix + DataMapper::escape_name(String(entry.key));
		switch (entry.value.get_type()) {
			case Variant::DICTIONARY: {
				objects.insert(name);
				_add_shape(entry.value, name + ".");
			} break;
			case Variant::ARRAY: {
				// A list of objects: only an empty one, or paths, can be written, both as text.
				_declare_column(name, Variant::STRING);
			} break;
			default: {
				_declare_column(name, entry.value.get_type() == Variant::INT ? Variant::Type(int(entry.value)) : Variant::NIL);
			} break;
		}
	}
}

Error FlatTable::_set_value(const String &p_name, const Variant &p_value, int64_t p_record) {
	Column &column = columns[_touch_column(p_name)];
	if (int64_t(column.values.size()) > p_record) {
		return _fail(ERR_DUPLICATE_SYMBOL, vformat("record %d has two values for \"%s\".", p_record + 1, p_name), p_name, p_record);
	}
	column.values.resize(uint32_t(p_record)); // Missing in the records between.
	column.values.push_back(p_value);
	return OK;
}

// A plain value of `DataMapper`: simple, an object (Dictionary) or a list that is no text.
Error FlatTable::_add_value(const String &p_name, const Variant &p_plain, int64_t p_record) {
	switch (p_plain.get_type()) {
		case Variant::NIL: {
			if (!objects.has(p_name)) {
				_touch_column(p_name);
			}
			return OK;
		}
		case Variant::DICTIONARY: {
			objects.insert(p_name);
			const Dictionary inner = p_plain;
			for (const KeyValue<Variant, Variant> &entry : inner) {
				if (_add_value(p_name + "." + DataMapper::escape_name(String(entry.key)), entry.value, p_record) != OK) {
					return error;
				}
			}
			return OK;
		}
		case Variant::ARRAY: {
			// Lists of simple values are text already.
			bool has_objects = false;
			for (const Variant &element : Array(p_plain)) {
				has_objects = has_objects || element.get_type() == Variant::DICTIONARY;
			}
			return _fail(ERR_INVALID_DATA, vformat("\"%s\" in record %d is a list of %s. %s", p_name, p_record + 1, has_objects ? "objects" : "lists", PARQUET_FLAT_HINT), p_name, p_record);
		}
		default:
			return _set_value(p_name, p_plain, p_record);
	}
}

Error FlatTable::_add_record(const Dictionary &p_plain, int64_t p_record) {
	for (const KeyValue<Variant, Variant> &entry : p_plain) {
		if (_add_value(DataMapper::escape_name(String(entry.key)), entry.value, p_record) != OK) {
			return error;
		}
	}
	return OK;
}

Error FlatTable::_to_plain(const Variant &p_value, const PropertyInfo &p_info, int64_t p_record, const String &p_name, Variant &r_plain) {
	r_plain = DataMapper::get_singleton()->value_to_plain(p_value, p_info, settings, p_name, plain_result.ptr());
	if (!plain_result->is_ok()) {
		const String variable = plain_result->get_error_variable();
		const String place = variable.is_empty() ? vformat("record %d", p_record + 1) : vformat("\"%s\" in record %d", variable, p_record + 1);
		return _fail(plain_result->get_error(), vformat("%s: %s", place, plain_result->get_error_message()), variable, p_record);
	}
	for (const String &warning : plain_result->get_warnings()) {
		if (!seen_warnings.has(warning)) {
			seen_warnings.insert(warning);
			warnings.push_back(warning);
		}
	}
	return OK;
}

// `p_keys`: the keys of a Dictionary of records, in the column `p_key`.
Error FlatTable::_add_records(const Array &p_source, const Array *p_keys, bool p_is_record_list, const String &p_key) {
	enum ListKind {
		LIST_UNKNOWN,
		LIST_RECORDS,
		LIST_VALUES,
	};
	ListKind kind = p_is_record_list ? LIST_RECORDS : LIST_UNKNOWN;
	const DataMapper *mapper = DataMapper::get_singleton();
	const String key_column = p_key.is_empty() ? String(ParquetSerializer::KEY_COLUMN) : p_key;
	HashSet<String> seen_classes;
	String last_class;
	int64_t first_null = -1;
	record_count = p_source.size();
	for (int64_t i = 0; i < record_count; i++) {
		const Variant value = p_source[int(i)];
		if (const Object *object = value.get_validated_object()) {
			// The columns of the class: also for variables that are null in every record.
			const Ref<Script> script = object->get_script();
			const String class_id = script.is_valid() ? itos(script->get_instance_id()) : String(object->get_class_name());
			if (class_id != last_class) {
				last_class = class_id;
				if (!seen_classes.has(class_id)) {
					seen_classes.insert(class_id);
					const Variant shape = mapper->get_object_shape(object, settings);
					if (shape.get_type() == Variant::DICTIONARY) {
						_add_shape(shape, String());
					}
				}
			}
		}
		Variant plain;
		if (_to_plain(value, PropertyInfo(), i, String(), plain) != OK) {
			return error;
		}
		if (plain.get_type() == Variant::NIL) {
			first_null = first_null < 0 ? i : first_null;
		} else {
			const ListKind value_kind = plain.get_type() == Variant::DICTIONARY ? LIST_RECORDS : LIST_VALUES;
			if (kind == LIST_UNKNOWN) {
				kind = value_kind;
			}
			if (value_kind != kind) {
				return _fail(ERR_INVALID_DATA, vformat("record %d does not fit to the others: a list holds either records or simple values.", i + 1), String(), i);
			}
		}
		if (kind == LIST_RECORDS && first_null >= 0) {
			return _fail(ERR_INVALID_DATA, vformat("record %d is null, a list of records cannot hold that.", first_null + 1), String(), first_null);
		}
		if (kind == LIST_RECORDS) {
			if (p_keys && p_key.is_empty() && Dictionary(plain).has(key_column)) {
				return _fail(ERR_DUPLICATE_SYMBOL, vformat("the variable \"%s\" has the name of the column for the keys of the Dictionary. Name another one in ParquetOptions.key.", key_column), key_column, i);
			}
			if (_add_record(plain, i) != OK) {
				return error;
			}
		} else if (_add_value(ParquetSerializer::VALUE_COLUMN, plain, i) != OK) {
			return error;
		}
		if (p_keys && int64_t(columns[_touch_column(key_column)].values.size()) <= i) {
			// The records do not hold their key themselves.
			Variant key;
			if (_to_plain((*p_keys)[int(i)], PropertyInfo(), i, key_column, key) != OK || _add_value(key_column, key, i) != OK) {
				return error;
			}
		}
	}
	return OK;
}

Error FlatTable::_add_table(const Ref<DataTable> &p_table) {
	const TypedArray<DataLayoutColumn> fields = p_table->get_columns();
	record_count = p_table->get_row_count();
	settings.holder = p_table.ptr(); // A cell is like a variable: a resource with a file is its path.
	for (int i = 0; i < p_table->get_column_count(); i++) {
		const String name = p_table->get_column_name(i);
		const Variant::Type type = p_table->get_column_type(i);
		PropertyInfo info;
		if (type == Variant::INT && i < fields.size()) {
			const Ref<DataLayoutColumn> field = fields[i];
			if (field.is_valid() && !field->get_enum_names().is_empty()) {
				info = field->to_property_info();
			}
		}
		const bool has_names = info.hint != PROPERTY_HINT_NONE && settings.enum_form == DataMapperOptions::ENUM_FORM_NAME;
		_declare_column(name, has_names ? Variant::STRING : DataMapper::get_table_type(type));
		for (int row = 0; row < record_count; row++) {
			if (!p_table->has_cell(row, i)) {
				continue;
			}
			Variant plain;
			if (_to_plain(p_table->get_cell(row, i), info, row, name, plain) != OK || _add_value(name, plain, row) != OK) {
				settings.holder = nullptr;
				return error;
			}
		}
	}
	settings.holder = nullptr;
	return OK;
}

// Takes out the columns that only stand for an object, and gives every other one its type.
Error FlatTable::_finish_columns() {
	HashSet<String> dropped;
	for (const Column &column : columns) {
		if (!objects.has(column.name)) {
			continue;
		}
		if (column.values.is_empty()) {
			dropped.insert(column.name);
			continue;
		}
		// Paths in all records: the columns of the class stay empty.
		const String prefix = column.name + ".";
		for (const Column &inner : columns) {
			if (!inner.name.begins_with(prefix)) {
				continue;
			}
			if (!inner.values.is_empty()) {
				return _fail(ERR_INVALID_DATA, vformat("\"%s\" is an object in some records, and a path or a simple value in others.", column.name), column.name);
			}
			dropped.insert(inner.name);
		}
	}
	if (!dropped.is_empty()) {
		LocalVector<Column> kept;
		column_indices.clear();
		for (Column &column : columns) {
			if (!dropped.has(column.name)) {
				column_indices.insert(column.name, kept.size());
				kept.push_back(std::move(column));
			}
		}
		columns = std::move(kept);
	}
	for (Column &column : columns) {
		if (column.is_declared) {
			if (column.type == Variant::STRING) {
				for (Variant &value : column.values) {
					if (value.get_type() == Variant::INT) {
						value = String(value); // An enum value without a name.
					}
				}
			}
			continue;
		}
		Variant::Type type = Variant::NIL;
		for (const Variant &value : column.values) {
			const Variant::Type value_type = value.get_type();
			if (type == Variant::NIL) {
				type = value_type;
			} else if (type == Variant::INT && value_type == Variant::FLOAT) {
				type = Variant::FLOAT; // Whole numbers and floats together become floats.
			}
		}
		if (type != Variant::NIL) {
			column.type = type;
		} else if (column.type == Variant::NIL) {
			column.type = Variant::STRING; // Only missing values.
		}
	}
	return OK;
}

// The type of the elements of a packed array, as its list.
static Variant::Type _get_packed_element(Variant::Type p_type) {
	switch (p_type) {
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
			return Variant::INT;
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
			return Variant::FLOAT;
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
			return Variant::STRING;
		default:
			return Variant::NIL;
	}
}

Error FlatTable::collect(const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	const DataMapper *mapper = DataMapper::get_singleton();
	mapping = p_options->get_mapping();
	settings.enum_form = mapping->get_enum_form();
	settings.color_form = mapping->get_color_form();
	settings.name_case = mapping->get_name_case();
	settings.selection = mapping->get_selection().ptr();
	settings.text = true;
	settings.table = true;
	plain_result.instantiate();

	const String key = p_options->get_key();
	bool keyed = false;
	const Variant::Type packed_element = _get_packed_element(p_value.get_type());
	if (packed_element != Variant::NIL) {
		_declare_column(ParquetSerializer::VALUE_COLUMN, packed_element);
		_add_records(p_value, nullptr, false, key);
	} else if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		const Variant::Type element = Variant::Type(list.get_typed_builtin());
		const bool is_record_list = element == Variant::OBJECT || element == Variant::DICTIONARY;
		if (list.is_typed() && !is_record_list) {
			_declare_column(ParquetSerializer::VALUE_COLUMN, DataMapper::get_table_type(element));
		} else if (element == Variant::OBJECT && list.is_empty()) {
			const Variant shape = mapper->get_shape(list, settings);
			if (shape.get_type() == Variant::DICTIONARY) {
				_add_shape(shape, String());
			}
		}
		_add_records(list, nullptr, is_record_list, key);
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		Array keys;
		Array values;
		keyed = true;
		for (const KeyValue<Variant, Variant> &entry : dictionary) {
			keys.push_back(entry.key);
			values.push_back(entry.value);
			keyed = keyed && (entry.value.get_type() == Variant::DICTIONARY || entry.value.get_type() == Variant::OBJECT);
		}
		if (keyed) {
			_declare_column(key.is_empty() ? String(ParquetSerializer::KEY_COLUMN) : key, DataMapper::get_table_type(Variant::Type(dictionary.get_typed_key_builtin())));
			if (dictionary.is_empty() && Variant::Type(dictionary.get_typed_value_builtin()) == Variant::OBJECT) {
				const Variant script = dictionary.get_typed_value_script();
				const Variant shape = mapper->get_shape(script.is_null() ? Variant(String(dictionary.get_typed_value_class_name())) : script, settings);
				if (shape.get_type() == Variant::DICTIONARY) {
					_add_shape(shape, String());
				}
			}
			_add_records(values, &keys, false, key);
		} else {
			_add_records(Array{ p_value }, nullptr, false, key);
		}
	} else if (p_value.get_validated_object()) {
		const Ref<DataTable> table = p_value;
		if (table.is_valid()) {
			_add_table(table);
		} else {
			_add_records(Array{ p_value }, nullptr, false, key);
		}
	} else {
		return _fail(ERR_INVALID_PARAMETER, "a file holds a list, a Dictionary of records, a DataTable or one object.");
	}
	if (error != OK || _finish_columns() != OK) {
		return error;
	}
	if (!keyed && !key.is_empty() && !columns.is_empty() && !column_indices.has(key)) {
		return _fail(ERR_INVALID_PARAMETER, vformat("the key \"%s\" is no column.", key), key);
	}

	writer_options.instantiate();
	writer_options->set_compression(p_options->get_compression());
	writer_options->set_records_per_group(p_options->get_records_per_group());
	writer_options->set_mapping(mapping);
	const Ref<DataLayout> layout = p_options->get_layout();
	if (layout.is_valid() && !layout->get_columns().is_empty()) {
		writer_options->set_layout(layout);
		return OK;
	}
	// All names and types are known: the first group does not have to show them.
	TypedArray<DataLayoutColumn> fields;
	for (const Column &column : columns) {
		Ref<DataLayoutColumn> field;
		field.instantiate();
		field->set_name(column.name);
		field->set_value_type(column.type);
		fields.push_back(field);
	}
	Ref<DataLayout> own_layout;
	own_layout.instantiate();
	own_layout->set_columns(fields);
	writer_options->set_layout(own_layout);
	return OK;
}

Dictionary FlatTable::get_record(int64_t p_record) const {
	Dictionary record;
	for (const Column &column : columns) {
		if (p_record < int64_t(column.values.size()) && column.values[uint32_t(p_record)].get_type() != Variant::NIL) {
			record[column.name] = column.values[uint32_t(p_record)];
		}
	}
	return record;
}

namespace {
// Writes the table, one group of records per piece. Only run_main() replaces the old file, so cancel() keeps it up to there.
// Freed before that, the writer takes the temp file back.
class SerializeWork : public ParquetRequestWork {
	String path; // Empty: into memory.
	FlatTable table;
	Ref<ParquetWriter> writer;
	int64_t next_record = 0;

	bool _fail_write(Error p_error, int64_t p_record) {
		const Ref<DataResult> failure = writer->get_result();
		result = DataResult::create(Variant(), p_error, failure->get_error_message(), int(MIN(p_record, int64_t(INT32_MAX))), 0, failure->get_error_variable(), table.warnings);
		return false;
	}

public:
	// On the thread of the caller: afterwards the value is not used any more.
	Error collect(const String &p_path, const Variant &p_value, const Ref<ParquetOptions> &p_options) {
		path = p_path;
		if (table.collect(p_value, p_options) != OK) {
			result = table.get_failure(p_path);
			return table.error;
		}
		const int64_t group = table.writer_options->get_records_per_group();
		total_pieces = int(MAX((table.get_record_count() + group - 1) / group, int64_t(1)));
		return OK;
	}

	virtual bool run_piece() override {
		if (writer.is_null()) {
			writer = path.is_empty() ? ParquetWriter::open_bytes(table.writer_options) : ParquetWriter::open_silent(path, table.writer_options);
			if (!writer->is_open()) {
				const Error open_error = writer->get_result()->get_error();
				return _fail_write(open_error == ERR_DUPLICATE_SYMBOL ? open_error : ERR_FILE_CANT_WRITE, 0);
			}
		}
		const int64_t end = MIN(next_record + table.writer_options->get_records_per_group(), table.get_record_count());
		for (; next_record < end; next_record++) {
			const Error write_error = writer->write_record(table.get_record(next_record));
			if (write_error != OK) {
				return _fail_write(write_error, next_record + 1);
			}
		}
		done_pieces++;
		if (next_record < table.get_record_count()) {
			return true;
		}
		const Error end_error = writer->prepare_close();
		if (end_error != OK) {
			_fail_write(end_error, 0);
		}
		return false;
	}

	virtual void run_main() override {
		const Error close_error = writer->close();
		if (close_error != OK) {
			_fail_write(close_error, 0);
			return;
		}
		PackedStringArray warnings = table.warnings;
		warnings.append_array(writer->get_result()->get_warnings());
		result = DataResult::create(path.is_empty() ? Variant(writer->get_bytes()) : Variant(), OK, String(), 0, 0, String(), warnings);
	}

	// All of it at once, on the thread of the caller.
	void run() {
		while (run_piece()) {
		}
		if (result.is_null()) {
			run_main();
		}
	}
};
} //namespace

static Ref<DataResult> _to_bytes(const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	SerializeWork work;
	if (work.collect(String(), p_value, ParquetOptions::resolve(p_options)) == OK) {
		work.run();
	}
	return work.result;
}

static Ref<DataResult> _to_file(const String &p_path, const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	if (p_path.is_empty()) {
		return DataResult::create(Variant(), ERR_FILE_CANT_WRITE, "Writing Parquet: the path is empty.");
	}
	if (ParquetRequest::is_busy(p_path)) {
		return DataResult::create(Variant(), ERR_BUSY, vformat("Writing \"%s\": a request in the background still works on this file.", p_path));
	}
	SerializeWork work;
	if (work.collect(p_path, p_value, ParquetOptions::resolve(p_options)) == OK) {
		work.run();
	}
	return work.result;
}

PackedByteArray ParquetSerializer::serialize(const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = _to_bytes(p_value, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), PackedByteArray(), result->get_error_message());
	return result->get_value();
}

Error ParquetSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = _to_file(p_path, p_value, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	return OK;
}

Ref<DataResult> ParquetSerializer::try_serialize(const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	return _to_bytes(p_value, p_options);
}

Ref<DataResult> ParquetSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	return _to_file(p_path, p_value, p_options);
}

Ref<LoadRequest> ParquetSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<ParquetOptions> &p_options) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), Ref<LoadRequest>(), "ParquetSerializer.request_serialize_to_file() can only be called on the main thread.");
	if (p_path.is_empty()) {
		return ParquetRequest::fail(p_path, _to_file(p_path, p_value, p_options));
	}
	SerializeWork *work = memnew(SerializeWork);
	if (work->collect(p_path, p_value, ParquetOptions::resolve(p_options)->duplicate_for_request()) != OK) {
		const Ref<DataResult> failure = work->result;
		memdelete(work);
		return ParquetRequest::fail(p_path, failure);
	}
	return ParquetRequest::start(p_path, work);
}

void ParquetSerializer::_bind_methods() {
	ClassDB::bind_static_method("ParquetSerializer", D_METHOD("serialize", "value", "options"), &ParquetSerializer::serialize, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &ParquetSerializer::serialize_to_file, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetSerializer", D_METHOD("try_serialize", "value", "options"), &ParquetSerializer::try_serialize, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &ParquetSerializer::try_serialize_to_file, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &ParquetSerializer::request_serialize_to_file, DEFVAL(Ref<ParquetOptions>()));
}
