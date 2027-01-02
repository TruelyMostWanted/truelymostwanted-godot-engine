/**************************************************************************/
/*  data_table_array.cpp                                                  */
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

// DataTable and arrays (#497): a typed array of resources is a table with one column per stored property, an
// Array[Dictionary] is a list of records.

#include "core/io/data_table_array.h"

#include "core/io/data_mapper.h"
#include "core/io/data_mapper_options.h"
#include "core/io/data_table.h"
#include "core/io/property_selection.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_tree_mapper.h"
#include "core/object/class_db.h"
#include "core/object/method_bind.h"
#include "core/object/ref_counted.h"
#include "core/object/script_language.h"
#include "core/object/second_property_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

namespace {

struct ArrayKind {
	bool records = true;
	StringName native;
	Ref<Script> script;
	StringName class_name;
};

bool _array_get_kind(const Array &p_array, ArrayKind &r_kind) {
	const uint32_t builtin = p_array.get_typed_builtin();
	if (builtin == Variant::NIL || builtin == Variant::DICTIONARY) {
		return true;
	}
	if (builtin != Variant::OBJECT) {
		return false;
	}
	r_kind.records = false;
	r_kind.native = p_array.get_typed_class_name();
	r_kind.script = p_array.get_typed_script();
	r_kind.class_name = r_kind.native;
	if (r_kind.script.is_valid()) {
		r_kind.native = r_kind.script->get_instance_base_type();
		if (r_kind.script->get_global_name() != StringName()) {
			r_kind.class_name = r_kind.script->get_global_name();
		}
	}
	return true;
}

Ref<RefCounted> _array_instantiate(const ArrayKind &p_kind, String &r_error) {
	if (p_kind.script.is_valid() && p_kind.script->is_abstract()) {
		r_error = vformat("The script '%s' is abstract.", p_kind.script->get_path());
		return Ref<RefCounted>();
	}
	if (!ClassDB::class_exists(p_kind.native) || !ClassDB::is_parent_class(p_kind.native, RefCounted::get_class_static()) || !ClassDB::can_instantiate(p_kind.native)) {
		r_error = vformat("The elements must be of an instantiable RefCounted class, '%s' is not.", p_kind.native);
		return Ref<RefCounted>();
	}
	Ref<RefCounted> element(Object::cast_to<RefCounted>(ClassDB::instantiate(p_kind.native)));
	if (element.is_null()) {
		r_error = vformat("Cannot create an instance of '%s'.", p_kind.native);
		return Ref<RefCounted>();
	}
	if (p_kind.script.is_valid()) {
		element->set_script(p_kind.script);
	}
	return element;
}

constexpr int ARRAY_NESTING_MAX = 8; // A resource that holds itself is cut here.

// What a conversion found: a cut of too deep nesting (warned once), a cell that could not be turned back.
struct ArrayConvertState {
	bool depth_warned = false;
	bool failed = false;
};

// The stored properties of an object that a file may hold: not the script, the metadata or the internals of Resource.
bool _array_is_data_property(const PropertyInfo &p_info) {
	return (p_info.usage & PROPERTY_USAGE_STORAGE) && !(p_info.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP | PROPERTY_USAGE_INTERNAL)) && p_info.name != StringName("script") && !String(p_info.name).begins_with("metadata/") && !ClassDB::has_property(Resource::get_class_static(), p_info.name);
}

// The class of a resource as a file names it: the global script class, else the native class.
String _array_type_name(const Resource *p_resource) {
	const Ref<Script> script = p_resource->get_script();
	if (script.is_valid() && script->get_global_name() != StringName()) {
		return script->get_global_name();
	}
	return p_resource->get_class();
}

// A value as a file holds it: a resource in a file is its path, a built-in resource (sub-resource, no path) is a
// Dictionary of its stored properties and its class under `$type`; arrays and dictionaries are converted inside.
Variant _array_to_cell_value(const Variant &p_value, ArrayConvertState &r_state, int p_depth = 0) {
	if (p_depth >= ARRAY_NESTING_MAX && (p_value.get_type() == Variant::OBJECT || p_value.get_type() == Variant::ARRAY || p_value.get_type() == Variant::DICTIONARY)) {
		if (!r_state.depth_warned) {
			r_state.depth_warned = true;
			WARN_PRINT(vformat("Nested values are written up to %d levels deep (a value that holds itself?); the deeper ones are left out.", ARRAY_NESTING_MAX));
		}
		return Variant();
	}
	switch (p_value.get_type()) {
		case Variant::OBJECT: {
			const Ref<Resource> resource = p_value;
			if (resource.is_null()) {
				return Variant();
			}
			if (!resource->is_built_in()) {
				return resource->get_path();
			}
			Dictionary record;
			record[ResourceTreeMapper::KEY_TYPE] = _array_type_name(resource.ptr());
			List<PropertyInfo> properties;
			resource->get_property_list(&properties);
			for (const PropertyInfo &info : properties) {
				if (!_array_is_data_property(info)) {
					continue;
				}
				const Variant value = _array_to_cell_value(resource->get(info.name), r_state, p_depth + 1);
				// A null resource is written, so that it does not come back as the default.
				if (value.get_type() != Variant::NIL || info.type == Variant::OBJECT) {
					record[String(info.name)] = value;
				}
			}
			return record;
		}
		case Variant::ARRAY: {
			Array converted;
			for (const Variant &element : p_value.operator Array()) {
				converted.push_back(_array_to_cell_value(element, r_state, p_depth + 1));
			}
			return converted;
		}
		case Variant::DICTIONARY: {
			Dictionary converted;
			for (const KeyValue<Variant, Variant> &entry : p_value.operator Dictionary()) {
				converted[entry.key] = _array_to_cell_value(entry.value, r_state, p_depth + 1);
			}
			return converted;
		}
		default:
			return p_value;
	}
}

// The class `p_class` (a global script class or a native class) as an element kind; false if there is none.
bool _array_class_to_kind(const String &p_class, ArrayKind &r_kind) {
	r_kind = ArrayKind();
	r_kind.records = false;
	r_kind.native = p_class;
	r_kind.class_name = p_class;
	if (ScriptServer::is_global_class(p_class)) {
		r_kind.script = ResourceLoader::load(ScriptServer::get_global_class_path(p_class), "Script");
		if (r_kind.script.is_null()) {
			return false;
		}
		r_kind.native = r_kind.script->get_instance_base_type();
	}
	return true;
}

