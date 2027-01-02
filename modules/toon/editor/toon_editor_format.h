/**************************************************************************/
/*  toon_editor_format.h                                                  */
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

// The TOON file in the editor (#3191): the tree of a text, the plain values of a file and the text edits. A new value, a new name,
// a new or a removed row is put into its place, and the number in front of the rows follows. Any other edit writes the smallest
// entry around it again, in the separator and the indentation of the file, and keeps the comments in it.
// The number of rows is always checked here, whatever the Project Setting says: the text is where it is repaired.
class TOONEditorFormat : public EditorDataFormat {
	GDCLASS(TOONEditorFormat, EditorDataFormat);

public:
	// The tree of the whole file, for DataTextEdit (set_tree_reader()).
	static Ref<DataResult> read_tree(const String &p_text);

	virtual String get_format_name() const override { return "TOON"; }
	virtual PackedStringArray get_file_endings() const override;
	virtual bool nests() const override { return true; }
	virtual Ref<DataResult> write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Ref<DataResult> read_file(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Variant get_tree(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Variant get_tree_from_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const override;
	virtual Ref<DataResult> check_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const override;
	virtual Ref<Resource> create_options() const override;
	virtual Ref<DataResult> patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const override;
	virtual bool patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const override;
};
