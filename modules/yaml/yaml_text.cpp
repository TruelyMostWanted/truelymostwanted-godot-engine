/**************************************************************************/
/*  yaml_text.cpp                                                         */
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

#include "yaml_text.h"

#include "core/io/key_cache.h"
#include "core/io/number_text.h"
#include "core/math/math_defs.h"
#include "core/math/math_funcs.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
// Nesting limit for reading and writing; keeps the recursion within the small stack of the Web export.
static constexpr int YAML_MAX_DEPTH = 256;

namespace {

bool _is_blank(char32_t p_c) {
	return p_c == ' ' || p_c == '\t';
}

// Space, tab, line break or the end of the text (0).
bool _is_ws_or_end(char32_t p_c) {
	return p_c == 0 || p_c == ' ' || p_c == '\t' || p_c == '\n';
}

bool _is_flow_indicator(char32_t p_c) {
	return p_c == ',' || p_c == '[' || p_c == ']' || p_c == '{' || p_c == '}';
}

bool _parse_digits(const String &p_text, int p_from, int p_base, uint64_t &r_value) {
	if (p_from >= p_text.length()) {
		return false;
	}
	uint64_t value = 0;
	for (int i = p_from; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		int digit = -1;
		if (is_digit(c)) {
			digit = c - '0';
		} else if (c >= 'a' && c <= 'f') {
			digit = c - 'a' + 10;
		} else if (c >= 'A' && c <= 'F') {
			digit = c - 'A' + 10;
		}
		if (digit < 0 || digit >= p_base) {
			return false;
		}
		if (value > (UINT64_MAX - uint64_t(digit)) / uint64_t(p_base)) {
			value = UINT64_MAX; // Too large; reported by the caller.
			for (int j = i + 1; j < p_text.length(); j++) {
				const char32_t d = p_text[j];
				if (!(p_base == 16 ? is_hex_digit(d) : (d >= '0' && d < char32_t('0' + p_base)))) {
					return false;
				}
			}
			r_value = value;
			return true;
		}
		value = value * uint64_t(p_base) + uint64_t(digit);
	}
	r_value = value;
	return true;
}

// [-+]? ( \. [0-9]+ | [0-9]+ ( \. [0-9]* )? ) ( [eE] [-+]? [0-9]+ )?
bool _is_core_float(const String &p_text) {
	int i = 0;
	const int length = p_text.length();
	if (i < length && (p_text[i] == '-' || p_text[i] == '+')) {
		i++;
	}
	int digits = 0;
	while (i < length && is_digit(p_text[i])) {
		i++;
		digits++;
	}
	if (i < length && p_text[i] == '.') {
		i++;
		while (i < length && is_digit(p_text[i])) {
			i++;
			digits++;
		}
	}
	if (digits == 0) {
		return false;
	}
	if (i < length && (p_text[i] == 'e' || p_text[i] == 'E')) {
		i++;
		if (i < length && (p_text[i] == '-' || p_text[i] == '+')) {
			i++;
		}
		int exponent_digits = 0;
		while (i < length && is_digit(p_text[i])) {
			i++;
			exponent_digits++;
		}
		if (exponent_digits == 0) {
			return false;
		}
	}
	return i == length;
}

// Types a plain scalar by the YAML 1.2 core schema with the rules of the data files: only `true` and `false` are
// booleans, only `null`, `~` and the empty value are null; `+3`, `1_000`, dates and `12:30` are text. An integer outside
// 64 bits is read as a float and `r_warning` says so.
void _resolve_plain(const String &p_text, Variant &r_value, String *r_warning = nullptr) {
	if (p_text.is_empty() || p_text == "~" || p_text == "null") {
		r_value = Variant();
		return;
	}
	if (p_text == "true") {
		r_value = true;
		return;
	}
	if (p_text == "false") {
		r_value = false;
		return;
	}
	const char32_t first = p_text[0];
	if (first == '+') {
		r_value = p_text;
		return;
	}
	if (first == '.' || first == '-') {
		const String rest = first == '.' ? p_text : p_text.substr(1);
		if (rest == ".inf") {
			r_value = first == '-' ? -Math::INF : Math::INF;
			return;
		}
		if (first == '.' && p_text == ".nan") {
			r_value = Math::NaN;
			return;
		}
	}
	if (first == '0' && p_text.length() > 2 && (p_text[1] == 'x' || p_text[1] == 'o')) {
		uint64_t value = 0;
		if (_parse_digits(p_text, 2, p_text[1] == 'x' ? 16 : 8, value)) {
			if (value > uint64_t(INT64_MAX)) {
				r_value = double(value);
				if (r_warning != nullptr) {
					*r_warning = vformat("The integer '%s' is outside int64 and is read as float.", p_text);
				}
				return;
			}
			r_value = int64_t(value);
			return;
		}
	}
	{
		const bool negative = first == '-';
		const int from = negative ? 1 : 0;
		uint64_t value = 0;
		if (_parse_digits(p_text, from, 10, value)) {
			if (negative ? value > uint64_t(INT64_MAX) + 1 : value > uint64_t(INT64_MAX)) {
				r_value = NumberText::to_float(p_text);
				if (r_warning != nullptr) {
					*r_warning = vformat("The integer '%s' is outside int64 and is read as float.", p_text);
				}
				return;
			}
			if (negative) {
				r_value = value == uint64_t(INT64_MAX) + 1 ? INT64_MIN : -int64_t(value);
			} else {
				r_value = int64_t(value);
			}
			return;
		}
	}
	if (_is_core_float(p_text)) {
		r_value = NumberText::to_float(p_text);
		return;
	}
	r_value = p_text;
}

/////////////////////////////////////////////////////////////////////////////
// Reader.

struct YAMLTextParser {
	String text; // Line breaks normalized to "\n".
	const char32_t *src = nullptr;
	int len = 0;
	int pos = 0;
	int line = 1;
	int line_start = 0;

	String error;
	Error error_code = ERR_PARSE_ERROR;
	int error_line = 0;
	int error_column = 0;

	Array documents; // At least one; an empty text is one null document.
	PackedStringArray warnings;
	HashSet<String> warned;
	// Anchors of the document being read, and the bytes they and their aliases hold (capped, see YAMLText).
	HashMap<String, Variant> anchors;
	int64_t anchor_bytes = 0;
	int64_t copy_bytes = 0;
	// The last plain mapping key found by check_mapping_key(): where it starts and where its colon is, for parse_key().
	int key_check_from = -1;
	int key_check_colon = -1;
	KeyCache key_cache; // The plain keys.

	// What the next collection of the first document is, for the lines of the records.
	enum Role {
		ROLE_NONE,
		ROLE_TOP, // The mapping with the key `record_name`.
		ROLE_RECORDS, // Its elements or keys are the records.
	};
	String record_name;
	Role next_role = ROLE_NONE;
	int value_line = 0;
	PackedInt32Array record_lines;
	HashMap<String, int> repeated_keys; // A key that is there again: the last one counts.

	Role take_role() {
		const Role role = next_role;
		next_role = ROLE_NONE;
		return role;
	}

	void note_key(const String &p_key, bool p_new, int p_line) {
		if (p_new) {
			record_lines.push_back(p_line);
		} else {
			repeated_keys[p_key] = p_line;
		}
	}

	// Before the value of a key of the top mapping is read.
	void enter_top_key(const String &p_key, int p_line) {
		if (p_key == record_name) {
			next_role = ROLE_RECORDS;
			value_line = p_line;
			record_lines.clear();
		}
	}

	void apply_repeated_keys(const Dictionary &p_map) {
		if (repeated_keys.is_empty()) {
			return;
		}
		int idx = 0;
		for (const KeyValue<Variant, Variant> &kv : p_map) {
			const int *repeated = repeated_keys.getptr(kv.key);
			if (repeated) {
				record_lines.set(idx, *repeated);
			}
			idx++;
		}
		repeated_keys.clear();
	}

	struct State {
		int pos = 0;
		int line = 1;
		int line_start = 0;
	};

	State save() const {
		State state;
		state.pos = pos;
		state.line = line;
		state.line_start = line_start;
		return state;
	}

	void restore(const State &p_state) {
		pos = p_state.pos;
		line = p_state.line;
		line_start = p_state.line_start;
	}

