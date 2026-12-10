/**************************************************************************/
/*  editor_data_formats.h                                                 */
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

#include "core/object/object.h"
#include "editor/data/editor_data_format.h"

// The list of the formats the modules registered in the editor (#830). Serialize As, Deserialize From and the data docks ask it
// and never name a concrete format. A singleton of the editor, not in export templates.
class EditorDataFormats : public Object {
	GDCLASS(EditorDataFormats, Object);

	static EditorDataFormats *singleton;

	Vector<Ref<EditorDataFormat>> formats;

protected:
	static void _bind_methods();

public:
	static EditorDataFormats *get_singleton();

	// ERR_INVALID_PARAMETER: null, no name or no file ending. ERR_ALREADY_EXISTS: the name is taken.
	Error register_format(const Ref<EditorDataFormat> &p_format);
	bool unregister_format(const String &p_name);
	bool has_format(const String &p_name) const;
	Ref<EditorDataFormat> get_format(const String &p_name) const;
	TypedArray<EditorDataFormat> get_formats() const;
	// The formats for C++ callers (docks), in registration order.
	const Vector<Ref<EditorDataFormat>> &get_formats_list() const { return formats; }
	PackedStringArray get_format_names() const;
	// The format whose file ending matches `p_path`; null if none.
	Ref<EditorDataFormat> get_format_for_file(const String &p_path) const;
	// Filters for a file dialog: `*.json ; JSON`, one per format.
	PackedStringArray get_file_filters() const;
	// The filter of one format (`*.json ; JSON`); endings are trimmed of a leading dot.
	static String get_format_filter(const Ref<EditorDataFormat> &p_format);

	EditorDataFormats();
	~EditorDataFormats();
};
