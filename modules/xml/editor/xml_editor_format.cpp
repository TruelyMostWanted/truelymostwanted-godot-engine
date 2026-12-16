/**************************************************************************/
/*  xml_editor_format.cpp                                                 */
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

#include "xml_editor_format.h"

#include "../xml_element_tree.h"

#include "core/io/text_values.h"
#include "core/io/xml_parser.h"
#include "editor/data/data_text_edit.h"

PackedStringArray XMLEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("xml");
	return endings;
}

Ref<DataResult> XMLEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<DataResult> XMLEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Variant XMLEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options);
}

Variant XMLEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	// The element tree of the document: {name, attributes, children} per element, text as a String among the children.
	// (The records of the module's Deserializer lose the names of the elements.)
	Dictionary root;
	String error;
	int line = 0;
	return XMLElementTree::parse(p_text, root, error, line) == OK ? Variant(root) : Variant();
}

Ref<DataResult> XMLEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	Dictionary root;
	String error;
	int line = 0;
	const Error err = XMLElementTree::parse(p_text, root, error, line);
	return DataResult::create(Variant(), err, error.trim_prefix(vformat("Line %d: ", line)), line);
}

Ref<Resource> XMLEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

// The value patch (#879): the value or the name of an attribute, the text or the tag of an element is located by its path in the
// text and replaced on its own, so the declaration, comments, indentation and the quotes of the other attributes stay as they were written.
namespace {

// True if both element trees have the same names, attributes and children (the cached `text` of an element is not compared).
bool _xml_same_tree(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() != Variant::DICTIONARY || p_b.get_type() != Variant::DICTIONARY) {
		return p_a == p_b;
	}
	const Dictionary a = p_a;
	const Dictionary b = p_b;
	if (a.get(TextValues::XML_KEY_NAME, Variant()) != b.get(TextValues::XML_KEY_NAME, Variant()) || a.get(TextValues::XML_KEY_ATTRIBUTES, Variant()) != b.get(TextValues::XML_KEY_ATTRIBUTES, Variant())) {
		return false;
	}
	const Array children_a = a.get(TextValues::XML_KEY_CHILDREN, Array());
	const Array children_b = b.get(TextValues::XML_KEY_CHILDREN, Array());
	if (children_a.size() != children_b.size()) {
		return false;
	}
	for (int i = 0; i < children_a.size(); i++) {
		if (!_xml_same_tree(children_a[i], children_b[i])) {
			return false;
		}
	}
	return true;
}

// The bytes a patch replaces.
struct XMLSpan {
	int64_t begin = 0;
	int64_t end = 0;
	int64_t closing = -1; // The tag of an element: where its name starts in the closing tag, -1 without one.
	bool is_attribute = false;
};

// The attribute `p_name` of the tag that starts at `p_start`: its name, or its value without the quotes.
bool _xml_attribute_span(const uint8_t *p_bytes, int64_t p_size, int64_t p_start, const String &p_name, bool p_rename, XMLSpan &r_span) {
	int64_t i = p_start + 1;
	const CharString wanted = p_name.utf8();
	while (i < p_size && p_bytes[i] != ' ' && p_bytes[i] != '\t' && p_bytes[i] != '\n' && p_bytes[i] != '\r' && p_bytes[i] != '>' && p_bytes[i] != '/') {
		i++;
	}
	while (i < p_size) {
		while (i < p_size && (p_bytes[i] == ' ' || p_bytes[i] == '\t' || p_bytes[i] == '\n' || p_bytes[i] == '\r')) {
			i++;
		}
		if (i >= p_size || p_bytes[i] == '>' || p_bytes[i] == '/') {
			return false;
		}
		const int64_t name_start = i;
		while (i < p_size && p_bytes[i] != '=' && p_bytes[i] != ' ' && p_bytes[i] != '\t' && p_bytes[i] != '\n' && p_bytes[i] != '\r') {
			i++;
		}
		const int64_t name_end = i;
		while (i < p_size && p_bytes[i] != '=' && p_bytes[i] != '>') {
			i++;
		}
		if (i >= p_size || p_bytes[i] != '=') {
			return false;
		}
		i++;
		while (i < p_size && (p_bytes[i] == ' ' || p_bytes[i] == '\t' || p_bytes[i] == '\n' || p_bytes[i] == '\r')) {
			i++;
		}
		if (i >= p_size || (p_bytes[i] != '"' && p_bytes[i] != '\'')) {
			return false;
		}
		const uint8_t quote = p_bytes[i];
		const int64_t value_start = ++i;
		while (i < p_size && p_bytes[i] != quote) {
			i++;
		}
		if (i >= p_size) {
			return false;
		}
		if (name_end - name_start == wanted.length() && memcmp(p_bytes + name_start, wanted.get_data(), wanted.length()) == 0) {
			r_span.begin = p_rename ? name_start : value_start;
			r_span.end = p_rename ? name_end : i;
			r_span.is_attribute = true;
			return true;
		}
		i++;
	}
	return false;
}