// True if `p_kind` is `p_base` or a class derived from it.
bool _array_kind_derives(const ArrayKind &p_kind, const ArrayKind &p_base) {
	if (p_base.script.is_valid()) {
		return p_kind.script.is_valid() && (p_kind.script == p_base.script || p_kind.script->inherits_script(p_base.script));
	}
	return ClassDB::is_parent_class(p_kind.native, p_base.native);
}

// True if the object is of the element class of a typed array.
bool _array_object_matches(const Object *p_object, const ArrayKind &p_kind) {
	if (p_object == nullptr || !ClassDB::is_parent_class(p_object->get_class_name(), p_kind.native)) {
		return false;
	}
	if (p_kind.script.is_valid()) {
		const Ref<Script> script = p_object->get_script();
		return script.is_valid() && (script == p_kind.script || script->inherits_script(p_kind.script));
	}
	return true;
}

// The resource in a file at `p_path` for a property declared as `p_declared` (empty: any resource). Loaded with the
// native class as type hint; null and `r_state.failed` if it does not load or is not of the declared class.
Ref<Resource> _array_load_declared(const String &p_path, const String &p_declared, ArrayConvertState &r_state) {
	ArrayKind kind;
	const bool typed = !p_declared.is_empty() && _array_class_to_kind(p_declared, kind);
	const Ref<Resource> loaded = ResourceLoader::load(p_path, typed ? String(kind.native) : String());
	if (loaded.is_null() || (typed && !_array_object_matches(loaded.ptr(), kind))) {
		r_state.failed = true;
		return Ref<Resource>();
	}
	return loaded;
}

Variant _array_from_cell_value(const Variant &p_value, const PropertyInfo &p_info, const Variant &p_current, ArrayConvertState &r_state, int p_depth = 0);
Variant _array_restore(const Variant &p_value, ArrayConvertState &r_state, int p_depth);

// A built-in resource from its record: the class of `$type`, which must be `p_declared` or derived from it, else
// `p_declared` (empty: any class named by `$type`).
Ref<RefCounted> _array_make_resource(const Dictionary &p_record, const String &p_declared, ArrayConvertState &r_state, int p_depth) {
	String type = p_declared;
	const Variant *marker = p_record.getptr(ResourceTreeMapper::KEY_TYPE);
	if (marker != nullptr && (marker->get_type() == Variant::STRING || marker->get_type() == Variant::STRING_NAME) && !String(*marker).is_empty()) {
		type = *marker;
	}
	ArrayKind kind;
	ArrayKind declared;
	if (type.is_empty() || !_array_class_to_kind(type, kind) || (!p_declared.is_empty() && (!_array_class_to_kind(p_declared, declared) || !_array_kind_derives(kind, declared)))) {
		r_state.failed = true;
		return Ref<RefCounted>();
	}
	String error;
	Ref<RefCounted> element = _array_instantiate(kind, error);
	if (element.is_null() || p_depth >= ARRAY_NESTING_MAX) {
		r_state.failed = r_state.failed || element.is_null();
		return element;
	}
	List<PropertyInfo> properties;
	element->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		const Variant *cell = _array_is_data_property(info) ? p_record.getptr(String(info.name)) : nullptr;
		const StringName shown = SecondPropertyName::get_shown(element->get_class_name(), info.name);
		if (shown != info.name && p_record.has(String(shown)) && SecondPropertyName::get_stored(element.ptr(), shown) == info.name) {
			if (cell == nullptr) {
				cell = p_record.getptr(String(shown));
			} else {
				WARN_PRINT(SecondPropertyName::get_twice_message(shown, info.name));
			}
		}
		if (cell == nullptr) {
			continue;
		}
		const Variant value = _array_from_cell_value(*cell, info, element->get(info.name), r_state, p_depth + 1);
		element->set(info.name, value);
	}
	return element;
}

// Records with a `$type` inside arrays and dictionaries that have no class to be read as become resources again.
Variant _array_restore(const Variant &p_value, ArrayConvertState &r_state, int p_depth) {
	if (p_depth >= ARRAY_NESTING_MAX) {
		return p_value;
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary record = p_value;
		const Variant *marker = record.getptr(ResourceTreeMapper::KEY_TYPE);
		if (marker != nullptr && (marker->get_type() == Variant::STRING || marker->get_type() == Variant::STRING_NAME) && (ClassDB::class_exists(String(*marker)) || ScriptServer::is_global_class(String(*marker)))) {
			ArrayConvertState local;
			const Ref<RefCounted> made = _array_make_resource(record, String(), local, p_depth + 1);
			if (made.is_valid()) {
				return made;
			}
		}
		Dictionary restored;
		for (const KeyValue<Variant, Variant> &entry : record) {
			restored[entry.key] = _array_restore(entry.value, r_state, p_depth + 1);
		}
		return restored;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array restored;
		for (const Variant &element : p_value.operator Array()) {
			restored.push_back(_array_restore(element, r_state, p_depth + 1));
		}
		return restored;
	}
	return p_value;
}

// The reverse of the above for a property of `p_info`: a record becomes a built-in resource, an array typed with a class
// gets its elements the same way (null stays null; a cell that is no resource of the class sets `r_state.failed`).
Variant _array_from_cell_value(const Variant &p_value, const PropertyInfo &p_info, const Variant &p_current, ArrayConvertState &r_state, int p_depth) {
	if (p_info.type == Variant::OBJECT) {
		if (p_value.get_type() == Variant::DICTIONARY) {
			return _array_make_resource(p_value, p_info.hint_string.get_slicec(',', 0), r_state, p_depth);
		}
		if (p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME) {
			// A resource in a file inside a record: its path.
			const String path = p_value;
			if (path.is_empty()) {
				return Variant();
			}
			return _array_load_declared(path, p_info.hint_string.get_slicec(',', 0), r_state);
		}
		return p_value;
	}
	if (p_info.type == Variant::DICTIONARY) {
		return _array_restore(p_value, r_state, p_depth);
	}
	if (p_info.type != Variant::ARRAY || p_value.get_type() != Variant::ARRAY || p_current.get_type() != Variant::ARRAY) {
		return p_value;
	}
	const Array current = p_current;
	if (current.get_typed_builtin() != Variant::OBJECT) {
		return current.is_typed() ? p_value : _array_restore(p_value, r_state, p_depth);
	}
	ArrayKind kind;
	_array_get_kind(current, kind);
	Array typed;
	typed.set_typed(current.get_typed_builtin(), current.get_typed_class_name(), current.get_typed_script());
	for (const Variant &element : p_value.operator Array()) {
		Variant item = element;
		if (element.get_type() == Variant::DICTIONARY) {
			item = _array_make_resource(element, kind.class_name, r_state, p_depth);
		} else if (element.get_type() == Variant::STRING || element.get_type() == Variant::STRING_NAME) {
			item = ResourceLoader::load(element);
		}
		if (item.get_type() == Variant::NIL && element.get_type() == Variant::NIL) {
			typed.push_back(Variant()); // A null element is valid in a typed array.
		} else if (item.get_type() == Variant::OBJECT && _array_object_matches(item, kind)) {
			typed.push_back(item);
		} else {
			r_state.failed = true;
		}
	}
	return typed;
}

