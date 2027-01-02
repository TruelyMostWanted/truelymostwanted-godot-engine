/**************************************************************************/
/*  data_mapper.cpp                                                       */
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

#include "data_mapper.h"

#include "core/config/project_settings.h"
#include "core/core_constants.h"
#include "core/crypto/crypto_core.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"

DataMapper *DataMapper::singleton = nullptr;
DataMapper::NodeToPathHook DataMapper::node_to_path = nullptr;
DataMapper::PathToNodeHook DataMapper::path_to_node = nullptr;

static constexpr int MAX_WARNINGS = 100;
static constexpr int MAX_PLACE_LENGTH = 100; // Of the path in an error about the nesting, which can have a part per level.

typedef Pair<String, int64_t> EnumValue;

// The values of an enum or of flags.
struct EnumEntry {
	LocalVector<EnumValue> values; // Flags: with their written names.
	bool is_flags = false;
	mutable LocalVector<String> names; // See `get_names()`.

	// The written names of an enum, made when a value is first written or read as a name.
	const LocalVector<String> &get_names() const;
};

// Two variables have the same enum if all of this is the same, whatever their names and classes are.
struct EnumInfoHasher {
	static uint32_t hash(const PropertyInfo &p_info) {
		uint32_t h = hash_murmur3_one_32(p_info.class_name.hash());
		h = hash_murmur3_one_32(p_info.hint, h);
		h = hash_murmur3_one_32(p_info.usage, h);
		h = hash_murmur3_one_32(p_info.hint_string.hash(), h);
		return hash_fmix32(h);
	}
};
struct EnumInfoComparator {
	static bool compare(const PropertyInfo &p_a, const PropertyInfo &p_b) {
		return p_a.class_name == p_b.class_name && p_a.hint == p_b.hint && p_a.usage == p_b.usage && p_a.hint_string == p_b.hint_string;
	}
};

struct EnumValueValueLess {
	_FORCE_INLINE_ bool operator()(const EnumValue &p_a, const EnumValue &p_b) const {
		return p_a.second < p_b.second;
	}
};

// A list, dictionary or object that `_to_plain()` is inside of, linked to the one around it. It lives on the stack.
struct OpenValue {
	const OpenValue *&innermost;
	const OpenValue *outer = nullptr;
	const void *id = nullptr; // Of a list or dictionary. Null for an object: `Context::stack` finds the cycles through it.
	int depth = 1;

	OpenValue(const OpenValue *&r_innermost, const void *p_id) :
			innermost(r_innermost), outer(r_innermost), id(p_id) {
		if (outer != nullptr) {
			depth = outer->depth + 1;
		}
		innermost = this;
	}
	~OpenValue() { innermost = outer; }
};

struct DataMapper::Context {
	Settings settings;
	Ref<DataMapperOptions> options;
	Error error = OK;
	String message;
	String variable;
	bool converters = true; // False: an object is made without the converter of its class.
	bool needs_copy = false; // See `to_values_for_save()`.
	const OpenValue *innermost = nullptr; // Of `_to_plain()`.
	const Object *owner = nullptr; // Only for `Settings::forms`: the object whose variables are mapped.
	Variant formed; // Of the last `_write_form()`: as a variable of `_to_plain()` it would cost stack on every level.
	LocalVector<ObjectID> stack;
	HashMap<String, int> warning_counts;
	LocalVector<String> warning_order;
	Vector<String> root_selection;
	HashMap<String, String> enum_class_cache; // class.variable -> enum of the getter, "" = none
	int objects = 0; // Converted in this call so far, the open one included.
	// By the declared name: a list of objects has the same ones in each.
	HashMap<String, String> snake_names;
	HashMap<String, String> written_names;
	HashMap<PropertyInfo, EnumEntry, EnumInfoHasher, EnumInfoComparator> enums;

	bool failed() const { return error != OK; }

	// Kept from the second object on: a call with one object would pay for it and use nothing twice.
	String convert_kept(HashMap<String, String> &r_kept, const String &p_name, DataMapperOptions::NameStyle p_case) const {
		const String *kept = r_kept.getptr(p_name);
		if (kept != nullptr) {
			return *kept;
		}
		const String converted = convert_name(p_name, p_case);
		if (objects > 1) {
			r_kept.insert(p_name, converted);
		}
		return converted;
	}

	String get_snake_name(const String &p_name) {
		const char32_t *c = p_name.ptr();
		const int length = p_name.length();
		for (int i = 0; i < length; i++) {
			if (!is_ascii_lower_case(c[i]) && c[i] != '_') {
				return convert_kept(snake_names, p_name, DataMapperOptions::NAME_CASE_SNAKE);
			}
		}
		return p_name; // Only lower case letters and underscores: it is its own snake_case.
	}

	// As `Settings::name_case` wants it.
	String get_written_name(const String &p_name) {
		if (settings.name_case == DataMapperOptions::NAME_CASE_SNAKE) {
			return get_snake_name(p_name);
		}
		return convert_kept(written_names, p_name, settings.name_case);
	}

	// The enum or the flags of an integer variable, else null. The pointer stays valid until the end of the call.
	const EnumEntry *get_enum(const PropertyInfo &p_info);

	void fail(Error p_error, const String &p_message, const String &p_path) {
		if (error == OK) {
			error = p_error;
			message = p_message;
			variable = p_path;
		}
	}

	// The path of a value in such a nesting can have a part per level: only its start is named.
	void fail_nesting(const String &p_message, const String &p_path) {
		const String place = p_path.length() > MAX_PLACE_LENGTH ? p_path.left(MAX_PLACE_LENGTH) + "..." : p_path;
		fail(ERR_INVALID_DATA, vformat("%s, at \"%s\".", p_message, place), place);
	}

	// False: the opened value holds itself or is nested too deep, the error is set. Never inlined: `_to_plain()` calls itself up
	// to `Variant::MAX_RECURSION_DEPTH` times, and a thread may have only 1 MB of stack.
	_NO_INLINE_ bool can_open(const OpenValue &p_open, const String &p_path) {
		if (p_open.id != nullptr) {
			for (const OpenValue *open = p_open.outer; open != nullptr && open->id != nullptr; open = open->outer) {
				if (open->id == p_open.id) {
					fail_nesting("A list or dictionary holds itself", p_path);
					return false;
				}
			}
		}
		if (p_open.depth > Variant::MAX_RECURSION_DEPTH) {
			fail_nesting(vformat("The value is nested deeper than %d levels", int(Variant::MAX_RECURSION_DEPTH)), p_path);
			return false;
		}
		// Close to the limit the values are copied for a save in the background: the copy refuses what is nested too deep.
		// The parts of a Transform3D are up to three levels more.
		if (p_open.depth > Variant::MAX_RECURSION_DEPTH - 4) {
			needs_copy = true;
		}
		return true;
	}

	void warn(const String &p_kind, const String &p_name) {
		const String key = p_kind + "\n" + p_name;
		int *count = warning_counts.getptr(key);
		if (count == nullptr) {
			warning_counts[key] = 1;
			warning_order.push_back(key);
		} else {
			(*count)++;
		}
	}

	// A node that cannot be saved: a warning, with `Settings::forms` an error, because its path would be lost.
	void warn_node(const String &p_kind, const String &p_reason, const String &p_path) {
		if (settings.forms != nullptr) {
			fail(ERR_INVALID_DATA, p_reason + ". Set the variable to null, or leave it out with DataMapperOptions.selection.", p_path);
		} else {
			warn(p_kind, p_path.get_slicec('.', p_path.get_slice_count(".") - 1));
		}
	}

	// The variable stays empty: a warning, with `Settings::forms` an error, because the next save would lose the value.
	void warn_empty(const String &p_kind, const String &p_name, const String &p_value, const String &p_path) {
		if (settings.forms != nullptr) {
			fail(ERR_INVALID_DATA, vformat("\"%s\" %s.", p_value, p_kind), p_path);
		} else {
			warn(p_kind, p_name);
		}
	}

	PackedStringArray get_warnings() const {
		PackedStringArray warnings;
		for (uint32_t i = 0; i < warning_order.size(); i++) {
			if (i == MAX_WARNINGS) {
				warnings.push_back(vformat("%d more", int(warning_order.size()) - MAX_WARNINGS));
				break;
			}
			const String &key = warning_order[i];
			const int split = key.find_char('\n');
			const int count = warning_counts[key];
			warnings.push_back(vformat("variable \"%s\" %s in %d records", key.substr(split + 1), key.substr(0, split), count));
		}
		return warnings;
	}
};

struct DataMapper::TypeSpec {
	Variant::Type type = Variant::NIL;
	const PropertyInfo *declaration = nullptr; // Only for `Settings::forms`.
	StringName class_name;
	Ref<Script> script;
	const EnumEntry *enum_entry = nullptr; // Of an enum or flags, kept by the context of the call.
	// Typed Array: the elements. Typed Dictionary: the keys and the values.
	Variant::Type element_type = Variant::NIL;
	StringName element_class;
	Ref<Script> element_script;
	Variant::Type key_type = Variant::NIL;
	StringName key_class;
	Ref<Script> key_script;
};

// ---- Names, paths, selection ----

bool DataMapper::is_reserved_name(const String &p_name) {
	return p_name == "key" || p_name == "index" || p_name == "parent" || p_name == "value";
}

String DataMapper::convert_name(const String &p_name, DataMapperOptions::NameStyle p_case) {
	switch (p_case) {
		case DataMapperOptions::NAME_CASE_AS_DECLARED:
			return p_name;
		case DataMapperOptions::NAME_CASE_CAMEL:
			return p_name.to_camel_case();
		case DataMapperOptions::NAME_CASE_PASCAL:
			return p_name.to_pascal_case();
		default:
			return p_name.to_snake_case();
	}
}

static _NO_INLINE_ String _join_path(const String &p_path, const String &p_name) {
	return p_path.is_empty() ? p_name : p_path + "." + p_name;
}

static _NO_INLINE_ String _index_path(const String &p_path, int64_t p_index) {
	return vformat("%s[%d]", p_path, p_index);
}

static _NO_INLINE_ String _key_path(const String &p_path, const Variant &p_key) {
	return vformat("%s[%s]", p_path, String(p_key));
}

static String _normalize_entry(const String &p_entry) {
	Vector<String> parts = p_entry.strip_edges().split(".");
	for (int i = 0; i < parts.size(); i++) {
		parts.write[i] = parts[i].to_snake_case();
	}
	return String(".").join(parts);
}

// Whether the variable `p_name` (snake_case) is selected; `r_child` holds the entries for the variables inside it.
static bool _select(const Vector<String> &p_selection, const String &p_name, Vector<String> &r_child) {
	r_child.clear();
	if (p_selection.is_empty()) {
		return true;
	}
	bool selected = false;
	const String prefix = p_name + ".";
	for (const String &entry : p_selection) {
		if (entry == p_name) {
			r_child.clear();
			return true;
		}
		if (entry.begins_with(prefix)) {
			r_child.push_back(entry.substr(prefix.length()));
			selected = true;
		}
	}
	return selected;
}

// ---- Properties and enums ----

static bool _is_node_class(const StringName &p_class) {
	return p_class != StringName() && ClassDB::class_exists(p_class) && ClassDB::is_parent_class(p_class, SNAME("Node"));
}

static bool _is_mapped_property(const PropertyInfo &p_info) {
	if (!(p_info.usage & PROPERTY_USAGE_STORAGE) || (p_info.usage & PROPERTY_USAGE_RESOURCE_NOT_PERSISTENT)) {
		return false;
	}
	// Engine state of the base classes, not data of the class.
	return p_info.name != "script" && p_info.name != "resource_path" && p_info.name != "resource_name" && p_info.name != "resource_local_to_scene" && !p_info.name.begins_with("metadata/") && !p_info.name.begins_with("__editor");
}

// An entry of a list in the editor (`popup/item_0/text`, `theme_override_colors/font_color`): many classes store it only
// while it differs from its default.
static bool _is_unstored_entry(const PropertyInfo &p_info) {
	return (p_info.usage & PROPERTY_USAGE_EDITOR) && !(p_info.usage & (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_READ_ONLY)) && p_info.name.contains_char('/');
}

// Whether a value read for one is right for the other too. An enum gives the numbers by its names.
static bool _is_read_alike(const PropertyInfo &p_a, const PropertyInfo &p_b) {
	return p_a.type == p_b.type && (p_b.type != Variant::INT || p_b.hint != PROPERTY_HINT_ENUM || p_a.hint_string == p_b.hint_string);
}

static void _get_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties, bool p_with_unstored = false) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (_is_mapped_property(info) || (p_with_unstored && _is_unstored_entry(info))) {
			r_properties.push_back(info);
		}
	}
}

StringName DataMapper::find_variable(const Object *p_object, const StringName &p_name) {
	ERR_FAIL_NULL_V(p_object, p_name);
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (info.name == p_name) {
			return p_name;
		}
	}
	const String snake = String(p_name).to_snake_case();
	for (const PropertyInfo &info : list) {
		if (_is_mapped_property(info) && info.name.to_snake_case() == snake) {
			return info.name;
		}
	}
	return p_name;
}

static bool _dm_load_class_enum(const String &p_class_enum, LocalVector<EnumValue> &r_values) {
	const int dot = p_class_enum.rfind_char('.');
	if (dot > 0) {
		const StringName class_name = p_class_enum.substr(0, dot);
		const StringName enum_name = p_class_enum.substr(dot + 1);
		// A getter may name an enum that is not registered, such as Control.LayoutMode.
		if (ClassDB::class_exists(class_name) && ClassDB::has_enum(class_name, enum_name)) {
			List<StringName> constants;
			ClassDB::get_enum_constants(class_name, enum_name, &constants);
			for (const StringName &constant : constants) {
				bool valid = false;
				const int64_t value = ClassDB::get_integer_constant(class_name, constant, &valid);
				if (valid) {
					r_values.push_back(EnumValue(constant, value));
				}
			}
			return !r_values.is_empty();
		}
	}
	// A global enum such as Variant.Type, Error, Side or Key.
	const StringName global = p_class_enum;
	if (CoreConstants::is_global_enum(global)) {
		HashMap<StringName, int64_t> constants;
		CoreConstants::get_enum_values(global, &constants);
		for (const KeyValue<StringName, int64_t> &constant : constants) {
			r_values.push_back(EnumValue(constant.key, constant.value));
		}
		r_values.sort_custom<EnumValueValueLess>();
		return !r_values.is_empty();
	}
	return false;
}

