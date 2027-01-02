/**************************************************************************/
/*  toon_printer.cpp                                                      */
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

#include "toon_printer.h"

#include "toon_text.h"

#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

/////////////////////////////////////////////////////////////////////////////
// The parts of one line.

static String _toon_quote(const String &p_text) {
	static const char hex[] = "0123456789abcdef";
	String text = "\"";
	const char32_t *src = p_text.ptr();
	const int length = p_text.length();
	int from = 0; // Of the part that is not copied yet.
	for (int i = 0; i < length; i++) {
		const char32_t c = src[i];
		if (c >= 0x20 && c != '"' && c != '\\') {
			continue;
		}
		text.append_utf32_unchecked(Span<char32_t>(src + from, i - from));
		from = i + 1;
		switch (c) {
			case '"':
				text += "\\\"";
				break;
			case '\\':
				text += "\\\\";
				break;
			case '\n':
				text += "\\n";
				break;
			case '\r':
				text += "\\r";
				break;
			case '\t':
				text += "\\t";
				break;
			default:
				text += "\\u00";
				text += char32_t(hex[c >> 4]);
				text += char32_t(hex[c & 15]);
				break;
		}
	}
	text.append_utf32_unchecked(Span<char32_t>(src + from, length - from));
	text += "\"";
	return text;
}

// Whether another program could take the text for a number: `42`, `-3.14`, `05`, `+1`, `1E6`.
static bool _toon_looks_like_number(const char32_t *p_src, int p_length) {
	int at = p_length > 0 && (p_src[0] == '+' || p_src[0] == '-') ? 1 : 0;
	const auto skip_digits = [&]() {
		const int from = at;
		while (at < p_length && is_digit(p_src[at])) {
			at++;
		}
		return at > from;
	};
	if (!skip_digits()) {
		return false;
	}
	if (at < p_length && p_src[at] == '.') {
		at++;
		if (!skip_digits()) {
			return false;
		}
	}
	if (at < p_length && (p_src[at] == 'e' || p_src[at] == 'E')) {
		at++;
		if (at < p_length && (p_src[at] == '+' || p_src[at] == '-')) {
			at++;
		}
		if (!skip_digits()) {
			return false;
		}
	}
	return at == p_length;
}

// The fewest digits that give the same number. Without an exponent from 0.000001 to below 1e21.
static String _toon_format_float(double p_number) {
	if (!Math::is_finite(p_number)) {
		return "null";
	}
	if (p_number == 0.0) {
		return "0"; // `-0.0` too.
	}
	const String number = String::num_scientific(Math::abs(p_number));
	String digits;
	int point = -1; // The number is 0.DIGITS times ten to the power of it.
	int exponent = 0;
	for (int i = 0; i < number.length(); i++) {
		const char32_t c = number[i];
		if (c == '.') {
			point = digits.length();
		} else if (c == 'e') {
			exponent = number.substr(i + 1).trim_prefix("+").to_int();
			break;
		} else {
			digits += c;
		}
	}
	point = (point < 0 ? digits.length() : point) + exponent;
	const int all_digits = digits.length();
	digits = digits.lstrip("0");
	point -= all_digits - digits.length();
	digits = digits.rstrip("0");

	String text = p_number < 0.0 ? "-" : "";
	const int length = digits.length();
	if (point < -5 || point > 21) {
		text += digits.substr(0, 1);
		if (length > 1) {
			text += "." + digits.substr(1);
		}
		return text + (point > 0 ? "e+" : "e-") + itos(Math::abs(point - 1));
	}
	if (point <= 0) {
		return text + "0." + String("0").repeat(-point) + digits;
	}
	if (point >= length) {
		return text + digits + String("0").repeat(point - length);
	}
	return text + digits.substr(0, point) + "." + digits.substr(point);
}

String TOONPrinter::format_key(const String &p_key) {
	const char32_t *src = p_key.ptr();
	const int length = p_key.length();
	bool plain = length > 0 && !is_digit(src[0]) && src[0] != '.';
	for (int i = 0; i < length && plain; i++) {
		plain = is_ascii_identifier_char(src[i]) || src[i] == '.';
	}
	return plain ? p_key : _toon_quote(p_key);
}

String TOONPrinter::format_text(const String &p_text, char32_t p_separator) {
	const char32_t *src = p_text.ptr();
	const int length = p_text.length();
	bool plain = length > 0 && src[0] != '-' && src[0] != '#' && src[0] != ' ' && src[length - 1] != ' ';
	for (int i = 0; i < length && plain; i++) {
		const char32_t c = src[i];
		plain = c >= 0x20 && c != p_separator && c != ':' && c != '"' && c != '\\' && c != '[' && c != ']' && c != '{' && c != '}';
	}
	if (plain && (_toon_looks_like_number(src, length) || p_text == "true" || p_text == "false" || p_text == "null")) {
		plain = false;
	}
	return plain ? p_text : _toon_quote(p_text);
}

