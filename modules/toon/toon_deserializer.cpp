/**************************************************************************/
/*  toon_deserializer.cpp                                                 */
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

#include "toon_deserializer.h"

#include "toon_reader.h"

#include "core/io/data_layout.h"
#include "core/io/data_mapper.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/variant/container_type_validate.h"
#include "scene/main/load_request_data.h"

// The result of a later step with the warnings of the reading in front. `p_line`: when its error has no line of its own.
static Ref<DataResult> _toon_load_result(const Ref<DataResult> &p_result, int p_line, const PackedStringArray &p_warnings) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	if (p_result->is_ok()) {
		return DataResult::create(p_result->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line() > 0 ? p_result->get_error_line() : p_line, p_result->get_error_column(), p_result->get_error_variable(), warnings);
}

static String _toon_load_place(const PackedStringArray &p_parts) {
	return p_parts.is_empty() ? String() : vformat(" (%s)", String(", ").join(p_parts));
}

static void _toon_load_print_error(const Ref<DataResult> &p_result, const String &p_path) {
	PackedStringArray place;
	if (!p_path.is_empty() && !p_result->get_error_message().contains(p_path)) {
		place.push_back(p_path);
	}
	if (p_result->get_error_line() > 0) {
		place.push_back(vformat("line %d", p_result->get_error_line()));
	}
	if (!p_result->get_error_variable().is_empty()) {
		place.push_back(p_result->get_error_variable());
	}
	ERR_PRINT(vformat("TOONDeserializer: %s%s", p_result->get_error_message(), _toon_load_place(place)));
}

// One line for a load that worked although data changed: a wrong number of rows, a rounded number. Every other warning stands
// only in the DataResult.
static void _toon_load_print_warning(const Ref<TOONReader> &p_reader, const String &p_path) {
	if (p_reader->get_warning_count() == 0) {
		return;
	}
	PackedStringArray place;
	if (!p_path.is_empty()) {
		place.push_back(p_path);
	}
	if (p_reader->get_warning_count() > 1) {
		place.push_back(vformat("%d more", p_reader->get_warning_count() - 1));
	}
	WARN_PRINT(vformat("TOONDeserializer: %s%s", p_reader->get_warnings()[0], _toon_load_place(place)));
}