// The enum of an integer variable, in this order: the enum the PropertyInfo names (a getter return type of an engine class is
// copied into it by DataMapper::_resolve_enum_info()), then the hint string of an enum property.
static bool _dm_get_enum_values(const PropertyInfo &p_info, LocalVector<EnumValue> &r_values) {
	if (p_info.type != Variant::INT) {
		return false;
	}
	if ((p_info.usage & PROPERTY_USAGE_CLASS_IS_ENUM) && !(p_info.usage & PROPERTY_USAGE_CLASS_IS_BITFIELD) && _dm_load_class_enum(p_info.class_name, r_values)) {
		return true;
	}
	if (p_info.hint == PROPERTY_HINT_ENUM && !p_info.hint_string.is_empty()) {
		int64_t next = 0;
		const Vector<String> entries = p_info.hint_string.split(",");
		for (const String &entry : entries) {
			String name = entry;
			int64_t value = next;
			const int colon = entry.rfind_char(':');
			if (colon >= 0 && entry.substr(colon + 1).strip_edges().is_valid_int()) {
				name = entry.substr(0, colon);
				value = entry.substr(colon + 1).strip_edges().to_int();
			}
			name = name.strip_edges();
			if (!name.is_empty()) {
				r_values.push_back(EnumValue(name, value));
			}
			next = int64_t(uint64_t(value) + 1);
		}
		return !r_values.is_empty();
	}
	return false;
}

// The written name of a constant: lower case, without the prefix (up to an underscore) that all names share.
// A GDScript enum export carries capitalized names ("Category Armor"); a space counts as an underscore.
static void _dm_short_names(const LocalVector<EnumValue> &p_values, LocalVector<String> &r_names) {
	String prefix;
	if (p_values.size() > 1) {
		prefix = p_values[0].first;
		for (const EnumValue &value : p_values) {
			int common = 0;
			while (common < prefix.length() && common < value.first.length() && prefix[common] == value.first[common]) {
				common++;
			}
			prefix = prefix.substr(0, common);
		}
		const int underscore = MAX(prefix.rfind_char('_'), prefix.rfind_char(' '));
		prefix = underscore >= 0 ? prefix.substr(0, underscore + 1) : String();
	}
	for (const EnumValue &value : p_values) {
		const String rest = value.first.substr(prefix.length());
		r_names.push_back((rest.is_empty() ? value.first : rest).to_lower().replace_char(' ', '_'));
	}
}

// Flags: PROPERTY_HINT_FLAGS or a bitfield enum, with the written names (lower case, without the shared prefix, #836).
// `p_declared`: with the names as they are declared.
static bool _dm_get_flag_values(const PropertyInfo &p_info, LocalVector<EnumValue> &r_values, bool p_declared = false) {
	if (p_info.type != Variant::INT) {
		return false;
	}
	if (p_info.usage & PROPERTY_USAGE_CLASS_IS_BITFIELD) {
		LocalVector<EnumValue> values;
		if (!_dm_load_class_enum(p_info.class_name, values)) {
			return false;
		}
		LocalVector<String> names;
		_dm_short_names(values, names);
		for (uint32_t i = 0; i < values.size(); i++) {
			r_values.push_back(EnumValue(p_declared ? values[i].first : names[i], values[i].second));
		}
		return true;
	}
	if (p_info.hint != PROPERTY_HINT_FLAGS || (p_info.usage & PROPERTY_USAGE_CLASS_IS_ENUM)) {
		return false;
	}
	int64_t flag = 1;
	for (const String &entry : p_info.hint_string.split(",")) {
		String name = entry;
		int64_t value = flag;
		const int colon = entry.rfind_char(':');
		if (colon >= 0 && entry.substr(colon + 1).strip_edges().is_valid_int()) {
			name = entry.substr(0, colon);
			value = entry.substr(colon + 1).strip_edges().to_int();
		}
		if (!name.strip_edges().is_empty()) {
			r_values.push_back(EnumValue(p_declared ? name.strip_edges() : name.strip_edges().to_lower(), value));
		}
		flag = value << 1;
	}
	return !r_values.is_empty();
}

// ---- Declarations for `Settings::forms` ----

static void _dm_set_declaration(const PropertyInfo &p_info, DataMapper::ValueForms::Variable &r_variable) {
	r_variable.type = p_info.type;
	if (p_info.type == Variant::INT) {
		r_variable.is_flags = _dm_get_flag_values(p_info, r_variable.constants, true);
		r_variable.is_enum = !r_variable.is_flags && (_dm_get_enum_values(p_info, r_variable.constants) || (p_info.usage & PROPERTY_USAGE_CLASS_IS_ENUM));
	}
}

// The declaration of the elements of a list (`p_part` 0), or of the keys (0) and values (1) of a dictionary. An export hands them
// over as `2/2:Fire:0,Ice:1`, a variable that is only stored as the name of the type.
static PropertyInfo _dm_get_element_info(const PropertyInfo *p_info, int p_part, uint32_t p_type) {
	PropertyInfo element;
	element.type = Variant::Type(p_type);
	if (p_info == nullptr || (p_info->hint != PROPERTY_HINT_TYPE_STRING && p_info->hint != PROPERTY_HINT_ARRAY_TYPE && p_info->hint != PROPERTY_HINT_DICTIONARY_TYPE)) {
		return element;
	}
	const String hint = p_info->type == Variant::DICTIONARY ? p_info->hint_string.get_slicec(';', p_part) : p_info->hint_string;
	const String type = hint.get_slicec(':', 0);
	if (type.get_slicec('/', 0).is_valid_int()) {
		element.hint = PropertyHint(type.get_slicec('/', 1).to_int());
		element.hint_string = hint.substr(type.length() + 1);
	} else if (element.type == Variant::INT && !hint.is_empty() && hint != Variant::get_type_name(Variant::INT)) {
		element.usage |= PROPERTY_USAGE_CLASS_IS_ENUM;
		element.class_name = hint.replace("::", ".");
	}
	return element;
}

// Never inlined: see `Context::can_open()`.
static _NO_INLINE_ void _dm_add_element_info(const PropertyInfo *p_info, int p_part, uint32_t p_type, LocalVector<PropertyInfo> &r_infos) {
	r_infos.push_back(_dm_get_element_info(p_info, p_part, p_type));
}

// ---- List text ----

String DataMapper::list_to_text(const Array &p_elements) {
	String text;
	for (int i = 0; i < p_elements.size(); i++) {
		const String element = String(p_elements[i]);
		if (i > 0) {
			text += ",";
		}
		if (element.is_empty() || element.contains_char(',') || element.contains_char('"') || element.begins_with(" ") || element.ends_with(" ")) {
			text += "\"" + element.replace("\"", "\"\"") + "\"";
		} else {
			text += element;
		}
	}
	return text;
}

Array DataMapper::text_to_list(const String &p_text) {
	Array out;
	if (p_text.is_empty()) {
		return out;
	}
	const int length = p_text.length();
	int i = 0;
	while (i <= length) {
		String element;
		if (i < length && p_text[i] == '"') {
			i++;
			while (i < length) {
				if (p_text[i] == '"') {
					if (i + 1 < length && p_text[i + 1] == '"') {
						element += '"';
						i += 2;
						continue;
					}
					i++;
					break;
				}
				element += p_text[i++];
			}
			while (i < length && p_text[i] != ',') {
				i++; // Characters after the closing quote are dropped.
			}
		} else {
			const int start = i;
			while (i < length && p_text[i] != ',') {
				i++;
			}
			element = p_text.substr(start, i - start).strip_edges();
		}
		out.push_back(element);
		i++; // The comma; one past the end leaves the loop.
	}
	return out;
}

// ---- Numbers and column names (#836) ----

String DataMapper::number_to_text(double p_number, bool p_single) {
	if (Math::is_nan(p_number)) {
		return "nan";
	}
	if (Math::is_inf(p_number)) {
		return p_number > 0 ? "inf" : "-inf";
	}
	String text = p_single ? String::num_scientific(float(p_number)) : String::num_scientific(p_number);
	if (text.contains_char('.') || text.contains_char('n')) {
		return text;
	}
	const int exponent = text.find_char('e');
	if (exponent >= 0) {
		return text.substr(0, exponent) + ".0" + text.substr(exponent);
	}
	return text + ".0";
}

String DataMapper::escape_name(const String &p_name) {
	if (!p_name.contains_char('.') && !p_name.contains_char('/') && !p_name.contains_char('\\')) {
		return p_name;
	}
	return p_name.replace("\\", "\\\\").replace(".", "\\.").replace("/", "\\/");
}

Vector<String> DataMapper::split_column(const String &p_column) {
	Vector<String> parts;
	String current;
	const int length = p_column.length();
	for (int i = 0; i < length; i++) {
		const char32_t c = p_column[i];
		if (c == '\\' && i + 1 < length) {
			current += p_column[++i];
		} else if (c == '.') {
			parts.push_back(current);
			current = String();
		} else {
			current += c;
		}
	}
	parts.push_back(current);
	return parts;
}

// ---- Math types ----

static int _math_count(Variant::Type p_type) {
	switch (p_type) {
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
			return 2;
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
			return 3;
		case Variant::RECT2:
		case Variant::RECT2I:
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::PLANE:
		case Variant::QUATERNION:
			return 4;
		case Variant::TRANSFORM2D:
		case Variant::AABB:
			return 6;
		case Variant::BASIS:
			return 9;
		case Variant::TRANSFORM3D:
			return 12;
		case Variant::PROJECTION:
			return 16;
		default:
			return 0;
	}
}

static bool _math_is_integer(Variant::Type p_type) {
	return p_type == Variant::VECTOR2I || p_type == Variant::VECTOR3I || p_type == Variant::VECTOR4I || p_type == Variant::RECT2I;
}

static void _set(LocalVector<double> &r_c, std::initializer_list<double> p_list) {
	r_c.clear();
	for (double d : p_list) {
		r_c.push_back(d);
	}
}

static Array _math_to_array(const Variant &p_value) {
	LocalVector<double> c;
	switch (p_value.get_type()) {
		case Variant::VECTOR2: {
			const Vector2 v = p_value;
			_set(c, { v.x, v.y });
		} break;
		case Variant::VECTOR2I: {
			const Vector2i v = p_value;
			_set(c, { double(v.x), double(v.y) });
		} break;
		case Variant::RECT2: {
			const Rect2 v = p_value;
			_set(c, { v.position.x, v.position.y, v.size.x, v.size.y });
		} break;
		case Variant::RECT2I: {
			const Rect2i v = p_value;
			_set(c, { double(v.position.x), double(v.position.y), double(v.size.x), double(v.size.y) });
		} break;
		case Variant::VECTOR3: {
			const Vector3 v = p_value;
			_set(c, { v.x, v.y, v.z });
		} break;
		case Variant::VECTOR3I: {
			const Vector3i v = p_value;
			_set(c, { double(v.x), double(v.y), double(v.z) });
		} break;
		case Variant::VECTOR4: {
			const Vector4 v = p_value;
			_set(c, { v.x, v.y, v.z, v.w });
		} break;
		case Variant::VECTOR4I: {
			const Vector4i v = p_value;
			_set(c, { double(v.x), double(v.y), double(v.z), double(v.w) });
		} break;
		case Variant::PLANE: {
			const Plane v = p_value;
			_set(c, { v.normal.x, v.normal.y, v.normal.z, v.d });
		} break;
		case Variant::QUATERNION: {
			const Quaternion v = p_value;
			_set(c, { v.x, v.y, v.z, v.w });
		} break;
		case Variant::TRANSFORM2D: {
			const Transform2D v = p_value;
			_set(c, { v.columns[0].x, v.columns[0].y, v.columns[1].x, v.columns[1].y, v.columns[2].x, v.columns[2].y });
		} break;
		case Variant::AABB: {
			const AABB v = p_value;
			_set(c, { v.position.x, v.position.y, v.position.z, v.size.x, v.size.y, v.size.z });
		} break;
		case Variant::BASIS: {
			const Basis v = p_value;
			for (int i = 0; i < 3; i++) {
				c.push_back(v.rows[0][i]);
				c.push_back(v.rows[1][i]);
				c.push_back(v.rows[2][i]);
			}
		} break;
		case Variant::TRANSFORM3D: {
			const Transform3D v = p_value;
			for (int i = 0; i < 3; i++) {
				c.push_back(v.basis.rows[0][i]);
				c.push_back(v.basis.rows[1][i]);
				c.push_back(v.basis.rows[2][i]);
			}
			c.push_back(v.origin.x);
			c.push_back(v.origin.y);
			c.push_back(v.origin.z);
		} break;
		case Variant::PROJECTION: {
			const Projection v = p_value;
			for (int i = 0; i < 4; i++) {
				c.push_back(v.columns[i].x);
				c.push_back(v.columns[i].y);
				c.push_back(v.columns[i].z);
				c.push_back(v.columns[i].w);
			}
		} break;
		default:
			break;
	}
	const bool integer = _math_is_integer(p_value.get_type());
	Array out;
	for (double d : c) {
		if (integer) {
			out.push_back(int64_t(d));
		} else {
			out.push_back(d);
		}
	}
	return out;
}

