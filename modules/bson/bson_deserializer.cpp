/**************************************************************************/
/*  bson_deserializer.cpp                                                 */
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

#include "bson_deserializer.h"

#include "bson_record.h"
#include "bson_serializer.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "scene/main/load_request_data.h"

// One load, at once or in the background. `read_block()` turns bytes into plain records, on the worker. `build_record()` makes the
// values of the caller from them, and `fill_target()` sets the target when all of them are there.
class BSONReadFormat : public DataFormat {
	// Whether a record with the one field `value` stands for its value.
	enum ValueRule {
		VALUE_RULE_NEVER, // Objects and Dictionaries.
		VALUE_RULE_EACH, // The elements have another type.
		VALUE_RULE_ALL, // A list without a type: only when every record is one.
	};

	Ref<BSONOptions> options;
	String place; // The start of an error.
	Variant type; // Of one record. Null: the plain record.
	Variant::Type target_type = Variant::NIL; // NIL: the call names a type, no target.
	ValueRule value_rule = VALUE_RULE_NEVER;
	bool list = false;
	bool keeps_owner = false; // The objects are of the game: a converter made them.

	// The reading side.
	PackedByteArray bytes;
	Ref<FileAccess> file; // Null: all is in `bytes`.
	LocalVector<uint8_t> buffer;
	int64_t length = -1; // Not opened yet.
	int64_t position = 0;
	BSONRecord::Report report;

	// The building side.
	bool only_values = true;
	HashMap<String, int> mapper_warnings; // With the number of records.
	DataBuiltObjects built_objects;

	Ref<DataResult> _fail(Error p_error, const String &p_message, int64_t p_record = 0, const String &p_field = String()) const {
		return DataResult::create(Variant(), p_error, place + p_message, int(MIN(p_record, int64_t(INT32_MAX))), 0, p_field);
	}
	Ref<DataResult> _fail_read() const { return _fail(report.error, report.message, report.record, report.field); }
	Ref<DataResult> _fail_mapping(const Ref<DataResult> &p_mapped, int64_t p_record, bool p_is_value) const;
	Ref<DataResult> _open(const String &p_path);
	Error _read_size(int64_t &r_size);
	Ref<DataResult> _read_record(Dictionary &r_record);
	Ref<DataResult> _check_single();
	Ref<DataResult> _fill_object(const Variant &p_record, const Variant &p_target);
	void _count_warnings(const PackedStringArray &p_warnings);

public:
	bool is_list() const { return list; }
	PackedStringArray get_warnings() const;
	// The one line that a call without `try_` prints, or an empty text.
	String get_doubt() const;
	bool can_build_on_worker() const;

	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override;
	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override;
	virtual Ref<DataResult> fill_target(const DataJob &p_job) override;

	// `p_type` is the target with `p_into`. Without a path the bytes are read.
	BSONReadFormat(const Ref<BSONOptions> &p_options, const Variant &p_type, bool p_into, const String *p_path, const PackedByteArray &p_bytes = PackedByteArray());
};

BSONReadFormat::BSONReadFormat(const Ref<BSONOptions> &p_options, const Variant &p_type, bool p_into, const String *p_path, const PackedByteArray &p_bytes) :
		options(p_options), place(p_path ? vformat("Loading \"%s\" failed: ", *p_path) : String("Loading BSON failed: ")) {
	if (p_path == nullptr) {
		bytes = p_bytes;
		length = bytes.size();
	}
	target_type = p_into ? p_type.get_type() : Variant::NIL;
	list = p_type.get_type() == Variant::ARRAY || (!p_into && p_type.get_type() == Variant::INT && int64_t(p_type) == Variant::ARRAY);
	if (list) {
		const Array target = p_type.get_type() == Variant::ARRAY ? Array(p_type) : Array();
		const Variant::Type element = Variant::Type(target.get_typed_builtin());
		if (element == Variant::NIL) {
			value_rule = VALUE_RULE_ALL;
		} else if (element == Variant::OBJECT) {
			const Ref<Script> script = target.get_typed_script(); // A null Object for a native class.
			type = script.is_valid() ? Variant(script) : Variant(String(target.get_typed_class_name()));
			// A converter may have made a plain value of the object.
			keeps_owner = DataMapper::get_singleton()->has_converter(type);
			value_rule = keeps_owner ? VALUE_RULE_EACH : VALUE_RULE_NEVER;
		} else {
			type = element;
			value_rule = element == Variant::DICTIONARY ? VALUE_RULE_NEVER : VALUE_RULE_EACH;
		}
	} else if (target_type == Variant::DICTIONARY) {
		const Dictionary target = p_type;
		Dictionary prototype;
		prototype.set_typed(target.get_key_type(), target.get_value_type());
		type = prototype;
	} else if (!p_into) {
		type = p_type;
	}
}

