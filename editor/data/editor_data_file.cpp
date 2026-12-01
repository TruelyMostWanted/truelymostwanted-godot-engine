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
#include "editor/data/data_file_table.h"

bool EditorDataFile::is_large(const String &p_path) {
	if (p_path.contains("::") || DataTableLoadTask::check_path(p_path) != OK) {
		return false;
	}
	const String type = ResourceLoader::get_resource_type(p_path);
	if (type != "JSON" && !ClassDB::is_parent_class(type, "TextDataFormat")) {
		return false; // .gdtable, SQLite, translation CSVs and catalogs load as they are.
	}
	return FileAccess::get_size(p_path) > DataTableLoadTask::get_document_limit();
}

Ref<EditorDataFile> EditorDataFile::open(const String &p_path) {
	Ref<EditorDataFile> file;
	file.instantiate();
	file->path = p_path;
	file->file_table.instantiate();
	file->table = file->file_table->get_table();
	file->table->set_path_cache(p_path); // Not in ResourceCache: the JSON/CSV resource of the path stays its own.
	file->load.instantiate();
	const Error err = file->load->start(p_path, Ref<SerializerOptions>(), Ref<DataTableSchema>(), file->table, Callable(), callable_mp(file.ptr(), &EditorDataFile::_load_end));
	ERR_FAIL_COND_V_MSG(err != OK, Ref<EditorDataFile>(), vformat("Cannot load \"%s\": %s.", p_path, error_names[err]));
	return file;
}

void EditorDataFile::close() {
	if (load.is_valid()) {
		load->cancel();
	}
}

bool EditorDataFile::is_loading() const {
	return load.is_valid() && load->is_loading();
}

bool EditorDataFile::is_reading_file() const {
	return load.is_valid() && load->is_reading_file();
}

float EditorDataFile::get_progress() const {
	return is_loading() ? load->get_progress() : 1.0f;
}

void EditorDataFile::_load_end(Error p_error) {
	load_error = p_error;
	emit_signal(SNAME("load_finished"), p_error);
}

Error EditorDataFile::save() {
	ERR_FAIL_COND_V_MSG(is_loading() || saving, ERR_BUSY, vformat("\"%s\" is loading or saving.", path));
	// A load that stopped holds part of the file: saving it would cut the file there.
	if (get_load_error() != OK) {
		return ERR_FILE_CORRUPT;
	}
	const Ref<DataTable> snapshot = table->create_snapshot();
	saving = true;
#ifdef THREADS_ENABLED
	save_task = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(&EditorDataFile::_save_run).bind(snapshot, path, get_instance_id()), true, "Save table file");
#else
	// Without threads (Web) the save runs on the main thread: one frame later, so "Saving" shows first.
	callable_mp_static(&EditorDataFile::_save_run).call_deferred(snapshot, path, get_instance_id());
#endif
	return OK;
}

void EditorDataFile::_save_run(const Ref<DataTable> &p_snapshot, const String &p_path, ObjectID p_file) {
	const Error err = p_snapshot->save(p_path);
	callable_mp_static(&EditorDataFile::_save_end).call_deferred(p_file, err);
}

void EditorDataFile::_save_end(ObjectID p_file, Error p_error) {
	EditorDataFile *file = ObjectDB::get_instance<EditorDataFile>(p_file);
	if (!file) {
		return; // Closed while saving: the destructor waited for the task.
	}
	if (file->save_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(file->save_task); // Done already.
		file->save_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	file->saving = false;
	file->emit_signal(SNAME("save_finished"), p_error);
}

EditorDataFile::~EditorDataFile() {
	close();
	if (save_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(save_task);
	}
}

void EditorDataFile::_bind_methods() {
	ADD_SIGNAL(MethodInfo("load_finished", PropertyInfo(Variant::INT, "error")));
	ADD_SIGNAL(MethodInfo("save_finished", PropertyInfo(Variant::INT, "error")));
}
