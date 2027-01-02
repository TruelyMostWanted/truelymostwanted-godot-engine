/**************************************************************************/
/*  ron_text_edit.cpp                                                     */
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

#include "ron_text_edit.h"

#include "../ron_emitter.h"
#include "../ron_marks.h"

#include "core/string/string_builder.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "editor/data/editor_data_format.h"

RONTextEdit::RONTextEdit(const String &p_text, uint32_t p_extensions) :
		RONTextPlaces(p_text, p_extensions), extensions(p_extensions), unit("    "), crlf(p_text.contains("\r\n")) {
	// The first indented line that is no blank one.
	for (int at = text.find_char('\n'); at >= 0; at = text.find_char('\n', at + 1)) {
		int end = at + 1;
		while (end < text.length() && (text[end] == ' ' || text[end] == '\t')) {
			end++;
		}
		if (end > at + 1 && end < text.length() && text[end] != '\n' && text[end] != '\r') {
			unit = text.substr(at + 1, end - at - 1);
			break;
		}
	}
}

// The dictionary that holds the keys of a real map; null when the value is none.
Variant RONTextEdit::_content_of(const Variant &p_map) {
	if (p_map.get_type() != Variant::DICTIONARY) {
		return Variant();
	}
	const Dictionary map = p_map;
	return map.has(RONMarks::MAP) ? map[RONMarks::MAP] : (RONMarks::has_mark(map) ? Variant() : p_map);
}

/////////////////////////////////////////////////////////////////////////////
// Values and their text.

bool RONTextEdit::_is_on_one_line(int p_from, int p_to) const {
	for (int i = p_from; i < p_to; i++) { // Not `find_char()`: it has no end, and this runs for each row.
		if (text[i] == '\n') {
			return false;
		}
	}
	return true;
}

// Line breaks inside of texts are written as `\n`, so each one here is one of the emitter.
String RONTextEdit::join_lines(const String &p_text) {
	const Vector<String> lines = p_text.split("\n");
	String joined = lines[0];
	for (int i = 1; i < lines.size(); i++) {
		const String line = lines[i].strip_edges(true, false);
		const char32_t last = joined[joined.length() - 1];
		if (line[0] == ')' || line[0] == ']' || line[0] == '}') {
			joined = joined.trim_suffix(",");
		} else if (last != '(' && last != '[' && last != '{') {
			joined += " ";
		}
		joined += line;
	}
	return joined;
}

// The text of a value whose first line is indented with `p_indent`.
bool RONTextEdit::_write(const Variant &p_value, const String &p_indent, String &r_text) {
	RONEmitter emitter;
	String written;
	const Error err = emitter.write(p_value, written);
	if (err != OK) {
		const String place = emitter.get_error_place();
		return fail(err, place.is_empty() ? emitter.get_error_message() : place + ": " + emitter.get_error_message());
	}
	// Line breaks inside of texts are written as `\n`, so each one here begins a line of the emitter with its 4 spaces a level.
	const Vector<String> lines = written.split("\n");
	r_text = lines[0];
	for (int i = 1; i < lines.size(); i++) {
		int spaces = 0;
		while (spaces < lines[i].length() && lines[i][spaces] == ' ') {
			spaces++;
		}
		r_text += "\n" + p_indent + unit.repeat(spaces / 4) + lines[i].substr(spaces);
	}
	return true;
}

// The name of a field or a group, with `r#` where it needs it.
bool RONTextEdit::_write_name(const String &p_name, String &r_text) {
	Dictionary choice;
	choice[RONMarks::UNIT] = p_name;
	return _write(choice, String(), r_text);
}

// The value as it is read again: 12.0 is written as 12, a group without fields is `Enemy()`.
bool RONTextEdit::_canonize(Variant &r_value) {
	String written;
	return _write(r_value, String(), written) && (read(written, r_value) || fail_edit());
}

/////////////////////////////////////////////////////////////////////////////
// The changes.