// The mapper names a place inside of the value, `weapon.owner`.
Ref<DataResult> BSONReadFormat::_fail_mapping(const Ref<DataResult> &p_mapped, int64_t p_record, bool p_is_value) const {
	String field = p_mapped->get_error_variable();
	if (p_is_value) {
		field = String(BSONSerializer::VALUE_FIELD) + (field.is_empty() || field.begins_with("[") ? "" : ".") + field;
	}
	const String record = vformat("Record %d", p_record) + (field.is_empty() ? String() : vformat(", field \"%s\"", field));
	return _fail(p_mapped->get_error(), record + ": " + p_mapped->get_error_message(), p_record, field);
}

Ref<DataResult> BSONReadFormat::_open(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return _fail(ERR_FILE_NOT_FOUND, "The file does not exist.");
	}
	Error open_error = OK;
	file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (file.is_null()) {
		return _fail(open_error == OK ? ERR_FILE_CANT_OPEN : open_error, "The file cannot be opened.");
	}
	length = file->get_length();
	return Ref<DataResult>();
}

// The size of the next record. Of a file its first 4 bytes are in `buffer` then.
Error BSONReadFormat::_read_size(int64_t &r_size) {
	const int64_t left = length - position;
	report.offset = position;
	if (file.is_null()) {
		return BSONRecord::get_size(bytes.ptr() + position, left, report, r_size);
	}
	buffer.resize_uninitialized(4);
	file->get_buffer(buffer.ptr(), MIN(left, int64_t(4)));
	return BSONRecord::get_size(buffer.ptr(), left, report, r_size);
}

Ref<DataResult> BSONReadFormat::_read_record(Dictionary &r_record) {
	int64_t size = 0;
	if (_read_size(size) != OK) {
		return _fail_read();
	}
	const uint8_t *from = nullptr;
	if (file.is_null()) {
		from = bytes.ptr() + position;
	} else {
		buffer.resize_uninitialized(size);
		if (file->get_buffer(buffer.ptr() + 4, size - 4) != uint64_t(size - 4)) {
			return _fail(ERR_FILE_CANT_READ, vformat("Record %d, byte %d: The file cannot be read.", report.record, position), report.record);
		}
		from = buffer.ptr();
	}
	if (BSONRecord::read(from, size, report, r_record, size) != OK) {
		return _fail_read();
	}
	position += size;
	report.record++;
	return Ref<DataResult>();
}

// After the first record: an error when more follow, with their number.
Ref<DataResult> BSONReadFormat::_check_single() {
	if (position == length) {
		return Ref<DataResult>();
	}
	while (position < length) {
		int64_t size = 0;
		if (_read_size(size) != OK) {
			return _fail_read();
		}
		position += size;
		report.record++;
		if (file.is_valid()) {
			file->seek(position);
		}
	}
	return _fail(ERR_INVALID_DATA, vformat(target_type == Variant::NIL ? "%d records, pass [] as the type for a list." : "%d records, pass a list as the target.", report.record - 1));
}

Ref<DataResult> BSONReadFormat::read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) {
	if (length < 0) {
		const Ref<DataResult> failure = _open(p_job.files[0].path);
		if (failure.is_valid()) {
			return failure;
		}
	}
	if (!list && length == 0) {
		return _fail(ERR_INVALID_DATA, "0 bytes hold no record. Only a list can be empty.");
	}
	r_block.byte_start = position;
	r_block.first_line = int32_t(MIN(report.record, int64_t(INT32_MAX)));
	while (position < length && uint64_t(position - r_block.byte_start) < p_max_bytes) {
		Dictionary record;
		Ref<DataResult> failure = _read_record(record);
		if (failure.is_null() && !list) {
			failure = _check_single();
		}
		if (failure.is_valid()) {
			return failure;
		}
		r_block.records.push_back(record);
	}
	r_block.byte_end = position;
	r_last = position == length;
	if (r_last) {
		file.unref(); // A save may replace it now.
	}
	return Ref<DataResult>();
}

void BSONReadFormat::_count_warnings(const PackedStringArray &p_warnings) {
	for (const String &warning : p_warnings) { // `variable "x" missing in 1 records`
		const int split = warning.rfind(" in ");
		mapper_warnings[split < 0 ? warning : warning.substr(0, split)] += split < 0 ? 0 : warning.substr(split + 4).to_int();
	}
}

