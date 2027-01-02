/**************************************************************************/
/*  ron_forms.cpp                                                         */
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

#include "ron_forms.h"

#include "ron_emitter.h"
#include "ron_marks.h"

#include "core/object/script_language.h"

#include <cmath>

// The value as RON for a message, only its start when it is long.
static String _ron_describe(const Variant &p_value) {
	static constexpr int MAX_LENGTH = 40;
	String text;
	if (RONEmitter().write(p_value, text) != OK) {
		return Variant::get_type_name(p_value.get_type());
	}
	const int line_end = text.find_char('\n');
	if (line_end < 0 && text.length() <= MAX_LENGTH) {
		return text;
	}
	return text.substr(0, line_end < 0 ? MAX_LENGTH : MIN(line_end, MAX_LENGTH)) + "...";
}

static constexpr const char *RON_UNTYPED_VARIABLE = "A variable without a type takes it.";

static String _ron_refuse(const Variant &p_value, Variant::Type p_type) {
	return vformat("%s does not fit into the type %s: a save could not write it back. ", _ron_describe(p_value), Variant::get_type_name(p_type)) + RON_UNTYPED_VARIABLE;
}

static String _ron_refuse_spelling(const String &p_text, const String &p_written, const String &p_way_out) {
	return vformat("%s would be saved as %s. %s", p_text, p_written, p_way_out);
}

// What stands behind a mark of the value, null without it.
static const Variant *_ron_get_marked(const Variant &p_value, const char *p_mark) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value).getptr(p_mark) : nullptr;
}

// The values of a tuple without a name.
static bool _ron_get_tuple(const Variant &p_value, Array &r_values) {
	const Variant *name = _ron_get_marked(p_value, RONMarks::TUPLE);
	if (name == nullptr || !String(*name).is_empty()) {
		return false;
	}
	r_values = Dictionary(p_value)[RONMarks::VALUES];
	return true;
}

static bool _ron_is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

// A whole number without its point, `f32` and `i32` both take it. `p_single`: a part of a vector, 0.3 stays 0.3.
static Variant _ron_get_number(const Variant &p_number, bool p_single) {
	static constexpr double MAX_EXACT = 9007199254740992.0; // 2^53.
	if (p_number.get_type() != Variant::FLOAT) {
		return p_number;
	}
	const double number = p_number;
	if (!Math::is_finite(number)) {
		return p_number;
	}
	if (number == Math::floor(number) && Math::abs(number) <= MAX_EXACT && !(number == 0.0 && std::signbit(number))) {
		return int64_t(number);
	}
	return p_single ? DataMapper::number_to_text(number, true).to_float() : number;
}

static constexpr bool RON_IS_REAL_SINGLE = sizeof(real_t) == sizeof(float);

RONForms::RONForms(const Ref<RONOptions> &p_options, uint32_t p_extensions) :
		extensions(p_extensions),
		vector_form(p_options->get_vector_form()),
		enum_case(p_options->get_enum_case()) {
	const Ref<DataMapperOptions> mapping = p_options->get_mapping();
	enum_form = mapping->get_enum_form();
	color_form = mapping->get_color_form();
	name_case = mapping->get_name_case();
}

struct RONCase {
	DataMapperOptions::NameStyle value;
	const char *name;
};

// In the order a message proposes them.
static constexpr RONCase RON_CASES[] = {
	{ DataMapperOptions::NAME_CASE_PASCAL, "NAME_CASE_PASCAL" },
	{ DataMapperOptions::NAME_CASE_AS_DECLARED, "NAME_CASE_AS_DECLARED" },
	{ DataMapperOptions::NAME_CASE_SNAKE, "NAME_CASE_SNAKE" },
	{ DataMapperOptions::NAME_CASE_CAMEL, "NAME_CASE_CAMEL" },
};

// ---- Enums ----