// Puts `p_new` in the place of `p_old`. Two values of the same form are compared piece by piece, so a whole record that the
// docks write again changes only where it is different.
bool RONTextEdit::_replace(int p_from, int p_to, const Variant &p_old, const Variant &p_new) {
	if (is_same(p_old, p_new)) {
		return true;
	}
	RONPlace place;
	if (!scan(p_from, p_to, place)) {
		return false;
	}
	LocalVector<Variant> old_values;
	LocalVector<Variant> new_values;
	const auto take_list = [&](const Variant &p_old_list, const Variant &p_new_list) {
		if (p_new_list.get_type() != Variant::ARRAY) {
			return;
		}
		const Array old_list = p_old_list;
		const Array new_list = p_new_list;
		for (int i = 0; i < old_list.size() && old_list.size() == new_list.size(); i++) {
			old_values.push_back(old_list[i]);
			new_values.push_back(new_list[i]);
		}
	};
	const auto take_dictionary = [&](const Variant &p_old_dictionary, const Variant &p_new_dictionary) {
		if (p_new_dictionary.get_type() != Variant::DICTIONARY) {
			return;
		}
		const Dictionary old_dictionary = p_old_dictionary;
		const Dictionary new_dictionary = p_new_dictionary;
		if (old_dictionary.size() != new_dictionary.size()) {
			return;
		}
		for (const RONMember &member : place.members) {
			if (!new_dictionary.has(member.key)) {
				return; // Fewer values than members: written as a whole.
			}
			old_values.push_back(old_dictionary[member.key]);
			new_values.push_back(new_dictionary[member.key]);
		}
	};

	String name;
	const Dictionary old_form = p_old.get_type() == Variant::DICTIONARY ? Dictionary(p_old) : Dictionary();
	const Dictionary new_form = p_new.get_type() == Variant::DICTIONARY ? Dictionary(p_new) : Dictionary();
	bool is_same_form = false;
	if (place.kind == RONPlace::LIST) {
		is_same_form = p_new.get_type() == Variant::ARRAY;
		take_list(p_old, p_new);
	} else if (place.kind == RONPlace::MAP) {
		const Variant new_content = _content_of(p_new);
		// A key that stands twice has two places for one value.
		is_same_form = new_content.get_type() == Variant::DICTIONARY && Dictionary(_content_of(p_old)).size() == int(place.members.size());
		if (is_same_form) {
			take_dictionary(_content_of(p_old), new_content);
		}
	} else if (place.kind == RONPlace::GROUP && new_form.has(RONMarks::STRUCT)) {
		is_same_form = true;
		name = new_form[RONMarks::STRUCT];
		take_dictionary(p_old, p_new);
	} else if (place.kind == RONPlace::TUPLE && old_form.has(RONMarks::VALUES) && new_form.has(RONMarks::TUPLE)) {
		is_same_form = true;
		name = new_form[RONMarks::TUPLE];
		take_list(old_form[RONMarks::VALUES], new_form[RONMarks::VALUES]);
	} else if (place.kind == RONPlace::SOME && new_form.has(RONMarks::SOME)) {
		is_same_form = true;
		name = place.name;
		old_values.push_back(old_form[RONMarks::SOME]);
		new_values.push_back(new_form[RONMarks::SOME]);
	}

	if (!is_same_form || old_values.is_empty() || old_values.size() != place.members.size()) {
		String written;
		const bool is_short = _is_on_one_line(p_from, p_to);
		if (!_write(p_new, is_short ? String() : indent_of(p_from), written)) {
			return false;
		}
		_splice(p_from, p_to, is_short ? join_lines(written) : written); // As long as the old one.
		return true;
	}
	if (name != place.name) {
		String written;
		if (!name.is_empty() && !_write_name(name, written)) {
			return false;
		}
		_splice(place.from, place.name_to, written);
	}
	for (uint32_t i = 0; i < place.members.size(); i++) {
		if (!_replace(place.members[i].value_from, place.members[i].to, old_values[i], new_values[i])) {
			return false;
		}
	}
	return true;
}

static bool _ron_is_choice(const Dictionary &p_key) {
	return !String(p_key.get(RONMarks::UNIT, p_key.get(RONMarks::TUPLE, String()))).is_empty();
}

// The key for the name typed in a dock. A key that is a number or a choice stays one: `p_old` is the key that gets the new name,
// null for a new entry, which follows the keys that are there.
bool RONTextEdit::_make_key(const RONPlace &p_place, const String &p_key, const Variant *p_old, Variant &r_key, String &r_text) {
	if (p_key.is_empty()) {
		return fail(ERR_INVALID_PARAMETER, "The name is empty.");
	}
	r_key = p_key;
	if (p_place.kind != RONPlace::MAP) {
		if (!_write_name(p_key, r_text)) {
			return false;
		}
	} else {
		bool all_same = p_old != nullptr || !p_place.members.is_empty();
		const Variant &pattern = p_old != nullptr || p_place.members.is_empty() ? (p_old != nullptr ? *p_old : r_key) : p_place.members[0].key;
		const auto is_kind_of = [](const Variant &p_a, const Variant &p_b) {
			const bool numbers = p_a.is_num() && p_b.is_num();
			if (numbers || p_a.get_type() != p_b.get_type() || p_a.get_type() != Variant::DICTIONARY) {
				return numbers || p_a.get_type() == p_b.get_type();
			}
			const Dictionary a = p_a;
			const Dictionary b = p_b;
			if (_ron_is_choice(a) && _ron_is_choice(b)) {
				return true; // `Down` and `Fire(5)` are of one enum.
			}
			return !a.is_empty() && !b.is_empty() && is_same(a.get_key_at_index(0), b.get_key_at_index(0));
		};
		for (uint32_t i = 0; i < p_place.members.size() && p_old == nullptr; i++) {
			all_same = all_same && is_kind_of(p_place.members[i].key, pattern);
		}
		Variant typed;
		if (all_same && !pattern.is_string() && read(p_key, typed) && is_kind_of(typed, pattern)) {
			r_key = typed;
		}
		if (!_write(r_key, String(), r_text)) {
			return false;
		}
		if (RONMarks::is_mark(r_key)) {
			bool has_mark = false;
			for (const RONMember &member : p_place.members) {
				has_mark = has_mark || RONMarks::is_mark(member.key);
			}
			if (!has_mark) {
				return fail(ERR_INVALID_PARAMETER, vformat("\"%s\" is a mark of RON. Write such a key into the text of the file.", p_key));
			}
		}
	}
	for (const RONMember &member : p_place.members) {
		if ((p_old == nullptr || !is_same(member.key, *p_old)) && is_same(member.key, r_key)) {
			return fail(ERR_ALREADY_EXISTS, vformat("\"%s\" is there already.", p_key));
		}
	}
	return true;
}

