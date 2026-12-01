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

// Typed options of the text formats of ResourceTextSerializer (JSON, INI, CSV, XML, TOML).
// A Resource, so a set of options can be edited in the Inspector and saved as a preset (.tres).
// Formats registered by modules or extensions subclass it for their own options.
class SerializerOptions : public Resource {
	GDCLASS(SerializerOptions, Resource);

public:
	enum IniValueSyntax {
		INI_VALUE_SYNTAX_PLAIN, // Plain text that other tools can read (`name=Ann`, `size=1, 2`).
		INI_VALUE_SYNTAX_GODOT_VARIANT, // Godot Variant syntax like ConfigFile (`name="Ann"`, `size=Vector2(1, 2)`).
		INI_VALUE_SYNTAX_MAX,
	};

	// DataTable rows in XML: one child element per cell (`<Name>Sword</Name>`) or one attribute per cell.
	enum XmlCellMarkup {
		XML_CELL_MARKUP_ELEMENTS,
		XML_CELL_MARKUP_ATTRIBUTES,
		XML_CELL_MARKUP_MAX,
	};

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

private:
	String indent = "  ";
	bool enums_as_names = true;
	Ref<Resource> defaults;
	bool include_type_marker = true;
	bool sort_keys = false;
	bool full_precision_floats = false;
	String csv_delimiter = ",";
	bool csv_headers = true;
	IniValueSyntax ini_value_style = INI_VALUE_SYNTAX_GODOT_VARIANT;
	bool xml_declaration = true;
	// DataTable formats.
	bool infer_types = true;
	bool json_root_key = false;
	String ini_list_separator = ".";
	XmlCellMarkup xml_cell_style = XML_CELL_MARKUP_ELEMENTS;
	SqliteWriteMode sqlite_mode = SQLITE_WRITE_MODE_REPLACE;
	TableLayout binary_layout = TABLE_LAYOUT_ROWS;
	int64_t max_record_size = 16 * 1024 * 1024;
	int json_spacing = 0; // JSON::Spacing: separators of a one-line file. C++ only.

protected:
	static void _bind_methods();

public:
	void set_indent(const String &p_indent);
	String get_indent() const;
	// C++ only (not bound): a space after ":" and "," in one-line JSON, to keep the separators of a file (EditorDataFile).
	void set_json_spacing(int p_spacing) { json_spacing = p_spacing; }
	int get_json_spacing() const { return json_spacing; }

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

	void set_csv_delimiter(const String &p_delimiter);
	String get_csv_delimiter() const;

	void set_csv_headers(bool p_enable);
	bool is_csv_headers() const;

	void set_ini_value_style(IniValueSyntax p_style);
	IniValueSyntax get_ini_value_style() const;

	void set_xml_declaration(bool p_enable);
	bool is_xml_declaration() const;

	void set_infer_types(bool p_enable);
	bool is_infer_types() const;

	void set_json_root_key(bool p_enable);
	bool is_json_root_key() const;

	void set_ini_list_separator(const String &p_separator);
	String get_ini_list_separator() const;

	void set_xml_cell_style(XmlCellMarkup p_style);
	XmlCellMarkup get_xml_cell_style() const;

	void set_sqlite_mode(SqliteWriteMode p_mode);
	SqliteWriteMode get_sqlite_mode() const;

	void set_binary_layout(TableLayout p_layout);
	TableLayout get_binary_layout() const;

	void set_max_record_size(int64_t p_bytes);
	int64_t get_max_record_size() const;
};

VARIANT_ENUM_CAST(SerializerOptions::IniValueSyntax);
VARIANT_ENUM_CAST(SerializerOptions::XmlCellMarkup);
VARIANT_ENUM_CAST(SerializerOptions::SqliteWriteMode);
VARIANT_ENUM_CAST(SerializerOptions::TableLayout);