// GDScript hands `MOVE_LEFT` over as `Move Left`; every other language and the engine as it is declared.
static String _ron_get_constant_name(const String &p_declared, DataMapperOptions::NameStyle p_case, const Object *p_owner) {
	if (p_case != DataMapperOptions::NAME_CASE_AS_DECLARED) {
		return DataMapper::convert_name(p_declared, p_case);
	}
	const Ref<Script> script = p_owner != nullptr ? Ref<Script>(p_owner->get_script()) : Ref<Script>();
	const ScriptLanguage *language = script.is_valid() ? script->get_language() : nullptr;
	return language != nullptr && language->get_name() == "GDScript" ? p_declared.replace_char(' ', '_').to_upper() : p_declared;
}

static String _ron_get_value_name(const DataMapper::ValueForms::Variable &p_variable, int64_t p_value, DataMapperOptions::NameStyle p_case) {
	for (const Pair<String, int64_t> &constant : p_variable.constants) {
		if (constant.second == p_value) {
			return _ron_get_constant_name(constant.first, p_case, p_variable.owner);
		}
	}
	return String();
}

// The constant with this name in this spelling, and only if its value gives the same name again. Null: none.
static const Pair<String, int64_t> *_ron_find_constant(const DataMapper::ValueForms::Variable &p_variable, const String &p_name, DataMapperOptions::NameStyle p_case) {
	for (const Pair<String, int64_t> &constant : p_variable.constants) {
		if (_ron_get_constant_name(constant.first, p_case, p_variable.owner) == p_name) {
			return _ron_get_value_name(p_variable, constant.second, p_case) == p_name ? &constant : nullptr;
		}
	}
	return nullptr;
}

static String _ron_get_unknown_names_error() {
	return "The names of this enum are not known. In GDScript its variable needs @export, or no type.";
}

// Why this name is not taken, with the spelling that would take it.
static String _ron_refuse_name(const DataMapper::ValueForms::Variable &p_variable, const String &p_name, DataMapperOptions::NameStyle p_case) {
	if (p_variable.constants.is_empty()) {
		return _ron_get_unknown_names_error();
	}
	const String snake = p_name.to_snake_case();
	for (const Pair<String, int64_t> &constant : p_variable.constants) {
		if (constant.first.to_snake_case() != snake) {
			continue;
		}
		String way_out = "No value of RONOptions.enum_case gives this spelling: leave the type of the variable away.";
		for (const RONCase &c : RON_CASES) {
			if (_ron_find_constant(p_variable, p_name, c.value) != nullptr) {
				way_out = vformat("Set RONOptions.enum_case to %s.", c.name);
				break;
			}
		}
		return _ron_refuse_spelling("\"" + p_name + "\"", "\"" + _ron_get_value_name(p_variable, constant.second, p_case) + "\"", way_out);
	}
	return vformat("\"%s\" is no constant of the enum.", p_name);
}

// The name of a choice without a value, such as `Up`.
static bool _ron_get_unit(const Variant &p_value, String &r_name) {
	const Variant *name = _ron_get_marked(p_value, RONMarks::UNIT);
	r_name = name != nullptr ? String(*name) : String();
	return !r_name.is_empty();
}

static String _ron_refuse_number(const Variant &p_number) {
	return vformat("The number %s would be saved as a name. Set DataMapperOptions.enum_form of the mapping to ENUM_FORM_NUMBER.", _ron_describe(p_number));
}

static String _ron_refuse_choice(const Variant &p_value) {
	return vformat("%s would be saved as a number. Set DataMapperOptions.enum_form of the mapping to ENUM_FORM_NAME.", _ron_describe(p_value));
}

void RONForms::_read_enum(Variant &r_value, const Variable &p_variable, String &r_error) const {
	String name;
	const bool is_name = _ron_get_unit(r_value, name);
	if (enum_form == DataMapperOptions::ENUM_FORM_NUMBER) {
		if (r_value.get_type() != Variant::INT) {
			r_error = is_name ? _ron_refuse_choice(r_value) : _ron_refuse(r_value, Variant::INT);
		}
		return;
	}
	if (!is_name) {
		r_error = r_value.get_type() == Variant::INT ? _ron_refuse_number(r_value) : _ron_refuse(r_value, Variant::INT);
		return;
	}
	const Pair<String, int64_t> *constant = _ron_find_constant(p_variable, name, enum_case);
	if (constant == nullptr) {
		r_error = _ron_refuse_name(p_variable, name, enum_case);
		return;
	}
	r_value = constant->second;
}

