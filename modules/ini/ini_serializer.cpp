/**************************************************************************/
/*  ini_serializer.cpp                                                    */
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

#include "ini_serializer.h"

#include "ini_reader.h"
#include "ini_writer.h"

#include "core/io/data_layout_column.h"
#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/io/ini_text.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "scene/main/load_request_data.h"

static const char *const LAYOUT_SUFFIX = "_data_layout";

static Ref<DataResult> _failure(Error p_error, const String &p_message, int p_line = 0, const PackedStringArray &p_warnings = PackedStringArray()) {
	return DataResult::create(Variant(), p_error, p_message, p_line, 0, String(), p_warnings);
}

// `p_line`: where the broken record starts, when the error has no line of its own.
static Ref<DataResult> _failure_of(const Ref<DataResult> &p_result, const PackedStringArray &p_warnings = PackedStringArray(), int p_line = 0) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line() > 0 ? p_result->get_error_line() : p_line, p_result->get_error_column(), p_result->get_error_variable(), warnings);
}

// Plain calls print the error and return null.
static Variant _value_or_print(const Ref<DataResult> &p_result, const String &p_class) {
	if (!p_result->is_ok()) {
		ERR_PRINT(vformat("%s: %s%s", p_class, p_result->get_error_message(), p_result->get_error_line() > 0 ? vformat(" (line %d)", p_result->get_error_line()) : String()));
		return Variant();
	}
	return p_result->get_value();
}

static Error _error_or_print(const Ref<DataResult> &p_result, const String &p_class) {
	_value_or_print(p_result, p_class);
	return p_result->get_error();
}

// ---- Layout files ----

String INISerializer::get_layout_path(const String &p_path, const String &p_name) {
	const String extension = p_path.get_extension();
	String base = p_path.substr(0, p_path.length() - (extension.is_empty() ? 0 : extension.length() + 1));
	if (!p_name.is_empty()) {
		base += "." + p_name;
	}
	return base + LAYOUT_SUFFIX + (extension.is_empty() ? String() : "." + extension);
}

// The records of a layout file: five fields in a fixed order; the column key is `type` for `value_type`.
Ref<DataResult> INISerializer::write_layout_file(const String &p_path, const Ref<DataLayout> &p_layout, const Ref<INIOptions> &p_options, bool p_temp) {
	ERR_FAIL_COND_V(p_layout.is_null(), _failure(ERR_INVALID_PARAMETER, "No layout."));
	// A layout file is always written with the fixed mapper settings: names, snake_case, no selection.
	Ref<DataMapperOptions> fixed;
	fixed.instantiate();
	Array records;
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataResult> mapped = DataMapper::get_singleton()->try_to_values(columns[i], fixed);
		if (!mapped->is_ok()) {
			return _failure_of(mapped);
		}
		const Dictionary values = mapped->get_value();
		Dictionary record;
		record["name"] = values.get("name", "");
		record["type"] = values.get("value_type", "nil");
		record["kind"] = values.get("kind", "none");
		record["enum_names"] = values.get("enum_names", Array());
		record["object_class"] = values.get("object_class", "");
		records.push_back(record);
	}
	Ref<INIOptions> options;
	options.instantiate();
	options->set_blank_line(p_options.is_valid() ? p_options->is_blank_line() : true);
	Ref<INIWriter> writer = p_temp ? INIWriter::open_for_request(p_path, options) : INIWriter::open(p_path, options);
	Error err = writer->write_records(records);
	const Error closed = p_temp ? writer->close_temp() : writer->close();
	err = err != OK ? err : closed;
	return err == OK ? DataResult::create(Variant(), OK) : _failure(err, vformat("Cannot write the layout file \"%s\".", p_path));
}

