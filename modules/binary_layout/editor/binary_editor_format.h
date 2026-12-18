/**************************************************************************/
/*  binary_editor_format.h                                                */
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

// The binary layout file (`.bin`) in the editor (#879, #830): fixed-size records read and written with a BinaryLayout (the
// `layout` argument of the calls, class BinaryLayout) through BinaryRecordDeserializer and BinaryRecordSerializer. A binary file has
// no text: it gives no tree from a text and takes no text edits. `options` is a BinaryRecordOptions, null for the Project Settings.
class BinaryEditorFormat : public EditorDataFormat {
	GDCLASS(BinaryEditorFormat, EditorDataFormat);

public:
	virtual String get_format_name() const override { return "Binary"; }
	virtual PackedStringArray get_file_endings() const override;
	virtual bool nests() const override { return false; }
	virtual StringName get_layout_class() const override { return "BinaryLayout"; }
	virtual Ref<DataResult> write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Ref<DataResult> read_file(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Variant get_tree(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const override;
	virtual Ref<Resource> create_options() const override;
};