// The names of the set bits, each as a choice. False: a bit has no name.
static bool _ron_get_flags(const DataMapper::ValueForms::Variable &p_variable, int64_t p_bits, DataMapperOptions::NameStyle p_case, Array &r_flags) {
	int64_t rest = p_bits;
	for (const Pair<String, int64_t> &flag : p_variable.constants) {
		if (flag.second != 0 && (rest & flag.second) == flag.second) {
			r_flags.push_back(Dictionary{ { RONMarks::UNIT, _ron_get_constant_name(flag.first, p_case, p_variable.owner) } });
			rest &= ~flag.second;
		}
	}
	return rest == 0;
}

void RONForms::_read_flags(Variant &r_value, const Variable &p_variable, String &r_error) const {
	const bool is_list = r_value.get_type() == Variant::ARRAY;
	if (enum_form == DataMapperOptions::ENUM_FORM_NUMBER) {
		if (r_value.get_type() != Variant::INT) {
			r_error = is_list ? _ron_refuse_choice(r_value) : _ron_refuse(r_value, Variant::INT);
		}
		return;
	}
	if (!is_list) {
		r_error = r_value.get_type() == Variant::INT ? _ron_refuse_number(r_value) : _ron_refuse(r_value, Variant::INT);
		return;
	}
	const Array flags = r_value;
	int64_t bits = 0;
	for (const Variant &flag : flags) {
		String name;
		if (!_ron_get_unit(flag, name)) {
			r_error = _ron_refuse(flag, Variant::INT);
			return;
		}
		const Pair<String, int64_t> *constant = _ron_find_constant(p_variable, name, enum_case);
		if (constant == nullptr) {
			r_error = _ron_refuse_name(p_variable, name, enum_case);
			return;
		}
		bits |= constant->second;
	}
	// A name twice, one for no bit, or one that holds others: the save would write another list. The order does not matter.
	Array written;
	_ron_get_flags(p_variable, bits, enum_case, written);
	bool is_same = written.size() == flags.size();
	for (int i = 0; i < flags.size() && is_same; i++) {
		is_same = written.has(flags[i]);
	}
	if (!is_same) {
		r_error = _ron_refuse_spelling("This list of flags", "another one", "Leave the type of the variable away.");
		return;
	}
	r_value = bits;
}

// ---- Vectors and colors ----

static void _ron_collect_parts(const Dictionary &p_parts, bool p_single, Array &r_numbers) {
	for (const KeyValue<Variant, Variant> &part : p_parts) {
		if (part.value.get_type() == Variant::DICTIONARY) {
			_ron_collect_parts(part.value, p_single, r_numbers);
		} else {
			r_numbers.push_back(_ron_get_number(part.value, p_single));
		}
	}
}

static Dictionary _ron_make_fields(const Dictionary &p_parts, bool p_single) {
	Dictionary fields{ { RONMarks::STRUCT, "" } };
	for (const KeyValue<Variant, Variant> &part : p_parts) {
		fields[part.key] = part.value.get_type() == Variant::DICTIONARY ? Variant(_ron_make_fields(part.value, p_single)) : _ron_get_number(part.value, p_single);
	}
	return fields;
}