// Where the tag the parser stands on starts: the offset of the node counts the white space before it.
int64_t _xml_tag_start(const XMLParser &p_parser, const uint8_t *p_bytes, int64_t p_size) {
	int64_t start = p_parser.get_node_offset();
	while (start < p_size && p_bytes[start] != '<') {
		start++;
	}
	return start;
}

// Walks the element the parser stands on along `p_path` (`children`, index, ... then `attributes`, name, or `name`, or a text child).
bool _xml_locate(XMLParser &p_parser, const uint8_t *p_bytes, int64_t p_size, const PackedStringArray &p_path, int p_pos, bool p_rename, XMLSpan &r_span) {
	const int64_t start = _xml_tag_start(p_parser, p_bytes, p_size);
	if (p_pos + 1 == p_path.size() && p_path[p_pos] == TextValues::XML_KEY_NAME) {
		r_span.begin = start + 1;
		r_span.end = r_span.begin + p_parser.get_node_name().utf8().length();
		if (p_parser.is_empty()) {
			return true;
		}
		p_parser.skip_section();
		const int64_t closing = _xml_tag_start(p_parser, p_bytes, p_size);
		if (p_parser.get_node_type() != XMLParser::NODE_ELEMENT_END || closing + 2 >= p_size || p_bytes[closing + 1] != '/') {
			return false;
		}
		r_span.closing = closing + 2;
		return true;
	}
	if (p_pos + 2 == p_path.size() && p_path[p_pos] == TextValues::XML_KEY_ATTRIBUTES) {
		return _xml_attribute_span(p_bytes, p_size, start, p_path[p_pos + 1], p_rename, r_span);
	}
	if (p_pos + 2 > p_path.size() || p_path[p_pos] != TextValues::XML_KEY_CHILDREN || !p_path[p_pos + 1].is_valid_int() || p_parser.is_empty()) {
		return false;
	}
	const int target = p_path[p_pos + 1].to_int();
	int count = 0;
	bool in_text = false;
	while (p_parser.read() == OK) {
		switch (p_parser.get_node_type()) {
			case XMLParser::NODE_ELEMENT: {
				in_text = false;
				if (count == target) {
					return p_pos + 2 < p_path.size() && _xml_locate(p_parser, p_bytes, p_size, p_path, p_pos + 2, p_rename, r_span);
				}
				count++;
				if (!p_parser.is_empty()) {
					p_parser.skip_section();
				}
			} break;
			case XMLParser::NODE_ELEMENT_END: {
				return false;
			}
			case XMLParser::NODE_TEXT: {
				if (p_parser.get_node_data().strip_edges().is_empty()) {
					break;
				}
				if (in_text) {
					return false; // Adjacent text nodes read as one string: left to the merge.
				}
				in_text = true;
				if (count == target) {
					if (p_rename || p_pos + 2 != p_path.size()) {
						return false;
					}
					r_span.begin = p_parser.get_node_offset();
					return p_parser.read() == OK && (r_span.end = p_parser.get_node_offset()) > r_span.begin;
				}
				count++;
			} break;
			case XMLParser::NODE_CDATA: {
				if (count == target) {
					return false;
				}
				if (!p_parser.get_node_name().is_empty()) {
					count++;
				}
			} break;
			default:
				break;
		}
	}
	return false;
}

