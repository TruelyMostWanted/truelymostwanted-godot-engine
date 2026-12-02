/**************************************************************************/
/*  markdown_bbcode.cpp                                                   */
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

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/string/ustring.h"

static bool _bb_is_ws(char32_t p_char) {
	return p_char == ' ' || p_char == '\t';
}

static String _bb_escape_char(char32_t p_char) {
	if (p_char == '[') {
		return "[lb]";
	}
	if (p_char == ']') {
		return "[rb]";
	}
	return String::chr(p_char);
}

// A code span or block: brackets are escaped, and the "-" of a run of them are joined so that a line wrap or the font's
// kerning does not split an option like "--editor" into "- -editor".
static String _bb_escape_code(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		if (p_text[i] == '-' && i > 0 && p_text[i - 1] == '-') {
			out += String::chr(0x2060); // WORD JOINER: no width, no break.
		}
		out += _bb_escape_char(p_text[i]);
	}
	return out;
}

static String _bb_escape(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		out += _bb_escape_char(p_text[i]); // Not two replace() calls: the second would hit the "]" of "[lb]".
	}
	return out;
}

// Closing run of exactly p_run characters p_char at or after p_from; -1 if there is none.
static int _bb_find_closing(const String &p_text, int p_from, char32_t p_char, int p_run) {
	const int length = p_text.length();
	int i = p_from;
	while (i < length) {
		if (p_text[i] == '\\') {
			i += 2;
			continue;
		}
		if (p_text[i] == p_char) {
			int run = 0;
			while (i + run < length && p_text[i + run] == p_char) {
				run++;
			}
			if (run == p_run && i > p_from && !_bb_is_ws(p_text[i - 1])) {
				if (p_char != '_' || i + run >= length || !is_ascii_alphanumeric_char(p_text[i + run])) {
					return i;
				}
			}
			i += run;
			continue;
		}
		i++;
	}
	return -1;
}

// The `[text](target)` at p_open (the "["): the positions of its parts; false if it is no link.
static bool _bb_parse_link(const String &p_text, int p_open, int &r_close, int &r_target_end) {
	const int length = p_text.length();
	int depth = 0;
	r_close = -1;
	for (int j = p_open; j < length; j++) {
		if (p_text[j] == '\\') {
			j++;
		} else if (p_text[j] == '[') {
			depth++;
		} else if (p_text[j] == ']' && --depth == 0) {
			r_close = j;
			break;
		}
	}
	if (r_close < 0 || r_close + 1 >= length || p_text[r_close + 1] != '(') {
		return false;
	}
	int paren = 0;
	for (int j = r_close + 1; j < length; j++) {
		if (p_text[j] == '\\') {
			j++;
		} else if (p_text[j] == '(') {
			paren++;
		} else if (p_text[j] == ')' && --paren == 0) {
			r_target_end = j;
			return true;
		}
	}
	return false;
}

static String _bb_target(const String &p_raw) {
	String target = p_raw.strip_edges();
	if (target.begins_with("<")) {
		const int gt = target.find_char('>');
		target = gt > 0 ? target.substr(1, gt - 1) : target.substr(1);
	} else {
		const int space = target.find_char(' ');
		if (space > 0) {
			target = target.substr(0, space);
		}
	}
	return target.replace("[", "%5B").replace("]", "%5D");
}

