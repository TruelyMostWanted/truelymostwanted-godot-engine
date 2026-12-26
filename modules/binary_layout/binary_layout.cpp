/**************************************************************************/
/*  binary_layout.cpp                                                     */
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

#include "binary_layout.h"

#include "core/io/data_mapper.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"

static const char *kind_names[BinaryLayout::KIND_COUNT] = { "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float32", "float64", "bool", "text", "Vector2", "Vector3", "Color", "object" };

int BinaryLayout::get_kind_size(FieldKind p_kind) {
	switch (p_kind) {
		case FIELD_INT8:
		case FIELD_UINT8:
		case FIELD_BOOL:
		case FIELD_OBJECT:
			return 1;
		case FIELD_INT16:
		case FIELD_UINT16:
			return 2;
		case FIELD_INT32:
		case FIELD_UINT32:
		case FIELD_FLOAT32:
			return 4;
		case FIELD_INT64:
		case FIELD_UINT64:
		case FIELD_FLOAT64:
		case FIELD_VECTOR2:
			return 8;
		case FIELD_VECTOR3:
			return 12;
		case FIELD_COLOR:
			return 16;
		case FIELD_TEXT:
			break;
	}
	return 0;
}

String BinaryLayout::get_kind_name(FieldKind p_kind) {
	ERR_FAIL_INDEX_V(int(p_kind), KIND_COUNT, String());
	return kind_names[p_kind];
}

String BinaryLayout::normalize_name(const String &p_name) {
	return p_name.to_lower().replace("_", "");
}

void BinaryLayout::_update_offsets() {
	uint64_t offset = 0;
	for (Field &field : fields) {
		field.offset = offset > UINT32_MAX ? UINT32_MAX : uint32_t(offset);
		offset += field.size;
	}
	record_size = offset;
}

bool BinaryLayout::_has_name(const String &p_name, int p_skip) const {
	if (p_name.is_empty()) {
		return false;
	}
	const String wanted = normalize_name(p_name);
	for (uint32_t i = 0; i < fields.size(); i++) {
		if (int(i) != p_skip && normalize_name(String(fields[i].name)) == wanted) {
			return true;
		}
	}
	return false;
}

Error BinaryLayout::add_field(const StringName &p_name, FieldKind p_kind, int p_size) {
	ERR_FAIL_COND_V_MSG(p_name.is_empty(), ERR_INVALID_PARAMETER, "BinaryLayout.add_field(): the field needs a name.");
	ERR_FAIL_INDEX_V(int(p_kind), KIND_COUNT, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(_has_name(p_name, -1), ERR_DUPLICATE_SYMBOL, vformat("BinaryLayout.add_field(): the layout has a field \"%s\" already (names that differ only in case are the same).", p_name));
	Field field;
	field.name = p_name;
	field.kind = p_kind;
	if (p_kind == FIELD_TEXT) {
		const int size = p_size == 0 ? DEFAULT_TEXT_SIZE : p_size;
		ERR_FAIL_COND_V_MSG(size < 1 || size > MAX_TEXT_SIZE, ERR_PARAMETER_RANGE_ERROR, vformat("BinaryLayout.add_field(): the size of a text is 1 to %d bytes.", MAX_TEXT_SIZE));
		field.size = uint16_t(size);
	} else {
		field.size = uint16_t(get_kind_size(p_kind));
	}
	fields.push_back(field);
	_update_offsets();
	emit_changed();
	notify_property_list_changed();
	return OK;
}

void BinaryLayout::set_field_count(int p_count) {
	ERR_FAIL_COND(p_count < 0);
	const uint32_t count = uint32_t(p_count);
	if (count == fields.size()) {
		return;
	}
	const uint32_t old = fields.size();
	fields.resize(count);
	for (uint32_t i = old; i < count; i++) {
		fields[i].kind = FIELD_INT64;
		fields[i].size = 8;
	}
	_update_offsets();
	emit_changed();
	notify_property_list_changed();
}

int BinaryLayout::get_field_count() const {
	return int(fields.size());
}

StringName BinaryLayout::get_field_name(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), StringName());
	return fields[p_index].name;
}