bool RONForms::_write_parts(const Dictionary &p_parts, bool p_single, Variant &r_value, String &r_error) {
	if (vector_form == RONOptions::VECTOR_FORM_TUPLE) {
		Array numbers;
		_ron_collect_parts(p_parts, p_single, numbers);
		r_value = Dictionary{ { RONMarks::TUPLE, "" }, { RONMarks::VALUES, numbers } };
		return true;
	}
	const bool is_explicit = (extensions & RONMarks::EXPLICIT_STRUCT_NAMES) != 0;
	if (is_explicit || unnamed_vector.is_empty()) {
		const String error = vformat("%s has no name for its fields, and explicit_struct_names is on: Rust would refuse the file. Use VECTOR_FORM_TUPLE, or a dictionary with \"$struct\" in a variable without a type.", Variant::get_type_name(r_value.get_type()));
		if (is_explicit) {
			r_error = error;
			return true;
		}
		unnamed_vector = error;
	}
	r_value = _ron_make_fields(p_parts, p_single);
	return true;
}

// Takes the marks off `(x: 4, y: 2)`. False: these are not exactly the fields of `p_shape`, without a name.
static bool _ron_take_fields(const Variant &p_value, const Dictionary &p_shape, Dictionary &r_parts) {
	const Variant *name = _ron_get_marked(p_value, RONMarks::STRUCT);
	if (name == nullptr || !String(*name).is_empty()) {
		return false;
	}
	const Dictionary fields = p_value;
	if (fields.size() != p_shape.size() + 1) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &part : p_shape) {
		const Variant *field = fields.getptr(part.key);
		if (field == nullptr) {
			return false;
		}
		if (part.value.get_type() == Variant::DICTIONARY) {
			Dictionary inner;
			if (!_ron_take_fields(*field, part.value, inner)) {
				return false;
			}
			r_parts[part.key] = inner;
		} else if (_ron_is_number(*field)) {
			r_parts[part.key] = *field;
		} else {
			return false;
		}
	}
	return true;
}

// `p_default`: any value of the type. The result is what the mapper takes: a list of the numbers, or a record of them.
void RONForms::_read_parts(Variant &r_value, const Variant &p_default, String &r_error) const {
	const Variant::Type type = p_default.get_type();
	const Dictionary shape = type == Variant::COLOR ? Dictionary{ { "r", 0 }, { "g", 0 }, { "b", 0 }, { "a", 0 } } : DataMapper::get_parts(p_default);
	Array defaults;
	_ron_collect_parts(shape, false, defaults);
	Array numbers;
	Dictionary parts;
	bool is_tuple = _ron_get_tuple(r_value, numbers) && numbers.size() == defaults.size();
	for (int i = 0; i < numbers.size() && is_tuple; i++) {
		is_tuple = _ron_is_number(numbers[i]);
	}
	const bool is_fields = !is_tuple && _ron_take_fields(r_value, shape, parts);
	if (!is_tuple && !is_fields) {
		r_error = _ron_refuse(r_value, type);
		return;
	}
	if (is_tuple != (vector_form == RONOptions::VECTOR_FORM_TUPLE)) {
		r_error = _ron_refuse_spelling(_ron_describe(r_value), is_tuple ? "fields" : "a tuple", vformat("Set RONOptions.vector_form to %s.", is_tuple ? "VECTOR_FORM_TUPLE" : "VECTOR_FORM_FIELDS"));
		return;
	}
	if (is_fields) {
		numbers.clear();
		_ron_collect_parts(parts, false, numbers);
	}
	if (DataMapper::has_integer_parts(type)) {
		for (const Variant &number : numbers) {
			const double whole = number;
			if (whole != Math::floor(whole) || whole < double(INT32_MIN) || whole > double(INT32_MAX)) {
				r_error = _ron_refuse(r_value, type);
				return;
			}
		}
	}
	r_value = is_tuple ? Variant(numbers) : Variant(parts);
}

static bool _ron_is_hex_color(const Color &p_color) {
	for (int i = 0; i < 4; i++) {
		if (!(p_color[i] >= 0.0f && p_color[i] <= 1.0f)) {
			return false; // Brighter than white: only numbers hold it.
		}
	}
	return true;
}

