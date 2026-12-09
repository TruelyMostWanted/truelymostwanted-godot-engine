/**************************************************************************/
/*  markdown_tree_adapter.h                                               */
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

#pragma once

#include "editor/data/data_tree_adapter.h"

class Markdown;

// Markdown: the sections of the outline are NAMED nodes (the title is the name, a repeated title under the same parent
// gets " (2)", " (3)"), their children the subsections. A node is the index of its section in the Markdown (-1: the
// root). There are no values: the body text is edited in the text editor. Edits go through Markdown.rename_section(),
// move_section(), add_section() and remove_section(), which change only the lines they touch (#617).
class MarkdownTreeAdapter : public DataTreeAdapter {
	GDCLASS(MarkdownTreeAdapter, DataTreeAdapter);

	// The subsections of each section (index + 1, 0 = the root) and the name of each section in a path, built once
	// per text: the cache is valid while the Markdown holds the same text buffer.
	mutable String cached_text;
	mutable bool cached = false;
	mutable LocalVector<LocalVector<int>> children;
	mutable LocalVector<String> names;
	// The issues of Markdown.validate() in each section's own lines (not its subsections), and the first message.
	mutable LocalVector<int> issue_counts;
	mutable LocalVector<String> issue_messages;
	// The same as rows of the section's table ("Issue 1 (line 5)" -> message), and the count of the whole file.
	mutable LocalVector<Dictionary> issue_rows;
	mutable int total_issues = 0;
	static constexpr int MAX_ISSUE_ROWS = 100;

	Markdown *_get_markdown() const;
	void _update_cache() const;
	// The indexes of the subsections of p_parent in document order, with the name each has in a path.
	void _list_children(int p_parent, LocalVector<int> &r_indexes, Vector<String> &r_segments) const;
	// The section at p_path (-1 for the root); false if there is none.
	bool _find(const PackedStringArray &p_path, int &r_index) const;

protected:
	virtual Variant _get_root() const override { return Variant(-1); }
	virtual NodeKind _get_kind(const Variant &p_node) const override { return NODE_KIND_NAMED; }
	virtual int _get_child_count(const Variant &p_node) const override;
	virtual void _get_children(const Variant &p_node, int p_depth, int p_from, int p_end, LocalVector<Entry> &r_entries) const override;
	virtual bool _get_child(const Variant &p_node, const String &p_segment, Variant &r_child) const override;
	virtual void _decorate(Entry &r_entry, int p_depth) const override;

public:
	static Ref<DataTreeAdapter> create(const Ref<Resource> &p_resource);

	// "Guide > Install > Linux".
	virtual String format_path(const PackedStringArray &p_path) const override;
	// The table of a section: its level, lines, subsections and issues (read-only; the text is edited in the text editor).
	virtual Variant get_container(const PackedStringArray &p_path) const override;
	virtual int get_issue_count() const override;
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array()) override { return ERR_UNAVAILABLE; }
	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override { return ERR_UNAVAILABLE; }
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override { return ERR_UNAVAILABLE; }
	// Adds a subsection (a heading one level below the parent); the kind is ignored.
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) override;
	virtual Error rename(const PackedStringArray &p_path, const String &p_key) override;
	virtual Error remove(const PackedStringArray &p_path) override;
	// Moves the section (with its subsections) to position p_index among the sections of the same parent.
	virtual Error move(const PackedStringArray &p_path, int p_index) override;
};