// A new row of a table comes as a dictionary without a mark. Among groups it becomes one, with the name of the row beside it.
Variant RONTextEdit::_shape_like_neighbor(const RONPlace &p_place, int p_beside, const Variant &p_value) {
	const bool is_row = p_value.get_type() == Variant::DICTIONARY && !RONMarks::has_mark(p_value);
	const bool is_list = p_value.get_type() == Variant::ARRAY && !Array(p_value).is_empty();
	RONPlace neighbor;
	if ((!is_row && !is_list) || p_place.kind == RONPlace::GROUP || p_beside < 0) {
		return p_value;
	}
	const RONMember &member = p_place.members[p_beside];
	if (!scan(member.value_from, member.to, neighbor)) {
		return p_value;
	}
	Dictionary shaped;
	if (is_row && (neighbor.kind == RONPlace::GROUP || (neighbor.kind == RONPlace::TUPLE && neighbor.members.is_empty() && !neighbor.name.is_empty()))) {
		shaped[RONMarks::STRUCT] = neighbor.name; // `Enemy()` is a new row that has no field yet.
		shaped.merge(p_value);
		return shaped;
	}
	if (is_list && neighbor.kind == RONPlace::TUPLE) {
		shaped[RONMarks::TUPLE] = neighbor.name;
		shaped[RONMarks::VALUES] = p_value;
		return shaped;
	}
	return p_value;
}

// The member with this value, first `p_beside`; -1 without one.
int RONTextEdit::_find_same(const RONPlace &p_place, int p_beside, const Variant &p_value) {
	const auto read_member = [&](int p_index, Variant &r_value) {
		const RONMember &member = p_place.members[p_index];
		return read(text.substr(member.value_from, member.to - member.value_from), r_value) && _canonize(r_value);
	};
	if (member_hashes.is_empty()) {
		for (uint32_t i = 0; i < p_place.members.size(); i++) {
			Variant value;
			member_hashes.push_back(read_member(i, value) ? EditorDataFormat::hash_value(value) : 0);
		}
	}
	const uint32_t hash = EditorDataFormat::hash_value(p_value);
	for (int i = -1; i < int(member_hashes.size()); i++) {
		const int index = i < 0 ? p_beside : i;
		Variant value;
		if (index >= 0 && member_hashes[index] == hash && read_member(index, value) && is_same(value, p_value)) {
			return index;
		}
	}
	return -1;
}

// The text of a new entry. It has the form of the entry `p_beside` (-1: the first one); a duplicate has the text of its source.
bool RONTextEdit::_write_entry(const RONPlace &p_place, int p_beside, const String &p_indent, Variant &r_value, String &r_text) {
	r_value = _shape_like_neighbor(p_place, p_beside, r_value);
	if (!_canonize(r_value)) {
		return false;
	}
	if (!_write(r_value, p_indent, r_text)) {
		return false;
	}
	// Two fields with the same number have nothing to do with each other, and `Enemy()` has no spelling to keep.
	const bool is_container = r_value.get_type() == Variant::DICTIONARY || r_value.get_type() == Variant::ARRAY;
	const bool is_empty = r_text.ends_with("()") || r_text.ends_with("[]") || r_text.ends_with("{}");
	const int same = !is_empty && (is_container || p_place.kind != RONPlace::GROUP) ? _find_same(p_place, p_beside, r_value) : -1;
	if (same >= 0) {
		const RONMember &source = p_place.members[same];
		r_text = text.substr(source.value_from, source.to - source.value_from);
		return true;
	}
	if (p_beside < 0 || _is_on_one_line(p_place.members[p_beside].from, p_place.members[p_beside].to)) {
		r_text = join_lines(r_text);
	}
	return true;
}

// Whether the first member of an empty value stays on its line: the first field of an entry whose neighbor has one line, and
// everything in a value that does not begin a line itself.
bool RONTextEdit::_grows_on_one_line(const RONTarget &p_target, const RONPlace &p_place) const {
	if (p_place.kind == RONPlace::TUPLE) {
		return true;
	}
	if (!p_target.has_parent) {
		return is_part && (p_place.kind != RONPlace::GROUP || is_part_short);
	}
	const LocalVector<RONMember> &members = p_target.parent.members;
	if (p_place.kind != RONPlace::GROUP) {
		return !is_first_on_line(members[p_target.index].from);
	}
	const int beside = p_target.index > 0 ? p_target.index - 1 : 1;
	return beside >= int(members.size()) || _is_on_one_line(members[beside].from, members[beside].to);
}

