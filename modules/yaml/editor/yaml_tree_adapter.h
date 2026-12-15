/**************************************************************************/
/*  yaml_tree_adapter.h                                                   */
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

#include "editor/data/data_tree_adapter.h"

// A YAML resource (#875, #871): the tree of its first document (#817). The text is parsed when it changed. A value edit
// replaces only the text of that value (#824, decision of 2026-12-15), so comments and the spelling of the rest stay; any
// other edit changes the tree in place and writes the whole text again (block style, final newline), and the notice says
// that comments are lost. A file with several documents takes only value edits that can be patched: a rewrite would drop
// the other documents. A text with an error shows its error and offers no edits.
class YAMLTreeAdapter : public DataTreeAdapter {
	GDCLASS(YAMLTreeAdapter, DataTreeAdapter);

	mutable String parsed_text;
	mutable bool parsed = false;
	mutable Variant root;
	mutable String error_message;
	mutable int document_count = 0;
	bool patching = false; // A value edit: _commit() leaves the text to the patch.

	void _parse() const;
	void _write_root();
	// The lines [r_from, r_to] of the block of p_path in the first document; false if a segment is not found.
	bool _find_block(const Vector<String> &p_lines, const PackedStringArray &p_path, int &r_from, int &r_to) const;
	Error _refuse_several_documents();

protected:
	virtual Variant _get_root() const override;
	virtual void _commit() override;
	virtual bool _reads_as_edited(const String &p_text) const override;

public:
	virtual String get_error_message() const override;
	// For a YAML resource; null for any other resource.
	static Ref<DataTreeAdapter> create(const Ref<Resource> &p_resource);

	virtual Error set_value(const PackedStringArray &p_path, const Variant &p_value) override;
	virtual Error set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin = PackedInt32Array()) override;
	virtual Error add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) override;
	virtual Error add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) override;
	virtual Error rename(const PackedStringArray &p_path, const String &p_key) override;
	virtual Error remove(const PackedStringArray &p_path) override;
	virtual Error move(const PackedStringArray &p_path, int p_index) override;
};
