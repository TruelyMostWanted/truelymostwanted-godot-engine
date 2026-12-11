/**************************************************************************/
/*  yaml_tree_adapter.cpp                                                 */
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

#include "yaml_tree_adapter.h"

#include "../yaml_text.h"

#include "core/io/text_data_file.h"
#include "core/io/text_file.h"

Ref<DataTreeAdapter> YAMLTreeAdapter::create(const Ref<Resource> &p_resource) {
	const TextFile *file = Object::cast_to<TextFile>(p_resource.ptr());
	if (!file || Object::cast_to<TextDataFile>(file) || file->get_class() != "TextFile") {
		return Ref<DataTreeAdapter>();
	}
	const String extension = (p_resource->get_path().is_empty() ? file->get_file_path() : p_resource->get_path()).get_extension().to_lower();
	if (extension != "yaml" && extension != "yml") {
		return Ref<DataTreeAdapter>();
	}
	return Ref<DataTreeAdapter>(memnew(YAMLTreeAdapter));
}

void YAMLTreeAdapter::_parse() const {
	const Ref<TextFile> file = resource;
	const String text = file.is_valid() ? file->get_text() : String();
	if (parsed && text == parsed_text) {
		return;
	}
	parsed = true;
	parsed_text = text;
	error_message = String();
	root = Dictionary();
	YAMLText::ParseResult result;
	YAMLText::parse(text, result);
	if (result.error != OK) {
		error_message = result.line > 0 ? vformat(TTR("The text has an error in line %d: %s"), result.line, result.message) : result.message;
	} else if (result.documents.size() != 1) {
		error_message = TTR("The file has several documents. The Tree dock shows files with one document.");
	} else if (result.documents[0].get_type() == Variant::DICTIONARY || result.documents[0].get_type() == Variant::ARRAY) {
		root = result.documents[0];
	} else if (result.documents[0].get_type() != Variant::NIL) {
		error_message = TTR("The document is a single value, not a mapping or a list.");
	}
}

Variant YAMLTreeAdapter::_get_root() const {
	_parse();
	return root;
}

String YAMLTreeAdapter::get_error_message() const {
	_parse();
	return error_message;
}

void YAMLTreeAdapter::_commit() {
	Ref<TextFile> file = resource;
	ERR_FAIL_COND(file.is_null() || !error_message.is_empty());
	String text;
	String error;
	if (YAMLText::emit_document(root, YAMLText::EmitOptions(), text, error) != OK) {
		ERR_PRINT(vformat("Cannot write the YAML tree: %s", error));
		return;
	}
	for (const String &line : parsed_text.split("\n")) {
		if (line.strip_edges().begins_with("#")) {
			_set_lost_notice(); // The writer does not keep comments.
			break;
		}
	}
	file->set_text(text);
	parsed_text = file->get_text(); // The tree in `root` is the text just written.
}