BinaryLayout::FieldKind BinaryLayout::get_field_kind(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), FIELD_INT64);
	return FieldKind(fields[p_index].kind);
}

int BinaryLayout::get_field_size(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), 0);
	return fields[p_index].size;
}

int BinaryLayout::get_field_offset(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), 0);
	return int(fields[p_index].offset);
}

Error BinaryLayout::set_field_kind(int p_index, FieldKind p_kind) {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), ERR_PARAMETER_RANGE_ERROR);
	ERR_FAIL_INDEX_V(int(p_kind), KIND_COUNT, ERR_INVALID_PARAMETER);
	Field &field = fields[p_index];
	if (p_kind == FIELD_TEXT) {
		if (field.kind != FIELD_TEXT) {
			field.size = DEFAULT_TEXT_SIZE;
		}
	} else {
		field.size = uint16_t(get_kind_size(p_kind));
	}
	field.kind = p_kind;
	_update_offsets();
	emit_changed();
	notify_property_list_changed();
	return OK;
}

Error BinaryLayout::set_field_size(int p_index, int p_size) {
	ERR_FAIL_INDEX_V(p_index, int(fields.size()), ERR_PARAMETER_RANGE_ERROR);
	Field &field = fields[p_index];
	if (field.kind != FIELD_TEXT) {
		return OK; // Only a text has a size of its own.
	}
	ERR_FAIL_COND_V_MSG(p_size < 1 || p_size > MAX_TEXT_SIZE, ERR_PARAMETER_RANGE_ERROR, vformat("BinaryLayout.set_field_size(): the size of a text is 1 to %d bytes.", MAX_TEXT_SIZE));
	field.size = uint16_t(p_size);
	_update_offsets();
	emit_changed();
	return OK;
}

void BinaryLayout::remove_field(int p_index) {
	ERR_FAIL_INDEX(p_index, int(fields.size()));
	fields.remove_at(p_index);
	_update_offsets();
	emit_changed();
	notify_property_list_changed();
}

void BinaryLayout::clear() {
	fields.clear();
	_update_offsets();
	emit_changed();
	notify_property_list_changed();
}

int BinaryLayout::find_field(const String &p_name) const {
	for (uint32_t i = 0; i < fields.size(); i++) {
		if (String(fields[i].name) == p_name) {
			return int(i);
		}
	}
	const String wanted = normalize_name(p_name);
	for (uint32_t i = 0; i < fields.size(); i++) {
		if (normalize_name(String(fields[i].name)) == wanted) {
			return int(i);
		}
	}
	return -1;
}

Error BinaryLayout::set_text_size(const String &p_name, int p_bytes) {
	const int index = find_field(p_name);
	ERR_FAIL_COND_V_MSG(index < 0, ERR_DOES_NOT_EXIST, vformat("BinaryLayout.set_text_size(): the layout has no field \"%s\".", p_name));
	ERR_FAIL_COND_V_MSG(fields[index].kind != FIELD_TEXT, ERR_INVALID_PARAMETER, vformat("BinaryLayout.set_text_size(): the field \"%s\" is not a text.", p_name));
	return set_field_size(index, p_bytes);
}

int64_t BinaryLayout::get_record_size() const {
	return int64_t(record_size);
}

void BinaryLayout::set_order(StorageOrder p_order) {
	ERR_FAIL_COND_MSG(p_order != ORDER_RECORDS && p_order != ORDER_FIELDS, vformat("BinaryLayout.order: %d is no order.", int(p_order)));
	order = p_order;
	emit_changed();
	notify_property_list_changed(); // `records_per_block` is gray in record order.
}

BinaryLayout::StorageOrder BinaryLayout::get_order() const {
	return StorageOrder(order);
}

void BinaryLayout::set_records_per_block(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1 || p_count > MAX_RECORDS_PER_BLOCK, vformat("BinaryLayout.records_per_block: %d is not 1 to %d.", p_count, MAX_RECORDS_PER_BLOCK));
	records_per_block = p_count;
	emit_changed();
}

int BinaryLayout::get_records_per_block() const {
	return records_per_block;
}

void BinaryLayout::set_truncate(bool p_truncate) {
	truncate = p_truncate;
	emit_changed();
}

