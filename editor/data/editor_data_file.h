/**************************************************************************/
/*  editor_data_file.h                                                    */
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

#pragma once

#include "core/io/data_table_view.h"
#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "editor/data/editor_data_table.h"

class DataTable;
class DataTableLoadTask;
class SerializerOptions;

// A table file above filesystem/data_tables/document_limit_mb in the editor (#554): a DataTable filled in chunks by a
// DataTableLoadTask, with no text and no Variant tree. The table is the one of an EditorDataTable without a resource, so
// the Tables dock edits it with DataOperations once it is loaded (#555); save() writes it in the background. A file
// above filesystem/data_tables/memory_budget_mb (CSV, JSON, binary rows) is a DataTableView instead (#557): its table is
// the page that the view reads, edits go through the view and save() writes the file on the caller. Not bound.
class EditorDataFile : public RefCounted {
	GDCLASS(EditorDataFile, RefCounted);

	String path;
	Ref<EditorDataTable> file_table;
	Ref<DataTable> table;
	Ref<DataTableLoadTask> load;
	Ref<DataTableView> view; // Set for a file above the memory budget; then there is no load task.
	bool view_load_signaled = false;
	Ref<Resource> layout; // A JSON or XML instance with the layout of the file, kept when it is saved.
	Error load_error = OK;
	WorkerThreadPool::TaskID save_task = WorkerThreadPool::INVALID_TASK_ID;
	bool saving = false;

	static Ref<Resource> _detect_layout(const String &p_path);
	void _load_end(Error p_error);
	void _view_state_changed(int p_state);
	static void _save_run(const Ref<DataTable> &p_snapshot, const String &p_path, const Ref<Resource> &p_layout, ObjectID p_file);
	static void _save_end(ObjectID p_file, Error p_error);

protected:
	static void _bind_methods();

public:
	// A table file (JSON or a TextDataFile) larger than the document limit.
	static bool is_large(const String &p_path);
	// Starts loading the file; null if it cannot be loaded (check_path() error). Errors of the file arrive in load_finished.
	static Ref<EditorDataFile> open(const String &p_path);

	// Cancels a running load (without asking).
	void close();
	String get_path() const { return path; }
	Ref<DataTable> get_table() const { return table; }
	Ref<EditorDataTable> get_file_table() const { return file_table; }
	// The view of a file above the memory budget, null for the files that load whole.
	Ref<DataTableView> get_view() const { return view; }
	bool is_paged() const { return view.is_valid(); }
	// Writes the table to the file in the background: a snapshot of the columns is taken now (edits stay allowed), a
	// worker streams it through the record writers into `<path>.tmp` and renames it (DataTable.save()). The result
	// arrives in save_finished. ERR_BUSY while loading or saving. A paged file is written by DataTableView.save() on the
	// caller (save_finished is emitted before this returns); the edits of the page and of the other pages are in it.
	Error save();
	bool is_saving() const { return saving; }
	bool is_loading() const;
	bool is_reading_file() const;
	float get_progress() const;
	Error get_load_error() const { return load_error; }

	~EditorDataFile();
};
