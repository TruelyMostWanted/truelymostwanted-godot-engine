/**************************************************************************/
/*  parquet_deserializer.cpp                                              */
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

#include "parquet_deserializer.h"

#include "parquet_reader.h"
#include "parquet_request.h"
#include "parquet_serializer.h"

#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

namespace {
// Reads the file, one block of records per piece, then builds the value and sets the target.
class DeserializeWork : public ParquetRequestWork {
	static constexpr int64_t RECORDS_PER_PIECE = 8192;
	// What a Dictionary without entries takes at least.
	static constexpr int64_t EMPTY_RECORD_SIZE = sizeof(void *) == 8 ? 128 : 64;

	// What the call asks for.
	enum Shape {
		SHAPE_LIST, // Objects or records.
		SHAPE_VALUES, // Simple values, in the column `value`.
		SHAPE_KEYED, // A Dictionary of records.
		SHAPE_ONE, // One object.
		SHAPE_TABLE,
	};

	String path;
	PackedByteArray bytes;
	bool from_bytes = false;
	Ref<ParquetOptions> options;
	Variant type; // The type, or the target of an `_into` call.
	bool into = false;
	bool build_on_worker = false;
	Shape shape = SHAPE_LIST;

	Ref<ParquetReader> reader;
	Vector<Ref<DataLayoutColumn>> columns; // The ones that are read.
	HashMap<String, Vector<String>> inner_names; // Only names of variables in an object inside, and escaped ones.
	String value_column;
	String key_column;
	Dictionary seen_keys;

	Array records; // Simple values for SHAPE_VALUES.
	Array keys;
	Variant value;
	bool built = false;
	TypedArray<DataLayoutColumn> table_columns;
	PackedStringArray warnings;

	bool _fail(Error p_error, const String &p_reason, const String &p_column = String(), int64_t p_record = -1);
	bool _fail_mapping(const Ref<DataResult> &p_failure);
	bool _fits_memory(int64_t p_record_count) const;
	bool _open();
	String _find_column(const String &p_name) const;
	void _find_inner_names();
	Dictionary _to_nested(const Dictionary &p_flat) const;
	bool _add_record(Dictionary p_record);
	bool _build();
	bool _build_table();
	void _set_target();
	void _set_table(const Ref<DataTable> &p_table) const;
	bool _fill_object();

public:
	// On the thread of the caller. `p_bytes`: null reads the file. False: `result` has the error.
	bool prepare(const String &p_path, const PackedByteArray *p_bytes, const Variant &p_type, bool p_into, const Ref<ParquetOptions> &p_options);
	void allow_build_on_worker();
	virtual bool run_piece() override;
	virtual void run_main() override;
};
} //namespace

// Always false, for `return _fail(...)`. `p_record` counts from 0.
bool DeserializeWork::_fail(Error p_error, const String &p_reason, const String &p_column, int64_t p_record) {
	const String place = from_bytes ? String("Reading Parquet: ") : vformat("Reading \"%s\": ", path);
	result = DataResult::create(Variant(), p_error, place + p_reason, int(MIN(p_record + 1, int64_t(INT32_MAX))), 0, p_column, warnings);
	return false;
}

// The mapper names the place as `[2].level`, or `[sword].level` in a Dictionary.
bool DeserializeWork::_fail_mapping(const Ref<DataResult> &p_failure) {
	String variable = p_failure->get_error_variable();
	// Without a variable it is the type that is wrong, not the record.
	int64_t record = shape == SHAPE_ONE && !variable.is_empty() ? 0 : -1;
	if (shape == SHAPE_KEYED) {
		for (int i = 0; i < keys.size() && record < 0; i++) {
			const String prefix = vformat("[%s]", String(keys[i]));
			if (variable == prefix || variable.begins_with(prefix + ".")) {
				record = i;
				variable = variable.substr(prefix.length() + 1);
			}
		}
	} else if (variable.begins_with("[")) {
		record = variable.substr(1).to_int();
		variable = variable.substr(variable.find_char(']') + 2);
	}
	if (shape == SHAPE_VALUES && variable.is_empty()) {
		variable = value_column;
	}
	String reason = p_failure->get_error_message();
	if (record >= 0) {
		reason = variable.is_empty() ? vformat("record %d: %s", record + 1, reason) : vformat("\"%s\" in record %d: %s", variable, record + 1, reason);
	}
	return _fail(p_failure->get_error(), reason, variable, record);
}