	char32_t peek(int p_offset = 0) const {
		const int at = pos + p_offset;
		return (at >= 0 && at < len) ? src[at] : 0;
	}

	bool at_end() const { return pos >= len; }

	int column() const { return pos - line_start; }

	void advance() {
		if (pos < len) {
			if (src[pos] == '\n') {
				line++;
				line_start = pos + 1;
			}
			pos++;
		}
	}

	bool fail(const String &p_message) {
		return fail_at(line, column() + 1, p_message);
	}

	bool fail_at(int p_line, int p_column, const String &p_message, Error p_code = ERR_PARSE_ERROR) {
		if (error.is_empty()) {
			error = p_message;
			error_code = p_code;
			error_line = p_line;
			error_column = p_column;
		}
		return false;
	}

	void warn(int p_line, const String &p_message) {
		if (warned.has(p_message)) {
			return;
		}
		warned.insert(p_message);
		warnings.push_back(vformat("Line %d: %s", p_line, p_message));
	}

	// Whether Variant::duplicate() would cut off the innermost values.
	static bool is_too_deep_to_copy(const Variant &p_value, int p_depth = 0) {
		if (p_value.get_type() == Variant::ARRAY) {
			for (const Variant &item : Array(p_value)) {
				if (is_too_deep_to_copy(item, p_depth + 1)) {
					return true;
				}
			}
			return p_depth > MAX_RECURSION;
		}
		if (p_value.get_type() == Variant::DICTIONARY) {
			for (const KeyValue<Variant, Variant> &kv : Dictionary(p_value)) {
				if (is_too_deep_to_copy(kv.key, p_depth + 1) || is_too_deep_to_copy(kv.value, p_depth + 1)) {
					return true;
				}
			}
			return p_depth > MAX_RECURSION;
		}
		return false;
	}

	static int64_t estimate(const Variant &p_value, int p_depth = 0) {
		int64_t bytes = 16;
		if (p_depth > YAML_MAX_DEPTH) {
			return bytes;
		}
		if (p_value.get_type() == Variant::STRING) {
			bytes += String(p_value).length();
		} else if (p_value.get_type() == Variant::ARRAY) {
			const Array array = p_value;
			for (int i = 0; i < array.size(); i++) {
				bytes += estimate(array[i], p_depth + 1);
			}
		} else if (p_value.get_type() == Variant::DICTIONARY) {
			const Dictionary map = p_value;
			for (const KeyValue<Variant, Variant> &kv : map) {
				bytes += estimate(kv.key, p_depth + 1) + estimate(kv.value, p_depth + 1);
			}
		}
		return bytes;
	}

	void skip_blanks() {
		while (_is_blank(peek())) {
			advance();
		}
	}

	void skip_comment() {
		if (peek() != '#') {
			return;
		}
		while (!at_end() && peek() != '\n') {
			advance();
		}
	}

	// "---" or "..." at the start of a line, followed by a space or the end of the line.
	bool is_document_marker() const {
		if (column() != 0) {
			return false;
		}
		const char32_t c = peek();
		return (c == '-' || c == '.') && peek(1) == c && peek(2) == c && _is_ws_or_end(peek(3));
	}

	bool is_sequence_entry() const {
		return peek() == '-' && _is_ws_or_end(peek(1));
	}

	// Moves to the first character of the next line with content (skipping empty and comment lines).
	// r_indent is its indentation, or -1 at the end of the text and at a document marker.
	bool next_content_line(int &r_indent) {
		if (pos != line_start && !at_end()) {
			r_indent = column(); // Already at the content of a line.
			return true;
		}
		while (true) {
			if (at_end()) {
				r_indent = -1;
				return true;
			}
			int spaces = 0;
			while (peek(spaces) == ' ') {
				spaces++;
			}
			int blanks = spaces;
			while (_is_blank(peek(blanks))) {
				blanks++;
			}
			const char32_t c = peek(blanks);
			if (c == '\n' || c == 0 || c == '#') {
				while (!at_end() && peek() != '\n') {
					advance();
				}
				advance();
				continue;
			}
			pos += spaces; // Spaces hold no line break.
			if (blanks != spaces) {
				return fail("Tabs can't be used for indentation.");
			}
			r_indent = is_document_marker() ? -1 : spaces;
			return true;
		}
	}

	// After a value: blanks, a comment and the line break.
	bool finish_line() {
		skip_blanks();
		if (peek() == '#') {
			if (pos > line_start && !_is_blank(peek(-1))) {
				return fail("A comment needs a space before '#'.");
			}
			skip_comment();
		}
		if (at_end()) {
			return true;
		}
		if (peek() == '\n') {
			advance();
			return true;
		}
		if (peek() == ':') {
			return fail("A mapping value is not allowed here; check the indentation, or quote the value if it contains ': '.");
		}
		return fail(vformat("Unexpected '%s' after the value.", String::chr(peek())));
	}