static bool _math_from_array(Variant::Type p_type, const Array &p_values, Variant &r_value) {
	const int count = _math_count(p_type);
	if (count == 0 || p_values.size() != count) {
		return false;
	}
	LocalVector<double> c;
	for (int i = 0; i < count; i++) {
		const Variant &element = p_values[i];
		if (element.get_type() == Variant::INT || element.get_type() == Variant::FLOAT) {
			c.push_back(element);
		} else if (element.get_type() == Variant::STRING && String(element).is_valid_float()) {
			c.push_back(String(element).to_float());
		} else {
			return false;
		}
	}
	switch (p_type) {
		case Variant::VECTOR2:
			r_value = Vector2(c[0], c[1]);
			break;
		case Variant::VECTOR2I:
			r_value = Vector2i(int32_t(c[0]), int32_t(c[1]));
			break;
		case Variant::RECT2:
			r_value = Rect2(c[0], c[1], c[2], c[3]);
			break;
		case Variant::RECT2I:
			r_value = Rect2i(int32_t(c[0]), int32_t(c[1]), int32_t(c[2]), int32_t(c[3]));
			break;
		case Variant::VECTOR3:
			r_value = Vector3(c[0], c[1], c[2]);
			break;
		case Variant::VECTOR3I:
			r_value = Vector3i(int32_t(c[0]), int32_t(c[1]), int32_t(c[2]));
			break;
		case Variant::VECTOR4:
			r_value = Vector4(c[0], c[1], c[2], c[3]);
			break;
		case Variant::VECTOR4I:
			r_value = Vector4i(int32_t(c[0]), int32_t(c[1]), int32_t(c[2]), int32_t(c[3]));
			break;
		case Variant::PLANE:
			r_value = Plane(c[0], c[1], c[2], c[3]);
			break;
		case Variant::QUATERNION:
			r_value = Quaternion(c[0], c[1], c[2], c[3]);
			break;
		case Variant::TRANSFORM2D:
			r_value = Transform2D(Vector2(c[0], c[1]), Vector2(c[2], c[3]), Vector2(c[4], c[5]));
			break;
		case Variant::AABB:
			r_value = AABB(Vector3(c[0], c[1], c[2]), Vector3(c[3], c[4], c[5]));
			break;
		case Variant::BASIS: {
			Basis b;
			for (int i = 0; i < 3; i++) {
				b.set_column(i, Vector3(c[i * 3], c[i * 3 + 1], c[i * 3 + 2]));
			}
			r_value = b;
		} break;
		case Variant::TRANSFORM3D: {
			Transform3D t;
			for (int i = 0; i < 3; i++) {
				t.basis.set_column(i, Vector3(c[i * 3], c[i * 3 + 1], c[i * 3 + 2]));
			}
			t.origin = Vector3(c[9], c[10], c[11]);
			r_value = t;
		} break;
		case Variant::PROJECTION: {
			Projection p;
			for (int i = 0; i < 4; i++) {
				p.columns[i] = Vector4(c[i * 4], c[i * 4 + 1], c[i * 4 + 2], c[i * 4 + 3]);
			}
			r_value = p;
		} break;
		default:
			return false;
	}
	return true;
}

// The parts of a value as the file shows them (Values-And-Rules, "Value with parts"): a record with the names of the type's own
// variables, in the order of the components of _math_to_array(). `grid_size` is { x, y }, a Rect2 has `position` and `size`.
static Vector<String> _math_part_names(Variant::Type p_type) {
	struct Group {
		const char *prefix;
		const char *axes;
	};
	Vector<Group> groups;
	switch (p_type) {
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
			groups = { { "", "xy" } };
			break;
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
			groups = { { "", "xyz" } };
			break;
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::QUATERNION:
			groups = { { "", "xyzw" } };
			break;
		case Variant::PLANE:
			groups = { { "", "xyzd" } };
			break;
		case Variant::RECT2:
		case Variant::RECT2I:
			groups = { { "position.", "xy" }, { "size.", "xy" } };
			break;
		case Variant::AABB:
			groups = { { "position.", "xyz" }, { "size.", "xyz" } };
			break;
		case Variant::TRANSFORM2D:
			groups = { { "x.", "xy" }, { "y.", "xy" }, { "origin.", "xy" } };
			break;
		case Variant::BASIS:
			groups = { { "x.", "xyz" }, { "y.", "xyz" }, { "z.", "xyz" } };
			break;
		case Variant::TRANSFORM3D:
			groups = { { "basis.x.", "xyz" }, { "basis.y.", "xyz" }, { "basis.z.", "xyz" }, { "origin.", "xyz" } };
			break;
		case Variant::PROJECTION:
			groups = { { "x.", "xyzw" }, { "y.", "xyzw" }, { "z.", "xyzw" }, { "w.", "xyzw" } };
			break;
		default:
			break;
	}
	Vector<String> names;
	for (const Group &group : groups) {
		for (const char *axis = group.axes; *axis; axis++) {
			names.push_back(String(group.prefix) + String::chr(*axis));
		}
	}
	return names;
}

static Variant _math_to_plain(const Variant &p_value) {
	const Array components = _math_to_array(p_value);
	const Vector<String> names = _math_part_names(p_value.get_type());
	Dictionary parts;
	for (int i = 0; i < names.size() && i < components.size(); i++) {
		const Vector<String> path = names[i].split(".");
		Variant node = parts;
		for (int j = 0; j < path.size() - 1; j++) {
			Dictionary level = node;
			if (!level.has(path[j])) {
				level[path[j]] = Dictionary();
			}
			node = level[path[j]];
		}
		Dictionary last = node;
		last[path[path.size() - 1]] = components[i];
	}
	return parts;
}

// Accepts the record of parts, or a list of the components in the same order.
static bool _math_from_plain(Variant::Type p_type, const Variant &p_values, Variant &r_value) {
	if (p_values.get_type() == Variant::ARRAY) {
		return _math_from_array(p_type, p_values, r_value);
	}
	if (p_values.get_type() == Variant::STRING) {
		// The element of a list in one text: the parts joined by a space (`16 0`, #836).
		Array components;
		for (const String &part : String(p_values).split(" ", false)) {
			components.push_back(part);
		}
		return _math_from_array(p_type, components, r_value);
	}
	if (p_values.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Vector<String> names = _math_part_names(p_type);
	const Dictionary parts = p_values;
	Array components;
	for (const String &name : names) {
		if (!name.contains_char('.')) {
			const Variant *part = parts.getptr(name);
			if (part == nullptr) {
				return false;
			}
			components.push_back(*part);
			continue;
		}
		Variant node = p_values;
		for (const String &segment : name.split(".")) {
			if (node.get_type() != Variant::DICTIONARY) {
				return false;
			}
			const Dictionary level = node;
			if (!level.has(segment)) {
				return false;
			}
			node = level[segment];
		}
		components.push_back(node);
	}
	return _math_from_array(p_type, components, r_value);
}

bool DataMapper::has_parts(Variant::Type p_type) {
	return _math_count(p_type) > 0;
}

bool DataMapper::has_integer_parts(Variant::Type p_type) {
	return _math_is_integer(p_type);
}

Dictionary DataMapper::get_parts(const Variant &p_value) {
	return _math_to_plain(p_value);
}

Variant DataMapper::unwrap_value_records(const Variant &p_values, const Variant &p_type) {
	if (p_type.get_type() != Variant::ARRAY || p_values.get_type() != Variant::ARRAY) {
		return p_values;
	}
	const Array type = p_type;
	if (!type.is_typed()) {
		return p_values;
	}
	const Variant::Type element = Variant::Type(type.get_typed_builtin());
	if (element == Variant::NIL || element == Variant::OBJECT || element == Variant::DICTIONARY || element == Variant::ARRAY || has_parts(element)) {
		return p_values;
	}
	const Array records = p_values;
	Array unwrapped;
	for (const Variant &record : records) {
		if (record.get_type() != Variant::DICTIONARY || Dictionary(record).size() != 1 || !Dictionary(record).has("value")) {
			return p_values; // Not all records of one value: nothing to unwrap.
		}
		unwrapped.push_back(Dictionary(record)["value"]);
	}
	return unwrapped;
}

static bool _dm_is_packed_type(Variant::Type p_type) {
	return p_type >= Variant::PACKED_BYTE_ARRAY && p_type <= Variant::PACKED_VECTOR4_ARRAY;
}

static Variant::Type _dm_packed_element_type(Variant::Type p_type) {
	switch (p_type) {
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
			return Variant::INT;
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
			return Variant::FLOAT;
		case Variant::PACKED_STRING_ARRAY:
			return Variant::STRING;
		case Variant::PACKED_VECTOR2_ARRAY:
			return Variant::VECTOR2;
		case Variant::PACKED_VECTOR3_ARRAY:
			return Variant::VECTOR3;
		case Variant::PACKED_COLOR_ARRAY:
			return Variant::COLOR;
		case Variant::PACKED_VECTOR4_ARRAY:
			return Variant::VECTOR4;
		default:
			return Variant::NIL;
	}
}

// ---- Colors ----

static Variant _dm_color_to_plain(const Color &p_color, DataMapperOptions::ColorStyle p_form) {
	// A hex code `#rrggbbaa` (alpha always) keeps 8 bits per channel; only an HDR color (a part outside 0 to 1) needs parts.
	const bool in_range = p_color.r >= 0.0f && p_color.r <= 1.0f && p_color.g >= 0.0f && p_color.g <= 1.0f &&
			p_color.b >= 0.0f && p_color.b <= 1.0f && p_color.a >= 0.0f && p_color.a <= 1.0f;
	if (p_form == DataMapperOptions::COLOR_FORM_HEX && in_range) {
		return "#" + p_color.to_html(true);
	}
	Dictionary parts;
	parts["r"] = p_color.r;
	parts["g"] = p_color.g;
	parts["b"] = p_color.b;
	parts["a"] = p_color.a;
	return parts;
}

// A color as one text: the hex code, or the parts joined by a space for a color outside 0 to 1.
static String _dm_color_to_text(const Color &p_color) {
	const Variant plain = _dm_color_to_plain(p_color, DataMapperOptions::COLOR_FORM_HEX);
	if (plain.get_type() == Variant::STRING) {
		return plain;
	}
	PackedStringArray parts;
	for (int i = 0; i < 4; i++) {
		parts.push_back(DataMapper::number_to_text(p_color[i], true));
	}
	return String(" ").join(parts);
}

static bool _plain_to_color(const Variant &p_values, Color &r_color) {
	if (p_values.get_type() == Variant::STRING || p_values.get_type() == Variant::STRING_NAME) {
		const String text = String(p_values).strip_edges();
		if (Color::html_is_valid(text)) {
			r_color = Color::html(text);
			return true;
		}
		const Color invalid(-1, -1, -1, -1);
		const Color named = Color::named(text, invalid);
		if (named != invalid) {
			r_color = named;
			return true;
		}
		// The parts in one text, as _dm_color_to_text() writes a color outside 0 to 1.
		const Vector<String> parts = text.split(" ", false);
		if (parts.size() != 4) {
			return false;
		}
		for (int i = 0; i < 4; i++) {
			if (!parts[i].is_valid_float()) {
				return false;
			}
			r_color[i] = float(parts[i].to_float());
		}
		return true;
	}
	if (p_values.get_type() == Variant::ARRAY) {
		const Array a = p_values;
		if (a.size() != 3 && a.size() != 4) {
			return false;
		}
		r_color = Color(a[0], a[1], a[2], a.size() == 4 ? float(a[3]) : 1.0f);
		return true;
	}
	if (p_values.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_values;
		if (!d.has("r") || !d.has("g") || !d.has("b")) {
			return false;
		}
		r_color = Color(d["r"], d["g"], d["b"], d.get("a", 1.0));
		return true;
	}
	return false;
}

// ---- Converters ----

bool DataMapper::_find_converter(const Ref<Script> &p_script, const StringName &p_native, Converter &r_converter) const {
	RWLockRead read(lock);
	if (native_converters.is_empty() && script_converters.is_empty()) {
		return false;
	}
	Ref<Script> script = p_script;
	StringName native = p_native;
	while (script.is_valid()) {
		const Converter *found = script_converters.getptr(script->get_instance_id());
		if (found != nullptr) {
			r_converter = *found;
			return true;
		}
		native = script->get_instance_base_type();
		script = script->get_base_script();
	}
	if (!ClassDB::class_exists(native)) {
		return false; // A class of a script that has no global name.
	}
	for (StringName c = native; c != StringName(); c = ClassDB::get_parent_class(c)) {
		const Converter *found = native_converters.getptr(c);
		if (found != nullptr) {
			r_converter = *found;
			return true;
		}
	}
	return false;
}

bool DataMapper::_find_object_converter(const Object *p_object, Converter &r_converter) const {
	Ref<Script> script = p_object->get_script();
	return _find_converter(script, p_object->get_class_name(), r_converter);
}

static Ref<Script> _load_global_script(const StringName &p_class) {
	if (p_class == StringName() || ClassDB::class_exists(p_class) || !ScriptServer::is_global_class(p_class)) {
		return Ref<Script>();
	}
	return ResourceLoader::load(ScriptServer::get_global_class_path(p_class), Script::get_class_static());
}

bool DataMapper::_find_spec_converter(const TypeSpec &p_spec, Converter &r_converter) const {
	{
		RWLockRead read(lock);
		if (native_converters.is_empty() && script_converters.is_empty()) {
			return false;
		}
	}
	// A variable names a script class only by its name (#919).
	const Ref<Script> script = p_spec.script.is_valid() ? p_spec.script : _load_global_script(p_spec.class_name);
	return _find_converter(script, p_spec.class_name, r_converter);
}

Error DataMapper::_get_converter_key(const Variant &p_type, Ref<Script> &r_script, StringName &r_native) const {
	r_script = Ref<Script>();
	r_native = StringName();
	if (p_type.get_type() == Variant::OBJECT) {
		Ref<Script> script = p_type;
		if (script.is_null()) {
			return ERR_INVALID_PARAMETER;
		}
		r_script = script;
		return OK;
	}
	if (p_type.get_type() == Variant::STRING || p_type.get_type() == Variant::STRING_NAME) {
		const StringName name = String(p_type);
		if (ClassDB::class_exists(name)) {
			r_native = name;
			return OK;
		}
		if (ScriptServer::is_global_class(name)) {
			Ref<Script> script = ResourceLoader::load(ScriptServer::get_global_class_path(name), Script::get_class_static());
			if (script.is_valid()) {
				r_script = script;
				return OK;
			}
		}
	}
	return ERR_INVALID_PARAMETER;
}

Error DataMapper::register_converter(const Variant &p_type, const Callable &p_to_values, const Callable &p_from_values) {
	ERR_FAIL_COND_V_MSG(!p_to_values.is_valid() || !p_from_values.is_valid(), ERR_INVALID_PARAMETER, "register_converter() needs two valid Callables.");
	for (const Callable *callable : { &p_to_values, &p_from_values }) {
		bool valid = false;
		const int count = callable->get_argument_count(&valid);
		ERR_FAIL_COND_V_MSG(valid && (count < 1 || count > 2), ERR_INVALID_PARAMETER, "A converter takes one or two arguments (the value and the options).");
	}
	Converter converter;
	converter.to_values = p_to_values;
	converter.from_values = p_from_values;
	const Error err = _get_converter_key(p_type, converter.script, converter.native);
	ERR_FAIL_COND_V_MSG(err != OK, err, "register_converter() needs a Script or the name of a class.");
	RWLockWrite write(lock);
	if (converter.script.is_valid()) {
		script_converters[converter.script->get_instance_id()] = converter;
	} else {
		native_converters[converter.native] = converter;
	}
	return OK;
}

bool DataMapper::unregister_converter(const Variant &p_type) {
	Ref<Script> script;
	StringName native;
	if (_get_converter_key(p_type, script, native) != OK) {
		return false;
	}
	RWLockWrite write(lock);
	if (script.is_valid()) {
		return script_converters.erase(script->get_instance_id());
	}
	return native_converters.erase(native);
}

bool DataMapper::has_converter(const Variant &p_type_or_object) const {
	Converter converter;
	const Variant::Type type = p_type_or_object.get_type();
	if (type == Variant::STRING || type == Variant::STRING_NAME) {
		Ref<Script> script;
		StringName native;
		if (_get_converter_key(p_type_or_object, script, native) != OK) {
			return false;
		}
		return _find_converter(script, native, converter);
	}
	if (type != Variant::OBJECT) {
		return false;
	}
	Object *object = p_type_or_object;
	if (object == nullptr) {
		return false;
	}
	Script *script = Object::cast_to<Script>(object);
	if (script != nullptr) {
		return _find_converter(Ref<Script>(script), StringName(), converter);
	}
	return _find_object_converter(object, converter);
}

void DataMapper::clear_converters() {
	RWLockWrite write(lock);
	native_converters.clear();
	script_converters.clear();
}

Variant DataMapper::_call_converter(const Callable &p_callable, const Variant &p_argument, Context &p_context, const String &p_path) const {
	Variant options = _get_options(p_context);
	const Variant *args[2] = { &p_argument, &options };
	bool valid = false;
	const int count = p_callable.get_argument_count(&valid);
	Variant ret;
	Callable::CallError ce;
	p_callable.callp(args, (valid && count == 1) ? 1 : 2, ret, ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		p_context.fail(ERR_SCRIPT_FAILED, "The converter failed: " + Variant::get_callable_error_text(p_callable, args, 2, ce), p_path);
		return Variant();
	}
	return ret;
}

Ref<DataMapperOptions> DataMapper::_get_options(Context &p_context) const {
	if (p_context.options.is_null()) {
		p_context.options.instantiate();
		p_context.options->set_enum_form(p_context.settings.enum_form);
		p_context.options->set_color_form(p_context.settings.color_form);
		p_context.options->set_name_case(p_context.settings.name_case);
		if (p_context.settings.selection != nullptr) {
			p_context.options->set_selection(Ref<PropertySelection>(const_cast<PropertySelection *>(p_context.settings.selection)));
		}
	}
	return p_context.options;
}

bool DataMapper::_node_hooks_ready(const Context &p_context) const {
	return node_to_path != nullptr && path_to_node != nullptr && p_context.settings.holder != nullptr && p_context.settings.holder->is_class("Node");
}

// Step 2 of the enum lookup: a variable of an engine class carries no enum in its PropertyInfo; its getter does.
// Looked up once per class and variable in a call.
static void _resolve_enum_info(const Object *p_owner, PropertyInfo &r_info, HashMap<String, String> &r_cache) {
	if (r_info.type != Variant::INT || (r_info.usage & PROPERTY_USAGE_CLASS_IS_ENUM) || r_info.hint == PROPERTY_HINT_NODE_TYPE) {
		return;
	}
	const StringName owner_class = p_owner->get_class_name();
	if (!ClassDB::class_exists(owner_class)) {
		return;
	}
	const String key = String(owner_class) + "." + r_info.name;
	String *cached = r_cache.getptr(key);
	if (cached == nullptr) {
		String found;
		for (StringName c = owner_class; c != StringName() && found.is_empty(); c = ClassDB::get_parent_class(c)) {
			const StringName getter = ClassDB::get_property_getter(c, r_info.name);
			if (getter == StringName()) {
				continue;
			}
			const MethodBind *bind = ClassDB::get_method(c, getter);
			if (bind != nullptr) {
				const PropertyInfo ret = bind->get_return_info();
				if (ret.usage & PROPERTY_USAGE_CLASS_IS_ENUM) {
					found = ret.class_name;
				}
			}
			break;
		}
		cached = &r_cache.insert(key, found)->value;
	}
	if (!cached->is_empty()) {
		r_info.usage |= PROPERTY_USAGE_CLASS_IS_ENUM;
		r_info.class_name = *cached;
	}
}

void DataMapper::get_mapped_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties) {
	HashMap<String, String> cache;
	LocalVector<PropertyInfo> properties;
	_get_properties(p_object, properties);
	for (PropertyInfo info : properties) {
		_resolve_enum_info(p_object, info, cache);
		r_properties.push_back(info);
	}
}

