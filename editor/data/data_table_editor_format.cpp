/**************************************************************************/
/*  data_table_editor_format.cpp                                          */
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

#include "data_table_editor_format.h"

#include "core/io/data_table.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"

PackedStringArray DataTableEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("gdtable");
	return endings;
}

Ref<DataResult> DataTableEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	Error err = OK;
	const Ref<DataTable> table = ResourceLoader::load(p_path, "DataTable", ResourceFormatLoader::CACHE_MODE_IGNORE, &err);
	if (table.is_null()) {
		return DataResult::create(Variant(), err == OK ? ERR_FILE_UNRECOGNIZED : err, vformat("Cannot read the table \"%s\".", p_path));
	}
	Array records;
	for (int i = 0; i < table->get_row_count(); i++) {
		records.push_back(table->get_row(i));
	}
	return DataResult::create(records, OK);
}

Variant DataTableEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	const Ref<DataResult> result = read_file(p_path);
	return result->is_ok() ? result->get_value() : Variant();
}

Ref<DataResult> DataTableEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	if (p_values.get_type() != Variant::ARRAY) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "A table takes a list of records.");
	}
	const Ref<DataTable> table = DataTable::create_from_records(p_values);
	const Error err = ResourceSaver::save(table, p_path);
	return DataResult::create(err == OK ? Variant(p_path) : Variant(), err, err == OK ? String() : vformat("Cannot write the table \"%s\".", p_path));
}