void RONTextEdit::_insert_member(const RONPlace &p_place, int p_index, const String &p_entry, bool p_on_one_line) {
	const int count = p_place.members.size();
	if (count == 0) {
		const String inside = text.substr(p_place.open + 1, p_place.close - p_place.open - 1);
		const String indent = indent_of(p_place.open);
		if (!inside.strip_edges().is_empty()) { // A comment.
			if (is_first_on_line(p_place.close)) {
				_splice(line_start(p_place.close), line_start(p_place.close), indent + unit + p_entry + ",\n");
			} else {
				_splice(p_place.close, p_place.close, p_entry);
			}
		} else if (p_on_one_line) {
			_splice(p_place.open + 1, p_place.close, p_entry);
		} else {
			_splice(p_place.open + 1, p_place.close, "\n" + indent + unit + p_entry + ",\n" + indent);
		}
		return;
	}
	const RONMember &beside = p_place.members[MAX(p_index - 1, 0)];
	if (!is_first_on_line(beside.from)) {
		if (p_index < count) {
			_splice(p_place.members[p_index].from, p_place.members[p_index].from, p_entry + ", ");
		} else {
			_splice(beside.to, beside.to, ", " + p_entry);
		}
		return;
	}
	// On a line of its own, behind the line of the one in front with its comment.
	int at = p_place.open + 1;
	if (p_index > 0) {
		at = beside.comma_to >= 0 ? beside.comma_to : beside.to;
		if (beside.comma_to < 0) {
			_splice(beside.to, beside.to, ",");
		}
	}
	const int end = line_end_behind(at);
	_splice(end >= 0 ? end : at, end >= 0 ? end : at, "\n" + indent_of(beside.from) + p_entry + ",");
}

void RONTextEdit::_remove_member(const RONPlace &p_place, int p_index) {
	const RONMember &member = p_place.members[p_index];
	const int count = p_place.members.size();
	const int own_end = member.comma_to >= 0 ? member.comma_to : member.to;
	const auto is_space = [&](int p_from, int p_to) {
		return text.substr(p_from, p_to - p_from).strip_edges().is_empty();
	};
	if (count == 1 && is_space(p_place.open + 1, member.from) && is_space(own_end, p_place.close)) {
		_splice(p_place.open + 1, p_place.close, String()); // `()`, not `( )`, which Rust refuses.
		return;
	}
	const int line_end = line_end_behind(own_end);
	if (is_first_on_line(member.from) && line_end >= 0) {
		_splice(line_start(member.from), text.find_char('\n', line_end) + 1, String()); // The line with its comment.
		return;
	}
	if (p_index + 1 < count) {
		const int next = p_place.members[p_index + 1].from;
		_splice(member.from, is_space(own_end, next) ? next : own_end, String());
		return;
	}
	if (p_index > 0) {
		const RONMember &before = p_place.members[p_index - 1];
		if (before.comma_to == before.to + 1 && is_space(before.comma_to, member.from)) {
			_splice(before.to, member.to, String()); // The comma behind it, if there is one, is then the one of `before`.
			return;
		}
	}
	_splice(member.from, own_end, String());
}

void RONTextEdit::_move_member(const RONPlace &p_place, int p_from, int p_to) {
	// Behind each member, and behind the bracket at 0: the end of its line, -1 when something else follows there.
	LocalVector<int> ends;
	ends.push_back(line_end_behind(p_place.open + 1));
	bool has_lines = ends[0] >= 0;
	for (const RONMember &member : p_place.members) {
		ends.push_back(line_end_behind(member.comma_to >= 0 ? member.comma_to : member.to));
		has_lines = has_lines && ends[ends.size() - 1] >= 0;
	}
	if (has_lines) {
		// The line moves with the comments above and behind it.
		const RONMember &member = p_place.members[p_from];
		const int start = ends[p_from];
		String line = text.substr(start, ends[p_from + 1] - start);
		if (member.comma_to < 0) {
			line = line.insert(member.to - start, ",");
		}
		const int target = p_to > p_from ? p_to + 1 : p_to;
		if (target > 0 && p_place.members[target - 1].comma_to < 0) {
			_splice(p_place.members[target - 1].to, p_place.members[target - 1].to, ",");
		}
		_splice(start, ends[p_from + 1], String());
		_splice(ends[target], ends[target], line);
		return;
	}
	// The members change their places, everything between them stays.
	const int step = p_to > p_from ? 1 : -1;
	for (int i = p_from; i != p_to + step; i += step) {
		const RONMember &taken = p_place.members[i == p_to ? p_from : i + step];
		_splice(p_place.members[i].from, p_place.members[i].to, text.substr(taken.from, taken.to - taken.from));
	}
}

/////////////////////////////////////////////////////////////////////////////
// The edits of the docks.

