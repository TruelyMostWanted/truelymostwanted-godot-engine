/**************************************************************************/
/*  markdown_checks.cpp                                                   */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/string/ustring.h"

static bool _chk_is_ws(char32_t p_char) {
	return p_char == ' ' || p_char == '\t';
}

// The slug of a heading as GitHub makes it: lower case, letters, digits, "-" and "_" stay, spaces become "-".
static String _chk_make_slug(const String &p_title) {
	String slug;
	for (int i = 0; i < p_title.length(); i++) {
		const char32_t c = p_title[i];
		if (c == ' ') {
			slug += "-";
		} else if (c == '-' || c == '_' || c > 127 || is_ascii_alphanumeric_char(c)) {
			slug += String::chr(c).to_lower();
		}
	}
	return slug;
}

// The cells of a table row: the pipes outside of code spans, without the pipes at both ends.
static int _chk_count_cells(const char32_t *p_chars, int p_start, int p_end) {
	int start = p_start;
	int end = p_end;
	while (start < end && _chk_is_ws(p_chars[start])) {
		start++;
	}
	while (end > start && _chk_is_ws(p_chars[end - 1])) {
		end--;
	}
	if (start >= end) {
		return 0;
	}
	if (p_chars[start] == '|') {
		start++;
	}
	if (end > start && p_chars[end - 1] == '|' && (end - 1 == start || p_chars[end - 2] != '\\')) {
		end--;
	}
	int cells = 1;
	bool code = false;
	for (int i = start; i < end; i++) {
		if (p_chars[i] == '\\') {
			i++;
		} else if (p_chars[i] == '`') {
			code = !code;
		} else if (p_chars[i] == '|' && !code) {
			cells++;
		}
	}
	return cells;
}

// A delimiter row: cells of "-" with optional ":" at the ends, at least one pipe.
static bool _chk_is_delimiter_row(const char32_t *p_chars, int p_start, int p_end) {
	bool pipe = false;
	bool dash = false;
	for (int i = p_start; i < p_end; i++) {
		const char32_t c = p_chars[i];
		if (c == '|') {
			pipe = true;
		} else if (c == '-') {
			dash = true;
		} else if (c != ':' && !_chk_is_ws(c)) {
			return false;
		}
	}
	return pipe && dash;
}

static bool _chk_has_pipe(const char32_t *p_chars, int p_start, int p_end) {
	for (int i = p_start; i < p_end; i++) {
		if (p_chars[i] == '|') {
			return true;
		}
	}
	return false;
}

static bool _chk_is_external(const String &p_target) {
	// "http:", "https:", "mailto:", "data:" ...: a scheme of two or more letters before any "/".
	if (p_target.begins_with("//")) {
		return true;
	}
	int i = 0;
	while (i < p_target.length() && (is_ascii_alphanumeric_char(p_target[i]) || p_target[i] == '+' || p_target[i] == '-' || p_target[i] == '.')) {
		i++;
	}
	return i >= 2 && i < p_target.length() && p_target[i] == ':' && !p_target.begins_with("res:") && !p_target.begins_with("user:");
}

