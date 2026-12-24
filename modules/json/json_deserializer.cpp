/**************************************************************************/
/*  json_deserializer.cpp                                                 */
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

#include "json_deserializer.h"

#include "json_layout_file.h"
#include "json_reader.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "scene/main/load_request_data.h"

static Ref<DataResult> _with_line(const Ref<DataResult> &p_result, int p_line, const PackedStringArray &p_warnings) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	if (p_result->is_ok()) {
		return DataResult::create(p_result->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line() > 0 ? p_result->get_error_line() : p_line, p_result->get_error_column(), p_result->get_error_variable(), warnings);
}

static Ref<DataResult> _list_error(int p_line) {
	return DataResult::create(Variant(), ERR_INVALID_DATA, "The file holds a list, the target takes one value. Read it into a typed Array.", p_line);
}

// Fills an object. When a value does not fit, the variables that were set already get their old values back.
static Ref<DataResult> _fill_object(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_mapping) {
	LocalVector<PropertyInfo> properties;
	LocalVector<Variant> old_values;
	if (const Object *object = p_target.get_validated_object()) {
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &property : properties) {
			old_values.push_back(object->get(property.name));
		}
	}
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values_into(p_values, p_target, p_mapping);
	Object *object = result->is_ok() ? nullptr : p_target.get_validated_object();
	for (uint32_t idx = 0; object && idx < properties.size(); idx++) {
		if (!object->get(properties[idx].name).identity_compare(old_values[idx])) {
			object->set(properties[idx].name, old_values[idx]);
		}
	}
	return result;
}

// Builds the records of a list for a typed Array, or the entries for a typed Dictionary. The target takes them at the end;
// objects without a reference count (nodes) are freed again when that does not happen.
class JSONRecordBuilder {
	Variant type; // Null: plain values.
	Ref<DataMapperOptions> mapping;
	bool counted = true;
	LocalVector<ObjectID> uncounted;

	void _note(const Variant &p_value) {
		const Object *object = p_value.get_validated_object();
		if (object && !object->is_ref_counted()) {
			uncounted.push_back(object->get_instance_id());
		}
	}

public:
	bool is_plain() const { return type.get_type() == Variant::NIL; }

	Ref<DataResult> build(const Variant &p_record, Variant &r_object) {
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(p_record, type, mapping);
		r_object = result->get_value();
		if (!counted && r_object.get_type() == Variant::DICTIONARY) {
			for (const Variant &value : Dictionary(r_object).values()) {
				_note(value);
			}
		} else if (!counted) {
			_note(r_object);
		}
		return result;
	}

	void keep_objects() { uncounted.clear(); }

	// `p_type`: of one record. `p_object_type`: of the values of an entry; the same as `p_type` for a list.
	JSONRecordBuilder(const Variant &p_type, const Variant &p_object_type, const Ref<DataMapperOptions> &p_mapping) :
			type(p_type), mapping(p_mapping) {
		// A converter may return an object that belongs to the game.
		counted = (p_object_type.get_type() != Variant::STRING && p_object_type.get_type() != Variant::OBJECT) || DataMapper::get_singleton()->has_converter(p_object_type);
	}

	~JSONRecordBuilder() {
		for (const ObjectID &id : uncounted) {
			if (Object *object = ObjectDB::get_instance(id)) {
				memdelete(object);
			}
		}
	}
};

// The type of the elements of a typed container for DataMapper; null when it is not typed.
static Variant _get_element_type(uint32_t p_builtin, const StringName &p_class, const Variant &p_script) {
	if (p_builtin != Variant::OBJECT) {
		return p_builtin == Variant::NIL ? Variant() : Variant(p_builtin);
	}
	// The script is a null Object (not NIL) for a native class.
	const Ref<Script> script = p_script;
	return script.is_valid() ? Variant(script) : Variant(String(p_class));
}

