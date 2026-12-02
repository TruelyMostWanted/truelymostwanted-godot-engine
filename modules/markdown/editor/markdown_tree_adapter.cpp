/**************************************************************************/
/*  markdown_tree_adapter.cpp                                             */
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

#include "markdown_tree_adapter.h"

#include "../markdown.h"

#include "core/object/class_db.h"

Markdown *MarkdownTreeAdapter::_get_markdown() const {
	return Object::cast_to<Markdown>(resource.ptr());
}

Ref<DataTreeAdapter> MarkdownTreeAdapter::create(const Ref<Resource> &p_resource) {
	return Ref<DataTreeAdapter>(memnew(MarkdownTreeAdapter));
}

void MarkdownTreeAdapter::_list_children(int p_parent, LocalVector<int> &r_indexes, Vector<String> &r_segments) const {
	const Markdown *markdown = _get_markdown();
	if (!markdown) {
		return;
	}
	HashMap<String, int> seen;
	const int count = markdown->get_section_count();
	for (int i = 0; i < count; i++) {
		if (markdown->get_section_parent(i) != p_parent) {
			continue;
		}
		const String title = markdown->get_section_title(i);
		const int times = ++seen[title];
		r_indexes.push_back(i);
		r_segments.push_back(times == 1 ? title : vformat("%s (%d)", title, times));
	}
}

bool MarkdownTreeAdapter::_find(const PackedStringArray &p_path, int &r_index) const {
	int node = -1;
	for (const String &segment : p_path) {
		LocalVector<int> indexes;
		Vector<String> segments;
		_list_children(node, indexes, segments);
		int found = -1;
		for (int i = 0; i < segments.size(); i++) {
			if (segments[i] == segment) {
				found = indexes[i];
				break;
			}
		}
		if (found < 0) {
			return false;
		}
		node = found;
	}
	r_index = node;
	return true;
}

int MarkdownTreeAdapter::_get_child_count(const Variant &p_node) const {
	LocalVector<int> indexes;
	Vector<String> segments;
	_list_children(p_node, indexes, segments);
	return indexes.size();
}

void MarkdownTreeAdapter::_get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const {
	LocalVector<int> indexes;
	Vector<String> segments;
	_list_children(p_node, indexes, segments);
	for (int i = p_from; i < MIN(p_end, (int)indexes.size()); i++) {
		r_entries.push_back(_make_entry(segments[i], Variant(indexes[i]), p_depth));
	}
}

bool MarkdownTreeAdapter::_get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const {
	LocalVector<int> indexes;
	Vector<String> segments;
	_list_children(p_node, indexes, segments);
	for (int i = 0; i < segments.size(); i++) {
		if (segments[i] == p_segment) {
			r_child = Variant(indexes[i]);
			return true;
		}
	}
	return false;
}

void MarkdownTreeAdapter::_decorate(Entry &r_entry, int p_depth) const {
	const Markdown *markdown = _get_markdown();
	const int index = r_entry.data;
	if (!markdown || index < 0) {
		return;
	}
	r_entry.key = markdown->get_section_title(index);
	r_entry.type = vformat(TTR("Heading %d"), markdown->get_section_level(index));
	r_entry.value = vformat(TTR("Lines %d-%d"), markdown->get_section_line_start(index), markdown->get_section_line_end(index));
}

String MarkdownTreeAdapter::format_path(const PackedStringArray &p_path) const {
	const Markdown *markdown = _get_markdown();
	String text;
	int node = -1;
	for (const String &segment : p_path) {
		LocalVector<int> indexes;
		Vector<String> segments;
		_list_children(node, indexes, segments);
		int found = -1;
		for (int i = 0; i < segments.size(); i++) {
			if (segments[i] == segment) {
				found = indexes[i];
				break;
			}
		}
		text += (text.is_empty() ? "" : " > ") + (found >= 0 && markdown ? markdown->get_section_title(found) : segment);
		node = found;
		if (found < 0) {
			break;
		}
	}
	return text;
}

Error MarkdownTreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	Markdown *markdown = _get_markdown();
	int parent = -1;
	if (!markdown || !_find(p_path, parent)) {
		return ERR_DOES_NOT_EXIST;
	}
	if (p_key.strip_edges().is_empty() || p_key.contains_char('\n') || (parent >= 0 && markdown->get_section_level(parent) >= Markdown::MAX_LEVEL)) {
		return ERR_INVALID_PARAMETER;
	}
	return markdown->add_section(p_key, parent) >= 0 ? OK : ERR_INVALID_PARAMETER;
}

Error MarkdownTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	Markdown *markdown = _get_markdown();
	int index = -1;
	if (!markdown || p_path.is_empty() || !_find(p_path, index)) {
		return ERR_DOES_NOT_EXIST;
	}
	return markdown->rename_section(index, p_key);
}

Error MarkdownTreeAdapter::remove(const PackedStringArray &p_path) {
	Markdown *markdown = _get_markdown();
	int index = -1;
	if (!markdown || p_path.is_empty() || !_find(p_path, index)) {
		return ERR_DOES_NOT_EXIST;
	}
	return markdown->remove_section(index);
}

Error MarkdownTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	Markdown *markdown = _get_markdown();
	int index = -1;
	if (!markdown || p_path.is_empty() || !_find(p_path, index)) {
		return ERR_DOES_NOT_EXIST;
	}
	return markdown->move_section(index, markdown->get_section_parent(index), p_index);
}
