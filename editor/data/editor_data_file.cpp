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
#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/serializer_options.h"
#include "core/io/xml_format.h"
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

// The layout of the file: its text formats keep it when the table is saved. A compact JSON file stays one line, an indented one
// keeps its indent (the first indented line of the first 64 KiB). Other formats use the writer's own layout.
Ref<SerializerOptions> EditorDataFile::_detect_options(const String &p_path) {
	Ref<SerializerOptions> options;
	options.instantiate();
	Ref<JSON> json_format;
	Ref<XML> xml_format;
	const String extension = p_path.get_extension().to_lower();
	if (extension != "json" && extension != "xml") {
		return options;
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return options;
	}
	const Vector<uint8_t> head = file->get_buffer(64 * 1024);
	const int64_t size = head.size();
	int64_t line = 0;
	int64_t newlines = 0;
	String indent;
	for (int64_t i = 0; i < size; i++) {
		if (head[i] != '\n') {
			continue;
		}
		newlines++;
		line = i + 1;
		int64_t end = line;
		while (end < size && (head[end] == ' ' || head[end] == '\t')) {
			end++;
		}
		if (end > line && end < size && head[end] != '\n' && head[end] != '\r') {
			indent = String::utf8(reinterpret_cast<const char *>(head.ptr()) + line, int(end - line));
			break;
		}
	}
	// No line break in the first 64 KiB (or only a final one): compact.
	const bool has_indent = (indent.is_empty() && newlines <= 1 && size > 0) || !indent.is_empty();
	if (extension == "json") {
		json_format.instantiate();
		options->set_format(json_format);
		if (has_indent) {
			json_format->set_indent(indent);
		}
	} else {
		xml_format.instantiate();
		options->set_format(xml_format);
		if (has_indent) {
			xml_format->set_indent(indent);
		}
	}
	// The separators: a space after the first ":" and the first "," outside a string (Python's json.dumps writes both).
	if (extension == "json") {
		int spacing = 0;
		bool in_string = false;
		bool colon_seen = false;
		bool comma_seen = false;
		for (int64_t i = 0; i + 1 < size && !(colon_seen && comma_seen); i++) {
			const uint8_t c = head[i];
			if (in_string) {
				if (c == '\\') {
					i++;
				} else if (c == '"') {
					in_string = false;
				}
			} else if (c == '"') {
				in_string = true;
			} else if (c == ':' && !colon_seen) {
				colon_seen = true;
				spacing |= head[i + 1] == ' ' ? JSON::SPACE_AFTER_COLON : 0;
			} else if (c == ',' && !comma_seen) {
				comma_seen = true;
				spacing |= head[i + 1] == ' ' ? JSON::SPACE_AFTER_COMMA : 0;
			}
		}
		json_format->set_spacing(spacing);
	}
	return options;
}

Ref<EditorDataFile> EditorDataFile::open(const String &p_path) {
	Ref<EditorDataFile> file;
	file.instantiate();
	file->path = p_path;
	file->options = _detect_options(p_path);
	file->file_table.instantiate();
	file->table = file->file_table->get_table();
	// Above the memory budget the file is paged: the table of the view is the page (CSV, JSON, binary rows). A file that
	// cannot be paged (not table-shaped) loads as before, which reports the error.
	if (DataTableView::needs_view(p_path, file->options)) {
		Ref<DataTableView> view;
		view.instantiate();
		if (view->open(p_path, file->options) == OK) {
			file->view = view;
			file->file_table->use_table(view->get_table());
			file->table = view->get_table();
			file->table->set_path_cache(p_path);
			view->connect(SNAME("state_changed"), callable_mp(file.ptr(), &EditorDataFile::_view_state_changed));
			file->view_load_signaled = view->get_state() == DataTableView::STATE_READY; // A binary file knows its rows.
			return file;
		}
	}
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
	if (view.is_valid()) {
		const Callable callable = callable_mp(this, &EditorDataFile::_view_state_changed);
		if (view->is_connected(SNAME("state_changed"), callable)) { // Closing twice (the destructor) is fine.
			view->disconnect(SNAME("state_changed"), callable);
		}
		view->close();
	}
}

bool EditorDataFile::is_loading() const {
	if (view.is_valid()) {
		return view->get_state() == DataTableView::STATE_INDEXING;
	}
	return load.is_valid() && load->is_loading();
}

bool EditorDataFile::is_reading_file() const {
	return load.is_valid() && load->is_reading_file();
}

float EditorDataFile::get_progress() const {
	if (view.is_valid()) {
		return is_loading() ? view->get_progress() : 1.0f;
	}
	return is_loading() ? load->get_progress() : 1.0f;
}

// The indexing of a paged file ends: the rows are counted and the first page is shown.
void EditorDataFile::_view_state_changed(int p_state) {
	if (p_state == DataTableView::STATE_READY && !view_load_signaled) {
		view_load_signaled = true;
		load_error = OK;
		emit_signal(SNAME("load_finished"), int(OK));
	} else if (p_state == DataTableView::STATE_ERROR && !view_load_signaled) {
		view_load_signaled = true;
		load_error = ERR_FILE_CORRUPT;
		emit_signal(SNAME("load_finished"), int(ERR_FILE_CORRUPT));
	}
}

void EditorDataFile::_load_end(Error p_error) {
	load_error = p_error;
	emit_signal(SNAME("load_finished"), p_error);
}

Error EditorDataFile::save() {
	if (view.is_valid()) {
		// Synchronous: the view writes the changed file next to the file and replaces it (the page reader is closed first).
		ERR_FAIL_COND_V_MSG(view->get_state() != DataTableView::STATE_READY, ERR_BUSY, vformat("\"%s\" is indexing or scanning.", path));
		const Error err = view->save();
		emit_signal(SNAME("save_finished"), int(err));
		return err;
	}
	ERR_FAIL_COND_V_MSG(is_loading() || saving, ERR_BUSY, vformat("\"%s\" is loading or saving.", path));
	// A load that stopped holds part of the file: saving it would cut the file there.
	if (get_load_error() != OK) {
		return ERR_FILE_CORRUPT;
	}
	const Ref<DataTable> snapshot = table->create_snapshot();
	saving = true;
#ifdef THREADS_ENABLED
	save_task = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(&EditorDataFile::_save_run).bind(snapshot, path, options, get_instance_id()), true, "Save table file");
#else
	// Without threads (Web) the save runs on the main thread: one frame later, so "Saving" shows first.
	callable_mp_static(&EditorDataFile::_save_run).call_deferred(snapshot, path, options, get_instance_id());
#endif
	return OK;
}

void EditorDataFile::_save_run(const Ref<DataTable> &p_snapshot, const String &p_path, const Ref<SerializerOptions> &p_options, ObjectID p_file) {
	const Error err = p_snapshot->save(p_path, p_options);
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
