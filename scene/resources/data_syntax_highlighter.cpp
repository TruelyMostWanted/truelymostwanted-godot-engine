/**************************************************************************/
/*  data_syntax_highlighter.cpp                                           */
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

#include "data_syntax_highlighter.h"

#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/string/char_utils.h"
#include "scene/gui/text_edit.h"

Ref<DataSyntaxHighlighter> DataSyntaxHighlighter::create(DataTable::Format p_format) {
	switch (p_format) {
		case DataTable::FORMAT_JSON: {
			Ref<JSONSyntaxHighlighter> highlighter;
			highlighter.instantiate();
			return highlighter;
		}
		case DataTable::FORMAT_CSV: {
			Ref<CSVSyntaxHighlighter> highlighter;
			highlighter.instantiate();
			return highlighter;
		}
		case DataTable::FORMAT_INI: {
			Ref<INISyntaxHighlighter> highlighter;
			highlighter.instantiate();
			return highlighter;
		}
		case DataTable::FORMAT_XML: {
			Ref<XMLSyntaxHighlighter> highlighter;
			highlighter.instantiate();
			return highlighter;
		}
		default: {
			ERR_FAIL_INDEX_V(p_format, DataTable::FORMAT_MAX, Ref<DataSyntaxHighlighter>());
			return factories[p_format] ? factories[p_format]() : Ref<DataSyntaxHighlighter>();
		}
	}
}

void DataSyntaxHighlighter::register_factory(DataTable::Format p_format, Factory p_factory) {
	ERR_FAIL_INDEX(p_format, DataTable::FORMAT_MAX);
	factories[p_format] = p_factory;
}

void DataSyntaxHighlighter::unregister_factory(DataTable::Format p_format) {
	ERR_FAIL_INDEX(p_format, DataTable::FORMAT_MAX);
	factories[p_format] = nullptr;
}

////

DataCodeSyntaxHighlighter::DataCodeSyntaxHighlighter() {
	highlighter.instantiate();
}

void DataCodeSyntaxHighlighter::_update_cache() {
	highlighter->set_text_edit(text_edit);
	highlighter->clear_keyword_colors();
	highlighter->clear_member_keyword_colors();
	highlighter->clear_color_regions();

	highlighter->set_symbol_color(colors.symbol);
	highlighter->set_number_color(colors.number);
	highlighter->set_function_color(_get_function_color());
	highlighter->set_member_variable_color(_get_member_color());
	_setup(highlighter.ptr());
}

void DataCodeSyntaxHighlighter::_clear_highlighting_cache() {
	highlighter->clear_highlighting_cache();
}

Dictionary DataCodeSyntaxHighlighter::_get_line_syntax_highlighting_impl(int p_line) {
	const Dictionary line_colors = highlighter->get_line_syntax_highlighting(p_line);
	int start = 0;
	bool section = false;
	const int end = _find_key(text_edit->get_line(p_line), start, section);
	if (end <= start) {
		return line_colors;
	}
	// Rebuilt in column order: the colors before the key, the key, then the color in effect at its end.
	Dictionary result;
	Variant after;
	for (const Variant *key = line_colors.next(nullptr); key; key = line_colors.next(key)) {
		const int column = *key;
		if (column <= end) {
			after = line_colors[*key];
		}
		if (column < start) {
			result[*key] = line_colors[*key];
		}
	}
	Dictionary key_entry;
	key_entry["color"] = section ? _get_section_color() : _get_key_color();
	result[start] = key_entry;
	if (after.get_type() == Variant::NIL) {
		Dictionary text_entry;
		text_entry["color"] = colors.text;
		after = text_entry;
	}
	result[end] = after;
	for (const Variant *key = line_colors.next(nullptr); key; key = line_colors.next(key)) {
		if (int(*key) > end) {
			result[*key] = line_colors[*key];
		}
	}
	return result;
}

////

void JSONSyntaxHighlighter::_setup(CodeHighlighter *p_highlighter) {
	p_highlighter->add_color_region("\"", "\"", colors.string);
}

////

void INISyntaxHighlighter::_setup(CodeHighlighter *p_highlighter) {
	p_highlighter->add_color_region("\"", "\"", colors.string);

	// FIXME: Sections in ConfigFile must be at the beginning of a line. Otherwise, it can be an array within a line.
	p_highlighter->add_color_region("[", "]", colors.function);

	for (const char *keyword : { "true", "false", "null", "ExtResource", "SubResource" }) {
		p_highlighter->add_keyword_color(keyword, colors.keyword);
	}
	p_highlighter->add_color_region(";", "", colors.comment);
}

////

void DataLineStateSyntaxHighlighter::_lines_edited_from(int p_from_line, int p_to_line) {
	const int keep = MAX(0, MIN(p_from_line, p_to_line));
	if (keep < (int)line_end_states.size()) {
		line_end_states.resize(keep);
	}
}

void DataLineStateSyntaxHighlighter::_set_color(Dictionary &r_colors, int p_column, const Color &p_color) {
	Dictionary entry;
	entry["color"] = p_color;
	r_colors[p_column] = entry;
}

bool DataLineStateSyntaxHighlighter::_has_at(const String &p_line, int p_column, const char *p_text) {
	int i = 0;
	for (; p_text[i]; i++) {
		if (p_column + i >= p_line.length() || p_line[p_column + i] != char32_t(p_text[i])) {
			return false;
		}
	}
	return true;
}