Ref<DataResult> INISerializer::read_layout_file(const String &p_path, const Ref<INIOptions> &p_options) {
	Ref<INIOptions> options;
	options.instantiate();
	Ref<INIReader> reader = INIReader::open(p_path, options);
	Array columns_values;
	while (true) {
		const Variant record = reader->read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		columns_values.push_back(record);
	}
	const Ref<DataResult> status = reader->get_result();
	if (!status->is_ok()) {
		return _failure_of(status);
	}
	Ref<DataMapperOptions> fixed;
	fixed.instantiate();
	TypedArray<DataLayoutColumn> columns;
	PackedStringArray warnings = status->get_warnings();
	for (int i = 0; i < columns_values.size(); i++) {
		Dictionary record = columns_values[i];
		if (record.has("type")) {
			record["value_type"] = record["type"]; // The file says `type`.
			record.erase("type");
		}
		const Ref<DataResult> column = DataMapper::get_singleton()->try_from_values(record, "DataLayoutColumn", fixed);
		if (!column->is_ok()) {
			return _failure(column->get_error(), vformat("The layout file \"%s\", column %d: %s", p_path, i + 1, column->get_error_message()));
		}
		warnings.append_array(column->get_warnings());
		columns.push_back(column->get_value());
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(columns);
	return DataResult::create(layout, OK, String(), 0, 0, String(), warnings);
}

// The layout that goes next to the data: the assigned one, or the one of typed objects.
static Ref<DataLayout> _layout_for_write(const Variant &p_value, const Ref<INIOptions> &p_options) {
	if (p_options->get_layout().is_valid()) {
		return p_options->get_layout();
	}
	Array sample;
	if (p_value.get_type() == Variant::ARRAY) {
		sample = p_value;
		const bool typed = sample.is_typed() && sample.get_typed_builtin() == Variant::OBJECT;
		if (!typed && (sample.is_empty() || sample[0].get_type() != Variant::OBJECT)) {
			return Ref<DataLayout>();
		}
	} else if (p_value.get_type() == Variant::OBJECT) {
		sample.push_back(p_value);
	} else {
		return Ref<DataLayout>();
	}
	const Ref<DataLayout> layout = DataLayout::create_from_array(sample, p_options->get_mapping());
	return layout.is_valid() && layout->get_columns().size() > 0 ? layout : Ref<DataLayout>();
}

// The layout that types a read without a type: the file next to the data wins, else the assigned one.
static Ref<DataResult> _layout_for_read(const String &p_path, const Ref<INIOptions> &p_options) {
	if (!p_path.is_empty()) {
		const String layout_path = INISerializer::get_layout_path(p_path, p_options->get_entry_name());
		if (FileAccess::exists(layout_path)) {
			return INISerializer::read_layout_file(layout_path, p_options);
		}
	}
	return DataResult::create(p_options->get_layout(), OK);
}

// ---- Writing ----

// The plain values of a call: objects mapped, ready for the writer.
static Ref<DataResult> _to_plain(const Variant &p_value, const Ref<INIOptions> &p_options, bool &r_needs_copy) {
	return DataMapper::get_singleton()->to_values_for_save(p_value, p_options->get_mapping(), r_needs_copy);
}

static Ref<DataResult> _write_failure(const Ref<INIWriter> &p_writer, Error p_error, const String &p_path) {
	return _failure(p_error, p_path.is_empty() ? String("The value cannot be written as INI.") : vformat("Cannot write \"%s\".", p_path));
}

// The value is the text when `p_path` is empty.
static Ref<DataResult> _write(const Variant &p_plain, const Ref<INIOptions> &p_options, const String &p_path) {
	Ref<INIWriter> writer = p_path.is_empty() ? INIWriter::open_text(p_options) : INIWriter::open(p_path, p_options);
	Error err = OK;
	if (p_plain.get_type() == Variant::ARRAY) {
		err = writer->write_records(p_plain);
	} else if (p_options->get_entry_name().is_empty()) {
		err = writer->write_document(p_plain);
	} else {
		err = writer->write_record(p_plain);
	}
	const Error closed = writer->close();
	err = err != OK ? err : closed;
	if (err != OK) {
		return _write_failure(writer, err, p_path);
	}
	return DataResult::create(p_path.is_empty() ? Variant(writer->get_text()) : Variant(), OK);
}

static Ref<DataResult> _serialize(const Variant &p_value, const Ref<INIOptions> &p_options, const String &p_path) {
	if (!p_path.is_empty() && DataRequests::is_writing(p_path)) {
		return _failure(ERR_BUSY, vformat("A request is writing \"%s\".", p_path));
	}
	bool needs_copy = false; // Written before the call returns.
	const Ref<DataResult> plain = _to_plain(p_value, p_options, needs_copy);
	if (!plain->is_ok()) {
		return _failure_of(plain);
	}
	const Ref<DataResult> written = _write(plain->get_value(), p_options, p_path);
	if (!written->is_ok() || p_path.is_empty()) {
		return written;
	}
	const Ref<DataLayout> layout = _layout_for_write(p_value, p_options);
	if (layout.is_valid()) {
		const Ref<DataResult> layout_result = INISerializer::write_layout_file(INISerializer::get_layout_path(p_path, p_options->get_entry_name()), layout, p_options);
		if (!layout_result->is_ok()) {
			return layout_result;
		}
	}
	return written;
}

String INISerializer::serialize(const Variant &p_value, const Ref<INIOptions> &p_options) {
	return _value_or_print(_serialize(p_value, INIOptions::resolve(p_options), String()), "INISerializer");
}

Error INISerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<INIOptions> &p_options) {
	return _error_or_print(_serialize(p_value, INIOptions::resolve(p_options), p_path), "INISerializer");
}

