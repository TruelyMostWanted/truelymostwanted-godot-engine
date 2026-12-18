/**************************************************************************/
/*  csv_layout_file.cpp                                                   */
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

#include "csv_layout_file.h"

#include "csv_reader.h"
#include "csv_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"

static const char *LAYOUT_COLUMNS[] = { "name", "type", "kind", "enum_names", "object_class" };

String CSVLayoutFile::get_path(const String &p_data_path) {
	return p_data_path.get_basename() + "_data_layout." + p_data_path.get_extension();
}

bool CSVLayoutFile::exists(const String &p_data_path) {
	return FileAccess::exists(get_path(p_data_path));
}

Ref<DataResult> CSVLayoutFile::load(const String &p_data_path) {
	const String path = get_path(p_data_path);
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_header(true);
	options->set_separator(",");
	Ref<CSVReader> reader = CSVReader::open(path, options);
	reader->refuse_similar_names();
	Array records;
	while (true) {
		const Variant record = reader->read_record();
		if (record.get_type() != Variant::DICTIONARY) {
			break;
		}
		// The file says `type`; the class says `value_type`. A cell that is empty keeps the default (Decisions Q4).
		Dictionary renamed;
		const Dictionary source = record;
		for (const Variant &key : source.get_key_list()) {
			const String cell = source[key];
			if (!cell.is_empty()) {
				renamed[String(key) == "type" ? Variant("value_type") : key] = cell;
			}
		}
		records.push_back(renamed);
	}
	const Ref<DataResult> read = reader->get_result();
	if (!read->is_ok()) {
		return DataResult::create(Variant(), read->get_error(), vformat("Layout file \"%s\": %s", path, read->get_error_message()), read->get_error_line(), read->get_error_column());
	}
	Array prototype;
	prototype.set_typed(Variant::OBJECT, StringName("DataLayoutColumn"), Variant());
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	const Ref<DataResult> converted = DataMapper::get_singleton()->try_from_values(records, prototype, mapping);
	if (!converted->is_ok()) {
		return DataResult::create(Variant(), converted->get_error(), vformat("Layout file \"%s\": %s", path, converted->get_error_message()), 0, 0, converted->get_error_variable());
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(converted->get_value());
	return DataResult::create(layout, OK, String(), 0, 0, String(), converted->get_warnings());
}

Error CSVLayoutFile::save(const String &p_data_path, const Ref<DataLayout> &p_layout, String *r_message) {
	ERR_FAIL_COND_V(p_layout.is_null(), ERR_INVALID_PARAMETER);
	DataMapper::Settings settings; // Decisions Q2: fixed, whatever the data file uses.
	settings.enum_form = DataMapperOptions::ENUM_FORM_NAME;
	settings.color_form = DataMapperOptions::COLOR_FORM_HEX;
	settings.name_case = DataMapperOptions::NAME_CASE_SNAKE;
	settings.text = true;
	Ref<CSVOptions> options;
	options.instantiate();
	options->set_header(true);
	options->set_separator(",");
	// The five names go in as a layout, so the header is written even when there is no column.
	TypedArray<DataLayoutColumn> header_columns;
	for (const char *name : LAYOUT_COLUMNS) {
		Ref<DataLayoutColumn> header_column;
		header_column.instantiate();
		header_column->set_name(name);
		header_columns.push_back(header_column);
	}
	Ref<DataLayout> header_layout;
	header_layout.instantiate();
	header_layout->set_columns(header_columns);
	options->set_layout(header_layout);
	Ref<CSVWriter> writer = CSVWriter::open(get_path(p_data_path), options);
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	Error err = OK;
	String message;
	for (int i = 0; i < columns.size() && err == OK; i++) {
		Ref<DataResult> plain_result;
		plain_result.instantiate();
		const Variant plain = DataMapper::get_singleton()->value_to_plain(columns[i], PropertyInfo(), settings, vformat("columns[%d]", i), plain_result.ptr());
		if (!plain_result->is_ok() || plain.get_type() != Variant::DICTIONARY) {
			err = plain_result->is_ok() ? ERR_INVALID_DATA : plain_result->get_error();
			message = plain_result->get_error_message();
			break;
		}
		const Dictionary source = plain;
		Dictionary row; // Always five fields, in this order (Decisions Q4).
		for (const char *name : LAYOUT_COLUMNS) {
			const String source_name = String(name) == "type" ? String("value_type") : String(name);
			row[name] = source.get(source_name, String());
		}
		err = writer->write_record(row);
	}
	if (err == OK) {
		err = writer->close();
	} else {
		writer->close();
	}
	if (err != OK && r_message != nullptr) {
		*r_message = message.is_empty() ? writer->get_result()->get_error_message() : message;
	}
	return err;
}
