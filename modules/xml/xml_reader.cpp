/**************************************************************************/
/*  xml_reader.cpp                                                        */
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

#include "xml_reader.h"

#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

void XMLReader::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_line = source.get_line();
	}
	eof = true;
	has_child = false;
}

void XMLReader::_warn(const String &p_message) {
	warnings.push_back(vformat("Line %d: %s", source.get_line(), p_message));
}

void XMLReader::_start(const Ref<XMLOptions> &p_options) {
	options = XMLOptions::resolve(p_options);
	opened = true;
}

Ref<XMLReader> XMLReader::open(const String &p_path, const Ref<XMLOptions> &p_options) {
	Ref<XMLReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	const Error err = reader->source.open_file(p_path);
	if (err != OK) {
		reader->opened = false;
		reader->_fail(err, vformat("Cannot open \"%s\": %s", p_path, error_names[err == ERR_FILE_IS_DIRECTORY || err == ERR_FILE_NO_PERMISSION || err == ERR_FILE_ALREADY_IN_USE ? pick_specific_error(ERR_FILE_CANT_OPEN, err) : err]));
		reader->error_line = 0;
	}
	return reader;
}

Ref<XMLReader> XMLReader::open_text(const String &p_text, const Ref<XMLOptions> &p_options) {
	Ref<XMLReader> reader;
	reader.instantiate();
	reader->_start(p_options);
	reader->source.open_text(p_text);
	return reader;
}

// ---- Characters ----

bool XMLReader::_expect(char p_char) {
	if (source.peek() == (unsigned char)p_char) {
		source.next();
		return true;
	}
	_fail(ERR_PARSE_ERROR, vformat("Expected \"%s\".", String::chr(p_char)));
	return false;
}

void XMLReader::_skip_space() {
	int c = source.peek();
	while (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
		source.next();
		c = source.peek();
	}
}

bool XMLReader::_read_name(String &r_name, const NameEntry **r_entry) {
	if (r_entry) {
		*r_entry = nullptr;
	}
	// Fast path: the whole name is in the chunk; a known name gives its String without a copy.
	const uint8_t *window = source.window();
	const int64_t available = source.window_size();
	if (available > 0 && XMLText::is_name_start(char32_t(window[0]))) {
		int64_t length = 1;
		while (length < available && XMLText::is_name_char(char32_t(window[length]))) {
			length++;
		}
		if (length < available && length <= 64) {
			for (const NameEntry *entry : name_cache) {
				if (entry->bytes.size() == length && memcmp(entry->bytes.ptr(), window, length) == 0) {
					source.skip(length, 0);
					r_name = entry->name;
					if (r_entry) {
						*r_entry = entry;
					}
					return true;
				}
			}
			String name = String::utf8((const char *)window, length);
			if (name_cache.size() < NAME_CACHE_SIZE) {
				NameEntry *entry = memnew(NameEntry);
				entry->name = name;
				entry->bytes.resize(length);
				memcpy(entry->bytes.ptr(), window, length);
				name_cache.push_back(entry);
				if (r_entry) {
					*r_entry = entry;
				}
			}
			source.skip(length, 0);
			r_name = name;
			return true;
		}
	}
	LocalVector<uint8_t> bytes;
	int c = source.peek();
	if (c < 0 || !XMLText::is_name_start(char32_t(c))) {
		_fail(ERR_PARSE_ERROR, "Expected a name.");
		return false;
	}
	while (c >= 0 && XMLText::is_name_char(char32_t(c))) {
		bytes.push_back(uint8_t(source.next()));
		c = source.peek();
		if (bytes.size() > 4096) {
			_fail(ERR_PARSE_ERROR, "A name is longer than 4096 bytes.");
			return false;
		}
	}
	r_name = String::utf8((const char *)bytes.ptr(), bytes.size());
	return true;
}

// Takes `<bytes of the open name>>` when it is all in the chunk; takes nothing otherwise.
bool XMLReader::_match_end_name(const NameEntry *p_entry) {
	if (!p_entry) {
		return false;
	}
	const int64_t length = p_entry->bytes.size();
	if (source.window_size() > length && memcmp(source.window(), p_entry->bytes.ptr(), length) == 0 && source.window()[length] == '>') {
		source.skip(length + 1, 0);
		return true;
	}
	return false;
}