// A cell of a resource property `p_info`: a path (a resource in a file), a record (a built-in resource) or the text of
// a record, as the formats without nested values write it; an empty text is null. False if it is none of these; a
// record whose fields did not all convert is kept and sets `r_state.failed`.
bool _array_object_from_cell(const Variant &p_cell, const PropertyInfo &p_info, ArrayConvertState &r_state, Variant &r_value) {
	Variant record = p_cell;
	if (p_cell.get_type() == Variant::STRING || p_cell.get_type() == Variant::STRING_NAME) {
		const String text = p_cell;
		if (text.is_empty()) {
			r_value = Variant();
			return true;
		}
		// A path never starts with a brace: such a cell is a record that a column of any type wrote as text.
		if (!text.strip_edges().begins_with("{")) {
			ArrayConvertState load_state;
			const Ref<Resource> loaded = _array_load_declared(text, p_info.hint_string.get_slicec(',', 0), load_state);
			r_value = loaded;
			return loaded.is_valid();
		}
		if (!DataTable::text_to_type(Variant::DICTIONARY, text, record)) {
			return false;
		}
	}
	if (record.get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_value = _array_from_cell_value(record, p_info, Variant(), r_state);
	return r_value.get_type() == Variant::OBJECT && r_value.operator Object *() != nullptr;
}

// The layout of a typed array of resources. A resource column is a path (resource in a file); it takes any value
// (path or record) only where the array holds a built-in resource. `p_sample`: an element, whose variables name the columns in
// the case `p_case`.
Ref<DataLayout> _array_make_layout(const Array &p_array, const Object *p_sample, DataMapperOptions::NameStyle p_case) {
	Ref<DataLayout> layout = DataLayout::create_from_array(p_array);
	if (layout.is_null()) {
		return layout;
	}
	const TypedArray<DataLayoutColumn> columns = layout->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		const StringName property = DataMapper::find_variable(p_sample, column->get_name());
		column->set_name(DataMapper::convert_name(property, p_case));
		if (column->get_value_type() != Variant::OBJECT && column->get_kind() != DataLayoutColumn::KIND_RESOURCE_PATH) {
			continue;
		}
		column->set_value_type(Variant::STRING); // A resource column is its path.
		for (const Variant &element : p_array) {
			const Object *object = element;
			const Ref<Resource> value = object != nullptr ? Ref<Resource>(object->get(property)) : Ref<Resource>();
			if (value.is_valid() && value->is_built_in()) {
				column->set_value_type(Variant::NIL);
				column->set_kind(DataLayoutColumn::KIND_NONE);
				break;
			}
		}
	}
	return layout;
}

// The rows of an array, as a codec writes them.
class ArrayRowSource : public DataTableRowSource {
	Array array;
	bool records = true;
	bool non_string_keys = false; // Some record has a key that is no String or StringName: found by its text.
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	// Per column of objects, the property of the element, or the path into nested resources (`data.price`). The names are the
	// declared ones (`ItemName`), the columns have the name case of the options (`item_name`).
	LocalVector<LocalVector<StringName>> parts;
	DataMapperOptions::NameStyle name_case = DataMapperOptions::NAME_CASE_SNAKE;
	bool customized = false; // The columns come from a filter or a nested mode, not from the class.
	// Per column, the class a nested resource is declared as, to write `$type` only when the real type differs.
	LocalVector<StringName> declared;
	bool depth_warned = false;
	bool field_warned = false;
	static constexpr int MAX_FLATTEN_DEPTH = 4; // Levels of nested resources that become columns.

	// The value at `p_parts` of one element; null when a resource on the way is missing.
	static Variant _value_at(const Variant &p_element, const LocalVector<StringName> &p_parts) {
		Variant current = p_element;
		for (const StringName &part : p_parts) {
			Object *object = current.get_type() == Variant::OBJECT ? current.operator Object *() : nullptr;
			if (object == nullptr) {
				return Variant();
			}
			current = object->get(part);
		}
		return current;
	}

	// The first value at `p_parts` of the elements that has one: the type and the nested resource of a column.
	Variant _sample(const LocalVector<StringName> &p_parts) const {
		for (const Variant &element : array) {
			const Variant current = _value_at(element, p_parts);
			if (current.get_type() != Variant::NIL) {
				return current;
			}
		}
		return Variant();
	}

	// The resources at `p_parts` over all elements: whether some are in a file, whether some are built in (the first
	// one is `r_built_in`), and whether every built-in one is of the class `p_declared`.
	void _scan_resources(const LocalVector<StringName> &p_parts, const StringName &p_declared, bool &r_in_file, Ref<Resource> &r_built_in, bool &r_declared_only) const {
		for (const Variant &element : array) {
			const Variant value = _value_at(element, p_parts);
			const Ref<Resource> resource = value.get_type() == Variant::OBJECT ? Ref<Resource>(value) : Ref<Resource>();
			if (resource.is_null()) {
				continue;
			}
			if (!resource->is_built_in()) {
				r_in_file = true;
				continue;
			}
			if (r_built_in.is_null()) {
				r_built_in = resource;
			}
			r_declared_only = r_declared_only && p_declared != StringName() && _array_type_name(resource.ptr()) == String(p_declared);
		}
	}

