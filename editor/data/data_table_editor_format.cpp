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

#include "editor/data/editor_data_formats.h"

String DataTableEditorFormat::get_format_name() const {
	return table_format == DataTable::FORMAT_BINARY ? String("Binary") : DataTable::get_format_name(table_format);
}

PackedStringArray DataTableEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	const DataTableCodec *codec = DataTable::get_codec(table_format);
	if (codec && codec->extensions) {
		for (const String &ending : String(codec->extensions).split(",", false)) {
			endings.push_back(ending.strip_edges().to_lower());
		}
	}
	return endings;
}

bool DataTableEditorFormat::nests() const {
	const DataTableCodec *codec = DataTable::get_codec(table_format);
	return codec && !codec->flat && table_format != DataTable::FORMAT_BINARY;
}

PackedStringArray DataTableEditorFormat::list_tables(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTable::get_file_table_names(p_path);
}

void DataTableEditorFormat::register_all() {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	ERR_FAIL_NULL(formats);
	for (int format = 0; format < DataTable::FORMAT_MAX; format++) {
		if (DataTable::get_codec(DataTable::Format(format))) {
			formats->register_format(memnew(DataTableEditorFormat(DataTable::Format(format))));
		}
	}
}

PackedStringArray DataTableEditorFormat::get_table_file_filters() {
	PackedStringArray filters;
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	ERR_FAIL_NULL_V(formats, filters);
	for (const Ref<EditorDataFormat> &format : formats->get_formats_list()) {
		if (Object::cast_to<DataTableEditorFormat>(format.ptr())) {
			filters.push_back(EditorDataFormats::get_format_filter(format));
		}
	}
	return filters;
}
