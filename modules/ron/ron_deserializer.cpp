/**************************************************************************/
/*  ron_deserializer.cpp                                                  */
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

#include "ron_deserializer.h"

#include "ron_file.h"
#include "ron_forms.h"
#include "ron_marks.h"
#include "ron_parser.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "scene/main/load_request_data.h"

static Ref<DataResult> _ron_fail(Error p_error, const String &p_message, int p_line = 0, int p_column = 0) {
	return DataResult::create(Variant(), p_error, p_message, p_line, p_column);
}

// Reads a text. Null: it went well.
static Ref<DataResult> _ron_parse(const String &p_text, RONParser::ParseResult &r_parsed) {
	RONParser::parse(p_text, r_parsed);
	return r_parsed.error == OK ? Ref<DataResult>() : _ron_fail(r_parsed.error, r_parsed.message, r_parsed.line, r_parsed.column);
}

// Reads a file and closes it. Null: it went well.
static Ref<DataResult> _ron_parse_file(const String &p_path, RONParser::ParseResult &r_parsed) {
	if (!FileAccess::exists(p_path)) {
		return _ron_fail(ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", p_path));
	}
	String text;
	{
		Error open_error = OK;
		const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &open_error);
		if (file.is_null()) {
			return _ron_fail(open_error == OK ? ERR_FILE_CANT_OPEN : open_error, vformat("Cannot open \"%s\".", p_path));
		}
		const uint64_t size = file->get_length();
		if (size > uint64_t(RONFile::MAX_SIZE)) {
			return _ron_fail(ERR_OUT_OF_MEMORY, vformat("The file is larger than %d MiB.", RONFile::MAX_SIZE / (1024 * 1024)));
		}
		const Vector<uint8_t> bytes = file->get_buffer(int64_t(size));
		if (uint64_t(bytes.size()) != size) {
			return _ron_fail(ERR_FILE_CANT_READ, vformat("Cannot read \"%s\".", p_path));
		}
		if (!RONFile::decode(bytes, bytes.size(), text)) {
			return _ron_fail(ERR_PARSE_ERROR, "The file is no text in UTF-8.");
		}
	}
	return _ron_parse(text, r_parsed);
}

// The line of the element, field or key that an error of the mapper names (`[2].price`, `position.x`), else of the whole value.
static int _ron_find_line(const RONParser::ParseResult &p_parsed, const String &p_variable) {
	int found = -1;
	if (p_parsed.value.get_type() == Variant::ARRAY) {
		if (p_variable.begins_with("[")) {
			found = p_variable.substr(1).get_slicec(']', 0).to_int();
		}
	} else if (p_parsed.value.get_type() == Variant::DICTIONARY) {
		const String variable = p_variable.get_slicec('.', 0).get_slicec('[', 0);
		const Dictionary fields = p_parsed.value;
		int idx = 0;
		for (const KeyValue<Variant, Variant> &entry : fields) {
			if (RONMarks::is_mark(entry.key)) {
				continue; // Has no line of its own.
			}
			const String name = entry.key;
			if (p_variable.begins_with("[" + name + "]") || (!variable.is_empty() && name.to_snake_case() == variable)) {
				found = idx;
				break;
			}
			idx++;
		}
	}
	return found >= 0 && found < p_parsed.record_lines.size() ? p_parsed.record_lines[found] : p_parsed.value_line;
}

// A result of the mapper with the line of its error and the warnings of the text.
static Ref<DataResult> _ron_complete(const Ref<DataResult> &p_result, const RONParser::ParseResult &p_parsed) {
	PackedStringArray warnings = p_parsed.warnings;
	warnings.append_array(p_result->get_warnings());
	if (p_result->is_ok()) {
		return DataResult::create(p_result->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), _ron_find_line(p_parsed, p_result->get_error_variable()), 0, p_result->get_error_variable(), warnings);
}

// The mapper takes a text as a list and nothing as an empty one. In RON these are different values: an error, or the target
// would be emptied. Null: it fits.
static Ref<DataResult> _ron_check_container(const RONParser::ParseResult &p_parsed, Variant::Type p_type) {
	if ((p_type != Variant::ARRAY && p_type != Variant::DICTIONARY) || p_parsed.value.get_type() == p_type) {
		return Ref<DataResult>();
	}
	return _ron_fail(ERR_INVALID_DATA, p_type == Variant::ARRAY ? "The text holds no list, such as [1, 2]." : "The text holds no map and no other value that becomes a dictionary.", p_parsed.value_line);
}

