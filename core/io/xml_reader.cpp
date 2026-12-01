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

#include "core/io/xml_format.h"
#include "core/object/class_db.h"

// One markup unit from '<' to its '>': a start, end or empty tag, or a comment, CDATA, declaration or instruction.
XMLReader::Markup XMLReader::_scan_markup(LocalVector<uint8_t> *r_bytes, String *r_name) {
	const int start_line = window.line;
	auto take = [&]() -> int {
		const int c = window.next();
		if (c >= 0 && r_bytes) {
			r_bytes->push_back((uint8_t)c);
		}
		return c;
	};
	take(); // '<'
	int c = window.peek();
	if (c == '!' || c == '?') {
		// Comments end with "-->", CDATA with "]]>", the rest with '>' ("?>" ends in '>' too).
		LocalVector<uint8_t> head;
		uint8_t last[3] = { 0, 0, 0 };
		int kind = 0; // 1: comment, 2: CDATA.
		while (true) {
			c = take();
			if (c < 0) {
				_fail(ERR_PARSE_ERROR, vformat("Line %d: the markup is not closed.", start_line), start_line);
				return MARKUP_NONE;
			}
			if (head.size() < 8) {
				head.push_back((uint8_t)c);
				if (head.size() == 3 && head[0] == '!' && head[1] == '-' && head[2] == '-') {
					kind = 1;
				} else if (head.size() == 8 && memcmp(head.ptr(), "![CDATA[", 8) == 0) {
					kind = 2;
				}
			}
			last[0] = last[1];
			last[1] = last[2];
			last[2] = (uint8_t)c;
			if (c == '>' && (kind == 0 || (kind == 1 && last[0] == '-' && last[1] == '-' && head.size() > 4) || (kind == 2 && last[0] == ']' && last[1] == ']'))) {
				return MARKUP_OTHER;
			}
			if (r_bytes && !_check_size(r_bytes->size())) {
				return MARKUP_NONE;
			}
		}
	}
	const bool end_tag = c == '/';
	if (end_tag) {
		take();
	}
	LocalVector<uint8_t> name;
	uint8_t quote = 0;
	int previous = 0;
	bool in_name = true;
	while (true) {
		c = take();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the tag is not closed.", start_line), start_line);
			return MARKUP_NONE;
		}
		if (r_bytes && !_check_size(r_bytes->size())) {
			return MARKUP_NONE;
		}
		if (quote) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = (uint8_t)c;
		} else if (c == '>') {
			break;
		}
		if (in_name) {
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '/' || c == '>') {
				in_name = false;
			} else {
				name.push_back((uint8_t)c);
			}
		}
		previous = c;
	}
	if (r_name) {
		*r_name = String::utf8((const char *)name.ptr(), name.size());
	}
	if (end_tag) {
		return MARKUP_END;
	}
	return previous == '/' ? MARKUP_EMPTY : MARKUP_START;
}

// The table below another element (the codec's table name is a child of the root): the whole file once.
Error XMLReader::_read_whole() {
	Dictionary root;
	int line = 0;
	String message;
	const Error err = XML::parse_text(_read_all_text(), root, message, line);
	if (err != OK) {
		_fail(err, vformat("Line %d: %s", line, message), line);
		return err;
	}
	Dictionary container = root;
	const Array children = root.get(XML::KEY_CHILDREN, Array());
	for (const Variant &child : children) {
		if (child.get_type() == Variant::DICTIONARY && String(child.operator Dictionary().get(XML::KEY_NAME, String())) == table_hint) {
			container = child;
			break;
		}
	}
	table_name = DataTableXml::unescape_name(container.get(XML::KEY_NAME, String()));
	Array records;
	const Array rows = container.get(XML::KEY_CHILDREN, Array());
	for (const Variant &row_variant : rows) {
		if (row_variant.get_type() != Variant::DICTIONARY) {
			continue; // Text between the rows.
		}
		const Dictionary row = row_variant;
		if (row_name.is_empty()) {
			row_name = DataTableXml::unescape_name(row.get(XML::KEY_NAME, String()));
		}
		Dictionary record;
		const Dictionary attributes = row.get(XML::KEY_ATTRIBUTES, Dictionary());
		for (const KeyValue<Variant, Variant> &entry : attributes) {
			record[String(DataTableXml::unescape_name(entry.key))] = entry.value;
		}
		const Array cells = row.get(XML::KEY_CHILDREN, Array());
		for (const Variant &cell_variant : cells) {
			if (cell_variant.get_type() == Variant::DICTIONARY) {
				const Dictionary cell = cell_variant;
				record[String(DataTableXml::unescape_name(cell.get(XML::KEY_NAME, String())))] = cell.get(XML::KEY_TEXT, String());
			}
		}
		records.push_back(record);
	}
	_fall_back_records(records, "the table is not the root element.");
	const Dictionary container_attributes = container.get(XML::KEY_ATTRIBUTES, Dictionary());
	if (container_attributes.has("key") && !String(container_attributes["key"]).is_empty()) {
		key_name = DataTableXml::unescape_name(String(container_attributes["key"]));
		keyed = true;
	}
	return OK;
}