	// The declared resource class of the property at `p_parts`, from the property list of its parent.
	StringName _declared_class(const LocalVector<StringName> &p_parts) const {
		LocalVector<StringName> parent_parts;
		for (uint32_t i = 0; i + 1 < p_parts.size(); i++) {
			parent_parts.push_back(p_parts[i]);
		}
		const StringName property = p_parts[p_parts.size() - 1];
		Object *parent = nullptr;
		if (parent_parts.is_empty()) {
			for (const Variant &element : array) {
				if (element.get_type() == Variant::OBJECT) {
					parent = element.operator Object *();
					break;
				}
			}
		} else {
			const Variant sample = _sample(parent_parts);
			parent = sample.get_type() == Variant::OBJECT ? sample.operator Object *() : nullptr;
		}
		if (parent == nullptr) {
			return StringName();
		}
		List<PropertyInfo> list;
		parent->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			if (info.name == property && info.hint == PROPERTY_HINT_RESOURCE_TYPE) {
				return StringName(info.hint_string);
			}
		}
		return StringName();
	}

	void _add_column(const String &p_path, const HashMap<String, Variant::Type> &p_base, bool p_flatten, int p_depth, LocalVector<StringName> &r_names, LocalVector<Variant::Type> &r_types, LocalVector<LocalVector<StringName>> &r_parts, LocalVector<StringName> &r_declared) {
		LocalVector<StringName> path_parts;
		String column_name;
		for (const String &part : p_path.split(".")) {
			const Variant parent = _sample(path_parts);
			const Object *object = parent.get_type() == Variant::OBJECT ? parent.operator Object *() : nullptr;
			const StringName property = object != nullptr ? DataMapper::find_variable(object, part) : StringName(part);
			// The element itself has its column name already (a layout may name it).
			column_name = path_parts.is_empty() ? part : column_name + "." + DataMapper::convert_name(property, name_case);
			path_parts.push_back(property);
		}
		const Variant sample = _sample(path_parts);
		if (path_parts.size() > 1 && !field_warned) {
			LocalVector<StringName> parent_parts;
			for (uint32_t i = 0; i + 1 < path_parts.size(); i++) {
				parent_parts.push_back(path_parts[i]);
			}
			const Variant parent = _sample(parent_parts);
			if (parent.get_type() == Variant::OBJECT && parent.operator Object *() != nullptr) {
				bool valid = false;
				parent.operator Object *()->get(path_parts[path_parts.size() - 1], &valid);
				if (!valid) {
					field_warned = true;
					WARN_PRINT(vformat("PropertySelection.properties: \"%s\": the nested resource has no field \"%s\".", p_path, path_parts[path_parts.size() - 1]));
				}
			}
		}
		Variant::Type type = Variant::NIL;
		if (path_parts.size() == 1) {
			const Variant::Type *base = p_base.getptr(p_path);
			type = base != nullptr ? *base : Variant::NIL;
		} else if (DataTable::is_data_type(sample.get_type())) {
			type = sample.get_type();
		}
		// The kind of a resource column is decided over all elements, never by the first one alone.
		const bool has_resource = sample.get_type() == Variant::OBJECT;
		const StringName declared_class = has_resource ? _declared_class(path_parts) : StringName();
		bool in_file = false;
		bool declared_only = true;
		Ref<Resource> resource;
		if (has_resource) {
			_scan_resources(path_parts, declared_class, in_file, resource, declared_only);
		}
		if (in_file && resource.is_valid()) {
			// Resources in files and built-in ones: each cell keeps its own form, the path or the record, never flattened.
			type = Variant::NIL;
		} else if (in_file) {
			type = Variant::STRING; // Only resources in files: one column with their paths, never flattened.
		} else if (resource.is_valid()) {
			// Flattened only when every resource reads back as it was: the field columns create the declared class.
			const bool flatten = p_flatten && declared_only;
			if (flatten && p_depth >= MAX_FLATTEN_DEPTH && !depth_warned) {
				depth_warned = true;
				WARN_PRINT(vformat("Nested resources are flattened up to %d levels; the column \"%s\" holds the resource path.", MAX_FLATTEN_DEPTH, p_path));
			}
			if (flatten && p_depth < MAX_FLATTEN_DEPTH) {
				LocalVector<PropertyInfo> properties;
				ResourceTreeMapper::get_serialized_properties(resource.ptr(), properties);
				for (const PropertyInfo &info : properties) {
					const String sub = p_path + "." + info.name;
					if (ClassDB::has_property("Resource", info.name)) {
						continue;
					}
					_add_column(sub, p_base, p_flatten, p_depth + 1, r_names, r_types, r_parts, r_declared);
				}
				return;
			}
			type = path_parts.size() == 1 || !declared_only ? type : Variant::STRING;
		}
		r_names.push_back(column_name);
		r_types.push_back(type);
		r_parts.push_back(path_parts);
		r_declared.push_back(declared_class);
	}

	// The columns `PropertySelection.properties` names, in its order, each once: a name in any case, `data.price` for a field of
	// a nested resource. All columns for an empty list; an unknown name gives a warning.
	LocalVector<String> _select_columns(const PackedStringArray &p_properties) const {
		LocalVector<String> columns;
		if (p_properties.is_empty()) {
			for (const StringName &name : names) {
				columns.push_back(name);
			}
			return columns;
		}
		HashMap<String, String> available; // The exact name wins over another case of it.
		for (const StringName &name : names) {
			available.insert(name, name);
		}
		for (const StringName &name : names) {
			const String snake = String(name).to_snake_case();
			if (!available.has(snake)) {
				available.insert(snake, name);
			}
		}
		HashSet<String> seen;
		for (const String &entry : p_properties) {
			const String path = entry.strip_edges();
			const String root = path.get_slicec('.', 0);
			const String *found = available.getptr(root);
			if (found == nullptr) {
				found = available.getptr(root.to_snake_case());
			}
			if (root.is_empty() || found == nullptr) {
				WARN_PRINT(vformat("PropertySelection.properties: there is no stored property \"%s\".", path));
				continue;
			}
			const String column = *found + path.substr(root.length());
			if (!seen.has(column)) {
				seen.insert(column);
				columns.push_back(column);
			}
		}
		return columns;
	}

	// The columns of the options: the selection chooses and orders the properties (`selection.properties`; its classes are not
	// used here); a nested resource becomes columns of its fields only when `p_flatten_default` (the default of a table of a class).
	void _apply_options(const Ref<DataMapperOptions> &p_options, bool p_flatten_default) {
		const bool flatten = !records && p_flatten_default;
		const Ref<PropertySelection> selection = p_options.is_valid() ? p_options->get_selection() : Ref<PropertySelection>();
		const PackedStringArray filter = selection.is_valid() ? selection->get_properties() : PackedStringArray();
		if (!flatten && filter.is_empty()) {
			return;
		}
		HashMap<String, Variant::Type> base;
		for (uint32_t i = 0; i < names.size(); i++) {
			base.insert(names[i], types[i]);
		}
		const LocalVector<String> columns = _select_columns(filter);
		LocalVector<StringName> new_names;
		LocalVector<Variant::Type> new_types;
		LocalVector<LocalVector<StringName>> new_parts;
		LocalVector<StringName> new_declared;
		if (records) {
			// The keys of the records: the filter chooses and orders them (a nested field of a record is no column).
			HashSet<String> seen;
			for (const String &column : columns) {
				const String key = column.get_slicec('.', 0);
				const Variant::Type *type = base.getptr(key);
				if (type != nullptr && !seen.has(key)) {
					seen.insert(key);
					new_names.push_back(key);
					new_types.push_back(*type);
				}
			}
		} else {
			for (const String &column : columns) {
				_add_column(column, base, flatten, 0, new_names, new_types, new_parts, new_declared);
			}
		}
		names = new_names;
		types = new_types;
		parts = new_parts;
		declared = new_declared;
		customized = true;
	}

	bool _object_to_cell(const Variant &p_value, int p_column, Variant &r_value) const {
		const Ref<Resource> resource = p_value;
		if (resource.is_null()) {
			return false;
		}
		if (!resource->is_built_in()) {
			// A resource in a file is its path (never the imported file behind it).
			r_value = resource->get_path();
			return true;
		}
		// A sub-resource that is no column of its own: a Dictionary of its stored properties.
		ArrayConvertState state;
		r_value = _array_to_cell_value(resource, state);
		return true;
	}