void XMLReader::_clear_names() {
	for (NameEntry *entry : name_cache) {
		memdelete(entry);
	}
	name_cache.clear();
}

// After the `&`: one of the five predefined entities or a character number.
bool XMLReader::_read_reference(LocalVector<uint8_t> &r_bytes) {
	LocalVector<uint8_t> name_bytes;
	int c = source.next();
	while (c >= 0 && c != ';' && name_bytes.size() < 16) {
		name_bytes.push_back(uint8_t(c));
		c = source.next();
	}
	if (c != ';') {
		_fail(ERR_PARSE_ERROR, "A reference \"&...\" has no \";\".");
		return false;
	}
	const String name = String::utf8((const char *)name_bytes.ptr(), name_bytes.size());
	char32_t result = 0;
	if (name == "amp") {
		result = '&';
	} else if (name == "lt") {
		result = '<';
	} else if (name == "gt") {
		result = '>';
	} else if (name == "quot") {
		result = '"';
	} else if (name == "apos") {
		result = '\'';
	} else if (name.begins_with("#x") && name.length() > 2 && name.substr(2).is_valid_hex_number(false)) {
		result = char32_t(name.substr(2).hex_to_int());
	} else if (name.begins_with("#") && name.length() > 1 && name.substr(1).is_valid_int()) {
		result = char32_t(name.substr(1).to_int());
	} else {
		_fail(ERR_PARSE_ERROR, vformat("The entity \"&%s;\" is not known: only &amp; &lt; &gt; &quot; &apos; and character numbers are read.", name));
		return false;
	}
	if (result == 0 || result > 0x10FFFF || (result >= 0xD800 && result <= 0xDFFF) || (result < 0x20 && result != '\t' && result != '\n' && result != '\r') || result == 0xFFFE || result == 0xFFFF) {
		_fail(ERR_INVALID_DATA, vformat("The reference \"&%s;\" is not a character XML can hold.", name));
		return false;
	}
	XMLText::append_utf8(r_bytes, result);
	return true;
}

bool XMLReader::_read_attribute_value(String &r_value) {
	const int quote = source.next();
	if (quote != '"' && quote != '\'') {
		_fail(ERR_PARSE_ERROR, "An attribute value must be in quotes.");
		return false;
	}
	LocalVector<uint8_t> bytes;
	while (true) {
		const int c = source.next();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, "The file ends inside an attribute value.");
			return false;
		}
		if (c == quote) {
			break;
		}
		if (c == '<') {
			_fail(ERR_PARSE_ERROR, "An attribute value cannot hold \"<\".");
			return false;
		}
		if (c == '&') {
			if (!_read_reference(bytes)) {
				return false;
			}
		} else {
			bytes.push_back(uint8_t(c));
		}
		if (source.get_consumed() - record_start > XMLText::MAX_RECORD_SIZE) {
			_fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.");
			return false;
		}
	}
	r_value = String::utf8((const char *)bytes.ptr(), bytes.size());
	return true;
}

// Skips to the end of `p_end` (`-->`, `?>`, `]]>`).
bool XMLReader::_skip_until(const char *p_end) {
	LocalVector<uint8_t> bytes;
	return _read_until(p_end, bytes);
}

// Reads up to `p_end` and leaves the text before it in `r_bytes`.
bool XMLReader::_read_until(const char *p_end, LocalVector<uint8_t> &r_bytes) {
	const uint32_t length = strlen(p_end);
	const uint32_t start = r_bytes.size();
	while (true) {
		const int c = source.next();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("The file ends before \"%s\".", String(p_end)));
			return false;
		}
		r_bytes.push_back(uint8_t(c));
		if (r_bytes.size() - start >= length && memcmp(r_bytes.ptr() + r_bytes.size() - length, p_end, length) == 0) {
			r_bytes.resize(r_bytes.size() - length);
			return true;
		}
		if (source.get_consumed() - record_start > XMLText::MAX_RECORD_SIZE) {
			_fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.");
			return false;
		}
	}
}

// ---- Prolog ----