bool BinaryLayout::is_truncate() const {
	return truncate;
}

bool BinaryLayout::_reaches(const BinaryLayout *p_target, int p_depth) const {
	if (this == p_target) {
		return true;
	}
	if (p_depth > 64) {
		return true;
	}
	for (const Variant &key : inner_layouts.get_key_list()) {
		const Ref<BinaryLayout> inner = inner_layouts[key];
		if (inner.is_valid() && inner->_reaches(p_target, p_depth + 1)) {
			return true;
		}
	}
	return false;
}

void BinaryLayout::set_inner_layouts(const TypedDictionary<StringName, BinaryLayout> &p_layouts) {
	for (const Variant &key : p_layouts.get_key_list()) {
		const Ref<BinaryLayout> inner = p_layouts[key];
		ERR_FAIL_COND_MSG(inner.is_null(), vformat("BinaryLayout.inner_layouts: the layout of \"%s\" is null.", String(key)));
		ERR_FAIL_COND_MSG(inner->_reaches(this, 0), vformat("BinaryLayout.inner_layouts: the layout of \"%s\" holds this layout (a layout cannot hold itself).", String(key)));
	}
	inner_layouts = p_layouts;
	emit_changed();
}

TypedDictionary<StringName, BinaryLayout> BinaryLayout::get_inner_layouts() const {
	return inner_layouts;
}

Ref<BinaryLayout> BinaryLayout::find_inner_layout(const String &p_rest, int p_depth) const {
	if (p_depth > 64) {
		return Ref<BinaryLayout>();
	}
	const String wanted = normalize_name(p_rest);
	for (const Variant &key : inner_layouts.get_key_list()) {
		const Ref<BinaryLayout> inner = inner_layouts[key];
		if (inner.is_null()) {
			continue;
		}
		const String normal = normalize_name(String(key));
		if (normal == wanted) {
			return inner;
		}
		if (wanted.begins_with(normal + ".")) {
			// The key may hold dots (`reward.items`): cut as many parts off the rest as the key has.
			int dots = 0;
			for (int i = 0; i < String(key).length(); i++) {
				dots += String(key)[i] == '.' ? 1 : 0;
			}
			const String rest = String(".").join(p_rest.split(".").slice(dots + 1));
			const Ref<BinaryLayout> found = inner->find_inner_layout(rest, p_depth + 1);
			if (found.is_valid()) {
				return found;
			}
		}
	}
	return Ref<BinaryLayout>();
}

Ref<BinaryLayout> BinaryLayout::duplicate_for_request() const {
	Ref<BinaryLayout> copy;
	copy.instantiate();
	copy->fields = fields;
	copy->record_size = record_size;
	copy->truncate = truncate;
	copy->order = order;
	copy->records_per_block = records_per_block;
	for (const Variant &key : inner_layouts.get_key_list()) {
		const Ref<BinaryLayout> inner = inner_layouts[key];
		if (inner.is_valid()) {
			copy->inner_layouts[key] = inner->duplicate_for_request();
		}
	}
	return copy;
}

// ---- Inspector: the fields as a property array `field_<i>/name`, `/kind`, `/size` ----

static bool _parse_field_property(const String &p_name, int &r_index, String &r_what) {
	if (!p_name.begins_with("field_")) {
		return false;
	}
	const int slash = p_name.find_char('/');
	if (slash < 7) {
		return false;
	}
	const String number = p_name.substr(6, slash - 6);
	if (!number.is_valid_int()) {
		return false;
	}
	r_index = number.to_int();
	r_what = p_name.substr(slash + 1);
	return true;
}