// Nodes and classes with a converter are built on the main thread.
static bool _can_build_on_worker(const Variant &p_type) {
	const Ref<Script> script = p_type;
	const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(p_type.get_type() == Variant::STRING ? String(p_type) : String());
	return !DataMapper::get_singleton()->has_converter(p_type) && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node")));
}

// A load in the background: the worker reads blocks of records, the main thread builds the objects.
class JSONReadFormat : public DataFormat {
	Ref<JSONOptions> options;
	Ref<JSONReader> reader;
	JSONRecordBuilder builder;
	bool list_target = false;
	bool dictionary_target = false;
	// The line of every record of the waiting blocks, by `byte_start`. Only for errors.
	Mutex lines_mutex;
	HashMap<int64_t, PackedInt32Array> lines;
	int value_line = 0;

public:
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		if (reader.is_null()) {
			reader = JSONReader::open(p_job.files[0].path, options);
			value_line = reader->get_line();
			if (reader->get_error() == OK && reader->is_list() && !list_target) {
				return _list_error(value_line);
			}
		} else {
			r_block.byte_start = reader->get_byte_position();
		}
		r_block.first_line = reader->get_line();
		PackedInt32Array block_lines;
		while (!reader->is_eof() && reader->get_byte_position() - r_block.byte_start < int64_t(p_max_bytes)) {
			r_block.records.push_back(reader->read_record());
			block_lines.push_back(reader->get_record_line());
		}
		if (reader->get_error() != OK) {
			return reader->get_result();
		}
		if (list_target && !reader->is_list() && !r_block.records.is_empty()) {
			// A list may come as one text or as null, like the mapper reads it.
			const Variant value = r_block.records[0];
			if (value.get_type() != Variant::NIL && value.get_type() != Variant::STRING) {
				return DataResult::create(Variant(), ERR_INVALID_DATA, "The file holds one value, the target is a list.", value_line);
			}
			r_block.records = value.get_type() == Variant::NIL ? Array() : DataMapper::text_to_list(value);
			block_lines.resize(r_block.records.size());
			block_lines.fill(value_line);
		} else if (dictionary_target && !r_block.records.is_empty() && r_block.records[0].get_type() == Variant::DICTIONARY) {
			// One record per entry: the mapper does not free the nodes of the entries in front of a broken one.
			const Dictionary entries = r_block.records[0];
			r_block.records = Array();
			for (const Variant &key : entries.get_key_list()) {
				Dictionary entry;
				entry[key] = entries[key];
				r_block.records.push_back(entry);
			}
			block_lines.resize(r_block.records.size());
			block_lines.fill(value_line);
		}
		if (!builder.is_plain() && !block_lines.is_empty()) {
			MutexLock lock(lines_mutex);
			lines[r_block.byte_start] = block_lines;
		}
		r_last = reader->is_eof(); // The reader has closed the file then.
		r_block.byte_end = r_last ? reader->get_byte_size() : reader->get_byte_position();
		return r_last ? reader->get_result() : Ref<DataResult>();
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		if (builder.is_plain()) {
			return DataFormat::build_record(p_job, p_block, p_record, r_object);
		}
		const Ref<DataResult> result = builder.build(p_block.records[p_record], r_object);
		const bool last = p_record == p_block.records.size() - 1;
		if (result->is_ok() && !last) {
			return result;
		}
		MutexLock lock(lines_mutex);
		const int line = lines[p_block.byte_start][p_record];
		if (last) {
			lines.erase(p_block.byte_start);
		}
		return _with_line(result, line, PackedStringArray());
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		Ref<DataResult> result;
		if (p_job.target.get_type() == Variant::OBJECT) {
			const Array built = p_job.built;
			result = _with_line(_fill_object(built[0], p_job.target, options->get_mapping()), value_line, PackedStringArray());
		} else {
			if (dictionary_target) {
				Array built = p_job.built;
				Dictionary merged;
				for (const Variant &entry : built) {
					merged.merge(entry, true);
				}
				built.clear();
				built.push_back(merged);
			}
			result = DataFormat::fill_target(p_job);
		}
		if (result.is_null() || result->is_ok()) {
			builder.keep_objects();
		}
		return result;
	}

	JSONReadFormat(const Ref<JSONOptions> &p_options, const Variant &p_type, const Variant &p_object_type, Variant::Type p_target_type) :
			options(p_options), builder(p_type, p_object_type, p_options->get_mapping()), list_target(p_target_type == Variant::ARRAY), dictionary_target(p_target_type == Variant::DICTIONARY) {}
};

