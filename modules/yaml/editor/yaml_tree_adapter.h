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

// YAML as a plain TextFile (#875): the tree of one document. The text is parsed when it changed; an edit changes the tree in
// place and writes the whole text again (block style, final newline), so comments are lost and the notice says so. A text
// with an error or with several documents shows its error and offers no edits.
class YAMLTreeAdapter : public DataTreeAdapter {
	GDCLASS(YAMLTreeAdapter, DataTreeAdapter);

	mutable String parsed_text;
	mutable bool parsed = false;
	mutable Variant root;
	mutable String error_message;

	void _parse() const;

protected:
	virtual Variant _get_root() const override;
	virtual void _commit() override;

public:
	virtual String get_error_message() const override;
	// For a `.yaml` or `.yml` TextFile; null for any other resource.
	static Ref<DataTreeAdapter> create(const Ref<Resource> &p_resource);
};