String TOONPrinter::format_value(const Variant &p_value, char32_t p_separator) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return "null";
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return String::num_int64(p_value);
		case Variant::FLOAT:
			return _toon_format_float(p_value);
		default:
			return format_text(p_value, p_separator);
	}
}

/////////////////////////////////////////////////////////////////////////////
// What cannot be written.

static bool _toon_is_container(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY || p_value.get_type() == Variant::DICTIONARY;
}

static bool _toon_has_surrogate(const String &p_text) {
	for (const char32_t c : p_text.span()) {
		if (c >= 0xD800 && c <= 0xDFFF) {
			return true;
		}
	}
	return false;
}

bool TOONPrinter::is_too_deep(const Variant &p_value, int p_level) {
	if (!_toon_is_container(p_value)) {
		return false;
	}
	if (p_level > TOONText::MAX_DEPTH) {
		return true;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		for (const Variant &element : list) {
			if (is_too_deep(element, p_level + 1)) {
				return true;
			}
		}
		return false;
	}
	const Dictionary dictionary = p_value;
	for (const KeyValue<Variant, Variant> &entry : dictionary) {
		if (is_too_deep(entry.key, p_level + 1) || is_too_deep(entry.value, p_level + 1)) {
			return true;
		}
	}
	return false;
}

namespace {

struct TOONChecker {
	struct Part {
		const Variant *key = nullptr; // Null: an element of a list.
		int64_t index = 0;
	};

	String where;
	TOONPrinter::Report *report = nullptr;
	LocalVector<Part> parts;

	// Built only for a message: most values have none.
	String get_path() const {
		String path = where;
		for (const Part &part : parts) {
			if (part.key == nullptr) {
				path += "[" + itos(part.index) + "]";
			} else {
				path += (path.is_empty() ? "" : ".") + String(*part.key);
			}
		}
		return path;
	}

	String get_subject() const {
		const String path = get_path();
		return path.is_empty() ? String("The value") : "\"" + path + "\"";
	}

	bool fail(const String &p_reason) {
		report->variable = get_path();
		report->error = get_subject() + " " + p_reason;
		return false;
	}

	bool check(const Variant &p_value, int p_level) {
		switch (p_value.get_type()) {
			case Variant::NIL:
			case Variant::BOOL:
			case Variant::INT:
				return true;
			case Variant::FLOAT: {
				const double number = p_value;
				if (!Math::is_finite(number)) {
					report->warning_count++;
					if (report->warning_count <= TOONPrinter::MAX_WARNINGS) {
						report->warnings.push_back(get_subject() + (Math::is_nan(number) ? " is not a number (NaN)" : " is infinite") + ", it is saved as null.");
					}
				}
				return true;
			}
			case Variant::STRING:
			case Variant::STRING_NAME:
			case Variant::NODE_PATH:
				return !_toon_has_surrogate(p_value) || fail("holds half of a surrogate pair, that is no character.");
			case Variant::ARRAY: {
				if (p_level > TOONText::MAX_DEPTH) {
					return fail_too_deep();
				}
				const Array list = p_value;
				for (int i = 0; i < list.size(); i++) {
					parts.push_back({ nullptr, i });
					if (!check(list[i], p_level + 1)) {
						return false;
					}
					parts.resize(parts.size() - 1);
				}
				return true;
			}
			case Variant::DICTIONARY: {
				if (p_level > TOONText::MAX_DEPTH) {
					return fail_too_deep();
				}
				const Dictionary dictionary = p_value;
				for (const KeyValue<Variant, Variant> &entry : dictionary) {
					parts.push_back({ &entry.key, 0 });
					const bool is_text = entry.key.is_string();
					if (is_text && _toon_has_surrogate(entry.key)) {
						return fail("has half of a surrogate pair in its name, that is no character.");
					}
					if (!is_text && dictionary.has(String(entry.key))) {
						return fail("stands twice: the number and the text give the same name.");
					}
					if (!check(entry.value, p_level + 1)) {
						return false;
					}
					parts.resize(parts.size() - 1);
				}
				return true;
			}
			default:
				// Only from a converter of the game.
				return fail(vformat("is a %s, TOON cannot hold it.", Variant::get_type_name(p_value.get_type())));
		}
	}

