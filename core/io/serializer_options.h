/**************************************************************************/
/*  serializer_options.h                                                  */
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
#include "core/variant/binder_common.h"

// How objects become data in the text formats of ResourceTextSerializer and in DataTable (JSON, INI, CSV, XML, YAML, TOML):
// enums, type marker, defaults, which properties, nested resources. How the text looks (indent, delimiter, ...) is set on the
// format resources (JSON, CSV, INI, XML, YAML); `format` gives such an instance to the readers, writers and DataTable.
// A Resource, so a set of options can be edited in the Inspector and saved as a preset (.tres).
// Formats registered by modules or extensions subclass it for their own options.
class SerializerOptions : public Resource {
	GDCLASS(SerializerOptions, Resource);

public:
	// DataTable.save() into an existing SQLite database: replace the table, or append the rows to it.
	enum SqliteWriteMode {
		SQLITE_WRITE_MODE_REPLACE,
		SQLITE_WRITE_MODE_APPEND,
		SQLITE_WRITE_MODE_MAX,
	};

	// The byte layout of DataTable.FORMAT_BINARY (.gdtable): a header, then the cells row by row or column by column; or
	// RAW, the cells only, read with a schema.
	enum TableLayout {
		TABLE_LAYOUT_ROWS,
		TABLE_LAYOUT_COLUMNS,
		TABLE_LAYOUT_RAW,
		TABLE_LAYOUT_MAX,
	};

	// What `property_filter` does with the properties it names.
	enum FilterMode {
		FILTER_INCLUDE_ONLY,
		FILTER_EXCLUDE,
		FILTER_MODE_MAX,
	};

	// How a nested resource (`data: ItemData`) is written. DEFAULT: an object for JSON, YAML, TOML and XML; one column per
	// field for CSV and INI.
	enum NestedMode {
		NESTED_DEFAULT,
		NESTED_OBJECT,
		NESTED_FLATTEN,
		NESTED_PATH,
		NESTED_MODE_MAX,
	};

private:
	bool enums_as_names = true;
	Ref<Resource> defaults;
	bool include_type_marker = true;
	bool sort_keys = false;
	bool full_precision_floats = false;
	bool infer_types = true;
	SqliteWriteMode sqlite_mode = SQLITE_WRITE_MODE_REPLACE;
	TableLayout binary_layout = TABLE_LAYOUT_ROWS;
	int64_t max_record_size = 16 * 1024 * 1024;
	PackedStringArray property_filter;
	FilterMode filter_mode = FILTER_INCLUDE_ONLY;
	NestedMode nested_mode = NESTED_DEFAULT;
	Ref<Resource> format;

protected:
	static void _bind_methods();

public:
	void set_enums_as_names(bool p_enable);
	bool is_enums_as_names() const;

	void set_defaults(const Ref<Resource> &p_defaults);
	Ref<Resource> get_defaults() const;

	void set_include_type_marker(bool p_enable);
	bool is_include_type_marker() const;

	void set_sort_keys(bool p_enable);
	bool is_sort_keys() const;

	void set_full_precision_floats(bool p_enable);
	bool is_full_precision_floats() const;

	void set_infer_types(bool p_enable);
	bool is_infer_types() const;

	void set_sqlite_mode(SqliteWriteMode p_mode);
	SqliteWriteMode get_sqlite_mode() const;

	void set_binary_layout(TableLayout p_layout);
	TableLayout get_binary_layout() const;

	void set_max_record_size(int64_t p_bytes);
	int64_t get_max_record_size() const;

	void set_property_filter(const PackedStringArray &p_filter);
	PackedStringArray get_property_filter() const;

	void set_filter_mode(FilterMode p_mode);
	FilterMode get_filter_mode() const;

	void set_nested_mode(NestedMode p_mode);
	NestedMode get_nested_mode() const;

	// An instance of JSON, CSV, INI, XML or YAML whose properties set the text (indent, delimiter, ...). Null = the project settings.
	void set_format(const Ref<Resource> &p_format);
	Ref<Resource> get_format() const;
};

VARIANT_ENUM_CAST(SerializerOptions::SqliteWriteMode);
VARIANT_ENUM_CAST(SerializerOptions::TableLayout);
VARIANT_ENUM_CAST(SerializerOptions::FilterMode);
VARIANT_ENUM_CAST(SerializerOptions::NestedMode);