PackedStringArray BSONReadFormat::get_warnings() const {
	constexpr int MAX_WARNINGS = 100; // Like the mapper in one call.
	PackedStringArray texts;
	if (length == 0) {
		texts.push_back("0 bytes, loaded as an empty list");
	}
	texts.append_array(report.get_warnings());
	int count = 0;
	for (const KeyValue<String, int> &warning : mapper_warnings) {
		if (count++ == MAX_WARNINGS) {
			texts.push_back(vformat("%d more", int(mapper_warnings.size()) - MAX_WARNINGS));
			break;
		}
		texts.push_back(warning.value > 0 ? vformat("%s in %d records", warning.key, warning.value) : warning.key);
	}
	return texts;
}

String BSONReadFormat::get_doubt() const {
	if (length != 0 && report.double_field_count == 0) {
		return String();
	}
	return get_warnings()[0] + (report.double_field_count > 1 ? vformat(", and %d more", report.double_field_count - 1) : String());
}

// Nodes and classes with a converter are built on the main thread.
bool BSONReadFormat::can_build_on_worker() const {
	const Ref<Script> script = type;
	const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(type.get_type() == Variant::STRING ? String(type) : String());
	return options->is_build_on_worker() && list && !keeps_owner && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node")));
}

Ref<DataResult> BSONReadFormat::build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) {
	const Dictionary record = p_block.records[p_record];
	const Variant *value = value_rule != VALUE_RULE_NEVER && record.size() == 1 ? record.getptr(BSONSerializer::VALUE_FIELD) : nullptr;
	// A plain Dictionary in `value` would be saved as a record of its own and lose the field: the records stay.
	const bool is_record = value != nullptr && value_rule == VALUE_RULE_ALL && value->get_type() == Variant::DICTIONARY && !BSONRecord::is_mark(*value);
	only_values = only_values && value != nullptr && !is_record;
	if (type.get_type() == Variant::NIL) {
		r_object = record;
		return Ref<DataResult>();
	}
	const Ref<DataResult> mapped = DataMapper::get_singleton()->from_values_for_load(value != nullptr ? *value : Variant(record), type, options->get_mapping(), BSONRecord::open_record);
	if (!mapped->is_ok()) {
		return _fail_mapping(mapped, int64_t(p_block.first_line) + p_record, value != nullptr);
	}
	_count_warnings(mapped->get_warnings());
	r_object = mapped->get_value();
	if (list && !keeps_owner) {
		built_objects.add(r_object);
	}
	return Ref<DataResult>();
}

// When a value does not fit, the variables that were set already get their old values back.
Ref<DataResult> BSONReadFormat::_fill_object(const Variant &p_record, const Variant &p_target) {
	LocalVector<PropertyInfo> properties;
	LocalVector<Variant> old_values;
	if (const Object *object = p_target.get_validated_object()) {
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &property : properties) {
			old_values.push_back(object->get(property.name));
		}
	}
	const Ref<DataResult> mapped = DataMapper::get_singleton()->from_values_for_load_into(p_record, p_target, options->get_mapping(), BSONRecord::open_record);
	if (mapped->is_ok()) {
		_count_warnings(mapped->get_warnings());
		return Ref<DataResult>();
	}
	Object *object = p_target.get_validated_object();
	for (uint32_t i = 0; object != nullptr && i < properties.size(); i++) {
		if (!object->get(properties[i].name).identity_compare(old_values[i])) {
			object->set(properties[i].name, old_values[i]);
		}
	}
	return _fail_mapping(mapped, 1, false);
}

Ref<DataResult> BSONReadFormat::fill_target(const DataJob &p_job) {
	Array built = p_job.built;
	if (target_type == Variant::OBJECT) {
		const Ref<DataResult> failure = _fill_object(built[0], p_job.target);
		if (failure.is_valid()) {
			return failure;
		}
	} else {
		if (value_rule == VALUE_RULE_ALL && only_values) {
			for (int i = 0; i < built.size(); i++) {
				built[i] = Dictionary(built[i])[BSONSerializer::VALUE_FIELD];
			}
		}
		const Ref<DataResult> filled = DataFormat::fill_target(p_job);
		if (filled.is_valid() && !filled->is_ok()) {
			return _fail(filled->get_error(), filled->get_error_message());
		}
	}
	built_objects.keep();
	return DataResult::create(p_job.target, OK, String(), 0, 0, String(), get_warnings());
}