	bool parse_plain_fast(int p_parent_indent, int &r_from, int &r_length);
	void resolve_plain_fast(int p_from, int p_length, Variant &r_value);
	bool parse(const String &p_text);
	bool parse_block_node(int p_parent_indent, bool p_allow_sequence_at_parent, Variant &r_value, int p_depth);
	bool parse_node_at(int p_indent, int p_parent_indent, Variant &r_value, int p_depth);
	bool check_mapping_key(bool &r_is_key);
	bool parse_key(String &r_key, bool &r_plain);
	bool parse_block_mapping(int p_indent, Dictionary &r_map, int p_depth);
	bool parse_block_mapping_entries(int p_indent, Dictionary &r_map, int p_depth, Vector<Dictionary> &r_merges, Role p_role);
	bool take_merge(const Variant &p_value, int p_line, int p_column, Vector<Dictionary> &r_merges);
	static void apply_merges(Dictionary &r_map, const Vector<Dictionary> &p_merges);
	bool read_anchor_name(String &r_name);
	bool store_anchor(const String &p_name, const Variant &p_value, int p_line, int p_column);
	bool resolve_alias(const String &p_name, int p_line, int p_column, Variant &r_value);
	bool read_properties(String &r_anchor, int &r_anchor_line, int &r_anchor_column, bool &r_any);
	bool parse_block_sequence(int p_indent, Array &r_array, int p_depth);
	bool parse_inline_value(int p_parent_indent, Variant &r_value, int p_depth, bool p_mapping_value = false);
	bool read_plain_line(String &r_text);
	bool parse_plain_block(int p_parent_indent, String &r_text);
	bool parse_quoted(String &r_text);
	bool parse_block_scalar(int p_parent_indent, String &r_text);
	bool read_tag();
	bool apply_scalar(const String &p_scalar, bool p_plain, Variant &r_value);
	bool skip_flow_space(int p_parent_indent, int p_open_line, int p_open_column, bool p_map);
	bool parse_flow_collection(int p_parent_indent, Variant &r_value, int p_depth);
	bool parse_flow_node(int p_parent_indent, Variant &r_value, int p_depth);
	bool read_plain_flow(String &r_text);
};

bool YAMLTextParser::parse(const String &p_text) {
	text = p_text.find_char('\r') >= 0 ? p_text.replace("\r\n", "\n").replace("\r", "\n") : p_text;
	if (!text.is_empty() && text[0] == 0xFEFF) {
		text = text.substr(1);
	}
	src = text.ptr();
	len = text.length();

	int indent = 0;
	// Directives.
	while (true) {
		if (!next_content_line(indent)) {
			return false;
		}
		if (indent != 0 || peek() != '%') {
			break;
		}
		// %YAML, %TAG and reserved directives are skipped: tags are ignored.
		while (!at_end() && peek() != '\n') {
			advance();
		}
		advance();
	}
	// Documents, each optionally started by "---" and ended by "...".
	documents.clear();
	while (true) {
		bool started = false;
		if (indent == -1 && !at_end() && peek() == '-') {
			// Document start "---".
			for (int i = 0; i < 3; i++) {
				advance();
			}
			skip_blanks();
			skip_comment();
			if (!at_end() && peek() != '\n') {
				return fail("Content on the line of '---' is not supported; start the document on the next line.");
			}
			advance();
			if (!next_content_line(indent)) {
				return false;
			}
			started = true;
		}
		Variant document;
		anchors.clear();
		anchor_bytes = 0;
		copy_bytes = 0;
		if (indent >= 0) {
			if (documents.is_empty()) {
				next_role = record_name.is_empty() ? ROLE_RECORDS : ROLE_TOP;
				value_line = line;
			}
			if (!parse_block_node(-1, false, document, 0)) {
				return false;
			}
			next_role = ROLE_NONE;
			if (!next_content_line(indent)) {
				return false;
			}
			if (indent >= 0) {
				return fail("Unexpected content after the document; check the indentation.");
			}
			started = true;
		}
		if (started || documents.is_empty()) {
			documents.push_back(document);
		}
		if (at_end()) {
			return true;
		}
		if (peek() == '.') {
			// Document end "...".
			for (int i = 0; i < 3; i++) {
				advance();
			}
			if (!finish_line()) {
				return false;
			}
			if (!next_content_line(indent)) {
				return false;
			}
			if (at_end()) {
				return true;
			}
		}
	}
}

bool YAMLTextParser::parse_block_node(int p_parent_indent, bool p_allow_sequence_at_parent, Variant &r_value, int p_depth) {
	int indent = 0;
	if (!next_content_line(indent)) {
		return false;
	}
	if (indent > p_parent_indent) {
		return parse_node_at(indent, p_parent_indent, r_value, p_depth);
	}
	if (p_allow_sequence_at_parent && indent >= 0 && indent == p_parent_indent && is_sequence_entry()) {
		// "key:" followed by "- item" lines at the indentation of the key.
		Array array;
		if (!parse_block_sequence(indent, array, p_depth + 1)) {
			return false;
		}
		r_value = array;
		return true;
	}
	r_value = Variant(); // Empty node.
	return true;
}

bool YAMLTextParser::parse_node_at(int p_indent, int p_parent_indent, Variant &r_value, int p_depth) {
	if (p_depth > YAML_MAX_DEPTH) {
		return fail(vformat("The document is nested deeper than %d levels.", YAML_MAX_DEPTH));
	}
	if (is_sequence_entry()) {
		Array array;
		if (!parse_block_sequence(p_indent, array, p_depth + 1)) {
			return false;
		}
		r_value = array;
		return true;
	}
	bool is_key = false;
	if (!check_mapping_key(is_key)) {
		return false;
	}
	if (is_key) {
		Dictionary map;
		if (!parse_block_mapping(p_indent, map, p_depth + 1)) {
			return false;
		}
		r_value = map;
		return true;
	}
	return parse_inline_value(p_parent_indent, r_value, p_depth);
}

bool YAMLTextParser::check_mapping_key(bool &r_is_key) {
	r_is_key = false;
	const char32_t c = peek();
	if (c == '?' && _is_ws_or_end(peek(1))) {
		return fail("Complex mapping keys ('?') are not supported.");
	}
	if (c == '"' || c == '\'') {
		int i = 1;
		while (peek(i) != 0 && peek(i) != '\n') {
			if (peek(i) == c) {
				if (c == '\'' && peek(i + 1) == '\'') {
					i += 2;
					continue;
				}
				break;
			}
			i += (c == '"' && peek(i) == '\\' && peek(i + 1) != '\n') ? 2 : 1;
		}
		if (peek(i) != c) {
			return true; // A quoted scalar over several lines: not a key.
		}
		i++;
		while (_is_blank(peek(i))) {
			i++;
		}
		r_is_key = peek(i) == ':' && _is_ws_or_end(peek(i + 1));
		return true;
	}
	if (c == '[' || c == '{' || c == '&' || c == '*' || c == '!' || c == '|' || c == '>' || c == '#') {
		return true; // Values; flow collections as keys are not supported.
	}
	for (int i = 0; peek(i) != 0 && peek(i) != '\n'; i++) {
		if (peek(i) == ':' && _is_ws_or_end(peek(i + 1))) {
			r_is_key = true;
			key_check_from = pos;
			key_check_colon = pos + i;
			return true;
		}
		if (peek(i) == '#' && i > 0 && _is_blank(peek(i - 1))) {
			break;
		}
	}
	return true;
}

bool YAMLTextParser::parse_key(String &r_key, bool &r_plain) {
	const char32_t c = peek();
	r_plain = c != '"' && c != '\'';
	if (r_plain) {
		const int from = pos;
		int last = pos;
		int stop = pos;
		if (key_check_from == pos) {
			// check_mapping_key() found the colon of this key already.
			stop = key_check_colon;
			last = stop;
			while (last > from && _is_blank(src[last - 1])) {
				last--;
			}
		} else {
			while (stop < len && src[stop] != '\n' && !(src[stop] == ':' && _is_ws_or_end(stop + 1 < len ? src[stop + 1] : 0))) {
				if (!_is_blank(src[stop])) {
					last = stop + 1;
				}
				stop++;
			}
		}
		pos = stop; // A key holds no line break.
		r_key = key_cache.get(src + from, last - from, [&]() { return text.substr(from, last - from); });
	} else if (!parse_quoted(r_key)) {
		return false;
	}
	skip_blanks();
	if (peek() != ':') {
		return fail("Expected ':' after the mapping key.");
	}
	advance();
	return true;
}

bool YAMLTextParser::parse_block_mapping(int p_indent, Dictionary &r_map, int p_depth) {
	Vector<Dictionary> merges;
	const Role role = take_role();
	if (!parse_block_mapping_entries(p_indent, r_map, p_depth, merges, role)) {
		return false;
	}
	if (role == ROLE_RECORDS) {
		apply_repeated_keys(r_map);
	}
	apply_merges(r_map, merges);
	return true;
}

bool YAMLTextParser::take_merge(const Variant &p_value, int p_line, int p_column, Vector<Dictionary> &r_merges) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		r_merges.push_back(p_value);
		return true;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY) {
				return fail_at(p_line, p_column, "A merge key '<<' takes an alias of a mapping or a list of such aliases.");
			}
			r_merges.push_back(list[i]);
		}
		return true;
	}
	return fail_at(p_line, p_column, "A merge key '<<' takes an alias of a mapping or a list of such aliases.");
}

// The entries of the merged mappings that the mapping does not have: own keys win, earlier aliases win over later ones.
void YAMLTextParser::apply_merges(Dictionary &r_map, const Vector<Dictionary> &p_merges) {
	for (int i = 0; i < p_merges.size(); i++) {
		for (const KeyValue<Variant, Variant> &kv : p_merges[i]) {
			if (!r_map.has(kv.key)) {
				r_map[kv.key] = kv.value;
			}
		}
	}
}

bool YAMLTextParser::parse_block_mapping_entries(int p_indent, Dictionary &r_map, int p_depth, Vector<Dictionary> &r_merges, Role p_role) {
	while (true) {
		const int key_line = line;
		const int key_column = column() + 1;
		String key;
		bool plain = false;
		if (!parse_key(key, plain)) {
			return false;
		}
		skip_blanks();
		if (p_role == ROLE_TOP) {
			enter_top_key(key, key_line);
		}
		Variant value;
		if (at_end() || peek() == '\n' || peek() == '#') {
			skip_comment();
			advance();
			if (!parse_block_node(p_indent, true, value, p_depth)) {
				return false;
			}
		} else if (!parse_inline_value(p_indent, value, p_depth, true)) {
			return false;
		}
		next_role = ROLE_NONE; // The value was no collection.
		if (plain && key == "<<") {
			if (!take_merge(value, key_line, key_column, r_merges)) {
				return false;
			}
		} else {
			const int before = r_map.size();
			Variant &slot = r_map[key];
			if (r_map.size() == before) {
				warn(key_line, vformat("The key \"%s\" is twice in one mapping, the last one wins.", key));
			}
			slot = value;
			if (p_role == ROLE_RECORDS) {
				note_key(key, r_map.size() > before, key_line);
			}
		}

		int indent = 0;
		if (!next_content_line(indent)) {
			return false;
		}
		if (indent < p_indent) {
			return true;
		}
		if (indent > p_indent) {
			return fail(vformat("Bad indentation: expected %d spaces (the mapping above) or less, found %d.", p_indent, indent));
		}
		if (is_sequence_entry()) {
			return fail("Expected a mapping key, found a sequence entry '-'; check the indentation.");
		}
		bool is_key = false;
		if (!check_mapping_key(is_key)) {
			return false;
		}
		if (!is_key) {
			return fail("Expected a mapping key ('key: value') at this indentation.");
		}
	}
}

