/**************************************************************************/
/*  data_table_preview_inspector_plugin.h                                 */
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

#include "core/io/data_table.h"
#include "core/variant/variant.h"
#include "editor/inspector/editor_inspector.h"
#include "scene/gui/box_container.h"

class EditorDataTableGrid;
class Label;

// The inspector preview of a table-shaped data file (#556): "100,000 rows × 10 columns", the columns with their
// types and the first rows in a read-only grid. It reads the `data` of the resource (JSON, YAML, TOML) in place: the
// rows are counted from the size of the list, the types come from the first SCAN_ROWS rows and only PREVIEW_ROWS rows
// are copied into a DataTable, so the cost does not grow with the file. Editing happens in the Data Table dock.
class DataTablePreview : public VBoxContainer {
	GDCLASS(DataTablePreview, VBoxContainer);

public:
	static constexpr int PREVIEW_ROWS = 10;
	static constexpr int SCAN_ROWS = 100;
	static constexpr int MAX_ROOT_KEYS = 32;

	// Where the table is in the data: the records are an Array of records, or a Dictionary of records (one row per
	// entry, its key in the column `Key`), at the root or under a key of the root.
	struct Shape {
		Variant records; // The Array or Dictionary itself (shared, not copied).
		String name; // The key of the root that holds it; empty for the root itself.
		int row_count = 0;
		bool keyed = false;
	};

private:
	Ref<Resource> resource;
	Label *summary_label = nullptr;
	EditorDataTableGrid *grid = nullptr;
	Label *hint_label = nullptr;
	bool update_queued = false;

	void _queue_update();
	void _update();
	void _update_size();

protected:
	void _notification(int p_what);

public:
	// Finds the table of the data of a file: an Array of records at the root, a Dictionary of records at the root, or
	// one of them under the only key (else under the first key that holds one, up to MAX_ROOT_KEYS keys). Checks the
	// type of every element, reads no values. False for anything else.
	static bool find_records(const Variant &p_data, Shape &r_shape);
	// The first rows of the table: at most PREVIEW_ROWS rows, with the columns and types of the first SCAN_ROWS rows. With
	// `p_json`, a float column of whole numbers is an int column (JSON has no ints, as the Data Table dock reads it).
	static Ref<DataTable> create_table(const Shape &p_shape, bool p_json);
	// "100,000 rows × 10 columns", with the key of the table in front when it is under one.
	static String get_summary_text(const Shape &p_shape, int p_column_count);
	// JSON and the text data formats (YAML, TOML) are previewed, not CSV, INI and XML.
	static bool can_preview(const Object *p_object);
	// The parsed data of a previewed resource, null if it does not parse.
	static Variant get_data(const Object *p_object);

	DataTablePreview(const Ref<Resource> &p_resource = Ref<Resource>());
};

// Adds the preview above the properties of a JSON or TextDataFormat resource whose data is a table. The other views of
// the file (summary, validation, tree) stay; the Data Table dock edits.
class DataTablePreviewInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(DataTablePreviewInspectorPlugin, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};