void DataLineStateSyntaxHighlighter::_update_cache() {
	line_end_states.clear();
	const Callable edited = callable_mp(this, &DataLineStateSyntaxHighlighter::_lines_edited_from);
	// The highlighter follows one TextEdit: leave the previous one.
	TextEdit *previous = ObjectDB::get_instance<TextEdit>(connected_text_edit);
	if (previous && previous != text_edit && previous->is_connected("lines_edited_from", edited)) {
		previous->disconnect("lines_edited_from", edited);
	}
	connected_text_edit = text_edit ? text_edit->get_instance_id() : ObjectID();
	if (text_edit && !text_edit->is_connected("lines_edited_from", edited)) {
		text_edit->connect("lines_edited_from", edited);
	}
}

Dictionary DataLineStateSyntaxHighlighter::_get_line_syntax_highlighting_impl(int p_line) {
	while ((int)line_end_states.size() < p_line) {
		const int line = line_end_states.size();
		Dictionary unused;
		line_end_states.push_back(_highlight_line(text_edit->get_line(line), line > 0 ? line_end_states[line - 1] : 0, unused));
	}
	Dictionary line_colors;
	const int end_state = _highlight_line(text_edit->get_line(p_line), p_line > 0 ? line_end_states[p_line - 1] : 0, line_colors);
	if ((int)line_end_states.size() == p_line) {
		line_end_states.push_back(end_state);
	}
	return line_colors;
}

////

int CSVSyntaxHighlighter::_highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const {
	// Columns cycle through the colors, so the column of a cell is visible at a glance.
	const Color column_colors[COLUMN_COLOR_COUNT] = { colors.text, colors.keyword, colors.function, colors.member, colors.number, colors.base_type };
	// State: column index * 2 + 1 inside a quoted cell that continues on the next line; a line outside
	// quotes starts a new record.
	bool in_quotes = p_state & 1;
	int column = in_quotes ? p_state >> 1 : 0;
	_set_color(r_colors, 0, column_colors[column % COLUMN_COLOR_COUNT]);
	const char32_t *chars = p_line.ptr();
	for (int i = 0; i < p_line.length(); i++) {
		if (chars[i] == '"') {
			in_quotes = !in_quotes; // An escaped quote ("") toggles twice.
		} else if (chars[i] == delimiter && !in_quotes) {
			column++;
			_set_color(r_colors, i, colors.symbol);
			_set_color(r_colors, i + 1, column_colors[column % COLUMN_COLOR_COUNT]);
		}
	}
	return in_quotes ? column * 2 + 1 : 0;
}

////

static bool _xml_is_name_char(char32_t p_char) {
	return is_unicode_identifier_continue(p_char) || p_char == ':' || p_char == '-' || p_char == '.';
}

int XMLSyntaxHighlighter::_highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const {
	const Color text_color = colors.text;
	const Color symbol_color = colors.symbol;
	const Color tag_color = colors.function;
	const Color attribute_color = colors.member;
	const Color string_color = colors.string;
	const Color comment_color = colors.comment;
	const Color keyword_color = colors.keyword;
	int state = p_state;
	const Color state_colors[] = { text_color, text_color, string_color, string_color, comment_color, string_color, keyword_color };
	_set_color(r_colors, 0, state_colors[state]);
	const int length = p_line.length();
	for (int i = 0; i < length; i++) {
		const char32_t c = p_line[i];
		switch (state) {
			case STATE_TEXT: {
				if (c != '<') {
					break;
				}
				if (_has_at(p_line, i, "<!--")) {
					state = STATE_COMMENT;
					_set_color(r_colors, i, comment_color);
					i += 3;
				} else if (_has_at(p_line, i, "<![CDATA[")) {
					state = STATE_CDATA;
					_set_color(r_colors, i, string_color);
					i += 8;
				} else if (i + 1 < length && (p_line[i + 1] == '?' || p_line[i + 1] == '!')) {
					state = STATE_DECLARATION;
					_set_color(r_colors, i, keyword_color);
				} else {
					// `<name` or `</name`.
					state = STATE_TAG;
					_set_color(r_colors, i, symbol_color);
					int end = i + 1;
					if (end < length && p_line[end] == '/') {
						end++;
					}
					_set_color(r_colors, end, tag_color);
					while (end < length && _xml_is_name_char(p_line[end])) {
						end++;
					}
					i = end - 1;
				}
			} break;
			case STATE_TAG: {
				if (c == '"' || c == '\'') {
					state = c == '"' ? STATE_VALUE_DOUBLE_QUOTED : STATE_VALUE_SINGLE_QUOTED;
					_set_color(r_colors, i, string_color);
				} else if (c == '>') {
					state = STATE_TEXT;
					_set_color(r_colors, i, symbol_color);
					_set_color(r_colors, i + 1, text_color);
				} else if (c == '/' || c == '=') {
					_set_color(r_colors, i, symbol_color);
				} else if (_xml_is_name_char(c) && (i == 0 || !_xml_is_name_char(p_line[i - 1]))) {
					_set_color(r_colors, i, attribute_color);
				}
			} break;
			case STATE_VALUE_DOUBLE_QUOTED:
			case STATE_VALUE_SINGLE_QUOTED: {
				if (c == char32_t(state == STATE_VALUE_DOUBLE_QUOTED ? '"' : '\'')) {
					state = STATE_TAG;
					_set_color(r_colors, i + 1, text_color);
				}
			} break;
			case STATE_COMMENT:
			case STATE_CDATA: {
				if (_has_at(p_line, i, state == STATE_COMMENT ? "-->" : "]]>")) {
					state = STATE_TEXT;
					i += 2;
					_set_color(r_colors, i + 1, text_color);
				}
			} break;
			case STATE_DECLARATION: {
				if (c == '>') {
					state = STATE_TEXT;
					_set_color(r_colors, i + 1, text_color);
				}
			} break;
		}
	}
	return state;
}