bool RONTextEdit::_set_value(const RONTarget &p_target, const Variant &p_value) {
	const String part = text.substr(p_target.from, p_target.to - p_target.from);
	Variant old_value;
	Variant new_value = p_value;
	if (!read(part, old_value)) {
		return fail_edit();
	}
	if (!p_target.row.is_empty()) {
		// A row of the value: the value with this row changed. It is read again, as a copy stops at 100 levels.
		DataTextEdit::Edit inner;
		inner.action = EditorDataFormat::ACTION_SET_VALUE;
		inner.path = p_target.row;
		inner.value = p_value;
		if (!read(part, new_value)) {
			return fail_edit();
		}
		if (p_target.row.size() == 1 && p_target.row[0] == RONMarks::STRUCT && !Dictionary(new_value).has(RONMarks::STRUCT)) {
			Dictionary group; // `Enemy()`, a group without fields.
			group[RONMarks::STRUCT] = p_value;
			new_value = group;
		} else if (DataTextEdit::apply(new_value, inner) != OK) {
			return fail(ERR_DOES_NOT_EXIST, vformat("There is no \"%s\" in this value.", String("/").join(p_target.row)));
		}
	}
	if (!_canonize(new_value)) {
		return false;
	}
	RONPlace place;
	place.from = p_target.from;
	place.to = p_target.to;
	return _replace(p_target.from, p_target.to, old_value, new_value) && _finish(place, new_value);
}

bool RONTextEdit::_add(const RONTarget &p_target, const DataTextEdit::Edit &p_edit) {
	RONPlace place;
	Variant box;
	if (!scan(p_target.from, p_target.to, place) || !read(text.substr(place.from, place.to - place.from), box)) {
		return error != OK ? false : fail_edit();
	}
	const String row = p_target.row.is_empty() ? String() : p_target.row[0];
	bool fits = p_target.row.size() <= 1;
	if (place.kind == RONPlace::TUPLE && row.is_empty() && place.members.is_empty()) {
		// `Enemy()` or `()` gets its first field.
		const String name = place.name;
		Dictionary group;
		group[RONMarks::STRUCT] = name;
		box = group;
		place.kind = RONPlace::GROUP;
	} else if (place.kind == RONPlace::TUPLE) {
		fits = fits && row == RONMarks::VALUES;
	} else if (place.kind == RONPlace::MAP) {
		fits = fits && (row == RONMarks::MAP) == Dictionary(box).has(RONMarks::MAP);
	} else {
		fits = fits && row.is_empty() && (place.kind == RONPlace::LIST || place.kind == RONPlace::GROUP);
	}
	if (!fits) {
		return fail(ERR_INVALID_PARAMETER, vformat("%s is one value, nothing can be added to it. Change the value itself.", text.substr(place.from, MIN(place.to - place.from, 60))));
	}

	Variant value = p_edit.value;
	if (p_edit.action == EditorDataFormat::ACTION_ADD_CONTAINER && value.get_type() == Variant::NIL) {
		value = p_edit.key.is_empty() ? Variant(Array()) : Variant(Dictionary());
	}
	const int count = place.members.size();
	int index = p_edit.index;
	if (place.kind == RONPlace::GROUP && index >= 0) {
		index = MAX(index - 1, 0); // The docks count `$struct` too.
	}
	index = index < 0 ? count : MIN(index, count);
	const String indent = count > 0 ? indent_of(place.members[MAX(index - 1, 0)].from) : indent_of(place.open) + (place.kind == RONPlace::TUPLE ? String() : unit);
	String entry;
	if (!_write_entry(place, count > 0 ? MAX(index - 1, 0) : -1, indent, value, entry)) {
		return false;
	}

	if (place.kind == RONPlace::LIST || place.kind == RONPlace::TUPLE) {
		Array list = place.kind == RONPlace::LIST ? box : Dictionary(box)[RONMarks::VALUES];
		list.insert(index, value);
	} else {
		Variant key;
		String key_text;
		if (!_make_key(place, p_edit.key, nullptr, key, key_text)) {
			return false;
		}
		Dictionary dictionary = place.kind == RONPlace::MAP ? _content_of(box) : box;
		dictionary[key] = value;
		entry = key_text + ": " + entry;
	}
	_insert_member(place, index, entry, _grows_on_one_line(p_target, place));
	return _finish(place, box);
}

// Rename, remove and move: the target in the value that holds it.
bool RONTextEdit::_change_member(const RONTarget &p_target, const DataTextEdit::Edit &p_edit) {
	if (!p_target.row.is_empty()) {
		return fail(ERR_INVALID_PARAMETER, vformat("\"%s\" belongs to the value. Change what stands in it.", p_target.row[0]));
	}
	if (!p_target.has_parent) {
		return fail(ERR_INVALID_PARAMETER, "The value of the whole file can only be changed.");
	}
	const RONPlace &place = p_target.parent;
	const int index = p_target.index;
	const RONMember &member = place.members[index];
	Variant box;
	if (!read(text.substr(place.from, place.to - place.from), box)) {
		return fail_edit();
	}
	const bool is_list = place.kind == RONPlace::LIST || place.kind == RONPlace::TUPLE;
	Array list;
	Dictionary dictionary;
	if (is_list) {
		list = place.kind == RONPlace::LIST ? box : Dictionary(box)[RONMarks::VALUES];
	} else {
		dictionary = place.kind == RONPlace::MAP ? _content_of(box) : box;
	}

	if (p_edit.action == EditorDataFormat::ACTION_REMOVE) {
		if (is_list) {
			list.remove_at(index);
		} else {
			dictionary.erase(member.key);
		}
		_remove_member(place, index);
	} else if (p_edit.action == EditorDataFormat::ACTION_MOVE) {
		const int wanted = place.kind == RONPlace::GROUP ? p_edit.index - 1 : p_edit.index; // The docks count `$struct` too.
		const int to = CLAMP(wanted, 0, int(place.members.size()) - 1);
		if (is_list) {
			const Variant moved = list[index];
			list.remove_at(index);
			list.insert(to, moved);
		}
		if (to != index) {
			_move_member(place, index, to);
		}
	} else if (p_edit.action == EditorDataFormat::ACTION_RENAME && !is_list) {
		Variant key;
		String key_text;
		if (!_make_key(place, p_edit.key, &member.key, key, key_text)) {
			return false;
		}
		if (!is_same(key, member.key)) {
			const Variant value = dictionary[member.key];
			dictionary.erase(member.key);
			dictionary[key] = value;
			_splice(member.from, member.key_to, key_text);
		}
	} else {
		return fail(ERR_INVALID_PARAMETER, vformat("The edit \"%s\" does not fit the value.", p_edit.action));
	}
	return _finish(place, box);
}