public:
	StringName class_name;
	Ref<DataLayout> layout; // Of the caller or of the class; null for records without one.

	bool is_customized() const { return customized; }

	// `p_layout` overrides the columns: the stored properties of the class, or the keys of the records.
	Error init(const Array &p_array, const Ref<DataLayout> &p_layout, const Ref<DataMapperOptions> &p_options = Ref<DataMapperOptions>(), bool p_flatten_default = false) {
		array = p_array;
		ArrayKind kind;
		ERR_FAIL_COND_V_MSG(!_array_get_kind(p_array, kind), ERR_INVALID_PARAMETER, "The array must be typed with a class or Dictionary, or untyped.");
		records = kind.records;
		class_name = kind.class_name;
		layout = p_layout;
		name_case = p_options.is_valid() ? p_options->get_name_case() : DataMapper::get_singleton()->get_project_settings().name_case;
		Ref<RefCounted> created;
		const Object *sample = nullptr;
		if (!records) {
			for (int i = 0; i < array.size() && sample == nullptr; i++) {
				sample = array[i];
			}
			if (sample == nullptr) {
				String error;
				created = _array_instantiate(kind, error);
				ERR_FAIL_COND_V_MSG(created.is_null(), ERR_CANT_CREATE, error);
				sample = created.ptr();
			}
		}
		if (layout.is_null() && !records) {
			layout = _array_make_layout(p_array, sample, name_case);
			ERR_FAIL_COND_V(layout.is_null(), ERR_INVALID_PARAMETER);
		}
		if (layout.is_valid()) {
			const TypedArray<DataLayoutColumn> columns = layout->get_columns();
			for (int i = 0; i < columns.size(); i++) {
				const Ref<DataLayoutColumn> column = columns[i];
				names.push_back(column->get_name());
				types.push_back(column->get_value_type());
				if (!records) {
					LocalVector<StringName> part;
					part.push_back(DataMapper::find_variable(sample, column->get_name()));
					parts.push_back(part);
				}
			}
			for (int i = 0; records && i < array.size(); i++) {
				if (array[i].get_type() != Variant::DICTIONARY) {
					continue;
				}
				for (const KeyValue<Variant, Variant> &entry : array[i].operator Dictionary()) {
					non_string_keys = non_string_keys || (entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME);
				}
			}
			_apply_options(p_options, p_flatten_default && p_layout.is_null());
			return OK;
		}
		// Records: the union of the keys; a column has the type of its values if all agree, else it holds any Variant.
		HashMap<StringName, uint32_t> indices;
		for (const Variant &element : array) {
			if (element.get_type() != Variant::DICTIONARY) {
				continue;
			}
			for (const KeyValue<Variant, Variant> &entry : element.operator Dictionary()) {
				non_string_keys = non_string_keys || (entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME);
				const StringName key = String(entry.key);
				Variant::Type type = entry.value.get_type();
				if (!DataTable::is_data_type(type)) {
					type = Variant::NIL;
				}
				const uint32_t *index = indices.getptr(key);
				if (index == nullptr) {
					indices.insert(key, names.size());
					names.push_back(key);
					types.push_back(type);
				} else if (types[*index] != type) {
					types[*index] = Variant::NIL;
				}
			}
		}
		_apply_options(p_options, false);
		return OK;
	}

	virtual int get_column_count() const override { return names.size(); }
	virtual StringName get_column_name(int p_column) const override { return names[p_column]; }
	virtual Variant::Type get_column_type(int p_column) const override { return types[p_column]; }
	virtual int get_row_count() const override { return array.size(); }

	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		const Variant &element = array[p_row];
		Variant value;
		if (records) {
			if (element.get_type() != Variant::DICTIONARY) {
				return false;
			}
			const Dictionary record = element;
			const Variant *found = record.getptr(String(names[p_column]));
			if (found == nullptr) {
				found = record.getptr(names[p_column]);
			}
			if (found == nullptr && non_string_keys) {
				for (const KeyValue<Variant, Variant> &entry : record) {
					if (String(entry.key) == String(names[p_column])) {
						found = &entry.value;
						break;
					}
				}
			}
			if (found == nullptr) {
				return false;
			}
			value = *found;
		} else {
			Object *object = element;
			if (object == nullptr) {
				return false;
			}
			if (p_column < int(parts.size()) && parts[p_column].size() > 1) {
				// A field of a nested resource: a missing resource on the way leaves the cell absent.
				const LocalVector<StringName> &path = parts[p_column];
				for (uint32_t i = 0; i + 1 < path.size() && object != nullptr; i++) {
					object = Variant(object->get(path[i])).get_type() == Variant::OBJECT ? object->get(path[i]).operator Object *() : nullptr;
				}
				if (object == nullptr) {
					return false;
				}
				value = object->get(path[path.size() - 1]);
			} else {
				bool valid = false;
				value = object->get(p_column < int(parts.size()) ? parts[p_column][0] : names[p_column], &valid);
				if (!valid) {
					return false;
				}
			}
		}
		if (value.get_type() == Variant::OBJECT) {
			return _object_to_cell(value, p_column, r_value);
		}
		if (value.get_type() == Variant::ARRAY || value.get_type() == Variant::DICTIONARY) {
			ArrayConvertState state;
			value = _array_to_cell_value(value, state); // Resources inside: paths and records.
		}
		if (value.get_type() == Variant::NIL) {
			return false;
		}
		const Variant::Type type = types[p_column];
		if (type == Variant::NIL || type == value.get_type()) {
			r_value = value;
			return true;
		}
		return DataTable::coerce(type, value, r_value);
	}
};