bool DeserializeWork::prepare(const String &p_path, const PackedByteArray *p_bytes, const Variant &p_type, bool p_into, const Ref<ParquetOptions> &p_options) {
	path = p_path;
	from_bytes = p_bytes != nullptr;
	if (p_bytes) {
		bytes = *p_bytes;
	}
	type = p_type;
	into = p_into;
	options = p_options;
	Variant::Type kind = p_type.get_type();
	if (!into && kind == Variant::NIL) {
		kind = Variant::ARRAY;
	} else if (!into && kind == Variant::INT) {
		const int64_t number = p_type;
		kind = number == Variant::ARRAY || number == Variant::DICTIONARY ? Variant::Type(number) : Variant::NIL;
	}
	switch (kind) {
		case Variant::ARRAY: {
			const Variant::Type element = p_type.get_type() == Variant::ARRAY ? Variant::Type(Array(p_type).get_typed_builtin()) : Variant::NIL;
			shape = element == Variant::NIL || element == Variant::OBJECT || element == Variant::DICTIONARY ? SHAPE_LIST : SHAPE_VALUES;
			if (into && Array(p_type).is_read_only()) {
				return _fail(ERR_INVALID_PARAMETER, "the target is read-only.");
			}
			return true;
		}
		case Variant::DICTIONARY: {
			shape = SHAPE_KEYED;
			if (into && Dictionary(p_type).is_read_only()) {
				return _fail(ERR_INVALID_PARAMETER, "the target is read-only.");
			}
			return true;
		}
		case Variant::STRING:
		case Variant::STRING_NAME: {
			if (into) {
				break;
			}
			shape = String(p_type) == DataTable::get_class_static() ? SHAPE_TABLE : SHAPE_ONE;
			return true;
		}
		case Variant::OBJECT: {
			const Object *object = p_type.get_validated_object();
			if (!object) {
				break;
			}
			shape = Object::cast_to<DataTable>(object) ? SHAPE_TABLE : SHAPE_ONE;
			return true;
		}
		default: {
		} break;
	}
	return _fail(ERR_INVALID_PARAMETER, into ? "the target is a list, a Dictionary, a DataTable or an object." : "the type is a class, the name of a class, a typed Array or Dictionary, or a DataTable.");
}

// Lists and Dictionaries only: they are set on the main thread at the end. Nodes stay there, and so do classes with a converter.
void DeserializeWork::allow_build_on_worker() {
	Variant::Type element = Variant::NIL;
	StringName class_name;
	Ref<Script> script;
	if (type.get_type() == Variant::ARRAY) {
		const Array list = type;
		element = Variant::Type(list.get_typed_builtin());
		class_name = list.get_typed_class_name();
		script = list.get_typed_script();
	} else if (type.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = type;
		element = Variant::Type(dictionary.get_typed_value_builtin());
		class_name = dictionary.get_typed_value_class_name();
		script = dictionary.get_typed_value_script();
	} else {
		return;
	}
	if (element == Variant::OBJECT) {
		const StringName native = script.is_valid() ? script->get_instance_base_type() : class_name;
		const Variant converter_type = script.is_valid() ? Variant(script) : Variant(class_name);
		if (!ClassDB::is_parent_class(native, RefCounted::get_class_static()) || DataMapper::get_singleton()->has_converter(converter_type)) {
			return;
		}
	}
	build_on_worker = options->is_build_on_worker();
}