// The changed value has to read as it is expected. Around it nothing was touched, and the caller reads the whole text.
bool RONTextEdit::_finish(const RONPlace &p_place, const Variant &p_expected) {
	int from = 0;
	int to = 0;
	const String result = get_result(from, to);
	const int length = p_place.to - p_place.from + result.length() - text.length();
	Variant found;
	if (!read(result.substr(p_place.from, length), found)) {
		return fail_edit();
	}
	if (is_same(found, p_expected)) {
		return true;
	}
	// The last mark went out of a real map, or the last field out of a group.
	Variant expected = p_expected;
	const Variant content = _content_of(p_expected);
	if (content.get_type() == Variant::DICTIONARY) {
		return is_same(_content_of(found), content) || fail_edit();
	}
	return _canonize(expected) && (is_same(found, expected) || fail_edit());
}

bool RONTextEdit::apply(const DataTextEdit::Edit &p_edit, int p_from, int p_to) {
	RONTarget target;
	if (!locate(p_edit.path, p_from, p_to, target)) {
		return false;
	}
	if (p_edit.action == EditorDataFormat::ACTION_SET_VALUE) {
		return _set_value(target, p_edit.value);
	}
	if (p_edit.action == EditorDataFormat::ACTION_ADD_VALUE || p_edit.action == EditorDataFormat::ACTION_ADD_CONTAINER) {
		return _add(target, p_edit);
	}
	return _change_member(target, p_edit);
}

/////////////////////////////////////////////////////////////////////////////
// All rows of a container at once.

// The value of a row with its edits. It is taken out of the text, so an edit costs the length of the row and not of the file.
bool RONTextEdit::_edit_part(const String &p_indent, int p_from, int p_to, const Vector<Dictionary> &p_edits, bool p_is_row_short, String &r_text) {
	String part = p_indent + text.substr(p_from, p_to - p_from);
	for (const Dictionary &row_edit : p_edits) {
		DataTextEdit::Edit edit;
		RONTextEdit change(part, extensions);
		change.unit = unit;
		change.crlf = crlf;
		change.is_part = true;
		change.is_part_short = p_is_row_short;
		if (!DataTextEdit::parse(row_edit, edit) || !change.apply(edit, p_indent.length(), part.length())) {
			return change.error != OK ? fail(change.error, change.message) : fail_edit();
		}
		int from = 0;
		int to = 0;
		part = change.get_result(from, to);
	}
	r_text = part.substr(p_indent.length());
	return true;
}

// Each row with the comments above and behind it, when every row ends its line. `p_ends` are these ends, first the one behind the
// bracket. The comments above a removed row stay where they are.
String RONTextEdit::_join_row_lines(const RONPlace &p_place, const LocalVector<Row> &p_rows, const LocalVector<int> &p_ends) const {
	const LocalVector<RONMember> &members = p_place.members;
	LocalVector<bool> is_kept;
	is_kept.resize_initialized(members.size());
	for (const Row &row : p_rows) {
		if (row.from >= 0) {
			is_kept[row.from] = true;
		}
	}
	LocalVector<String> left; // Behind the row that stood in front of the removed one, first the bracket.
	left.resize(members.size() + 1);
	int owner = 0;
	for (uint32_t i = 0; i < members.size(); i++) {
		if (is_kept[i]) {
			owner = i + 1;
			continue;
		}
		int end = members[i].from;
		if (is_first_on_line(end)) {
			end = line_start(end) - 1;
			end -= end > 0 && text[end - 1] == '\r' ? 1 : 0;
		}
		left[owner] += text.substr(p_ends[i], MAX(end - p_ends[i], 0));
	}
	StringBuilder joined;
	joined += left[0];
	for (uint32_t i = 0; i < p_rows.size(); i++) {
		const Row &row = p_rows[i];
		if (row.from < 0) {
			joined += _end_lines("\n" + row.indent + row.text + ",");
			continue;
		}
		const RONMember &member = members[row.from];
		joined += text.substr(p_ends[row.from], member.from - p_ends[row.from]);
		joined += row.text;
		if (member.comma_to < 0 && i + 1 < p_rows.size()) {
			joined += ",";
		}
		joined += text.substr(member.to, p_ends[row.from + 1] - member.to);
		joined += left[row.from + 1];
	}
	const int last_end = p_ends[members.size()];
	joined += text.substr(last_end, p_place.close - last_end);
	const String inside = joined.as_string();
	return p_rows.is_empty() && inside.strip_edges().is_empty() ? String() : inside;
}