// Adds the cells it gets to new elements of a typed array of resources. A column without a property is ignored, a cell
// that does not convert to the property type is left at its default; both are reported once per column (as warnings). The typed cells of binary files go straight to the property: the
// native setter by ptrcall (int, float, bool), `Object::set()` for script classes (it honors setters and `_set()`).
class ArrayFiller : public DataTableRowSink {
	struct Column {
		StringName name;
		StringName property; // The declared name: `ItemName` for the column `item_name`.
		Variant::Type type = Variant::NIL;
		bool ignored = false;
		bool is_second_name = false; // `property` is the stored name of `name`.
		bool is_twice = false; // Ignored, because a column with the stored name is there too.
		LocalVector<StringName> path; // `data.price`: the field of a nested resource; empty for a property.
		bool field_known = false; // The property of the field at `path` was looked up (once per column).
		PropertyInfo field; // That property when it is a resource, else its type is NIL.
		int failures = 0;
		int first_row = 0;
		Dictionary enum_values; // Normalized name to value; empty if the property is no enum.
		const MethodBind *setter = nullptr; // A native setter that takes exactly the type of the property.
	};

	ArrayKind kind;
	Array result;
	HashMap<StringName, PropertyInfo> properties;
	HashMap<String, StringName> second_names; // To the stored name.
	LocalVector<Column> columns;
	Ref<RefCounted> current;
	int rows = 0;
	String error;

	const MethodBind *_find_setter(const StringName &p_property, Variant::Type p_type) const {
		if (kind.script.is_valid() || (p_type != Variant::INT && p_type != Variant::FLOAT && p_type != Variant::BOOL && p_type != Variant::STRING)) {
			return nullptr;
		}
		for (StringName class_name = kind.native; class_name != StringName(); class_name = ClassDB::get_parent_class(class_name)) {
			const StringName setter = ClassDB::get_property_setter(class_name, p_property);
			if (setter == StringName()) {
				continue;
			}
			bool valid = false;
			const bool indexed = ClassDB::get_property_index(class_name, p_property, &valid) != -1 && valid;
			const MethodBind *bind = ClassDB::get_method(class_name, setter);
			if (indexed || bind == nullptr || bind->is_vararg() || bind->is_static() || bind->has_return() || bind->get_argument_count() != 1 || bind->get_argument_type(0) != p_type) {
				return nullptr;
			}
			return bind;
		}
		return nullptr;
	}

	void _fail(Column &r_column) {
		if (r_column.failures++ == 0) {
			r_column.first_row = rows - 1;
		}
	}

	// A property can reject a value (a typed array, a resource of another class). A setter that adjusts the value
	// (a clamp) is accepted: the type stays.
	void _check(Column &r_column, const Variant &p_value) {
		if (p_value.get_type() != Variant::NIL && current->get(r_column.property).get_type() != p_value.get_type()) {
			_fail(r_column);
		}
	}

	void _write(Column &r_column, const Variant &p_value) {
		if (r_column.setter != nullptr) {
			const Variant *args[1] = { &p_value };
			Callable::CallError call_error;
			r_column.setter->call(current.ptr(), args, 1, call_error);
			if (call_error.error == Callable::CallError::CALL_OK) {
				return;
			}
		}
		current->set(r_column.property, p_value);
	}

	// Writes `p_value` into the field at the path of a column, creating the nested resources on the way.
	void _set_nested(Column &r_column, const Variant &p_value) {
		Object *object = current.ptr();
		for (uint32_t i = 0; i + 1 < r_column.path.size(); i++) {
			if (!r_column.field_known) {
				r_column.path[i] = DataMapper::find_variable(object, r_column.path[i]);
			}
			Variant child = object->get(r_column.path[i]);
			if (child.get_type() != Variant::OBJECT || child.operator Object *() == nullptr) {
				// The class is the declared type of the property in the parent, at every level.
				String class_name;
				if (i == 0) {
					const PropertyInfo *known = properties.getptr(r_column.path[0]);
					class_name = known != nullptr ? known->hint_string : String();
				} else {
					List<PropertyInfo> parent_properties;
					object->get_property_list(&parent_properties);
					for (const PropertyInfo &info : parent_properties) {
						if (info.name == r_column.path[i]) {
							class_name = info.hint_string;
							break;
						}
					}
				}
				// A script class is made by its own `new()` (its typed properties accept only such an object).
				Variant created;
				if (ScriptServer::is_global_class(class_name)) {
					const Ref<Script> script = ResourceLoader::load(ScriptServer::get_global_class_path(class_name), "Script");
					if (script.is_valid()) {
						Callable::CallError call_error;
						created = script->callp(SNAME("new"), nullptr, 0, call_error);
						if (call_error.error != Callable::CallError::CALL_OK) {
							created = Variant();
						}
					}
				} else if (ClassDB::class_exists(class_name)) {
					Object *native = ClassDB::instantiate(class_name);
					created = native != nullptr ? Variant(native) : Variant();
				}
				if (created.get_type() != Variant::OBJECT || created.operator Object *() == nullptr) {
					_fail(r_column);
					return;
				}
				object->set(r_column.path[i], created);
				child = object->get(r_column.path[i]);
			}
			object = child.operator Object *();
			if (object == nullptr) {
				_fail(r_column);
				return;
			}
		}
		StringName &field = r_column.path[r_column.path.size() - 1];
		if (!r_column.field_known) {
			field = DataMapper::find_variable(object, field);
			// The nested resources are created from the declared classes: the property is the same in every row.
			r_column.field_known = true;
			List<PropertyInfo> field_properties;
			object->get_property_list(&field_properties);
			for (const PropertyInfo &info : field_properties) {
				if (info.name == field && info.type == Variant::OBJECT) {
					r_column.field = info;
					break;
				}
			}
		}
		if (r_column.field.type == Variant::OBJECT) {
			// A resource field of a nested resource: its path or its record, as for a property of the element.
			ArrayConvertState state;
			Variant resource;
			if (!_array_object_from_cell(p_value, r_column.field, state, resource)) {
				_fail(r_column);
				return;
			}
			object->set(field, resource);
			if (state.failed) {
				_fail(r_column); // A field of the record that did not convert is left at its default.
			}
			return;
		}
		const Variant::Type target = object->get(field).get_type();
		Variant value = p_value;
		if (target != Variant::NIL && target != p_value.get_type() && !DataTable::coerce(target, p_value, value)) {
			_fail(r_column);
			return;
		}
		object->set(field, value);
	}