// Fills an object. When a value does not fit, the variables that were set already get their old values back.
static Ref<DataResult> _ron_fill_object(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_mapping, RONForms &r_forms) {
	DataMapper::ValueForms::Variable variable;
	variable.type = Variant::OBJECT;
	Variant values = p_values;
	String error;
	r_forms.expect_whole_value();
	r_forms.read_value(values, variable, error);
	if (!error.is_empty()) {
		return _ron_fail(ERR_INVALID_DATA, error);
	}
	LocalVector<PropertyInfo> properties;
	LocalVector<Variant> old_values;
	if (const Object *object = p_target.get_validated_object()) {
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &property : properties) {
			old_values.push_back(object->get(property.name));
		}
	}
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_forms_into(values, p_target, p_mapping, r_forms);
	Object *object = result->is_ok() ? nullptr : p_target.get_validated_object();
	for (uint32_t i = 0; object != nullptr && i < properties.size(); i++) {
		if (!object->get(properties[i].name).identity_compare(old_values[i])) {
			object->set(properties[i].name, old_values[i]);
		}
	}
	return result;
}

// The type of the elements of a typed container for DataMapper; null when it is not typed.
static Variant _ron_get_element_type(uint32_t p_builtin, const StringName &p_class, const Variant &p_script) {
	if (p_builtin != Variant::OBJECT) {
		return p_builtin == Variant::NIL ? Variant() : Variant(p_builtin);
	}
	// The script is a null Object (not NIL) for a native class.
	const Ref<Script> script = p_script;
	return script.is_valid() ? Variant(script) : Variant(String(p_class));
}

// Fills a target in three steps, for a direct call and for one in the background: take() splits the value into records (the
// elements of a typed list, the entries of a typed dictionary, else the whole value), build() makes one of them, fill() sets
// the target. Before that nothing of it is changed, and nodes that were built are freed again.
class RONTargetBuilder {
	static constexpr int MAX_WARNINGS = 100; // Like the mapper in one call.

	Variant::Type target_type = Variant::NIL;
	Variant element_type; // Null: the value is taken as it is.
	Variant record_type; // For the mapper.
	Ref<DataMapperOptions> mapping;
	RONForms forms;
	RONParser::ParseResult parsed; // Without its value after take().
	HashMap<String, int> warnings; // With the number of records.
	DataBuiltObjects built_objects;

	bool _is_split() const { return record_type.get_type() != Variant::NIL || target_type == Variant::ARRAY; }

	int _get_line(int p_record) const {
		return _is_split() && p_record < parsed.record_lines.size() ? parsed.record_lines[p_record] : parsed.value_line;
	}

	void _count_warnings(const PackedStringArray &p_warnings) {
		for (const String &warning : p_warnings) { // `variable "x" missing in 1 records`
			const int split = warning.rfind(" in ");
			warnings[split < 0 ? warning : warning.substr(0, split)] += split < 0 ? 0 : int(warning.substr(split + 4).to_int());
		}
	}

	PackedStringArray _get_warnings() const {
		PackedStringArray texts = parsed.warnings;
		int count = 0;
		for (const KeyValue<String, int> &warning : warnings) {
			if (count++ == MAX_WARNINGS) {
				texts.push_back(vformat("%d more", int(warnings.size()) - MAX_WARNINGS));
				break;
			}
			texts.push_back(warning.value > 0 ? vformat("%s in %d records", warning.key, warning.value) : warning.key);
		}
		return texts;
	}

public:
	// Null: it went well.
	Ref<DataResult> take(RONParser::ParseResult &p_parsed, Array &r_records) {
		const Ref<DataResult> failed = _ron_check_container(p_parsed, target_type);
		if (failed.is_valid()) {
			return failed;
		}
		if (!_is_split()) {
			r_records.push_back(p_parsed.value);
		} else if (target_type == Variant::ARRAY) {
			r_records = p_parsed.value;
		} else {
			const Dictionary entries = p_parsed.value;
			for (const KeyValue<Variant, Variant> &entry : entries) {
				Dictionary single;
				single[entry.key] = entry.value;
				r_records.push_back(single);
			}
		}
		parsed = p_parsed;
		if (target_type != Variant::OBJECT) {
			parsed.value = Variant();
		}
		return Ref<DataResult>();
	}

	// Null: it went well.
	Ref<DataResult> build(const Variant &p_record, int p_index, Variant &r_built) {
		if (record_type.get_type() == Variant::NIL) {
			r_built = p_record;
			return Ref<DataResult>();
		}
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_forms(p_record, record_type, mapping, forms);
		if (!result->is_ok()) {
			String variable = result->get_error_variable();
			if (target_type == Variant::ARRAY) {
				variable = vformat("[%d]", p_index) + (variable.is_empty() || variable.begins_with("[") ? variable : "." + variable);
			}
			return DataResult::create(Variant(), result->get_error(), result->get_error_message(), _get_line(p_index), 0, variable, parsed.warnings);
		}
		_count_warnings(result->get_warnings());
		r_built = result->get_value();
		// A converter may return an object that belongs to the game.
		if (element_type.get_type() != Variant::INT && element_type.get_type() != Variant::NIL && !DataMapper::get_singleton()->has_converter(element_type)) {
			built_objects.add(target_type == Variant::DICTIONARY ? Dictionary(r_built).get_value_at_index(0) : r_built);
		}
		return Ref<DataResult>();
	}

