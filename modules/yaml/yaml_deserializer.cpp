/**************************************************************************/
/*  yaml_deserializer.cpp                                                 */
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

#include "yaml_deserializer.h"

#include "yaml_layout_file.h"
#include "yaml_reader.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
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

// The line of the record that an error of the mapper names (`[2].price`, `[sword].price`), else the line of the whole value.
static int _find_line(const Ref<YAMLReader> &p_reader, const Variant &p_values, const Ref<DataResult> &p_result) {
	const String variable = p_result->get_error_variable();
	int found = -1;
	if (variable.begins_with("[") && p_values.get_type() == Variant::ARRAY) {
		found = variable.substr(1).get_slicec(']', 0).to_int();
	} else if (variable.begins_with("[") && p_values.get_type() == Variant::DICTIONARY) {
		int idx = 0;
		int length = -1;
		for (const Variant &key : Dictionary(p_values).get_key_list()) {
			const String text = key;
			if (text.length() > length && variable.begins_with("[" + text + "]")) { // A key may hold a bracket.
				found = idx;
				length = text.length();
			}
			idx++;
		}
	}
	return p_reader->get_record_line(found);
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

// Builds the records of a file for a list or a dictionary. The target takes them at the end; objects without a reference
// count (nodes) are freed again when that does not happen.
class YAMLRecordBuilder {
	static constexpr int MAX_WARNINGS = 100; // Like the mapper in one call.

	Variant type; // An element of the list, or an empty dictionary typed like the target. Null: plain values.
	Ref<DataMapperOptions> mapping;
	bool counted = true;
	LocalVector<ObjectID> uncounted;
	HashMap<String, int> warnings; // With the number of records.

	void _count_warnings(const PackedStringArray &p_warnings) {
		for (const String &warning : p_warnings) { // `variable "x" missing in 1 records`
			const int split = warning.rfind(" in ");
			warnings[split < 0 ? warning : warning.substr(0, split)] += split < 0 ? 0 : warning.substr(split + 4).to_int();
		}
	}

public:
	// The place of a list record is in front of the variable of an error. `p_line` is the first line of the record.
	Ref<DataResult> build(const Variant &p_record, int p_index, int p_line, Variant &r_object) {
		if (type.get_type() == Variant::NIL) {
			r_object = p_record;
			return Ref<DataResult>();
		}
		const bool is_entry = type.get_type() == Variant::DICTIONARY;
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(p_record, type, mapping);
		if (!result->is_ok()) {
			String variable = result->get_error_variable();
			if (!is_entry) {
				variable = vformat("[%d]", p_index) + (variable.is_empty() || variable.begins_with("[") ? variable : "." + variable);
			}
			return DataResult::create(Variant(), result->get_error(), result->get_error_message(), p_line, 0, variable);
		}
		_count_warnings(result->get_warnings());
		r_object = result->get_value();
		if (!counted) {
			const Variant value = is_entry ? Dictionary(r_object).get_value_at_index(0) : r_object;
			const Object *object = value.get_validated_object();
			if (object && !object->is_ref_counted()) {
				uncounted.push_back(object->get_instance_id());
			}
		}
		return Ref<DataResult>();
	}

	void keep_objects() { uncounted.clear(); }

	PackedStringArray get_warnings() const {
		PackedStringArray texts;
		for (const KeyValue<String, int> &warning : warnings) {
			if (texts.size() == MAX_WARNINGS) {
				texts.push_back(vformat("%d more", int(warnings.size()) - MAX_WARNINGS));
				break;
			}
			texts.push_back(warning.value > 0 ? vformat("%s in %d records", warning.key, warning.value) : warning.key);
		}
		return texts;
	}

	YAMLRecordBuilder(const Variant &p_type, const Variant &p_object_type, const Ref<DataMapperOptions> &p_mapping) :
			type(p_type), mapping(p_mapping) {
		// A converter may return an object that belongs to the game.
		counted = (p_object_type.get_type() != Variant::STRING && p_object_type.get_type() != Variant::OBJECT) || DataMapper::get_singleton()->has_converter(p_object_type);
	}

	~YAMLRecordBuilder() {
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

// A load in the background: the worker parses the whole file into one block, the main thread builds its objects. The
// records are the elements of a list or the entries of a dictionary; for an object the whole value is one record.
class YAMLReadFormat : public DataFormat {
	Ref<YAMLOptions> options;
	YAMLRecordBuilder builder;
	Variant::Type target_type = Variant::NIL;
	Ref<YAMLReader> reader; // Only for the lines of errors once the block is read.

public:
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		r_last = true;
		reader = YAMLReader::open(p_job.files[0].path, options); // Has closed the file already.
		Variant values;
		if (!reader->read_document(values)) {
			return reader->get_result();
		}
		reader->close(); // Lets go of the values.
		r_block.byte_end = p_job.byte_size;
		if (target_type != Variant::ARRAY && target_type != Variant::DICTIONARY) {
			r_block.records.push_back(values);
			return reader->get_result();
		}
		if (values.get_type() != target_type) {
			// A list may come as one text or as null. Else the error of the mapper.
			const Ref<DataResult> converted = DataMapper::get_singleton()->try_from_values(values, target_type);
			if (!converted->is_ok()) {
				return _with_line(converted, reader->get_value_line(), reader->get_warnings());
			}
			values = converted->get_value();
		}
		if (target_type == Variant::ARRAY) {
			r_block.records = values;
			return reader->get_result();
		}
		const Dictionary entries = values;
		for (const Variant &key : entries.get_key_list()) {
			Dictionary entry;
			entry[key] = entries[key];
			r_block.records.push_back(entry);
		}
		return reader->get_result();
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		return builder.build(p_block.records[p_record], p_record, reader->get_record_line(p_record), r_object);
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		Array built = p_job.built;
		if (target_type == Variant::OBJECT) {
			return _with_line(_fill_object(built[0], p_job.target, options->get_mapping()), reader->get_value_line(), PackedStringArray());
		}
		if (target_type == Variant::DICTIONARY) {
			Dictionary merged;
			for (const Variant &entry : built) {
				merged.merge(entry, true);
			}
			built.clear();
			built.push_back(merged);
		}
		const Ref<DataResult> result = DataFormat::fill_target(p_job);
		if (result.is_valid() && !result->is_ok()) {
			return result;
		}
		builder.keep_objects();
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), builder.get_warnings());
	}

	YAMLReadFormat(const Ref<YAMLOptions> &p_options, const Variant &p_type, const Variant &p_object_type, Variant::Type p_target_type) :
			options(p_options), builder(p_type, p_object_type, p_options->get_mapping()), target_type(p_target_type) {}
};