Ref<DataResult> JSONDeserializer::_deserialize(const String *p_path, const String *p_text, const Variant &p_type, const Variant &p_target, bool p_into, const Ref<JSONOptions> &p_options) {
	const Ref<JSONOptions> options = JSONOptions::resolve(p_options);
	Ref<JSONReader> reader = p_path ? JSONReader::open(*p_path, options) : JSONReader::open_text(*p_text, options);
	if (reader->get_error() != OK) {
		return reader->get_result();
	}
	DataMapper *mapper = DataMapper::get_singleton();
	const int first_line = reader->get_line();
	// A typed array of objects takes the records one by one: the list never sits in memory twice.
	if (p_into && p_target.get_type() == Variant::ARRAY && reader->is_list()) {
		Array target = p_target;
		if (target.is_typed() && target.get_typed_builtin() == Variant::OBJECT) {
			const Variant type = _get_element_type(target.get_typed_builtin(), target.get_typed_class_name(), target.get_typed_script());
			JSONRecordBuilder builder(type, type, options->get_mapping());
			PackedStringArray warnings;
			Array objects; // The target stays as it is when a record fails.
			while (!reader->is_eof()) {
				const Variant record = reader->read_record();
				if (reader->get_error() != OK) {
					return reader->get_result();
				}
				Variant object;
				const Ref<DataResult> built = builder.build(record, object);
				if (!built->is_ok()) {
					return _with_line(built, reader->get_record_line(), warnings);
				}
				warnings.append_array(built->get_warnings());
				objects.push_back(object);
			}
			if (target.is_read_only()) {
				return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The target list is read-only.");
			}
			target.assign(objects);
			if (target.size() != objects.size()) {
				return DataResult::create(Variant(), ERR_INVALID_DATA, "A value does not fit the type of the target list.");
			}
			builder.keep_objects();
			warnings.append_array(reader->get_warnings());
			return DataResult::create(p_target, OK, String(), 0, 0, String(), warnings);
		}
	}
	Variant plain;
	if (!reader->read_document(plain)) {
		return reader->get_result();
	}
	const PackedStringArray reader_warnings = reader->get_warnings();
	if (p_into || p_type.get_type() != Variant::NIL) {
		Ref<DataResult> built;
		if (!p_into) {
			built = mapper->try_from_values(plain, p_type, options->get_mapping());
		} else if (p_target.get_type() == Variant::OBJECT) {
			built = _fill_object(plain, p_target, options->get_mapping());
		} else {
			built = mapper->try_from_values_into(plain, p_target, options->get_mapping());
		}
		const Variant::Type expected = p_into ? p_target.get_type() : p_type.get_type();
		if (built->get_error() == ERR_INVALID_DATA && built->get_error_variable().is_empty() && plain.get_type() == Variant::ARRAY && expected != Variant::ARRAY && expected != Variant::INT) {
			built = _list_error(first_line);
		}
		return _with_line(built, first_line, reader_warnings);
	}
	// Plain values: typed by the layout of the options, else by the layout file next to the data (the file wins).
	Ref<DataLayout> layout = options->get_layout();
	if (p_path) {
		const Ref<DataResult> from_file = JSONLayoutFile::load(*p_path, options->get_entry_name());
		if (from_file->is_ok()) {
			layout = from_file->get_value();
		} else if (from_file->get_error() != ERR_FILE_NOT_FOUND) {
			return from_file;
		}
	}
	if (layout.is_valid()) {
		return _with_line(layout->convert_values(plain), first_line, reader_warnings);
	}
	return DataResult::create(plain, OK, String(), 0, 0, String(), reader_warnings);
}

