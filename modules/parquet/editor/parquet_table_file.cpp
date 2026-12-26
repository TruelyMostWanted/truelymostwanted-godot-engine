/**************************************************************************/
/*  parquet_table_file.cpp                                                */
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

#include "parquet_table_file.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

// ParquetTableFile

void ParquetTableFile::_bind_methods() {
	// For the Tables dock, which reaches the module through ClassDB.
	ClassDB::bind_method(D_METHOD("get_file_size"), &ParquetTableFile::get_file_size);
}

int64_t ParquetTableFile::get_file_size() const {
	const String path = get_path();
	return path.is_empty() || !FileAccess::exists(path) ? 0 : int64_t(FileAccess::get_size(path));
}

// ResourceFormatLoaderParquetTableFile

Ref<Resource> ResourceFormatLoaderParquetTableFile::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	const bool exists = FileAccess::exists(p_path);
	if (r_error) {
		*r_error = exists ? OK : ERR_FILE_NOT_FOUND;
	}
	if (!exists) {
		return Ref<Resource>();
	}
	// Nothing is read here: the Tables dock reads the records.
	Ref<ParquetTableFile> file;
	file.instantiate();
	const String path = p_original_path.is_empty() ? p_path : p_original_path;
	const bool ignores_cache = p_cache_mode == CACHE_MODE_IGNORE || p_cache_mode == CACHE_MODE_IGNORE_DEEP;
	if (ignores_cache || ResourceCache::has(path)) {
		file->set_path_cache(path);
	} else {
		file->set_path(path); // ResourceLoader does not register a resource that has its path already: every load would be a new one.
	}
	return file;
}

void ResourceFormatLoaderParquetTableFile::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("parquet");
}

bool ResourceFormatLoaderParquetTableFile::handles_type(const String &p_type) const {
	return p_type == "ParquetTableFile";
}

String ResourceFormatLoaderParquetTableFile::get_resource_type(const String &p_path) const {
	return p_path.has_extension("parquet") ? "ParquetTableFile" : String();
}