void RONForms::_read_color(Variant &r_value, String &r_error) const {
	if (r_value.get_type() == Variant::STRING) {
		if (color_form != DataMapperOptions::COLOR_FORM_HEX) {
			r_error = _ron_refuse_spelling(_ron_describe(r_value), "numbers", "Set DataMapperOptions.color_form of the mapping to COLOR_FORM_HEX.");
		}
		return;
	}
	const String text = _ron_describe(r_value);
	_read_parts(r_value, Color(), r_error);
	if (!r_error.is_empty() || color_form == DataMapperOptions::COLOR_FORM_PARTS) {
		return;
	}
	Array numbers;
	if (r_value.get_type() == Variant::ARRAY) {
		numbers = r_value;
	} else {
		_ron_collect_parts(r_value, false, numbers);
	}
	if (_ron_is_hex_color(Color(float(numbers[0]), float(numbers[1]), float(numbers[2]), float(numbers[3])))) {
		r_error = _ron_refuse_spelling(text, "a text such as \"#ff0000ff\"", "Set DataMapperOptions.color_form of the mapping to COLOR_FORM_PARTS.");
	}
}

// ---- Saving ----

bool RONForms::write_value(Variant &r_value, const Variable &p_variable, String &r_error) {
	if (p_variable.depth > 2 * RONMarks::MAX_DEPTH + 1) { // One bracket of the text is at most two levels of the data.
		r_error = vformat("The data is nested deeper than %d levels, or it holds itself.", RONMarks::MAX_DEPTH);
		return true;
	}
	switch (r_value.get_type()) {
		case Variant::INT: {
			if (enum_form == DataMapperOptions::ENUM_FORM_NUMBER || (!p_variable.is_enum && !p_variable.is_flags)) {
				return true;
			}
			const int64_t number = r_value;
			if (p_variable.is_flags) {
				Array flags;
				if (!_ron_get_flags(p_variable, number, enum_case, flags)) {
					r_error = vformat("The flags %d hold a bit without a name.", number);
				}
				r_value = flags;
				return true;
			}
			const String name = _ron_get_value_name(p_variable, number, enum_case);
			if (name.is_empty()) {
				r_error = p_variable.constants.is_empty() ? _ron_get_unknown_names_error() : vformat("The enum has no constant with the value %d.", number);
			} else if (_ron_find_constant(p_variable, name, enum_case) == nullptr) {
				r_error = vformat("Two constants of the enum would both be saved as \"%s\". Set RONOptions.enum_case to another value.", name);
			}
			r_value = Dictionary{ { RONMarks::UNIT, name } };
			return true;
		}
		case Variant::FLOAT:
			if (p_variable.type == Variant::FLOAT && p_variable.owner != nullptr) {
				r_value = _ron_get_number(r_value, false);
			}
			return true;
		case Variant::COLOR: {
			const Color color = r_value;
			if (color_form == DataMapperOptions::COLOR_FORM_HEX && _ron_is_hex_color(color)) {
				return false;
			}
			return _write_parts(Dictionary{ { "r", color.r }, { "g", color.g }, { "b", color.b }, { "a", color.a } }, true, r_value, r_error);
		}
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY: {
			const bool is_single = r_value.get_type() == Variant::PACKED_FLOAT32_ARRAY;
			const Array source = r_value;
			Array numbers;
			for (const Variant &number : source) {
				numbers.push_back(_ron_get_number(number, is_single));
			}
			r_value = numbers;
			return true;
		}
		default:
			break;
	}
	if (!DataMapper::has_parts(r_value.get_type())) {
		return false;
	}
	return _write_parts(DataMapper::get_parts(r_value), RON_IS_REAL_SINGLE, r_value, r_error);
}

// ---- Loading ----

