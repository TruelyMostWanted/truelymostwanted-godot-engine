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
#include "core/templates/local_vector.h"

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
	// The same, shared and read-only (EditorDataFormat::get_shared_tree()).
	static Variant get_shared_tree(const String &p_format, const String &p_text, const Ref<Resource> &p_options);
	// The own reader of the tree of a format, for one whose Deserializer gives less than the whole file: TOML gives a file with one
	// `[[items]]` list as that list, without its name. Null takes it away.
	typedef Ref<DataResult> (*TreeReader)(const String &p_text);
	static void set_tree_reader(const String &p_format, TreeReader p_reader);
	// The error of a text with its line, or OK; without a value.
	static Ref<DataResult> check_text(const String &p_format, const String &p_text, const Ref<Resource> &p_options);
	static Variant get_tree(const String &p_format, const String &p_path, const Ref<Resource> &p_options);
	static Ref<Resource> create_options(const String &p_format);
	// How a format writes comments: the lines that are no data. `#` for TOML and YAML, `;` and `#` for INI, `;` for a ConfigFile,
	// `<!-- -->` (also over several lines) for XML.
	enum CommentStyle {
		COMMENTS_HASH,
		COMMENTS_INI,
		COMMENTS_SEMICOLON,
		COMMENTS_XML,
	};

	// The text written again from the edited tree (`p_new`) with the comment lines, blank lines and the lines of the text before
	// the edit (`p_old`) that the edit did not change: a line of the old text that reads the same as a new line stays as it was
	// written (spaces, quotes, comment after the value), and the comment lines above it move with it. With `p_reindent` (YAML) a
	// kept line takes the indentation of the new line. Empty without a line to keep.
	static String merge_lines(const String &p_old, const String &p_new, CommentStyle p_style, bool p_reindent);
	// rewrite() followed by merge_lines(). The merged text is used only if it reads as the rewritten text; else the rewritten text
	// is the value of the result and the result has a warning that the text was written again.
	static Ref<DataResult> rewrite_keeping(const String &p_format, const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, CommentStyle p_style, bool p_reindent);

	// The records (a child of the container at `p_container`) that the edits belong to: [first, last] edit of each, in order. False
	// when an edit is none of a record.
	static bool group_by_record(const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, LocalVector<Vector2i> &r_groups);
	// Text to tree, the edits, tree to text. The value of the result is the new text. `p_tree`: the shared tree of the text,
	// for a caller whose `p_options` are only for the writing.
	static Ref<DataResult> rewrite(const String &p_format, const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, const Variant &p_tree = Variant());
};