// The name itself, else the same name in another case. Empty: there is none.
String DeserializeWork::_find_column(const String &p_name) const {
	String found;
	const String wanted = p_name.to_snake_case();
	for (const Ref<DataLayoutColumn> &column : columns) {
		const String name = column->get_name();
		if (name == p_name) {
			return name;
		}
		if (found.is_empty() && name.to_snake_case() == wanted) {
			found = name;
		}
	}
	return found;
}

void DeserializeWork::_find_inner_names() {
	HashSet<String> names;
	for (const Ref<DataLayoutColumn> &column : columns) {
		names.insert(column->get_name());
	}
	for (const String &name : names) {
		if (!name.contains_char('.') && !name.contains_char('\\')) {
			continue;
		}
		const Vector<String> parts = DataMapper::split_column(name);
		// `reward` and `reward.gold` in the file of another program: no object, both keep their name.
		bool is_inner = true;
		String outer;
		for (int i = 0; i < parts.size() - 1; i++) {
			outer += (i == 0 ? String() : String(".")) + DataMapper::escape_name(parts[i]);
			is_inner = is_inner && !names.has(outer);
		}
		if (is_inner) {
			inner_names.insert(name, parts);
		}
	}
}

// False when so many records are more than the whole machine holds. Pages of equal values are a few bytes long, so the size of the
// file does not tell. Counts the least a record needs: it never refuses a file that fits.
bool DeserializeWork::_fits_memory(int64_t p_record_count) const {
	if (p_record_count > INT32_MAX) {
		return false;
	}
	const Dictionary memory = OS::get_singleton()->get_memory_info();
	const int64_t most = MAX(int64_t(memory.get("physical", -1)), int64_t(memory.get("available", -1)));
	const int64_t record_size = int64_t(sizeof(Variant)) + (shape == SHAPE_VALUES ? 0 : EMPTY_RECORD_SIZE);
	return most <= 0 || p_record_count <= most / record_size; // -1: not known here.
}

bool DeserializeWork::_open() {
	reader = from_bytes ? ParquetReader::open_bytes(bytes, options) : ParquetReader::open(path, options);
	if (!reader->is_open()) {
		result = reader->get_result();
		return false;
	}
	const int64_t record_count = reader->get_record_count();
	if (!_fits_memory(record_count)) {
		return _fail(ERR_OUT_OF_MEMORY, vformat("%d records do not fit into memory. Read them one by one with ParquetReader.", record_count));
	}
	total_pieces = int(MAX((record_count + RECORDS_PER_PIECE - 1) / RECORDS_PER_PIECE, int64_t(1)));

	const Vector<String> selected = options->get_columns();
	const TypedArray<DataLayoutColumn> all_columns = reader->get_columns();
	for (int i = 0; i < all_columns.size(); i++) {
		const Ref<DataLayoutColumn> column = all_columns[i];
		if (selected.is_empty() || selected.has(column->get_name())) {
			columns.push_back(column);
		}
	}
	if (shape != SHAPE_TABLE) {
		_find_inner_names();
	}
	if (shape == SHAPE_VALUES) {
		value_column = _find_column(ParquetSerializer::VALUE_COLUMN);
		if (value_column.is_empty() && record_count > 0) {
			return _fail(ERR_INVALID_DATA, vformat("there is no column \"%s\", a list of simple values needs it.", ParquetSerializer::VALUE_COLUMN), ParquetSerializer::VALUE_COLUMN);
		}
	}
	const String key = options->get_key();
	if (!key.is_empty()) {
		key_column = _find_column(key);
		if (key_column.is_empty() && !columns.is_empty()) {
			return _fail(ERR_INVALID_PARAMETER, vformat("the key \"%s\" is no column that is read.", key), key);
		}
	} else if (shape == SHAPE_KEYED) {
		key_column = _find_column(ParquetSerializer::KEY_COLUMN);
		// One record without a key is a Dictionary that holds simple values.
		const bool has_objects = type.get_type() == Variant::DICTIONARY && Dictionary(type).get_typed_value_builtin() == Variant::OBJECT;
		if (key_column.is_empty() && (record_count > 1 || (record_count == 1 && has_objects))) {
			return _fail(ERR_INVALID_DATA, vformat("there is no column \"%s\" for the keys of the Dictionary. Name another one in ParquetOptions.key.", ParquetSerializer::KEY_COLUMN), ParquetSerializer::KEY_COLUMN);
		}
	}
	return true;
}