void DataMapper::get_stored_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties) {
	_get_properties(p_object, r_properties);
}

void DataMapper::resolve_enum_info(const Object *p_owner, PropertyInfo &r_info, HashMap<String, String> &r_cache) {
	_resolve_enum_info(p_owner, r_info, r_cache);
}

const LocalVector<String> &EnumEntry::get_names() const {
	if (names.is_empty() && !is_flags) {
		_dm_short_names(values, names);
	}
	return names;
}

const EnumEntry *DataMapper::Context::get_enum(const PropertyInfo &p_info) {
	if (p_info.type != Variant::INT || (!(p_info.usage & (PROPERTY_USAGE_CLASS_IS_ENUM | PROPERTY_USAGE_CLASS_IS_BITFIELD)) && p_info.hint != PROPERTY_HINT_ENUM && p_info.hint != PROPERTY_HINT_FLAGS)) {
		return nullptr;
	}
	EnumEntry &entry = enums[p_info];
	if (entry.values.is_empty()) {
		entry.is_flags = _dm_get_flag_values(p_info, entry.values);
		if (!entry.is_flags) {
			_dm_get_enum_values(p_info, entry.values);
		}
	}
	return entry.values.is_empty() ? nullptr : &entry;
}

bool DataMapper::get_enum_names(const PropertyInfo &p_info, PackedStringArray &r_names, PackedInt64Array &r_values) {
	LocalVector<EnumValue> values;
	if (_dm_get_flag_values(p_info, values)) {
		for (const EnumValue &value : values) {
			r_names.push_back(value.first);
			r_values.push_back(value.second);
		}
		return true;
	}
	if (!_dm_get_enum_values(p_info, values)) {
		return false;
	}
	LocalVector<String> names;
	_dm_short_names(values, names);
	for (uint32_t i = 0; i < values.size(); i++) {
		r_names.push_back(names[i]);
		r_values.push_back(values[i].second);
	}
	return true;
}

// ---- Values to plain ----

// True: the object is no record of its variables. It is a path, the result of a converter, or an error.
_NO_INLINE_ bool DataMapper::_object_as_value(Object *p_object, Context &p_context, const String &p_path, Variant &r_plain) const {
	const ObjectID id = p_object->get_instance_id();
	for (const ObjectID &open : p_context.stack) {
		if (open == id) {
			p_context.fail(ERR_CYCLIC_LINK, "An object holds itself.", p_path);
			return true;
		}
	}
	// A node below the top-level object is written as a path (the top-level node of a call is mapped like any object).
	if (!p_context.stack.is_empty() && p_object->is_class("Node")) {
		if (_node_hooks_ready(p_context)) {
			const String path = node_to_path(p_context.settings.holder, p_object);
			if (path.is_empty()) {
				p_context.warn_node("is a node without an anchor", "This node has no path from the saved node, such as a node outside of the scene tree", p_path);
			}
			r_plain = path;
			return true;
		}
		p_context.warn_node("is a node and has no path hook", "The path of this node has no start: only a node that is saved on its own gives one, not one in a list or another object", p_path);
		r_plain = String();
		return true;
	}
	Converter converter;
	if (_find_object_converter(p_object, converter)) {
		p_context.needs_copy = true; // It may return a dictionary the game still uses.
		p_context.stack.push_back(id);
		r_plain = _call_converter(converter.to_values, Variant(p_object), p_context, p_path);
		p_context.stack.resize(p_context.stack.size() - 1);
		return true;
	}
	// A resource with a file below the top-level object is written as its path (#836).
	if (!p_context.stack.is_empty()) {
		const Resource *resource = Object::cast_to<Resource>(p_object);
		if (resource != nullptr && !resource->is_built_in()) {
			r_plain = resource->get_path();
			return true;
		}
	}
	return false;
}

// False: the variable is not selected, or its name is taken (an error).
_NO_INLINE_ bool DataMapper::_open_variable(const Object *p_object, PropertyInfo &r_info, const Dictionary &p_record, Context &p_context, String &r_path, const Vector<String> &p_selection, String &r_name, Vector<String> &r_child) const {
	_resolve_enum_info(p_object, r_info, p_context.enum_class_cache);
	if (!p_selection.is_empty() && !_select(p_selection, p_context.get_snake_name(r_info.name), r_child)) {
		return false;
	}
	r_name = p_context.get_written_name(r_info.name);
	r_path = _join_path(r_path, r_name);
	if (p_record.has(r_name)) {
		p_context.fail(ERR_DUPLICATE_SYMBOL, vformat("The variable name \"%s\" collides with another variable.", r_name), r_path);
		return false;
	}
	return true;
}

Variant DataMapper::_object_to_plain(Object *p_object, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	Variant plain;
	if (_object_as_value(p_object, p_context, p_path, plain)) {
		return plain;
	}
	const OpenValue open(p_context.innermost, nullptr);
	if (!p_context.can_open(open, p_path)) {
		return Variant();
	}
	p_context.stack.push_back(p_object->get_instance_id());
	p_context.objects++;
	const Object *outer_owner = p_context.owner;
	p_context.owner = p_object;
	LocalVector<PropertyInfo> properties;
	_get_properties(p_object, properties);
	Dictionary out;
	for (PropertyInfo &info : properties) {
		String name;
		String path = p_path;
		Vector<String> child;
		if (_open_variable(p_object, info, out, p_context, path, p_selection, name, child)) {
			plain = _to_plain(p_object->get(info.name), &info, p_context, path, child);
			out[name] = plain;
		}
		if (p_context.failed()) {
			break;
		}
	}
	if (p_context.settings.forms != nullptr) {
		p_context.settings.forms->write_object(p_object, p_path, out);
	}
	p_context.owner = outer_owner;
	p_context.stack.resize(p_context.stack.size() - 1);
	return out;
}

// A value with parts in one text: the parts joined by a space (`16 0`).
static String _dm_parts_text(const Variant &p_value) {
	const Array components = _math_to_array(p_value);
	const bool integer = DataMapper::has_integer_parts(p_value.get_type());
	PackedStringArray parts;
	for (int i = 0; i < components.size(); i++) {
		parts.push_back(integer ? String::num_int64(components[i]) : DataMapper::number_to_text(components[i], sizeof(real_t) == sizeof(float)));
	}
	return String(" ").join(parts);
}

// A list of values with parts in one text: the parts joined by a space, the values by `,` (`0 0,16 0`, #836).
static bool _dm_parts_list_text(const Array &p_source, String &r_text) {
	if (p_source.is_empty()) {
		return false;
	}
	Array elements;
	for (int i = 0; i < p_source.size(); i++) {
		const Variant &value = p_source[i];
		if (_math_count(value.get_type()) == 0) {
			return false;
		}
		elements.push_back(_dm_parts_text(value));
	}
	r_text = DataMapper::list_to_text(elements);
	return true;
}

// Whether no element is a container: only then a list is written as one text.
static bool _dm_is_simple_list(const Array &p_list) {
	for (int i = 0; i < p_list.size(); i++) {
		const Variant::Type type = p_list[i].get_type();
		if (type == Variant::ARRAY || type == Variant::DICTIONARY || type == Variant::OBJECT) {
			return false;
		}
	}
	return true;
}

// Only with `Settings::forms`. True: `Context::formed` is finished, or the call failed.
_NO_INLINE_ bool DataMapper::_write_form(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path) const {
	p_context.formed = p_value;
	ValueForms::Variable variable;
	if (p_info != nullptr) {
		_dm_set_declaration(*p_info, variable);
	}
	variable.owner = p_context.owner;
	variable.depth = p_context.innermost != nullptr ? p_context.innermost->depth + 1 : 1; // The value itself counts too.
	String error;
	const bool finished = p_context.settings.forms->write_value(p_context.formed, variable, error);
	if (!error.is_empty()) {
		p_context.fail(ERR_INVALID_DATA, error, p_path);
	}
	return finished || p_context.failed();
}

