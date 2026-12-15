/**************************************************************************/
/*  xml_writer.cpp                                                        */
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

#include "xml_writer.h"

#include "core/io/data_layout_column.h"
#include "core/io/data_table.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"

bool XMLRecordWriter::is_valid_name(const String &p_name) {
	if (p_name.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		const bool start_char = is_ascii_alphabet_char(c) || c == '_' || c == ':' || c > 127;
		if (i == 0) {
			if (!start_char) {
				return false;
			}
		} else if (!start_char && !is_digit(c) && c != '-' && c != '.') {
			return false;
		}
	}
	return true;
}

String XMLRecordWriter::escape_text(const String &p_text) {
	return p_text.xml_escape(false).replace("\r", "&#13;");
}

String XMLRecordWriter::escape_attribute(const String &p_value) {
	return p_value.xml_escape(true).replace("\n", "&#10;").replace("\r", "&#13;").replace("\t", "&#9;");
}

void XMLRecordWriter::set_indent(const String &p_indent) {
	indent = p_indent;
}

String XMLRecordWriter::get_indent() const {
	return indent;
}

void XMLRecordWriter::_close_start_tag() {
	if (start_tag_open) {
		_write(">");
		start_tag_open = false;
	}
}

// Starts a child node (element or comment) of the current element, on its own line unless the element has text.
void XMLRecordWriter::_begin_node() {
	_close_start_tag();
	const bool inline_node = !stack.is_empty() && stack[stack.size() - 1].has_text;
	if (!stack.is_empty()) {
		stack[stack.size() - 1].has_children = true;
	}
	if (inline_node || indent.is_empty()) {
		return;
	}
	if (bytes_written > 0 && last_byte != '\n') {
		_write("\n");
	}
	_write(indent.repeat(stack.size()));
}

Error XMLRecordWriter::write_declaration(const String &p_version, const String &p_encoding) {
	ERR_FAIL_COND_V_MSG(bytes_written > 0, ERR_ALREADY_EXISTS, "The XML declaration must come first.");
	_write("<?xml version=\"" + escape_attribute(p_version) + "\"");
	if (!p_encoding.is_empty()) {
		_write(" encoding=\"" + escape_attribute(p_encoding) + "\"");
	}
	_write("?>");
	if (!indent.is_empty()) {
		_write("\n");
	}
	return OK;
}

Error XMLRecordWriter::begin_element(const String &p_name) {
	ERR_FAIL_COND_V_MSG(!is_valid_name(p_name), ERR_INVALID_PARAMETER, vformat("'%s' is not a valid XML element name.", p_name));
	ERR_FAIL_COND_V_MSG(stack.is_empty() && root_closed, ERR_ALREADY_EXISTS, "An XML document has only one root element.");
	_begin_node();
	_write("<" + p_name);
	Element element;
	element.name = p_name;
	stack.push_back(element);
	start_tag_open = true;
	return OK;
}

Error XMLRecordWriter::add_attribute(const String &p_name, const String &p_value) {
	ERR_FAIL_COND_V_MSG(!start_tag_open, ERR_UNCONFIGURED, "Attributes must be added right after begin_element(), before any content.");
	ERR_FAIL_COND_V_MSG(!is_valid_name(p_name), ERR_INVALID_PARAMETER, vformat("'%s' is not a valid XML attribute name.", p_name));
	Element &element = stack[stack.size() - 1];
	ERR_FAIL_COND_V_MSG(element.attributes.has(p_name), ERR_ALREADY_EXISTS, vformat("The attribute '%s' is already set.", p_name));
	element.attributes.push_back(p_name);
	_write(" " + p_name + "=\"" + escape_attribute(p_value) + "\"");
	return OK;
}

Error XMLRecordWriter::write_text(const String &p_text) {
	ERR_FAIL_COND_V_MSG(stack.is_empty(), ERR_UNCONFIGURED, "Text must be inside an element.");
	_close_start_tag();
	_write(escape_text(p_text));
	stack[stack.size() - 1].has_text = true;
	return OK;
}

Error XMLRecordWriter::write_cdata(const String &p_text) {
	ERR_FAIL_COND_V_MSG(stack.is_empty(), ERR_UNCONFIGURED, "CDATA must be inside an element.");
	_close_start_tag();
	// "]]>" can't appear inside CDATA: split it over two sections.
	_write("<![CDATA[" + p_text.replace("]]>", "]]]]><![CDATA[>") + "]]>");
	stack[stack.size() - 1].has_text = true;
	return OK;
}

Error XMLRecordWriter::_write_comment(const String &p_text) {
	ERR_FAIL_COND_V_MSG(p_text.contains("--") || p_text.ends_with("-"), ERR_INVALID_PARAMETER, "An XML comment can't contain \"--\" or end with \"-\".");
	if (record_mode) {
		_close_root_tag();
		if (!text_options.indent.is_empty()) {
			_write("\n" + text_options.indent);
		}
		_write("<!--" + p_text + "-->");
		return OK;
	}
	_begin_node();
	_write("<!--" + p_text + "-->");
	return OK;
}