Ref<DataResult> INISerializer::try_serialize(const Variant &p_value, const Ref<INIOptions> &p_options) {
	return _serialize(p_value, INIOptions::resolve(p_options), String());
}

Ref<DataResult> INISerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<INIOptions> &p_options) {
	return _serialize(p_value, INIOptions::resolve(p_options), p_path);
}

// ---- Reading ----

// The plain values of a file, and where they start in it for the errors of the mapper.
struct INIRead {
	Ref<DataResult> result;
	int value_line = 0; // The first line of the whole value.
	PackedInt32Array record_lines; // Of every element of a list or entry of a dictionary.

	int get_line(int p_record) const { return p_record >= 0 && p_record < record_lines.size() ? record_lines[p_record] : value_line; }

	// The line of the record that an error names (`[2].price`, `[sword].price`), else the line of the whole value.
	int find_line(const Ref<DataResult> &p_error) const {
		const String variable = p_error->get_error_variable();
		const Variant values = result->get_value();
		int found = -1;
		if (variable.begins_with("[") && values.get_type() == Variant::ARRAY) {
			found = variable.substr(1).get_slicec(']', 0).to_int();
		} else if (variable.begins_with("[") && values.get_type() == Variant::DICTIONARY) {
			int idx = 0;
			int length = -1;
			for (const Variant &key : Dictionary(values).get_key_list()) {
				const String text = key;
				if (text.length() > length && variable.begins_with("[" + text + "]")) { // A key may hold a bracket.
					found = idx;
					length = text.length();
				}
				idx++;
			}
		}
		return get_line(found);
	}
};

// The records of a reader: one Dictionary for a file without sections, else an Array of records.
static INIRead _read_values(const Ref<INIReader> &p_reader) {
	INIRead read;
	Array records;
	while (p_reader->is_open()) {
		const Variant record = p_reader->read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		records.push_back(record);
		read.record_lines.push_back(p_reader->get_record_line());
	}
	const Ref<DataResult> status = p_reader->get_result();
	if (!status->is_ok()) {
		read.result = _failure_of(status);
		return read;
	}
	const Variant values = p_reader->is_single() && records.size() == 1 ? records[0] : Variant(records);
	read.value_line = read.get_line(0);
	read.result = DataResult::create(values, OK, String(), 0, 0, String(), status->get_warnings());
	return read;
}

// True when the caller wants a Dictionary: the type TYPE_DICTIONARY, a typed Dictionary or a Dictionary to fill.
static bool _wants_dictionary(const Variant &p_type) {
	return p_type.get_type() == Variant::DICTIONARY || (p_type.get_type() == Variant::INT && int64_t(p_type) == Variant::DICTIONARY);
}

// The whole text as one Dictionary.
static INIRead _read_document(const String &p_text) {
	INIRead read;
	Dictionary root;
	String message;
	int line = 0;
	if (!INIText::parse_document(p_text, root, message, line, &read.record_lines)) {
		read.result = _failure(ERR_PARSE_ERROR, message, line);
		return read;
	}
	read.value_line = read.get_line(0);
	read.result = DataResult::create(root, OK);
	return read;
}

static INIRead _read(const String &p_text_or_path, bool p_file, const Ref<INIOptions> &p_options, bool p_dictionary = false) {
	const bool whole_text = p_options->get_entry_name().is_empty();
	if (p_dictionary && whole_text && (!p_file || FileAccess::exists(p_text_or_path))) {
		// `[stats]`-only text is ambiguous: with a Dictionary as the target type it reads as that Dictionary, without one
		// as records (#815, 2026-12-15). A missing file goes on to the reader, which names it.
		return _read_document(p_file ? FileAccess::get_file_as_string(p_text_or_path) : p_text_or_path);
	}
	const INIRead records = _read_values(p_file ? INIReader::open(p_text_or_path, p_options) : INIReader::open_text(p_text_or_path, p_options));
	if (records.result->is_ok() || !whole_text) {
		return records;
	}
	// A Dictionary with a list, as INISerializer writes it (`[weapons/0]` without a `[weapons]` record), is no list of
	// records: it reads back as that Dictionary. Only texts the record reader refuses are read again this way (#868).
	const String text = !p_file ? p_text_or_path : (FileAccess::exists(p_text_or_path) ? FileAccess::get_file_as_string(p_text_or_path) : String());
	if (!INIText::is_document(text)) {
		return records;
	}
	return _read_document(text);
}

