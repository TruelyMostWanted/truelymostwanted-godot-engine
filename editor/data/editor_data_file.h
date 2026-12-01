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

#include "core/object/ref_counted.h"

class DataTable;
class DataTableLoadTask;

// A table file above application/data_tables/document_limit_mb in the editor (#554): a DataTable filled in chunks by a
// DataTableLoadTask, with no text and no Variant tree. The Data Table dock shows it read-only. Not bound.
class EditorDataFile : public RefCounted {
	GDCLASS(EditorDataFile, RefCounted);

	String path;
	Ref<DataTable> table;
	Ref<DataTableLoadTask> load;
	Error load_error = OK;

	void _load_end(Error p_error);

protected:
	static void _bind_methods();

public:
	// A table file (JSON or a TextDataFormat) larger than the document limit.
	static bool is_large(const String &p_path);
	// Starts loading the file; null if it cannot be loaded (check_path() error). Errors of the file arrive in load_finished.
	static Ref<EditorDataFile> open(const String &p_path);

	// Cancels a running load (without asking).
	void close();
	String get_path() const { return path; }
	Ref<DataTable> get_table() const { return table; }
	bool is_loading() const;
	bool is_reading_file() const;
	float get_progress() const;
	Error get_load_error() const { return load_error; }

	~EditorDataFile();
};