Error XMLRecordWriter::write_element(const String &p_name, const String &p_text) {
	const Error err = begin_element(p_name);
	if (err != OK) {
		return err;
	}
	if (!p_text.is_empty()) {
		write_text(p_text);
	}
	return end_element();
}

Error XMLRecordWriter::end_element() {
	ERR_FAIL_COND_V_MSG(stack.is_empty(), ERR_DOES_NOT_EXIST, "There is no open element to end.");
	const Element element = stack[stack.size() - 1];
	stack.resize(stack.size() - 1);
	if (start_tag_open) {
		_write("/>");
		start_tag_open = false;
	} else {
		if (element.has_children && !element.has_text && !indent.is_empty()) {
			_write("\n" + indent.repeat(stack.size()));
		}
		_write("</" + element.name + ">");
	}
	if (stack.is_empty()) {
		root_closed = true;
		if (!indent.is_empty()) {
			_write("\n");
		}
	}
	return OK;
}

Error XMLRecordWriter::end_all() {
	while (!stack.is_empty()) {
		const Error err = end_element();
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

int XMLRecordWriter::get_depth() const {
	return stack.size();
}

String XMLRecordWriter::get_output() const {
	if (start_tag_open) {
		// Show the open start tag as it will be written.
		return get_text() + ">";
	}
	return get_text();
}

PackedByteArray XMLRecordWriter::get_output_buffer() const {
	return get_output().to_utf8_buffer();
}

Error XMLRecordWriter::save(const String &p_path) const {
	ERR_FAIL_COND_V_MSG(!stack.is_empty(), ERR_UNCONFIGURED, vformat("Can't save '%s': %d element(s) are still open; call end_all() first.", p_path, int(stack.size())));
	Error err = OK;
	Ref<FileAccess> target = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Can't open the file '%s' for writing.", p_path));
	target->store_string(get_text());
	if (target->get_error() != OK && target->get_error() != ERR_FILE_EOF) {
		return ERR_CANT_CREATE;
	}
	return OK;
}

void XMLRecordWriter::clear() {
	if (is_open() && !_is_buffer_mode()) {
		ERR_FAIL_MSG("clear() works on a buffer writer; this writer writes the file, close() it first.");
	}
	if (is_open()) {
		_clear_output();
	} else {
		open_bytes(options, format);
		record_mode = false;
	}
	stack.clear();
	start_tag_open = false;
	root_closed = false;
}

// Record mode: the layout of the DataTable XML codec (`<Items><Item><Id>1</Id></Item></Items>`).

void XMLRecordWriter::_close_root_tag() {
	if (root_tag_open) {
		_write_ascii(">");
		root_tag_open = false;
	}
}

void XMLRecordWriter::_write_cell_text(const String &p_text) {
	if (p_text.is_empty()) {
		return;
	}
	if (p_text.strip_edges().is_empty()) {
		// Whitespace-only text would be read as indentation; CDATA keeps it. "]]>" can't appear inside CDATA.
		_write("<![CDATA[" + p_text.replace("]]>", "]]]]><![CDATA[>") + "]]>");
		return;
	}
	_write(escape_text(p_text));
}

Error XMLRecordWriter::_write_begin() {
	if (!record_mode) {
		return OK;
	}
	if (text_options.xml_declaration) {
		_write_ascii("<?xml version=\"1.0\" encoding=\"UTF-8\"?>");
		if (!text_options.indent.is_empty()) {
			_write_ascii("\n");
		}
	}
	_write("<" + DataTableXml::escape_name(_get_table_name_or_default()));
	if (!marked_key.is_empty()) {
		_write(" key=\"" + escape_attribute(DataTableXml::escape_name(marked_key)) + "\""); // The column of the row keys.
	}
	root_tag_open = true;
	return OK;
}

Error XMLRecordWriter::_write_record() {
	if (escaped_columns.size() != columns.size()) {
		escaped_columns.clear();
		for (const String &column : columns) {
			escaped_columns.push_back(DataTableXml::escape_name(column));
		}
	}
	_close_root_tag();
	const String &indent_text = text_options.indent;
	const String row = DataTableXml::escape_name(_get_row_name_or_default());
	String text = indent_text.is_empty() ? String() : "\n" + indent_text;
	text += "<" + row;
	if (text_options.xml_cell_attributes) {
		LocalVector<int> order;
		for (uint32_t column = 0; column < columns.size(); column++) {
			if (present[column]) {
				order.push_back(column);
			}
		}
		if (text_options.sort_keys) {
			// Few attributes: insertion sort by name.
			for (uint32_t i = 1; i < order.size(); i++) {
				for (uint32_t j = i; j > 0 && escaped_columns[order[j]] < escaped_columns[order[j - 1]]; j--) {
					SWAP(order[j], order[j - 1]);
				}
			}
		}
		for (const int column : order) {
			text += " " + escaped_columns[column] + "=\"" + escape_attribute(DataTable::value_to_text(cells[column])) + "\"";
		}
		_write(text + "/>");
		return OK;
	}
	bool has_cells = false;
	for (uint32_t column = 0; column < columns.size(); column++) {
		if (!present[column]) {
			continue;
		}
		if (!has_cells) {
			has_cells = true;
			text += ">";
		}
		if (!indent_text.is_empty()) {
			text += "\n" + indent_text + indent_text;
		}
		text += "<" + escaped_columns[column] + ">";
		_write(text);
		_write_cell_text(DataTable::value_to_text(cells[column]));
		text = "</" + escaped_columns[column] + ">";
	}
	if (!has_cells) {
		_write(text + "/>");
		return OK;
	}
	if (!indent_text.is_empty()) {
		text += "\n" + indent_text;
	}
	_write(text + "</" + row + ">");
	return OK;
}

Error XMLRecordWriter::_write_end() {
	if (!record_mode) {
		return OK;
	}
	if (root_tag_open) {
		root_tag_open = false;
		_write_ascii("/>");
	} else {
		if (!text_options.indent.is_empty()) {
			_write_ascii("\n");
		}
		_write("</" + DataTableXml::escape_name(_get_table_name_or_default()) + ">");
	}
	if (!text_options.indent.is_empty()) {
		_write_ascii("\n");
	}
	return OK;
}

Ref<XMLRecordWriter> XMLRecordWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options, const Ref<XML> &p_format) {
	return _open_as<XMLRecordWriter>(p_path, false, p_options, p_format);
}

Ref<XMLRecordWriter> XMLRecordWriter::open_buffer(const Ref<SerializerOptions> &p_options, const Ref<XML> &p_format) {
	return _open_as<XMLRecordWriter>(String(), true, p_options, p_format);
}

XMLRecordWriter::XMLRecordWriter() {
	open_bytes(Ref<SerializerOptions>());
	record_mode = false;
}

void XMLRecordWriter::_bind_methods() {
	ClassDB::bind_static_method("XMLRecordWriter", D_METHOD("open", "path", "options", "format"), &XMLRecordWriter::open, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<XML>()));
	ClassDB::bind_static_method("XMLRecordWriter", D_METHOD("open_buffer", "options", "format"), &XMLRecordWriter::open_buffer, DEFVAL(Ref<SerializerOptions>()), DEFVAL(Ref<XML>()));
	ClassDB::bind_static_method("XMLRecordWriter", D_METHOD("is_valid_name", "name"), &XMLRecordWriter::is_valid_name);
	ClassDB::bind_static_method("XMLRecordWriter", D_METHOD("escape_text", "text"), &XMLRecordWriter::escape_text);
	ClassDB::bind_static_method("XMLRecordWriter", D_METHOD("escape_attribute", "value"), &XMLRecordWriter::escape_attribute);

	ClassDB::bind_method(D_METHOD("set_indent", "indent"), &XMLRecordWriter::set_indent);
	ClassDB::bind_method(D_METHOD("get_indent"), &XMLRecordWriter::get_indent);

	ClassDB::bind_method(D_METHOD("write_declaration", "version", "encoding"), &XMLRecordWriter::write_declaration, DEFVAL("1.0"), DEFVAL("UTF-8"));
	ClassDB::bind_method(D_METHOD("begin_element", "name"), &XMLRecordWriter::begin_element);
	ClassDB::bind_method(D_METHOD("add_attribute", "name", "value"), &XMLRecordWriter::add_attribute);
	ClassDB::bind_method(D_METHOD("write_text", "text"), &XMLRecordWriter::write_text);
	ClassDB::bind_method(D_METHOD("write_cdata", "text"), &XMLRecordWriter::write_cdata);
	ClassDB::bind_method(D_METHOD("write_element", "name", "text"), &XMLRecordWriter::write_element, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("end_element"), &XMLRecordWriter::end_element);
	ClassDB::bind_method(D_METHOD("end_all"), &XMLRecordWriter::end_all);

	ClassDB::bind_method(D_METHOD("get_depth"), &XMLRecordWriter::get_depth);
	ClassDB::bind_method(D_METHOD("get_output"), &XMLRecordWriter::get_output);
	ClassDB::bind_method(D_METHOD("get_output_buffer"), &XMLRecordWriter::get_output_buffer);
	ClassDB::bind_method(D_METHOD("save", "path"), &XMLRecordWriter::save);
	ClassDB::bind_method(D_METHOD("clear"), &XMLRecordWriter::clear);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "indent"), "set_indent", "get_indent");
}