bool XMLReader::_check_declaration(const String &p_text) {
	const int at = p_text.find("encoding");
	if (at < 0) {
		return true;
	}
	int quote_start = -1;
	char32_t quote = 0;
	for (int i = at + 8; i < p_text.length(); i++) {
		if (p_text[i] == '"' || p_text[i] == '\'') {
			quote_start = i;
			quote = p_text[i];
			break;
		}
	}
	if (quote_start < 0) {
		return true;
	}
	const int quote_end = p_text.find_char(quote, quote_start + 1);
	if (quote_end < 0) {
		return true;
	}
	const String encoding = p_text.substr(quote_start + 1, quote_end - quote_start - 1);
	if (encoding.to_lower() != "utf-8" && encoding.to_lower() != "utf8") {
		_fail(ERR_INVALID_DATA, vformat("The encoding \"%s\" is not supported, only UTF-8.", encoding));
		return false;
	}
	return true;
}

// Reads up to the start tag of the top element: the declaration, comments and a DOCTYPE. Takes the `<` of the start tag.
bool XMLReader::_read_prolog() {
	while (true) {
		_skip_space();
		const int c = source.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, "The file has no element.");
			return false;
		}
		if (c != '<') {
			_fail(ERR_PARSE_ERROR, "Text outside of the top element.");
			return false;
		}
		source.next();
		const int kind = source.peek();
		if (kind == '?') {
			source.next();
			LocalVector<uint8_t> bytes;
			if (!_read_until("?>", bytes)) {
				return false;
			}
			const String text = String::utf8((const char *)bytes.ptr(), bytes.size());
			if (text.begins_with("xml") && (text.length() == 3 || text[3] == ' ' || text[3] == '\t' || text[3] == '\n' || text[3] == '\r')) {
				if (!_check_declaration(text)) {
					return false;
				}
			}
		} else if (kind == '!') {
			source.next();
			if (source.peek() == '-') {
				source.next();
				if (!_expect('-') || !_skip_until("-->")) {
					return false;
				}
			} else {
				// A DOCTYPE is skipped, never expanded.
				if (!doctype_warned) {
					doctype_warned = true;
					_warn("The DOCTYPE is skipped, entities it declares are not expanded.");
				}
				int bracket = 0;
				int quote = 0;
				while (true) {
					const int d = source.next();
					if (d < 0) {
						_fail(ERR_PARSE_ERROR, "The file ends inside the DOCTYPE.");
						return false;
					}
					if (quote != 0) {
						if (d == quote) {
							quote = 0;
						}
					} else if (d == '"' || d == '\'') {
						quote = d;
					} else if (d == '[') {
						bracket++;
					} else if (d == ']') {
						bracket--;
					} else if (d == '>' && bracket <= 0) {
						break;
					}
				}
			}
		} else {
			return true;
		}
	}
}

bool XMLReader::_read_start_tag(const String &p_name, Dictionary &r_attributes, bool &r_empty) {
	while (true) {
		_skip_space();
		const int c = source.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("The file ends inside the tag <%s>.", p_name));
			return false;
		}
		if (c == '/') {
			source.next();
			if (!_expect('>')) {
				return false;
			}
			r_empty = true;
			return true;
		}
		if (c == '>') {
			source.next();
			r_empty = false;
			return true;
		}
		String attribute;
		String value;
		if (!_read_name(attribute)) {
			return false;
		}
		_skip_space();
		if (!_expect('=')) {
			return false;
		}
		_skip_space();
		if (!_read_attribute_value(value)) {
			return false;
		}
		if (r_attributes.has(attribute)) {
			_fail(ERR_PARSE_ERROR, vformat("The attribute \"%s\" of <%s> is there twice.", attribute, p_name));
			return false;
		}
		r_attributes[attribute] = value;
	}
}

// ---- Content ----