bool YAMLTextParser::parse_block_sequence(int p_indent, Array &r_array, int p_depth) {
	const Role role = take_role();
	while (true) {
		if (role == ROLE_RECORDS) {
			record_lines.push_back(line);
		}
		advance(); // '-'
		skip_blanks();
		Variant item;
		if (at_end() || peek() == '\n' || peek() == '#') {
			skip_comment();
			advance();
			if (!parse_block_node(p_indent, false, item, p_depth)) {
				return false;
			}
		} else if (!parse_node_at(column(), p_indent, item, p_depth)) {
			// Compact form: "- key: value", "- - item" or "- value".
			return false;
		}
		r_array.push_back(item);

		int indent = 0;
		if (!next_content_line(indent)) {
			return false;
		}
		if (indent < p_indent) {
			return true;
		}
		if (indent > p_indent) {
			return fail(vformat("Bad indentation: expected %d spaces (the sequence above) or less, found %d.", p_indent, indent));
		}
		if (!is_sequence_entry()) {
			return true; // A key of the mapping that contains this sequence.
		}
	}
}

// A tag is read and ignored: the value reads as if it had none. One warning per tag.
bool YAMLTextParser::read_tag() {
	const int from = pos;
	const int tag_line = line;
	while (!_is_ws_or_end(peek()) && !_is_flow_indicator(peek())) {
		advance();
	}
	warn(tag_line, vformat("The tag '%s' is ignored.", text.substr(from, pos - from)));
	skip_blanks();
	return true;
}

bool YAMLTextParser::apply_scalar(const String &p_scalar, bool p_plain, Variant &r_value) {
	if (!p_plain) {
		r_value = p_scalar;
		return true;
	}
	String warning;
	_resolve_plain(p_scalar, r_value, &warning);
	if (!warning.is_empty()) {
		warn(line, warning);
	}
	return true;
}

bool YAMLTextParser::read_anchor_name(String &r_name) {
	advance(); // '&' or '*'
	const int from = pos;
	while (!_is_ws_or_end(peek()) && !_is_flow_indicator(peek())) {
		advance();
	}
	r_name = text.substr(from, pos - from);
	if (r_name.is_empty()) {
		return fail("An anchor or alias needs a name.");
	}
	return true;
}

bool YAMLTextParser::store_anchor(const String &p_name, const Variant &p_value, int p_line, int p_column) {
	if (p_name.is_empty()) {
		return true;
	}
	anchor_bytes += estimate(p_value);
	if (anchor_bytes > YAMLText::MAX_ANCHOR_BYTES) {
		return fail_at(p_line, p_column, "The anchored values of the document are larger than 16 MiB.", ERR_OUT_OF_MEMORY);
	}
	anchors[p_name] = p_value;
	return true;
}

bool YAMLTextParser::resolve_alias(const String &p_name, int p_line, int p_column, Variant &r_value) {
	const HashMap<String, Variant>::Iterator found = anchors.find(p_name);
	if (found == anchors.end()) {
		return fail_at(p_line, p_column, vformat("The alias '*%s' has no anchor before it.", p_name));
	}
	copy_bytes += estimate(found->value);
	if (copy_bytes > YAMLText::MAX_ANCHOR_BYTES) {
		return fail_at(p_line, p_column, "The aliases of the document expand to more than 16 MiB.", ERR_OUT_OF_MEMORY);
	}
	if (is_too_deep_to_copy(found->value)) {
		return fail_at(p_line, p_column, vformat("The value of the alias '*%s' is nested deeper than %d levels.", p_name, MAX_RECURSION + 1));
	}
	r_value = found->value.duplicate(true);
	return true;
}

// Tags and an anchor in front of a node, in any order; the tags are ignored.
bool YAMLTextParser::read_properties(String &r_anchor, int &r_anchor_line, int &r_anchor_column, bool &r_any) {
	r_any = false;
	while (peek() == '!' || peek() == '&') {
		r_any = true;
		if (peek() == '!') {
			if (!read_tag()) {
				return false;
			}
		} else {
			r_anchor_line = line;
			r_anchor_column = column() + 1;
			if (!read_anchor_name(r_anchor)) {
				return false;
			}
			skip_blanks();
		}
	}
	return true;
}

bool YAMLTextParser::parse_inline_value(int p_parent_indent, Variant &r_value, int p_depth, bool p_mapping_value) {
	if (p_depth > YAML_MAX_DEPTH) {
		return fail(vformat("The document is nested deeper than %d levels.", YAML_MAX_DEPTH));
	}
	String anchor;
	int anchor_line = line;
	int anchor_column = 1;
	bool has_properties = false;
	if (!read_properties(anchor, anchor_line, anchor_column, has_properties)) {
		return false;
	}
	if (has_properties) {
		if (at_end() || peek() == '\n' || peek() == '#') {
			skip_comment();
			advance();
			if (!parse_block_node(p_parent_indent, p_mapping_value, r_value, p_depth + 1)) {
				return false;
			}
		} else if (!parse_node_at(column(), p_parent_indent, r_value, p_depth + 1)) {
			return false;
		}
		return store_anchor(anchor, r_value, anchor_line, anchor_column);
	}
	const char32_t c = peek();
	if (c == '*') {
		const int alias_line = line;
		const int alias_column = column() + 1;
		String name;
		if (!read_anchor_name(name) || !resolve_alias(name, alias_line, alias_column, r_value)) {
			return false;
		}
		return finish_line();
	}
	String scalar;
	bool plain = false;
	if (c == '|' || c == '>') {
		// The block scalar reads its lines up to the start of the next line with content.
		if (!parse_block_scalar(p_parent_indent, scalar)) {
			return false;
		}
		return apply_scalar(scalar, false, r_value);
	}
	if (c == '[' || c == '{') {
		if (!parse_flow_collection(p_parent_indent, r_value, p_depth + 1)) {
			return false;
		}
		return finish_line();
	}
	if (c == '"' || c == '\'') {
		if (!parse_quoted(scalar)) {
			return false;
		}
	} else if (c == ',' || c == ']' || c == '}' || c == '@' || c == '`') {
		return fail(vformat("A plain value can't start with '%s'; quote the value.", String::chr(c)));
	} else if (at_end() || c == '\n' || c == '#') {
		plain = true; // Empty value.
	} else {
		int fast_from = 0;
		int fast_length = 0;
		if (parse_plain_fast(p_parent_indent, fast_from, fast_length)) {
			if (!finish_line()) {
				return false;
			}
			resolve_plain_fast(fast_from, fast_length, r_value);
			return true;
		}
		if (!parse_plain_block(p_parent_indent, scalar)) {
			return false;
		}
		plain = true;
	}
	if (!finish_line()) {
		return false;
	}
	return apply_scalar(scalar, plain, r_value);
}

// A plain value on one line that nothing continues: no `:` and `#` in it and a next line that is no continuation. Leaves
// `pos` at the end of the value, as read_plain_line() does.
bool YAMLTextParser::parse_plain_fast(int p_parent_indent, int &r_from, int &r_length) {
	int i = pos;
	int last = pos;
	while (i < len && src[i] != '\n') {
		const char32_t c = src[i];
		if (c == ':' || c == '#') {
			return false;
		}
		if (!_is_blank(c)) {
			last = i + 1;
		}
		i++;
	}
	if (i < len) {
		int next = i + 1;
		int spaces = 0;
		while (next + spaces < len && src[next + spaces] == ' ') {
			spaces++;
		}
		if (next + spaces < len) {
			const char32_t c = src[next + spaces];
			if (spaces > p_parent_indent || c == '\t' || c == '\n' || c == '#') {
				return false;
			}
		}
	}
	r_from = pos;
	r_length = last - pos;
	pos = last;
	return true;
}

