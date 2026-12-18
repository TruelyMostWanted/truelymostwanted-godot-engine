/**************************************************************************/
/*  csv.cpp                                                               */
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

#include "csv.h"

#include "csv_options.h"
#include "csv_reader.h"

#include "core/io/data_result.h"
#include "core/io/text_values.h"
#include "core/object/class_db.h"

Error CSV::_text_changed() {
	Ref<CSVOptions> options;
	options.instantiate(); // The defaults of the class, not of the project: a file reads the same in every project.
	if (get_file_path().get_extension().to_lower() == "tsv") {
		options->set_separator("\t");
	}
	const Ref<CSVReader> reader = CSVReader::open_text(text, options);
	const PackedStringArray columns = reader->get_column_names();
	Array rows;
	while (true) {
		const Variant record = reader->read_record();
		if (record.get_type() != Variant::DICTIONARY) {
			break;
		}
		Dictionary row = record;
		for (int i = row.size(); i < columns.size(); i++) {
			row[columns[i]] = String(); // A short line: every row has every column.
		}
		rows.push_back(row);
	}
	const Ref<DataResult> result = reader->get_result();
	const bool valid = result->is_ok();
	if (!valid) {
		error_message = result->get_error_message();
		error_line = result->get_error_line();
		error_column = result->get_error_column();
	}
	data = valid ? rows : Array();
	TextValues::make_tree_read_only(data);
	packed_text.take(text);
	emit_changed();
	return valid ? OK : ERR_PARSE_ERROR;
}

void CSV::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_data"), &CSV::get_data);

	// Stored, so that duplicate() keeps the text. The Inspector shows a preview of the file instead of both.
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_data");
}

CSV::CSV() {
	data.make_read_only();
}
