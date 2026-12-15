/**************************************************************************/
/*  text_values.h                                                         */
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

#include "core/string/ustring.h"
#include "core/variant/variant.h"

// The values table (#879): one function pair per text format that turns a tree of plain values (Dictionary, Array, String,
// numbers, booleans) into text and back. Core fills JSON and INI; the modules fill XML, TOML and YAML, so a format whose
// module is off returns ERR_UNAVAILABLE. Holds only values: no Resource, no `$type`, no binding (the table works like the
// loader function pointers of Image). CSV is not in the table: its rows are read and written with CSVText.
class TextValues {
public:
	// The values of XML are the element tree of the document: one Dictionary per element with these keys (the attributes as a
	// Dictionary, the children as an Array of elements and String texts, the text of the element joined).
	static constexpr const char *XML_KEY_NAME = "name";
	static constexpr const char *XML_KEY_ATTRIBUTES = "attributes";
	static constexpr const char *XML_KEY_CHILDREN = "children";
	static constexpr const char *XML_KEY_TEXT = "text";

	// The numbers of the TextFormat enums of the classes that accept a subset of these formats.
	enum Format {
		FORMAT_JSON,
		FORMAT_INI,
		FORMAT_CSV,
		FORMAT_XML,
		FORMAT_TOML,
		FORMAT_YAML,
		FORMAT_MAX,
	};

	// `p_indent` empty: the indentation of the Project Settings.
	typedef Error (*WriteFunction)(const Variant &p_values, const String &p_indent, String &r_text, String &r_error);
	typedef Error (*ReadFunction)(const String &p_text, Variant &r_values, String &r_error);

	// The last registration wins. Thread-safe.
	static void register_format(Format p_format, WriteFunction p_write, ReadFunction p_read);
	static void unregister_format(Format p_format);
	static void register_builtin_formats();
	static void clear_formats();
	static bool has_format(Format p_format);

	// ERR_UNAVAILABLE (with `r_error`) if no module implements the format.
	static Error write(Format p_format, const Variant &p_values, const String &p_indent, String &r_text, String &r_error);
	static Error read(Format p_format, const String &p_text, Variant &r_values, String &r_error);

	// Marks a tree of values read-only, with every Dictionary and Array in it: Dictionary.make_read_only() and
	// Array.make_read_only() mark only themselves. A branch that is read-only already is taken as done (the copies of a YAML alias).
	static void make_tree_read_only(const Variant &p_tree);

	// The indentation of the Project Settings (`filesystem/resources/text_formats/indent`).
	static String get_default_indent();

	// "JSON", "INI", ...; the number for a value outside the enum.
	static String get_name(Format p_format);
	// "json", "ini", ...; empty for FORMAT_MAX.
	static String get_extension(Format p_format);
	// FORMAT_MAX if the extension belongs to no format. Case-insensitive, a leading dot is ignored, "yml" is YAML.
	static Format get_format_for_extension(const String &p_extension);
};