// The text between the brackets with these rows. What stands between two rows stays there when they change their places.
String RONTextEdit::_join_rows(const RONPlace &p_place, const LocalVector<Row> &p_rows, bool p_on_one_line) const {
	const LocalVector<RONMember> &members = p_place.members;
	const int count = members.size();
	LocalVector<int> ends;
	ends.push_back(line_end_behind(p_place.open + 1));
	bool has_lines = ends[0] >= 0;
	for (int i = 0; i < count && has_lines; i++) {
		ends.push_back(line_end_behind(members[i].comma_to >= 0 ? members[i].comma_to : members[i].to));
		has_lines = ends[i + 1] >= 0;
	}
	if (has_lines) {
		return _join_row_lines(p_place, p_rows, ends);
	}

	StringBuilder joined;
	if (count == 0) {
		const bool is_blank = _is_blank(p_place.open + 1, p_place.close);
		const bool on_lines = is_blank && !p_on_one_line && !p_rows.is_empty();
		if (!is_blank) {
			joined += text.substr(p_place.open + 1, p_place.close - p_place.open - 1); // A comment.
		}
		for (uint32_t i = 0; i < p_rows.size(); i++) {
			if (on_lines) {
				joined += _end_lines("\n" + p_rows[i].indent + p_rows[i].text + ",");
			} else {
				joined += (i > 0 ? ", " : "") + _end_lines(p_rows[i].text);
			}
		}
		if (on_lines) {
			joined += _end_lines("\n" + indent_of(p_place.open));
		}
		return joined.as_string();
	}

	// What stands behind a member up to the next one or the bracket, without its comma.
	const auto rest_behind = [&](int p_index) {
		const RONMember &member = members[p_index];
		const int end = p_index + 1 < count ? members[p_index + 1].from : p_place.close;
		const String rest = member.comma_to < 0 ? text.substr(member.to, end - member.to) : text.substr(member.to, member.comma_to - 1 - member.to) + text.substr(member.comma_to, end - member.comma_to);
		return rest.strip_edges().is_empty() ? String() : rest;
	};
	LocalVector<int> kept;
	for (const Row &row : p_rows) {
		if (row.from >= 0) {
			kept.push_back(row.from);
		}
	}
	kept.sort(); // The places that are left: the rows take them in their new order.
	String head = text.substr(p_place.open + 1, members[0].from - p_place.open - 1);
	for (int i = 0; i < (kept.is_empty() ? count : kept[0]); i++) {
		head += rest_behind(i);
	}
	if (p_rows.is_empty()) {
		return head.strip_edges().is_empty() ? String() : head;
	}
	joined += head;

	uint32_t place = 0; // Of the next row that was there.
	for (uint32_t i = 0; i < p_rows.size(); i++) {
		const Row &row = p_rows[i];
		const String own_text = row.from < 0 ? _end_lines(row.text) : row.text;
		if (row.from < 0 && place == kept.size()) {
			joined += (i > 0 ? ", " : "") + own_text;
			continue;
		}
		joined += own_text;
		if (row.from < 0) {
			joined += is_first_on_line(members[kept[place]].from) ? _end_lines(",\n" + row.indent) : String(", ");
			continue;
		}
		const int at = kept[place++];
		if (place < kept.size()) {
			joined += text.substr(members[at].to, members[at + 1].from - members[at].to);
			for (int j = at + 1; j < kept[place]; j++) {
				joined += rest_behind(j);
			}
			continue;
		}
		// The last one that was there. New ones behind it come on lines of their own when it has one.
		const int own_end = members[at].comma_to >= 0 ? members[at].comma_to : members[at].to;
		const int line_end = at + 1 == count && is_first_on_line(members[at].from) ? line_end_behind(own_end) : -1;
		if (line_end >= 0 && i + 1 < p_rows.size()) {
			joined += (members[at].comma_to < 0 ? "," : "") + text.substr(members[at].to, line_end - members[at].to);
			for (i++; i < p_rows.size(); i++) {
				joined += _end_lines("\n" + p_rows[i].indent + p_rows[i].text + ",");
			}
			joined += text.substr(line_end, p_place.close - line_end);
			return joined.as_string();
		}
	}
	if (kept.is_empty()) {
		return joined.as_string();
	}
	const int last = kept[kept.size() - 1];
	for (int i = last; i < count - 1; i++) {
		joined += rest_behind(i);
	}
	joined += text.substr(members[count - 1].to, p_place.close - members[count - 1].to);
	return joined.as_string();
}

