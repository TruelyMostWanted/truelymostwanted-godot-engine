/**************************************************************************/
/*  editor_data_file.cpp                                                  */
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

#include "editor_data_file.h"

#include "core/io/data_table.h"
#include "core/io/data_table_load_task.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"

bool EditorDataFile::is_large(const String &p_path) {
	if (!p_path.is_resource_file() || !FileAccess::exists(p_path)) {
		return false;
	}
	if (DataTable::get_format_from_path(p_path) == DataTable::FORMAT_MAX) {
		return false;
	}
	const String type = ResourceLoader::get_resource_type(p_path);
	if (type != "JSON" && !ClassDB::is_parent_class(type, "TextDataFormat")) {
		return false; // .gdtable, SQLite, translation CSVs and catalogs: not a model.
	}
	return FileAccess::get_size(p_path) > DataTableLoadTask::get_document_limit();
}

Ref<EditorDataFile> EditorDataFile::find(const String &p_path) {
	const ObjectID *id = files.getptr(p_path);
	return id ? Ref<EditorDataFile>(ObjectDB::get_instance<EditorDataFile>(*id)) : Ref<EditorDataFile>();
}

Ref<EditorDataFile> EditorDataFile::find_loading(const Resource *p_resource) {
	if (p_resource == nullptr) {
		return Ref<EditorDataFile>();
	}
	const Ref<EditorDataFile> file = find(p_resource->get_path());
	return file.is_valid() && file->resource.ptr() == p_resource && file->is_loading() ? file : Ref<EditorDataFile>();
}

Ref<EditorDataFile> EditorDataFile::open(const String &p_path) {
	if (p_path.is_empty() || p_path.contains("::")) {
		return Ref<EditorDataFile>(); // Scene-embedded: not a file.
	}
	Ref<EditorDataFile> file = find(p_path);
	if (file.is_valid()) {
		file->open_count++;
		return file;
	}
	file.instantiate();
	file->path = p_path;
	if (is_large(p_path)) {
		Ref<DataTableReader> reader;
		reader.instantiate();
		if (reader->open(p_path) != OK) {
			return Ref<EditorDataFile>();
		}
		file->kind = KIND_TABLE;
		file->table.instantiate();
		file->table->set_path_cache(p_path); // Not in ResourceCache: the JSON/CSV resource of the path stays its own.
		file->resource = file->table;
		file->load.instantiate();
		const Error err = file->load->start(reader, file->table, callable_mp(file.ptr(), &EditorDataFile::_load_chunk), callable_mp(file.ptr(), &EditorDataFile::_load_end));
		ERR_FAIL_COND_V(err != OK, Ref<EditorDataFile>());
	} else {
		file->kind = KIND_TEXT;
		file->resource = ResourceLoader::load(p_path);
		if (file->resource.is_null()) {
			return Ref<EditorDataFile>();
		}
	}
	file->open_count = 1;
	files[p_path] = file->get_instance_id();
	return file;
}

void EditorDataFile::close() {
	ERR_FAIL_COND(open_count <= 0);
	open_count--;
	if (open_count > 0) {
		return;
	}
	if (load.is_valid()) {
		load->cancel();
	}
	if (files.has(path) && files[path] == get_instance_id()) {
		files.erase(path);
	}
}

bool EditorDataFile::is_loading() const {
	return load.is_valid() && load->is_loading();
}

float EditorDataFile::get_progress() const {
	return is_loading() ? load->get_progress() : 1.0f;
}

int64_t EditorDataFile::get_rows_read() const {
	return table.is_valid() ? table->get_row_count() : 0;
}

void EditorDataFile::_load_chunk(int p_rows) {
	emit_signal(SNAME("load_progressed"), load->get_progress());
}

void EditorDataFile::_load_end(Error p_error) {
	load_error = p_error;
	emit_signal(SNAME("load_finished"), p_error);
}

EditorDataFile::~EditorDataFile() {
	if (files.has(path) && files[path] == get_instance_id()) {
		files.erase(path);
	}
}

void EditorDataFile::_bind_methods() {
	ADD_SIGNAL(MethodInfo("load_progressed", PropertyInfo(Variant::FLOAT, "progress")));
	ADD_SIGNAL(MethodInfo("load_finished", PropertyInfo(Variant::INT, "error")));
}