// The steps of the background load, all at once. `p_type` is the target with `p_into`.
static Ref<DataResult> _bson_run(BSONReadFormat &p_format, const Variant &p_type, bool p_into, const String *p_path) {
	DataJob job;
	if (p_path != nullptr) {
		job.files.push_back({ *p_path, String() });
	}
	if (p_into) {
		if (p_type.get_type() != Variant::ARRAY && p_type.get_type() != Variant::DICTIONARY && p_type.get_validated_object() == nullptr) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The target is no list, Dictionary or object.");
		}
		job.target = p_type;
	} else if (p_format.is_list()) {
		Array target;
		if (p_type.get_type() == Variant::ARRAY) {
			target.set_typed(Array(p_type).get_element_type());
		}
		job.target = target;
	}
	Array built;
	bool last = false;
	while (!last) {
		DataBlock block;
		Ref<DataResult> failure = p_format.read_block(job, DataRequests::BLOCK_SIZE, block, last);
		for (int i = 0; failure.is_null() && i < block.records.size(); i++) {
			Variant value;
			failure = p_format.build_record(job, block, i, value);
			built.push_back(value);
		}
		if (failure.is_valid()) {
			return failure;
		}
	}
	if (!p_into && !p_format.is_list()) {
		return DataResult::create(built[0], OK, String(), 0, 0, String(), p_format.get_warnings());
	}
	job.built = built;
	return p_format.fill_target(job);
}

static Ref<DataResult> _bson_load(const String *p_path, const PackedByteArray &p_bytes, const Variant &p_type, bool p_into, const Ref<BSONOptions> &p_options, bool p_print) {
	BSONReadFormat format(BSONOptions::resolve(p_options), p_type, p_into, p_path, p_bytes);
	const Ref<DataResult> result = _bson_run(format, p_type, p_into, p_path);
	if (p_print && !result->is_ok()) {
		ERR_PRINT(result->get_error_message());
	} else if (p_print && !format.get_doubt().is_empty()) {
		WARN_PRINT((p_path != nullptr ? vformat("Loading \"%s\": ", *p_path) : String("Loading BSON: ")) + format.get_doubt() + ".");
	}
	return result;
}

Variant BSONDeserializer::deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BSONOptions> &p_options) {
	return _bson_load(nullptr, p_bytes, p_type, false, p_options, true)->get_value();
}

Variant BSONDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BSONOptions> &p_options) {
	return _bson_load(&p_path, PackedByteArray(), p_type, false, p_options, true)->get_value();
}

Error BSONDeserializer::deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BSONOptions> &p_options) {
	return _bson_load(nullptr, p_bytes, p_target, true, p_options, true)->get_error();
}

Error BSONDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BSONOptions> &p_options) {
	return _bson_load(&p_path, PackedByteArray(), p_target, true, p_options, true)->get_error();
}

Ref<DataResult> BSONDeserializer::try_deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BSONOptions> &p_options) {
	return _bson_load(nullptr, p_bytes, p_type, false, p_options, false);
}

Ref<DataResult> BSONDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BSONOptions> &p_options) {
	return _bson_load(&p_path, PackedByteArray(), p_type, false, p_options, false);
}

Ref<DataResult> BSONDeserializer::try_deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BSONOptions> &p_options) {
	return _bson_load(nullptr, p_bytes, p_target, true, p_options, false);
}

Ref<DataResult> BSONDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BSONOptions> &p_options) {
	return _bson_load(&p_path, PackedByteArray(), p_target, true, p_options, false);
}

Ref<LoadRequest> BSONDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BSONOptions> &p_options) {
	const Ref<BSONOptions> options = BSONOptions::copy_for_request(p_options);
	BSONReadFormat *format = memnew(BSONReadFormat(options, p_target, true, &p_path));
	const bool build_on_worker = format->can_build_on_worker();
	return DataRequests::start_read(format, { p_path }, p_target, options, Ref<DataLayout>(), build_on_worker);
}

void BSONDeserializer::_bind_methods() {
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("deserialize", "bytes", "type", "options"), &BSONDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &BSONDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("deserialize_into", "bytes", "target", "options"), &BSONDeserializer::deserialize_into, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &BSONDeserializer::deserialize_from_file_into, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("try_deserialize", "bytes", "type", "options"), &BSONDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &BSONDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("try_deserialize_into", "bytes", "target", "options"), &BSONDeserializer::try_deserialize_into, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &BSONDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<BSONOptions>()));
	ClassDB::bind_static_method("BSONDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &BSONDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<BSONOptions>()));
}
