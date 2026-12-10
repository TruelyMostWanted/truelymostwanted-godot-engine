/**************************************************************************/
/*  markdown.cpp                                                          */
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

#include "markdown.h"

#include "core/object/class_db.h"

static bool _md_is_ws(char32_t p_char) {
	return p_char == ' ' || p_char == '\t';
}

/////////////////////////////////////////////////////////////////////////////
// MarkdownSection.

void MarkdownSection::setup(int p_level, const String &p_title, int p_line_start, int p_line_end, int p_parent, const String &p_text) {
	level = p_level;
	title = p_title;
	line_start = p_line_start;
	line_end = p_line_end;
	parent = p_parent;
	text = p_text;
}

void MarkdownSection::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_level"), &MarkdownSection::get_level);
	ClassDB::bind_method(D_METHOD("get_title"), &MarkdownSection::get_title);
	ClassDB::bind_method(D_METHOD("get_line_start"), &MarkdownSection::get_line_start);
	ClassDB::bind_method(D_METHOD("get_line_end"), &MarkdownSection::get_line_end);
	ClassDB::bind_method(D_METHOD("get_parent"), &MarkdownSection::get_parent);
	ClassDB::bind_method(D_METHOD("get_text"), &MarkdownSection::get_text);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "level"), "", "get_level");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "title"), "", "get_title");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_start"), "", "get_line_start");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "line_end"), "", "get_line_end");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "parent"), "", "get_parent");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text"), "", "get_text");
}

/////////////////////////////////////////////////////////////////////////////
// Parser.

// A fence line: spaces, then at least three ` or ~.
bool Markdown::_fence_at(const char32_t *p_chars, int p_start, int p_end, char32_t &r_char, int &r_length) {
	int p = p_start;
	while (p < p_end && p_chars[p] == ' ') {
		p++;
	}
	if (p >= p_end || (p_chars[p] != '`' && p_chars[p] != '~')) {
		return false;
	}
	const char32_t fence = p_chars[p];
	int q = p;
	while (q < p_end && p_chars[q] == fence) {
		q++;
	}
	if (q - p < 3) {
		return false;
	}
	r_char = fence;
	r_length = q - p;
	return true;
}

int Markdown::_line_offset(int p_line) const {
	return p_line < (int)line_starts.size() ? line_starts[p_line] : text.length();
}

int Markdown::_line_content_end(int p_line) const {
	const char32_t *chars = text.ptr();
	const int start = line_starts[p_line];
	int end = _line_offset(p_line + 1);
	if (end > start && chars[end - 1] == '\n') {
		end--;
	}
	if (end > start && chars[end - 1] == '\r') {
		end--;
	}
	return end;
}

String Markdown::_get_eol() const {
	const int newline = text.find_char('\n');
	return newline > 0 && text[newline - 1] == '\r' ? String("\r\n") : String("\n");
}

String Markdown::_get_lines(int p_from, int p_to) const {
	const int from = _line_offset(p_from);
	return text.substr(from, _line_offset(p_to) - from);
}

