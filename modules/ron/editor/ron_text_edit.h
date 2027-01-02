/**************************************************************************/
/*  ron_text_edit.h                                                       */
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

#include "ron_text_places.h"

#include "editor/data/data_text_edit.h"
#include "editor/data/editor_data_format.h"

// Applies one edit of the docks to a RON text (#3192). Only the place of the edit changes. Internal.
class RONTextEdit : public RONTextPlaces {
	struct Splice {
		int from = 0;
		int to = 0;
		String text;
	};

	uint32_t extensions = 0;
	String unit; // One level of indentation.
	bool crlf = false;
	bool is_part = false; // The text is one row, taken out of its container.
	bool is_part_short = false; // The row beside it stands on one line.
	LocalVector<Splice> splices;
	LocalVector<uint32_t> member_hashes; // See _find_same().

	void _splice(int p_from, int p_to, const String &p_text) { splices.push_back({ p_from, p_to, _end_lines(p_text) }); }
	String _end_lines(const String &p_text) const { return crlf ? p_text.replace("\r\n", "\n").replace("\n", "\r\n") : p_text; }
	bool _is_on_one_line(int p_from, int p_to) const;
	bool _is_blank(int p_from, int p_to) const { return text.substr(p_from, p_to - p_from).strip_edges().is_empty(); }
	bool _write(const Variant &p_value, const String &p_indent, String &r_text);
	bool _write_name(const String &p_name, String &r_text);
	bool _canonize(Variant &r_value);
	static Variant _content_of(const Variant &p_map);

	bool _replace(int p_from, int p_to, const Variant &p_old, const Variant &p_new);
	bool _make_key(const RONPlace &p_place, const String &p_key, const Variant *p_old, Variant &r_key, String &r_text);
	Variant _shape_like_neighbor(const RONPlace &p_place, int p_beside, const Variant &p_value);
	int _find_same(const RONPlace &p_place, int p_beside, const Variant &p_value);
	bool _write_entry(const RONPlace &p_place, int p_beside, const String &p_indent, Variant &r_value, String &r_text);
	bool _grows_on_one_line(const RONTarget &p_target, const RONPlace &p_place) const;
	void _insert_member(const RONPlace &p_place, int p_index, const String &p_entry, bool p_on_one_line);
	void _remove_member(const RONPlace &p_place, int p_index);
	void _move_member(const RONPlace &p_place, int p_from, int p_to);

	bool _set_value(const RONTarget &p_target, const Variant &p_value);
	bool _add(const RONTarget &p_target, const DataTextEdit::Edit &p_edit);
	bool _change_member(const RONTarget &p_target, const DataTextEdit::Edit &p_edit);
	bool _finish(const RONPlace &p_place, const Variant &p_expected);

	struct Row {
		int from = -1; // The member it was, -1 for a new one.
		String text; // With its key.
		String indent; // Of a new one.
	};
	bool _edit_part(const String &p_indent, int p_from, int p_to, const Vector<Dictionary> &p_edits, bool p_is_row_short, String &r_text);
	String _join_rows(const RONPlace &p_place, const LocalVector<Row> &p_rows, bool p_on_one_line) const;
	String _join_row_lines(const RONPlace &p_place, const LocalVector<Row> &p_rows, const LocalVector<int> &p_ends) const;

public:
	// The text that the emitter wrote over several lines on one: `(hp: 1, mp: 2)`.
	static String join_lines(const String &p_text);
	// `p_from` and `p_to` are the place of the value of the whole text. False with an error when the edit does not fit.
	bool apply(const DataTextEdit::Edit &p_edit, int p_from, int p_to);
	// The same for all rows of the container at `p_path`, in one pass over the text.
	bool set_rows(const PackedStringArray &p_path, const LocalVector<EditorDataFormat::RowPatch> &p_rows, int p_from, int p_to);
	// The text with the edit; `r_from` and `r_to` are the part of it that is new.
	String get_result(int &r_from, int &r_to);

	RONTextEdit(const String &p_text, uint32_t p_extensions);
};