	bool fail_too_deep() {
		report->variable = where; // The path would have hundreds of parts.
		report->error = vformat("The value is nested deeper than %d levels, or it holds itself.", TOONText::MAX_DEPTH);
		return false;
	}
};

} // namespace

bool TOONPrinter::check(const Variant &p_value, const String &p_where, int p_level, Report &r_report) {
	TOONChecker checker;
	checker.where = p_where;
	checker.report = &r_report;
	return checker.check(p_value, p_level);
}

/////////////////////////////////////////////////////////////////////////////
// The form of a list.

// The fields of the first record. False: it has a list or an empty dictionary in it, or too many levels of fields.
static bool _toon_add_columns(const Dictionary &p_record, int p_depth, LocalVector<TOONPrinter::Column> &r_columns) {
	if (p_record.is_empty() || p_depth > TOONText::MAX_FIELD_DEPTH) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		if (entry.value.get_type() == Variant::ARRAY) {
			return false;
		}
		const uint32_t index = r_columns.size();
		TOONPrinter::Column column;
		column.key = entry.key;
		column.is_group = entry.value.get_type() == Variant::DICTIONARY;
		r_columns.push_back(column);
		if (column.is_group && !_toon_add_columns(entry.value, p_depth + 1, r_columns)) {
			return false;
		}
		r_columns[index].end = r_columns.size();
	}
	return true;
}

// Whether a further record has the same fields, in any order.
static bool _toon_fits_columns(const Dictionary &p_record, const LocalVector<TOONPrinter::Column> &p_columns, uint32_t p_from, uint32_t p_end) {
	int count = 0;
	for (uint32_t i = p_from; i < p_end; i = p_columns[i].end) {
		const TOONPrinter::Column &column = p_columns[i];
		const Variant *value = p_record.getptr(column.key);
		if (value == nullptr || value->get_type() == Variant::ARRAY || (value->get_type() == Variant::DICTIONARY) != column.is_group) {
			return false;
		}
		if (column.is_group && !_toon_fits_columns(*value, p_columns, i + 1, column.end)) {
			return false;
		}
		count++;
	}
	return count == p_record.size();
}

void TOONPrinter::ListShape::add(const Variant &p_element) {
	const bool is_first = count == 0;
	count++;
	if (is_first && p_element.get_type() == Variant::DICTIONARY) {
		kind = _toon_add_columns(p_element, 1, columns) ? KIND_TABLE : KIND_ITEMS;
	} else if (kind == KIND_VALUES && _toon_is_container(p_element)) {
		kind = KIND_ITEMS;
	} else if (kind == KIND_TABLE && (p_element.get_type() != Variant::DICTIONARY || !_toon_fits_columns(p_element, columns, 0, columns.size()))) {
		kind = KIND_ITEMS;
	}
}

/////////////////////////////////////////////////////////////////////////////
// The printer.

void TOONPrinter::Printer::_new_line(int p_depth) {
	if (started) {
		text += line_break;
	}
	started = true;
	if (p_depth > 0) {
		text += String(" ").repeat(p_depth * indent_width);
	}
}

// `[2]{id,price}:`, `[2:|]{hp|speed}:`, `[3]:`
void TOONPrinter::Printer::_write_header(const ListShape &p_shape, bool p_keyed) {
	text += "[" + itos(p_shape.count);
	if (p_keyed) {
		text += ":";
	}
	if (separator != ',') {
		text += separator;
	}
	text += "]";
	if (p_shape.kind == ListShape::KIND_TABLE) {
		_write_fields(p_shape.columns, 0, p_shape.columns.size());
	}
	text += ":";
}

void TOONPrinter::Printer::_write_fields(const LocalVector<Column> &p_columns, uint32_t p_from, uint32_t p_end) {
	text += "{";
	for (uint32_t i = p_from; i < p_end; i = p_columns[i].end) {
		if (i > p_from) {
			text += separator;
		}
		text += format_key(p_columns[i].key);
		if (p_columns[i].is_group) {
			_write_fields(p_columns, i + 1, p_columns[i].end);
		}
	}
	text += "}";
}

void TOONPrinter::Printer::_write_cells(const LocalVector<Column> &p_columns, uint32_t p_from, uint32_t p_end, const Dictionary &p_record, bool &r_first) {
	for (uint32_t i = p_from; i < p_end; i = p_columns[i].end) {
		const Variant &value = p_record[p_columns[i].key];
		if (p_columns[i].is_group) {
			_write_cells(p_columns, i + 1, p_columns[i].end, value, r_first);
			continue;
		}
		if (!r_first) {
			text += separator;
		}
		r_first = false;
		text += format_value(value, separator);
	}
}