void Markdown::_parse() const {
	if (parsed && parsed_text.ptr() == text.ptr() && parsed_text.length() == text.length()) {
		return;
	}
	parsed = true;
	parsed_text = text;
	line_starts.clear();
	line_flags.clear();
	sections.clear();
	unclosed_fences.clear();
	front_matter_lines = 0;

	const int length = text.length();
	const char32_t *chars = text.ptr();
	if (length > 0) {
		line_starts.push_back(0);
		for (int i = 0; i < length - 1; i++) {
			if (chars[i] == '\n') {
				line_starts.push_back(i + 1);
			}
		}
	}
	const int count = line_starts.size();
	line_flags.resize_initialized(count);

	int line = 0;
	// Front matter: `---` on the first line up to the next `---` or `...`.
	if (count > 0) {
		const int end = _line_content_end(0);
		if (end == 3 && chars[0] == '-' && chars[1] == '-' && chars[2] == '-') {
			for (int j = 1; j < count; j++) {
				const int start = line_starts[j];
				const int stop = _line_content_end(j);
				if (stop - start == 3 && ((chars[start] == '-' && chars[start + 1] == '-' && chars[start + 2] == '-') || (chars[start] == '.' && chars[start + 1] == '.' && chars[start + 2] == '.'))) {
					front_matter_lines = j + 1;
					break;
				}
			}
			for (int j = 0; j < front_matter_lines; j++) {
				line_flags[j] = LINE_FRONT_MATTER;
			}
			line = front_matter_lines;
		}
	}

	bool in_fence = false;
	char32_t fence_char = 0;
	int fence_length = 0;
	int fence_line = 0;
	LocalVector<int> stack;
	for (; line < count; line++) {
		const int start = line_starts[line];
		const int end = _line_content_end(line);
		char32_t fence = 0;
		int fence_run = 0;
		if (in_fence) {
			line_flags[line] |= LINE_CODE;
			if (_fence_at(chars, start, end, fence, fence_run) && fence == fence_char && fence_run >= fence_length) {
				bool only_fence = true;
				for (int k = start; k < end; k++) {
					if (chars[k] != ' ' && chars[k] != fence_char) {
						only_fence = false;
						break;
					}
				}
				if (only_fence) {
					in_fence = false;
				}
			}
			continue;
		}
		if (_fence_at(chars, start, end, fence, fence_run)) {
			in_fence = true;
			fence_char = fence;
			fence_length = fence_run;
			fence_line = line;
			line_flags[line] |= LINE_CODE | LINE_FENCE_OPEN;
			continue;
		}
		int p = start;
		while (p < end && chars[p] == ' ') {
			p++;
		}
		if (p - start > 3 || p >= end || chars[p] != '#') {
			continue;
		}
		int q = p;
		while (q < end && chars[q] == '#') {
			q++;
		}
		const int level = q - p;
		if (level > MAX_LEVEL || (q < end && !_md_is_ws(chars[q]))) {
			continue;
		}
		int title_start = q;
		while (title_start < end && _md_is_ws(chars[title_start])) {
			title_start++;
		}
		int title_end = end;
		while (title_end > title_start && _md_is_ws(chars[title_end - 1])) {
			title_end--;
		}
		// A closing sequence of `#` is no part of the title.
		int closing = title_end;
		while (closing > title_start && chars[closing - 1] == '#') {
			closing--;
		}
		if (closing < title_end && (closing == title_start || _md_is_ws(chars[closing - 1]))) {
			title_end = closing;
			while (title_end > title_start && _md_is_ws(chars[title_end - 1])) {
				title_end--;
			}
		}
		while (!stack.is_empty() && sections[stack[stack.size() - 1]].level >= level) {
			sections[stack[stack.size() - 1]].line_end = line - 1;
			stack.resize(stack.size() - 1);
		}
		Section section;
		section.level = level;
		section.marker = p;
		section.title_start = title_start;
		section.title_end = title_end;
		section.line_start = line;
		section.line_end = count - 1;
		section.parent = stack.is_empty() ? -1 : stack[stack.size() - 1];
		section.title = text.substr(title_start, title_end - title_start);
		stack.push_back(sections.size());
		sections.push_back(section);
	}
	if (in_fence) {
		unclosed_fences.push_back(fence_line);
	}
}

int Markdown::_last_in_subtree(int p_index) const {
	int last = p_index;
	while (last + 1 < (int)sections.size() && sections[last + 1].line_start <= sections[p_index].line_end) {
		last++;
	}
	return last;
}

void Markdown::set_text(const String &p_code) {
	TextFile::set_text(p_code);
	parsed = false;
	parsed_text = String();
	emit_changed();
}

/////////////////////////////////////////////////////////////////////////////
// Outline.

int Markdown::get_section_count() const {
	_parse();
	return sections.size();
}

int Markdown::get_section_level(int p_index) const {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), 1);
	return sections[p_index].level;
}

String Markdown::get_section_title(int p_index) const {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), String());
	return sections[p_index].title;
}

int Markdown::get_section_parent(int p_index) const {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), -1);
	return sections[p_index].parent;
}

int Markdown::get_section_line_start(int p_index) const {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), 0);
	return sections[p_index].line_start + 1;
}

int Markdown::get_section_line_end(int p_index) const {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), 0);
	return sections[p_index].line_end + 1;
}

Ref<MarkdownSection> Markdown::_make_section(int p_index) const {
	const Section &section = sections[p_index];
	// The own text ends at the next heading, whatever its level.
	const int body_end = p_index + 1 < (int)sections.size() ? sections[p_index + 1].line_start : _get_line_count();
	Ref<MarkdownSection> snapshot;
	snapshot.instantiate();
	snapshot->setup(section.level, section.title, section.line_start + 1, section.line_end + 1, section.parent, _get_lines(section.line_start + 1, body_end));
	return snapshot;
}

TypedArray<MarkdownSection> Markdown::get_sections() const {
	_parse();
	TypedArray<MarkdownSection> result;
	result.resize(sections.size());
	for (int i = 0; i < (int)sections.size(); i++) {
		result[i] = _make_section(i);
	}
	return result;
}

