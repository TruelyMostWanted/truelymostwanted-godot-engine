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

// Applies one edit of the docks to a RON text (#3192). Only the place of the edit changes. Internal.
class RONTextEdit : public RONTextPlaces {
	struct Splice {
		int from = 0;
		int to = 0;
		String text;
	};

	String unit; // One level of indentation.
	LocalVector<Splice> splices;

	void _splice(int p_from, int p_to, const String &p_text) { splices.push_back({ p_from, p_to, p_text }); }
	bool _write(const Variant &p_value, const String &p_indent, String &r_text);
	bool _write_name(const String &p_name, String &r_text);
	bool _canonize(Variant &r_value);
	static Variant _content_of(const Variant &p_map);

	bool _replace(int p_from, int p_to, const Variant &p_old, const Variant &p_new);
	bool _make_key(const RONPlace &p_place, const String &p_key, const Variant *p_old, Variant &r_key, String &r_text);
	Variant _shape_like_neighbor(const RONPlace &p_place, int p_index, const Variant &p_value);
	void _insert_member(const RONPlace &p_place, int p_index, const String &p_entry);
	void _remove_member(const RONPlace &p_place, int p_index);
	void _move_member(const RONPlace &p_place, int p_from, int p_to);

	bool _set_value(const RONTarget &p_target, const Variant &p_value);
	bool _add(const RONTarget &p_target, const DataTextEdit::Edit &p_edit);
	bool _change_member(const RONTarget &p_target, const DataTextEdit::Edit &p_edit);
	bool _finish(const RONPlace &p_place, const Variant &p_expected);

public:
	// `p_from` and `p_to` are the place of the value of the whole text. False with an error when the edit does not fit.
	bool apply(const DataTextEdit::Edit &p_edit, int p_from, int p_to);
	// The text with the edit; `r_from` and `r_to` are the part of it that is new.
	String get_result(int &r_from, int &r_to);

	RONTextEdit(const String &p_text, uint32_t p_extensions);
};