// One element of a list whose header stands at `p_depth`.
void TOONPrinter::Printer::_write_element(const ListShape &p_shape, const Variant &p_element, int p_depth, bool p_first) {
	if (p_shape.kind == ListShape::KIND_VALUES) {
		text += p_first ? U' ' : separator;
		text += format_value(p_element, separator);
		return;
	}
	_new_line(p_depth + 1);
	if (p_shape.kind == ListShape::KIND_TABLE) {
		bool first_cell = true;
		_write_cells(p_shape.columns, 0, p_shape.columns.size(), p_element, first_cell);
		return;
	}
	text += "-";
	if (p_element.get_type() == Variant::DICTIONARY) {
		const Dictionary object = p_element;
		if (!object.is_empty()) {
			text += " ";
			_write_object(object, p_depth + 2, true);
		}
		return;
	}
	text += " ";
	if (p_element.get_type() == Variant::ARRAY) {
		_write_list(p_element, p_depth + 1, false);
	} else {
		text += format_value(p_element, separator);
	}
}

// Behind the name of the list, its hyphen or at the start of the text. A list without a name below the top is never a table.
void TOONPrinter::Printer::_write_list(const Array &p_list, int p_depth, bool p_can_be_table) {
	ListShape shape;
	for (const Variant &element : p_list) {
		shape.add(element);
	}
	if (shape.kind == ListShape::KIND_TABLE && !p_can_be_table) {
		shape.kind = ListShape::KIND_ITEMS;
	}
	_write_header(shape, false);
	bool is_first = true;
	for (const Variant &element : p_list) {
		_write_element(shape, element, p_depth, is_first);
		is_first = false;
	}
}

// A dictionary of two or more records with the same fields. False: it is another one, nothing is written.
bool TOONPrinter::Printer::_write_keyed_table(const Dictionary &p_dictionary, int p_depth) {
	if (p_dictionary.size() < 2) {
		return false;
	}
	ListShape shape;
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		shape.add(entry.value);
		if (shape.kind != ListShape::KIND_TABLE) {
			return false;
		}
	}
	_write_header(shape, true);
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		_new_line(p_depth + 1);
		text += format_key(entry.key) + ": ";
		bool first_cell = true;
		_write_cells(shape.columns, 0, shape.columns.size(), entry.value, first_cell);
	}
	return true;
}

// The name and its value. The line has begun already.
void TOONPrinter::Printer::_write_field(const String &p_key, const Variant &p_value, int p_depth) {
	text += format_key(p_key);
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		if (list.is_empty()) {
			text += ": []";
		} else {
			_write_list(list, p_depth, true);
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		if (!_write_keyed_table(p_value, p_depth)) {
			text += ":";
			_write_object(p_value, p_depth + 1, false);
		}
	} else {
		text += ": " + format_value(p_value, separator);
	}
}

// Its fields, each on a line at `p_depth`. In an item of a list the first one stands behind the hyphen.
void TOONPrinter::Printer::_write_object(const Dictionary &p_dictionary, int p_depth, bool p_in_item) {
	bool has_line = p_in_item;
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		if (!has_line) {
			_new_line(p_depth);
		}
		has_line = false;
		_write_field(entry.key, entry.value, p_depth);
	}
}

void TOONPrinter::Printer::write_value(const Variant &p_value) {
	started = true;
	if (p_value.get_type() == Variant::DICTIONARY) {
		if (!_write_keyed_table(p_value, 0)) {
			started = false; // The first field starts the first line.
			_write_object(p_value, 0, false);
		}
		return;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		if (list.is_empty()) {
			text += "[]";
		} else {
			_write_list(list, 0, true);
		}
		return;
	}
	String value = format_value(p_value, separator);
	// Alone in a file these would be a byte order mark or a code fence.
	if (value.begins_with(String::chr(0xFEFF)) || value.begins_with("```")) {
		value = _toon_quote(value);
	}
	text += value;
}

void TOONPrinter::Printer::write_entry(const String &p_name, const Variant &p_value) {
	_new_line(0);
	_write_field(p_name, p_value, 0);
}

void TOONPrinter::Printer::begin_list(const String &p_name, const ListShape &p_shape) {
	_new_line(0);
	if (!p_name.is_empty()) {
		text += format_key(p_name);
	}
	if (p_shape.count == 0) {
		text += p_name.is_empty() ? "[]" : ": []";
	} else {
		_write_header(p_shape, false);
	}
}

void TOONPrinter::Printer::write_list_element(const ListShape &p_shape, const Variant &p_element, bool p_first) {
	_write_element(p_shape, p_element, 0, p_first);
}