// One record in a section (`[0]`) is that record for an object type, like the top keys of a file without sections.
static Variant _unwrap_records(const Variant &p_values, const Variant &p_type) {
	const bool is_object = p_type.get_type() == Variant::OBJECT || p_type.get_type() == Variant::STRING || p_type.get_type() == Variant::STRING_NAME;
	if (is_object && p_values.get_type() == Variant::ARRAY && Array(p_values).size() == 1) {
		return Array(p_values)[0];
	}
	return DataMapper::unwrap_value_records(p_values, p_type);
}

static Ref<DataResult> _with_type(const INIRead &p_read, const Variant &p_type, const Ref<INIOptions> &p_options, const String &p_path) {
	if (!p_read.result->is_ok()) {
		return p_read.result;
	}
	if (p_type.get_type() != Variant::NIL) {
		const Ref<DataResult> typed = DataMapper::get_singleton()->try_from_values(_unwrap_records(p_read.result->get_value(), p_type), p_type, p_options->get_mapping());
		PackedStringArray warnings = p_read.result->get_warnings();
		warnings.append_array(typed->get_warnings());
		if (!typed->is_ok()) {
			return _failure_of(typed, p_read.result->get_warnings(), p_read.find_line(typed));
		}
		return DataResult::create(typed->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	const Ref<DataResult> layout_result = _layout_for_read(p_path, p_options);
	if (!layout_result->is_ok()) {
		return layout_result;
	}
	const Ref<DataLayout> layout = layout_result->get_value();
	if (layout.is_null()) {
		return p_read.result;
	}
	const Ref<DataResult> typed = layout->convert_values(p_read.result->get_value());
	PackedStringArray warnings = p_read.result->get_warnings();
	warnings.append_array(layout_result->get_warnings());
	warnings.append_array(typed->get_warnings());
	if (!typed->is_ok()) {
		return _failure_of(typed, warnings, p_read.find_line(typed));
	}
	return DataResult::create(typed->get_value(), OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _with_target(const INIRead &p_read, const Variant &p_target, const Ref<INIOptions> &p_options) {
	if (!p_read.result->is_ok()) {
		return p_read.result;
	}
	// An object that is filled halfway gets its values back.
	Object *object = p_target.get_type() == Variant::OBJECT ? p_target.get_validated_object() : nullptr;
	LocalVector<Pair<StringName, Variant>> before;
	if (object != nullptr) {
		LocalVector<PropertyInfo> properties;
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &info : properties) {
			before.push_back({ info.name, object->get(info.name) });
		}
	}
	const Ref<DataResult> filled = DataMapper::get_singleton()->try_from_values_into(_unwrap_records(p_read.result->get_value(), p_target), p_target, p_options->get_mapping());
	PackedStringArray warnings = p_read.result->get_warnings();
	warnings.append_array(filled->get_warnings());
	if (!filled->is_ok()) {
		for (const Pair<StringName, Variant> &value : before) {
			if (object->get(value.first) != value.second) {
				object->set(value.first, value.second);
			}
		}
		return _failure_of(filled, p_read.result->get_warnings(), p_read.find_line(filled));
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
}

Variant INIDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _value_or_print(_with_type(_read(p_text, false, options, _wants_dictionary(p_type)), p_type, options, String()), "INIDeserializer");
}

Variant INIDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _value_or_print(_with_type(_read(p_path, true, options, _wants_dictionary(p_type)), p_type, options, p_path), "INIDeserializer");
}

Error INIDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _error_or_print(_with_target(_read(p_text, false, options, _wants_dictionary(p_target)), p_target, options), "INIDeserializer");
}

Error INIDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _error_or_print(_with_target(_read(p_path, true, options, _wants_dictionary(p_target)), p_target, options), "INIDeserializer");
}

Ref<DataResult> INIDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _with_type(_read(p_text, false, options, _wants_dictionary(p_type)), p_type, options, String());
}

