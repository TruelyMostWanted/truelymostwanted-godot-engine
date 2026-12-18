/**************************************************************************/
/*  markdown_editor_format.cpp                                            */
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

#include "markdown_editor_format.h"

#include "../markdown.h"

#include "core/io/file_access.h"

PackedStringArray MarkdownEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("md");
	endings.push_back("markdown");
	return endings;
}

Variant MarkdownEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	Ref<Markdown> markdown;
	markdown.instantiate();
	markdown->set_text(p_text);
	const int count = markdown->get_section_count();
	// One mapping per heading; the mapping of a heading holds its sub-headings.
	Vector<Dictionary> nodes;
	nodes.resize(count);
	Dictionary root;
	for (int i = 0; i < count; i++) {
		const int parent = markdown->get_section_parent(i);
		Dictionary &siblings = parent < 0 ? root : nodes.write[parent];
		String name = markdown->get_section_title(i);
		for (int times = 2; siblings.has(name); times++) {
			name = vformat("%s (%d)", markdown->get_section_title(i), times);
		}
		nodes.write[i] = Dictionary();
		siblings[name] = nodes[i];
	}
	return root;
}

Variant MarkdownEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return FileAccess::exists(p_path) ? get_tree_from_text(FileAccess::get_file_as_string(p_path), p_options) : Variant();
}

Ref<DataResult> MarkdownEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	if (!FileAccess::exists(p_path)) {
		return DataResult::create(Variant(), ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", p_path));
	}
	return DataResult::create(get_tree_from_text(FileAccess::get_file_as_string(p_path), p_options), OK);
}