Ref<DataResult> YAMLDeserializer::_deserialize(const String *p_path, const String *p_text, const Variant &p_type, const Variant &p_target, bool p_into, const Ref<YAMLOptions> &p_options) {
	const Ref<YAMLOptions> options = YAMLOptions::resolve(p_options);
	Ref<YAMLReader> reader = p_path ? YAMLReader::open(*p_path, options) : YAMLReader::open_text(*p_text, options);
	if (reader->get_error() != OK) {
		return reader->get_result();
	}
	DataMapper *mapper = DataMapper::get_singleton();
	// A typed array of objects takes the records one by one: the list never sits in memory twice.
	if (p_into && p_target.get_type() == Variant::ARRAY && reader->is_list()) {
		Array target = p_target;
		if (target.is_typed() && target.get_typed_builtin() == Variant::OBJECT) {
			const Variant type = _get_element_type(target.get_typed_builtin(), target.get_typed_class_name(), target.get_typed_script());
			YAMLRecordBuilder builder(type, type, options->get_mapping());
			Array objects; // The target stays as it is when a record fails.
			while (!reader->is_eof()) {
				const Variant record = reader->read_record();
				if (reader->get_error() != OK) {
					return reader->get_result();
				}
				Variant object;
				const Ref<DataResult> failed = builder.build(record, objects.size(), reader->get_record_line(objects.size()), object);
				if (failed.is_valid()) {
					return failed;
				}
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
			PackedStringArray warnings = builder.get_warnings();
			warnings.append_array(reader->get_warnings());
			return DataResult::create(p_target, OK, String(), 0, 0, String(), warnings);
		}
	}
	Variant plain;
	if (!reader->read_document(plain)) {
		return reader->get_result();
	}
	const PackedStringArray reader_warnings = reader->get_warnings();
	if (p_into) {
		const Ref<DataResult> filled = p_target.get_type() == Variant::OBJECT ? _fill_object(plain, p_target, options->get_mapping()) : mapper->try_from_values_into(plain, p_target, options->get_mapping());
		return _with_line(filled, _find_line(reader, plain, filled), reader_warnings);
	}
	if (p_type.get_type() != Variant::NIL) {
		const Ref<DataResult> typed = mapper->try_from_values(plain, p_type, options->get_mapping());
		return _with_line(typed, _find_line(reader, plain, typed), reader_warnings);
	}
	// Plain values: typed by the layout of the options, else by the layout file next to the data (the file wins).
	Ref<DataLayout> layout = options->get_layout();
	if (p_path) {
		const Ref<DataResult> from_file = YAMLLayoutFile::load(*p_path, options->get_entry_name());
		if (from_file->is_ok()) {
			layout = from_file->get_value();
		} else if (from_file->get_error() != ERR_FILE_NOT_FOUND) {
			return from_file;
		}
	}
	if (layout.is_valid()) {
		const Ref<DataResult> typed = layout->convert_values(plain);
		return _with_line(typed, _find_line(reader, plain, typed), reader_warnings);
	}
	return DataResult::create(plain, OK, String(), 0, 0, String(), reader_warnings);
}

Variant YAMLDeserializer::_value(const Ref<DataResult> &p_result) {
	ERR_FAIL_COND_V_MSG(!p_result->is_ok(), Variant(), vformat("%s (line %d)", p_result->get_error_message(), p_result->get_error_line()));
	return p_result->get_value();
}

Variant YAMLDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<YAMLOptions> &p_options) {
	return _value(_deserialize(nullptr, &p_text, p_type, Variant(), false, p_options));
}