// What _resolve_plain() makes of the text at `p_from`, without a String for a boolean and an integer of up to 18 digits.
void YAMLTextParser::resolve_plain_fast(int p_from, int p_length, Variant &r_value) {
	const char32_t *s = src + p_from;
	if (p_length == 4 && s[0] == 't' && s[1] == 'r' && s[2] == 'u' && s[3] == 'e') {
		r_value = true;
		return;
	}
	if (p_length == 5 && s[0] == 'f' && s[1] == 'a' && s[2] == 'l' && s[3] == 's' && s[4] == 'e') {
		r_value = false;
		return;
	}
	const bool negative = p_length > 0 && s[0] == '-';
	const int digits = p_length - (negative ? 1 : 0);
	if (digits >= 1 && digits <= 18) {
		int64_t value = 0;
		bool all = true;
		for (int i = negative ? 1 : 0; i < p_length; i++) {
			if (s[i] < '0' || s[i] > '9') {
				all = false;
				break;
			}
			value = value * 10 + (s[i] - '0');
		}
		if (all) {
			r_value = negative ? -value : value;
			return;
		}
	}
	String warning;
	_resolve_plain(text.substr(p_from, p_length), r_value, &warning);
	if (!warning.is_empty()) {
		warn(line, warning);
	}
}

bool YAMLTextParser::read_plain_line(String &r_text) {
	const int from = pos;
	int last = pos;
	while (!at_end() && peek() != '\n') {
		const char32_t c = peek();
		if (c == ':' && _is_ws_or_end(peek(1))) {
			return fail("A mapping value is not allowed here; check the indentation, or quote the value if it contains ': '.");
		}
		if (c == '#' && pos > from && _is_blank(peek(-1))) {
			break;
		}
		advance();
		if (!_is_blank(c)) {
			last = pos;
		}
	}
	r_text = text.substr(from, last - from);
	pos = last; // Trailing blanks and a comment are left for finish_line(); still on the same line.
	return true;
}

bool YAMLTextParser::parse_plain_block(int p_parent_indent, String &r_text) {
	if (!read_plain_line(r_text)) {
		return false;
	}
	while (true) {
		// Continuation lines: indented more than the parent node, folded with a space (empty lines give "\n").
		const State end_of_value = save();
		skip_blanks();
		if (peek() != '\n') {
			restore(end_of_value); // A comment or the end of the text.
			return true;
		}
		advance();
		int empty_lines = 0;
		bool continued = false;
		while (!at_end()) {
			int spaces = 0;
			while (peek(spaces) == ' ') {
				spaces++;
			}
			int blanks = spaces;
			while (_is_blank(peek(blanks))) {
				blanks++;
			}
			const char32_t c = peek(blanks);
			if (c == '\n') {
				empty_lines++;
				for (int i = 0; i <= blanks; i++) {
					advance();
				}
				continue;
			}
			if (c == 0 || c == '#' || spaces <= p_parent_indent || (spaces == 0 && (c == '-' || c == '.') && peek(1) == c && peek(2) == c && _is_ws_or_end(peek(3)))) {
				break;
			}
			for (int i = 0; i < blanks; i++) {
				advance();
			}
			bool is_key = false;
			if (!check_mapping_key(is_key)) {
				return false;
			}
			if (is_key) {
				return fail("Bad indentation: this mapping entry is indented more than the keys before it, so it would continue the value above.");
			}
			String part;
			if (!read_plain_line(part)) {
				return false;
			}
			r_text += empty_lines == 0 ? String(" ") : String("\n").repeat(empty_lines);
			r_text += part;
			continued = true;
			break;
		}
		if (!continued) {
			restore(end_of_value);
			return true;
		}
	}
}

bool YAMLTextParser::parse_quoted(String &r_text) {
	const char32_t quote = peek();
	const int open_line = line;
	const int open_column = column() + 1;
	{
		// A string on one line without escapes is the text between the quotes.
		int i = pos + 1;
		while (i < len && src[i] != quote && src[i] != '\n' && !(quote == '"' && src[i] == '\\')) {
			i++;
		}
		if (i < len && src[i] == quote && !(quote == '\'' && i + 1 < len && src[i + 1] == '\'')) {
			r_text = text.substr(pos + 1, i - pos - 1);
			pos = i + 1;
			return true;
		}
	}
	advance();
	String result;
	int keep = 0; // Length of `result` without blanks that a line break folds away.
	while (true) {
		if (at_end()) {
			return fail_at(open_line, open_column, quote == '"' ? "The double-quoted string is not closed." : "The single-quoted string is not closed.");
		}
		const char32_t c = peek();
		if (c == quote) {
			advance();
			if (quote == '\'' && peek() == '\'') {
				advance();
				result += '\'';
				keep = result.length();
				continue;
			}
			break;
		}
		if (c == '\n') {
			// Line folding: a single line break becomes a space, each further empty line a "\n".
			result = result.substr(0, keep);
			advance();
			int empty_lines = 0;
			while (true) {
				skip_blanks();
				if (peek() != '\n') {
					break;
				}
				advance();
				empty_lines++;
			}
			if (pos == line_start && is_document_marker()) {
				return fail_at(open_line, open_column, "The quoted string is not closed before the document marker.");
			}
			result += empty_lines == 0 ? String(" ") : String("\n").repeat(empty_lines);
			keep = result.length();
			continue;
		}
		if (quote == '"' && c == '\\') {
			advance();
			const char32_t e = peek();
			if (e == '\n') {
				// Escaped line break: the lines are joined without a space.
				advance();
				skip_blanks();
				keep = result.length();
				continue;
			}
			int hex_digits = 0;
			char32_t value = 0;
			switch (e) {
				case 'a':
					value = 0x07;
					break;
				case 'b':
					value = 0x08;
					break;
				case 't':
				case '\t':
					value = 0x09;
					break;
				case 'n':
					value = 0x0A;
					break;
				case 'v':
					value = 0x0B;
					break;
				case 'f':
					value = 0x0C;
					break;
				case 'r':
					value = 0x0D;
					break;
				case 'e':
					value = 0x1B;
					break;
				case ' ':
				case '"':
				case '/':
				case '\\':
					value = e;
					break;
				case 'N':
					value = 0x85;
					break;
				case '_':
					value = 0xA0;
					break;
				case 'L':
					value = 0x2028;
					break;
				case 'P':
					value = 0x2029;
					break;
				case 'x':
					hex_digits = 2;
					break;
				case 'u':
					hex_digits = 4;
					break;
				case 'U':
					hex_digits = 8;
					break;
				case '0':
					return fail("The escape '\\0' is not supported (strings can't contain the null character).");
				default:
					return fail(vformat("Invalid escape '\\%s'.", String::chr(e)));
			}
			advance();
			for (int i = 0; i < hex_digits; i++) {
				const char32_t h = peek();
				if (!is_hex_digit(h)) {
					return fail(vformat("Expected %d hexadecimal digits after '\\%s'.", hex_digits, String::chr(e)));
				}
				value = value * 16 + (is_digit(h) ? h - '0' : (h >= 'a' ? h - 'a' + 10 : h - 'A' + 10));
				advance();
			}
			if (hex_digits > 0 && (value == 0 || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))) {
				return fail(vformat("The escape gives the invalid character U+%X.", int64_t(value)));
			}
			result += value;
			keep = result.length();
			continue;
		}
		result += c;
		advance();
		if (!_is_blank(c)) {
			keep = result.length();
		}
	}
	r_text = result;
	return true;
}