// Inline Markdown to BBCode: emphasis, code spans, links, images, strike-through; raw HTML and footnote marks are dropped.
static String _bb_inline(const String &p_text, const String &p_base_dir) {
	String out;
	const int length = p_text.length();
	int i = 0;
	while (i < length) {
		const char32_t c = p_text[i];
		if (c == '\\' && i + 1 < length && is_punct(p_text[i + 1])) {
			out += _bb_escape_char(p_text[i + 1]);
			i += 2;
			continue;
		}
		if (c == '`') {
			int run = 0;
			while (i + run < length && p_text[i + run] == '`') {
				run++;
			}
			int j = i + run;
			int close = -1;
			while (j < length) {
				int other = 0;
				while (j + other < length && p_text[j + other] == '`') {
					other++;
				}
				if (other == run) {
					close = j;
					break;
				}
				j += other > 0 ? other : 1;
			}
			if (close > 0) {
				String code = p_text.substr(i + run, close - i - run);
				if (code.length() > 2 && code.begins_with(" ") && code.ends_with(" ")) {
					code = code.substr(1, code.length() - 2);
				}
				out += "[code]" + _bb_escape_code(code) + "[/code]";
				i = close + run;
			} else {
				out += String("`").repeat(run);
				i += run;
			}
			continue;
		}
		if (c == '!' && i + 1 < length && p_text[i + 1] == '[') {
			int close = 0;
			int target_end = 0;
			if (_bb_parse_link(p_text, i + 1, close, target_end)) {
				// RichTextLabel loads only project paths: relative ones resolve against the file, web images become links.
				const String target = _bb_target(p_text.substr(close + 2, target_end - close - 2));
				if (target.contains("://") && !target.begins_with("res://") && !target.begins_with("user://")) {
					out += "[url=" + target + "]" + _bb_escape(p_text.substr(i + 2, close - i - 2)) + "[/url]";
				} else {
					// A missing file (or none to resolve against) would be an error in the RichTextLabel: the alt text instead.
					const String image = target.is_absolute_path() ? target : (p_base_dir.is_empty() ? String() : p_base_dir.path_join(target).simplify_path());
					if (!image.is_empty() && (ResourceLoader::exists(image) || (!image.begins_with("res://") && FileAccess::exists(image)))) {
						out += "[img]" + image + "[/img]";
					} else {
						out += _bb_escape(p_text.substr(i + 2, close - i - 2));
					}
				}
				i = target_end + 1;
				continue;
			}
		}
		if (c == '[') {
			if (i + 1 < length && p_text[i + 1] == '^') {
				const int end = p_text.find_char(']', i);
				if (end > 0) {
					i = end + 1; // A footnote mark.
					continue;
				}
			}
			int close = 0;
			int target_end = 0;
			if (_bb_parse_link(p_text, i, close, target_end)) {
				out += "[url=" + _bb_target(p_text.substr(close + 2, target_end - close - 2)) + "]" + _bb_inline(p_text.substr(i + 1, close - i - 1), p_base_dir) + "[/url]";
				i = target_end + 1;
				continue;
			}
		}
		if (c == '<' && i + 1 < length) {
			const int end = p_text.find_char('>', i);
			if (end > 0) {
				const String inner = p_text.substr(i + 1, end - i - 1);
				if (inner.begins_with("http://") || inner.begins_with("https://") || inner.begins_with("mailto:")) {
					out += "[url]" + _bb_escape(inner) + "[/url]";
					i = end + 1;
					continue;
				}
				if (is_ascii_alphabet_char(p_text[i + 1]) || p_text[i + 1] == '/' || p_text[i + 1] == '!') {
					i = end + 1; // Raw HTML is dropped.
					continue;
				}
			}
		}
		if (c == '~' && i + 1 < length && p_text[i + 1] == '~') {
			const int close = _bb_find_closing(p_text, i + 2, '~', 2);
			if (close > 0) {
				out += "[s]" + _bb_inline(p_text.substr(i + 2, close - i - 2), p_base_dir) + "[/s]";
				i = close + 2;
				continue;
			}
		}
		if ((c == '*' || c == '_') && !(c == '_' && i > 0 && is_ascii_alphanumeric_char(p_text[i - 1]))) {
			int run = 0;
			while (i + run < length && p_text[i + run] == c) {
				run++;
			}
			if (run <= 3 && i + run < length && !_bb_is_ws(p_text[i + run])) {
				const int close = _bb_find_closing(p_text, i + run, c, run);
				if (close > 0) {
					const String inner = _bb_inline(p_text.substr(i + run, close - i - run), p_base_dir);
					if (run == 1) {
						out += "[i]" + inner + "[/i]";
					} else if (run == 2) {
						out += "[b]" + inner + "[/b]";
					} else {
						out += "[b][i]" + inner + "[/i][/b]";
					}
					i = close + run;
					continue;
				}
			}
			out += String::chr(c).repeat(run);
			i += run;
			continue;
		}
		out += _bb_escape_char(c);
		i++;
	}
	return out;
}

static bool _bb_is_rule(const String &p_line) {
	char32_t kind = 0;
	int count = 0;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (_bb_is_ws(c)) {
			continue;
		}
		if (c != '-' && c != '*' && c != '_') {
			return false;
		}
		if (kind != 0 && c != kind) {
			return false;
		}
		kind = c;
		count++;
	}
	return count >= 3;
}