Ref<DataResult> INIDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _with_type(_read(p_path, true, options, _wants_dictionary(p_type)), p_type, options, p_path);
}

Ref<DataResult> INIDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _with_target(_read(p_text, false, options, _wants_dictionary(p_target)), p_target, options);
}

Ref<DataResult> INIDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<INIOptions> &p_options) {
	const Ref<INIOptions> options = INIOptions::resolve(p_options);
	return _with_target(_read(p_path, true, options, _wants_dictionary(p_target)), p_target, options);
}

// ---- Requests ----

// One load or save in the background (#919). The whole file is one block, its records are built one by one.
class INIDataFormat : public DataFormat {
	static constexpr int MAX_WARNINGS = 100; // Like the mapper in one call.

	Ref<INIOptions> options; // A copy: the game may change its own while the request runs.
	Variant type; // Load: an empty list or dictionary typed like the target, null for an object.
	INIRead source; // Load: only the lines, for errors.
	bool has_converter = false; // Load: it may return an object that belongs to the game.
	DataBuiltObjects built_objects; // Load.
	HashMap<String, int> warnings; // Load: of all records, with the number of records.
	Ref<DataLayout> layout; // Save: written next to the data.
	Ref<INIWriter> writer;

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

public:
	// Nodes and classes with a converter are built on the main thread.
	bool can_build_on_worker() const {
		const StringName class_name = type.get_type() == Variant::ARRAY ? Array(type).get_typed_class_name() : (type.get_type() == Variant::DICTIONARY ? Dictionary(type).get_typed_value_class_name() : StringName());
		return options->is_build_on_worker() && !ClassDB::is_parent_class(class_name, SNAME("Node")) && !has_converter;
	}

	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		r_last = true;
		const INIRead read = _read(p_job.files[0].path, true, options, type.get_type() == Variant::DICTIONARY);
		if (!read.result->is_ok()) {
			return read.result;
		}
		source.value_line = read.value_line;
		source.record_lines = read.record_lines;
		r_block.byte_end = p_job.byte_size;
		Variant values = DataMapper::unwrap_value_records(read.result->get_value(), type);
		if (type.get_type() == Variant::NIL) {
			r_block.records.push_back(values);
			return read.result;
		}
		if (values.get_type() != type.get_type()) {
			// One text can be a list. Else the error of the mapper.
			const Variant untyped = type.get_type() == Variant::ARRAY ? Variant(Array()) : Variant(Dictionary());
			const Ref<DataResult> converted = DataMapper::get_singleton()->try_from_values(values, untyped);
			if (!converted->is_ok()) {
				return _failure_of(converted, read.result->get_warnings(), read.value_line);
			}
			values = converted->get_value();
		}
		if (type.get_type() == Variant::ARRAY) {
			r_block.records = values;
			return read.result;
		}
		const Dictionary entries = values;
		for (const Variant &key : entries.get_key_list()) {
			Dictionary entry;
			entry[key] = entries[key];
			r_block.records.push_back(entry);
		}
		return read.result;
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		if (type.get_type() == Variant::NIL) {
			return DataFormat::build_record(p_job, p_block, p_record, r_object); // The object is filled in the last step.
		}
		const bool is_list = type.get_type() == Variant::ARRAY;
		Variant values = p_block.records[p_record];
		if (is_list) {
			Array single; // The mapper takes the type of an element from its list.
			single.push_back(values);
			values = single;
		}
		const Ref<DataResult> built = DataMapper::get_singleton()->try_from_values(values, type, options->get_mapping());
		if (!built->is_ok()) {
			const String variable = built->get_error_variable();
			return DataResult::create(Variant(), built->get_error(), built->get_error_message(), source.get_line(p_record), 0, is_list ? vformat("[%d]", p_record) + variable.trim_prefix("[0]") : variable);
		}
		_count_warnings(built->get_warnings());
		r_object = built->get_value();
		if (is_list) {
			const Array objects = r_object;
			if (objects.is_empty()) {
				return _failure(ERR_INVALID_DATA, vformat("Record %d does not fit the type of the target list.", p_record + 1), source.get_line(p_record));
			}
			r_object = objects[0];
		}
		if (!has_converter) {
			built_objects.add(is_list || Dictionary(r_object).is_empty() ? r_object : Dictionary(r_object).get_value_at_index(0));
		}
		return Ref<DataResult>();
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		Array built = p_job.built;
		if (type.get_type() == Variant::NIL) {
			source.result = DataResult::create(built[0], OK);
			return _with_target(source, p_job.target, options);
		}
		if (type.get_type() == Variant::DICTIONARY) {
			Dictionary merged;
			for (const Variant &entry : built) {
				merged.merge(entry, true);
			}
			built.clear();
			built.push_back(merged);
		}
		const Ref<DataResult> filled = DataFormat::fill_target(p_job);
		if (filled.is_valid()) {
			return filled;
		}
		built_objects.keep();
		return DataResult::create(Variant(), OK, String(), 0, 0, String(), _get_warnings());
	}

	virtual Ref<DataResult> copy_values(DataJob &r_job, const Variant &p_value) override {
		bool needs_copy = false;
		const Ref<DataResult> plain = _to_plain(p_value, options, needs_copy);
		if (!plain->is_ok()) {
			return _failure_of(plain);
		}
		layout = _layout_for_write(p_value, options);
		if (layout.is_valid()) {
			r_job.files.push_back({ INISerializer::get_layout_path(r_job.files[0].path, options->get_entry_name()), String() });
		}
		return take_values(plain->get_value(), needs_copy, r_job.values);
	}

	virtual Ref<DataResult> write_step(const DataJob &p_job, int64_t &r_records_done, bool &r_last) override {
		const String path = p_job.files[0].path;
		if (writer.is_null()) {
			writer = INIWriter::open_for_request(path, options);
		}
		const bool is_list = p_job.values.get_type() == Variant::ARRAY;
		const int64_t count = is_list ? Array(p_job.values).size() : 1;
		Error err = OK;
		if (r_records_done < count) {
			err = is_list ? writer->write_record(Array(p_job.values)[r_records_done]) : writer->write_document(p_job.values);
			r_records_done++;
		}
		r_last = r_records_done >= count;
		if (err == OK && r_last) {
			err = writer->close_temp();
		}
		if (err != OK) {
			return _write_failure(writer, err, path);
		}
		return r_last && layout.is_valid() ? INISerializer::write_layout_file(p_job.files[1].path, layout, options, true) : Ref<DataResult>();
	}

	explicit INIDataFormat(const Ref<INIOptions> &p_options, const Variant &p_target = Variant()) {
		options = Ref<INIOptions>(INIOptions::resolve(p_options)->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
		Variant script;
		StringName class_name;
		if (p_target.get_type() == Variant::ARRAY) {
			Array list = Array(p_target).duplicate();
			list.clear();
			type = list;
			script = list.get_typed_script();
			class_name = list.get_typed_class_name();
		} else if (p_target.get_type() == Variant::DICTIONARY) {
			Dictionary dictionary = Dictionary(p_target).duplicate();
			dictionary.clear();
			type = dictionary;
			script = dictionary.get_typed_value_script();
			class_name = dictionary.get_typed_value_class_name();
		}
		has_converter = DataMapper::get_singleton()->has_converter(script.get_type() == Variant::OBJECT ? script : Variant(class_name));
	}
};