// Fills an object. When a value does not fit, the variables that were set already get their old values back.
static Ref<DataResult> _toon_load_object(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_mapping) {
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

// The type of the elements of a typed list or dictionary for DataMapper; null when it is not typed.
static Variant _toon_load_element_type(const ContainerType &p_type) {
	if (p_type.variant_type != Variant::OBJECT) {
		return p_type.variant_type == Variant::NIL ? Variant() : Variant(int(p_type.variant_type));
	}
	return p_type.script.is_valid() ? Variant(p_type.script) : Variant(String(p_type.class_name));
}

// A load into a target: the whole file is one block. The records are the elements of a list or the entries of a dictionary, built
// one by one; for an object the whole value is one record. Used by a request, and by a direct call in one go.
class TOONReadFormat : public DataFormat {
	static constexpr int MAX_WARNINGS = 100; // Like the mapper in one call.

	Ref<TOONOptions> options;
	Ref<TOONReader> reader; // Once the block is read only for the lines and the warnings.
	Variant::Type target_type = Variant::NIL;
	Variant element_type;
	Variant record_type; // An element of the list, or an empty dictionary typed like the target. Null: plain values.
	bool has_converter = false; // It may return an object that belongs to the game.
	bool is_request = false;
	DataBuiltObjects built_objects; // Nodes: freed when the target does not take them.
	HashMap<String, int> warnings; // Of all records, with their number.

	void _count_warnings(const PackedStringArray &p_warnings) {
		for (const String &warning : p_warnings) { // `variable "x" missing in 1 records`
			const int split = warning.rfind(" in ");
			warnings[split < 0 ? warning : warning.substr(0, split)] += split < 0 ? 0 : warning.substr(split + 4).to_int();
		}
	}

	PackedStringArray _get_warnings() const {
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

	Ref<DataResult> _fill(const DataJob &p_job) {
		Array built = p_job.built;
		if (target_type == Variant::OBJECT) {
			return _toon_load_object(built[0], p_job.target, options->get_mapping());
		}
		if (target_type == Variant::DICTIONARY) {
			Dictionary merged;
			for (const Variant &entry : built) {
				merged.merge(entry, true);
			}
			built.clear();
			built.push_back(merged);
		}
		const Ref<DataResult> failed = DataFormat::fill_target(p_job);
		if (failed.is_valid()) {
			return failed;
		}
		built_objects.keep();
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), _get_warnings());
	}

public:
	// Nodes and classes with a converter are built on the main thread.
	bool can_build_on_worker() const {
		const Ref<Script> script = element_type;
		const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(element_type.get_type() == Variant::STRING ? String(element_type) : String());
		return options->is_build_on_worker() && !has_converter && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node")));
	}

	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		r_last = true;
		if (reader.is_null()) {
			reader = TOONReader::open(p_job.files[0].path, options); // Has closed the file already.
		}
		const Ref<DataResult> read = reader->get_result();
		if (!read->is_ok()) {
			return read;
		}
		Variant values = reader->get_value(target_type == Variant::ARRAY);
		reader->close(); // Lets go of the values.
		r_block.byte_end = p_job.byte_size;
		if (target_type == Variant::OBJECT) {
			r_block.records.push_back(values);
			return read;
		}
		if (values.get_type() != target_type) {
			// A list may come as one text or as null. Else the error of the mapper.
			const Ref<DataResult> converted = DataMapper::get_singleton()->try_from_values(values, int(target_type));
			if (!converted->is_ok()) {
				return _toon_load_result(converted, reader->get_value_line(), read->get_warnings());
			}
			values = converted->get_value();
		}
		if (target_type == Variant::ARRAY) {
			r_block.records = values;
			return read;
		}
		const Dictionary entries = values;
		for (const KeyValue<Variant, Variant> &kv : entries) {
			r_block.records.push_back(Dictionary{ { kv.key, kv.value } });
		}
		return read;
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		if (record_type.get_type() == Variant::NIL) {
			return DataFormat::build_record(p_job, p_block, p_record, r_object);
		}
		const Ref<DataResult> built = DataMapper::get_singleton()->try_from_values(p_block.records[p_record], record_type, options->get_mapping());
		const bool is_list = target_type == Variant::ARRAY;
		if (!built->is_ok()) {
			String variable = built->get_error_variable();
			if (is_list) { // The place in the list stands in front: `[1].price`.
				variable = vformat("[%d]", p_record) + (variable.is_empty() || variable.begins_with("[") ? variable : "." + variable);
			}
			return DataResult::create(Variant(), built->get_error(), built->get_error_message(), reader->get_record_line(p_record, is_list), 0, variable);
		}
		_count_warnings(built->get_warnings());
		r_object = built->get_value();
		if (!has_converter) {
			built_objects.add(is_list ? r_object : Dictionary(r_object).get_value_at_index(0));
		}
		return Ref<DataResult>();
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		const Ref<DataResult> filled = _toon_load_result(_fill(p_job), reader->get_value_line(), PackedStringArray());
		if (is_request && filled->is_ok()) {
			_toon_load_print_warning(reader, p_job.files[0].path);
		}
		return filled;
	}

	// Without a reader it is a request and opens the file of the job. The options are its own copy then.
	TOONReadFormat(const Ref<TOONOptions> &p_options, const Variant &p_target, const Ref<TOONReader> &p_reader = Ref<TOONReader>()) :
			options(p_options), reader(p_reader), target_type(p_target.get_type()), is_request(p_reader.is_null()) {
		if (target_type == Variant::ARRAY) {
			element_type = _toon_load_element_type(Array(p_target).get_element_type());
			record_type = element_type;
		} else if (target_type == Variant::DICTIONARY) {
			const Dictionary target = p_target;
			element_type = _toon_load_element_type(target.get_value_type());
			Dictionary entry;
			entry.set_typed(target.get_key_type(), target.get_value_type());
			record_type = entry;
		}
		has_converter = (element_type.get_type() == Variant::STRING || element_type.get_type() == Variant::OBJECT) && DataMapper::get_singleton()->has_converter(element_type);
	}
};

static Ref<DataResult> _toon_load_into(const Ref<TOONReader> &p_reader, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	if (p_target.get_type() != Variant::ARRAY && p_target.get_type() != Variant::DICTIONARY && p_target.get_validated_object() == nullptr) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The target is no list, dictionary or object.");
	}
	TOONReadFormat format(p_options, p_target, p_reader);
	DataJob job;
	job.target = p_target;
	DataBlock block;
	bool last = false;
	Ref<DataResult> step = format.read_block(job, 0, block, last);
	if (!step->is_ok()) {
		return step;
	}
	const PackedStringArray warnings = step->get_warnings();
	Array built;
	for (int i = 0; i < block.records.size(); i++) {
		Variant object;
		step = format.build_record(job, block, i, object);
		if (step.is_valid()) {
			return _toon_load_result(step, 0, warnings);
		}
		built.push_back(object);
	}
	job.built = built;
	step = _toon_load_result(format.fill_target(job), 0, warnings);
	return step->is_ok() ? DataResult::create(p_target, OK, String(), 0, 0, String(), step->get_warnings()) : step;
}

