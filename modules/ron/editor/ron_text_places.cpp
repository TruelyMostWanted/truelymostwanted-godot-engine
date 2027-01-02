/**************************************************************************/
/*  ron_text_places.cpp                                                   */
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

#include "ron_text_places.h"

#include "../ron_emitter.h"
#include "../ron_marks.h"
#include "../ron_parser.h"

#include "editor/data/data_text_edit.h"

RONTextPlaces::RONTextPlaces(const String &p_text, uint32_t p_extensions) :
		top(RONEmitter::get_extension_lines(p_extensions)), scanner(p_text), text(p_text) {
}

bool RONTextPlaces::read(const String &p_part, Variant &r_value) const {
	RONParser::ParseResult result;
	RONParser::parse(top + p_part, result);
	r_value = result.value;
	return result.error == OK;
}

bool RONTextPlaces::scan(int p_from, int p_to, RONPlace &r_place) {
	r_place = RONPlace();
	r_place.from = p_from;
	r_place.to = p_to;
	r_place.name_to = p_from;
	RONScanner::State state;
	state.pos = p_from;
	scanner.set_state(state);
	RONToken token;
	if (!scanner.next(token)) {
		return fail_edit();
	}
	bool raw = false;
	if (token.kind == RONToken::NAME) {
		r_place.name = token.name;
		r_place.name_to = token.to;
		raw = token.raw;
		if (token.to >= p_to) {
			return true;
		}
		if (!scanner.next(token)) {
			return fail_edit();
		}
	}
	if (!token.is_sign('(') && !token.is_sign('[') && !token.is_sign('{')) {
		return true;
	}
	r_place.kind = token.is_sign('[') ? RONPlace::LIST : (token.is_sign('{') ? RONPlace::MAP : RONPlace::TUPLE);
	r_place.open = token.from;

	// Goes on behind one value or key; `token` is then the piece behind it.
	const auto skip_value = [&](int &r_to) {
		int depth = 0;
		while (true) {
			if (token.is_sign('(') || token.is_sign('[') || token.is_sign('{')) {
				depth++;
			} else if (token.is_sign(')') || token.is_sign(']') || token.is_sign('}')) {
				depth--;
			}
			r_to = token.to;
			if (!scanner.next(token) || token.kind == RONToken::END) {
				return false;
			}
			if (depth == 0 && (token.is_sign(',') || token.is_sign(':') || token.is_sign(')') || token.is_sign(']') || token.is_sign('}'))) {
				return true;
			}
		}
	};
	if (!scanner.next(token)) {
		return fail_edit();
	}
	while (!token.is_sign(')') && !token.is_sign(']') && !token.is_sign('}')) {
		RONMember member;
		member.from = token.from;
		if (r_place.kind == RONPlace::TUPLE && r_place.members.is_empty() && !token.name.is_empty() && scanner.is_next(':')) {
			r_place.kind = RONPlace::GROUP;
		}
		if (r_place.kind == RONPlace::GROUP || r_place.kind == RONPlace::MAP) {
			const RONToken key = token;
			if (!skip_value(member.key_to) || !token.is_sign(':')) {
				return fail_edit();
			}
			if (r_place.kind == RONPlace::GROUP) {
				member.key = key.name;
			} else if (key.is_value() && key.to == member.key_to) {
				member.key = key.value;
			} else if (!read(text.substr(member.from, member.key_to - member.from), member.key)) {
				return fail_edit();
			}
			if (!scanner.next(token)) {
				return fail_edit();
			}
		}
		member.value_from = token.from;
		if (!skip_value(member.to)) {
			return fail_edit();
		}
		if (token.is_sign(',')) {
			member.comma_to = token.to;
			if (!scanner.next(token)) {
				return fail_edit();
			}
		}
		r_place.members.push_back(member);
	}
	r_place.close = token.from;
	if (r_place.kind == RONPlace::TUPLE && r_place.name == "Some" && !raw && r_place.members.size() == 1) {
		r_place.kind = RONPlace::SOME;
	}
	return true;
}

// The member that the docks call `p_segment`. Of a key that stands twice the last one, which counts. -1 without one, with an error
// when two keys have this text (`1` and `"1"`).
int RONTextPlaces::_find_member(const RONPlace &p_place, const String &p_segment) {
	if (p_place.kind == RONPlace::LIST || p_place.kind == RONPlace::TUPLE) {
		return DataTextEdit::index_of(p_segment, p_place.members.size());
	}
	int found = -1;
	for (uint32_t i = 0; i < p_place.members.size(); i++) {
		const Variant &key = p_place.members[i].key;
		if (String(key) != p_segment) {
			continue;
		}
		if (found >= 0 && !is_same(key, p_place.members[found].key)) {
			fail(ERR_ALREADY_EXISTS, "A key stands twice in this map. Change the text of the file.");
			return -1;
		}
		found = i;
	}
	return found;
}