// Takes the value out of `Some(...)`, and out of `(...)` with unwrap_newtypes. The save writes it without them, and Rust takes
// it: implicit_some stands at the top as soon as an object is saved.
void RONForms::_read_option(Variant &r_value, const Variable &p_variable, String &r_error) const {
	Array values;
	while ((extensions & RONMarks::UNWRAP_NEWTYPES) && _ron_get_tuple(r_value, values) && values.size() == 1) {
		r_value = Variant(values[0]);
	}
	const Variant *content = _ron_get_marked(r_value, RONMarks::SOME);
	if (content == nullptr) {
		return;
	}
	if (content->get_type() == Variant::NIL || _ron_get_marked(*content, RONMarks::SOME) != nullptr) {
		r_error = _ron_refuse(r_value, p_variable.type);
		return;
	}
	if (p_variable.owner == nullptr && p_variable.type != Variant::OBJECT) {
		r_error = vformat("%s would be saved without \"Some\", and Rust refuses that outside of an object. Take a target without a type.", _ron_describe(r_value));
		return;
	}
	const Variant inner = *content;
	r_value = inner;
	while ((extensions & RONMarks::UNWRAP_NEWTYPES) && _ron_get_tuple(r_value, values) && values.size() == 1) {
		r_value = Variant(values[0]);
	}
}

void RONForms::read_value(Variant &r_value, const Variable &p_variable, String &r_error) {
	const bool is_whole = is_whole_value;
	is_whole_value = false; // Everything inside it is a variable or an element.
	const bool is_list = r_value.get_type() == Variant::ARRAY;
	_read_variable(r_value, p_variable, r_error);
	if (!is_whole || !r_error.ends_with(RON_UNTYPED_VARIABLE)) {
		return;
	}
	if (is_list && p_variable.type < Variant::PACKED_BYTE_ARRAY) { // The packed arrays are lists too.
		r_error = "The file holds a list, the target takes one value. Read it into a typed Array.";
	} else {
		r_error = r_error.trim_suffix(RON_UNTYPED_VARIABLE) + "Read it without a type.";
	}
}

void RONForms::_read_variable(Variant &r_value, const Variable &p_variable, String &r_error) const {
	const Variant::Type type = p_variable.type;
	const bool is_any_dictionary = type == Variant::DICTIONARY && p_variable.element_type == Variant::NIL &&
			(p_variable.key_type == Variant::NIL || p_variable.key_type == Variant::STRING || p_variable.key_type == Variant::STRING_NAME);
	if (is_any_dictionary) {
		// It holds every mark as it is. Only `Some` around what it takes anyway goes away.
		const Variant *content = _ron_get_marked(r_value, RONMarks::SOME);
		if (content != nullptr && p_variable.owner != nullptr && content->get_type() == Variant::DICTIONARY && _ron_get_marked(*content, RONMarks::SOME) == nullptr) {
			const Variant inner = *content;
			r_value = inner;
		}
		if (r_value.get_type() != Variant::DICTIONARY) {
			r_error = _ron_refuse(r_value, type);
		}
		return;
	}
	_read_option(r_value, p_variable, r_error);
	if (!r_error.is_empty()) {
		return;
	}
	if (type == Variant::OBJECT) { // `()` and `Wolf()`: what the save writes for an object without fields.
		const Variant *unit = _ron_get_marked(r_value, RONMarks::UNIT);
		const Variant *tuple = _ron_get_marked(r_value, RONMarks::TUPLE);
		if ((unit != nullptr && String(*unit).is_empty()) || (tuple != nullptr && Array(Dictionary(r_value)[RONMarks::VALUES]).is_empty())) {
			const String name = unit != nullptr ? String() : String(*tuple);
			r_value = Dictionary{ { RONMarks::STRUCT, name } };
		}
	}
	const Variant::Type value_type = r_value.get_type();
	Array values;
	if (!DataMapper::has_parts(type) && _ron_get_tuple(r_value, values) && values.size() == 1) {
		r_error = vformat("%s would be saved without its brackets. Set RONOptions.extensions to EXTENSION_UNWRAP_NEWTYPES if Rust has a struct around one value there, else leave the type of the variable away.", _ron_describe(r_value));
		return;
	}
	if (p_variable.is_flags) {
		_read_flags(r_value, p_variable, r_error);
		return;
	}
	if (p_variable.is_enum) {
		_read_enum(r_value, p_variable, r_error);
		return;
	}
	bool fits = true;
	switch (type) {
		case Variant::INT: {
			const double number = value_type == Variant::FLOAT ? double(r_value) : 0.0;
			fits = value_type == Variant::INT || (value_type == Variant::FLOAT && number == Math::floor(number) && Math::abs(number) < 9223372036854775808.0);
		} break;
		case Variant::FLOAT:
			// Beside 2^63 the way back would be undefined.
			fits = value_type == Variant::FLOAT || (value_type == Variant::INT && double(int64_t(r_value)) < 9223372036854775808.0 && int64_t(double(int64_t(r_value))) == int64_t(r_value));
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
		case Variant::TIME_SPAN:
		case Variant::DATE_TIME:
			fits = value_type == Variant::STRING;
			break;
		case Variant::COLOR:
			_read_color(r_value, r_error);
			break;
		case Variant::BOOL:
		case Variant::ARRAY:
		case Variant::PACKED_BYTE_ARRAY:
			fits = value_type == type;
			break;
		case Variant::DICTIONARY:
			fits = value_type == type && !RONMarks::has_mark(r_value);
			break;
		case Variant::OBJECT:
			if (value_type == Variant::DICTIONARY && !RONMarks::has_mark(r_value)) {
				r_error = String("A map in { } does not become an object: the save would write a struct in ( ), and Rust refuses it there. ") + RON_UNTYPED_VARIABLE;
			}
			fits = value_type == Variant::NIL || (value_type == Variant::STRING && !String(r_value).is_empty()) || _ron_get_marked(r_value, RONMarks::STRUCT) != nullptr;
			break;
		default: {
			if (DataMapper::has_parts(type)) {
				Variant any;
				Callable::CallError ce;
				Variant::construct(type, any, nullptr, 0, ce);
				_read_parts(r_value, any, r_error);
				break;
			}
			fits = value_type == Variant::ARRAY;
			if (fits && type == Variant::PACKED_INT32_ARRAY) {
				for (const Variant &number : Array(r_value)) {
					fits = fits && (number.get_type() != Variant::INT || int64_t(number) == int64_t(int32_t(int64_t(number))));
				}
			}
		} break;
	}
	if (!fits && r_error.is_empty()) {
		r_error = _ron_refuse(r_value, type);
	}
}