bool YAMLTextParser::parse_block_scalar(int p_parent_indent, String &r_text) {
	const bool folded = peek() == '>';
	advance();
	int chomping = 0; // -1 strip, 0 clip, 1 keep.
	int explicit_indent = 0;
	for (int i = 0; i < 2; i++) {
		const char32_t c = peek();
		if ((c == '-' || c == '+') && chomping == 0) {
			chomping = c == '-' ? -1 : 1;
			advance();
		} else if (c >= '1' && c <= '9' && explicit_indent == 0) {
			explicit_indent = c - '0';
			advance();
		} else {
			break;
		}
	}
	const int before_comment = pos;
	skip_blanks();
	if (peek() == '#' && pos == before_comment) {
		return fail("A comment needs a space before '#'.");
	}
	skip_comment();
	if (!at_end() && peek() != '\n') {
		return fail(vformat("Unexpected '%s' in the block scalar header.", String::chr(peek())));
	}
	advance();

	const int base_indent = MAX(p_parent_indent, 0);
	int content_indent = explicit_indent > 0 ? base_indent + explicit_indent : -1;
	int leading_spaces = 0;
	Vector<String> lines; // Empty strings are empty lines.
	while (!at_end()) {
		const State line_begin = save();
		int spaces = 0;
		while (peek(spaces) == ' ') {
			spaces++;
		}
		const char32_t after = peek(spaces);
		if (after == '\n' || after == 0) {
			if (content_indent < 0) {
				leading_spaces = MAX(leading_spaces, spaces);
				lines.push_back(String());
			} else if (spaces > content_indent) {
				lines.push_back(String(" ").repeat(spaces - content_indent));
			} else {
				lines.push_back(String());
			}
			for (int i = 0; i <= spaces; i++) {
				advance();
			}
			continue;
		}
		if (content_indent < 0) {
			if (spaces <= p_parent_indent) {
				break;
			}
			content_indent = spaces;
			if (leading_spaces > content_indent) {
				return fail("A leading empty line of the block scalar has more spaces than its first line.");
			}
		}
		if (spaces < content_indent || (spaces == 0 && is_document_marker())) {
			restore(line_begin);
			break;
		}
		for (int i = 0; i < content_indent; i++) {
			advance();
		}
		const int from = pos;
		while (!at_end() && peek() != '\n') {
			advance();
		}
		lines.push_back(text.substr(from, pos - from));
		advance();
	}

	int last = int(lines.size()) - 1;
	while (last >= 0 && lines[last].is_empty()) {
		last--;
	}
	const int trailing = int(lines.size()) - 1 - last;
	String result;
	if (!folded) {
		for (int i = 0; i <= last; i++) {
			if (i > 0) {
				result += "\n";
			}
			result += lines[i];
		}
	} else {
		bool has_previous = false;
		bool previous_normal = false;
		int empty_lines = 0;
		for (int i = 0; i <= last; i++) {
			const String &part = lines[i];
			if (part.is_empty()) {
				empty_lines++;
				continue;
			}
			const bool normal = !_is_blank(part[0]);
			if (!has_previous) {
				result += String("\n").repeat(empty_lines);
			} else if (previous_normal && normal) {
				result += empty_lines == 0 ? String(" ") : String("\n").repeat(empty_lines);
			} else {
				result += String("\n").repeat(empty_lines + 1);
			}
			result += part;
			has_previous = true;
			previous_normal = normal;
			empty_lines = 0;
		}
	}
	if (chomping == 1) {
		result += String("\n").repeat(last >= 0 ? trailing + 1 : trailing);
	} else if (chomping == 0 && last >= 0) {
		result += "\n";
	}
	r_text = result;
	return true;
}

bool YAMLTextParser::skip_flow_space(int p_parent_indent, int p_open_line, int p_open_column, bool p_map) {
	const char *kind = p_map ? "mapping" : "sequence";
	const char *close = p_map ? "}" : "]";
	while (true) {
		const char32_t c = peek();
		if (_is_blank(c)) {
			advance();
		} else if (c == '#') {
			skip_comment();
		} else if (c == '\n') {
			advance();
			int spaces = 0;
			while (peek(spaces) == ' ') {
				spaces++;
			}
			int blanks = spaces;
			while (_is_blank(peek(blanks))) {
				blanks++;
			}
			const char32_t next = peek(blanks);
			if (next != '\n' && next != 0 && next != '#') {
				const bool marker = spaces == 0 && (next == '-' || next == '.') && peek(1) == next && peek(2) == next && _is_ws_or_end(peek(3));
				if (spaces <= p_parent_indent || marker) {
					return fail_at(p_open_line, p_open_column, vformat("The flow %s is not closed: expected ',' or '%s' before line %d.", kind, close, line));
				}
			}
		} else if (at_end()) {
			return fail_at(p_open_line, p_open_column, vformat("The flow %s is not closed: expected ',' or '%s' before the end of the text.", kind, close));
		} else {
			return true;
		}
	}
}

bool YAMLTextParser::read_plain_flow(String &r_text) {
	const int from = pos;
	int last = pos;
	while (!at_end() && peek() != '\n') {
		const char32_t c = peek();
		if (_is_flow_indicator(c)) {
			break;
		}
		if (c == ':' && (_is_ws_or_end(peek(1)) || _is_flow_indicator(peek(1)))) {
			break;
		}
		if (c == '#' && pos > from && _is_blank(peek(-1))) {
			break;
		}
		advance();
		if (!_is_blank(c)) {
			last = pos;
		}
	}
	r_text = text.substr(from, last - from);
	return true;
}

bool YAMLTextParser::parse_flow_node(int p_parent_indent, Variant &r_value, int p_depth) {
	if (p_depth > YAML_MAX_DEPTH) {
		return fail(vformat("The document is nested deeper than %d levels.", YAML_MAX_DEPTH));
	}
	String anchor;
	int anchor_line = line;
	int anchor_column = 1;
	bool has_properties = false;
	if (!read_properties(anchor, anchor_line, anchor_column, has_properties)) {
		return false;
	}
	const char32_t c = peek();
	if (c == '*') {
		const int alias_line = line;
		const int alias_column = column() + 1;
		String name;
		return read_anchor_name(name) && resolve_alias(name, alias_line, alias_column, r_value);
	}
	if (c == '[' || c == '{') {
		return parse_flow_collection(p_parent_indent, r_value, p_depth + 1) && store_anchor(anchor, r_value, anchor_line, anchor_column);
	}
	String scalar;
	bool plain = false;
	if (c == '"' || c == '\'') {
		if (!parse_quoted(scalar)) {
			return false;
		}
	} else if (c == '|' || c == '>' || c == '@' || c == '`' || c == '#' || c == '%') {
		return fail(vformat("A plain value can't start with '%s'; quote the value.", String::chr(c)));
	} else {
		if (!read_plain_flow(scalar)) {
			return false;
		}
		if (scalar.is_empty() && !has_properties) {
			return fail("Expected a value.");
		}
		plain = true;
	}
	return apply_scalar(scalar, plain, r_value) && store_anchor(anchor, r_value, anchor_line, anchor_column);
}

bool YAMLTextParser::parse_flow_collection(int p_parent_indent, Variant &r_value, int p_depth) {
	if (p_depth > YAML_MAX_DEPTH) {
		return fail(vformat("The document is nested deeper than %d levels.", YAML_MAX_DEPTH));
	}
	const bool is_map = peek() == '{';
	const char32_t close = is_map ? '}' : ']';
	const int open_line = line;
	const int open_column = column() + 1;
	const Role role = take_role();
	advance();
	Dictionary map;
	Array array;
	Vector<Dictionary> merges;
	while (true) {
		if (!skip_flow_space(p_parent_indent, open_line, open_column, is_map)) {
			return false;
		}
		if (peek() == close) {
			advance();
			break;
		}
		if (peek() == ',') {
			return fail("Expected a value before ','.");
		}
		if (is_map) {
			const int key_line = line;
			const int key_column = column() + 1;
			const char32_t c = peek();
			String key;
			bool plain_key = false;
			if (c == '"' || c == '\'') {
				if (!parse_quoted(key)) {
					return false;
				}
			} else if (c == '[' || c == '{') {
				return fail("Flow collections can't be mapping keys.");
			} else if (c == '?' && _is_ws_or_end(peek(1))) {
				return fail("Complex mapping keys ('?') are not supported.");
			} else if (c == '&' || c == '*' || c == '!') {
				return fail("Anchors, aliases and tags are not supported on mapping keys.");
			} else {
				if (!read_plain_flow(key)) {
					return false;
				}
				plain_key = true;
			}
			if (!skip_flow_space(p_parent_indent, open_line, open_column, is_map)) {
				return false;
			}
			if (role == ROLE_TOP) {
				enter_top_key(key, key_line);
			}
			Variant value;
			if (peek() == ':') {
				advance();
				if (!skip_flow_space(p_parent_indent, open_line, open_column, is_map)) {
					return false;
				}
				if (peek() != ',' && peek() != close) {
					if (!parse_flow_node(p_parent_indent, value, p_depth)) {
						return false;
					}
				}
			}
			next_role = ROLE_NONE; // The value was no collection.
			if (plain_key && key == "<<") {
				if (!take_merge(value, key_line, key_column, merges)) {
					return false;
				}
			} else {
				if (role == ROLE_RECORDS) {
					note_key(key, !map.has(key), key_line);
				}
				if (map.has(key)) {
					warn(key_line, vformat("The key \"%s\" is twice in one mapping, the last one wins.", key));
				}
				map[key] = value;
			}
		} else {
			if (role == ROLE_RECORDS) {
				record_lines.push_back(line);
			}
			Variant item;
			if (!parse_flow_node(p_parent_indent, item, p_depth)) {
				return false;
			}
			if (!skip_flow_space(p_parent_indent, open_line, open_column, is_map)) {
				return false;
			}
			if (peek() == ':') {
				return fail("Mappings inside flow sequences need braces: write '[{a: 1}]' instead of '[a: 1]'.");
			}
			array.push_back(item);
		}
		if (!skip_flow_space(p_parent_indent, open_line, open_column, is_map)) {
			return false;
		}
		if (peek() == ',') {
			advance();
			continue;
		}
		if (peek() == close) {
			advance();
			break;
		}
		return fail(vformat("Expected ',' or '%s' in the flow %s that starts on line %d, found '%s'.", String::chr(close), is_map ? "mapping" : "sequence", open_line, String::chr(peek())));
	}
	if (is_map) {
		if (role == ROLE_RECORDS) {
			apply_repeated_keys(map);
		}
		apply_merges(map, merges);
		r_value = map;
	} else {
		r_value = array;
	}
	return true;
}