// The text with the value or the name at `p_edit.path` replaced; empty when the path is not one the value patch knows.
String _xml_patch_value(const String &p_text, const DataTextEdit::Edit &p_edit) {
	const bool rename = p_edit.action == EditorDataFormat::ACTION_RENAME;
	if ((!rename && p_edit.action != EditorDataFormat::ACTION_SET_VALUE) || p_edit.path.is_empty() || p_edit.value.get_type() == Variant::DICTIONARY || p_edit.value.get_type() == Variant::ARRAY) {
		return String();
	}
	const CharString utf8 = p_text.strip_edges(false, true).utf8();
	Ref<XMLParser> parser;
	parser.instantiate();
	PackedByteArray buffer;
	buffer.resize(utf8.length());
	memcpy(buffer.ptrw(), utf8.get_data(), utf8.length());
	if (parser->open_buffer(buffer) != OK) {
		return String();
	}
	while (parser->read() == OK) {
		if (parser->get_node_type() != XMLParser::NODE_ELEMENT) {
			continue;
		}
		XMLSpan span;
		if (!_xml_locate(*parser.ptr(), (const uint8_t *)utf8.get_data(), utf8.length(), p_edit.path, 0, rename, span)) {
			return String();
		}
		// A name that XML does not allow is refused by the check of the new text.
		const String value = rename ? p_edit.key : String(p_edit.value).xml_escape(span.is_attribute);
		const CharString full = p_text.utf8();
		const char *bytes = full.get_data();
		if (span.closing < 0) {
			return String::utf8(bytes, span.begin) + value + String::utf8(bytes + span.end, full.length() - span.end);
		}
		const int64_t after = span.closing + span.end - span.begin;
		return String::utf8(bytes, span.begin) + value + String::utf8(bytes + span.end, span.closing - span.end) + value + String::utf8(bytes + after, full.length() - after);
	}
	return String();
}

} // namespace

Ref<DataResult> XMLEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	Dictionary root;
	XMLElementTree::Layout layout;
	String error;
	int line = 0;
	if (!DataTextEdit::parse(p_edit, edit) || XMLElementTree::parse(p_text, root, error, line, &layout) != OK) {
		return DataResult::create(Variant(), ERR_PARSE_ERROR, "The text is not a valid XML document.");
	}
	if (edit.path.is_empty() && (edit.action == ACTION_REMOVE || edit.action == ACTION_MOVE)) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The root element is never deleted or moved: the document needs one.");
	}
	const String patched = _xml_patch_value(p_text, edit);
	if (!patched.is_empty()) {
		// The span is taken when the text reads as the tree after the edit.
		Variant expected = root.duplicate(true);
		const Variant read = get_shared_tree(patched, p_options);
		DataTextEdit::Edit as_text = edit;
		as_text.value = String(edit.value); // XML holds text only.
		if (DataTextEdit::apply(expected, as_text) == OK && read.get_type() == Variant::DICTIONARY && _xml_same_tree(expected, read)) {
			r_patch.text = patched;
			return DataResult::create(patched, OK);
		}
	}
	if (edit.action == ACTION_ADD_CONTAINER) {
		// An element below the element at `path`: `key` is its tag name.
		Dictionary element;
		element[TextValues::XML_KEY_NAME] = edit.key.is_empty() ? String("item") : edit.key;
		element[TextValues::XML_KEY_ATTRIBUTES] = Dictionary();
		element[TextValues::XML_KEY_CHILDREN] = Array();
		edit.action = ACTION_ADD_VALUE;
		edit.key = String();
		edit.value = element;
		edit.path.push_back(TextValues::XML_KEY_CHILDREN);
	}
	Variant tree = root.duplicate(true);
	const Error err = DataTextEdit::apply(tree, edit);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("The edit \"%s\" does not fit the tree.", edit.action));
	}
	String written;
	if (tree.get_type() != Variant::DICTIONARY || XMLElementTree::write(tree, layout, written, error) != OK) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, "The edited tree is not a valid XML document.");
	}
	// The declaration, comments and indentation come back with the layout of the parsed text; the lines the edit did not touch
	// stay as they were written.
	const String merged = DataTextEdit::merge_lines(p_text, written, DataTextEdit::COMMENTS_XML, false);
	if (!merged.is_empty() && (merged == written || get_shared_tree(merged, p_options) == get_tree_from_text(written, p_options))) {
		r_patch.text = merged;
		return DataResult::create(merged, OK);
	}
	r_patch.text = written;
	PackedStringArray warnings;
	warnings.push_back("The comments and the formatting of the text could not be kept: the text was written again.");
	return DataResult::create(written, OK, String(), 0, 0, String(), warnings);
}
