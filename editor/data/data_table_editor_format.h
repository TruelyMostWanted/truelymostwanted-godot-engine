/**************************************************************************/
/*  data_table_editor_format.h                                            */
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
#include "editor/data/editor_data_format.h"

// An EditorDataFormat for one file format of DataTable (JSON, CSV, INI, XML, YAML, TOML, Binary, SQLite) that has a codec in
// this build (#830). The editor registers one per codec until the format modules register their own; the docks and
// Serialize As see only EditorDataFormat. Name, endings, nesting and table names come from the codec.
class DataTableEditorFormat : public EditorDataFormat {
	GDCLASS(DataTableEditorFormat, EditorDataFormat);

	DataTable::Format table_format = DataTable::FORMAT_MAX;

public:
	String get_format_name() const override;
	PackedStringArray get_file_endings() const override;
	bool nests() const override;
	PackedStringArray list_tables(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;

	// Registers one format per codec of this build in EditorDataFormats; skips names that are taken.
	static void register_all();
	// File dialog filters of the registered formats that DataTable can save and load (a plugin format has no codec).
	static PackedStringArray get_table_file_filters();

	DataTableEditorFormat(DataTable::Format p_format = DataTable::FORMAT_MAX) :
			table_format(p_format) {}
};
