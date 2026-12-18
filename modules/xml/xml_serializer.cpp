/**************************************************************************/
/*  xml_serializer.cpp                                                    */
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

#include "xml_serializer.h"

#include "xml_reader.h"
#include "xml_text.h"
#include "xml_writer.h"

#include "core/io/data_layout_column.h"
#include "core/io/data_mapper.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/worker_thread_pool.h"

static const char *const LAYOUT_SUFFIX = "_data_layout";

static Ref<DataResult> _failure(Error p_error, const String &p_message, int p_line = 0, const String &p_variable = String(), const PackedStringArray &p_warnings = PackedStringArray()) {
	return DataResult::create(Variant(), p_error, p_message, p_line, 0, p_variable, p_warnings);
}

static Ref<DataResult> _failure_of(const Ref<DataResult> &p_result, const PackedStringArray &p_warnings = PackedStringArray()) {
	PackedStringArray warnings = p_warnings;
	warnings.append_array(p_result->get_warnings());
	return DataResult::create(Variant(), p_result->get_error(), p_result->get_error_message(), p_result->get_error_line(), p_result->get_error_column(), p_result->get_error_variable(), warnings);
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

String XMLSerializer::get_layout_path(const String &p_path, const String &p_name) {
	const String extension = p_path.get_extension();
	String base = p_path.substr(0, p_path.length() - (extension.is_empty() ? 0 : extension.length() + 1));
	if (!p_name.is_empty()) {
		base += "." + p_name;
	}
	return base + LAYOUT_SUFFIX + (extension.is_empty() ? String() : "." + extension);
}

// The records of a layout file: five fields in a fixed order; the column key is `type` for `value_type`.
Ref<DataResult> XMLSerializer::write_layout_file(const String &p_path, const Ref<DataLayout> &p_layout, const Ref<XMLOptions> &p_options) {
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
	Ref<XMLOptions> options;
	options.instantiate();
	if (p_options.is_valid()) {
		options->set_indent(p_options->get_indent());
	}
	Ref<XMLWriter> writer = XMLWriter::open(p_path, options);
	Error err = writer->write_records(records);
	const Error closed = writer->close();
	err = err != OK ? err : closed;
	return err == OK ? DataResult::create(Variant(), OK) : _failure(err, vformat("Cannot write the layout file \"%s\".", p_path));
}

Ref<DataResult> XMLSerializer::read_layout_file(const String &p_path, const Ref<XMLOptions> &p_options) {
	Ref<XMLOptions> options;
	options.instantiate();
	Ref<XMLReader> reader = XMLReader::open(p_path, options);
	reader->set_mode(XMLReader::MODE_LIST);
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
static Ref<DataLayout> _layout_for_write(const Variant &p_value, const Ref<XMLOptions> &p_options) {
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
static Ref<DataResult> _layout_for_read(const String &p_path, const Ref<XMLOptions> &p_options) {
	if (!p_path.is_empty()) {
		const String layout_path = XMLSerializer::get_layout_path(p_path, p_options->get_entry_name());
		if (FileAccess::exists(layout_path)) {
			return XMLSerializer::read_layout_file(layout_path, p_options);
		}
	}
	return DataResult::create(p_options->get_layout(), OK);
}

// ---- Writing ----

static bool _holds_only_objects(const Dictionary &p_source) {
	const Array values = p_source.values();
	for (int i = 0; i < values.size(); i++) {
		if (values[i].get_type() != Variant::OBJECT) {
			return false;
		}
	}
	return !values.is_empty();
}

// The plain values of a call, ready for the writer: a list of records, or one value. A Dictionary is a list of entries with the
// attribute `key`, plus `value` for a simple value or the attributes and children of the object. An untyped Dictionary that does
// not hold only objects is one object.
static Ref<DataResult> _to_plain(const Variant &p_value, const Ref<XMLOptions> &p_options) {
	const Ref<DataResult> plain = DataMapper::get_singleton()->try_to_values(p_value, p_options->get_mapping());
	if (!plain->is_ok() || p_value.get_type() != Variant::DICTIONARY || plain->get_value().get_type() != Variant::DICTIONARY) {
		return plain;
	}
	const Dictionary source = p_value;
	// An untyped Dictionary that is not made of objects is one object itself: the top element with its attributes.
	if (!source.is_typed() && !_holds_only_objects(source)) {
		return plain;
	}
	const Dictionary mapped = plain->get_value();
	Array records;
	const Array keys = mapped.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant value = mapped[keys[i]];
		Dictionary record;
		record["key"] = XMLText::scalar_text(keys[i]);
		if (value.get_type() == Variant::DICTIONARY) {
			const Dictionary members = value;
			const Array names = members.keys();
			for (int j = 0; j < names.size(); j++) {
				const String name = String(names[j]);
				if (name == "key") {
					const Variant original = source.get(keys[i], Variant());
					const Object *object = original.get_type() == Variant::OBJECT ? original.operator Object *() : nullptr;
					const String owner = object != nullptr ? String(object->get_class()) : String("the entry");
					return _failure(ERR_DUPLICATE_SYMBOL, vformat("The variable \"key\" of %s collides with the attribute \"key\" of a dictionary entry.", owner), 0, "key");
				}
				record[names[j]] = members[names[j]];
			}
		} else if (value.get_type() != Variant::NIL) {
			record["value"] = value;
		}
		records.push_back(record);
	}
	return DataResult::create(records, OK, String(), 0, 0, String(), plain->get_warnings());
}

// The value is the text when `p_path` is empty.
static Ref<DataResult> _write(const Variant &p_plain, const Ref<XMLOptions> &p_options, const String &p_path) {
	Ref<XMLWriter> writer = p_path.is_empty() ? XMLWriter::open_text(p_options) : XMLWriter::open(p_path, p_options);
	Error err = OK;
	if (p_plain.get_type() == Variant::ARRAY) {
		err = writer->write_records(p_plain);
	} else {
		err = writer->write_document(p_plain);
	}
	const Error closed = writer->close();
	err = err != OK ? err : closed;
	if (err != OK) {
		const String message = writer->get_error_message();
		return _failure(err, !message.is_empty() ? message : (p_path.is_empty() ? String("The value cannot be written as XML.") : vformat("Cannot write \"%s\".", p_path)), 0, writer->get_error_variable());
	}
	return DataResult::create(p_path.is_empty() ? Variant(writer->get_text()) : Variant(), OK);
}

static Ref<DataResult> _serialize(const Variant &p_value, const Ref<XMLOptions> &p_options, const String &p_path) {
	const Ref<DataResult> plain = _to_plain(p_value, p_options);
	if (!plain->is_ok()) {
		return _failure_of(plain);
	}
	const Ref<DataResult> written = _write(plain->get_value(), p_options, p_path);
	if (!written->is_ok() || p_path.is_empty()) {
		return written;
	}
	const Ref<DataLayout> layout = _layout_for_write(p_value, p_options);
	if (layout.is_valid()) {
		const Ref<DataResult> layout_result = XMLSerializer::write_layout_file(XMLSerializer::get_layout_path(p_path, p_options->get_entry_name()), layout, p_options);
		if (!layout_result->is_ok()) {
			return layout_result;
		}
	}
	return written;
}

String XMLSerializer::serialize(const Variant &p_value, const Ref<XMLOptions> &p_options) {
	return _value_or_print(_serialize(p_value, XMLOptions::resolve(p_options), String()), "XMLSerializer");
}

Error XMLSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options) {
	return _error_or_print(_serialize(p_value, XMLOptions::resolve(p_options), p_path), "XMLSerializer");
}

Ref<DataResult> XMLSerializer::try_serialize(const Variant &p_value, const Ref<XMLOptions> &p_options) {
	return _serialize(p_value, XMLOptions::resolve(p_options), String());
}

Ref<DataResult> XMLSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options) {
	return _serialize(p_value, XMLOptions::resolve(p_options), p_path);
}

