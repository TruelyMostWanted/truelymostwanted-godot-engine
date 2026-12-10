/**************************************************************************/
/*  markdown.h                                                            */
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

#include "core/io/text_file.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

// One heading of a Markdown file with its content (#617): a read-only snapshot. It goes stale when the text of the
// Markdown changes (get_sections() again). Lines are 1-based.
class MarkdownSection : public RefCounted {
	GDCLASS(MarkdownSection, RefCounted);

	int level = 1;
	String title;
	int line_start = 1;
	int line_end = 1;
	int parent = -1;
	String text;

protected:
	static void _bind_methods();

public:
	void setup(int p_level, const String &p_title, int p_line_start, int p_line_end, int p_parent, const String &p_text);

	int get_level() const { return level; }
	String get_title() const { return title; }
	int get_line_start() const { return line_start; }
	int get_line_end() const { return line_end; }
	int get_parent() const { return parent; }
	String get_text() const { return text; }
};

// A Markdown file as a Resource (#617): the text is the source of truth, the outline of headings `#` to `######` is a
// cache that is built again after the text changed. Edits of the outline change only the lines they touch; the rest of
// the text stays as it is, byte for byte. Lines are 1-based (like TextFile.get_error_line).
class Markdown : public TextFile {
	GDCLASS(Markdown, TextFile);

public:
	static constexpr int MAX_LEVEL = 6;
	static constexpr int MAX_ISSUES = 1000;

	// The kinds of the issues validate() reports (#833).
	enum IssueKind {
		ISSUE_HEADING_LEVEL_SKIPPED,
		ISSUE_HEADING_DUPLICATE,
		ISSUE_CODE_FENCE_UNCLOSED,
		ISSUE_TABLE_COLUMN_COUNT,
		ISSUE_LINK_BROKEN,
		ISSUE_IMAGE_BROKEN,
		ISSUE_TRAILING_SPACES,
		ISSUE_KIND_MAX,
	};

private:
	struct Section {
		int level = 1;
		int marker = 0; // Offset of the first `#`.
		int title_start = 0; // Offsets of the title in the text.
		int title_end = 0;
		int line_start = 0; // 0-based lines.
		int line_end = 0;
		int parent = -1;
		String title;
	};

	enum LineFlags : uint8_t {
		LINE_FRONT_MATTER = 1,
		LINE_CODE = 2, // A fence line or a line inside a fenced code block.
		LINE_FENCE_OPEN = 4,
	};

	mutable bool parsed = false;
	mutable String parsed_text; // Shares the buffer of `text`: a different buffer means the text changed.
	mutable LocalVector<int> line_starts;
	mutable LocalVector<uint8_t> line_flags;
	mutable LocalVector<Section> sections;
	mutable LocalVector<int> unclosed_fences; // 0-based lines.
	mutable int front_matter_lines = 0;

	void _parse() const;
	int _get_line_count() const { return line_starts.size(); }
	int _line_content_end(int p_line) const;
	int _line_offset(int p_line) const; // Offset of line p_line; the text length at the end.
	String _get_eol() const;
	// The text of the lines [p_from, p_to) as in the file, line breaks included.
	String _get_lines(int p_from, int p_to) const;
	int _last_in_subtree(int p_index) const;
	int _find_insert_line(int p_parent, int p_index, int p_skip) const;
	String _block_text(int p_first, int p_last, int p_delta) const;
	Error _check_parent(int p_parent, int p_skip) const;

	static bool _fence_at(const char32_t *p_chars, int p_start, int p_end, char32_t &r_char, int &r_length);
	Ref<MarkdownSection> _make_section(int p_index) const;

protected:
	static void _bind_methods();

public:
	virtual void set_text(const String &p_code) override;

	int get_section_count() const;
	TypedArray<MarkdownSection> get_sections() const;
	Ref<MarkdownSection> get_section(const PackedStringArray &p_title_path) const;
	// The index of the innermost section that holds p_line (1-based); -1 before the first heading.
	int find_section_at_line(int p_line) const;
	String get_front_matter() const;

	Error rename_section(int p_index, const String &p_title);
	Error move_section(int p_index, int p_to_parent, int p_to_index);
	Error set_section_level(int p_index, int p_level);
	int add_section(const String &p_title, int p_parent = -1, int p_index = -1);
	Error remove_section(int p_index);

	// For the editor and the control (not bound): the fields of one section without a MarkdownSection.
	int get_section_level(int p_index) const;
	String get_section_title(int p_index) const;
	int get_section_parent(int p_index) const;
	int get_section_line_start(int p_index) const;
	int get_section_line_end(int p_index) const;

	// Entries `{ line, kind, message }` in line order (line 1-based, at most MAX_ISSUES), like the errors of ScriptLanguageExtension._validate().
	TypedArray<Dictionary> validate(const TypedArray<int> &p_disabled_kinds = TypedArray<int>()) const;
	String to_bbcode(int p_base_font_size = 16) const;
};

VARIANT_ENUM_CAST(Markdown::IssueKind);