bool BinaryLayout::_set(const StringName &p_name, const Variant &p_value) {
	int index = 0;
	String what;
	if (!_parse_field_property(p_name, index, what) || index < 0 || index >= int(fields.size())) {
		return false;
	}
	Field &field = fields[index];
	if (what == "name") {
		const String new_name = p_value;
		if (_has_name(new_name, index)) {
			ERR_PRINT(vformat("BinaryLayout: the layout has a field \"%s\" already.", new_name));
			return false;
		}
		field.name = new_name;
	} else if (what == "kind") {
		const int kind = p_value;
		ERR_FAIL_INDEX_V(kind, KIND_COUNT, false);
		if (kind == FIELD_TEXT) {
			field.size = field.kind == FIELD_TEXT ? field.size : uint16_t(DEFAULT_TEXT_SIZE);
		} else {
			field.size = uint16_t(get_kind_size(FieldKind(kind)));
		}
		field.kind = uint8_t(kind);
	} else if (what == "size") {
		if (field.kind == FIELD_TEXT) {
			const int size = p_value;
			field.size = uint16_t(CLAMP(size, 1, MAX_TEXT_SIZE));
		}
	} else {
		return false;
	}
	_update_offsets();
	emit_changed();
	return true;
}

bool BinaryLayout::_get(const StringName &p_name, Variant &r_ret) const {
	int index = 0;
	String what;
	if (!_parse_field_property(p_name, index, what) || index < 0 || index >= int(fields.size())) {
		return false;
	}
	const Field &field = fields[index];
	if (what == "name") {
		r_ret = field.name;
	} else if (what == "kind") {
		r_ret = int(field.kind);
	} else if (what == "size") {
		r_ret = int(field.size);
	} else {
		return false;
	}
	return true;
}

void BinaryLayout::_get_property_list(List<PropertyInfo> *p_list) const {
	for (uint32_t i = 0; i < fields.size(); i++) {
		p_list->push_back(PropertyInfo(Variant::STRING_NAME, vformat("field_%d/name", i)));
		p_list->push_back(PropertyInfo(Variant::INT, vformat("field_%d/kind", i), PROPERTY_HINT_ENUM, "Int8,Int16,Int32,Int64,UInt8,UInt16,UInt32,UInt64,Float32,Float64,Bool,Text,Vector2,Vector3,Color,Object"));
		p_list->push_back(PropertyInfo(Variant::INT, vformat("field_%d/size", i), PROPERTY_HINT_RANGE, vformat("1,%d,1,suffix:B", MAX_TEXT_SIZE), fields[i].kind == FIELD_TEXT ? PROPERTY_USAGE_DEFAULT : PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_READ_ONLY));
	}
}

void BinaryLayout::_validate_property(PropertyInfo &p_property) const {
	if (order == ORDER_RECORDS && p_property.name == "records_per_block") {
		p_property.usage |= PROPERTY_USAGE_READ_ONLY; // Gray, but still saved.
	}
}

// ---- Creation from a class or a DataLayout ----

namespace {
struct FieldSpec {
	String name;
	BinaryLayout::FieldKind kind = BinaryLayout::FIELD_INT64;
};

struct Built {
	Vector<FieldSpec> specs;
	Dictionary inner;
	PackedStringArray dropped; // Variables of type Nil: no value to hold (the `script` of records without a script).
};
} //namespace

static Ref<DataLayout> _class_layout(const String &p_class, Vector<String> &r_stack, String &r_message) {
	if (r_stack.has(p_class) || r_stack.size() > 16) {
		r_message = vformat("The class \"%s\" holds itself through its objects or lists; a layout cannot describe a cycle.", p_class);
		return Ref<DataLayout>();
	}
	// DataLayout prints its own error for a class it cannot read; the stack keeps a cycle out first.
	return DataLayout::create_from_class(p_class);
}

