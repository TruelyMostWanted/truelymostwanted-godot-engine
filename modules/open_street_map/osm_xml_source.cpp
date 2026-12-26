/**************************************************************************/
/*  osm_xml_source.cpp                                                    */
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

#include "osm_xml_source.h"

static constexpr uint32_t PART_SIZE = 64 * 1024;
static constexpr uint32_t MAX_TAG_SIZE = 1024 * 1024; // OpenStreetMap allows 255 signs for a text.
static constexpr uint32_t MAX_LEVELS = 100;

bool OSMXMLSource::UTF8Check::add(const uint8_t *p_bytes, uint64_t p_count) {
	for (uint64_t i = 0; i < p_count; i++) {
		const uint8_t byte = p_bytes[i];
		if (left > 0) {
			if ((byte & 0xc0) != 0x80) {
				return false;
			}
			code = (code << 6) | (byte & 0x3f);
			if (--left == 0 && (code < smallest || code > 0x10ffff || (code >= 0xd800 && code < 0xe000))) {
				return false;
			}
		} else if (byte >= 0xf0 && byte < 0xf8) {
			code = byte & 0x07;
			smallest = 0x10000;
			left = 3;
		} else if (byte >= 0xe0 && byte < 0xf0) {
			code = byte & 0x0f;
			smallest = 0x800;
			left = 2;
		} else if (byte >= 0xc0 && byte < 0xe0) {
			code = byte & 0x1f;
			smallest = 0x80;
			left = 1;
		} else if (byte >= 0x80 || byte == 0) {
			return false;
		}
	}
	return true;
}

bool OSMXMLSource::is_xml(const Ref<FileAccess> &p_file) {
	p_file->seek(0);
	uint8_t head[64] = {};
	const uint64_t count = p_file->get_buffer(head, sizeof(head));
	uint64_t i = count >= 3 && head[0] == 0xef && head[1] == 0xbb && head[2] == 0xbf ? 3 : 0;
	while (i < count && (head[i] == ' ' || head[i] == '\t' || head[i] == '\r' || head[i] == '\n')) {
		i++;
	}
	return i < count && head[i] == '<';
}

bool OSMXMLSource::_fail_here(const String &p_message) {
	return _fail(ERR_FILE_CORRUPT, p_message, line);
}

// Moves the rest to the start of the buffer and reads the next part behind it. False at the end of the file or at an error.
bool OSMXMLSource::_fill() {
	if (position > 0) {
		filled -= position;
		memmove(buffer.ptr(), buffer.ptr() + position, filled);
		buffer_offset += position;
		position = 0;
	} else if (filled + 1 == buffer.size()) {
		buffer.resize(buffer.size() * 2);
	}
	const uint64_t start = buffer_offset + filled;
	const uint64_t count = file->get_buffer(buffer.ptr() + filled, buffer.size() - 1 - filled);
	// Every pass reads the file again, its bytes are checked once.
	if (start + count > checked) {
		const uint64_t known = checked - start;
		if (!text_check.add(buffer.ptr() + filled + known, count - known)) {
			return _fail(ERR_FILE_CORRUPT, "The file has bytes that are no text.");
		}
		checked = start + count;
	}
	filled += count;
	return count > 0;
}

void OSMXMLSource::_skip(uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		line += buffer[position++] == '\n' ? 1 : 0;
	}
}

// Behind the last bracket of the tag that starts here, or 0 if it is not all in the buffer.
uint32_t OSMXMLSource::_find_tag_end() const {
	const bool definition = position + 1 < filled && buffer[position + 1] == '!'; // Has more tags in it.
	int depth = 0;
	uint8_t quote = 0;
	for (uint32_t i = position; i < filled; i++) {
		const uint8_t byte = buffer[i];
		if (quote != 0) {
			quote = byte == quote ? 0 : quote;
		} else if (!definition && (byte == '"' || byte == '\'')) {
			quote = byte;
		} else if (byte == '<') {
			depth++;
		} else if (byte == '>' && (--depth == 0 || !definition)) {
			return i + 1;
		}
	}
	return 0;
}

