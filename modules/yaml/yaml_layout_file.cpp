/**************************************************************************/
/*  yaml_layout_file.cpp                                                  */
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

#include "yaml_layout_file.h"

#include "yaml_options.h"
#include "yaml_reader.h"
#include "yaml_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"

static const char *const LAYOUT_KEYS[] = { "name", "type", "kind", "enum_names", "object_class" };

String YAMLLayoutFile::get_path(const String &p_data_path, const String &p_table) {
	const String base = p_data_path.get_basename();
	const String extension = p_data_path.get_extension();
	return base + (p_table.is_empty() ? String() : "." + p_table) + "_data_layout" + (extension.is_empty() ? String() : "." + extension);
}

Ref<DataResult> YAMLLayoutFile::save(const String &p_data_path, const Ref<DataLayout> &p_layout, const String &p_table) {
	if (p_layout.is_null()) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The layout is null.");
	}
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	mapping->set_enum_form(DataMapperOptions::ENUM_FORM_NAME);
	mapping->set_name_case(DataMapperOptions::NAME_CASE_SNAKE);
	const Ref<DataResult> mapped = DataMapper::get_singleton()->try_to_values(p_layout->get_columns(), mapping);
	if (!mapped->is_ok()) {
		return mapped;
	}
	const Array columns = mapped->get_value();
	Array records;
	for (int i = 0; i < columns.size(); i++) {
		const Dictionary column = columns[i];
		Dictionary record;
		for (const char *key : LAYOUT_KEYS) {
			const String source = String(key) == "type" ? String("value_type") : String(key);
			if (column.has(source)) {
				record[key] = column[source];
			} else if (String(key) == "enum_names") {
				record[key] = Array();
			}
		}
		records.push_back(record);
	}
	Ref<YAMLOptions> options;
	options.instantiate();
	options->set_indent_width(YAMLOptions::get_default()->get_indent_width());
	options->set_quotes(YAMLOptions::get_default()->get_quotes());
	Ref<YAMLWriter> writer = YAMLWriter::open(get_path(p_data_path, p_table), options);
	writer->write_records(records);
	const Error err = writer->close();
	if (err != OK) {
		return DataResult::create(Variant(), err, writer->get_error_message());
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), mapped->get_warnings());
}

Ref<DataResult> YAMLLayoutFile::load(const String &p_data_path, const String &p_table) {
	const String layout_path = get_path(p_data_path, p_table);
	if (!FileAccess::exists(layout_path)) {
		return DataResult::create(Variant(), ERR_FILE_NOT_FOUND, vformat("There is no layout file \"%s\".", layout_path));
	}
	Ref<YAMLOptions> options;
	options.instantiate();
	Ref<YAMLReader> reader = YAMLReader::open(layout_path, options);
	Variant document;
	if (!reader->read_document(document)) {
		return reader->get_result();
	}
	if (document.get_type() != Variant::ARRAY) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, vformat("The layout file \"%s\" is no list of columns.", layout_path));
	}
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	PackedStringArray warnings = reader->get_warnings();
	TypedArray<DataLayoutColumn> columns;
	const Array records = document;
	for (int i = 0; i < records.size(); i++) {
		if (records[i].get_type() != Variant::DICTIONARY) {
			return DataResult::create(Variant(), ERR_INVALID_DATA, vformat("Column %d of \"%s\" is no mapping.", i, layout_path), 0, 0, vformat("[%d]", i), warnings);
		}
		const Dictionary record = records[i];
		Dictionary column;
		const Array keys = record.keys();
		for (int k = 0; k < keys.size(); k++) {
			const Variant key = keys[k];
			const String name = key;
			bool known = false;
			for (const char *layout_key : LAYOUT_KEYS) {
				known = known || name == layout_key;
			}
			if (!known) {
				warnings.push_back(vformat("Column %d of \"%s\" has the unknown field \"%s\", it is skipped.", i, layout_path, name));
				continue;
			}
			column[name == "type" ? String("value_type") : name] = record[key];
		}
		const Ref<DataResult> built = DataMapper::get_singleton()->try_from_values(column, "DataLayoutColumn", mapping);
		if (!built->is_ok()) {
			return DataResult::create(Variant(), built->get_error(), built->get_error_message(), 0, 0, vformat("[%d].%s", i, built->get_error_variable()), warnings);
		}
		columns.push_back(built->get_value());
		const PackedStringArray more = built->get_warnings();
		warnings.append_array(more);
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(columns);
	return DataResult::create(layout, OK, String(), 0, 0, String(), warnings);
}