// An element with only text, all of it in the chunk with its end tag: gives the value without the general loop. False (nothing
// taken) when it is not that simple.
bool XMLReader::_read_leaf(const NameEntry *p_entry, Variant &r_value) {
	if (!p_entry) {
		return false;
	}
	const uint8_t *window = source.window();
	const int64_t available = source.window_size();
	const int64_t name_length = p_entry->bytes.size();
	int64_t length = 0;
	int lines = 0;
	while (length < available) {
		const uint8_t c = window[length];
		if (c == '<' || c == '&' || c == '\r') {
			break;
		}
		lines += c == '\n';
		length++;
	}
	if (length + 2 + name_length >= available || window[length] != '<' || window[length + 1] != '/') {
		return false;
	}
	if (memcmp(window + length + 2, p_entry->bytes.ptr(), name_length) != 0 || window[length + 2 + name_length] != '>') {
		return false;
	}
	if (source.get_consumed() - record_start + length + 3 + name_length > XMLText::MAX_RECORD_SIZE) {
		return false;
	}
	if (length == 0) {
		r_value = Dictionary();
	} else {
		const String text = String::utf8((const char *)window, length);
		// A first byte of printable ASCII is not white space, so only other texts need the strip.
		if ((window[0] <= 0x20 || window[0] >= 0x7F) && text.strip_edges().is_empty()) {
			r_value = Dictionary();
		} else {
			r_value = text;
		}
	}
	source.skip(length + 3 + name_length, lines);
	return true;
}

// An element after its `<`: name, start tag and content. A tag without attributes (the common case) makes no Dictionary.
bool XMLReader::_read_element(int p_depth, String &r_name, Variant &r_value) {
	const NameEntry *entry = nullptr;
	if (!_read_name(r_name, &entry)) {
		return false;
	}
	const int c = source.peek();
	if (c == '>') {
		source.next();
		return _read_content(r_name, entry, nullptr, false, p_depth, r_value);
	}
	if (c == '/') {
		source.next();
		if (!_expect('>')) {
			return false;
		}
		return _read_content(r_name, entry, nullptr, true, p_depth, r_value);
	}
	Dictionary attributes;
	bool empty = false;
	if (!_read_start_tag(r_name, attributes, empty)) {
		return false;
	}
	return _read_content(r_name, entry, &attributes, empty, p_depth, r_value);
}

