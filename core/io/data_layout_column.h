/**************************************************************************/
/*  data_layout_column.h                                                  */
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

// One column of a DataLayout: a name, a value_type and an optional kind (#833). Names and types only; no default, no rules.
class DataLayoutColumn : public Resource {
	GDCLASS(DataLayoutColumn, Resource);

public:
	enum ColumnKind {
		KIND_NONE,
		KIND_ENUM,
		KIND_FLAGS,
		KIND_RESOURCE_PATH,
		KIND_NODE_PATH,
	};

private:
	StringName name;
	Variant::Type value_type = Variant::NIL;
	ColumnKind kind = KIND_NONE;
	PackedStringArray enum_names;
	StringName object_class;

protected:
	static void _bind_methods();

public:
	void set_name(const StringName &p_name);
	StringName get_name() const;
	// TYPE_MAX and values out of range are refused.
	void set_value_type(Variant::Type p_type);
	Variant::Type get_value_type() const;
	void set_kind(ColumnKind p_kind);
	ColumnKind get_kind() const;
	void set_enum_names(const PackedStringArray &p_names);
	PackedStringArray get_enum_names() const;
	void set_object_class(const StringName &p_class);
	StringName get_object_class() const;

	// The kind that counts: a pair of value_type and kind that is not valid acts as KIND_NONE, with a warning.
	ColumnKind get_effective_kind() const;
	// True when a column of the type can have the kind.
	static bool is_kind_of_type(ColumnKind p_kind, Variant::Type p_type);
	// name, value_type, hint, hint_string, class_name, usage: the stock inspector editors take it.
	Dictionary get_property_info() const;
	PropertyInfo to_property_info() const;
};

VARIANT_ENUM_CAST(DataLayoutColumn::ColumnKind);