static Error _kind_of_column(const Ref<DataLayoutColumn> &p_column, const String &p_path, BinaryLayout::FieldKind &r_kind, bool &r_object, bool &r_list, String &r_message) {
	r_object = false;
	r_list = false;
	const DataLayoutColumn::ColumnKind kind = p_column->get_effective_kind();
	if (kind == DataLayoutColumn::KIND_RESOURCE_PATH || kind == DataLayoutColumn::KIND_NODE_PATH) {
		r_kind = BinaryLayout::FIELD_TEXT;
		return OK;
	}
	switch (p_column->get_value_type()) {
		case Variant::BOOL:
			r_kind = BinaryLayout::FIELD_BOOL;
			return OK;
		case Variant::INT:
			r_kind = BinaryLayout::FIELD_INT64; // Also an enum or flags: the number.
			return OK;
		case Variant::FLOAT:
			r_kind = BinaryLayout::FIELD_FLOAT64;
			return OK;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
		case Variant::TIME_SPAN: // Its fixed text, also of a date.
		case Variant::DATE_TIME:
			r_kind = BinaryLayout::FIELD_TEXT;
			return OK;
		case Variant::VECTOR2:
			r_kind = BinaryLayout::FIELD_VECTOR2;
			return OK;
		case Variant::VECTOR3:
			r_kind = BinaryLayout::FIELD_VECTOR3;
			return OK;
		case Variant::COLOR:
			r_kind = BinaryLayout::FIELD_COLOR;
			return OK;
		case Variant::OBJECT:
			if (p_column->get_object_class() == StringName()) {
				r_message = vformat("The variable \"%s\" is an object of no known class; a binary layout needs the class (use selection or a converter).", p_path);
				return ERR_INVALID_PARAMETER;
			}
			r_kind = BinaryLayout::FIELD_OBJECT;
			r_object = true;
			return OK;
		case Variant::ARRAY:
			if (p_column->get_object_class() == StringName()) {
				r_message = vformat("The variable \"%s\" is a list of no known element type; type the Array (use selection or a converter).", p_path);
				return ERR_INVALID_PARAMETER;
			}
			r_kind = BinaryLayout::FIELD_OBJECT;
			r_list = true;
			return OK;
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY:
			r_kind = BinaryLayout::FIELD_TEXT; // A list of simple values is one text.
			return OK;
		default:
			break;
	}
	r_message = vformat("The variable \"%s\" has the type %s, which no field kind holds (use selection or a converter).", p_path, Variant::get_type_name(p_column->get_value_type()));
	return ERR_INVALID_PARAMETER;
}

// The fields of a DataLayout into `r_built`: one object inside is a presence field and its fields with dotted names, a list
// of objects is an inner layout under the variable name.
static Error _collect(const Ref<DataLayout> &p_layout, const String &p_prefix, Vector<String> &r_stack, Built &r_built, String &r_message) {
	const TypedArray<DataLayoutColumn> columns = p_layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		const String path = p_prefix + String(column->get_name());
		if (column->get_value_type() == Variant::NIL) {
			r_built.dropped.push_back(path);
			continue;
		}
		BinaryLayout::FieldKind kind = BinaryLayout::FIELD_INT64;
		bool is_object = false;
		bool is_list = false;
		Error err = _kind_of_column(column, path, kind, is_object, is_list, r_message);
		if (err != OK) {
			return err;
		}
		if (is_list) {
			const String class_name = String(column->get_object_class());
			const Ref<DataLayout> element = _class_layout(class_name, r_stack, r_message);
			if (element.is_null()) {
				if (r_message.is_empty()) {
					r_message = vformat("The class \"%s\" of the list \"%s\" has no layout.", class_name, path);
				}
				return r_message.contains("cycle") ? ERR_CYCLIC_LINK : ERR_INVALID_PARAMETER;
			}
			Vector<String> stack = r_stack;
			stack.push_back(class_name);
			Ref<BinaryLayout> inner;
			err = BinaryLayout::build_level(element, true, stack, inner, r_message);
			if (err != OK) {
				return err;
			}
			r_built.inner[StringName(path)] = inner;
			continue;
		}
		FieldSpec spec;
		spec.name = path;
		spec.kind = kind;
		r_built.specs.push_back(spec);
		if (is_object) {
			const String class_name = String(column->get_object_class());
			const Ref<DataLayout> element = _class_layout(class_name, r_stack, r_message);
			if (element.is_null()) {
				if (r_message.is_empty()) {
					r_message = vformat("The class \"%s\" of the variable \"%s\" has no layout.", class_name, path);
				}
				return r_message.contains("cycle") ? ERR_CYCLIC_LINK : ERR_INVALID_PARAMETER;
			}
			Vector<String> stack = r_stack;
			stack.push_back(class_name);
			err = _collect(element, path + ".", stack, r_built, r_message);
			if (err != OK) {
				return err;
			}
		}
	}
	return OK;
}