// Gives the next tag to the parser and passes everything else.
bool OSMXMLSource::_next_tag(bool &r_found) {
	r_found = false;
	while (true) {
		if (skip_until) {
			const uint32_t size = strlen(skip_until);
			while (position + size <= filled && memcmp(buffer.ptr() + position, skip_until, size) != 0) {
				_skip(1);
			}
			if (position + size <= filled) {
				_skip(size);
				skip_until = nullptr;
				continue;
			}
		} else {
			while (position < filled && buffer[position] != '<') {
				_skip(1);
			}
			const char *start = (const char *)buffer.ptr() + position;
			const uint32_t left = filled - position;
			// 9 bytes are enough to know what starts here. At the end of the file there are fewer.
			if (left >= 9 || (left > 0 && buffer_offset + filled >= length)) {
				if (left >= 4 && memcmp(start, "<!--", 4) == 0) {
					_skip(4);
					skip_until = "-->";
					continue;
				}
				if (left >= 9 && memcmp(start, "<![CDATA[", 9) == 0) {
					_skip(9);
					skip_until = "]]>";
					continue;
				}
				if (left >= 2 && start[1] == '?') {
					_skip(2);
					skip_until = "?>";
					continue;
				}
				const uint32_t end = _find_tag_end();
				if (end > 0 && start[1] == '!') {
					_skip(end - position);
					continue;
				}
				if (end > 0) {
					const uint8_t next = buffer[end];
					buffer[end] = 0; // The parser needs an end.
					parser->_open_buffer(buffer.ptr() + position, end - position);
					parser->read();
					buffer[end] = next;
					_skip(end - position);
					r_found = true;
					return true;
				}
				if (left >= MAX_TAG_SIZE) {
					return _fail_here("A tag is longer than 1 MB.");
				}
			}
		}
		if (!_fill()) {
			return error == OK && _fail_here("The file ends too early.");
		}
		return true;
	}
}

bool OSMXMLSource::_next(Event &r_event, bool &r_found) {
	r_found = false;
	while (error == OK && !root_closed) {
		if (!_next_tag(r_found) || !r_found) {
			return error == OK;
		}

		const XMLParser::NodeType type = parser->get_node_type();
		if (type == XMLParser::NODE_ELEMENT) {
			r_event.name = parser->get_node_name();
			r_event.level = open_names.size();
			r_event.opened = true;
			r_event.closed = parser->is_empty();
			if (r_event.level == 0) {
				if (r_event.name != "osm") {
					return _fail(ERR_FILE_UNRECOGNIZED, vformat("The file is no map of OpenStreetMap, it starts with <%s>.", r_event.name), line);
				}
				root_closed = r_event.closed;
			}
			if (!r_event.closed) {
				if (open_names.size() >= MAX_LEVELS) {
					return _fail_here("Too many elements lie in each other.");
				}
				open_names.push_back(r_event.name);
			}
			return true;
		}
		if (type == XMLParser::NODE_ELEMENT_END) {
			r_event.name = parser->get_node_name().strip_edges();
			if (open_names.is_empty() || open_names[open_names.size() - 1] != r_event.name) {
				return _fail_here(vformat("</%s> closes nothing.", r_event.name));
			}
			open_names.resize(open_names.size() - 1);
			r_event.level = open_names.size();
			r_event.opened = false;
			r_event.closed = true;
			root_closed = r_event.level == 0;
			return true;
		}
	}
	return false;
}

bool OSMXMLSource::_get_id(const String &p_attribute, int64_t &r_id) {
	const String text = parser->get_named_attribute_value_safe(p_attribute);
	if (text.length() > 18 || !text.is_valid_int()) {
		return _fail_here(vformat("\"%s\" is no id: \"%s\".", p_attribute, text.left(40)));
	}
	r_id = text.to_int();
	return true;
}

bool OSMXMLSource::_get_degrees(const String &p_attribute, double &r_degrees) {
	const String text = parser->get_named_attribute_value_safe(p_attribute);
	r_degrees = text.is_valid_float() ? text.to_float() : Math::NaN;
	return Math::is_finite(r_degrees);
}

void OSMXMLSource::_read_bounds() {
	Bounds read;
	read.known = _get_degrees("minlat", read.min_latitude) && _get_degrees("minlon", read.min_longitude) && _get_degrees("maxlat", read.max_latitude) && _get_degrees("maxlon", read.max_longitude);
	if (read.known && read.min_latitude <= read.max_latitude) {
		bounds = read;
	}
}