Ref<DataTableValidation> Markdown::validate(const Ref<DataTableValidationOptions> &p_options, const TypedArray<int> &p_disabled_kinds) const {
	_parse();
	Ref<DataTableValidation> result;
	result.instantiate();
	result->apply_options(p_options);

	bool disabled[DataTableValidation::ISSUE_KIND_MAX] = {};
	for (int i = 0; i < p_disabled_kinds.size(); i++) {
		const int kind = p_disabled_kinds[i];
		if (kind >= 0 && kind < DataTableValidation::ISSUE_KIND_MAX) {
			disabled[kind] = true;
		}
	}
	const auto add = [&](DataTableValidation::IssueKind p_kind, const String &p_message, int p_line) {
		if (!disabled[p_kind] && !result->is_full()) {
			result->add_issue(p_kind, p_message, StringName(), String(), DataTableValidation::POSITION_NONE, DataTableValidation::POSITION_NONE, p_line + 1);
		}
	};

	const char32_t *chars = text.ptr();
	const int count = _get_line_count();

	// Anchors: the slugs of the headings; repeated ones get "-1", "-2" like on GitHub.
	HashSet<String> slugs;
	{
		HashMap<String, int> used;
		for (const Section &section : sections) {
			String slug = _chk_make_slug(section.title);
			const int *seen = used.getptr(slug);
			const String base = slug;
			if (seen) {
				slug = base + "-" + itos(*seen);
				used[base] = *seen + 1;
			} else {
				used[base] = 1;
			}
			slugs.insert(slug);
		}
	}

	// The folder the relative links start from.
	String file = get_file_path();
	if (file.is_empty()) {
		file = get_path();
	}
	const String base_dir = file.get_base_dir();
	HashMap<String, bool> exists;
	HashSet<String> headings_seen; // "<parent>\n<title>"
	size_t next_section = 0;
	int previous_level = 0;
	size_t next_fence = 0;
	int table_columns = -1;
	int skip_line = -1;

	for (int line = front_matter_lines; line < count && !result->is_full(); line++) {
		const int start = line_starts[line];
		const int end = _line_content_end(line);

		if (next_fence < unclosed_fences.size() && unclosed_fences[next_fence] == line) {
			add(DataTableValidation::ISSUE_KIND_CODE_FENCE_UNCLOSED, "The code fence is never closed.", line);
			next_fence++;
		}
		if (line_flags[line] & LINE_CODE) {
			table_columns = -1;
			continue; // The content of code is literal.
		}

		// Trailing spaces: two spaces after text are a hard line break.
		int trailing = 0;
		while (end - trailing > start && _chk_is_ws(chars[end - trailing - 1])) {
			trailing++;
		}
		if (trailing > 0) {
			const bool blank = end - trailing == start;
			const bool hard_break = trailing == 2 && chars[end - 1] == ' ' && chars[end - 2] == ' ';
			if (blank || !hard_break) {
				add(DataTableValidation::ISSUE_KIND_TRAILING_SPACES, blank ? "The line has only spaces." : "The line ends with spaces.", line);
			}
		}

		if (next_section < sections.size() && sections[next_section].line_start == line) {
			const Section &section = sections[next_section];
			if (previous_level > 0 && section.level > previous_level + 1) {
				add(DataTableValidation::ISSUE_KIND_HEADING_LEVEL_SKIPPED, vformat("The heading \"%s\" is level %d after level %d.", section.title, section.level, previous_level), line);
			}
			const String key = itos(section.parent) + "\n" + section.title;
			if (headings_seen.has(key)) {
				add(DataTableValidation::ISSUE_KIND_HEADING_DUPLICATE, vformat("The heading \"%s\" is used twice under the same parent.", section.title), line);
			}
			headings_seen.insert(key);
			previous_level = section.level;
			next_section++;
			table_columns = -1;
		}

		// Tables: a row with pipes and a delimiter row below it start a table; its rows have as many cells as the header.
		if (line == skip_line) {
			continue;
		}
		if (table_columns >= 0) {
			if (start == end || !_chk_has_pipe(chars, start, end)) {
				table_columns = -1;
			} else {
				const int cells = _chk_count_cells(chars, start, end);
				if (cells != table_columns) {
					add(DataTableValidation::ISSUE_KIND_TABLE_COLUMN_COUNT, vformat("The table row has %d cells, the header has %d.", cells, table_columns), line);
				}
			}
		} else if (line + 1 < count && !(line_flags[line + 1] & LINE_CODE) && _chk_has_pipe(chars, start, end) && _chk_is_delimiter_row(chars, line_starts[line + 1], _line_content_end(line + 1))) {
			table_columns = _chk_count_cells(chars, start, end);
			const int delimiter_cells = _chk_count_cells(chars, line_starts[line + 1], _line_content_end(line + 1));
			if (delimiter_cells != table_columns) {
				add(DataTableValidation::ISSUE_KIND_TABLE_COLUMN_COUNT, vformat("The delimiter row has %d cells, the header has %d.", delimiter_cells, table_columns), line + 1);
			}
			skip_line = line + 1;
		}

		// Links and images `[text](target)` outside of code spans.
		if (disabled[DataTableValidation::ISSUE_KIND_LINK_BROKEN] && disabled[DataTableValidation::ISSUE_KIND_IMAGE_BROKEN]) {
			continue;
		}
		for (int i = start; i < end; i++) {
			const char32_t c = chars[i];
			if (c == '\\') {
				i++;
				continue;
			}
			if (c == '`') {
				int run = 0;
				while (i + run < end && chars[i + run] == '`') {
					run++;
				}
				int j = i + run;
				bool closed = false;
				while (j < end) {
					int other = 0;
					while (j + other < end && chars[j + other] == '`') {
						other++;
					}
					if (other == run) {
						closed = true;
						j += other;
						break;
					}
					j += other > 0 ? other : 1;
				}
				i = closed ? j - 1 : i + run - 1;
				continue;
			}
			if (c != '[') {
				continue;
			}
			// The matching "]" must be followed by "(".
			int depth = 0;
			int close = -1;
			for (int j = i; j < end; j++) {
				if (chars[j] == '\\') {
					j++;
				} else if (chars[j] == '[') {
					depth++;
				} else if (chars[j] == ']' && --depth == 0) {
					close = j;
					break;
				}
			}
			if (close < 0 || close + 1 >= end || chars[close + 1] != '(') {
				continue;
			}
			int paren = 0;
			int target_end = -1;
			for (int j = close + 1; j < end; j++) {
				if (chars[j] == '\\') {
					j++;
				} else if (chars[j] == '(') {
					paren++;
				} else if (chars[j] == ')' && --paren == 0) {
					target_end = j;
					break;
				}
			}
			if (target_end < 0) {
				continue;
			}
			const bool image = i > start && chars[i - 1] == '!';
			String target = text.substr(close + 2, target_end - close - 2).strip_edges();
			if (target.begins_with("<")) {
				const int gt = target.find_char('>');
				target = gt > 0 ? target.substr(1, gt - 1) : target.substr(1);
			} else {
				const int space = target.find_char(' ');
				if (space > 0) {
					target = target.substr(0, space); // The rest is the title.
				}
			}
			if (target.is_empty() || _chk_is_external(target)) {
				continue;
			}
			if (target.begins_with("#")) {
				const String anchor = target.substr(1).uri_decode().to_lower();
				if (!image && !anchor.is_empty() && !slugs.has(anchor)) {
					add(DataTableValidation::ISSUE_KIND_LINK_BROKEN, vformat("No heading \"%s\" in this file.", target), line);
				}
				continue;
			}
			String link_path = target;
			const int cut = link_path.find_char('#');
			if (cut >= 0) {
				link_path = link_path.substr(0, cut);
			}
			const int query = link_path.find_char('?');
			if (query >= 0) {
				link_path = link_path.substr(0, query);
			}
			link_path = link_path.uri_decode();
			if (link_path.is_empty() || link_path.begins_with("/") || (base_dir.is_empty() && !link_path.is_absolute_path())) {
				continue; // Nothing to check against.
			}
			const String full = link_path.is_absolute_path() ? link_path : base_dir.path_join(link_path).simplify_path();
			bool *known = exists.getptr(full);
			bool found = false;
			if (known) {
				found = *known;
			} else {
				// Exports keep imported files (images) only as `.import` remaps: the resource loader still finds them.
				found = FileAccess::exists(full) || DirAccess::exists(full) || ResourceLoader::exists(full);
				exists[full] = found;
			}
			if (!found) {
				add(image ? DataTableValidation::ISSUE_KIND_IMAGE_BROKEN : DataTableValidation::ISSUE_KIND_LINK_BROKEN, vformat("%s \"%s\" does not exist.", image ? "The image" : "The file", target), line);
			}
		}
	}
	return result;
}
