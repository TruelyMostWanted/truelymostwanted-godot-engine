/**************************************************************************/
/*  ron_editor_format.h                                                   */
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

#include "editor/data/editor_data_format.h"

// A RON file in the editor (#3192): its tree, and edits that change only their own place in the text. Comments, `0xFF`, the order
// and the indentation of everything beside it stay as they are written. A value with a mark is one cell of the docks.
class RONEditorFormat : public EditorDataFormat {
	GDCLASS(RONEditorFormat, EditorDataFormat);

public:
	virtual String get_format_name() const override { return "RON"; }
	virtual PackedStringArray get_file_endings() const override { return { "ron" }; }
	virtual bool nests() const override { return true; }
	virtual Variant get_tree(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Variant get_tree_from_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const override;
	virtual Ref<DataResult> check_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const override;
	virtual Ref<DataResult> read_file(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Ref<DataResult> write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Ref<Resource> create_options() const override;
	virtual Ref<DataResult> patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const override;
	virtual bool patch_rows(const String &p_text, const PackedStringArray &p_container, const LocalVector<RowPatch> &p_rows, const Ref<Resource> &p_options, String &r_text, String &r_message) const override;

	// `Fire(5)`, `None` and `b"..."` on one line; empty for a value that the docks show as before: a group of fields, a map, and
	// every value with one of them inside, such as `Fire((damage: 5))`.
	virtual String get_cell_text(const Variant &p_value) const override;
	// `choice`, `tuple`, `optional`, `character`, `range`, `big int` or `bytes`; empty for every other value, also for `None`.
	virtual String get_cell_type(const Variant &p_value) const override;
	// The value of the typed text, or the error with the message the docks show.
	virtual Ref<DataResult> parse_cell_text(const String &p_text) const override;
	virtual Ref<DataResult> read_values(const Variant &p_values, const Variant &p_type, const Ref<Resource> &p_options) const override;
};