// Reads the content of an element up to its end tag and gives the plain value: a Dictionary of the attributes, the children
// and the text (key `text`), a String for an element with only text, an Array for an element whose children are all entries.
bool XMLReader::_read_content(const String &p_name, const NameEntry *p_entry, const Dictionary *p_attributes, bool p_empty, int p_depth, Variant &r_value) {
	if (p_depth > XMLText::MAX_DEPTH) {
		_fail(ERR_PARSE_ERROR, vformat("The elements are nested deeper than %d levels.", XMLText::MAX_DEPTH));
		return false;
	}
	const bool no_attributes = !p_attributes || p_attributes->is_empty();
	if (!p_empty && no_attributes && _read_leaf(p_entry, r_value)) {
		return true;
	}
	LocalVector<String> names;
	LocalVector<Variant> values;
	LocalVector<uint8_t> text_bytes;
	// Children of an element without attributes go straight into the result Dictionary (see below).
	const String record_name = options->get_record_name();
	bool direct = false;
	Dictionary direct_result;
	HashSet<String> direct_lists;
	while (!p_empty) {
		if (source.get_consumed() - record_start > XMLText::MAX_RECORD_SIZE) {
			_fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.");
			return false;
		}
		const int c = source.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("The element <%s> is not closed.", p_name));
			return false;
		}
		if (c != '<') {
			if (c == '&') {
				source.next();
				if (!_read_reference(text_bytes)) {
					return false;
				}
			} else if (c == '\r') {
				source.next();
				if (source.peek() == '\n') {
					continue;
				}
				text_bytes.push_back('\n');
			} else {
				// A run of plain text; it stops where the size check must look again.
				source.take_text(text_bytes, XMLText::MAX_RECORD_SIZE + 1 - (source.get_consumed() - record_start));
			}
			continue;
		}
		source.next();
		const int kind = source.peek();
		if (kind == '/') {
			source.next();
			if (!_match_end_name(p_entry)) {
				String end_name;
				if (!_read_name(end_name)) {
					return false;
				}
				_skip_space();
				if (!_expect('>')) {
					return false;
				}
				if (end_name != p_name) {
					_fail(ERR_PARSE_ERROR, vformat("The end tag </%s> does not match <%s>.", end_name, p_name));
					return false;
				}
			}
			break;
		}
		if (kind == '!') {
			source.next();
			if (source.peek() == '-') {
				source.next();
				if (!_expect('-') || !_skip_until("-->")) {
					return false;
				}
			} else if (source.peek() == '[') {
				source.next();
				const char *cdata = "CDATA[";
				for (int i = 0; cdata[i] != 0; i++) {
					if (source.next() != cdata[i]) {
						_fail(ERR_PARSE_ERROR, "Expected \"<![CDATA[\".");
						return false;
					}
				}
				if (!_read_until("]]>", text_bytes)) {
					return false;
				}
			} else {
				_fail(ERR_PARSE_ERROR, "A DOCTYPE or markup declaration is only allowed before the top element.");
				return false;
			}
			continue;
		}
		if (kind == '?') {
			source.next();
			if (!_skip_until("?>")) {
				return false;
			}
			continue;
		}
		String child_name;
		Variant child_value;
		if (!_read_element(p_depth + 1, child_name, child_value)) {
			return false;
		}
		if (names.is_empty() && !direct) {
			// The first child decides: a name other than the list entry name can never end as a list.
			direct = no_attributes && child_name != record_name;
		}
		if (direct) {
			const int before = direct_result.size();
			Variant &slot = direct_result[child_name];
			if (direct_result.size() > before) {
				slot = child_value;
			} else if (!direct_lists.has(child_name)) {
				direct_lists.insert(child_name);
				Array list;
				list.push_back(slot);
				list.push_back(child_value);
				slot = list;
			} else {
				Array list = slot;
				list.push_back(child_value);
			}
			continue;
		}
		names.push_back(child_name);
		values.push_back(child_value);
	}
	const String text = String::utf8((const char *)text_bytes.ptr(), text_bytes.size());
	if (direct) {
		r_value = direct_result;
		const String stripped = text.strip_edges();
		if (!stripped.is_empty()) {
			if (direct_result.has("text")) {
				_warn(vformat("<%s> has text and a member named \"text\", the text counts.", p_name));
			}
			direct_result["text"] = stripped;
		}
		return true;
	}
	if (no_attributes && names.is_empty()) {
		// Only text is a simple value; nothing at all is an empty object.
		if (text.strip_edges().is_empty()) {
			r_value = Dictionary();
		} else {
			r_value = text;
		}
		return true;
	}
	bool all_entries = !names.is_empty();
	for (const String &name : names) {
		if (name != record_name) {
			all_entries = false;
			break;
		}
	}
	if (all_entries) {
		Array list;
		for (const Variant &value : values) {
			list.push_back(value);
		}
		if (!no_attributes) {
			_warn(vformat("The attributes of <%s> are dropped: its children are a list.", p_name));
		}
		r_value = list;
		return true;
	}
	Dictionary result = no_attributes ? Dictionary() : *p_attributes;
	HashSet<String> child_names;
	HashSet<String> lists;
	for (uint32_t i = 0; i < names.size(); i++) {
		const String &name = names[i];
		if (no_attributes) {
			// Without attributes a member of the same name can only come from an earlier child.
			Variant *found = result.getptr(name);
			if (!found) {
				result[name] = values[i];
				continue;
			}
			if (!lists.has(name)) {
				lists.insert(name);
				Array list;
				list.push_back(*found);
				list.push_back(values[i]);
				*found = list;
			} else {
				Array list = *found;
				list.push_back(values[i]);
			}
			continue;
		}
		if (!child_names.has(name)) {
			child_names.insert(name);
			if (result.has(name)) {
				_warn(vformat("<%s> has an attribute and a child element named \"%s\", the child counts.", p_name, name));
			}
			result[name] = values[i];
		} else if (!lists.has(name)) {
			lists.insert(name);
			Array list;
			list.push_back(result[name]);
			list.push_back(values[i]);
			result[name] = list;
		} else {
			Array list = result[name];
			list.push_back(values[i]);
		}
	}
	const String stripped = text.strip_edges();
	if (!stripped.is_empty()) {
		if (result.has("text")) {
			_warn(vformat("<%s> has text and a member named \"text\", the text counts.", p_name));
		}
		result["text"] = stripped;
	}
	r_value = result;
	return true;
}