bool RONTextEdit::set_rows(const PackedStringArray &p_path, const LocalVector<EditorDataFormat::RowPatch> &p_rows, int p_from, int p_to) {
	RONTarget target;
	RONPlace place;
	if (!locate(p_path, p_from, p_to, target) || !scan(target.from, target.to, place)) {
		return false;
	}
	const String behind = target.row.is_empty() ? String() : target.row[0];
	const bool fits = (place.kind == RONPlace::TUPLE && behind == RONMarks::VALUES) || (place.kind == RONPlace::MAP && (behind.is_empty() || behind == RONMarks::MAP)) || ((place.kind == RONPlace::LIST || place.kind == RONPlace::GROUP) && behind.is_empty());
	if (!fits || target.row.size() > 1) {
		return fail_edit();
	}
	const LocalVector<RONMember> &members = place.members;
	const int count = members.size();
	const bool has_keys = place.kind == RONPlace::MAP || place.kind == RONPlace::GROUP;
	const int first = place.kind == RONPlace::GROUP ? 1 : 0; // The docks count `$struct` too.
	if (place.kind == RONPlace::MAP) {
		Dictionary keys;
		for (const RONMember &member : members) {
			if (keys.has(member.key)) {
				return fail(ERR_ALREADY_EXISTS, "A key stands twice in this map. Change the text of the file.");
			}
			keys[member.key] = true;
		}
	}

	LocalVector<String> indents; // Of the line of each member.
	String indent = indent_of(place.open);
	for (int i = 0; i < count; i++) {
		const int before = i > 0 ? members[i - 1].from : place.open;
		int line = members[i].from;
		while (line > before && text[line] != '\n') {
			line--;
		}
		if (line > before) {
			indent = indent_of(line + 1);
		}
		indents.push_back(indent);
	}
	int first_kept = -1;
	for (const EditorDataFormat::RowPatch &patch : p_rows) {
		if (patch.from >= count + first) {
			return fail_edit();
		}
		if (first_kept < 0 && patch.from >= first) {
			first_kept = patch.from - first;
		}
	}

	bool has_name = first == 0;
	int beside = first_kept >= 0 || count == 0 ? first_kept : 0;
	LocalVector<Row> rows;
	for (const EditorDataFormat::RowPatch &patch : p_rows) {
		if (patch.from >= 0 && patch.from < first) {
			has_name = !patch.renames;
			for (const Dictionary &edit : patch.edits) {
				String name = edit["value"];
				if (!name.is_empty() && !_write_name(name, name)) {
					return false;
				}
				_splice(place.from, place.name_to, name);
			}
			continue;
		}
		Row row;
		Variant key;
		if (patch.from < 0) {
			row.indent = beside >= 0 ? indents[beside] : indent_of(place.open) + unit;
			Variant value = patch.value;
			String key_text;
			if ((has_keys && !_make_key(place, patch.key, nullptr, key, key_text)) || !_write_entry(place, beside, row.indent, value, row.text)) {
				return false;
			}
			row.text = has_keys ? key_text + ": " + row.text : row.text;
			rows.push_back(row);
			continue;
		}
		row.from = patch.from - first;
		beside = row.from;
		const RONMember &member = members[row.from];
		const int neighbor = row.from > 0 ? row.from - 1 : 1;
		const bool is_short = neighbor >= count || _is_on_one_line(members[neighbor].from, members[neighbor].to);
		String value_text = text.substr(member.value_from, member.to - member.value_from);
		if (!patch.edits.is_empty() && !_edit_part(indents[row.from], member.value_from, member.to, patch.edits, is_short, value_text)) {
			return false;
		}
		if (patch.renames) {
			String key_text;
			if (!has_keys || !_make_key(place, patch.key, &member.key, key, key_text)) {
				return error != OK ? false : fail_edit();
			}
			row.text = key_text + text.substr(member.key_to, member.value_from - member.key_to) + value_text;
		} else {
			row.text = text.substr(member.from, member.value_from - member.from) + value_text;
		}
		rows.push_back(row);
	}
	if (!has_name) {
		return fail(ERR_INVALID_PARAMETER, "The name of the group cannot be removed or renamed here. Change its value.");
	}
	splices.push_back({ place.open + 1, place.close, _join_rows(place, rows, _grows_on_one_line(target, place)) });

	// Each row was checked on its own. In the whole no comment may swallow one of them.
	int from = 0;
	int to = 0;
	const String result = get_result(from, to);
	RONTextEdit check(result, extensions);
	RONPlace after;
	return (check.scan(place.from, place.to + result.length() - text.length(), after) && after.members.size() == rows.size()) || fail_edit();
}

// The text with all changes; `r_from` and `r_to` are the part of it that is new.
String RONTextEdit::get_result(int &r_from, int &r_to) {
	// In the order of their places. Two at one place keep their order, and most are in order already.
	for (uint32_t i = 1; i < splices.size(); i++) {
		for (uint32_t j = i; j > 0 && splices[j].from < splices[j - 1].from; j--) {
			SWAP(splices[j], splices[j - 1]);
		}
	}
	StringBuilder result;
	int at = 0;
	r_from = splices.is_empty() ? 0 : splices[0].from;
	r_to = r_from;
	for (const Splice &change : splices) {
		result += text.substr(at, change.from - at);
		result += change.text;
		r_to = result.get_string_length();
		at = change.to;
	}
	result += text.substr(at);
	return result.as_string();
}
