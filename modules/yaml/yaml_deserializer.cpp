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
#include "yaml_request.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"

static Ref<DataResult> _with_line(const Ref<DataResult> &p_result, int p_line, const PackedStringArray &p_warnings) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	if (p_result->is_ok()) {
		return DataResult::create(p_result->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line() > 0 ? p_result->get_error_line() : p_line, p_result->get_error_column(), p_result->get_error_variable(), warnings);
}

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
			// get_typed_script() is a null Object (not NIL) for a native class.
			const Ref<Script> script = target.get_typed_script();
			const Variant type = script.is_valid() ? Variant(script) : Variant(String(target.get_typed_class_name()));
			PackedStringArray warnings;
			target.clear();
			while (!reader->is_eof()) {
				const Variant record = reader->read_record();
				if (reader->get_error() != OK) {
					return reader->get_result();
				}
				const Ref<DataResult> built = mapper->try_from_values(record, type, options->get_mapping());
				if (!built->is_ok()) {
					return _with_line(built, reader->get_line(), warnings);
				}
				warnings.append_array(built->get_warnings());
				target.push_back(built->get_value());
			}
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
		return _with_line(mapper->try_from_values_into(plain, p_target, options->get_mapping()), reader->get_line(), reader_warnings);
	}
	if (p_type.get_type() != Variant::NIL) {
		return _with_line(mapper->try_from_values(plain, p_type, options->get_mapping()), reader->get_line(), reader_warnings);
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
		return _with_line(layout->convert_values(plain), reader->get_line(), reader_warnings);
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
	return YAMLRequestJob::start_read(p_path, p_target, p_options);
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