bool RONTextPlaces::locate(const PackedStringArray &p_path, int p_from, int p_to, RONTarget &r_target) {
	r_target.from = p_from;
	r_target.to = p_to;
	for (int i = 0; i < p_path.size(); i++) {
		RONPlace place;
		if (!scan(r_target.from, r_target.to, place)) {
			return false;
		}
		// Rows that belong to the value: behind some of them stand members again.
		String row;
		if (place.kind == RONPlace::VALUE) {
			r_target.row = p_path.slice(i);
			return true;
		} else if (place.kind == RONPlace::GROUP) {
			row = RONMarks::STRUCT;
		} else if (place.kind == RONPlace::SOME) {
			row = RONMarks::SOME;
		} else if (place.kind == RONPlace::TUPLE) {
			const bool is_unit = place.name.is_empty() && place.members.is_empty();
			const bool belongs = is_unit ? p_path[i] == RONMarks::UNIT : (p_path[i] == RONMarks::TUPLE || p_path[i] == RONMarks::VALUES);
			row = belongs || (place.members.is_empty() && p_path[i] == RONMarks::STRUCT) ? p_path[i] : String(); // `Enemy()`, a group without fields.
		} else if (place.kind == RONPlace::MAP) {
			bool wrapped = false;
			for (const RONMember &member : place.members) {
				wrapped = wrapped || RONMarks::is_mark(member.key);
			}
			row = wrapped ? RONMarks::MAP : "";
		}
		int index = -1;
		if (!row.is_empty() && p_path[i] == row) {
			const bool holds_members = row == RONMarks::VALUES || row == RONMarks::SOME || row == RONMarks::MAP;
			if (i + 1 == p_path.size() || !holds_members) {
				r_target.row = p_path.slice(i);
				return true;
			}
			if (row == RONMarks::SOME) {
				index = 0;
			} else {
				i++;
			}
		} else if (place.kind == RONPlace::TUPLE || row == RONMarks::MAP) {
			return fail(ERR_DOES_NOT_EXIST, vformat("There is no \"%s\" in this value.", p_path[i]));
		}
		if (index < 0) {
			index = _find_member(place, p_path[i]);
		}
		if (index < 0) {
			return error != OK ? false : fail(ERR_DOES_NOT_EXIST, vformat("There is no \"%s\" in this value.", p_path[i]));
		}
		r_target.has_parent = true;
		r_target.from = place.members[index].value_from;
		r_target.to = place.members[index].to;
		r_target.parent = place;
		r_target.index = index;
	}
	return true;
}

int RONTextPlaces::line_start(int p_at) const {
	while (p_at > 0 && text[p_at - 1] != '\n') {
		p_at--;
	}
	return p_at;
}

String RONTextPlaces::indent_of(int p_at) const {
	const int start = line_start(p_at);
	int end = start;
	while (end < text.length() && (text[end] == ' ' || text[end] == '\t')) {
		end++;
	}
	return text.substr(start, end - start);
}

bool RONTextPlaces::is_first_on_line(int p_at) const {
	int at = p_at; // Not from the start of the line: that can be the whole file, and this runs for each row.
	while (at > 0 && (text[at - 1] == ' ' || text[at - 1] == '\t')) {
		at--;
	}
	return at > 0 && text[at - 1] == '\n';
}

// The end of the line when only white space and a comment follow on it, else -1.
int RONTextPlaces::line_end_behind(int p_at) const {
	int at = p_at;
	while (at < text.length() && text[at] != '\n') {
		if (text[at] == '/' && at + 1 < text.length() && text[at + 1] == '/') {
			while (at < text.length() && text[at] != '\n') {
				at++;
			}
			break;
		}
		if (text[at] == '/' && at + 1 < text.length() && text[at + 1] == '*') {
			int end = at + 2;
			while (end + 1 < text.length() && (text[end] != '*' || text[end + 1] != '/')) {
				if (text[end] == '\n' || (text[end] == '/' && text[end + 1] == '*')) {
					return -1; // Over several lines, or one in another: left alone.
				}
				end++;
			}
			if (end + 1 >= text.length()) {
				return -1;
			}
			at = end + 2;
			continue;
		}
		if (text[at] != ' ' && text[at] != '\t' && text[at] != '\r') {
			return -1;
		}
		at++;
	}
	if (at >= text.length()) {
		return -1;
	}
	return at > p_at && text[at - 1] == '\r' ? at - 1 : at;
}