/////////////////////////////////////////////////////////////////////////////
// Writer.

struct YAMLTextEmitter {
	String error;
	HashSet<const void *> stack;
	int indent_width = 2;
	bool flow = false;
	bool sort_keys = false;
	bool single_quotes = false;

	struct Entry {
		String key;
		Variant value;
		bool operator<(const Entry &p_other) const { return key < p_other.key; }
	};

	bool enter(const void *p_id, const String &p_where) {
		if (stack.has(p_id)) {
			error = vformat("'%s' contains itself; cycles can't be written as YAML.", p_where);
			return false;
		}
		if (stack.size() >= uint32_t(YAML_MAX_DEPTH)) {
			error = vformat("'%s' is nested deeper than %d levels.", p_where, YAML_MAX_DEPTH);
			return false;
		}
		stack.insert(p_id);
		return true;
	}

	// Collections written as blocks over several lines. Empty collections stay on one line: `[]` and `{}`.
	static bool is_container(const Variant &p_value) {
		if (p_value.get_type() == Variant::DICTIONARY) {
			// A record of only null values has no entries (null leaves the name out): it is written `{}`.
			for (const KeyValue<Variant, Variant> &kv : Dictionary(p_value)) {
				if (kv.value.get_type() != Variant::NIL) {
					return true;
				}
			}
			return false;
		}
		if (p_value.is_array()) {
			return !Array(p_value).is_empty();
		}
		return false;
	}

	static bool is_string(const Variant &p_value) {
		return p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME || p_value.get_type() == Variant::NODE_PATH;
	}