Error XMLReader::_start() {
	if (parser.is_null()) {
		parser.instantiate();
	}
	row_name = String();
	keyed = false;
	key_name = String();
	empty_root = false;
	// The prolog: declaration, comments, doctype, whitespace.
	while (true) {
		int c = window.peek();
		while (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
			window.next();
			c = window.peek();
		}
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, "Line 1: the text is empty.", 1);
			return ERR_PARSE_ERROR;
		}
		if (c != '<') {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: an element is expected.", window.line), window.line);
			return ERR_PARSE_ERROR;
		}
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		String name;
		LocalVector<uint8_t> tag;
		const Markup markup = _scan_markup(&tag, &name);
		if (markup == MARKUP_NONE) {
			return error;
		}
		if (markup == MARKUP_OTHER) {
			continue;
		}
		if (markup == MARKUP_END) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: </%s> closes no element.", mark_line, name), mark_line);
			return ERR_PARSE_ERROR;
		}
		if (!table_hint.is_empty() && name != table_hint) {
			window.rewind(mark, mark_line);
			return _read_whole();
		}
		table_name = DataTableXml::unescape_name(name);
		empty_root = markup == MARKUP_EMPTY;
		// The root attribute `key` names the column of the row keys (XMLWriter).
		const String tag_text = String::utf8((const char *)tag.ptr(), tag.size());
		const int attribute = tag_text.find(" key=");
		if (attribute != -1 && attribute + 5 < tag_text.length() && (tag_text[attribute + 5] == '"' || tag_text[attribute + 5] == '\'')) {
			const int end = tag_text.find_char(tag_text[attribute + 5], attribute + 6);
			if (end != -1) {
				key_name = String(DataTableXml::unescape_name(tag_text.substr(attribute + 6, end - attribute - 6).xml_unescape()));
				keyed = !key_name.is_empty();
			}
		}
		return OK;
	}
}

bool XMLReader::_has_next() {
	if (empty_root) {
		return false;
	}
	while (true) {
		int c = window.peek();
		while (c >= 0 && c != '<') {
			window.next(); // Text between the records.
			c = window.peek();
		}
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the root element is not closed.", window.line), window.line);
			return false;
		}
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		window.next();
		c = window.peek();
		if (c == '/') {
			return false; // The end of the root element.
		}
		window.rewind(mark, mark_line);
		if (c == '!' || c == '?') {
			if (_scan_markup(nullptr) == MARKUP_NONE) {
				return false;
			}
			continue;
		}
		return true;
	}
}

bool XMLReader::_read_next() {
	const int start_line = window.line;
	record_bytes.clear();
	int depth = 0;
	while (true) {
		int c = window.peek();
		if (c < 0) {
			_fail(ERR_PARSE_ERROR, vformat("Line %d: the element is not closed.", start_line), start_line);
			return false;
		}
		if (c != '<') {
			while (c >= 0 && c != '<') {
				record_bytes.push_back((uint8_t)window.next());
				if (int64_t(record_bytes.size()) > max_record_size && !_check_size(record_bytes.size())) {
					return false;
				}
				c = window.peek();
			}
			continue;
		}
		const Markup markup = _scan_markup(&record_bytes);
		if (markup == MARKUP_NONE) {
			return false;
		}
		if (markup == MARKUP_START) {
			depth++;
		} else if (markup == MARKUP_END) {
			depth--;
		}
		if (depth == 0 && markup != MARKUP_OTHER) {
			break;
		}
	}
	if (!sink && !row_name.is_empty()) {
		return true;
	}
	if (parser->_open_buffer(record_bytes.ptr(), record_bytes.size()) != OK || parser->read() != OK || parser->get_node_type() != XMLParser::NODE_ELEMENT) {
		_fail(ERR_PARSE_ERROR, vformat("Line %d: the record cannot be read as XML.", start_line), start_line);
		return false;
	}
	if (row_name.is_empty()) {
		row_name = DataTableXml::unescape_name(parser->get_node_name());
	}
	if (!sink) {
		return true;
	}
	_begin_record();
	for (int i = 0; i < parser->get_attribute_count(); i++) {
		_field_value(DataTableXml::unescape_name(parser->get_attribute_name(i)), parser->get_attribute_value(i));
	}
	if (parser->is_empty()) {
		return true;
	}
	// Cells: the child elements and their own text (whitespace-only text is indentation, CDATA counts).
	while (parser->read() == OK) {
		const XMLParser::NodeType type = parser->get_node_type();
		if (type == XMLParser::NODE_ELEMENT_END) {
			return true; // The record ends.
		}
		if (type != XMLParser::NODE_ELEMENT) {
			continue;
		}
		const String cell_name = DataTableXml::unescape_name(parser->get_node_name());
		String text;
		if (!parser->is_empty()) {
			int nested = 0;
			while (parser->read() == OK) {
				const XMLParser::NodeType cell_type = parser->get_node_type();
				if (cell_type == XMLParser::NODE_ELEMENT && !parser->is_empty()) {
					nested++;
				} else if (cell_type == XMLParser::NODE_ELEMENT_END) {
					if (nested == 0) {
						break;
					}
					nested--;
				} else if (nested == 0 && cell_type == XMLParser::NODE_TEXT) {
					const String data = parser->get_node_data();
					if (!data.strip_edges().is_empty()) {
						text += data;
					}
				} else if (nested == 0 && cell_type == XMLParser::NODE_CDATA) {
					text += parser->get_node_name();
				}
			}
		}
		_field_value(cell_name, text);
	}
	return true;
}

Ref<XMLReader> XMLReader::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<XMLReader>(p_path, nullptr, p_options);
}

Ref<XMLReader> XMLReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options) {
	return _open_as<XMLReader>(String(), &p_bytes, p_options);
}

void XMLReader::_bind_methods() {
	ClassDB::bind_static_method("XMLReader", D_METHOD("open", "path", "options"), &XMLReader::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("XMLReader", D_METHOD("open_buffer", "bytes", "options"), &XMLReader::open_buffer, DEFVAL(Ref<SerializerOptions>()));
}