Ref<MarkdownSection> Markdown::get_section(const PackedStringArray &p_title_path) const {
	_parse();
	if (p_title_path.is_empty()) {
		return Ref<MarkdownSection>();
	}
	int parent = -1;
	int found = -1;
	for (const String &title : p_title_path) {
		found = -1;
		for (int i = 0; i < (int)sections.size(); i++) {
			if (sections[i].parent == parent && sections[i].title == title) {
				found = i;
				break;
			}
		}
		if (found < 0) {
			return Ref<MarkdownSection>();
		}
		parent = found;
	}
	return _make_section(found);
}

int Markdown::find_section_at_line(int p_line) const {
	_parse();
	const int line = p_line - 1;
	int found = -1;
	for (int i = 0; i < (int)sections.size(); i++) {
		if (sections[i].line_start > line) {
			break;
		}
		if (line <= sections[i].line_end) {
			found = i; // Later sections of the same range are deeper.
		}
	}
	return found;
}

String Markdown::get_front_matter() const {
	_parse();
	if (front_matter_lines < 2) {
		return String();
	}
	const int from = _line_offset(1);
	const int to = line_starts[front_matter_lines - 1];
	return text.substr(from, to - from);
}

/////////////////////////////////////////////////////////////////////////////
// Edits.

Error Markdown::rename_section(int p_index, const String &p_title) {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), ERR_INVALID_PARAMETER);
	const String title = p_title.strip_edges();
	if (title.is_empty() || title.contains_char('\n') || title.contains_char('\r')) {
		return ERR_INVALID_PARAMETER;
	}
	const Section &section = sections[p_index];
	if (section.title == title) {
		return OK;
	}
	set_text(text.substr(0, section.title_start) + title + text.substr(section.title_end));
	return OK;
}

Error Markdown::set_section_level(int p_index, int p_level) {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), ERR_INVALID_PARAMETER);
	const int level = CLAMP(p_level, 1, MAX_LEVEL);
	const int delta = level - sections[p_index].level;
	if (delta == 0) {
		return OK;
	}
	const int last = _last_in_subtree(p_index);
	String out;
	int position = 0;
	for (int i = p_index; i <= last; i++) {
		const Section &section = sections[i];
		out += text.substr(position, section.marker - position);
		out += String("#").repeat(CLAMP(section.level + delta, 1, MAX_LEVEL));
		position = section.marker + section.level;
	}
	out += text.substr(position);
	set_text(out);
	return OK;
}

// The text of the lines p_first .. p_last (0-based, inclusive) with the headings of that range moved by p_delta levels.
String Markdown::_block_text(int p_first, int p_last, int p_delta) const {
	const int from = _line_offset(p_first);
	const int to = _line_offset(p_last + 1);
	String out;
	int position = from;
	for (const Section &section : sections) {
		if (section.line_start < p_first || section.line_start > p_last) {
			continue;
		}
		out += text.substr(position, section.marker - position);
		out += String("#").repeat(CLAMP(section.level + p_delta, 1, MAX_LEVEL));
		position = section.marker + section.level;
	}
	out += text.substr(position, to - position);
	return out;
}

Error Markdown::_check_parent(int p_parent, int p_skip) const {
	if (p_parent < -1 || p_parent >= (int)sections.size()) {
		return ERR_INVALID_PARAMETER;
	}
	// Not into the section itself or one of its own subsections.
	for (int walk = p_parent; walk >= 0 && p_skip >= 0; walk = sections[walk].parent) {
		if (walk == p_skip) {
			return ERR_INVALID_PARAMETER;
		}
	}
	if (p_parent >= 0 && sections[p_parent].level >= MAX_LEVEL) {
		return ERR_INVALID_PARAMETER;
	}
	return OK;
}

// The line before which a section becomes child p_index of p_parent (the end of the parent for p_index < 0 or past
// the last child); the section p_skip is not counted.
int Markdown::_find_insert_line(int p_parent, int p_index, int p_skip) const {
	LocalVector<int> children;
	for (int i = 0; i < (int)sections.size(); i++) {
		if (sections[i].parent == p_parent && i != p_skip) {
			children.push_back(i);
		}
	}
	if (p_index >= 0 && p_index < (int)children.size()) {
		return sections[children[p_index]].line_start;
	}
	if (!children.is_empty()) {
		return sections[children[children.size() - 1]].line_end + 1;
	}
	return p_parent < 0 ? _get_line_count() : sections[p_parent].line_end + 1;
}

