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

#include "core/io/xml_format.h"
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
	return XML::parse_text(p_text, root, error, line) == OK ? Variant(root) : Variant();
}

Ref<Resource> XMLEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

Ref<DataResult> XMLEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	Ref<XML> xml;
	xml.instantiate();
	if (!DataTextEdit::parse(p_edit, edit) || xml->parse(p_text, true) != OK || xml->get_data().get_type() != Variant::DICTIONARY) {
		return DataResult::create(Variant(), ERR_PARSE_ERROR, "The text is not a valid XML document.");
	}
	if (edit.action == ACTION_ADD_CONTAINER) {
		// An element below the element at `path`: `key` is its tag name.
		Dictionary element;
		element[XML::KEY_NAME] = edit.key.is_empty() ? String("item") : edit.key;
		element[XML::KEY_ATTRIBUTES] = Dictionary();
		element[XML::KEY_CHILDREN] = Array();
		edit.action = ACTION_ADD_VALUE;
		edit.key = String();
		edit.value = element;
		edit.path.push_back(XML::KEY_CHILDREN);
	}
	Variant tree = Dictionary(xml->get_data()).duplicate(true);
	const Error err = DataTextEdit::apply(tree, edit);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("The edit \"%s\" does not fit the tree.", edit.action));
	}
	xml->set_data(tree);
	const String written = xml->encode_to_text();
	if (written.is_empty()) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, "The edited tree is not a valid XML document.");
	}
	// The declaration, comments and indentation come back with the layout of the parsed text; the lines the edit did not touch
	// stay as they were written.
	const String merged = DataTextEdit::merge_lines(p_text, written, DataTextEdit::COMMENTS_XML, false);
	if (!merged.is_empty() && get_tree_from_text(merged, p_options) == get_tree_from_text(written, p_options)) {
		r_patch.text = merged;
		return DataResult::create(merged, OK);
	}
	r_patch.text = written;
	PackedStringArray warnings;
	warnings.push_back("The comments and the formatting of the text could not be kept: the text was written again.");
	return DataResult::create(written, OK, String(), 0, 0, String(), warnings);
}