// `TYPE_ARRAY` or a packed list. Bytes are one text.
static bool _toon_load_is_list(const Variant &p_type) {
	const int64_t type = p_type.get_type() == Variant::INT ? int64_t(p_type) : int64_t(Variant::NIL);
	return type == Variant::ARRAY || (type > Variant::PACKED_BYTE_ARRAY && type <= Variant::PACKED_VECTOR4_ARRAY);
}

static Ref<DataResult> _toon_load_value(const Ref<TOONReader> &p_reader, const Variant &p_type, const Ref<TOONOptions> &p_options) {
	if (p_type.get_type() == Variant::ARRAY) {
		Array list; // The type is only a pattern, it is not filled.
		list.set_typed(Array(p_type).get_element_type());
		return _toon_load_into(p_reader, list, p_options);
	}
	if (p_type.get_type() == Variant::DICTIONARY) {
		const Dictionary pattern = p_type;
		Dictionary dictionary;
		dictionary.set_typed(pattern.get_key_type(), pattern.get_value_type());
		return _toon_load_into(p_reader, dictionary, p_options);
	}
	if (p_reader->get_error() != OK) {
		return p_reader->get_result();
	}
	const bool is_list = _toon_load_is_list(p_type);
	const Variant values = p_reader->get_value(is_list);
	Ref<DataResult> typed;
	if (p_type.get_type() != Variant::NIL && !(p_type.get_type() == Variant::INT && int64_t(p_type) == Variant::NIL)) { // TYPE_NIL is no type either.
		typed = DataMapper::get_singleton()->try_from_values(values, p_type, p_options->get_mapping());
	} else if (p_options->get_layout().is_valid()) {
		typed = p_options->get_layout()->convert_values(values);
	} else {
		return DataResult::create(values, OK, String(), 0, 0, String(), p_reader->get_warnings());
	}
	const String variable = typed->get_error_variable(); // `[2].price`: the line of that element.
	const int record = values.get_type() == Variant::ARRAY && variable.begins_with("[") ? int(variable.substr(1).get_slicec(']', 0).to_int()) : -1;
	return _toon_load_result(typed, p_reader->get_record_line(record, is_list), p_reader->get_warnings());
}

Ref<DataResult> TOONDeserializer::_deserialize(const String *p_path, const String *p_text, const Variant &p_type, const Variant &p_target, bool p_into, const Ref<TOONOptions> &p_options, bool p_print) {
	const Ref<TOONOptions> options = TOONOptions::resolve(p_options);
	const Ref<TOONReader> reader = p_path ? TOONReader::open(*p_path, options) : TOONReader::open_text(*p_text, options);
	const Ref<DataResult> result = p_into ? _toon_load_into(reader, p_target, options) : _toon_load_value(reader, p_type, options);
	if (p_print) {
		const String path = p_path ? *p_path : String();
		if (result->is_ok()) {
			_toon_load_print_warning(reader, path);
		} else {
			_toon_load_print_error(result, path);
		}
	}
	return result;
}

Variant TOONDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<TOONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, p_type, Variant(), false, p_options, true)->get_value();
}

Error TOONDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options, true)->get_error();
}

Variant TOONDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<TOONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, p_type, Variant(), false, p_options, true)->get_value();
}

Error TOONDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options, true)->get_error();
}

Ref<DataResult> TOONDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<TOONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, p_type, Variant(), false, p_options, false);
}

Ref<DataResult> TOONDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	return _deserialize(nullptr, &p_text, Variant(), p_target, true, p_options, false);
}

Ref<DataResult> TOONDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<TOONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, p_type, Variant(), false, p_options, false);
}

Ref<DataResult> TOONDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	return _deserialize(&p_path, nullptr, Variant(), p_target, true, p_options, false);
}

Ref<LoadRequest> TOONDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options) {
	const Ref<TOONOptions> options = TOONOptions::copy_for_request(p_options);
	TOONReadFormat *format = memnew(TOONReadFormat(options, p_target));
	return DataRequests::start_read(format, { p_path }, p_target, options, Ref<DataLayout>(), format->can_build_on_worker());
}

void TOONDeserializer::_bind_methods() {
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("deserialize", "text", "type", "options"), &TOONDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &TOONDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &TOONDeserializer::deserialize_into, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &TOONDeserializer::deserialize_from_file_into, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &TOONDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &TOONDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &TOONDeserializer::try_deserialize_into, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &TOONDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<TOONOptions>()));
	ClassDB::bind_static_method("TOONDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &TOONDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<TOONOptions>()));
}