Dictionary DeserializeWork::_to_nested(const Dictionary &p_flat) const {
	if (inner_names.is_empty()) {
		return p_flat;
	}
	Dictionary record;
	for (const KeyValue<Variant, Variant> &entry : p_flat) {
		const Vector<String> *parts = inner_names.getptr(entry.key);
		if (!parts) {
			record[entry.key] = entry.value;
			continue;
		}
		Dictionary level = record;
		for (int i = 0; i < parts->size() - 1; i++) {
			const String &name = (*parts)[i];
			if (!level.has(name)) {
				level[name] = Dictionary();
			}
			level = level[name];
		}
		level[(*parts)[parts->size() - 1]] = entry.value;
	}
	return record;
}

bool DeserializeWork::_add_record(Dictionary p_record) {
	const int64_t index = records.size();
	if (!key_column.is_empty()) {
		const Variant key = p_record.get(key_column, Variant());
		if (key.get_type() == Variant::NIL) {
			if (shape == SHAPE_KEYED) {
				return _fail(ERR_INVALID_DATA, vformat("record %d has no key in the column \"%s\".", index + 1, key_column), key_column, index);
			}
		} else if (seen_keys.has(key)) {
			return _fail(ERR_DUPLICATE_SYMBOL, vformat("the key \"%s\" appears twice in the column \"%s\", again in record %d.", String(key), key_column, index + 1), key_column, index);
		} else {
			seen_keys[key] = true;
		}
		if (shape == SHAPE_KEYED) {
			keys.push_back(key);
			if (options->get_key().is_empty()) {
				p_record.erase(key_column); // The column is only there for the Dictionary.
			}
		}
	}
	records.push_back(shape == SHAPE_VALUES ? p_record.get(value_column, Variant()) : Variant(_to_nested(p_record)));
	return true;
}

bool DeserializeWork::run_piece() {
	if (reader.is_null() && !_open()) {
		return false;
	}
	for (int64_t i = 0; i < RECORDS_PER_PIECE; i++) {
		const Variant record = reader->read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		if (!_add_record(record)) {
			return false;
		}
	}
	const Ref<DataResult> read = reader->get_result();
	if (!read->is_ok()) {
		result = read;
		return false;
	}
	done_pieces++;
	if (!reader->is_eof()) {
		return true;
	}
	reader->close();
	if (build_on_worker) {
		_build();
	}
	return false;
}

bool DeserializeWork::_build() {
	built = true;
	const DataMapper *mapper = DataMapper::get_singleton();
	Variant values = records;
	switch (shape) {
		case SHAPE_TABLE:
			return _build_table();
		case SHAPE_ONE: {
			if (records.size() != 1) {
				return _fail(ERR_INVALID_DATA, vformat("the file has %d records, one object needs exactly one. Ask for a list or a Dictionary.", records.size()));
			}
			if (into) {
				return true; // _fill_object() reads the record.
			}
			values = records[0];
		} break;
		case SHAPE_KEYED: {
			if (!key_column.is_empty() || records.is_empty()) {
				Dictionary keyed;
				for (int i = 0; i < records.size(); i++) {
					keyed[keys[i]] = records[i];
				}
				values = keyed;
			} else {
				values = records[0]; // One record without a key: the Dictionary itself was written.
			}
		} break;
		default: {
		} break;
	}
	const bool has_type = type.get_type() == Variant::ARRAY ? Array(type).is_typed() : (type.get_type() == Variant::DICTIONARY ? Dictionary(type).is_typed() : shape == SHAPE_ONE);
	if (!has_type) {
		value = values;
		return true;
	}
	const Ref<DataResult> mapped = mapper->try_from_values(values, type, options->get_mapping());
	warnings.append_array(mapped->get_warnings());
	if (!mapped->is_ok()) {
		return _fail_mapping(mapped);
	}
	value = mapped->get_value();
	return true;
}

