/**************************************************************************/
/*  binary_layout.h                                                       */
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

#include "core/io/data_layout.h"
#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_dictionary.h"

// The bytes of one record of a binary layout file (#859, model #858): an ordered list of fields with name, kind and size.
// The file holds only the records; this resource is the second file or is built in code. Little-endian always, fixed record size.
class BinaryLayout : public Resource {
	GDCLASS(BinaryLayout, Resource);

public:
	// The numbers are fixed from 0.3.3 and only appended; a saved layout stores them as numbers.
	enum FieldKind {
		FIELD_INT8,
		FIELD_INT16,
		FIELD_INT32,
		FIELD_INT64,
		FIELD_UINT8,
		FIELD_UINT16,
		FIELD_UINT32,
		FIELD_UINT64,
		FIELD_FLOAT32,
		FIELD_FLOAT64,
		FIELD_BOOL,
		FIELD_TEXT,
		FIELD_VECTOR2,
		FIELD_VECTOR3,
		FIELD_COLOR,
		FIELD_OBJECT,
	};

	// The order of the values in the file (#2216). Saved as a number like the kinds.
	enum StorageOrder {
		ORDER_RECORDS,
		ORDER_FIELDS,
	};

	struct Field {
		StringName name;
		uint32_t offset = 0; // Cached: the sum of the sizes before it.
		uint16_t size = 0;
		uint8_t kind = FIELD_INT64;
	};

	static constexpr int KIND_COUNT = 16;
	static constexpr int DEFAULT_TEXT_SIZE = 32;
	static constexpr int MAX_TEXT_SIZE = 65535;
	static constexpr int64_t MAX_RECORD_SIZE = 16 * 1024 * 1024;
	static constexpr int DEFAULT_RECORDS_PER_BLOCK = 4096;
	static constexpr int MAX_RECORDS_PER_BLOCK = 1048576;
	static constexpr int64_t MAX_BLOCK_SIZE = 64 * 1024 * 1024;

private:
	LocalVector<Field> fields;
	uint64_t record_size = 0;
	bool truncate = false;
	uint8_t order = ORDER_RECORDS;
	int32_t records_per_block = DEFAULT_RECORDS_PER_BLOCK;
	Dictionary inner_layouts;

	void _update_offsets();
	bool _has_name(const String &p_name, int p_skip) const;
	bool _reaches(const BinaryLayout *p_target, int p_depth) const;

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	void _validate_property(PropertyInfo &p_property) const;

public:
	// The size of a kind in bytes; 0 for FIELD_TEXT, which takes its size from the field.
	static int get_kind_size(FieldKind p_kind);
	static String get_kind_name(FieldKind p_kind);
	// A name as the layouts compare it: lower case, without `_` (`maxHp`, `max_hp` and `MaxHp` are one name).
	static String normalize_name(const String &p_name);

	Error add_field(const StringName &p_name, FieldKind p_kind, int p_size = 0);
	// The inspector grows or shrinks the list: new fields have no name and are int64.
	void set_field_count(int p_count);
	int get_field_count() const;
	StringName get_field_name(int p_index) const;
	FieldKind get_field_kind(int p_index) const;
	int get_field_size(int p_index) const;
	int get_field_offset(int p_index) const;
	Error set_field_kind(int p_index, FieldKind p_kind);
	Error set_field_size(int p_index, int p_size);
	void remove_field(int p_index);
	void clear();
	int find_field(const String &p_name) const;
	Error set_text_size(const String &p_name, int p_bytes);
	int64_t get_record_size() const;
	// C++: the fields, in order.
	const LocalVector<Field> &get_fields() const { return fields; }

	void set_order(StorageOrder p_order);
	StorageOrder get_order() const;
	void set_records_per_block(int p_count);
	int get_records_per_block() const;
	void set_truncate(bool p_truncate);
	bool is_truncate() const;
	void set_inner_layouts(const TypedDictionary<StringName, BinaryLayout> &p_layouts);
	TypedDictionary<StringName, BinaryLayout> get_inner_layouts() const;
	// The layout of the inner table `p_rest` of a list (`effects`, or `effects.sub` for a list inside it); null if none.
	Ref<BinaryLayout> find_inner_layout(const String &p_rest, int p_depth = 0) const;

	static Ref<BinaryLayout> create_from_class(const Variant &p_type, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>());
	static Ref<BinaryLayout> create_from_data_layout(const Ref<DataLayout> &p_layout);
	// C++: the same with the reason in `r_message` instead of a printed error.
	static Ref<BinaryLayout> build_from_data_layout(const Ref<DataLayout> &p_layout, String &r_message);
	// C++: one level of the layout (a table); `r_stack` holds the classes being built, against a cycle. `p_linked`: a table of a list.
	static Error build_level(const Ref<DataLayout> &p_layout, bool p_linked, Vector<String> &r_stack, Ref<BinaryLayout> &r_out, String &r_message);

	// A copy that shares nothing with this layout (for a request that runs on another thread).
	Ref<BinaryLayout> duplicate_for_request() const;

	BinaryLayout();
};

VARIANT_ENUM_CAST(BinaryLayout::FieldKind);
VARIANT_ENUM_CAST(BinaryLayout::StorageOrder);