bool OSMXMLSource::_read_child(const String &p_name, OSMElement &r_element) {
	if (r_element.get_part_count() >= max_parts) {
		return _fail(ERR_OUT_OF_MEMORY, "An element has too many parts.", line);
	}
	if (p_name == "tag") {
		if (!parser->has_attribute("k") || !parser->has_attribute("v")) {
			return _fail_here("A tag has no key or no value.");
		}
		r_element.tags.push_back(Pair<String, String>(parser->get_named_attribute_value_safe("k"), parser->get_named_attribute_value_safe("v")));
	} else if (p_name == "nd" && r_element.kind == OSMElement::KIND_WAY) {
		int64_t id = 0;
		if (!_get_id("ref", id)) {
			return false;
		}
		r_element.refs.push_back(id);
	} else if (p_name == "member" && r_element.kind == OSMElement::KIND_RELATION) {
		OSMElement::Member member;
		const String type = parser->get_named_attribute_value_safe("type");
		if (!_get_id("ref", member.id)) {
			return false;
		}
		member.kind = type == "node" ? OSMElement::KIND_NODE : (type == "way" ? OSMElement::KIND_WAY : OSMElement::KIND_RELATION);
		member.role = parser->get_named_attribute_value_safe("role");
		r_element.members.push_back(member);
	}
	return true;
}

static int _get_kind(const String &p_name) {
	if (p_name == "node") {
		return OSMElement::KIND_NODE;
	}
	if (p_name == "way") {
		return OSMElement::KIND_WAY;
	}
	return p_name == "relation" ? OSMElement::KIND_RELATION : 0;
}

bool OSMXMLSource::open(const String &p_path) {
	Error open_error = OK;
	file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (file.is_null()) {
		return _fail(open_error, "The file cannot be opened.");
	}
	length = file->get_length();
	buffer.resize(PART_SIZE);
	parser.instantiate();

	// The head: everything before the first element of the map.
	restart(OSMElement::KIND_ALL);
	int bounds_count = 0;
	Event event;
	bool found = false;
	// It is short. A file with a longer one is read as one without bounds.
	while (buffer_offset < MAX_TAG_SIZE && _next(event, found)) {
		if (found && event.opened && event.level == 1) {
			if (_get_kind(event.name) != 0) {
				break;
			}
			if (event.name == "bounds") {
				_read_bounds();
				bounds_count++;
			}
		}
	}
	bounds.known = bounds.known && bounds_count == 1; // A file made of several parts names each of them.
	return error == OK;
}

bool OSMXMLSource::restart(int p_kinds) {
	kinds = p_kinds;
	file->seek(0);
	buffer_offset = 0;
	position = 0;
	filled = 0;
	skip_until = nullptr;
	line = 1;
	open_names.clear();
	root_closed = false;
	inside = false;
	return true;
}

bool OSMXMLSource::read_part(OSMElement &r_element, bool &r_found) {
	r_found = false;
	Event event;
	bool found = false;
	while (_next(event, found)) {
		if (!found) {
			return true;
		}
		if (event.level == 2 && event.opened && inside) {
			if (!_read_child(event.name, r_element)) {
				return false;
			}
		} else if (event.level == 1) {
			const int kind = event.opened ? _get_kind(event.name) : 0;
			if (kind != 0 && parser->get_named_attribute_value_safe("visible") == "false") {
				return _fail(ERR_UNAVAILABLE, "The file holds old versions of the map, they are not supported.", line);
			}
			// A map editor marks what I deleted there instead of leaving it out.
			if ((kind & kinds) != 0 && parser->get_named_attribute_value_safe("action") != "delete") {
				inside = true;
				r_element.clear(kind);
				if (!_get_id("id", r_element.id)) {
					return false;
				}
				if (kind == OSMElement::KIND_NODE && (!_get_degrees("lat", r_element.latitude) || !_get_degrees("lon", r_element.longitude))) {
					return _fail_here(vformat("The place %d has no position.", r_element.id));
				}
			}
			if (event.closed && inside) {
				inside = false;
				r_found = true;
				return true;
			}
		}
	}
	return false;
}