static _NO_INLINE_ String _dm_bytes_text(const PackedByteArray &p_bytes) {
	return CryptoCore::b64_encode_str(p_bytes.ptr(), p_bytes.size());
}

// A list in a format that holds no lists: one text, if all elements are simple or all have parts.
static _NO_INLINE_ Variant _dm_list_or_text(const Array &p_source, const Array &p_plain) {
	String parts_text;
	if (_dm_parts_list_text(p_source, parts_text)) {
		return parts_text;
	}
	return _dm_is_simple_list(p_plain) ? Variant(DataMapper::list_to_text(p_plain)) : Variant(p_plain);
}

// The steps of the recursion are small functions of their own: each level of the value costs their stack.
Variant DataMapper::_to_plain(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	if (p_context.settings.forms != nullptr && _write_form(p_value, p_info, p_context, p_path)) {
		return p_context.formed;
	}
	switch (p_value.get_type()) {
		case Variant::ARRAY:
			return _list_to_plain(p_value, p_info, p_context, p_path, p_selection);
		case Variant::DICTIONARY:
			return _dictionary_to_plain(p_value, p_info, p_context, p_path, p_selection);
		case Variant::OBJECT: {
			Object *object = p_value;
			if (object == nullptr) {
				return Variant();
			}
			return _object_to_plain(object, p_context, p_path, p_selection);
		}
		default:
			return _simple_to_plain(p_value, p_info, p_context, p_path, p_selection);
	}
}

_NO_INLINE_ Variant DataMapper::_list_to_plain(const Array &p_source, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	const OpenValue open(p_context.innermost, p_source.id());
	if (!p_context.can_open(open, p_path)) {
		return Variant();
	}
	LocalVector<PropertyInfo> infos; // Only with `Settings::forms`: of the elements.
	if (p_context.settings.forms != nullptr) {
		_dm_add_element_info(p_info, 0, p_source.get_typed_builtin(), infos);
	}
	Array out;
	for (int i = 0; i < p_source.size(); i++) {
		if (p_context.settings.table && p_source[i].get_type() == Variant::PACKED_BYTE_ARRAY) {
			out.push_back(_dm_bytes_text(p_source[i])); // The list is one text.
			continue;
		}
		out.push_back(_to_plain(p_source[i], infos.ptr(), p_context, _index_path(p_path, i), p_selection));
		if (p_context.failed()) {
			return Variant();
		}
	}
	if (p_context.settings.forms != nullptr) {
		p_context.settings.forms->write_list(out, p_path);
	}
	return p_context.settings.text ? _dm_list_or_text(p_source, out) : Variant(out);
}

_NO_INLINE_ Variant DataMapper::_dictionary_to_plain(const Dictionary &p_source, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	const OpenValue open(p_context.innermost, p_source.id());
	if (!p_context.can_open(open, p_path)) {
		return Variant();
	}
	LocalVector<PropertyInfo> infos; // Only with `Settings::forms`: of the keys and of the values.
	if (p_context.settings.forms != nullptr) {
		_dm_add_element_info(p_info, 0, p_source.get_typed_key_builtin(), infos);
		_dm_add_element_info(p_info, 1, p_source.get_typed_value_builtin(), infos);
	}
	Dictionary out;
	for (const Variant &key : p_source.get_key_list()) {
		const String key_path = _key_path(p_path, key);
		const Variant plain_key = infos.is_empty() && (key.get_type() == Variant::STRING || key.get_type() == Variant::INT) ? key : _key_to_plain(key, infos.ptr(), p_context, key_path, p_selection);
		if (!infos.is_empty() && out.has(plain_key)) {
			p_context.fail(ERR_INVALID_DATA, "Two keys of the map become the same key.", key_path);
			return Variant();
		}
		out[plain_key] = _to_plain(p_source[key], infos.is_empty() ? nullptr : &infos[1], p_context, key_path, p_selection);
		if (p_context.failed()) {
			return Variant();
		}
	}
	return out;
}

_NO_INLINE_ Variant DataMapper::_key_to_plain(const Variant &p_key, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	if (p_context.settings.forms != nullptr) { // A key keeps its kind.
		return _to_plain(p_key, p_info, p_context, p_path, p_selection);
	}
	const Settings settings = p_context.settings;
	p_context.settings.keep_bytes = false; // A key is text in every format.
	p_context.settings.keep_dates = false;
	const Variant plain = _to_plain(p_key, nullptr, p_context, p_path, p_selection);
	p_context.settings = settings;
	return plain.get_type() == Variant::STRING || plain.get_type() == Variant::INT ? plain : Variant(String(p_key));
}

// Everything but a list, a dictionary and an object.
_NO_INLINE_ Variant DataMapper::_simple_to_plain(const Variant &p_value, const PropertyInfo *p_info, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	const Variant::Type type = p_value.get_type();
	switch (type) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::FLOAT:
		case Variant::STRING:
			return p_value;
		case Variant::INT: {
			const EnumEntry *entry = p_info != nullptr && p_context.settings.enum_form == DataMapperOptions::ENUM_FORM_NAME ? p_context.get_enum(*p_info) : nullptr;
			if (entry == nullptr) {
				return p_value;
			}
			const LocalVector<EnumValue> &values = entry->values;
			if (entry->is_flags) {
				// Flags: the names of the set bits; a bit without a name keeps the number.
				int64_t rest = p_value;
				Array names;
				for (const EnumValue &flag : values) {
					if (flag.second != 0 && (rest & flag.second) == flag.second) {
						names.push_back(flag.first);
						rest &= ~flag.second;
					}
				}
				if (rest == 0) {
					return p_context.settings.text ? Variant(list_to_text(names)) : Variant(names);
				}
				return p_value;
			}
			const LocalVector<String> &names = entry->get_names();
			const int64_t number = p_value;
			for (uint32_t i = 0; i < values.size(); i++) {
				if (values[i].second == number) {
					for (uint32_t j = 0; j < names.size(); j++) {
						if (j != i && values[j].second != number && names[j] == names[i]) {
							p_context.fail(ERR_DUPLICATE_SYMBOL, vformat("The enum names \"%s\" and \"%s\" collide.", values[i].first, values[j].first), p_path);
							return Variant();
						}
					}
					return names[i];
				}
			}
			return p_value;
		}
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return String(p_value);
		case Variant::COLOR:
			return p_context.settings.table ? Variant(_dm_color_to_text(p_value)) : _dm_color_to_plain(p_value, p_context.settings.color_form);
		case Variant::TIME_SPAN:
			return TimeSpan(p_value).to_text();
		case Variant::DATE_TIME:
			if (p_context.settings.keep_dates) {
				return p_value;
			}
			return DateTime(p_value).to_text(DateTime::UTC); // The same text on every device.
		default:
			break;
	}
	if (_math_count(type) > 0) {
		return p_context.settings.table ? Variant(_dm_parts_text(p_value)) : _math_to_plain(p_value);
	}
	if (type == Variant::PACKED_BYTE_ARRAY) {
		if (p_context.settings.table) {
			return p_value;
		}
		const PackedByteArray bytes = p_value;
		if (p_context.settings.keep_bytes) {
			return bytes; // Not `p_value`: the array of the game may change while another thread writes this one.
		}
		return CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
	}
	if (_dm_is_packed_type(type)) {
		const Array source = p_value;
		Array out;
		for (int i = 0; i < source.size(); i++) {
			out.push_back(_to_plain(source[i], nullptr, p_context, _index_path(p_path, i), p_selection));
		}
		String parts_text;
		if (p_context.settings.text && _dm_parts_list_text(source, parts_text)) {
			return parts_text;
		}
		if (p_context.settings.text) {
			return list_to_text(out);
		}
		return out;
	}
	p_context.fail(ERR_INVALID_DATA, vformat("A value of type %s is not data.", Variant::get_type_name(type)), p_path);
	return Variant();
}

// ---- Plain to values ----

static void _spec_element_from_array(const Array &p_array, Variant::Type &r_type, StringName &r_class, Ref<Script> &r_script) {
	r_type = Variant::Type(p_array.get_typed_builtin());
	r_class = p_array.get_typed_class_name();
	r_script = p_array.get_typed_script();
}

static void _parse_container_hint(const String &p_hint, Variant::Type &r_type, StringName &r_class) {
	String hint = p_hint;
	const int colon = hint.find_char(':');
	if (hint.contains("/") && colon >= 0) {
		const Variant::Type type = Variant::Type(hint.get_slicec('/', 0).to_int());
		r_type = type;
		if (type == Variant::OBJECT) {
			r_class = hint.substr(colon + 1);
		}
		return;
	}
	const Variant::Type type = Variant::get_type_by_name(hint);
	if (type != Variant::VARIANT_MAX && type != Variant::NIL) {
		r_type = type;
	} else if (!hint.is_empty()) {
		r_type = Variant::OBJECT;
		r_class = hint;
	}
}

// The type of a variable: its declaration, refined by the typed container it already holds.
static void _make_spec(const PropertyInfo &p_info, const Variant &p_current, Variant::Type &r_type, StringName &r_class, Ref<Script> &r_script, Variant::Type &r_element, StringName &r_element_class, Ref<Script> &r_element_script, Variant::Type &r_key, StringName &r_key_class, Ref<Script> &r_key_script) {
	r_type = p_info.type;
	if (r_type == Variant::OBJECT) {
		r_class = (p_info.hint == PROPERTY_HINT_RESOURCE_TYPE || p_info.hint == PROPERTY_HINT_NODE_TYPE) ? StringName(p_info.hint_string.get_slicec(',', 0)) : p_info.class_name;
		if (r_class == StringName()) {
			r_class = p_info.class_name;
		}
	} else if (r_type == Variant::ARRAY) {
		if (p_current.get_type() == Variant::ARRAY && Array(p_current).is_typed()) {
			_spec_element_from_array(p_current, r_element, r_element_class, r_element_script);
		} else if (p_info.hint == PROPERTY_HINT_ARRAY_TYPE) {
			_parse_container_hint(p_info.hint_string, r_element, r_element_class);
		}
	} else if (r_type == Variant::DICTIONARY && p_current.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_current;
		r_key = Variant::Type(d.get_typed_key_builtin());
		r_key_class = d.get_typed_key_class_name();
		r_key_script = d.get_typed_key_script();
		r_element = Variant::Type(d.get_typed_value_builtin());
		r_element_class = d.get_typed_value_class_name();
		r_element_script = d.get_typed_value_script();
	}
}

Variant DataMapper::_object_from_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	if (p_values.get_type() == Variant::NIL) {
		return Variant();
	}
	if (p_values.get_type() == Variant::OBJECT) {
		return p_values;
	}
	if ((p_values.get_type() == Variant::STRING || p_values.get_type() == Variant::STRING_NAME) && String(p_values).is_empty()) {
		return Variant(); // An empty cell of a flat format (#836).
	}
	if (p_values.get_type() == Variant::STRING && _is_node_class(p_spec.class_name) && _node_hooks_ready(p_context)) {
		Object *node = path_to_node(p_context.settings.holder, p_values);
		if (node == nullptr) {
			p_context.warn_empty("has no node at its path", p_path.get_slicec('.', p_path.get_slice_count(".") - 1), p_values, p_path);
			return Variant();
		}
		if (!node->is_class(p_spec.class_name)) {
			p_context.warn_empty("is a node of another class", p_path.get_slicec('.', p_path.get_slice_count(".") - 1), p_values, p_path);
		}
		return node;
	}
	if (p_context.settings.forms != nullptr && p_values.get_type() == Variant::STRING && _is_node_class(p_spec.class_name)) {
		p_context.fail(ERR_INVALID_DATA, "The path of a node has no start here: only a node that is loaded on its own gives one, not one in a list or another object. Leave the variable out with DataMapperOptions.selection.", p_path);
		return Variant();
	}
	Converter converter;
	if (p_context.converters && _find_spec_converter(p_spec, converter)) {
		return _call_converter(converter.from_values, p_values, p_context, p_path);
	}
	if (p_values.get_type() == Variant::STRING || p_values.get_type() == Variant::STRING_NAME) {
		// A resource with a file is read from its path (#836).
		const String path = p_values;
		const Ref<Script> path_script = p_spec.script.is_valid() ? p_spec.script : _load_global_script(p_spec.class_name);
		const StringName native = path_script.is_valid() ? path_script->get_instance_base_type() : p_spec.class_name;
		const bool resource = native == StringName() ? (path.begins_with("res://") || path.begins_with("user://")) : ClassDB::is_parent_class(native, SNAME("Resource"));
		if (resource) {
			const String variable = p_path.get_slicec('.', p_path.get_slice_count(".") - 1);
			if (!ResourceLoader::exists(path)) {
				p_context.warn_empty("has no file at its path", variable, path, p_path);
				return Variant();
			}
			Ref<Resource> loaded = ResourceLoader::load(path);
			if (loaded.is_null()) {
				p_context.warn_empty("has no file at its path", variable, path, p_path);
				return Variant();
			}
			if (native != StringName() && !loaded->is_class(native)) {
				p_context.warn_empty("is a resource of another class", variable, path, p_path);
				return Variant();
			}
			return loaded;
		}
	}
	if (p_values.get_type() != Variant::DICTIONARY) {
		p_context.fail(ERR_INVALID_DATA, "An object needs a dictionary of values.", p_path);
		return Variant();
	}
	Ref<Script> script = p_spec.script;
	StringName native = p_spec.class_name;
	if (script.is_null()) {
		script = _load_global_script(native);
	}
	if (script.is_valid()) {
		if (script->is_abstract()) {
			p_context.fail(ERR_INVALID_PARAMETER, vformat("The script \"%s\" is abstract.", script->get_path()), p_path);
			return Variant();
		}
		native = script->get_instance_base_type();
	}
	if (native == StringName() || !ClassDB::class_exists(native) || !ClassDB::can_instantiate(native)) {
		p_context.fail(ERR_INVALID_PARAMETER, vformat("Can't create an object of type \"%s\".", native), p_path);
		return Variant();
	}
	Object *object = ClassDB::instantiate(native);
	if (object == nullptr) {
		p_context.fail(ERR_INVALID_PARAMETER, vformat("Can't create an object of type \"%s\".", native), p_path);
		return Variant();
	}
	// Hold the reference before the script runs its initializer, else a Variant of self frees the object.
	RefCounted *counted = Object::cast_to<RefCounted>(object);
	Ref<RefCounted> holder_ref;
	if (counted != nullptr) {
		holder_ref = Ref<RefCounted>(counted);
	}
	if (script.is_valid()) {
		object->set_script(script);
	}
	_populate(object, p_values, p_context, p_path, p_selection);
	if (p_context.failed()) {
		if (counted == nullptr) {
			memdelete(object);
		}
		return Variant();
	}
	if (counted != nullptr) {
		return holder_ref;
	}
	return object;
}