// A list line: the indent, whether it is numbered and the text after the marker; false if it is no list item.
static bool _bb_list_item(const String &p_line, int &r_indent, bool &r_ordered, String &r_text) {
	int i = 0;
	int indent = 0;
	while (i < p_line.length() && _bb_is_ws(p_line[i])) {
		indent += p_line[i] == '\t' ? 4 : 1;
		i++;
	}
	if (i >= p_line.length()) {
		return false;
	}
	const char32_t c = p_line[i];
	int after = -1;
	bool ordered = false;
	if ((c == '-' || c == '*' || c == '+') && i + 1 < p_line.length() && _bb_is_ws(p_line[i + 1])) {
		after = i + 2;
	} else if (is_digit(c)) {
		int j = i;
		while (j < p_line.length() && is_digit(p_line[j])) {
			j++;
		}
		if (j - i <= 9 && j + 1 < p_line.length() && (p_line[j] == '.' || p_line[j] == ')') && _bb_is_ws(p_line[j + 1])) {
			after = j + 2;
			ordered = true;
		}
	}
	if (after < 0) {
		return false;
	}
	r_indent = indent;
	r_ordered = ordered;
	r_text = p_line.substr(after).strip_edges();
	return true;
}

static Vector<String> _bb_split_cells(const String &p_line) {
	String line = p_line.strip_edges();
	if (line.begins_with("|")) {
		line = line.substr(1);
	}
	if (line.ends_with("|") && !line.ends_with("\\|")) {
		line = line.substr(0, line.length() - 1);
	}
	Vector<String> cells;
	String cell;
	bool code = false;
	for (int i = 0; i < line.length(); i++) {
		const char32_t c = line[i];
		if (c == '\\' && i + 1 < line.length() && line[i + 1] == '|') {
			cell += "|";
			i++;
		} else if (c == '`') {
			code = !code;
			cell += c;
		} else if (c == '|' && !code) {
			cells.push_back(cell.strip_edges());
			cell = String();
		} else {
			cell += c;
		}
	}
	cells.push_back(cell.strip_edges());
	return cells;
}

static bool _bb_is_delimiter(const String &p_line) {
	bool pipe = false;
	bool dash = false;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (c == '|') {
			pipe = true;
		} else if (c == '-') {
			dash = true;
		} else if (c != ':' && !_bb_is_ws(c)) {
			return false;
		}
	}
	return pipe && dash;
}