// ---- Reading ----

// What a call asks for: how the file is read and how the records become the value.
struct XMLShape {
	XMLReader::Mode mode = XMLReader::MODE_AUTO;
	bool keyed = false; // The records are the entries of a Dictionary.
	bool unwrap = false; // A record that holds only `value` is that value.
};

static bool _is_simple_type(uint32_t p_builtin) {
	const Variant::Type type = Variant::Type(p_builtin);
	return type != Variant::NIL && type != Variant::OBJECT && type != Variant::DICTIONARY && type != Variant::ARRAY && !DataMapper::has_parts(type);
}

// The type of a call or its target: a Variant.Type, a class name, a script or a typed Array or Dictionary.
static XMLShape _shape_of(const Variant &p_type) {
	XMLShape shape;
	switch (p_type.get_type()) {
		case Variant::NIL:
			break;
		case Variant::INT: {
			const int64_t type = p_type;
			// A plain Dictionary or another builtin type is one record; only a typed Dictionary reads entries.
			if (type == Variant::ARRAY) {
				shape.mode = XMLReader::MODE_LIST;
			} else if (type == Variant::OBJECT) {
				shape.mode = XMLReader::MODE_OBJECT;
			}
			break;
		}
		case Variant::ARRAY: {
			const Array list = p_type;
			shape.mode = XMLReader::MODE_LIST;
			shape.unwrap = list.is_typed() && _is_simple_type(list.get_typed_builtin());
			break;
		}
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_type;
			shape.mode = XMLReader::MODE_LIST;
			shape.keyed = true;
			shape.unwrap = !dictionary.is_typed_value() || _is_simple_type(dictionary.get_typed_value_builtin());
			break;
		}
		default:
			shape.mode = XMLReader::MODE_OBJECT; // A class name, a script or an object to fill.
			break;
	}
	return shape;
}