Error BinaryLayout::build_level(const Ref<DataLayout> &p_layout, bool p_linked, Vector<String> &r_stack, Ref<BinaryLayout> &r_out, String &r_message) {
	Built built;
	Error err = _collect(p_layout, String(), r_stack, built, r_message);
	if (err != OK) {
		return err;
	}
	if (!built.dropped.is_empty()) {
		WARN_PRINT(vformat("BinaryLayout: left out the variables of type Nil, no field kind holds them: \"%s\".", String("\", \"").join(built.dropped)));
	}
	Ref<BinaryLayout> layout;
	layout.instantiate();
	Vector<FieldSpec> specs;
	// The generated columns of the flat tables (DataMapper.values_to_tables): `index` of a row that owns lists, `parent`.
	if (!built.inner.is_empty()) {
		FieldSpec index;
		index.name = "index";
		specs.push_back(index);
	}
	if (p_linked) {
		FieldSpec parent;
		parent.name = "parent";
		specs.push_back(parent);
	}
	specs.append_array(built.specs);
	for (const FieldSpec &spec : specs) {
		if (layout->find_field(spec.name) >= 0) {
			r_message = vformat("The name \"%s\" is used twice (names that differ only in case are the same; \"index\" and \"parent\" are generated for lists).", spec.name);
			return ERR_DUPLICATE_SYMBOL;
		}
		layout->add_field(spec.name, spec.kind, spec.kind == FIELD_TEXT ? DEFAULT_TEXT_SIZE : 0);
	}
	for (const Variant &key : built.inner.get_key_list()) {
		layout->inner_layouts[key] = built.inner[key];
	}
	r_out = layout;
	return OK;
}

Ref<BinaryLayout> BinaryLayout::build_from_data_layout(const Ref<DataLayout> &p_layout, String &r_message) {
	Ref<BinaryLayout> layout;
	if (p_layout.is_null()) {
		r_message = "The DataLayout is null.";
		return layout;
	}
	Vector<String> stack;
	const Error err = build_level(p_layout, false, stack, layout, r_message);
	return err == OK ? layout : Ref<BinaryLayout>();
}

Ref<BinaryLayout> BinaryLayout::create_from_data_layout(const Ref<DataLayout> &p_layout) {
	String message;
	const Ref<BinaryLayout> layout = build_from_data_layout(p_layout, message);
	if (layout.is_null()) {
		ERR_PRINT(vformat("BinaryLayout.create_from_data_layout(): %s", message));
	}
	return layout;
}

Ref<BinaryLayout> BinaryLayout::create_from_class(const Variant &p_type, const Ref<DataMapperOptions> &p_options) {
	Ref<DataLayout> source;
	switch (p_type.get_type()) {
		case Variant::ARRAY:
			source = DataLayout::create_from_array(p_type, p_options);
			break;
		case Variant::DICTIONARY: {
			const Dictionary dictionary = p_type;
			ERR_FAIL_COND_V_MSG(dictionary.get_typed_value_builtin() != Variant::OBJECT, Ref<BinaryLayout>(), "BinaryLayout.create_from_class(): a Dictionary type needs objects as its values.");
			const Variant script = dictionary.get_typed_value_script();
			source = DataLayout::create_from_class(script.get_type() == Variant::OBJECT ? script : Variant(String(dictionary.get_typed_value_class_name())), p_options);
		} break;
		default:
			source = DataLayout::create_from_class(p_type, p_options);
			break;
	}
	if (source.is_null()) {
		return Ref<BinaryLayout>(); // DataLayout printed the reason.
	}
	return create_from_data_layout(source);
}

