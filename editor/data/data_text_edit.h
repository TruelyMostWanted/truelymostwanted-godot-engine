/**************************************************************************/
/*  data_text_edit.h                                                      */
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

#include "core/io/data_result.h"
#include "core/io/resource.h"
#include "core/object/ref_counted.h"

// What the text formats of the editor share (#879): one edit applied to a plain tree, and the calls of a format that go through
// the module's own Deserializer, Serializer and Options (`<Prefix>Deserializer`, found by name in ClassDB). A format that has no
// text patch of its own (a TOML list, a CSV file) rewrites the text from the edited tree: the text outside the edit is then written
// by the serializer. Static, editor only.
class DataTextEdit {
public:
	struct Edit {
		String action;
		PackedStringArray path;
		String key;
		Variant value;
		int index = -1;
	};

	// The index of `p_segment` in an Array of `p_size` items, -1 if it is not one.
	static int index_of(const String &p_segment, int p_size);
	// The edit of the dictionary made by EditorDataFormat.make_edit(); false for a malformed one.
	static bool parse(const Dictionary &p_edit, Edit &r_edit);
	// Applies the edit to the tree in place (a replaced root goes to `r_tree`). OK, or the error: ERR_DOES_NOT_EXIST (path),
	// ERR_ALREADY_EXISTS (key), ERR_INVALID_PARAMETER (action or kind of container).
	static Error apply(Variant &r_tree, const Edit &p_edit);

	static constexpr int64_t MAX_PATCH_SIZE = 4 * 1024 * 1024; // Above this size a value is not patched in the text.
	static constexpr int MAX_VALUE_SPANS = 64; // Places a value edit tries at least in a text (#824).

	// The places of the value of `key` (`key: value` in YAML, `key = value` in TOML) in the lines `p_from_line` to `p_to_line` (-1: the end).
	static void find_key_value_spans(const String &p_text, const String &p_key, bool p_toml, int p_from_line, int p_to_line, Vector<Vector2i> &r_spans);
	// Puts `p_value_text` into the first span after which the text reads as `p_expected`; the text outside the span is not touched.
	static bool patch_value(const String &p_format, const String &p_text, const Vector<Vector2i> &p_spans, const String &p_value_text, const Variant &p_expected, const Ref<Resource> &p_options, String &r_text);

	// The calls of the format called `p_format` (`JSON`) of DataSerializeBackend.
	static Ref<DataResult> read_file(const String &p_format, const String &p_path, const Ref<Resource> &p_options);
	static Ref<DataResult> write_file(const String &p_format, const String &p_path, const Variant &p_values, const Ref<Resource> &p_options);
	// The text of plain values.
	static Ref<DataResult> write_text(const String &p_format, const Variant &p_values, const Ref<Resource> &p_options);
	// The tree of a text, null if it does not parse.
	static Variant get_tree_from_text(const String &p_format, const String &p_text, const Ref<Resource> &p_options);
	static Variant get_tree(const String &p_format, const String &p_path, const Ref<Resource> &p_options);
	static Ref<Resource> create_options(const String &p_format);
	// Text to tree, the edit, tree to text. The value of the result is the new text.
	static Ref<DataResult> rewrite(const String &p_format, const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options);
};