static Variant _unwrap(const Variant &p_record) {
	if (p_record.get_type() == Variant::DICTIONARY) {
		const Dictionary record = p_record;
		if (record.size() == 1 && record.has("value")) {
			return record["value"];
		}
	}
	return p_record;
}

// The records of a reader as the value of the shape.
static Ref<DataResult> _read_values(const Ref<XMLReader> &p_reader, const XMLShape &p_shape) {
	Array records;
	while (p_reader->is_open()) {
		const Variant record = p_reader->read_record();
		if (record.get_type() == Variant::NIL) {
			break;
		}
		records.push_back(record);
	}
	const Ref<DataResult> status = p_reader->get_result();
	if (!status->is_ok()) {
		return _failure_of(status);
	}
	Variant values;
	if (p_shape.keyed) {
		Dictionary entries;
		for (int i = 0; i < records.size(); i++) {
			if (records[i].get_type() != Variant::DICTIONARY || !Dictionary(records[i]).has("key")) {
				return _failure(ERR_INVALID_DATA, vformat("Entry %d of the dictionary has no attribute \"key\".", i + 1), 0, String(), status->get_warnings());
			}
			Dictionary rest = Dictionary(records[i]).duplicate();
			const Variant key = rest["key"];
			rest.erase("key");
			entries[key] = p_shape.unwrap && rest.size() == 1 && rest.has("value") ? rest["value"] : Variant(rest);
		}
		values = entries;
	} else if (p_shape.mode == XMLReader::MODE_OBJECT || (p_shape.mode == XMLReader::MODE_AUTO && p_reader->is_single())) {
		values = records.is_empty() ? Variant() : records[0];
	} else if (p_shape.unwrap) {
		for (int i = 0; i < records.size(); i++) {
			records[i] = _unwrap(records[i]);
		}
		values = records;
	} else {
		values = records;
	}
	return DataResult::create(values, OK, String(), 0, 0, String(), status->get_warnings());
}

static Ref<DataResult> _read(const String &p_text_or_path, bool p_file, const Ref<XMLOptions> &p_options, const XMLShape &p_shape) {
	Ref<XMLReader> reader = p_file ? XMLReader::open(p_text_or_path, p_options) : XMLReader::open_text(p_text_or_path, p_options);
	reader->set_mode(p_shape.mode);
	return _read_values(reader, p_shape);
}

