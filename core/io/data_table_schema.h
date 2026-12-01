/**************************************************************************/
/*  data_table_schema.h                                                   */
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

#include "core/io/data_table_column.h"
#include "core/io/data_table_validation.h"
#include "core/io/resource.h"
#include "core/io/serializer_options.h"
#include "core/variant/typed_array.h"

// Describes the fields of a data file independent of its format (CSV, INI, JSON, TOML, YAML, XML) and
// validates parsed data against them. validate() takes a Dictionary (fields by key), an Array of
// Dictionaries (records) or an Array of rows (cells by position, see validate_table()).
class DataTableSchema : public Resource {
	GDCLASS(DataTableSchema, Resource);

public:
	enum ExtraColumnPolicy {
		EXTRA_COLUMN_POLICY_REJECT,
		EXTRA_COLUMN_POLICY_ALLOW,
		EXTRA_COLUMN_POLICY_MATCH_TEMPLATE,
		EXTRA_COLUMN_POLICY_MAX,
	};

private:
	TypedArray<DataTableColumn> fields;
	ExtraColumnPolicy extra_columns = EXTRA_COLUMN_POLICY_REJECT;
	Ref<DataTableColumn> extra_column_template;
	PackedStringArray file_patterns;
	StringName key_column;

	const DataTableColumn *_get_field_ptr(int p_index) const;
	// Checks one value (empty, type, hint, nested schemas). Returns true and the typed value if it passes.
	static bool _check_value(const DataTableColumn *p_field, const StringName &p_name, const Variant &p_value, const String &p_parent_path, int p_row, int p_column, DataTableValidation *r_validation, Variant &r_typed);
	void _validate_dictionary(const Dictionary &p_data, const String &p_path, int p_row, DataTableValidation *r_validation) const;
	void _validate_records(const Array &p_records, const String &p_path, int p_row, DataTableValidation *r_validation) const;

protected:
	static void _bind_methods();

public:
	void set_columns(const TypedArray<DataTableColumn> &p_fields);
	TypedArray<DataTableColumn> get_columns() const { return fields; }
	void set_extra_columns(ExtraColumnPolicy p_extra_columns);
	ExtraColumnPolicy get_extra_columns() const { return extra_columns; }
	void set_extra_column_template(const Ref<DataTableColumn> &p_template);
	Ref<DataTableColumn> get_extra_column_template() const { return extra_column_template; }
	void set_file_patterns(const PackedStringArray &p_patterns);
	PackedStringArray get_file_patterns() const { return file_patterns; }
	void set_key_column(const StringName &p_column);
	StringName get_key_column() const { return key_column; }

	Ref<DataTableColumn> get_column(const StringName &p_name) const;
	int find_column(const StringName &p_name) const;
	void add_column(const Ref<DataTableColumn> &p_field);
	void remove_column(int p_index);

	Ref<DataTableValidation> validate(const Variant &p_data, const Ref<DataTableValidationOptions> &p_options = Ref<DataTableValidationOptions>()) const;
	// Rows of cells (Array of PackedStringArray, as in CSV). With a header, columns are matched to fields by
	// name; without one, column i is field i. Issues carry the row and column index.
	void validate_table(const Array &p_rows, const PackedStringArray &p_header, DataTableValidation *r_validation) const;
	// Field of a table column (by header name, or by position without a header), the extra field template
	// with EXTRA_COLUMN_POLICY_MATCH_TEMPLATE, or null.
	const DataTableColumn *get_column_field(const PackedStringArray &p_header, int p_column) const;
	Variant convert_value(const StringName &p_column_name, const String &p_text) const;

	static Ref<DataTableSchema> create_from_dictionary(const Dictionary &p_dictionary);
	// One optional field per property that ResourceTextSerializer writes (nested built-in resources and typed
	// arrays of resource classes get nested schemas); extra fields are allowed for the type marker.
	static Ref<DataTableSchema> create_from_resource(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	// One column per stored property of a class (a class name, a Script, or the element type of a typed Array),
	// without an instance: base classes first, each in declaration order.
	static Ref<DataTableSchema> create_from_class(const Variant &p_type);
};

VARIANT_ENUM_CAST(DataTableSchema::ExtraColumnPolicy);