// A column the table has already keeps its type, a value is converted to it. The others come from the file.
bool DeserializeWork::_build_table() {
	const DataMapper *mapper = DataMapper::get_singleton();
	const Ref<DataTable> old_table = type.get_type() == Variant::OBJECT ? Ref<DataTable>(type) : Ref<DataTable>();
	const TypedArray<DataLayoutColumn> old_columns = old_table.is_valid() ? old_table->get_columns() : TypedArray<DataLayoutColumn>();
	Ref<DataResult> converted;
	converted.instantiate();
	for (const Ref<DataLayoutColumn> &file_column : columns) {
		const StringName name = file_column->get_name();
		const int old_index = old_table.is_valid() ? old_table->find_column(name) : -1;
		if (old_index < 0 || old_index >= old_columns.size()) {
			table_columns.push_back(file_column);
			continue;
		}
		const Ref<DataLayoutColumn> column = Ref<DataLayoutColumn>(old_columns[old_index])->duplicate();
		table_columns.push_back(column);
		if (column->get_value_type() == Variant::NIL || column->get_value_type() == file_column->get_value_type()) {
			continue;
		}
		const PropertyInfo info = column->to_property_info();
		const String key = name;
		for (int i = 0; i < records.size(); i++) {
			Dictionary record = records[i];
			if (!record.has(key)) {
				continue;
			}
			record[key] = mapper->plain_to_value(record[key], info, DataMapper::Settings(), key, converted.ptr());
			if (!converted->is_ok()) {
				return _fail(converted->get_error(), vformat("\"%s\" in record %d: %s", key, i + 1, converted->get_error_message()), key, i);
			}
			for (const String &warning : converted->get_warnings()) {
				if (!warnings.has(warning)) {
					warnings.push_back(warning);
				}
			}
		}
	}
	return true;
}

// The layout of the table may belong to others too: other columns get a layout of their own.
void DeserializeWork::_set_table(const Ref<DataTable> &p_table) const {
	bool same_columns = p_table->get_column_count() == table_columns.size();
	for (int i = 0; i < table_columns.size() && same_columns; i++) {
		same_columns = p_table->get_column_name(i) == Ref<DataLayoutColumn>(table_columns[i])->get_name();
	}
	p_table->clear_rows();
	if (!same_columns) {
		const Ref<DataLayout> old_layout = p_table->get_layout();
		Ref<DataLayout> layout;
		if (old_layout.is_valid()) {
			layout = old_layout->duplicate();
		} else {
			layout.instantiate();
		}
		layout->set_columns(table_columns);
		p_table->set_layout(layout);
		if (p_table->find_column(p_table->get_key_column()) < 0) {
			p_table->set_key_column(StringName());
		}
	}
	TypedArray<Dictionary> rows;
	rows.assign(records);
	p_table->add_rows(rows);
}

// The mapper sets one variable after the other: after an error the ones it has set already go back.
bool DeserializeWork::_fill_object() {
	Object *object = type.get_validated_object();
	if (!object) {
		return _fail(ERR_INVALID_PARAMETER, "the target was freed before the file was read.");
	}
	LocalVector<PropertyInfo> properties;
	DataMapper::get_mapped_properties(object, properties);
	LocalVector<Variant> old_values;
	for (const PropertyInfo &property : properties) {
		old_values.push_back(object->get(property.name));
	}
	const Ref<DataResult> mapped = DataMapper::get_singleton()->try_from_values_into(records[0], type, options->get_mapping());
	warnings.append_array(mapped->get_warnings());
	if (mapped->is_ok()) {
		return true;
	}
	for (uint32_t i = 0; i < properties.size(); i++) {
		if (object->get(properties[i].name) != old_values[i]) {
			object->set(properties[i].name, old_values[i]);
		}
	}
	return _fail_mapping(mapped);
}

