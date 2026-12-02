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

void MarkdownTreeAdapter::_update_cache() const {
	const Markdown *markdown = _get_markdown();
	if (!markdown) {
		children.clear();
		names.clear();
		issue_counts.clear();
		issue_messages.clear();
		issue_rows.clear();
		total_issues = 0;
		cached = false;
		return;
	}
	const String text = markdown->get_text();
	if (cached && text.ptr() == cached_text.ptr()) {
		return;
	}
	cached_text = text;
	cached = true;
	const int count = markdown->get_section_count();
	children.clear();
	children.resize(count + 1);
	names.resize(count);
	LocalVector<HashMap<String, int>> seen;
	seen.resize(count + 1);
	for (int i = 0; i < count; i++) {
		const int parent = markdown->get_section_parent(i) + 1;
		const String title = markdown->get_section_title(i);
		const int times = ++seen[parent][title];
		children[parent].push_back(i);
		names[i] = times == 1 ? title : vformat("%s (%d)", title, times);
	}

	// The checks show in the dock as well as in the text editor.
	issue_counts.clear();
	issue_counts.resize(count);
	issue_messages.clear();
	issue_messages.resize(count);
	issue_rows.clear();
	issue_rows.resize(count);
	total_issues = 0;
	for (int i = 0; i < count; i++) {
		issue_counts[i] = 0;
	}
	const Ref<DataTableValidation> validation = markdown->validate();
	total_issues = validation.is_valid() ? validation->get_issue_count() : 0;
	for (int i = 0; validation.is_valid() && i < validation->get_issue_count(); i++) {
		// The section of a line is the last one whose heading comes before it (binary search, the headings are in order).
		const int line = validation->get_issue_line(i);
		int low = 0;
		int high = count;
		while (low < high) {
			const int middle = (low + high) / 2;
			if (markdown->get_section_line_start(middle) <= line) {
				low = middle + 1;
			} else {
				high = middle;
			}
		}
		const int section = low - 1;
		if (section < 0) {
			continue; // Before the first heading.
		}
		if (issue_counts[section]++ == 0) {
			issue_messages[section] = validation->get_issue_message(i);
		}
		if (issue_counts[section] <= MAX_ISSUE_ROWS) {
			issue_rows[section][vformat(TTR("Issue %d (line %d)"), issue_counts[section], line)] = validation->get_issue_message(i);
		}
	}
}

void MarkdownTreeAdapter::_list_children(int p_parent, LocalVector<int> &r_indexes, Vector<String> &r_segments) const {
	_update_cache();
	if (p_parent + 1 < 0 || p_parent + 1 >= (int)children.size()) {
		return;
	}
	for (int index : children[p_parent + 1]) {
		r_indexes.push_back(index);
		r_segments.push_back(names[index]);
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
	_update_cache();
	if (index < (int)issue_counts.size() && issue_counts[index] > 0) {
		r_entry.value += "  |  " + vformat(TTRN("%d issue: %s", "%d issues, first: %s", issue_counts[index]), issue_counts[index], issue_messages[index]);
		r_entry.issue_count = issue_counts[index];
		r_entry.issue = issue_messages[index];
	}
}

Variant MarkdownTreeAdapter::get_container(const PackedStringArray &p_path) const {
	const Markdown *markdown = _get_markdown();
	int index = -1;
	if (!markdown || !_find(p_path, index)) {
		return Variant();
	}
	_update_cache();
	Dictionary rows;
	if (index < 0) {
		rows[TTR("Sections")] = markdown->get_section_count();
		rows[TTR("Issues")] = total_issues;
		return rows;
	}
	rows[TTR("Level")] = markdown->get_section_level(index);
	rows[TTR("Lines")] = vformat("%d-%d", markdown->get_section_line_start(index), markdown->get_section_line_end(index));
	rows[TTR("Subsections")] = index < (int)children.size() - 1 ? (int)children[index + 1].size() : 0;
	rows[TTR("Issues")] = index < (int)issue_counts.size() ? issue_counts[index] : 0;
	if (index < (int)issue_rows.size()) {
		for (const KeyValue<Variant, Variant> &kv : issue_rows[index]) {
			rows[kv.key] = kv.value;
		}
	}
	return rows;
}

int MarkdownTreeAdapter::get_issue_count() const {
	_update_cache();
	return total_issues;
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
