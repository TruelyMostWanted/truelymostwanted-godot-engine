/**************************************************************************/
/*  ron_parser.cpp                                                        */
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

#include "ron_parser.h"

#include "ron_marks.h"
#include "ron_scanner.h"

#include "core/variant/array.h"
#include "core/variant/dictionary.h"

namespace {

// Keys are compared with everything in them, and Godot stops that at MAX_RECURSION levels.
constexpr int RON_MAX_KEY_DEPTH = 32;

struct RONTextParser {
	RONScanner scanner;
	RONParser::ParseResult &result;
	int key_depth = -1; // The depth of the outermost key around the value, -1 = not in a key.

	RONTextParser(const String &p_text, RONParser::ParseResult &r_result) :
			scanner(p_text), result(r_result) {}

	bool expect_sign(char32_t p_sign, const char *p_where);
	bool parse_attributes(RONToken &r_token);
	bool parse_extensions();
	bool parse_document();
	bool parse_value(const RONToken &p_token, int p_depth, Variant &r_value);
	bool parse_range(const RONToken &p_token, Variant &r_value);
	bool parse_list(const RONToken &p_open, int p_depth, Variant &r_value);
	bool parse_map(const RONToken &p_open, int p_depth, Variant &r_value);
	bool parse_group(const RONToken &p_open, const String &p_name, int p_depth, Variant &r_value);
	bool parse_fields(const RONToken &p_open, const RONToken &p_first, const String &p_name, int p_depth, Variant &r_value);
	bool parse_some(const RONToken &p_token, int p_depth, Variant &r_value);
	bool next_element(const RONToken &p_open, char32_t p_close, RONToken &r_token, bool &r_end);
	bool enter(const RONToken &p_open, int p_depth);
	void note_line(const RONToken &p_token, int p_depth);
};

bool RONTextParser::expect_sign(char32_t p_sign, const char *p_where) {
	RONToken token;
	if (!scanner.next(token)) {
		return false;
	}
	if (!token.is_sign(p_sign)) {
		return scanner.fail(vformat("Expected \"%s\" %s, found %s.", String::chr(p_sign), p_where, scanner.describe(token)), token);
	}
	return true;
}

// `enable(...)`, behind its first word.
bool RONTextParser::parse_extensions() {
	if (!expect_sign('(', "behind \"enable\"")) {
		return false;
	}
	RONToken token;
	while (true) {
		if (!scanner.next(token)) {
			return false;
		}
		uint32_t extension = 0;
		for (uint32_t i = 0; i < std_size(RONMarks::EXTENSION_NAMES); i++) {
			if (token.name == RONMarks::EXTENSION_NAMES[i]) {
				extension = uint32_t(1) << i;
			}
		}
		if (extension == 0) {
			return scanner.fail(vformat("RON has no extension %s.", scanner.describe(token)), token);
		}
		result.extensions |= extension;
		if (!scanner.is_next(',')) {
			break;
		}
		if (!scanner.next(token)) {
			return false;
		}
		if (scanner.is_next(')')) {
			break;
		}
	}
	return expect_sign(')', "behind the extensions");
}

// The lines `#![...]` at the top. `r_token` is the first piece behind them.
bool RONTextParser::parse_attributes(RONToken &r_token) {
	while (true) {
		if (!scanner.next(r_token)) {
			return false;
		}
		if (!r_token.is_sign('#')) {
			return true;
		}
		const int start = r_token.from;
		bool is_kept = false;
		if (!expect_sign('!', "behind \"#\"") || !expect_sign('[', "behind \"#!\"") || !scanner.next(r_token)) {
			return false;
		}
		if (r_token.name == "enable") {
			if (!parse_extensions()) {
				return false;
			}
		} else if (r_token.name == "type" || r_token.name == "schema") {
			is_kept = true; // For other programs, Rust ignores it too.
			if (!expect_sign('=', "behind the name") || !scanner.next(r_token)) {
				return false;
			}
			if (r_token.kind != RONToken::TEXT) {
				return scanner.fail(vformat("Expected a text in quotes, found %s.", scanner.describe(r_token)), r_token);
			}
		} else {
			return scanner.fail(vformat("Expected \"enable\", \"type\" or \"schema\", found %s.", scanner.describe(r_token)), r_token);
		}
		if (!expect_sign(']', "at the end of \"#![\"")) {
			return false;
		}
		if (is_kept) {
			result.attribute_lines += scanner.get_text(start, scanner.get_state().pos) + "\n";
		}
	}
}

bool RONTextParser::parse_document() {
	RONToken token;
	if (!parse_attributes(token)) {
		return false;
	}
	if (token.kind == RONToken::END) {
		return scanner.fail("The text holds no value.", token);
	}
	result.value_line = token.line;
	result.value_from = token.from;
	if (!parse_value(token, 0, result.value)) {
		return false;
	}
	result.value_to = scanner.get_state().piece_end;
	if (!scanner.next(token)) {
		return false;
	}
	if (token.kind != RONToken::END) {
		return scanner.fail(vformat("Expected the end of the text behind its value, found %s.", scanner.describe(token)), token);
	}
	return true;
}

bool RONTextParser::enter(const RONToken &p_open, int p_depth) {
	if (p_depth >= RONMarks::MAX_DEPTH) {
		return scanner.fail(vformat("The values are nested deeper than %d levels.", RONMarks::MAX_DEPTH), p_open);
	}
	if (key_depth >= 0 && p_depth - key_depth >= RON_MAX_KEY_DEPTH) {
		return scanner.fail(vformat("The key of a map is nested deeper than %d levels.", RON_MAX_KEY_DEPTH), p_open);
	}
	return true;
}

void RONTextParser::note_line(const RONToken &p_token, int p_depth) {
	if (p_depth == 0) {
		result.record_lines.push_back(p_token.line);
	}
}

// Behind a bracket or an element: the comma, and the first piece of the next element. `r_end`: the bracket was closed.
bool RONTextParser::next_element(const RONToken &p_open, char32_t p_close, RONToken &r_token, bool &r_end) {
	r_end = false;
	const bool is_first = r_token.kind == RONToken::END;
	if (!scanner.next(r_token)) {
		return false;
	}
	if (!is_first && r_token.is_sign(',')) {
		if (!scanner.next(r_token)) {
			return false;
		}
	} else if (!is_first && !r_token.is_sign(p_close) && r_token.kind != RONToken::END) {
		const char *hint = p_close == ')' && r_token.is_sign(':') ? " Brackets hold either values or fields with a name, not both." : "";
		return scanner.fail(vformat("Expected \",\" or \"%s\", found %s.%s", String::chr(p_close), scanner.describe(r_token), hint), r_token);
	}
	if (r_token.kind == RONToken::END) {
		return scanner.fail(vformat("\"%s\" is missing.", String::chr(p_close)), p_open);
	}
	r_end = r_token.is_sign(p_close);
	return true;
}

// `p_token` is a number in front of `..`, or the `..` itself.
bool RONTextParser::parse_range(const RONToken &p_token, Variant &r_value) {
	RONToken dots = p_token;
	Array bounds;
	if (p_token.kind == RONToken::NUMBER) {
		bounds.push_back(p_token.value);
		if (!scanner.next(dots)) {
			return false;
		}
	} else {
		bounds.push_back(Variant());
	}
	// The end stands directly behind the dots.
	const RONScanner::State state = scanner.get_state();
	RONToken end;
	if (!scanner.next(end)) {
		return false;
	}
	if (end.kind == RONToken::NUMBER && end.from == dots.to) {
		bounds.push_back(end.value);
	} else if (dots.inclusive) {
		return scanner.fail("A range with \"..=\" needs a number directly behind it.", dots);
	} else {
		bounds.push_back(Variant());
		scanner.set_state(state);
	}
	Dictionary range;
	range[RONMarks::RANGE] = bounds;
	range[RONMarks::INCLUSIVE] = dots.inclusive;
	r_value = range;
	return true;
}

bool RONTextParser::parse_list(const RONToken &p_open, int p_depth, Variant &r_value) {
	Array list;
	RONToken token;
	while (true) {
		bool end = false;
		if (!next_element(p_open, ']', token, end)) {
			return false;
		}
		if (end) {
			break;
		}
		note_line(token, p_depth);
		Variant element;
		if (!parse_value(token, p_depth + 1, element)) {
			return false;
		}
		list.push_back(element);
	}
	r_value = list;
	return true;
}

bool RONTextParser::parse_map(const RONToken &p_open, int p_depth, Variant &r_value) {
	Dictionary map;
	RONToken token;
	while (true) {
		bool end = false;
		if (!next_element(p_open, '}', token, end)) {
			return false;
		}
		if (end) {
			break;
		}
		const RONToken key_token = token;
		const int outer_key_depth = key_depth;
		if (key_depth < 0) {
			key_depth = p_depth;
		}
		Variant key;
		if (!parse_value(token, p_depth + 1, key)) {
			return false;
		}
		key_depth = outer_key_depth;
		if (!expect_sign(':', "behind the key of the map") || !scanner.next(token)) {
			return false;
		}
		Variant value;
		if (!parse_value(token, p_depth + 1, value)) {
			return false;
		}
		if (map.has(key)) {
			result.warnings.push_back(vformat("Line %d: the key %s is twice in one map, the last one wins.", key_token.line, scanner.describe(key_token)));
		} else {
			note_line(key_token, p_depth);
		}
		map[key] = value;
	}
	if (RONMarks::has_mark(map)) {
		Dictionary wrapper;
		wrapper[RONMarks::MAP] = map;
		r_value = wrapper;
	} else {
		r_value = map;
	}
	return true;
}

// `(...)` with or without a name in front.
bool RONTextParser::parse_group(const RONToken &p_open, const String &p_name, int p_depth, Variant &r_value) {
	Dictionary group;
	Array values;
	RONToken token;
	while (true) {
		bool end = false;
		if (!next_element(p_open, ')', token, end)) {
			return false;
		}
		if (end) {
			break;
		}
		if (values.is_empty() && !token.name.is_empty() && scanner.is_next(':')) {
			return parse_fields(p_open, token, p_name, p_depth, r_value);
		}
		note_line(token, p_depth);
		Variant value;
		if (!parse_value(token, p_depth + 1, value)) {
			return false;
		}
		values.push_back(value);
	}
	if (p_name.is_empty() && values.is_empty()) {
		group[RONMarks::UNIT] = String();
	} else {
		group[RONMarks::TUPLE] = p_name;
		group[RONMarks::VALUES] = values;
	}
	r_value = group;
	return true;
}

// The rest of `(...)` from its first field on.
bool RONTextParser::parse_fields(const RONToken &p_open, const RONToken &p_first, const String &p_name, int p_depth, Variant &r_value) {
	Dictionary group;
	group[RONMarks::STRUCT] = p_name;
	RONToken token = p_first;
	bool end = false;
	while (!end) {
		if (token.name.is_empty()) {
			return scanner.fail(vformat("Expected the name of a field, found %s.%s", scanner.describe(token), token.kind == RONToken::TEXT ? " It is written without quotes." : ""), token);
		}
		const String field = token.name;
		if (group.has(field)) {
			return scanner.fail(vformat("The field \"%s\" is there twice.", field), token);
		}
		note_line(token, p_depth);
		if (!expect_sign(':', "behind the name of the field") || !scanner.next(token)) {
			return false;
		}
		Variant value;
		if (!parse_value(token, p_depth + 1, value)) {
			return false;
		}
		group[field] = value;
		if (!next_element(p_open, ')', token, end)) {
			return false;
		}
	}
	r_value = group;
	return true;
}

// `Some(5)`. With `unwrap_variant_newtypes`, `Some(hp: 5)` stands for `Some((hp: 5))`, which Rust then refuses: it stays a group
// with the name `Some`, and so it is written again.
bool RONTextParser::parse_some(const RONToken &p_token, int p_depth, Variant &r_value) {
	if (!scanner.is_next('(')) {
		return scanner.fail("\"Some\" needs a value in brackets, such as Some(5).", p_token);
	}
	RONToken open;
	if (!scanner.next(open) || !parse_group(open, p_token.name, p_depth, r_value)) {
		return false;
	}
	const Dictionary group = r_value;
	if (group.has(RONMarks::TUPLE)) {
		const Array values = group[RONMarks::VALUES];
		if (values.size() == 1) {
			Dictionary some;
			some[RONMarks::SOME] = values[0];
			r_value = some;
			return true;
		}
	}
	if ((result.extensions & RONMarks::UNWRAP_VARIANT_NEWTYPES) == 0) {
		return scanner.fail("\"Some\" holds exactly one value, such as Some(5) or Some((1, 2)).", p_token);
	}
	return true;
}

bool RONTextParser::parse_value(const RONToken &p_token, int p_depth, Variant &r_value) {
	if (p_token.kind == RONToken::RANGE || (p_token.kind == RONToken::NUMBER && scanner.is_range_behind(p_token))) {
		return parse_range(p_token, r_value);
	}
	if (p_token.is_value()) {
		r_value = p_token.value;
		return true;
	}
	if (p_token.kind == RONToken::NAME) {
		const bool is_some = !p_token.raw && p_token.name == "Some";
		if (!is_some && !scanner.is_next('(')) {
			Dictionary unit;
			unit[RONMarks::UNIT] = p_token.name;
			r_value = unit;
			return true;
		}
		if (!enter(p_token, p_depth)) {
			return false;
		}
		if (is_some) {
			return parse_some(p_token, p_depth, r_value);
		}
		RONToken open;
		return scanner.next(open) && parse_group(open, p_token.name, p_depth, r_value);
	}
	if (p_token.is_sign('(') || p_token.is_sign('[') || p_token.is_sign('{')) {
		if (!enter(p_token, p_depth)) {
			return false;
		}
		if (p_token.sign == '(') {
			return parse_group(p_token, String(), p_depth, r_value);
		}
		return p_token.sign == '[' ? parse_list(p_token, p_depth, r_value) : parse_map(p_token, p_depth, r_value);
	}
	return scanner.fail(vformat("Expected a value, found %s.", scanner.describe(p_token)), p_token);
}

} // namespace

void RONParser::parse(const String &p_text, ParseResult &r_result) {
	r_result = ParseResult();
	RONTextParser parser(p_text, r_result);
	if (!parser.parse_document()) {
		r_result.value = Variant();
		r_result.error = ERR_PARSE_ERROR;
		r_result.message = parser.scanner.get_error();
		r_result.line = parser.scanner.get_error_line();
		r_result.column = parser.scanner.get_error_column();
	}
}
