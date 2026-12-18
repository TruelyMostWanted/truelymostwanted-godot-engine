/**************************************************************************/
/*  xml_element_tree.cpp                                                  */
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

#include "xml_element_tree.h"

#include "core/io/text_values.h"
#include "core/io/xml_markup.h"
#include "core/io/xml_parser.h"

namespace {

struct ElementTreeReader {
	Ref<XMLParser> parser;
	String error;
	int error_line = 0;

	bool fail(int p_line, const String &p_message) {
		error = vformat("Line %d: %s", p_line, p_message);
		error_line = p_line;
		return false;
	}

	// Reads the element the parser stands on, up to and including its end tag.
	bool read_element(int p_depth, Dictionary &r_element);
};

// Adjacent text nodes (text and CDATA) become one String.
void _element_append_text(Array &r_children, const String &p_text) {
	const int last = r_children.size() - 1;
	if (last >= 0 && r_children[last].get_type() == Variant::STRING) {
		r_children.set(last, String(r_children[last]) + p_text);
	} else {
		r_children.push_back(p_text);
	}
}

bool ElementTreeReader::read_element(int p_depth, Dictionary &r_element) {
	const String element_name = parser->get_node_name();
	const int line = parser->get_current_line() + 1;
	if (p_depth > Variant::MAX_RECURSION_DEPTH) {
		return fail(line, "the elements are nested too deeply.");
	}

	Dictionary attributes;
	for (int i = 0; i < parser->get_attribute_count(); i++) {
		attributes[parser->get_attribute_name(i)] = parser->get_attribute_value(i);
	}

	Array children;
	String text;
	if (!parser->is_empty()) {
		bool closed = false;
		while (!closed) {
			if (parser->read() != OK) {
				return fail(line, vformat("the element <%s> is not closed.", element_name));
			}
			switch (parser->get_node_type()) {
				case XMLParser::NODE_ELEMENT: {
					Dictionary child;
					if (!read_element(p_depth + 1, child)) {
						return false;
					}
					children.push_back(child);
				} break;
				case XMLParser::NODE_ELEMENT_END: {
					const String end_name = parser->get_node_name().strip_edges();
					if (end_name != element_name) {
						return fail(parser->get_current_line() + 1, vformat("</%s> does not close <%s> (line %d).", end_name, element_name, line));
					}
					closed = true;
				} break;
				case XMLParser::NODE_TEXT: {
					// Whitespace-only text between elements is indentation.
					const String node_text = parser->get_node_data();
					if (!node_text.strip_edges().is_empty()) {
						_element_append_text(children, node_text);
						text += node_text;
					}
				} break;
				case XMLParser::NODE_CDATA: {
					const String cdata = parser->get_node_name();
					if (!cdata.is_empty()) {
						_element_append_text(children, cdata);
						text += cdata;
					}
				} break;
				default:
					break; // Comments and processing instructions.
			}
		}
	}

	r_element[TextValues::XML_KEY_NAME] = element_name;
	r_element[TextValues::XML_KEY_ATTRIBUTES] = attributes;
	r_element[TextValues::XML_KEY_CHILDREN] = children;
	r_element[TextValues::XML_KEY_TEXT] = text;
	return true;
}

void _element_write_text(const String &p_text, String &r_text) {
	if (p_text.is_empty()) {
		return;
	}
	if (p_text.strip_edges().is_empty()) {
		// Whitespace-only text would be read as indentation; CDATA keeps it. "]]>" can't appear inside CDATA.
		r_text += "<![CDATA[" + p_text.replace("]]>", "]]]]><![CDATA[>") + "]]>";
		return;
	}
	r_text += XMLMarkup::escape_text(p_text);
}

Error _element_write_element(const Dictionary &p_element, const String &p_indent, int p_depth, bool p_inline, String &r_text, String &r_error) {
	if (p_depth > Variant::MAX_RECURSION_DEPTH) {
		r_error = "The elements are nested too deeply.";
		return ERR_INVALID_DATA;
	}
	const Variant name_value = p_element.get(TextValues::XML_KEY_NAME, Variant());
	const String element_name = name_value;
	if (name_value.get_type() != Variant::STRING && name_value.get_type() != Variant::STRING_NAME) {
		r_error = vformat("An element needs the key \"%s\" with the tag name.", TextValues::XML_KEY_NAME);
		return ERR_INVALID_DATA;
	}
	if (!XMLMarkup::is_valid_name(element_name)) {
		r_error = vformat("\"%s\" is not a valid XML element name.", element_name);
		return ERR_INVALID_DATA;
	}

	r_text += "<" + element_name;
	const Variant attributes_value = p_element.get(TextValues::XML_KEY_ATTRIBUTES, Variant());
	if (attributes_value.get_type() == Variant::DICTIONARY) {
		const Dictionary attributes = attributes_value;
		for (const KeyValue<Variant, Variant> &kv : attributes) {
			const String attribute = kv.key;
			if (!XMLMarkup::is_valid_name(attribute)) {
				r_error = vformat("\"%s\" is not a valid XML attribute name (element <%s>).", attribute, element_name);
				return ERR_INVALID_DATA;
			}
			r_text += " " + attribute + "=\"" + XMLMarkup::escape_attribute(kv.value) + "\"";
		}
	} else if (attributes_value.get_type() != Variant::NIL) {
		r_error = vformat("The key \"%s\" of <%s> must be a Dictionary.", TextValues::XML_KEY_ATTRIBUTES, element_name);
		return ERR_INVALID_DATA;
	}

	// The children, or the text without them.
	Array children;
	const Variant children_value = p_element.get(TextValues::XML_KEY_CHILDREN, Variant());
	if (children_value.get_type() == Variant::ARRAY) {
		children = children_value;
	} else if (children_value.get_type() != Variant::NIL) {
		r_error = vformat("The key \"%s\" of <%s> must be an Array.", TextValues::XML_KEY_CHILDREN, element_name);
		return ERR_INVALID_DATA;
	} else {
		const String text = p_element.get(TextValues::XML_KEY_TEXT, String());
		if (!text.is_empty()) {
			children.push_back(text);
		}
	}

	bool has_text = false;
	for (int i = 0; i < children.size(); i++) {
		const Variant::Type type = children[i].get_type();
		if (type == Variant::ARRAY || type == Variant::OBJECT) {
			r_error = vformat("The children of <%s> must be element dictionaries or text.", element_name);
			return ERR_INVALID_DATA;
		}
		if (type != Variant::DICTIONARY && type != Variant::NIL) {
			has_text = true;
		}
	}
	if (children.is_empty()) {
		r_text += "/>";
		return OK;
	}
	r_text += ">";

	// Inside an element with text, indentation would become part of the text.
	const bool child_inline = p_inline || has_text || p_indent.is_empty();
	for (int i = 0; i < children.size(); i++) {
		const Variant &child = children[i];
		if (child.get_type() == Variant::DICTIONARY) {
			if (!child_inline) {
				r_text += "\n" + p_indent.repeat(p_depth + 1);
			}
			const Error err = _element_write_element(child, p_indent, p_depth + 1, child_inline, r_text, r_error);
			if (err != OK) {
				return err;
			}
		} else if (child.get_type() != Variant::NIL) {
			_element_write_text(child, r_text);
		}
	}
	if (!child_inline) {
		r_text += "\n" + p_indent.repeat(p_depth);
	}
	r_text += "</" + element_name + ">";
	return OK;
}

// The indentation of the first level: the whitespace after the line break that follows the start tag of the root element.
String _element_detect_indent(const uint8_t *p_buffer, int64_t p_size, int64_t p_root) {
	int64_t i = p_root;
	uint8_t quote = 0;
	for (; i < p_size; i++) {
		const uint8_t c = p_buffer[i];
		if (quote) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '>') {
			break;
		}
	}
	if (i >= p_size || p_buffer[i - 1] == '/') {
		return String("\t"); // An empty root: nothing to learn.
	}
	i++;
	if (i < p_size && p_buffer[i] == '\r') {
		i++;
	}
	if (i >= p_size || p_buffer[i] != '\n') {
		return String(); // Compact.
	}
	i++;
	String indent;
	for (; i < p_size && (p_buffer[i] == ' ' || p_buffer[i] == '\t'); i++) {
		indent += String::chr(p_buffer[i]);
	}
	return indent.is_empty() ? String("\t") : indent;
}

} // namespace

