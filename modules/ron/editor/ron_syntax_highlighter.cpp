/**************************************************************************/
/*  ron_syntax_highlighter.cpp                                            */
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

#include "ron_syntax_highlighter.h"

#include "core/object/class_db.h"
#include "core/string/char_utils.h"
#include "editor/editor_node.h"
#include "editor/script/script_editor_plugin.h"

// The state at the end of a line: in a text, in a raw text `r#"..."#` with this many `#`, or in comments of this depth.
static constexpr int RON_STATE_TEXT = 1;

static int _ron_raw_state(int p_hashes) {
	return p_hashes * 2 + 3;
}

static int _ron_comment_state(int p_depth) {
	return p_depth * 2;
}

int RONSyntaxHighlighter::_highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const {
	const int length = p_line.length();
	int state = p_state;
	int i = 0;
	_set_color(r_colors, 0, state == 0 ? colors.text : (state % 2 == 0 ? colors.comment : colors.string));
	while (i < length) {
		if (state == RON_STATE_TEXT) {
			while (i < length && p_line[i] != '"') {
				i += p_line[i] == '\\' ? 2 : 1;
			}
			if (i >= length) {
				return state;
			}
			i++;
		} else if (state % 2 == 1) {
			const String end = "\"" + String("#").repeat((state - 3) / 2);
			i = p_line.find(end, i);
			if (i < 0) {
				return state;
			}
			i += end.length();
		} else if (state > 0) {
			while (i < length && state > 0) {
				const int step = _has_at(p_line, i, "/*") ? 1 : (_has_at(p_line, i, "*/") ? -1 : 0);
				state += _ron_comment_state(step);
				i += step == 0 ? 1 : 2;
			}
			if (state > 0) {
				return state;
			}
		} else {
			const char32_t c = p_line[i];
			if (_has_at(p_line, i, "//")) {
				_set_color(r_colors, i, colors.comment);
				return 0;
			}
			if (_has_at(p_line, i, "/*")) {
				_set_color(r_colors, i, colors.comment);
				state = _ron_comment_state(1);
				i += 2;
				continue;
			}
			if (c == '"') {
				_set_color(r_colors, i, colors.string);
				state = RON_STATE_TEXT;
				i++;
				continue;
			}
			int end = i + 1;
			if (_has_at(p_line, i, "#![")) {
				const int close = p_line.find_char(']', i);
				end = close < 0 ? length : close + 1;
				_set_color(r_colors, i, colors.keyword);
			} else if (c == '\'') {
				end = p_line.find_char('\'', i + (i + 1 < length && p_line[i + 1] == '\\' ? 3 : 2));
				end = end < 0 ? length : end + 1;
				_set_color(r_colors, i, colors.string);
			} else if (is_digit(c) || (c == '.' && end < length && is_digit(p_line[end]))) {
				const bool hex = c == '0' && end < length && (p_line[end] == 'x' || p_line[end] == 'X');
				while (end < length) {
					const char32_t next = p_line[end];
					const char32_t before = p_line[end - 1];
					const bool is_sign = (next == '+' || next == '-') && !hex && (before == 'e' || before == 'E');
					const bool is_point = next == '.' && !_has_at(p_line, end, ".."); // `3..5` are two numbers.
					if (!is_sign && !is_point && !is_ascii_alphanumeric_char(next) && next != '_') {
						break;
					}
					end++;
				}
				_set_color(r_colors, i, colors.number);
			} else if (is_unicode_identifier_start(c)) {
				while (end < length && is_unicode_identifier_continue(p_line[end])) {
					end++;
				}
				String word = p_line.substr(i, end - i);
				if (word == "r" || word == "b" || word == "br" || word == "rb") {
					int quote = end;
					while (quote < length && p_line[quote] == '#' && word != "b") {
						quote++;
					}
					if (quote < length && p_line[quote] == '"') {
						_set_color(r_colors, i, colors.string);
						state = word == "b" ? RON_STATE_TEXT : _ron_raw_state(quote - end);
						i = quote + 1;
						continue;
					}
					if (word == "b" && end < length && p_line[end] == '\'') {
						_set_color(r_colors, i, colors.string);
						i = end; // `b'x'`, goes on as a character.
						continue;
					}
					if (word == "r" && quote == end + 1) { // `r#type`, a name that is a word of Rust.
						end = quote;
						while (end < length && is_unicode_identifier_continue(p_line[end])) {
							end++;
						}
						word = String();
					}
				}
				int behind = end;
				while (behind < length && is_whitespace(p_line[behind])) {
					behind++;
				}
				const bool is_field = behind < length && p_line[behind] == ':';
				const bool is_constant = word == "true" || word == "false" || word == "None" || word == "Some" || word == "inf" || word == "NaN";
				_set_color(r_colors, i, is_field ? colors.member : (is_constant ? colors.keyword : colors.base_type));
			} else {
				_set_color(r_colors, i, is_whitespace(c) ? colors.text : colors.symbol);
			}
			i = end;
			if (i < length) {
				_set_color(r_colors, i, colors.text);
			}
			continue;
		}
		// Behind the end of a text or a comment.
		state = 0;
		if (i < length) {
			_set_color(r_colors, i, colors.text);
		}
	}
	return state;
}

Ref<EditorSyntaxHighlighter> EditorRONSyntaxHighlighter::_create() const {
	Ref<EditorRONSyntaxHighlighter> syntax_highlighter;
	syntax_highlighter.instantiate();
	return syntax_highlighter;
}

static Ref<DataSyntaxHighlighter> _create_ron_highlighter() {
	Ref<RONSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	return highlighter;
}

static void _ron_add_to_script_editor() {
	Ref<EditorRONSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
}

void EditorRONSyntaxHighlighter::register_highlighters() {
	GDREGISTER_INTERNAL_CLASS(RONSyntaxHighlighter);
	DataSyntaxHighlighter::register_factory(DataTable::FORMAT_RON, &_create_ron_highlighter);
	EditorNode::add_init_callback(&_ron_add_to_script_editor);
}

void EditorRONSyntaxHighlighter::unregister_highlighters() {
	DataSyntaxHighlighter::unregister_factory(DataTable::FORMAT_RON);
}
