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

#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"

class DataTable;
class DataTableLoadTask;

// One model per data file in the editor (#554): the Data Table dock, the Data Tree and the Script tab are views of it. A
// file up to application/data_tables/document_limit_mb is KIND_TEXT (the cached resource with its text); a larger table
// file is KIND_TABLE: a DataTable filled in chunks by a DataTableLoadTask, with no text and no Variant tree. Not bound.
class EditorDataFile : public RefCounted {
	GDCLASS(EditorDataFile, RefCounted);

public:
	enum Kind {
		KIND_TEXT,
		KIND_TABLE,
	};

private:
	static inline HashMap<String, ObjectID> files;

	String path;
	Kind kind = KIND_TEXT;
	Ref<Resource> resource; // KIND_TEXT: the cached instance; KIND_TABLE: the DataTable (path set, not cached).
	Ref<DataTable> table;
	Ref<DataTableLoadTask> load;
	int open_count = 0;
	Error load_error = OK;

	void _load_chunk(int p_rows);
	void _load_end(Error p_error);

protected:
	static void _bind_methods();

public:
	// A table file (JSON or a TextDataFormat) larger than the document limit: it opens as KIND_TABLE.
	static bool is_large(const String &p_path);
	// The model of the file, opened or shared (open_count + 1); null for an embedded resource ("" or "::") or an error.
	static Ref<EditorDataFile> open(const String &p_path);
	// The open model of a path, or null.
	static Ref<EditorDataFile> find(const String &p_path);
	// The model that shows `p_resource` while it loads (KIND_TABLE), or null.
	static Ref<EditorDataFile> find_loading(const Resource *p_resource);

	// A view lets go of the model; the last one cancels a running load (without asking) and frees the registry entry.
	void close();
	String get_path() const { return path; }
	Kind get_kind() const { return kind; }
	Ref<Resource> get_resource() const { return resource; }
	Ref<DataTable> get_table() const { return table; }
	bool is_loading() const;
	float get_progress() const;
	int64_t get_rows_read() const;
	Error get_load_error() const { return load_error; }

	~EditorDataFile();
};