// False: the fields do not fit, the error is set.
bool DataMapper::_open_record(Dictionary &r_fields, Context &p_context, const String &p_path) const {
	if (p_context.settings.open_record == nullptr) {
		return true;
	}
	const String reason = p_context.settings.open_record(r_fields);
	if (!reason.is_empty()) {
		p_context.fail(ERR_INVALID_DATA, reason, p_path);
	}
	return reason.is_empty();
}

void DataMapper::_populate(Object *p_object, const Dictionary &p_values, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	Dictionary fields = p_values;
	if (!_open_record(fields, p_context, p_path)) {
		return;
	}
	ValueForms *forms = p_context.settings.forms;
	const Object *outer_owner = p_context.owner;
	p_context.owner = p_object;
	p_context.objects++;
	LocalVector<PropertyInfo> properties;
	_get_properties(p_object, properties);
	HashMap<String, Variant> by_name; // With `forms` by the exact name: the save has to write the same one.
	HashSet<String> used;
	for (const Variant &key : fields.get_key_list()) {
		const String name = String(key);
		if (name.begins_with("$")) {
			if (p_context.settings.open_record != nullptr) {
				p_context.warn("unknown", name);
			}
			continue; // Markers of 0.3.2 files.
		}
		by_name[forms != nullptr ? name : p_context.get_snake_name(name)] = fields[key];
	}
	// A value such as `shader` or `item_count` brings variables that were not there before: the list is taken again while
	// values are left and the last look set one. Names with a `/` keep their place in the order, but another value may change their type: they are
	// read again when it did, or when they failed.
	HashMap<String, PropertyInfo> entries;
	int values_left = by_name.size();
	bool first_look = true;
	bool changed = false;
	for (uint32_t i = 0;; i++) {
		if (i == properties.size()) {
			if (first_look ? (values_left <= 0 && entries.is_empty()) : (values_left <= 0 || !changed)) {
				break;
			}
			first_look = false;
			changed = false;
			properties.clear();
			_get_properties(p_object, properties, true);
			if (properties.is_empty()) {
				break;
			}
			i = 0;
		}
		PropertyInfo info = properties[i];
		_resolve_enum_info(p_object, info, p_context.enum_class_cache);
		const String snake = p_context.get_snake_name(info.name);
		const String written_name = forms != nullptr ? p_context.get_written_name(info.name) : snake;
		Vector<String> child;
		if (!_select(p_selection, snake, child)) {
			if (first_look && by_name.has(written_name)) {
				values_left--;
			}
			continue;
		}
		const bool entry_now = first_look && snake.contains_char('/');
		bool again = false; // Read before, by another type.
		bool was_there = first_look;
		if (entry_now) {
			entries[snake] = info;
			if (!by_name.has(written_name)) {
				continue; // Another value may take it away, so it is not missing yet.
			}
		} else if (!first_look) {
			const PropertyInfo *before = entries.getptr(snake);
			again = used.has(written_name);
			if (again && (before == nullptr || _is_read_alike(*before, info))) {
				continue;
			}
			was_there = before != nullptr && before->type == info.type;
			entries.erase(snake); // At most once again, so it always ends.
		}
		const Variant *found = by_name.getptr(written_name);
		if (found == nullptr) {
			if (!(info.usage & PROPERTY_USAGE_STORAGE)) {
				continue;
			}
			used.insert(written_name); // Warned about once, not once per look.
			// A null variable stays null: YAML, TOML and XML have no null and leave the variable out (#879).
			const Variant current = p_object->get(info.name);
			if (current.get_type() != Variant::NIL && !(current.get_type() == Variant::OBJECT && current.get_validated_object() == nullptr)) {
				p_context.warn("missing", snake);
			}
			continue;
		}
		used.insert(written_name);
		if (!again) {
			values_left--;
		}
		TypeSpec spec;
		spec.declaration = &info;
		_make_spec(info, p_object->get(info.name), spec.type, spec.class_name, spec.script, spec.element_type, spec.element_class, spec.element_script, spec.key_type, spec.key_class, spec.key_script);
		spec.enum_entry = p_context.get_enum(info);
		const bool node_variable = (info.type == Variant::OBJECT && info.hint == PROPERTY_HINT_NODE_TYPE) || (info.type == Variant::ARRAY && spec.element_type == Variant::OBJECT && _is_node_class(spec.element_class));
		if (forms == nullptr && node_variable && !_node_hooks_ready(p_context)) {
			p_context.warn("is a node and has no path hook", snake);
			continue; // Left unchanged.
		}
		const Variant converted = _from_plain(*found, spec, p_context, _join_path(p_path, snake), child);
		if (p_context.failed()) {
			if (was_there && !again && !entry_now) {
				p_context.owner = outer_owner; // The object around this one may go on.
				return;
			}
			p_context.error = OK;
			p_context.message = String();
			p_context.variable = String();
			if (entry_now) {
				used.erase(written_name); // The next look decides.
				values_left++;
			} else {
				// The variable is new or has another type now: only its value is lost, never the object.
				p_context.warn("does not fit its type", snake);
			}
			continue;
		}
		if (again) {
			const Variant current = p_object->get(info.name);
			if (current.get_type() == converted.get_type() && current == converted) {
				continue;
			}
		}
		p_object->set(info.name, converted);
		changed = true;
	}
	Dictionary unknown;
	for (const KeyValue<String, Variant> &entry : by_name) {
		if (used.has(entry.key)) {
			continue;
		}
		if (forms != nullptr) {
			unknown[entry.key] = entry.value;
			p_context.warn("unknown", entry.key.to_snake_case()); // Kept for the next save, but no variable of the class.
		} else {
			p_context.warn("unknown", entry.key);
		}
	}
	if (forms != nullptr) {
		String error;
		forms->read_object(p_object, p_values, unknown, error);
		if (!error.is_empty()) {
			p_context.fail(ERR_INVALID_DATA, error, p_path);
		}
	}
	p_context.owner = outer_owner;
}

static bool _plain_to_int(const Variant &p_values, int64_t &r_value) {
	switch (p_values.get_type()) {
		case Variant::INT:
			r_value = p_values;
			return true;
		case Variant::FLOAT: {
			const double d = p_values;
			if (d != Math::floor(d)) {
				return false;
			}
			r_value = int64_t(d);
			return true;
		}
		case Variant::BOOL:
			r_value = bool(p_values) ? 1 : 0;
			return true;
		case Variant::STRING: {
			const String text = String(p_values).strip_edges();
			if (!text.is_valid_int()) {
				return false;
			}
			r_value = text.to_int();
			return true;
		}
		default:
			return false;
	}
}

Variant DataMapper::_from_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	if (p_context.settings.forms == nullptr || p_spec.type == Variant::NIL) {
		return _convert_plain(p_values, p_spec, p_context, p_path, p_selection);
	}
	Converter converter;
	if (p_spec.type == Variant::OBJECT && _find_spec_converter(p_spec, converter)) {
		return _convert_plain(p_values, p_spec, p_context, p_path, p_selection); // It gets the value as it is and decides itself.
	}
	ValueForms::Variable variable;
	if (p_spec.declaration != nullptr) {
		_dm_set_declaration(*p_spec.declaration, variable);
	}
	variable.type = p_spec.type;
	variable.key_type = p_spec.key_type;
	variable.element_type = p_spec.element_type;
	variable.owner = p_context.owner;
	Variant values = p_values;
	String error;
	p_context.settings.forms->read_value(values, variable, error);
	if (!error.is_empty()) {
		p_context.fail(ERR_INVALID_DATA, error, p_path);
		return Variant();
	}
	return _convert_plain(values, p_spec, p_context, p_path, p_selection);
}