Variant JSONDeserializer::_value(const Ref<DataResult> &p_result) {
	ERR_FAIL_COND_V_MSG(!p_result->is_ok(), Variant(), vformat("%s (line %d)", p_result->get_error_message(), p_result->get_error_line()));
	return p_result->get_value();
}

Variant JSONDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<JSONOptions> &p_options) {
	return _value(_deserialize(nullptr, &p_text, p_type, Variant(), false, p_options));
}

Variant JSONDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<JSONOptions> &p_options) {
	return _value(_deserialize(&p_path, nullptr, p_type, Variant(), false, p_options));
}

Error JSONDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<JSONOptions> &p_options) {
	const Ref<DataResult> result = _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), vformat("%s (line %d)", result->get_error_message(), result->get_error_line()));
	return OK;
}

Error JSONDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<JSONOptions> &p_options) {
	const Ref<DataResult> result = _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), vformat("%s (line %d)", result->get_error_message(), result->get_error_line()));
	return OK;
}

Ref<DataResult> JSONDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<JSONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, p_type, Variant(), false, p_options);
}

Ref<DataResult> JSONDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<JSONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, p_type, Variant(), false, p_options);
}

Ref<DataResult> JSONDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<JSONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options);
}

Ref<DataResult> JSONDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<JSONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options);
}

Ref<LoadRequest> JSONDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<JSONOptions> &p_options) {
	const Ref<JSONOptions> options = JSONOptions::copy_for_request(p_options);
	Variant type; // Of one record. An object is filled in the last step, from plain values.
	Variant element_type;
	if (p_target.get_type() == Variant::ARRAY) {
		const Array target = p_target;
		element_type = _get_element_type(target.get_typed_builtin(), target.get_typed_class_name(), target.get_typed_script());
		type = element_type;
	} else if (p_target.get_type() == Variant::DICTIONARY) {
		const Dictionary target = p_target;
		element_type = _get_element_type(target.get_typed_value_builtin(), target.get_typed_value_class_name(), target.get_typed_value_script());
		Dictionary prototype;
		prototype.set_typed(target.get_key_type(), target.get_value_type());
		type = prototype;
	}
	const bool build_on_worker = options->is_build_on_worker() && _can_build_on_worker(element_type);
	return DataRequests::start_read(memnew(JSONReadFormat(options, type, element_type, p_target.get_type())), { p_path }, p_target, options, Ref<DataLayout>(), build_on_worker);
}

Ref<DataLayout> JSONDeserializer::load_layout(const String &p_data_path, const String &p_table) {
	const Ref<DataResult> result = JSONLayoutFile::load(p_data_path, p_table);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), Ref<DataLayout>(), result->get_error_message());
	return result->get_value();
}

Ref<DataResult> JSONDeserializer::try_load_layout(const String &p_data_path, const String &p_table) {
	return JSONLayoutFile::load(p_data_path, p_table);
}

void JSONDeserializer::_bind_methods() {
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("deserialize", "text", "type", "options"), &JSONDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &JSONDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &JSONDeserializer::deserialize_into, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &JSONDeserializer::deserialize_from_file_into, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &JSONDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &JSONDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &JSONDeserializer::try_deserialize_into, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &JSONDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &JSONDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("load_layout", "data_path", "table"), &JSONDeserializer::load_layout, DEFVAL(String()));
	ClassDB::bind_static_method("JSONDeserializer", D_METHOD("try_load_layout", "data_path", "table"), &JSONDeserializer::try_load_layout, DEFVAL(String()));
}