Error Markdown::move_section(int p_index, int p_to_parent, int p_to_index) {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), ERR_INVALID_PARAMETER);
	const Error check = _check_parent(p_to_parent, p_index);
	if (check != OK) {
		return check;
	}
	const Section &section = sections[p_index];
	const int first = section.line_start;
	const int last = section.line_end;
	const int target = _find_insert_line(p_to_parent, p_to_index, p_index);
	const int new_level = p_to_parent < 0 ? 1 : sections[p_to_parent].level + 1;
	const int delta = new_level - section.level;
	if (delta == 0 && (target == first || target == last + 1)) {
		return OK; // Already there.
	}
	const String eol = _get_eol();
	const int block_from = _line_offset(first);
	const int block_to = _line_offset(last + 1);
	const int at = _line_offset(target);
	String block = _block_text(first, last, delta);
	// A block that was the last line of the file has no line break; a block that now has text after it needs one.
	if (!block.ends_with("\n") && target <= first) {
		block += eol;
	}
	String out;
	if (target <= first) {
		String before = text.substr(0, at);
		if (!before.is_empty() && !before.ends_with("\n")) {
			before += eol;
		}
		out = before + block + text.substr(at, block_from - at) + text.substr(block_to);
	} else {
		String head = text.substr(0, block_from) + text.substr(block_to, at - block_to);
		if (!head.is_empty() && !head.ends_with("\n")) {
			head += eol;
		}
		out = head + block + text.substr(at);
	}
	set_text(out);
	return OK;
}

int Markdown::add_section(const String &p_title, int p_parent, int p_index) {
	_parse();
	const String title = p_title.strip_edges();
	ERR_FAIL_COND_V_MSG(title.is_empty() || title.contains_char('\n') || title.contains_char('\r'), -1, "The title of a section must be one line of text.");
	ERR_FAIL_COND_V_MSG(_check_parent(p_parent, -1) != OK, -1, "The parent of a new section must be -1 or a section of level 1 to 5.");
	const int level = p_parent < 0 ? 1 : sections[p_parent].level + 1;
	const int target = _find_insert_line(p_parent, p_index, -1);
	const String eol = _get_eol();
	const int at = _line_offset(target);
	String head = text.substr(0, at);
	if (!head.is_empty() && !head.ends_with("\n")) {
		head += eol;
	}
	set_text(head + String("#").repeat(level) + " " + title + eol + eol + text.substr(at));
	_parse();
	for (int i = 0; i < (int)sections.size(); i++) {
		if (sections[i].title == title && sections[i].parent == p_parent && sections[i].level == level && sections[i].line_start >= target) {
			return i;
		}
	}
	return -1;
}

Error Markdown::remove_section(int p_index) {
	_parse();
	ERR_FAIL_INDEX_V(p_index, (int)sections.size(), ERR_INVALID_PARAMETER);
	const Section &section = sections[p_index];
	set_text(text.substr(0, _line_offset(section.line_start)) + text.substr(_line_offset(section.line_end + 1)));
	return OK;
}

/////////////////////////////////////////////////////////////////////////////
// Bindings.

void Markdown::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_sections"), &Markdown::get_sections);
	ClassDB::bind_method(D_METHOD("get_section_count"), &Markdown::get_section_count);
	ClassDB::bind_method(D_METHOD("get_section", "title_path"), &Markdown::get_section);
	ClassDB::bind_method(D_METHOD("find_section_at_line", "line"), &Markdown::find_section_at_line);
	ClassDB::bind_method(D_METHOD("get_front_matter"), &Markdown::get_front_matter);

	ClassDB::bind_method(D_METHOD("rename_section", "index", "title"), &Markdown::rename_section);
	ClassDB::bind_method(D_METHOD("move_section", "index", "to_parent", "to_index"), &Markdown::move_section);
	ClassDB::bind_method(D_METHOD("set_section_level", "index", "level"), &Markdown::set_section_level);
	ClassDB::bind_method(D_METHOD("add_section", "title", "parent", "index"), &Markdown::add_section, DEFVAL(-1), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_section", "index"), &Markdown::remove_section);

	ClassDB::bind_method(D_METHOD("validate", "disabled_kinds"), &Markdown::validate, DEFVAL(TypedArray<int>()));
	ClassDB::bind_method(D_METHOD("to_bbcode", "base_font_size"), &Markdown::to_bbcode, DEFVAL(16));

	BIND_ENUM_CONSTANT(ISSUE_HEADING_LEVEL_SKIPPED);
	BIND_ENUM_CONSTANT(ISSUE_HEADING_DUPLICATE);
	BIND_ENUM_CONSTANT(ISSUE_CODE_FENCE_UNCLOSED);
	BIND_ENUM_CONSTANT(ISSUE_TABLE_COLUMN_COUNT);
	BIND_ENUM_CONSTANT(ISSUE_LINK_BROKEN);
	BIND_ENUM_CONSTANT(ISSUE_IMAGE_BROKEN);
	BIND_ENUM_CONSTANT(ISSUE_TRAILING_SPACES);
}