namespace XMLElementTree {

Error parse(const String &p_text, Dictionary &r_root, String &r_error, int &r_line, Layout *r_layout) {
	r_root = Dictionary();
	r_error = String();
	r_line = 0;
	// XMLParser keeps the type of the previous node when the input ends in one or two
	// whitespace characters, so a trailing "\n\n" after a root `<a/>` would read as a second root.
	// Trailing whitespace carries no data; dropping it keeps the line numbers.
	const PackedByteArray buffer = p_text.strip_edges(false, true).to_utf8_buffer();
	if (buffer.is_empty()) {
		r_error = "Line 1: the text is empty.";
		r_line = 1;
		return ERR_PARSE_ERROR;
	}
	ElementTreeReader reader;
	reader.parser.instantiate();
	if (reader.parser->open_buffer(buffer) != OK) {
		r_error = "Line 1: the text cannot be read as XML.";
		r_line = 1;
		return ERR_PARSE_ERROR;
	}
	bool found_root = false;
	int64_t root_start = 0;
	int64_t root_end = -1;
	while (reader.parser->read() == OK) {
		if (reader.parser->get_node_type() != XMLParser::NODE_ELEMENT) {
			continue;
		}
		if (found_root) {
			reader.fail(reader.parser->get_current_line() + 1, "an XML document has only one root element.");
			break;
		}
		root_start = reader.parser->get_node_offset();
		Dictionary root;
		if (!reader.read_element(0, root)) {
			break;
		}
		r_root = root;
		found_root = true;
		root_end = reader.parser->get_node_offset(); // The start of the end tag (or of an empty root); its `>` ends the root.
	}
	if (!reader.error.is_empty()) {
		r_root = Dictionary();
		r_error = reader.error;
		r_line = reader.error_line;
		return ERR_PARSE_ERROR;
	}
	if (!found_root) {
		r_error = "Line 1: the XML has no root element.";
		r_line = 1;
		return ERR_PARSE_ERROR;
	}
	if (r_layout) {
		// The offsets are bytes of the stripped buffer, a prefix of the text.
		const CharString utf8 = p_text.utf8();
		const int64_t size = utf8.length();
		const uint8_t *bytes = (const uint8_t *)utf8.get_data();
		// A node starts at the whitespace before its `<`.
		while (root_start < size && bytes[root_start] != '<') {
			root_start++;
		}
		int64_t end = root_end;
		uint8_t quote = 0;
		for (; end < size && (quote || bytes[end] != '>'); end++) {
			quote = quote ? (bytes[end] == quote ? 0 : quote) : ((bytes[end] == '"' || bytes[end] == '\'') ? bytes[end] : 0);
		}
		end = MIN(end + 1, size);
		r_layout->known = true;
		r_layout->prolog = String::utf8((const char *)bytes, (int)root_start);
		r_layout->epilog = String::utf8((const char *)bytes + end, (int)(size - end));
		r_layout->indent = _element_detect_indent(bytes, size, root_start);
	}
	return OK;
}

Error write(const Dictionary &p_root, const String &p_indent, String &r_text, String &r_error) {
	Layout layout;
	const String line_break = p_indent.is_empty() ? "" : "\n";
	layout.prolog = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" + line_break;
	layout.epilog = line_break;
	layout.indent = p_indent;
	return write(p_root, layout, r_text, r_error);
}

Error write(const Dictionary &p_root, const Layout &p_layout, String &r_text, String &r_error) {
	String text = p_layout.prolog;
	const Error err = _element_write_element(p_root, p_layout.indent, 0, false, text, r_error);
	if (err != OK) {
		return err;
	}
	r_text = text + p_layout.epilog;
	return OK;
}

} // namespace XMLElementTree
