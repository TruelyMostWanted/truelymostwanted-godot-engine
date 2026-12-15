/**************************************************************************/
/*  yaml_records.cpp                                                      */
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

#include "yaml_records.h"

#include "yaml_text.h"

#include "core/io/resource_tree_mapper.h"
#include "core/io/serializer_options.h"
#include "core/object/class_db.h"

static YAMLText::EmitOptions _emit_options(const String &p_indent, bool p_sort_keys) {
	YAMLText::EmitOptions emit;
	emit.flow = p_indent.is_empty();
	emit.sort_keys = p_sort_keys;
	int width = 0;
	for (int i = 0; i < p_indent.length(); i++) {
		width += p_indent[i] == '\t' ? 4 : 1; // YAML has no tabs in indentation.
	}
	emit.indent_width = MAX(width, 1);
	return emit;
}

static Error _write_text(const Variant &p_data, const String &p_indent, bool p_sort_keys, String &r_text, String &r_error) {
	return YAMLText::emit_document(p_data, _emit_options(p_indent, p_sort_keys), r_text, r_error);
}

Error YAML::_parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) {
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	if (parsed.error != OK) {
		document_count = 0;
		r_data = Variant();
		r_error = parsed.message;
		r_line = parsed.line;
		r_column = parsed.column;
		return ERR_PARSE_ERROR;
	}
	document_count = p_text.strip_edges().is_empty() ? 0 : parsed.documents.size();
	const bool empty = document_count == 0 || parsed.documents[0].get_type() == Variant::NIL;
	r_data = empty ? Variant(Dictionary()) : parsed.documents[0]; // An empty file (or one with only comments) is an empty mapping.
	r_error = String();
	r_line = 0;
	r_column = 0;
	return OK;
}

Error YAML::_encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const {
	const ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, Ref<Resource>(const_cast<YAML *>(this)));
	return _write_text(p_data, options.indent, options.sort_keys, r_text, r_error);
}

void YAML::_get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("yaml");
	r_extensions->push_back("yml");
}

Error YAML::write_text(const Variant &p_data, const String &p_indent, String &r_text, String &r_error) {
	return _write_text(p_data, p_indent, false, r_text, r_error);
}

void YAML::set_indent(const String &p_indent) {
	indent = p_indent;
	emit_changed();
}

void YAML::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_indent", "indent"), &YAML::set_indent);
	ClassDB::bind_method(D_METHOD("get_indent"), &YAML::get_indent);
	ClassDB::bind_method(D_METHOD("get_document_count"), &YAML::get_document_count);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "indent"), "set_indent", "get_indent");
}

YAML::YAML() {
	_get_data_ref() = Dictionary();
}