	// Always a result, without a value.
	Ref<DataResult> fill(const Variant &p_target, const Array &p_built) {
		if (target_type == Variant::OBJECT) {
			const Ref<DataResult> filled = _ron_complete(_ron_fill_object(p_built[0], p_target, mapping, forms), parsed);
			parsed.value = Variant();
			return filled;
		}
		bool fits = false;
		if (target_type == Variant::ARRAY) {
			const Array target = p_target;
			if (target.is_read_only()) {
				return _ron_fail(ERR_INVALID_PARAMETER, "The target list is read-only.");
			}
			fits = DataFormat::assign_list(target, p_built);
		} else {
			const Dictionary target = p_target;
			if (target.is_read_only()) {
				return _ron_fail(ERR_INVALID_PARAMETER, "The target dictionary is read-only.");
			}
			Dictionary merged;
			for (const Variant &entry : p_built) {
				merged.merge(entry, true);
			}
			if (_is_split() && merged.size() != p_built.size()) {
				return _ron_fail(ERR_INVALID_DATA, "Two keys of the map become the same key.", parsed.value_line);
			}
			fits = DataFormat::assign_dictionary(target, merged);
		}
		if (!fits) {
			return _ron_fail(ERR_INVALID_DATA, "A value does not fit the type of the target.", parsed.value_line);
		}
		built_objects.keep();
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), _get_warnings());
	}

	// Nodes and classes with a converter are built on the main thread.
	bool can_build_on_worker() const {
		const Ref<Script> script = element_type;
		const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(element_type.get_type() == Variant::STRING ? String(element_type) : String());
		return !DataMapper::get_singleton()->has_converter(element_type) && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node")));
	}

	RONTargetBuilder(const Variant &p_target, const Ref<RONOptions> &p_options) :
			target_type(p_target.get_type()),
			mapping(p_options->get_mapping()),
			forms(p_options, uint32_t(int64_t(p_options->get_extensions()))) {
		if (target_type == Variant::ARRAY) {
			const Array target = p_target;
			element_type = _ron_get_element_type(target.get_typed_builtin(), target.get_typed_class_name(), target.get_typed_script());
			record_type = element_type;
		} else if (target_type == Variant::DICTIONARY) {
			const Dictionary target = p_target;
			element_type = _ron_get_element_type(target.get_typed_value_builtin(), target.get_typed_value_class_name(), target.get_typed_value_script());
			if (target.is_typed()) {
				Dictionary prototype;
				prototype.set_typed(target.get_key_type(), target.get_value_type());
				record_type = prototype;
			}
		}
	}
};

// A load in the background: the worker reads the whole file into one block, the main thread builds its records.
class RONReadFormat : public DataFormat {
	RONTargetBuilder builder;

public:
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		r_last = true;
		RONParser::ParseResult parsed;
		const Ref<DataResult> failed = _ron_parse_file(p_job.files[0].path, parsed);
		if (failed.is_valid()) {
			return failed;
		}
		r_block.byte_end = p_job.byte_size;
		return builder.take(parsed, r_block.records);
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		return builder.build(p_block.records[p_record], p_record, r_object);
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override { return builder.fill(p_job.target, p_job.built); }

	bool can_build_on_worker() const { return builder.can_build_on_worker(); }

	RONReadFormat(const Variant &p_target, const Ref<RONOptions> &p_options) :
			builder(p_target, p_options) {}
};

// The first key that stands twice, and how many more there are.
static String _ron_get_doubt(const RONParser::ParseResult &p_parsed) {
	if (p_parsed.warnings.is_empty()) {
		return String();
	}
	const int more = int(p_parsed.warnings.size()) - 1;
	return more > 0 ? vformat("%s (%d more)", p_parsed.warnings[0], more) : p_parsed.warnings[0];
}

// `p_failed` is the result of reading the text, null when it went well.
static Ref<DataResult> _ron_make_value(const Ref<DataResult> &p_failed, const RONParser::ParseResult &p_parsed, const Variant &p_type, const Ref<RONOptions> &p_options) {
	if (p_failed.is_valid()) {
		return p_failed;
	}
	const Ref<RONOptions> options = RONOptions::resolve(p_options);
	if (p_type.get_type() != Variant::NIL) {
		const Ref<DataResult> failed = _ron_check_container(p_parsed, p_type.get_type() == Variant::INT ? Variant::Type(int(p_type)) : p_type.get_type());
		if (failed.is_valid()) {
			return failed;
		}
		RONForms forms(options, uint32_t(int64_t(options->get_extensions())));
		forms.expect_whole_value();
		return _ron_complete(DataMapper::get_singleton()->try_from_forms(p_parsed.value, p_type, options->get_mapping(), forms), p_parsed);
	}
	if (options->get_layout().is_valid()) {
		return _ron_complete(options->get_layout()->convert_values(p_parsed.value), p_parsed);
	}
	return DataResult::create(p_parsed.value, OK, String(), 0, 0, String(), p_parsed.warnings);
}