// The variable a field stands for, in any spelling. Empty: none.
static String _ron_find_variable(const LocalVector<PropertyInfo> &p_properties, const String &p_field) {
	const String snake = p_field.to_snake_case();
	String found;
	for (const PropertyInfo &info : p_properties) {
		if (info.name == p_field) {
			return p_field;
		}
		if (found.is_empty() && info.name.to_snake_case() == snake) {
			found = info.name;
		}
	}
	return found;
}

void RONForms::read_object(Object *p_object, const Dictionary &p_values, const Dictionary &p_unknown, String &r_error) {
	// A field that stands for a variable, but the save would give it another name.
	LocalVector<PropertyInfo> properties;
	if (!p_unknown.is_empty()) {
		DataMapper::get_stored_properties(p_object, properties);
	}
	for (const KeyValue<Variant, Variant> &field : p_unknown) {
		const String name = field.key;
		const String variable = _ron_find_variable(properties, name);
		const String written = DataMapper::convert_name(variable, name_case);
		if (variable.is_empty() || written == name || p_values.has(written)) {
			continue; // `written == name`: the selection leaves the variable out.
		}
		String way_out = "Give the variable this name, and set DataMapperOptions.name_case of the mapping to NAME_CASE_AS_DECLARED.";
		for (const RONCase &c : RON_CASES) {
			if (DataMapper::convert_name(variable, c.value) == name) {
				way_out = vformat("Set DataMapperOptions.name_case of the mapping to %s.", c.name);
				break;
			}
		}
		r_error = _ron_refuse_spelling(vformat("The field \"%s\"", name), vformat("\"%s\"", written), way_out);
		return;
	}
	RONNames::keep(p_object, p_values, p_unknown);
}
