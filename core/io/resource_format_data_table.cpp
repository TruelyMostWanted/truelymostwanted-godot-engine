/**************************************************************************/
/*  resource_format_data_table.cpp                                        */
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

#include "resource_format_data_table.h"

#include "core/io/data_table.h"

static void _data_table_extensions(List<String> *p_extensions) {
	for (int format = 0; format < DataTable::FORMAT_MAX; format++) {
		const DataTableCodec *codec = DataTable::get_codec(DataTable::Format(format));
		if (codec) {
			for (const String &extension : String(codec->extensions).split(",")) {
				p_extensions->push_back(extension);
			}
		}
	}
}

Ref<Resource> ResourceFormatLoaderDataTable::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	const Ref<DataTable> table = DataTable::load_table(p_path);
	if (r_error) {
		*r_error = table.is_valid() ? OK : ERR_FILE_CORRUPT;
	}
	return table;
}

void ResourceFormatLoaderDataTable::get_recognized_extensions(List<String> *p_extensions) const {
	_data_table_extensions(p_extensions);
}

bool ResourceFormatLoaderDataTable::recognize_path(const String &p_path, const String &p_for_type) const {
	return p_for_type == "DataTable" && DataTable::get_format_from_path(p_path) != DataTable::FORMAT_MAX;
}

bool ResourceFormatLoaderDataTable::handles_type(const String &p_type) const {
	return p_type == "DataTable";
}

String ResourceFormatLoaderDataTable::get_resource_type(const String &p_path) const {
	return String(); // The files keep the type of their own loader in the FileSystem.
}

Error ResourceFormatSaverDataTable::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	const Ref<DataTable> table = p_resource;
	ERR_FAIL_COND_V(table.is_null(), ERR_INVALID_PARAMETER);
	return table->save(p_path);
}

void ResourceFormatSaverDataTable::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (recognize(p_resource)) {
		_data_table_extensions(p_extensions);
	}
}

bool ResourceFormatSaverDataTable::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<DataTable>(p_resource.ptr()) != nullptr;
}
