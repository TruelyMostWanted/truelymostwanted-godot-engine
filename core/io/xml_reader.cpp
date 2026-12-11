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
XMLRecordReader::Markup XMLRecordReader::_scan_markup(LocalVector<uint8_t> *r_bytes, String *r_name) {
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
Error XMLRecordReader::_read_whole() {
	Variant document;
	const Error err = _parse_document_text(_read_all_text(), document);
	if (err != OK) {
		return err;
	}
	const Dictionary root = document;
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

Error XMLRecordReader::_start() {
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
		// The root attribute `key` names the column of the row keys (XMLRecordWriter).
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

bool XMLRecordReader::_has_next() {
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

// Reads a record of the form `<Row><Cell>text</Cell>...</Row>` (no attributes, no nesting, no CDATA, no comments) into
// `pending`. The row element is the one the first record named.
XMLRecordReader::ScanResult XMLRecordReader::_scan_record(const char *p_begin, const char *p_end, int &r_used) {
	pending.clear();
	arena.clear();
	const char *p = p_begin;
	const int row_length = row_name_utf8.length();
	if (p >= p_end) {
		return SCAN_MORE;
	}
	if (*p != '<') {
		return SCAN_GENERIC;
	}
	if (p + row_length + 2 > p_end) {
		return SCAN_MORE;
	}
	if (memcmp(p + 1, row_name_utf8.get_data(), row_length) != 0 || p[1 + row_length] != '>') {
		return SCAN_GENERIC;
	}
	p += row_length + 2;
	while (true) {
		while (p < p_end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
			p++;
		}
		if (p + 1 >= p_end) {
			return SCAN_MORE;
		}
		if (*p != '<') {
			return SCAN_GENERIC;
		}
		if (p[1] == '/') {
			if (p + row_length + 3 > p_end) {
				return SCAN_MORE;
			}
			if (memcmp(p + 2, row_name_utf8.get_data(), row_length) != 0 || p[2 + row_length] != '>') {
				return SCAN_GENERIC;
			}
			r_used = int(p + row_length + 3 - p_begin);
			return SCAN_DONE;
		}
		PendingCell cell;
		const char *name = p + 1;
		const char *q = name;
		while (q < p_end && (RecordScan::is_word_char(*q) || *q == '-' || *q == '.')) {
			if (*q == '_' && q + 1 < p_end && q[1] == 'x') {
				return SCAN_GENERIC; // An escaped name (_x0020_).
			}
			q++;
		}
		if (q >= p_end) {
			return SCAN_MORE;
		}
		if (*q != '>' || q == name) {
			return SCAN_GENERIC;
		}
		cell.name = name;
		cell.name_length = uint32_t(q - name);
		const char *text = q + 1;
		const char *lt = (const char *)memchr(text, '<', p_end - text);
		if (lt == nullptr || lt + 1 >= p_end) {
			return SCAN_MORE;
		}
		if (lt[1] != '/') {
			return SCAN_GENERIC;
		}
		if (lt + 3 + cell.name_length > p_end) {
			return SCAN_MORE;
		}
		if (memcmp(lt + 2, name, cell.name_length) != 0 || lt[2 + cell.name_length] != '>') {
			return SCAN_GENERIC;
		}
		bool blank = true;
		bool entities = false;
		for (const char *t = text; t < lt; t++) {
			const char c = *t;
			if (c == '&') {
				entities = true;
			} else if (c == '\r') {
				return SCAN_GENERIC;
			}
			if (uint8_t(c) > ' ') {
				blank = false;
			}
		}
		cell.kind = PendingCell::TEXT;
		if (blank) {
			cell.text = text;
			cell.length = 0;
		} else if (!entities) {
			cell.text = text;
			cell.length = uint32_t(lt - text);
		} else {
			const uint32_t offset = arena.size();
			const char *t = text;
			while (t < lt) {
				const char *amp = (const char *)memchr(t, '&', lt - t);
				RecordScan::append(arena, t, amp ? amp : lt);
				if (amp == nullptr) {
					break;
				}
				const char *semicolon = (const char *)memchr(amp, ';', lt - amp);
				if (semicolon == nullptr) {
					return SCAN_GENERIC;
				}
				const size_t length = semicolon - amp - 1;
				char decoded;
				if (length == 3 && memcmp(amp + 1, "amp", 3) == 0) {
					decoded = '&';
				} else if (length == 2 && memcmp(amp + 1, "lt", 2) == 0) {
					decoded = '<';
				} else if (length == 2 && memcmp(amp + 1, "gt", 2) == 0) {
					decoded = '>';
				} else if (length == 4 && memcmp(amp + 1, "quot", 4) == 0) {
					decoded = '"';
				} else if (length == 4 && memcmp(amp + 1, "apos", 4) == 0) {
					decoded = '\'';
				} else {
					return SCAN_GENERIC;
				}
				arena.push_back(decoded);
				t = semicolon + 1;
			}
			cell.kind = PendingCell::ARENA_TEXT;
			cell.integer = offset;
			cell.length = arena.size() - offset;
		}
		pending.push_back(cell);
		p = lt + 3 + cell.name_length;
	}
}

// The record at the window, read from the window's memory. False: the generic reader takes the record.
bool XMLRecordReader::_read_flat() {
	constexpr int LOOKAHEAD = 4096;
	if (row_name.is_empty()) {
		return false; // The first record names the row element.
	}
	if (row_name_cached != row_name) {
		row_name_cached = row_name;
		row_name_utf8 = row_name.utf8();
	}
	int want = LOOKAHEAD;
	int available = 0;
	const char *data = window.view(want, available);
	ScanResult result = SCAN_GENERIC;
	int used = 0;
	while (true) {
		result = _scan_record(data, data + available, used);
		if (result != SCAN_MORE) {
			break;
		}
		if (available < want || !RecordWindow::grow_want(available, max_record_size, want)) {
			result = SCAN_GENERIC;
			break;
		}
		data = window.view(want, available);
	}
	if (result != SCAN_DONE || used > max_record_size) {
		pending.clear();
		arena.clear();
		return false;
	}
	window.advance(used);
	if (sink) {
		_pending_flush();
	} else {
		pending.clear();
		arena.clear();
	}
	return true;
}

bool XMLRecordReader::_read_next() {
	if (fast_scan && window.is_open() && _read_flat()) {
		return true;
	}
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

Ref<XMLRecordReader> XMLRecordReader::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<XML> &p_format) {
	return _open_as<XMLRecordReader>(p_path, nullptr, p_options, p_format);
}

Ref<XMLRecordReader> XMLRecordReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options, const Ref<XML> &p_format) {
	return _open_as<XMLRecordReader>(String(), &p_bytes, p_options, p_format);
}

void XMLRecordReader::_bind_methods() {
	ClassDB::bind_static_method("XMLRecordReader", D_METHOD("open", "path", "options", "format"), &XMLRecordReader::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<XML>()));
	ClassDB::bind_static_method("XMLRecordReader", D_METHOD("open_buffer", "bytes", "options", "format"), &XMLRecordReader::open_buffer, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<XML>()));
}