String Markdown::to_bbcode(int p_base_font_size) const {
	_parse();
	const int base_size = MAX(p_base_font_size, 1);
	static const float scales[MAX_LEVEL] = { 2.0f, 1.6f, 1.3f, 1.15f, 1.0f, 0.9f };

	const int count = _get_line_count();
	const auto line_at = [&](int p_line) {
		const int start = line_starts[p_line];
		return text.substr(start, _line_content_end(p_line) - start);
	};

	const String base_dir = (get_file_path().is_empty() ? get_path() : get_file_path()).get_base_dir();
	String out;
	size_t next_section = 0;
	int line = front_matter_lines;
	while (line < count) {
		const String raw = line_at(line);
		const String trimmed = raw.strip_edges();
		if (trimmed.is_empty()) {
			line++;
			continue;
		}
		if (line_flags[line] & LINE_CODE) {
			// A fenced block runs to its closing fence (or the end of the file).
			String code;
			const char32_t fence_char = trimmed[0];
			int next = line + 1;
			bool first = true;
			while (next < count && (line_flags[next] & LINE_CODE) && !(line_flags[next] & LINE_FENCE_OPEN)) {
				const String content = line_at(next);
				const String stripped = content.strip_edges();
				const bool closing = stripped.length() >= 3 && stripped.replace(String::chr(fence_char), "").is_empty();
				if (closing) {
					next++;
					break;
				}
				code += (first ? "" : "\n") + content;
				first = false;
				next++;
			}
			out += "[code]" + _bb_escape_code(code) + "[/code]\n\n";
			line = next;
			continue;
		}
		// A heading line taken by a block above (a table without a blank line) must not stall the later headings.
		while (next_section < sections.size() && sections[next_section].line_start < line) {
			next_section++;
		}
		if (next_section < sections.size() && sections[next_section].line_start == line) {
			const Section &section = sections[next_section++];
			out += vformat("[font_size=%d][b]%s[/b][/font_size]\n", int(base_size * scales[section.level - 1] + 0.5f), _bb_inline(section.title, base_dir));
			line++;
			continue;
		}
		if (_bb_is_rule(trimmed)) {
			out += "[hr]\n";
			line++;
			continue;
		}
		if (trimmed.begins_with(">")) {
			String quote;
			while (line < count && line_at(line).strip_edges().begins_with(">")) {
				String content = line_at(line).strip_edges().substr(1);
				if (content.begins_with(" ")) {
					content = content.substr(1);
				}
				quote += (quote.is_empty() ? "" : " ") + content.strip_edges();
				line++;
			}
			out += "[indent][color=#9aa0a6]" + _bb_inline(quote, base_dir) + "[/color][/indent]\n\n";
			continue;
		}
		if (trimmed.contains_char('|') && line + 1 < count && _bb_is_delimiter(line_at(line + 1))) {
			const Vector<String> header = _bb_split_cells(raw);
			const int columns = header.size();
			String table = vformat("[table=%d]", columns);
			for (const String &cell : header) {
				table += "[cell][b]" + _bb_inline(cell, base_dir) + "[/b][/cell]";
			}
			line += 2;
			while (line < count && !line_at(line).strip_edges().is_empty() && line_at(line).contains_char('|') && !(line_flags[line] & LINE_CODE)) {
				const Vector<String> cells = _bb_split_cells(line_at(line));
				for (int i = 0; i < columns; i++) {
					table += "[cell]" + (i < cells.size() ? _bb_inline(cells[i], base_dir) : String()) + "[/cell]";
				}
				line++;
			}
			out += table + "[/table]\n\n";
			continue;
		}
		int indent = 0;
		bool ordered = false;
		String item_text;
		if (_bb_list_item(raw, indent, ordered, item_text)) {
			// One list with its nested lists: a stack of the open [ul]/[ol] tags by indent.
			struct Open {
				int indent;
				bool ordered;
				bool has_item;
			};
			LocalVector<Open> stack;
			String list;
			while (line < count) {
				const String current = line_at(line);
				if (current.strip_edges().is_empty()) {
					// A blank line goes on only if the next line is an item.
					int ignored_indent = 0;
					bool ignored_ordered = false;
					String ignored_text;
					if (line + 1 < count && _bb_list_item(line_at(line + 1), ignored_indent, ignored_ordered, ignored_text)) {
						line++;
						continue;
					}
					break;
				}
				if (!_bb_list_item(current, indent, ordered, item_text)) {
					if (!stack.is_empty() && _bb_is_ws(current[0]) && !(next_section < sections.size() && sections[next_section].line_start == line)) {
						list += " " + _bb_inline(current.strip_edges(), base_dir); // A continuation of the item.
						line++;
						continue;
					}
					break;
				}
				while (!stack.is_empty() && indent < stack[stack.size() - 1].indent) {
					list += String(stack[stack.size() - 1].ordered ? "[/ol]" : "[/ul]");
					stack.resize(stack.size() - 1);
				}
				if (!stack.is_empty() && indent == stack[stack.size() - 1].indent && ordered != stack[stack.size() - 1].ordered) {
					list += String(stack[stack.size() - 1].ordered ? "[/ol]" : "[/ul]") + "\n"; // Another kind of list at the same level.
					stack.resize(stack.size() - 1);
				}
				if (stack.is_empty() || indent > stack[stack.size() - 1].indent) {
					list += ordered ? "[ol type=1]" : "[ul]";
					stack.push_back({ indent, ordered, false });
				} else if (stack[stack.size() - 1].has_item) {
					list += "\n";
				}
				stack[stack.size() - 1].has_item = true;
				list += _bb_inline(item_text, base_dir);
				line++;
			}
			while (!stack.is_empty()) {
				list += String(stack[stack.size() - 1].ordered ? "[/ol]" : "[/ul]");
				stack.resize(stack.size() - 1);
			}
			out += list + "\n";
			continue;
		}
		// A paragraph runs to the next blank line or block start; a line break is a space, two spaces or "\" at its end a break.
		String paragraph;
		while (line < count) {
			const String current = line_at(line);
			const String current_trimmed = current.strip_edges();
			int ignored_indent = 0;
			bool ignored_ordered = false;
			String ignored_text;
			if (current_trimmed.is_empty() || (line_flags[line] & LINE_CODE) || (next_section < sections.size() && sections[next_section].line_start == line) || current_trimmed.begins_with(">") || _bb_is_rule(current_trimmed) || _bb_list_item(current, ignored_indent, ignored_ordered, ignored_text)) {
				break;
			}
			const bool hard = current.ends_with("  ") || current.ends_with("\\");
			String content = current_trimmed;
			if (content.ends_with("\\")) {
				content = content.substr(0, content.length() - 1);
			}
			paragraph += (paragraph.is_empty() ? "" : (paragraph.ends_with("\n") ? "" : " ")) + content;
			if (hard) {
				paragraph += "\n";
			}
			line++;
		}
		out += _bb_inline(paragraph.strip_edges(false, true), base_dir) + "\n\n";
	}
	return out.strip_edges(false, true);
}