	// Whether the text can be written without quotes and reads back as the same string, also in YAML 1.1 tools.
	static bool is_plain_safe(const String &p_text, bool p_flow) {
		if (p_text.is_empty()) {
			return false;
		}
		Variant resolved;
		_resolve_plain(p_text, resolved);
		if (resolved.get_type() != Variant::STRING) {
			return false;
		}
		const String lower = p_text.to_lower();
		if (lower == "true" || lower == "false" || lower == "null" || lower == "~" || lower == "yes" || lower == "no" || lower == "on" || lower == "off" || lower == "y" || lower == "n") {
			return false;
		}
		if (lower == ".inf" || lower == "-.inf" || lower == "+.inf" || lower == ".nan") {
			return false;
		}
		if (p_text == "<<" || p_text == "=" || p_text.begins_with("...")) {
			return false;
		}
		// Number, date and time forms: sign, digits and the characters of such forms only.
		{
			int from = 0;
			if (p_text[0] == '+' || p_text[0] == '-') {
				from = 1;
			}
			const bool starts_number = from < p_text.length() && (is_digit(p_text[from]) || (p_text[from] == '.' && from + 1 < p_text.length() && is_digit(p_text[from + 1])));
			if (starts_number) {
				bool only_number_characters = true;
				for (int i = from; i < p_text.length(); i++) {
					const char32_t c = p_text[i];
					if (!(is_hex_digit(c) || c == '_' || c == '.' || c == ':' || c == '-' || c == '+' || c == ',' || c == 'x' || c == 'X' || c == 'o' || c == 'O' || c == 'T' || c == 'Z' || c == 't' || c == 'z' || c == ' ')) {
						only_number_characters = false;
						break;
					}
				}
				if (only_number_characters) {
					return false;
				}
			}
		}
		const char32_t first = p_text[0];
		if (String("-?:,[]{}#&*!|>'\"%@`").contains_char(first) || _is_blank(first) || _is_blank(p_text[p_text.length() - 1])) {
			return false;
		}
		if (p_text[p_text.length() - 1] == ':') {
			return false;
		}
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			if (c < 0x20 || c == 0x7F || c == 0x85 || c == 0xFEFF || c == 0x2028 || c == 0x2029) {
				return false;
			}
			const char32_t next = i + 1 < p_text.length() ? p_text[i + 1] : 0;
			if (c == ':' && (_is_ws_or_end(next) || (p_flow && _is_flow_indicator(next)))) {
				return false;
			}
			if (c == '#' && i > 0 && _is_blank(p_text[i - 1])) {
				return false;
			}
			if (p_flow && _is_flow_indicator(c)) {
				return false;
			}
		}
		return true;
	}

	// A text with a line break or a control character is always double-quoted: single quotes cannot escape it.
	static bool needs_double_quotes(const String &p_text) {
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			if (c < 0x20 || c == 0x7F || c == 0x85 || c == 0xFEFF || c == 0x2028 || c == 0x2029) {
				return true;
			}
		}
		return false;
	}

	static String quote(const String &p_text) {
		String result = "\"";
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			switch (c) {
				case '"':
					result += "\\\"";
					break;
				case '\\':
					result += "\\\\";
					break;
				case '\n':
					result += "\\n";
					break;
				case '\t':
					result += "\\t";
					break;
				case '\r':
					result += "\\r";
					break;
				case 0x08:
					result += "\\b";
					break;
				case 0x0C:
					result += "\\f";
					break;
				case 0x1B:
					result += "\\e";
					break;
				case 0x85:
					result += "\\N";
					break;
				case 0x2028:
					result += "\\L";
					break;
				case 0x2029:
					result += "\\P";
					break;
				case 0xFEFF:
					result += "\\uFEFF";
					break;
				default:
					if (c < 0x20 || c == 0x7F) {
						result += "\\x" + String::num_int64(c, 16, true).lpad(2, "0");
					} else {
						result += c;
					}
					break;
			}
		}
		return result + "\"";
	}

	static String quote_single(const String &p_text) {
		return "'" + p_text.replace("'", "''") + "'";
	}

	String quote_text(const String &p_text) const {
		if (single_quotes && !needs_double_quotes(p_text)) {
			return quote_single(p_text);
		}
		return quote(p_text);
	}

	String text_scalar(const String &p_text, bool p_flow) const {
		return is_plain_safe(p_text, p_flow) ? p_text : quote_text(p_text);
	}

	static String number(double p_value) {
		if (Math::is_nan(p_value)) {
			return ".nan";
		}
		if (Math::is_inf(p_value)) {
			return p_value > 0 ? ".inf" : "-.inf";
		}
		const String result = String::num_scientific(p_value);
		if (result.contains_char('.') || result.contains_char('e') || result.contains_char('E')) {
			return result;
		}
		return result + ".0";
	}

	bool collect_entries(const Dictionary &p_map, const String &p_where, Vector<Entry> &r_entries) {
		HashSet<String> seen;
		for (const KeyValue<Variant, Variant> &kv : p_map) {
			Entry entry;
			entry.key = kv.key;
			entry.value = kv.value;
			if (seen.has(entry.key)) {
				error = vformat("'%s' has two keys that are both written as \"%s\".", p_where, entry.key);
				return false;
			}
			seen.insert(entry.key);
			r_entries.push_back(entry);
		}
		if (sort_keys) {
			r_entries.sort();
		}
		return true;
	}

	// A scalar, or an empty or flow collection, on one line.
	bool write_inline(const Variant &p_value, const String &p_where, String &r_text) {
		switch (p_value.get_type()) {
			case Variant::NIL:
				r_text += "null";
				return true;
			case Variant::BOOL:
				r_text += bool(p_value) ? "true" : "false";
				return true;
			case Variant::INT:
				r_text += itos(int64_t(p_value));
				return true;
			case Variant::FLOAT:
				r_text += number(double(p_value));
				return true;
			case Variant::STRING:
			case Variant::STRING_NAME:
			case Variant::NODE_PATH:
				r_text += text_scalar(String(p_value), flow);
				return true;
			case Variant::DICTIONARY: {
				const Dictionary map = p_value;
				if (!enter(map.id(), p_where)) {
					return false;
				}
				Vector<Entry> entries;
				if (!collect_entries(map, p_where, entries)) {
					return false;
				}
				r_text += "{";
				int written = 0;
				for (int i = 0; i < entries.size(); i++) {
					if (!flow && entries[i].value.get_type() == Variant::NIL) {
						continue;
					}
					if (written++ > 0) {
						r_text += ", ";
					}
					r_text += text_scalar(entries[i].key, true) + ": ";
					if (!write_inline(entries[i].value, p_where + "." + entries[i].key, r_text)) {
						return false;
					}
				}
				r_text += "}";
				stack.erase(map.id());
				return true;
			}
			case Variant::OBJECT:
			case Variant::RID:
			case Variant::CALLABLE:
			case Variant::SIGNAL:
				error = vformat("'%s' has the type %s, which can't be written as YAML.", p_where, Variant::get_type_name(p_value.get_type()));
				return false;
			default:
				break;
		}
		if (p_value.is_array()) {
			const Array array = p_value;
			const bool shared = p_value.get_type() == Variant::ARRAY;
			if (shared && !enter(array.id(), p_where)) {
				return false;
			}
			r_text += "[";
			for (int i = 0; i < array.size(); i++) {
				if (i > 0) {
					r_text += ", ";
				}
				if (!write_inline(array[i], p_where + "[" + itos(i) + "]", r_text)) {
					return false;
				}
			}
			r_text += "]";
			if (shared) {
				stack.erase(array.id());
			}
			return true;
		}
		// Godot types without YAML syntax (Vector2, Color, ...) as strings, like JSON.stringify().
		r_text += text_scalar(String(p_value), flow);
		return true;
	}

	// The value after "key:" or "-": a nested block on the next lines, a literal block scalar or an inline value.
	bool write_value(const Variant &p_value, int p_column, const String &p_where, String &r_text) {
		if (p_value.get_type() == Variant::DICTIONARY && is_container(p_value)) {
			r_text += "\n";
			return write_mapping(p_value, p_column, false, p_where, r_text);
		}
		if (p_value.is_array() && is_container(p_value)) {
			r_text += "\n";
			return write_sequence(p_value, p_column, false, p_where, r_text);
		}
		r_text += " ";
		if (!write_inline(p_value, p_where, r_text)) {
			return false;
		}
		r_text += "\n";
		return true;
	}

	bool write_mapping(const Dictionary &p_map, int p_column, bool p_inline_first, const String &p_where, String &r_text) {
		if (!enter(p_map.id(), p_where)) {
			return false;
		}
		Vector<Entry> entries;
		if (!collect_entries(p_map, p_where, entries)) {
			return false;
		}
		const String indent = String(" ").repeat(p_column);
		bool first = true;
		for (int i = 0; i < entries.size(); i++) {
			if (!flow && entries[i].value.get_type() == Variant::NIL) {
				continue; // null: the name is left out.
			}
			if (!first || !p_inline_first) {
				r_text += indent;
			}
			first = false;
			r_text += text_scalar(entries[i].key, false) + ":";
			if (!write_value(entries[i].value, p_column + indent_width, p_where.is_empty() ? entries[i].key : p_where + "." + entries[i].key, r_text)) {
				return false;
			}
		}
		stack.erase(p_map.id());
		return true;
	}

	bool write_sequence(const Variant &p_array, int p_column, bool p_inline_first, const String &p_where, String &r_text) {
		const Array array = p_array;
		const bool shared = p_array.get_type() == Variant::ARRAY;
		if (shared && !enter(array.id(), p_where)) {
			return false;
		}
		const String indent = String(" ").repeat(p_column);
		for (int i = 0; i < array.size(); i++) {
			if (i > 0 || !p_inline_first) {
				r_text += indent;
			}
			r_text += "-";
			const Variant item = array[i];
			const String where = p_where + "[" + itos(i) + "]";
			// Nested collections start on the line of the "-" (compact form), two columns further in.
			if (item.get_type() == Variant::DICTIONARY && is_container(item)) {
				r_text += " ";
				if (!write_mapping(item, p_column + 2, true, where, r_text)) {
					return false;
				}
			} else if (item.is_array() && is_container(item)) {
				r_text += " ";
				if (!write_sequence(item, p_column + 2, true, where, r_text)) {
					return false;
				}
			} else if (!write_value(item, p_column + 2, where, r_text)) {
				return false;
			}
		}
		if (shared) {
			stack.erase(array.id());
		}
		return true;
	}

	bool write_document(const Variant &p_data, String &r_text) {
		if (!flow) {
			if (p_data.get_type() == Variant::DICTIONARY && is_container(p_data)) {
				return write_mapping(p_data, 0, false, String(), r_text);
			}
			if (p_data.is_array() && is_container(p_data)) {
				return write_sequence(p_data, 0, false, String(), r_text);
			}
		}
		if (!write_inline(p_data, "data", r_text)) {
			return false;
		}
		r_text += "\n";
		return true;
	}
};

} // namespace

/////////////////////////////////////////////////////////////////////////////
// YAMLText.

void YAMLText::parse(const String &p_text, ParseResult &r_result, const String &p_record_name) {
	YAMLTextParser parser;
	parser.record_name = p_record_name;
	const bool ok = parser.parse(p_text);
	r_result.warnings = parser.warnings;
	if (!ok) {
		r_result.documents.clear();
		r_result.error = parser.error_code;
		r_result.message = parser.error;
		r_result.line = parser.error_line;
		r_result.column = parser.error_column;
		return;
	}
	r_result.documents = parser.documents;
	r_result.value_line = parser.value_line;
	r_result.record_lines = parser.record_lines;
	r_result.error = OK;
	r_result.message = String();
	r_result.line = 0;
	r_result.column = 0;
}

static void _setup_emitter(YAMLTextEmitter &r_emitter, const YAMLText::EmitOptions &p_options) {
	r_emitter.flow = p_options.flow;
	r_emitter.sort_keys = p_options.sort_keys;
	r_emitter.single_quotes = p_options.single_quotes;
	r_emitter.indent_width = CLAMP(p_options.indent_width, 1, 8);
}

Error YAMLText::emit_document(const Variant &p_value, const EmitOptions &p_options, String &r_text, String &r_error) {
	YAMLTextEmitter emitter;
	_setup_emitter(emitter, p_options);
	String text;
	if (!emitter.write_document(p_value, text)) {
		r_error = emitter.error;
		return ERR_INVALID_DATA;
	}
	r_text = text;
	return OK;
}

Error YAMLText::emit_items(const Array &p_items, const EmitOptions &p_options, int p_column, String &r_text, String &r_error) {
	YAMLTextEmitter emitter;
	_setup_emitter(emitter, p_options);
	String text;
	if (!emitter.write_sequence(p_items, p_column, false, "records", text)) {
		r_error = emitter.error;
		return ERR_INVALID_DATA;
	}
	r_text = text;
	return OK;
}

String YAMLText::key_text(const String &p_key, const EmitOptions &p_options) {
	YAMLTextEmitter emitter;
	_setup_emitter(emitter, p_options);
	return emitter.text_scalar(p_key, false);
}