static Ref<DataResult> _ron_fill_target(const Ref<DataResult> &p_failed, RONParser::ParseResult &p_parsed, const Variant &p_target, const Ref<RONOptions> &p_options) {
	if (p_failed.is_valid()) {
		return p_failed;
	}
	const Variant::Type type = p_target.get_type();
	if (type != Variant::ARRAY && type != Variant::DICTIONARY && p_target.get_validated_object() == nullptr) {
		return _ron_fail(ERR_INVALID_PARAMETER, "The target is no object, list or dictionary.");
	}
	RONTargetBuilder builder(p_target, RONOptions::resolve(p_options));
	Array records;
	Ref<DataResult> failed = builder.take(p_parsed, records);
	Array built;
	for (int i = 0; i < records.size() && failed.is_null(); i++) {
		Variant object;
		failed = builder.build(records[i], i, object);
		built.push_back(object);
	}
	if (failed.is_valid()) {
		return failed;
	}
	const Ref<DataResult> filled = builder.fill(p_target, built);
	return filled->is_ok() ? DataResult::create(p_target, OK, String(), 0, 0, String(), filled->get_warnings()) : filled;
}

void RONDeserializer::_print(const Ref<DataResult> &p_result, const String &p_doubt) {
	if (!p_result->is_ok()) {
		const String variable = p_result->get_error_variable();
		const String line = p_result->get_error_line() > 0 ? vformat(" (line %d)", p_result->get_error_line()) : String();
		ERR_PRINT((variable.is_empty() ? String() : variable + ": ") + p_result->get_error_message() + line);
	} else if (!p_doubt.is_empty()) {
		WARN_PRINT(p_doubt);
	}
}

Variant RONDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	const Ref<DataResult> result = _ron_make_value(_ron_parse(p_text, parsed), parsed, p_type, p_options);
	_print(result, _ron_get_doubt(parsed));
	return result->get_value();
}

Variant RONDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	const Ref<DataResult> result = _ron_make_value(_ron_parse_file(p_path, parsed), parsed, p_type, p_options);
	_print(result, _ron_get_doubt(parsed));
	return result->get_value();
}

Error RONDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	const Ref<DataResult> result = _ron_fill_target(_ron_parse(p_text, parsed), parsed, p_target, p_options);
	_print(result, _ron_get_doubt(parsed));
	return result->get_error();
}

Error RONDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	const Ref<DataResult> result = _ron_fill_target(_ron_parse_file(p_path, parsed), parsed, p_target, p_options);
	_print(result, _ron_get_doubt(parsed));
	return result->get_error();
}

Ref<DataResult> RONDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	return _ron_make_value(_ron_parse(p_text, parsed), parsed, p_type, p_options);
}

Ref<DataResult> RONDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	return _ron_make_value(_ron_parse_file(p_path, parsed), parsed, p_type, p_options);
}

Ref<DataResult> RONDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	return _ron_fill_target(_ron_parse(p_text, parsed), parsed, p_target, p_options);
}

Ref<DataResult> RONDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<RONOptions> &p_options) {
	RONParser::ParseResult parsed;
	return _ron_fill_target(_ron_parse_file(p_path, parsed), parsed, p_target, p_options);
}

Ref<LoadRequest> RONDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<RONOptions> &p_options) {
	const Ref<RONOptions> options = RONOptions::copy_for_request(p_options);
	RONReadFormat *format = memnew(RONReadFormat(p_target, options));
	const bool build_on_worker = options->is_build_on_worker() && format->can_build_on_worker();
	return DataRequests::start_read(format, { p_path }, p_target, options, Ref<DataLayout>(), build_on_worker);
}

void RONDeserializer::_bind_methods() {
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("deserialize", "text", "type", "options"), &RONDeserializer::deserialize, DEFVAL(Variant()), DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &RONDeserializer::deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &RONDeserializer::deserialize_into, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &RONDeserializer::deserialize_from_file_into, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &RONDeserializer::try_deserialize, DEFVAL(Variant()), DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &RONDeserializer::try_deserialize_from_file, DEFVAL(Variant()), DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &RONDeserializer::try_deserialize_into, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &RONDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<RONOptions>()));
	ClassDB::bind_static_method("RONDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &RONDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<RONOptions>()));
}