void DeserializeWork::_set_target() {
	switch (shape) {
		case SHAPE_LIST:
		case SHAPE_VALUES:
			Array(type).assign(value);
			break;
		case SHAPE_KEYED:
			Dictionary(type).assign(value);
			break;
		case SHAPE_TABLE:
			_set_table(type);
			break;
		case SHAPE_ONE:
			break; // _fill_object() did it.
	}
	value = Variant();
}

void DeserializeWork::run_main() {
	if (!built && !_build()) {
		return;
	}
	if (into) {
		if (shape == SHAPE_ONE && !_fill_object()) {
			return;
		}
		_set_target();
	} else if (shape == SHAPE_TABLE) {
		Ref<DataTable> table;
		table.instantiate();
		_set_table(table);
		value = table;
	}
	result = DataResult::create(value, OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _read(const String &p_path, const PackedByteArray *p_bytes, const Variant &p_type, bool p_into, const Ref<ParquetOptions> &p_options) {
	DeserializeWork work;
	if (work.prepare(p_path, p_bytes, p_type, p_into, ParquetOptions::resolve(p_options))) {
		while (work.run_piece()) {
		}
		if (work.result.is_null()) {
			work.run_main();
		}
	}
	return work.result;
}

Variant ParquetDeserializer::deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = try_deserialize(p_bytes, p_type, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), Variant(), result->get_error_message());
	return result->get_value();
}

Variant ParquetDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = try_deserialize_from_file(p_path, p_type, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), Variant(), result->get_error_message());
	return result->get_value();
}

Error ParquetDeserializer::deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = try_deserialize_into(p_bytes, p_target, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	return OK;
}

Error ParquetDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options) {
	const Ref<DataResult> result = try_deserialize_from_file_into(p_path, p_target, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), result->get_error_message());
	return OK;
}

Ref<DataResult> ParquetDeserializer::try_deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<ParquetOptions> &p_options) {
	return _read(String(), &p_bytes, p_type, false, p_options);
}

Ref<DataResult> ParquetDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<ParquetOptions> &p_options) {
	return _read(p_path, nullptr, p_type, false, p_options);
}

Ref<DataResult> ParquetDeserializer::try_deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<ParquetOptions> &p_options) {
	return _read(String(), &p_bytes, p_target, true, p_options);
}

Ref<DataResult> ParquetDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options) {
	return _read(p_path, nullptr, p_target, true, p_options);
}

Ref<LoadRequest> ParquetDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), Ref<LoadRequest>(), "ParquetDeserializer.request_deserialize_from_file_into() can only be called on the main thread.");
	DeserializeWork *work = memnew(DeserializeWork);
	if (!work->prepare(p_path, nullptr, p_target, true, ParquetOptions::resolve(p_options)->duplicate_for_request())) {
		const Ref<DataResult> failure = work->result;
		memdelete(work);
		return ParquetRequest::fail(p_path, failure);
	}
	work->allow_build_on_worker();
	return ParquetRequest::start(p_path, work);
}

void ParquetDeserializer::_bind_methods() {
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("deserialize", "bytes", "type", "options"), &ParquetDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &ParquetDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("deserialize_into", "bytes", "target", "options"), &ParquetDeserializer::deserialize_into, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &ParquetDeserializer::deserialize_from_file_into, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("try_deserialize", "bytes", "type", "options"), &ParquetDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &ParquetDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("try_deserialize_into", "bytes", "target", "options"), &ParquetDeserializer::try_deserialize_into, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &ParquetDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<ParquetOptions>()));
	ClassDB::bind_static_method("ParquetDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &ParquetDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<ParquetOptions>()));
}