void BinaryLayout::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_field", "name", "kind", "size"), &BinaryLayout::add_field, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("set_field_count", "count"), &BinaryLayout::set_field_count);
	ClassDB::bind_method(D_METHOD("get_field_count"), &BinaryLayout::get_field_count);
	ClassDB::bind_method(D_METHOD("get_field_name", "index"), &BinaryLayout::get_field_name);
	ClassDB::bind_method(D_METHOD("get_field_kind", "index"), &BinaryLayout::get_field_kind);
	ClassDB::bind_method(D_METHOD("get_field_size", "index"), &BinaryLayout::get_field_size);
	ClassDB::bind_method(D_METHOD("get_field_offset", "index"), &BinaryLayout::get_field_offset);
	ClassDB::bind_method(D_METHOD("set_field_kind", "index", "kind"), &BinaryLayout::set_field_kind);
	ClassDB::bind_method(D_METHOD("set_field_size", "index", "size"), &BinaryLayout::set_field_size);
	ClassDB::bind_method(D_METHOD("remove_field", "index"), &BinaryLayout::remove_field);
	ClassDB::bind_method(D_METHOD("clear"), &BinaryLayout::clear);
	ClassDB::bind_method(D_METHOD("find_field", "name"), &BinaryLayout::find_field);
	ClassDB::bind_method(D_METHOD("set_text_size", "name", "bytes"), &BinaryLayout::set_text_size);
	ClassDB::bind_method(D_METHOD("get_record_size"), &BinaryLayout::get_record_size);
	ClassDB::bind_method(D_METHOD("set_order", "order"), &BinaryLayout::set_order);
	ClassDB::bind_method(D_METHOD("get_order"), &BinaryLayout::get_order);
	ClassDB::bind_method(D_METHOD("set_records_per_block", "count"), &BinaryLayout::set_records_per_block);
	ClassDB::bind_method(D_METHOD("get_records_per_block"), &BinaryLayout::get_records_per_block);
	ClassDB::bind_method(D_METHOD("set_truncate", "truncate"), &BinaryLayout::set_truncate);
	ClassDB::bind_method(D_METHOD("is_truncate"), &BinaryLayout::is_truncate);
	ClassDB::bind_method(D_METHOD("set_inner_layouts", "inner_layouts"), &BinaryLayout::set_inner_layouts);
	ClassDB::bind_method(D_METHOD("get_inner_layouts"), &BinaryLayout::get_inner_layouts);
	ClassDB::bind_static_method("BinaryLayout", D_METHOD("create_from_class", "type", "options"), &BinaryLayout::create_from_class, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_static_method("BinaryLayout", D_METHOD("create_from_data_layout", "layout"), &BinaryLayout::create_from_data_layout);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "order", PROPERTY_HINT_ENUM, "Records,Fields"), "set_order", "get_order");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "records_per_block", PROPERTY_HINT_RANGE, vformat("1,%d,1", MAX_RECORDS_PER_BLOCK)), "set_records_per_block", "get_records_per_block");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "truncate"), "set_truncate", "is_truncate");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "inner_layouts", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;BinaryLayout"), "set_inner_layouts", "get_inner_layouts");
	ADD_ARRAY_COUNT("Fields", "field_count", "set_field_count", "get_field_count", "field_");

	BIND_ENUM_CONSTANT(FIELD_INT8);
	BIND_ENUM_CONSTANT(FIELD_INT16);
	BIND_ENUM_CONSTANT(FIELD_INT32);
	BIND_ENUM_CONSTANT(FIELD_INT64);
	BIND_ENUM_CONSTANT(FIELD_UINT8);
	BIND_ENUM_CONSTANT(FIELD_UINT16);
	BIND_ENUM_CONSTANT(FIELD_UINT32);
	BIND_ENUM_CONSTANT(FIELD_UINT64);
	BIND_ENUM_CONSTANT(FIELD_FLOAT32);
	BIND_ENUM_CONSTANT(FIELD_FLOAT64);
	BIND_ENUM_CONSTANT(FIELD_BOOL);
	BIND_ENUM_CONSTANT(FIELD_TEXT);
	BIND_ENUM_CONSTANT(FIELD_VECTOR2);
	BIND_ENUM_CONSTANT(FIELD_VECTOR3);
	BIND_ENUM_CONSTANT(FIELD_COLOR);
	BIND_ENUM_CONSTANT(FIELD_OBJECT);
	BIND_ENUM_CONSTANT(ORDER_RECORDS);
	BIND_ENUM_CONSTANT(ORDER_FIELDS);
	BIND_CONSTANT(DEFAULT_TEXT_SIZE);
}

BinaryLayout::BinaryLayout() {
	inner_layouts.set_typed(Variant::STRING_NAME, StringName(), Variant(), Variant::OBJECT, get_class_static(), Variant());
}
