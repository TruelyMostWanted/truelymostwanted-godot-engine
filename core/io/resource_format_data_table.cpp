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
#include "core/io/file_access.h"

Ref<Resource> ResourceFormatLoaderRemovedDataTable::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	const bool found = FileAccess::exists(p_path);
	if (r_error) {
		*r_error = found ? ERR_FILE_UNRECOGNIZED : ERR_FILE_NOT_FOUND;
	}
	ERR_FAIL_COND_V_MSG(!found, Ref<Resource>(), vformat("Cannot open \"%s\": the file does not exist.", p_path));
	ERR_FAIL_V_MSG(Ref<Resource>(), vformat("Cannot open \"%s\" as a table: %s", p_path, DataTable::get_removed_format_error(p_path)));
}

void ResourceFormatLoaderRemovedDataTable::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("gdtable");
}

bool ResourceFormatLoaderRemovedDataTable::recognize_path(const String &p_path, const String &p_for_type) const {
	return p_path.get_extension().to_lower() == "gdtable";
}

String ResourceFormatLoaderRemovedDataTable::get_resource_type(const String &p_path) const {
	return recognize_path(p_path) ? "Resource" : "";
}