static Ref<DataResult> _with_type(const Ref<DataResult> &p_read, const Variant &p_type, const Ref<XMLOptions> &p_options, const String &p_path) {
	if (!p_read->is_ok()) {
		return p_read;
	}
	if (p_type.get_type() != Variant::NIL) {
		const Ref<DataResult> typed = DataMapper::get_singleton()->try_from_values(p_read->get_value(), p_type, p_options->get_mapping());
		PackedStringArray warnings = p_read->get_warnings();
		warnings.append_array(typed->get_warnings());
		if (!typed->is_ok()) {
			return _failure_of(typed, p_read->get_warnings());
		}
		return DataResult::create(typed->get_value(), OK, String(), 0, 0, String(), warnings);
	}
	const Ref<DataResult> layout_result = _layout_for_read(p_path, p_options);
	if (!layout_result->is_ok()) {
		return layout_result;
	}
	const Ref<DataLayout> layout = layout_result->get_value();
	if (layout.is_null()) {
		return p_read;
	}
	const Ref<DataResult> typed = layout->convert_values(p_read->get_value());
	PackedStringArray warnings = p_read->get_warnings();
	warnings.append_array(layout_result->get_warnings());
	warnings.append_array(typed->get_warnings());
	if (!typed->is_ok()) {
		return _failure_of(typed, warnings);
	}
	return DataResult::create(typed->get_value(), OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _with_target(const Ref<DataResult> &p_read, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	if (!p_read->is_ok()) {
		return p_read;
	}
	const Ref<DataResult> filled = DataMapper::get_singleton()->try_from_values_into(p_read->get_value(), p_target, p_options->get_mapping());
	PackedStringArray warnings = p_read->get_warnings();
	warnings.append_array(filled->get_warnings());
	if (!filled->is_ok()) {
		return _failure_of(filled, p_read->get_warnings());
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), warnings);
}

Variant XMLDeserializer::deserialize(const String &p_text, const Variant &p_type, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _value_or_print(_with_type(_read(p_text, false, options, _shape_of(p_type)), p_type, options, String()), "XMLDeserializer");
}

Variant XMLDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _value_or_print(_with_type(_read(p_path, true, options, _shape_of(p_type)), p_type, options, p_path), "XMLDeserializer");
}

Error XMLDeserializer::deserialize_into(const String &p_text, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _error_or_print(_with_target(_read(p_text, false, options, _shape_of(p_target)), p_target, options), "XMLDeserializer");
}

Error XMLDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _error_or_print(_with_target(_read(p_path, true, options, _shape_of(p_target)), p_target, options), "XMLDeserializer");
}

Ref<DataResult> XMLDeserializer::try_deserialize(const String &p_text, const Variant &p_type, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _with_type(_read(p_text, false, options, _shape_of(p_type)), p_type, options, String());
}

Ref<DataResult> XMLDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _with_type(_read(p_path, true, options, _shape_of(p_type)), p_type, options, p_path);
}

Ref<DataResult> XMLDeserializer::try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _with_target(_read(p_text, false, options, _shape_of(p_target)), p_target, options);
}

Ref<DataResult> XMLDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	return _with_target(_read(p_path, true, options, _shape_of(p_target)), p_target, options);
}

// ---- Requests ----

// A request is a custom LoadRequest. The work runs on a worker thread (in a slice of the main thread without threads); the
// DataResult is handed over to the main thread with finish(). Objects are mapped on the main thread unless `build_on_worker`
// is set.
struct XMLJob {
	Ref<LoadRequest> request;
	Ref<XMLOptions> options;
	String path;
	Variant value; // The plain values to write, or the target to fill.
	bool reading = false;
	XMLShape shape;
	Ref<DataLayout> layout; // Written next to the data after a request to serialize.
	Ref<DataResult> result;
	Ref<DataResult> read;
};

static void _finish_job(int64_t p_job) {
	XMLJob *job = (XMLJob *)(intptr_t)p_job;
	if (job->reading && job->read.is_valid()) {
		job->result = _with_target(job->read, job->value, job->options); // The objects are built on the main thread.
	}
	job->request->finish(job->result->get_error(), job->result);
	memdelete(job);
}