// ---- Records ----

bool XMLReader::_read_top() {
	record_start = source.get_consumed();
	if (!_read_prolog()) {
		return false;
	}
	top_line = source.get_line();
	String name;
	bool empty = false;
	if (!_read_name(name) || !_read_start_tag(name, top_attributes, empty)) {
		return false;
	}
	const String wanted = options->get_entry_name();
	if (!wanted.is_empty() && wanted != name) {
		_fail(ERR_DOES_NOT_EXIST, vformat("The top element is <%s>, not <%s>.", name, wanted));
		return false;
	}
	top_name = name;
	top_empty = empty;
	single = mode == MODE_OBJECT || (mode == MODE_AUTO && !top_attributes.is_empty());
	return true;
}

// Moves to the start of the next child element of the top element (its `<` is taken) or to the end of the top element.
void XMLReader::_seek_child() {
	has_child = false;
	if (top_empty) {
		eof = true;
		return;
	}
	while (error == OK) {
		const int c = source.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("The element <%s> is not closed.", top_name));
			return;
		}
		if (c != '<') {
			source.next(); // Text between the records is not read.
			continue;
		}
		source.next();
		const int kind = source.peek();
		if (kind == '/') {
			source.next();
			String end_name;
			if (!_read_name(end_name)) {
				return;
			}
			_skip_space();
			if (!_expect('>')) {
				return;
			}
			if (end_name != top_name) {
				_fail(ERR_PARSE_ERROR, vformat("The end tag </%s> does not match <%s>.", end_name, top_name));
				return;
			}
			eof = true;
			return;
		}
		if (kind == '!') {
			source.next();
			if (source.peek() == '-') {
				source.next();
				if (!_expect('-') || !_skip_until("-->")) {
					return;
				}
			} else if (source.peek() == '[') {
				source.next();
				if (!_skip_until("]]>")) {
					return;
				}
			} else {
				_fail(ERR_PARSE_ERROR, "A DOCTYPE or markup declaration is only allowed before the top element.");
				return;
			}
			continue;
		}
		if (kind == '?') {
			source.next();
			if (!_skip_until("?>")) {
				return;
			}
			continue;
		}
		has_child = true;
		child_line = source.get_line();
		return;
	}
}

void XMLReader::_ensure_started() {
	if (started || !opened || error != OK) {
		return;
	}
	started = true;
	if (!_read_top()) {
		return;
	}
	if (!single) {
		_seek_child();
	}
}

bool XMLReader::_next_record(Variant &r_record) {
	_ensure_started();
	if (!opened || eof || error != OK) {
		return false;
	}
	record_start = source.get_consumed();
	if (single) {
		Variant value;
		if (!_read_content(top_name, nullptr, &top_attributes, top_empty, 0, value)) {
			return false;
		}
		eof = true;
		r_record = value;
		record_line = top_line;
		return true;
	}
	if (!has_child) {
		return false;
	}
	has_child = false;
	String name;
	Variant value;
	if (!_read_element(1, name, value)) {
		return false;
	}
	r_record = value;
	record_line = child_line;
	_seek_child();
	return true;
}

Variant XMLReader::read_record() {
	Variant record;
	if (!_next_record(record)) {
		return Variant();
	}
	return record;
}

Array XMLReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		Variant record;
		if (!_next_record(record)) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool XMLReader::is_eof() {
	_ensure_started();
	return eof;
}

Ref<DataResult> XMLReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, 0, String(), warnings);
}

void XMLReader::close() {
	source.close();
	_clear_names();
	opened = false;
	eof = true;
	has_child = false;
}

void XMLReader::_bind_methods() {
	ClassDB::bind_static_method("XMLReader", D_METHOD("open", "path", "options"), &XMLReader::open, DEFVAL(Ref<XMLOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &XMLReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &XMLReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &XMLReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &XMLReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &XMLReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &XMLReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &XMLReader::close);
}

XMLReader::~XMLReader() {
	close();
}