Variant YAMLDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<YAMLOptions> &p_options) {
	return _value(_deserialize(&p_path, nullptr, p_type, Variant(), false, p_options));
}

Error YAMLDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	const Ref<DataResult> result = _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), vformat("%s (line %d)", result->get_error_message(), result->get_error_line()));
	return OK;
}

Error YAMLDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	const Ref<DataResult> result = _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), result->get_error(), vformat("%s (line %d)", result->get_error_message(), result->get_error_line()));
	return OK;
}

Ref<DataResult> YAMLDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<YAMLOptions> &p_options) {
	return _deserialize(nullptr, &p_text, p_type, Variant(), false, p_options);
}

Ref<DataResult> YAMLDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<YAMLOptions> &p_options) {
	return _deserialize(&p_path, nullptr, p_type, Variant(), false, p_options);
}

Ref<DataResult> YAMLDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	return _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options);
}

Ref<DataResult> YAMLDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	return _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options);
}

Ref<LoadRequest> YAMLDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<YAMLOptions> &p_options) {
	const Ref<YAMLOptions> options = YAMLOptions::copy_for_request(p_options);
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
	return DataRequests::start_read(memnew(YAMLReadFormat(options, type, element_type, p_target.get_type())), { p_path }, p_target, options, Ref<DataLayout>(), build_on_worker);
}

Ref<DataLayout> YAMLDeserializer::load_layout(const String &p_data_path, const String &p_table) {
	const Ref<DataResult> result = YAMLLayoutFile::load(p_data_path, p_table);
	ERR_FAIL_COND_V_MSG(!result->is_ok(), Ref<DataLayout>(), result->get_error_message());
	return result->get_value();
}

Ref<DataResult> YAMLDeserializer::try_load_layout(const String &p_data_path, const String &p_table) {
	return YAMLLayoutFile::load(p_data_path, p_table);
}

void YAMLDeserializer::_bind_methods() {
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("deserialize", "text", "type", "options"), &YAMLDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &YAMLDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &YAMLDeserializer::deserialize_into, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &YAMLDeserializer::deserialize_from_file_into, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &YAMLDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &YAMLDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &YAMLDeserializer::try_deserialize_into, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &YAMLDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &YAMLDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<YAMLOptions>()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("load_layout", "data_path", "table"), &YAMLDeserializer::load_layout, DEFVAL(String()));
	ClassDB::bind_static_method("YAMLDeserializer", D_METHOD("try_load_layout", "data_path", "table"), &YAMLDeserializer::try_load_layout, DEFVAL(String()));
}