	// For the types a native setter takes by pointer; the caller checked that the column has the type of `p_value`.
	template <typename T>
	void _write_ptr(Column &r_column, const T &p_value) {
		const Variant variant = p_value;
		if (r_column.setter != nullptr) {
			const void *args[1] = { &p_value };
			r_column.setter->ptrcall(current.ptr(), args, nullptr);
		} else {
			current->set(r_column.property, variant);
		}
		_check(r_column, variant);
	}

public:
	Error init(const Array &p_target) {
		ERR_FAIL_COND_V_MSG(!_array_get_kind(p_target, kind) || kind.records, ERR_INVALID_PARAMETER, "The target must be an array typed with a class.");
		ERR_FAIL_COND_V_MSG(p_target.is_read_only(), ERR_LOCKED, "The target array is read-only.");
		result.set_typed(p_target.get_element_type());
		const Ref<RefCounted> sample = _array_instantiate(kind, error);
		ERR_FAIL_COND_V_MSG(sample.is_null(), ERR_CANT_CREATE, error);
		List<PropertyInfo> list;
		sample->get_property_list(&list);
		for (const PropertyInfo &info : list) {
			// Never the script or the internals of Resource, also when a file has such a column.
			if ((info.usage & PROPERTY_USAGE_STORAGE) && info.name != StringName("script") && !String(info.name).begins_with("metadata/") && !ClassDB::has_property(Resource::get_class_static(), info.name)) {
				properties.insert(info.name, info);
				const StringName shown = SecondPropertyName::get_shown(sample->get_class_name(), info.name);
				if (shown != info.name && SecondPropertyName::get_stored(sample.ptr(), shown) == info.name) {
					second_names.insert(shown, info.name);
				}
			}
		}
		return OK;
	}

	// The property of a column, in any name case; the exact name wins.
	StringName _find_property(const StringName &p_name) const {
		if (!properties.has(p_name)) {
			const String snake = String(p_name).to_snake_case();
			for (const KeyValue<StringName, PropertyInfo> &entry : properties) {
				if (String(entry.key).to_snake_case() == snake) {
					return entry.key;
				}
			}
			const StringName *stored = second_names.getptr(snake);
			if (stored != nullptr) {
				return *stored;
			}
		}
		return p_name;
	}

	virtual int add_column(const StringName &p_name, Variant::Type) override {
		for (uint32_t i = 0; i < columns.size(); i++) {
			if (columns[i].name == p_name) {
				return i;
			}
		}
		Column column;
		column.name = p_name;
		if (String(p_name).contains_char('.')) {
			// A field of a nested resource, written by `set()` along the path; the resource is created when it is missing.
			for (const String &part : String(p_name).split(".")) {
				column.path.push_back(part);
			}
			column.path[0] = _find_property(column.path[0]);
			column.ignored = !properties.has(column.path[0]);
			columns.push_back(column);
			return columns.size() - 1;
		}
		column.property = _find_property(p_name);
		const PropertyInfo *info = properties.getptr(column.property);
		column.ignored = info == nullptr;
		column.type = info != nullptr ? info->type : Variant::NIL;
		const StringName *stored = second_names.getptr(String(p_name).to_snake_case());
		column.is_second_name = stored != nullptr && *stored == column.property;
		for (Column &other : columns) {
			if (!column.ignored && other.property == column.property && other.is_second_name != column.is_second_name) {
				Column &twice = other.is_second_name ? other : column;
				twice.ignored = true;
				twice.is_twice = true;
			}
		}
		if (info != nullptr) {
			column.setter = _find_setter(column.property, info->type);
			column.enum_values = ResourceTreeMapper::get_enum_cell_values(*info);
		}
		columns.push_back(column);
		return columns.size() - 1;
	}

	virtual void add_row() override {
		current = _array_instantiate(kind, error);
		if (current.is_valid()) {
			result.push_back(current);
		}
		rows++;
	}

	virtual void set_cell(int p_column, const Variant &p_value) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		if (column.ignored || current.is_null()) {
			return;
		}
		if (!column.path.is_empty()) {
			_set_nested(column, p_value);
			return;
		}
		Variant value;
		const Variant *enum_value = nullptr;
		bool converted = false;
		const Variant::Type cell_type = p_value.get_type();
		ArrayConvertState state;
		if (column.type == Variant::OBJECT) {
			converted = _array_object_from_cell(p_value, properties[column.property], state, value);
		} else if (!column.enum_values.is_empty() && (cell_type == Variant::STRING || cell_type == Variant::STRING_NAME) && (enum_value = column.enum_values.getptr(ResourceTreeMapper::get_enum_key(p_value))) != nullptr) {
			value = *enum_value; // An enum by name.
			converted = true;
		} else if ((column.type == Variant::STRING || column.type == Variant::STRING_NAME) && cell_type != Variant::STRING && cell_type != Variant::STRING_NAME) {
			converted = DataTable::coerce(column.type, DataTable::value_to_text(p_value), value);
		} else {
			converted = DataTable::coerce(column.type, p_value, value);
			if (converted && (column.type == Variant::ARRAY || column.type == Variant::DICTIONARY)) {
				value = _array_from_cell_value(value, properties[column.property], current->get(column.property), state);
			}
		}
		if (!converted) {
			_fail(column);
			return;
		}
		if (state.failed) {
			_fail(column); // The elements and fields that did not convert are left out or at their default.
		}
		_write(column, value);
		_check(column, value);
	}

	virtual void set_int(int p_column, int64_t p_value) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		if (column.ignored || current.is_null()) {
			return;
		}
		if (column.type == Variant::INT) {
			_write_ptr(column, p_value);
		} else if (column.type == Variant::FLOAT) {
			_write_ptr(column, double(p_value));
		} else {
			set_cell(p_column, p_value);
		}
	}

	virtual void set_float(int p_column, double p_value) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		if (column.ignored || current.is_null() || column.type != Variant::FLOAT) {
			set_cell(p_column, p_value);
			return;
		}
		_write_ptr(column, p_value);
	}

	virtual void set_bool(int p_column, bool p_value) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		if (column.ignored || current.is_null() || column.type != Variant::BOOL) {
			set_cell(p_column, p_value);
			return;
		}
		_write_ptr(column, p_value);
	}

	virtual void set_text(int p_column, const char *p_utf8, uint32_t p_length) override {
		ERR_FAIL_INDEX(p_column, (int)columns.size());
		Column &column = columns[p_column];
		const String text = String::utf8(p_utf8, p_length);
		if (column.ignored || current.is_null() || column.type != Variant::STRING) {
			set_cell(p_column, text);
			return;
		}
		_write(column, text);
		_check(column, text);
	}

	// Reports what was left out; moves the elements into `r_target`. Returns the error of the instantiation, if any.
	Error finish(Array r_target) {
		for (uint32_t i = 0; i < columns.size(); i++) {
			const Column &column = columns[i];
			if (column.is_twice) {
				WARN_PRINT(SecondPropertyName::get_twice_message(column.name, column.property));
			} else if (column.ignored) {
				const String message = vformat("The column \"%s\" has no property in %s; it is ignored.", column.name, kind.class_name);
				WARN_PRINT(message);
			} else if (column.failures > 0) {
				const String message = vformat("The column \"%s\": %d cells do not convert to %s or are rejected by the property, and keep its default (first: row %d).", column.name, column.failures, Variant::get_type_name(column.type), column.first_row);
				WARN_PRINT(message);
			}
		}
		ERR_FAIL_COND_V_MSG(!error.is_empty(), ERR_CANT_CREATE, error);
		r_target.clear();
		r_target.append_array(result);
		return OK;
	}
};

} // namespace