Variant DataMapper::_convert_plain(const Variant &p_values, const TypeSpec &p_spec, Context &p_context, const String &p_path, const Vector<String> &p_selection) const {
	const bool has_forms = p_context.settings.forms != nullptr;
	const Variant::Type type = p_spec.type;
	if (type == Variant::NIL) {
		return p_values;
	}
	const Variant::Type value_type = p_values.get_type();
	if (value_type == Variant::NIL && type != Variant::OBJECT) {
		Variant out;
		Callable::CallError ce;
		Variant::construct(type, out, nullptr, 0, ce);
		return out;
	}
	// A value that already has the declared type (a typed table cell) stays as it is; lists, records and objects convert their parts.
	if (value_type == type && type != Variant::ARRAY && type != Variant::DICTIONARY && type != Variant::OBJECT) {
		return p_values;
	}
	if (type == Variant::OBJECT && value_type == Variant::OBJECT && p_spec.script.is_null() && !p_spec.class_name.is_empty()) {
		const Object *object = p_values.get_validated_object();
		if (object != nullptr && object->is_class(p_spec.class_name)) {
			return p_values;
		}
	}
	if (value_type == Variant::DICTIONARY && type != Variant::DICTIONARY && type != Variant::OBJECT) {
		Dictionary fields = p_values;
		if (!_open_record(fields, p_context, p_path)) {
			return Variant();
		}
	}
	switch (type) {
		case Variant::BOOL: {
			if (value_type == Variant::BOOL) {
				return p_values;
			}
			if (value_type == Variant::STRING) {
				const String text = String(p_values).strip_edges().to_lower();
				if (text == "true" || text == "1") {
					return true;
				}
				if (text == "false" || text == "0") {
					return false;
				}
			}
			int64_t number = 0;
			if (value_type != Variant::STRING && _plain_to_int(p_values, number)) {
				return number != 0;
			}
			break;
		}
		case Variant::INT: {
			if (p_spec.enum_entry != nullptr && p_spec.enum_entry->is_flags && (value_type == Variant::ARRAY || ((value_type == Variant::STRING || value_type == Variant::STRING_NAME) && !String(p_values).strip_edges().is_valid_int()))) {
				// Flags: a list of names (or numbers), or the same as one text.
				const Array names = value_type == Variant::ARRAY ? Array(p_values) : text_to_list(p_values);
				int64_t number = 0;
				for (int i = 0; i < names.size(); i++) {
					int64_t bits = 0;
					if (names[i].get_type() != Variant::STRING && _plain_to_int(names[i], bits)) {
						number |= bits;
						continue;
					}
					const String name = String(names[i]).strip_edges();
					if (name.is_valid_int()) {
						number |= name.to_int();
						continue;
					}
					bool found = false;
					for (const EnumValue &flag : p_spec.enum_entry->values) {
						if (flag.first == name.to_lower() || flag.first.to_snake_case() == name.to_snake_case()) {
							number |= flag.second;
							found = true;
							break;
						}
					}
					if (!found) {
						p_context.fail(ERR_INVALID_DATA, vformat("\"%s\" is not a name of the flags.", name), p_path);
						return Variant();
					}
				}
				return number;
			}
			if (p_spec.enum_entry != nullptr && !p_spec.enum_entry->is_flags && (value_type == Variant::STRING || value_type == Variant::STRING_NAME)) {
				const String name = String(p_values).strip_edges();
				const LocalVector<EnumValue> &enum_values = p_spec.enum_entry->values;
				const LocalVector<String> &short_names = p_spec.enum_entry->get_names();
				const String lower = name.to_lower().replace_char(' ', '_');
				for (uint32_t i = 0; i < enum_values.size(); i++) {
					if (enum_values[i].first == name || short_names[i] == lower || enum_values[i].first.to_lower().replace_char(' ', '_') == lower) {
						return enum_values[i].second;
					}
				}
				const String normalized = name.to_snake_case();
				for (uint32_t i = 0; i < enum_values.size(); i++) {
					if (short_names[i].to_snake_case() == normalized) {
						return enum_values[i].second;
					}
				}
				if (lower == "max" && !name.is_valid_int()) {
					// Count constants are never written; reading "max" gives the number of the constant, if there is one.
					for (const EnumValue &value : enum_values) {
						if (value.first.to_lower().ends_with("max")) {
							return value.second;
						}
					}
				}
				if (!name.is_valid_int()) {
					p_context.fail(ERR_INVALID_DATA, vformat("\"%s\" is not a name of the enum.", name), p_path);
					return Variant();
				}
			}
			int64_t number = 0;
			if (_plain_to_int(p_values, number)) {
				return number;
			}
			break;
		}
		case Variant::FLOAT: {
			if (value_type == Variant::INT || value_type == Variant::FLOAT) {
				return double(p_values);
			}
			if (value_type == Variant::STRING && String(p_values).strip_edges().is_valid_float()) {
				return String(p_values).strip_edges().to_float();
			}
			break;
		}
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH: {
			if (value_type == Variant::DICTIONARY || value_type == Variant::ARRAY || value_type == Variant::OBJECT) {
				break;
			}
			// A format with types of its own gives these as they are: their printed form is not their value.
			if (p_context.settings.open_record != nullptr && (value_type == Variant::PACKED_BYTE_ARRAY || value_type == Variant::DATE_TIME)) {
				break;
			}
			const String text = String(p_values);
			if (type == Variant::STRING_NAME) {
				return StringName(text);
			}
			if (type == Variant::NODE_PATH) {
				return NodePath(text);
			}
			return text;
		}
		case Variant::COLOR: {
			Color color;
			if (_plain_to_color(p_values, color)) {
				return color;
			}
			break;
		}
		case Variant::TIME_SPAN: {
			if (value_type != Variant::STRING && value_type != Variant::STRING_NAME) {
				break;
			}
			TimeSpan span;
			if (!TimeSpan::try_from_text(p_values, span)) {
				p_context.fail(ERR_INVALID_DATA, vformat("\"%s\" is not a TimeSpan. The form is [-][days.]hours:minutes:seconds[.fraction].", String(p_values)), p_path);
				return Variant();
			}
			return span;
		}
		case Variant::DATE_TIME: {
			if (value_type != Variant::STRING && value_type != Variant::STRING_NAME) {
				break;
			}
			DateTime date;
			if (!DateTime::try_from_text(p_values, date)) {
				p_context.fail(ERR_INVALID_DATA, vformat("\"%s\" is not a DateTime. The form is 2026-12-24T17:30:00Z.", String(p_values)), p_path);
				return Variant();
			}
			return date;
		}
		case Variant::ARRAY: {
			// A list of simple values may come as one text; the variable being a list is the only reason to split. A packed
			// array is the typed cell of a list: a DataLayout stores an `Array[String]` as PackedStringArray. Bytes are no list.
			const bool is_packed_list = _dm_is_packed_type(value_type) && value_type != Variant::PACKED_BYTE_ARRAY;
			if (value_type != Variant::ARRAY && value_type != Variant::STRING && !is_packed_list) {
				break;
			}
			const Array source = value_type == Variant::STRING ? text_to_list(p_values) : Array(p_values);
			Array out;
			if (p_spec.element_type != Variant::NIL) {
				out.set_typed(p_spec.element_type, p_spec.element_class, p_spec.element_script);
			}
			TypeSpec element;
			element.type = p_spec.element_type;
			element.class_name = p_spec.element_class;
			element.script = p_spec.element_script;
			const PropertyInfo element_info = has_forms ? _dm_get_element_info(p_spec.declaration, 0, element.type) : PropertyInfo();
			element.declaration = &element_info;
			for (int i = 0; i < source.size(); i++) {
				const Variant converted = _from_plain(source[i], element, p_context, _index_path(p_path, i), p_selection);
				if (p_context.failed()) {
					return Variant();
				}
				out.push_back(converted);
				if (out.size() == i) { // An object of another class, from a converter.
					p_context.fail(ERR_INVALID_DATA, "The value does not fit the type of the list.", _index_path(p_path, i));
					return Variant();
				}
			}
			return out;
		}
		case Variant::DICTIONARY: {
			if (value_type != Variant::DICTIONARY) {
				break;
			}
			const Dictionary source = p_values;
			Dictionary out;
			if (p_spec.key_type != Variant::NIL || p_spec.element_type != Variant::NIL) {
				out.set_typed(p_spec.key_type, p_spec.key_class, p_spec.key_script, p_spec.element_type, p_spec.element_class, p_spec.element_script);
			}
			TypeSpec key_spec;
			key_spec.type = p_spec.key_type;
			key_spec.class_name = p_spec.key_class;
			key_spec.script = p_spec.key_script;
			TypeSpec element;
			element.type = p_spec.element_type;
			element.class_name = p_spec.element_class;
			element.script = p_spec.element_script;
			const PropertyInfo key_info = has_forms ? _dm_get_element_info(p_spec.declaration, 0, key_spec.type) : PropertyInfo();
			const PropertyInfo element_info = has_forms ? _dm_get_element_info(p_spec.declaration, 1, element.type) : PropertyInfo();
			key_spec.declaration = &key_info;
			element.declaration = &element_info;
			for (const Variant &key : source.get_key_list()) {
				const String key_path = vformat("%s[%s]", p_path, String(key));
				const Variant converted_key = _from_plain(key, key_spec, p_context, key_path, p_selection);
				const Variant converted = _from_plain(source[key], element, p_context, key_path, p_selection);
				if (p_context.failed()) {
					return Variant();
				}
				if (has_forms && out.has(converted_key)) {
					p_context.fail(ERR_INVALID_DATA, "Two keys of the map become the same key.", key_path);
					return Variant();
				}
				if (!out.set(converted_key, converted)) { // An object of another class, from a converter.
					p_context.fail(ERR_INVALID_DATA, "The value does not fit the type of the dictionary.", key_path);
					return Variant();
				}
			}
			return out;
		}
		case Variant::OBJECT:
			return _object_from_plain(p_values, p_spec, p_context, p_path, p_selection);
		default: {
			if (_math_count(type) > 0) {
				Variant out;
				if (_math_from_plain(type, p_values, out)) {
					return out;
				}
				break;
			}
			if (type == Variant::PACKED_BYTE_ARRAY && value_type == Variant::STRING) {
				const CharString base64 = String(p_values).strip_edges().utf8();
				PackedByteArray bytes;
				bytes.resize(base64.length());
				size_t length = 0;
				if (CryptoCore::b64_decode(bytes.ptrw(), bytes.size(), &length, (const uint8_t *)base64.get_data(), base64.length()) != OK) {
					p_context.fail(ERR_INVALID_DATA, "The text is no Base64.", p_path);
					return Variant();
				}
				bytes.resize(length);
				return bytes;
			}
			if (_dm_is_packed_type(type) && (value_type == Variant::ARRAY || value_type == Variant::STRING)) {
				TypeSpec element;
				element.type = _dm_packed_element_type(type);
				const Array source = value_type == Variant::STRING ? text_to_list(p_values) : Array(p_values);
				Array converted;
				for (int i = 0; i < source.size(); i++) {
					converted.push_back(_from_plain(source[i], element, p_context, _index_path(p_path, i), p_selection));
					if (p_context.failed()) {
						return Variant();
					}
				}
				Variant out;
				const Variant packed_source = converted;
				const Variant *args[1] = { &packed_source };
				Callable::CallError ce;
				Variant::construct(type, out, args, 1, ce);
				return out;
			}
			p_context.fail(ERR_INVALID_DATA, vformat("A value of type %s is not data.", Variant::get_type_name(type)), p_path);
			return Variant();
		}
	}
	p_context.fail(ERR_INVALID_DATA, vformat("The value does not convert to %s.", Variant::get_type_name(type)), p_path);
	return Variant();
}

// ---- Shape of a type in a flat format (#836) ----

static Dictionary _dm_parts_shape(Variant::Type p_type) {
	Dictionary shape;
	for (const String &name : _math_part_names(p_type)) {
		const Vector<String> path = name.split(".");
		Dictionary level = shape;
		for (int i = 0; i < path.size() - 1; i++) {
			if (!level.has(path[i])) {
				level[path[i]] = Dictionary();
			}
			level = level[path[i]];
		}
		level[path[path.size() - 1]] = Variant();
	}
	return shape;
}

Variant::Type DataMapper::get_table_type(Variant::Type p_type) {
	switch (p_type) {
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::PACKED_BYTE_ARRAY:
			return p_type;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
		case Variant::COLOR:
		case Variant::TIME_SPAN:
		case Variant::DATE_TIME:
		case Variant::ARRAY:
			return Variant::STRING;
		default:
			return _math_count(p_type) > 0 || _dm_is_packed_type(p_type) ? Variant::STRING : Variant::NIL;
	}
}

// One column of a shape: null, or its type with `Settings::table`.
static Variant _dm_column_shape(const DataMapper::Settings &p_settings, Variant::Type p_type) {
	return p_settings.table && p_type != Variant::NIL ? Variant(int(p_type)) : Variant();
}

// The variables of an object, in its order. The class of `p_object` is in `r_open`.
Dictionary DataMapper::_object_shape(const Object *p_object, Context &p_context, HashSet<String> &r_open, const Vector<String> &p_selection) const {
	Dictionary shape;
	p_context.objects++;
	LocalVector<PropertyInfo> properties;
	_get_properties(p_object, properties);
	for (PropertyInfo info : properties) {
		_resolve_enum_info(p_object, info, p_context.enum_class_cache);
		Vector<String> child;
		if (!p_selection.is_empty() && !_select(p_selection, p_context.get_snake_name(info.name), child)) {
			continue;
		}
		TypeSpec variable;
		_make_spec(info, p_object->get(info.name), variable.type, variable.class_name, variable.script, variable.element_type, variable.element_class, variable.element_script, variable.key_type, variable.key_class, variable.key_script);
		variable.enum_entry = p_context.get_enum(info);
		shape[p_context.get_written_name(info.name)] = _shape(variable, p_context, r_open, child, false);
	}
	return shape;
}

Variant DataMapper::_shape(const TypeSpec &p_spec, Context &p_context, HashSet<String> &r_open, const Vector<String> &p_selection, bool p_top) const {
	switch (p_spec.type) {
		case Variant::OBJECT:
			break;
		case Variant::DICTIONARY:
			return Dictionary(); // A record whose parts are its keys.
		case Variant::ARRAY: {
			if (p_spec.element_type != Variant::OBJECT) {
				return _dm_column_shape(p_context.settings, Variant::STRING); // A list of simple values is one text.
			}
			TypeSpec element;
			element.type = Variant::OBJECT;
			element.class_name = p_spec.element_class;
			element.script = p_spec.element_script;
			const Variant inner = _shape(element, p_context, r_open, p_selection, false);
			if (inner.get_type() != Variant::DICTIONARY) {
				return _dm_column_shape(p_context.settings, Variant::STRING);
			}
			Array list;
			list.push_back(inner);
			return list;
		}
		default: {
			if (!p_context.settings.table) {
				return _math_count(p_spec.type) > 0 ? Variant(_dm_parts_shape(p_spec.type)) : Variant();
			}
			const bool names = p_context.settings.enum_form == DataMapperOptions::ENUM_FORM_NAME && p_spec.enum_entry != nullptr;
			return _dm_column_shape(p_context.settings, names ? Variant::STRING : get_table_type(p_spec.type));
		}
	}
	Converter converter;
	if (_find_spec_converter(p_spec, converter)) {
		return Variant(); // A converter decides its plain values.
	}
	if (_is_node_class(p_spec.class_name)) {
		return _dm_column_shape(p_context.settings, Variant::STRING); // A node is its path.
	}
	TypeSpec spec;
	spec.type = Variant::OBJECT;
	spec.class_name = p_spec.class_name;
	spec.script = p_spec.script.is_valid() ? p_spec.script : _load_global_script(p_spec.class_name);
	if (spec.script.is_null() && (!p_top || spec.class_name == StringName())) {
		return Variant(); // An engine resource below the top is written as its path, one without a file as a record.
	}
	const String key = spec.script.is_valid() ? itos(spec.script->get_instance_id()) : String(spec.class_name);
	if (r_open.has(key)) {
		return Dictionary(); // A class inside itself: the parts of the inner one are not known.
	}
	r_open.insert(key);
	Context quiet;
	quiet.settings = p_context.settings;
	const Variant made = _object_from_plain(Dictionary(), spec, quiet, "", Vector<String>());
	Object *object = made.get_validated_object();
	Dictionary shape;
	if (object != nullptr) {
		shape = _object_shape(object, p_context, r_open, p_selection);
		if (Object::cast_to<RefCounted>(object) == nullptr) {
			memdelete(object);
		}
	}
	r_open.erase(key);
	return shape;
}

Variant DataMapper::get_object_shape(const Object *p_object, const Settings &p_settings) const {
	ERR_FAIL_NULL_V(p_object, Variant());
	Converter converter;
	if (_find_object_converter(p_object, converter)) {
		return Variant();
	}
	Context context;
	context.settings = p_settings;
	if (p_settings.selection != nullptr) {
		for (const String &entry : p_settings.selection->get_properties()) {
			if (!entry.strip_edges().is_empty()) {
				context.root_selection.push_back(_normalize_entry(entry));
			}
		}
	}
	const Ref<Script> script = p_object->get_script();
	HashSet<String> open;
	open.insert(script.is_valid() ? itos(script->get_instance_id()) : String(p_object->get_class_name()));
	return _object_shape(p_object, context, open, context.root_selection);
}

Variant DataMapper::get_shape(const Variant &p_type, const Settings &p_settings) const {
	Context context;
	context.settings = p_settings;
	if (p_settings.selection != nullptr) {
		for (const String &entry : p_settings.selection->get_properties()) {
			if (!entry.strip_edges().is_empty()) {
				context.root_selection.push_back(_normalize_entry(entry));
			}
		}
	}
	TypeSpec spec;
	if (!_resolve_type(p_type, spec, context)) {
		return Variant();
	}
	if (spec.type == Variant::ARRAY) {
		if (spec.element_type != Variant::OBJECT) {
			return Variant();
		}
		spec.type = Variant::OBJECT;
		spec.class_name = spec.element_class;
		spec.script = spec.element_script;
	}
	HashSet<String> open;
	return _shape(spec, context, open, context.root_selection, true);
}

// ---- Calls ----

DataMapper::Settings DataMapper::get_project_settings() const {
	{
		RWLockRead read(lock);
		if (project_defaults_valid) {
			return project_settings;
		}
	}
	DataMapper *self = const_cast<DataMapper *>(this);
	// The mapper is created before ProjectSettings, so the connection happens on first use.
	ProjectSettings *project = ProjectSettings::get_singleton();
	if (project != nullptr && !project->is_connected("settings_changed", callable_mp(self, &DataMapper::_settings_changed))) {
		project->connect("settings_changed", callable_mp(self, &DataMapper::_settings_changed));
	}
	Ref<DataMapperOptions> defaults = DataMapperOptions::create_from_project_settings();
	RWLockWrite write(self->lock);
	self->project_defaults = defaults;
	self->project_settings.enum_form = defaults->get_enum_form();
	self->project_settings.color_form = defaults->get_color_form();
	self->project_settings.name_case = defaults->get_name_case();
	self->project_settings.selection = nullptr;
	self->project_defaults_valid = true;
	return project_settings;
}