static void _run_job(XMLJob *p_job) {
	if (p_job->reading) {
		const Ref<DataResult> read = _read(p_job->path, true, p_job->options, p_job->shape);
		if (p_job->options->is_build_on_worker()) {
			p_job->result = _with_target(read, p_job->value, p_job->options);
		} else {
			p_job->read = read.is_valid() && read->is_ok() ? read : Ref<DataResult>();
			p_job->result = read;
		}
	} else if (p_job->result.is_null()) {
		p_job->result = _write(p_job->value, p_job->options, p_job->path);
		if (p_job->result->is_ok() && p_job->layout.is_valid()) {
			const Ref<DataResult> layout_result = XMLSerializer::write_layout_file(XMLSerializer::get_layout_path(p_job->path, p_job->options->get_entry_name()), p_job->layout, p_job->options);
			p_job->result = layout_result->is_ok() ? p_job->result : layout_result;
		}
	}
	MessageQueue::get_singleton()->push_callable(callable_mp_static(&_finish_job).bind((int64_t)(intptr_t)p_job));
}

#ifdef THREADS_ENABLED
static void _job_task(void *p_job) {
	_run_job((XMLJob *)p_job);
}
#else
static void _job_slice(int64_t p_job) {
	_run_job((XMLJob *)(intptr_t)p_job);
}
#endif

static Ref<LoadRequest> _start_job(XMLJob *p_job, const Ref<XMLOptions> &p_options, const StringName &p_name) {
	p_job->options = XMLOptions::copy_for_request(p_options);
	p_job->request = LoadRequest::create_custom(p_name, 1);
	const Ref<LoadRequest> request = p_job->request;
	request->start();
#ifdef THREADS_ENABLED
	WorkerThreadPool::get_singleton()->add_native_task(&_job_task, p_job, false, "XML request");
#else
	MessageQueue::get_singleton()->push_callable(callable_mp_static(&_job_slice).bind((int64_t)(intptr_t)p_job));
#endif
	return request;
}

Ref<LoadRequest> XMLSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> options = XMLOptions::resolve(p_options);
	const Ref<DataResult> plain = _to_plain(p_value, options);
	XMLJob *job = memnew(XMLJob);
	job->path = p_path;
	job->value = plain->is_ok() ? plain->get_value() : Variant();
	if (!plain->is_ok()) {
		job->result = _failure_of(plain); // The worker writes nothing for values that did not map: it reports the failure.
	} else {
		job->layout = _layout_for_write(p_value, options);
	}
	return _start_job(job, options, "serialize");
}

Ref<LoadRequest> XMLDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options) {
	XMLJob *job = memnew(XMLJob);
	job->path = p_path;
	job->value = p_target;
	job->reading = true;
	job->shape = _shape_of(p_target);
	return _start_job(job, XMLOptions::resolve(p_options), "deserialize");
}

void XMLSerializer::_bind_methods() {
	ClassDB::bind_static_method("XMLSerializer", D_METHOD("serialize", "value", "options"), &XMLSerializer::serialize, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &XMLSerializer::serialize_to_file, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLSerializer", D_METHOD("try_serialize", "value", "options"), &XMLSerializer::try_serialize, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &XMLSerializer::try_serialize_to_file, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &XMLSerializer::request_serialize_to_file, DEFVAL(Ref<XMLOptions>()));
}

void XMLDeserializer::_bind_methods() {
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("deserialize", "text", "type", "options"), &XMLDeserializer::deserialize, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("deserialize_from_file", "path", "type", "options"), &XMLDeserializer::deserialize_from_file, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("deserialize_into", "text", "target", "options"), &XMLDeserializer::deserialize_into, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "options"), &XMLDeserializer::deserialize_from_file_into, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("try_deserialize", "text", "type", "options"), &XMLDeserializer::try_deserialize, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "options"), &XMLDeserializer::try_deserialize_from_file, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("try_deserialize_into", "text", "target", "options"), &XMLDeserializer::try_deserialize_into, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "options"), &XMLDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_static_method("XMLDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "options"), &XMLDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<XMLOptions>()));
}
