/**************************************************************************/
/*  packed_text.h                                                         */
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

#include "core/config/engine.h"
#include "core/string/ustring.h"

// The text of a data file (INI, CSV, XML, YAML, TOML) in a running game: its UTF-8 bytes instead of the 4 bytes per character of a
// String (#879). A game rarely asks for the text, each call decodes it. The editor asks for it at every edit, it keeps the String.
class PackedText {
	CharString utf8;

public:
	// Takes over the text and leaves `r_text` empty. In the editor, and for a text that starts with the byte order mark character
	// (decoding drops it), `r_text` stays.
	void take(String &r_text) {
		utf8 = CharString();
		if (r_text.is_empty() || Engine::get_singleton()->is_editor_hint() || r_text[0] == 0xFEFF) {
			return;
		}
		utf8 = r_text.utf8();
		r_text = String();
	}

	bool is_empty() const { return utf8.length() == 0; }
	// The text; `p_text` is the one take() left in place.
	String get(const String &p_text) const { return is_empty() ? p_text : String::utf8(utf8.get_data(), utf8.length()); }
};