void DataMapper::_settings_changed() {
	RWLockWrite write(lock);
	project_defaults_valid = false;
}

void DataMapper::_init_context(Context &r_context, const Ref<DataMapperOptions> &p_options) const {
	if (p_options.is_valid()) {
		r_context.options = p_options;
		r_context.settings.enum_form = p_options->get_enum_form();
		r_context.settings.color_form = p_options->get_color_form();
		r_context.settings.name_case = p_options->get_name_case();
		r_context.settings.selection = p_options->get_selection().ptr();
	} else {
		r_context.settings = get_project_settings();
	}
	if (r_context.settings.selection != nullptr) {
		for (const String &entry : r_context.settings.selection->get_properties()) {
			if (!entry.strip_edges().is_empty()) {
				r_context.root_selection.push_back(_normalize_entry(entry));
			}
		}
	}
}

void DataMapper::_finish(Context &p_context, const Variant &p_value, DataResult *r_result) const {
	if (r_result != nullptr) {
		r_result->set_data(p_context.failed() ? Variant() : p_value, p_context.error, p_context.message, p_context.variable, p_context.get_warnings());
	}
}

bool DataMapper::_resolve_type(const Variant &p_type, TypeSpec &r_spec, Context &p_context) const {
	switch (p_type.get_type()) {
		case Variant::NIL:
			return true;
		case Variant::INT: {
			const int64_t type = p_type;
			if (type < 0 || type >= Variant::VARIANT_MAX) {
				break;
			}
			r_spec.type = Variant::Type(type);
			return true;
		}
		case Variant::STRING:
		case Variant::STRING_NAME: {
			const StringName name = String(p_type);
			r_spec.type = Variant::OBJECT;
			r_spec.class_name = name;
			if (ClassDB::class_exists(name)) {
				return true;
			}
			r_spec.script = _load_global_script(name);
			if (r_spec.script.is_valid()) {
				return true;
			}
			break;
		}
		case Variant::ARRAY: {
			const Array proto = p_type;
			r_spec.type = Variant::ARRAY;
			_spec_element_from_array(proto, r_spec.element_type, r_spec.element_class, r_spec.element_script);
			return true;
		}
		case Variant::DICTIONARY: {
			const Dictionary proto = p_type;
			r_spec.type = Variant::DICTIONARY;
			r_spec.key_type = Variant::Type(proto.get_typed_key_builtin());
			r_spec.key_class = proto.get_typed_key_class_name();
			r_spec.key_script = proto.get_typed_key_script();
			r_spec.element_type = Variant::Type(proto.get_typed_value_builtin());
			r_spec.element_class = proto.get_typed_value_class_name();
			r_spec.element_script = proto.get_typed_value_script();
			return true;
		}
		case Variant::OBJECT: {
			Ref<Script> script = p_type;
			if (script.is_valid()) {
				r_spec.type = Variant::OBJECT;
				r_spec.script = script;
				r_spec.class_name = script->get_instance_base_type();
				return true;
			}
			break;
		}
		default:
			break;
	}
	p_context.fail(ERR_INVALID_PARAMETER, "The type is not a script class, a class name, a Variant.Type or a typed target.", "");
	return false;
}

Ref<DataResult> DataMapper::_run_to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options, bool *r_needs_copy, bool p_keep_bytes, bool p_keep_dates, ValueForms *p_forms) const {
	Context context;
	_init_context(context, p_options);
	context.settings.keep_bytes = p_keep_bytes;
	context.settings.keep_dates = p_keep_dates;
	context.settings.forms = p_forms;
	if (context.settings.holder == nullptr && p_value.get_type() == Variant::OBJECT) {
		context.settings.holder = p_value;
	}
	const Variant values = _to_plain(p_value, nullptr, context, "", context.root_selection);
	if (r_needs_copy != nullptr) {
		*r_needs_copy = context.needs_copy;
	}
	Ref<DataResult> result;
	result.instantiate();
	_finish(context, values, result.ptr());
	return result;
}

Ref<DataResult> DataMapper::_run_from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, ValueForms *p_forms, String (*p_open_record)(Dictionary &)) const {
	Context context;
	_init_context(context, p_options);
	context.settings.forms = p_forms;
	context.settings.open_record = p_open_record;
	Ref<DataResult> result;
	result.instantiate();
	TypeSpec spec;
	Variant value;
	if (_resolve_type(p_type, spec, context)) {
		value = _from_plain(p_values, spec, context, "", context.root_selection);
	}
	_finish(context, value, result.ptr());
	return result;
}

Ref<DataResult> DataMapper::try_make_object(const Variant &p_type) const {
	Context context;
	context.converters = false;
	Ref<DataResult> result;
	result.instantiate();
	TypeSpec spec;
	Variant value;
	if (_resolve_type(p_type, spec, context)) {
		value = _from_plain(Dictionary(), spec, context, "", Vector<String>());
	}
	_finish(context, value, result.ptr());
	return result;
}

Ref<DataResult> DataMapper::_run_from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, ValueForms *p_forms, String (*p_open_record)(Dictionary &)) const {
	Context context;
	_init_context(context, p_options);
	context.settings.forms = p_forms;
	context.settings.open_record = p_open_record;
	Ref<DataResult> result;
	result.instantiate();
	switch (p_target.get_type()) {
		case Variant::ARRAY: {
			TypeSpec spec;
			_resolve_type(p_target, spec, context);
			Array target = p_target;
			const Variant converted = _from_plain(p_values, spec, context, "", context.root_selection);
			if (!context.failed()) {
				target.clear();
				target.append_array(converted);
			}
		} break;
		case Variant::DICTIONARY: {
			TypeSpec spec;
			_resolve_type(p_target, spec, context);
			Dictionary target = p_target;
			const Variant converted = _from_plain(p_values, spec, context, "", context.root_selection);
			if (!context.failed()) {
				target.clear();
				target.merge(converted);
			}
		} break;
		case Variant::OBJECT: {
			Object *object = p_target;
			Converter converter;
			if (object == nullptr) {
				context.fail(ERR_INVALID_PARAMETER, "The target is null.", "");
			} else if (_find_object_converter(object, converter)) {
				context.fail(ERR_UNAVAILABLE, "The class of the target has a converter; use from_values().", "");
			} else if (p_values.get_type() != Variant::DICTIONARY) {
				context.fail(ERR_INVALID_DATA, "An object needs a dictionary of values.", "");
			} else {
				if (context.settings.holder == nullptr) {
					context.settings.holder = object;
				}
				_populate(object, p_values, context, "", context.root_selection);
			}
		} break;
		default:
			context.fail(ERR_INVALID_PARAMETER, "The target is not an Array, a Dictionary or an Object.", "");
			break;
	}
	_finish(context, p_target, result.ptr());
	return result;
}

Variant DataMapper::_result_or_print(const Ref<DataResult> &p_result) const {
	if (!p_result->is_ok()) {
		ERR_PRINT(vformat("DataMapper: %s%s", p_result->get_error_message(), p_result->get_error_variable().is_empty() ? String() : vformat(" (variable \"%s\")", p_result->get_error_variable())));
		return Variant();
	}
	return p_result->get_value();
}

Variant DataMapper::to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options) const {
	return _result_or_print(_run_to_values(p_value, p_options));
}

Ref<DataResult> DataMapper::try_to_values(const Variant &p_value, const Ref<DataMapperOptions> &p_options) const {
	return _run_to_values(p_value, p_options);
}

Ref<DataResult> DataMapper::to_values_for_save(const Variant &p_value, const Ref<DataMapperOptions> &p_options, bool &r_needs_copy, bool p_keep_bytes, bool p_keep_dates, ValueForms *p_forms) const {
	return _run_to_values(p_value, p_options, &r_needs_copy, p_keep_bytes, p_keep_dates, p_forms);
}

Ref<DataResult> DataMapper::try_from_forms(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, ValueForms &r_forms) const {
	return _run_from_values(p_values, p_type, p_options, &r_forms);
}

Ref<DataResult> DataMapper::try_from_forms_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, ValueForms &r_forms) const {
	return _run_from_values_into(p_values, p_target, p_options, &r_forms);
}

Variant DataMapper::from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options) const {
	return _result_or_print(_run_from_values(p_values, p_type, p_options));
}

Ref<DataResult> DataMapper::try_from_values(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options) const {
	return _run_from_values(p_values, p_type, p_options);
}

Error DataMapper::from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options) const {
	const Ref<DataResult> result = _run_from_values_into(p_values, p_target, p_options);
	_result_or_print(result);
	return result->get_error();
}

Ref<DataResult> DataMapper::try_from_values_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options) const {
	return _run_from_values_into(p_values, p_target, p_options);
}

Ref<DataResult> DataMapper::from_values_for_load(const Variant &p_values, const Variant &p_type, const Ref<DataMapperOptions> &p_options, String (*p_open_record)(Dictionary &)) const {
	return _run_from_values(p_values, p_type, p_options, nullptr, p_open_record);
}

Ref<DataResult> DataMapper::from_values_for_load_into(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_options, String (*p_open_record)(Dictionary &)) const {
	return _run_from_values_into(p_values, p_target, p_options, nullptr, p_open_record);
}

// A value whose plain form is the value itself (#838: NodeRecords calls the two below once per variable of every node).
static bool _is_plain_as_is(Variant::Type p_type) {
	return p_type == Variant::NIL || p_type == Variant::BOOL || p_type == Variant::FLOAT || p_type == Variant::STRING;
}

Variant DataMapper::value_to_plain(const Variant &p_value, const PropertyInfo &p_info, const Settings &p_settings, const String &p_path, DataResult *r_result) const {
	if (_is_plain_as_is(p_value.get_type())) {
		if (r_result != nullptr) {
			r_result->set_data(p_value, OK, String(), String(), PackedStringArray());
		}
		return p_value;
	}
	Context context;
	context.settings = p_settings;
	if (context.settings.holder == nullptr && p_value.get_type() == Variant::OBJECT) {
		context.settings.holder = p_value;
	} else if (context.settings.holder != nullptr && p_value.get_type() == Variant::OBJECT && p_value.get_validated_object() != context.settings.holder) {
		// The value is a variable of the holder: a node in it is a path, a resource with a file its path (#838).
		context.stack.push_back(context.settings.holder->get_instance_id());
	}
	if (p_settings.selection != nullptr) {
		for (const String &entry : p_settings.selection->get_properties()) {
			context.root_selection.push_back(_normalize_entry(entry));
		}
	}
	const Variant values = _to_plain(p_value, &p_info, context, p_path, context.root_selection);
	_finish(context, values, r_result);
	return context.failed() ? Variant() : values;
}

Variant DataMapper::plain_to_value(const Variant &p_values, const PropertyInfo &p_info, const Settings &p_settings, const String &p_path, DataResult *r_result) const {
	// A plain value of the declared type reads back as it is (an integer also for an enum or flags variable).
	if (p_values.get_type() == p_info.type && (p_info.type == Variant::INT || (_is_plain_as_is(p_info.type) && p_info.type != Variant::NIL))) {
		if (r_result != nullptr) {
			r_result->set_data(p_values, OK, String(), String(), PackedStringArray());
		}
		return p_values;
	}
	Context context;
	context.settings = p_settings;
	if (p_settings.selection != nullptr) {
		for (const String &entry : p_settings.selection->get_properties()) {
			context.root_selection.push_back(_normalize_entry(entry));
		}
	}
	TypeSpec spec;
	_make_spec(p_info, Variant(), spec.type, spec.class_name, spec.script, spec.element_type, spec.element_class, spec.element_script, spec.key_type, spec.key_class, spec.key_script);
	spec.enum_entry = context.get_enum(p_info);
	const Variant value = _from_plain(p_values, spec, context, p_path, context.root_selection);
	_finish(context, value, r_result);
	return context.failed() ? Variant() : value;
}

DataMapper *DataMapper::get_singleton() {
	return singleton;
}

void DataMapper::_bind_methods() {
	ClassDB::bind_method(D_METHOD("to_values", "value", "options"), &DataMapper::to_values, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("try_to_values", "value", "options"), &DataMapper::try_to_values, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("from_values", "values", "type", "options"), &DataMapper::from_values, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("try_from_values", "values", "type", "options"), &DataMapper::try_from_values, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("from_values_into", "values", "target", "options"), &DataMapper::from_values_into, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("try_from_values_into", "values", "target", "options"), &DataMapper::try_from_values_into, DEFVAL(Ref<DataMapperOptions>()));
	ClassDB::bind_method(D_METHOD("register_converter", "type", "to_values", "from_values"), &DataMapper::register_converter);
	ClassDB::bind_method(D_METHOD("unregister_converter", "type"), &DataMapper::unregister_converter);
	ClassDB::bind_method(D_METHOD("has_converter", "type_or_object"), &DataMapper::has_converter);
	ClassDB::bind_method(D_METHOD("values_to_tables", "values", "table_name", "key"), static_cast<Dictionary (DataMapper::*)(const Variant &, const String &, const String &) const>(&DataMapper::values_to_tables), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("tables_to_values", "tables", "table_name", "key"), &DataMapper::tables_to_values, DEFVAL(String()));
}

DataMapper::DataMapper() {
	singleton = this;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		settings->connect("settings_changed", callable_mp(this, &DataMapper::_settings_changed));
	}
}

DataMapper::~DataMapper() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp(this, &DataMapper::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp(this, &DataMapper::_settings_changed));
	}
	clear_converters();
	singleton = nullptr;
}