Ref<LoadRequest> INISerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<INIOptions> &p_options) {
	return DataRequests::start_write(memnew(INIDataFormat(p_options)), { p_path }, p_value);
}

Ref<LoadRequest> INIDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<INIOptions> &p_options) {
	INIDataFormat *format = memnew(INIDataFormat(p_options, p_target));
	return DataRequests::start_read(format, { p_path }, p_target, Ref<RefCounted>(), Ref<DataLayout>(), format->can_build_on_worker());
}

void INISerializer::_bind_methods() {
	ClassDB::bind_static_method("INISerializer", D_METHOD("serialize", "value", "options"), &INISerializer::serialize, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INISerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &INISerializer::serialize_to_file, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INISerializer", D_METHOD("try_serialize", "value", "options"), &INISerializer::try_serialize, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INISerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &INISerializer::try_serialize_to_file, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INISerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &INISerializer::request_serialize_to_file, DEFVAL(Ref<INIOptions>()));
}

void INIDeserializer::_bind_methods() {
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("deserialize", "text", "type", "options"), &INIDeserializer::deserialize, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &INIDeserializer::deserialize_from_file, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &INIDeserializer::deserialize_into, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &INIDeserializer::deserialize_from_file_into, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &INIDeserializer::try_deserialize, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &INIDeserializer::try_deserialize_from_file, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &INIDeserializer::try_deserialize_into, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &INIDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<INIOptions>()));
	ClassDB::bind_static_method("INIDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &INIDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<INIOptions>()));
}