Ref<DataTable> DataTable::create_from_array(const Array &p_array, const Ref<DataLayout> &p_layout, const Ref<DataMapperOptions> &p_options) {
	ArrayRowSource source;
	ERR_FAIL_COND_V(source.init(p_array, p_layout, p_options) != OK, Ref<DataTable>());
	Ref<DataTable> table;
	table.instantiate();
	if (!source.is_customized() && (p_layout.is_valid() || source.class_name != StringName())) {
		table->set_layout(source.layout);
	} else {
		for (int column = 0; column < source.get_column_count(); column++) {
			table->add_column(source.get_column_name(column), source.get_column_type(column));
		}
	}
	table->set_row_name(source.class_name);
	// Rows in chunks: one record per row at a time.
	const int rows = source.get_row_count();
	const int chunk = 1024;
	for (int from = 0; from < rows; from += chunk) {
		TypedArray<Dictionary> records;
		for (int row = from; row < MIN(rows, from + chunk); row++) {
			Dictionary record;
			for (int column = 0; column < source.get_column_count(); column++) {
				Variant value;
				if (source.get_cell(row, column, value)) {
					record[String(source.get_column_name(column))] = value;
				}
			}
			records.push_back(record);
		}
		table->add_rows(records);
	}
	return table;
}

Error DataTable::fill_array(Array p_target) const {
	ArrayKind kind;
	ERR_FAIL_COND_V_MSG(!_array_get_kind(p_target, kind), ERR_INVALID_PARAMETER, "The target must be an array typed with a class or Dictionary, or untyped.");
	ERR_FAIL_COND_V_MSG(p_target.is_read_only(), ERR_LOCKED, "The target array is read-only.");
	if (kind.records) {
		p_target.clear();
		for (int row = 0; row < get_row_count(); row++) {
			p_target.push_back(get_row(row));
		}
		return OK;
	}
	ArrayFiller filler;
	Error err = filler.init(p_target);
	if (err != OK) {
		return err;
	}
	for (int column = 0; column < get_column_count(); column++) {
		filler.add_column(get_column_name(column), get_column_type(column));
	}
	for (int row = 0; row < get_row_count(); row++) {
		filler.add_row();
		for (int column = 0; column < get_column_count(); column++) {
			if (has_cell(row, column)) {
				filler.set_cell(column, get_cell(row, column));
			}
		}
	}
	return filler.finish(p_target);
}

void DataTableArrayIndex::_build() {
	index.clear();
	built_size = array.size();
	for (int i = 0; i < built_size; i++) {
		const Object *object = array[i];
		if (object != nullptr) {
			key_property = DataMapper::find_variable(object, key_column);
			break;
		}
	}
	for (int i = 0; i < built_size; i++) {
		Object *object = array[i];
		if (object == nullptr) {
			continue;
		}
		bool valid = false;
		const Variant key = object->get(key_property, &valid);
		if (valid && !index.has(String(key))) {
			index.insert(String(key), i); // The first element of a key wins.
		}
	}
	built = true;
}

int DataTableArrayIndex::_find(const String &p_key) {
	if (p_key.is_empty()) {
		return -1;
	}
	for (int attempt = 0; attempt < 2; attempt++) {
		if (!built || built_size != array.size()) {
			_build();
		}
		const int *found = index.getptr(p_key);
		if (found == nullptr) {
			return -1;
		}
		// An element changed since the index was built: build again once.
		Object *object = nullptr;
		if (*found < array.size()) {
			object = array[*found];
		}
		if (object != nullptr && String(object->get(key_property)) == p_key) {
			return *found;
		}
		built = false;
	}
	return -1;
}

Ref<DataTableArrayIndex> DataTableArrayIndex::create(const Array &p_array, const StringName &p_key_column) {
	ArrayKind kind;
	ERR_FAIL_COND_V_MSG(!_array_get_kind(p_array, kind) || kind.records, Ref<DataTableArrayIndex>(), "The array must be typed with a class.");
	StringName column = p_key_column;
	if (column == StringName()) {
		const Ref<DataLayout> layout = DataLayout::create_from_array(p_array);
		column = layout.is_valid() ? layout->get_key_column() : StringName();
	}
	ERR_FAIL_COND_V_MSG(column == StringName(), Ref<DataTableArrayIndex>(), "No key column: pass one, or set the key column of the layout of the class.");
	Ref<DataTableArrayIndex> result;
	result.instantiate();
	result->array = p_array;
	result->key_column = column;
	return result;
}

Variant DataTableArrayIndex::get_by_key(const Variant &p_key) {
	const int found = p_key.get_type() == Variant::NIL ? -1 : _find(String(p_key));
	return found == -1 ? Variant() : Variant(array[found]);
}

bool DataTableArrayIndex::has_key(const Variant &p_key) {
	return p_key.get_type() != Variant::NIL && _find(String(p_key)) != -1;
}

void DataTableArrayIndex::_bind_methods() {
	ClassDB::bind_static_method("DataTableArrayIndex", D_METHOD("create", "array", "key_column"), &DataTableArrayIndex::create, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("get_key_column"), &DataTableArrayIndex::get_key_column);
	ClassDB::bind_method(D_METHOD("get_by_key", "key"), &DataTableArrayIndex::get_by_key);
	ClassDB::bind_method(D_METHOD("has_key", "key"), &DataTableArrayIndex::has_key);
	ClassDB::bind_method(D_METHOD("rebuild"), &DataTableArrayIndex::rebuild);
}
