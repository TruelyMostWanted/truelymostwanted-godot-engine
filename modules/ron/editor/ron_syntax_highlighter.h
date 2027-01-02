/**************************************************************************/
/*  ron_syntax_highlighter.h                                              */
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

#include "editor/script/syntax_highlighters.h"
#include "scene/resources/data_syntax_highlighter.h"

// The colors of a RON text: names of fields, groups and choices, texts over several lines, nested comments. Used by the Script
// tab and by every preview of the editor.
class RONSyntaxHighlighter : public DataLineStateSyntaxHighlighter {
	GDCLASS(RONSyntaxHighlighter, DataLineStateSyntaxHighlighter)

protected:
	virtual int _highlight_line(const String &p_line, int p_state, Dictionary &r_colors) const override;
};

class EditorRONSyntaxHighlighter : public EditorDataSyntaxHighlighter {
	GDCLASS(EditorRONSyntaxHighlighter, EditorDataSyntaxHighlighter)

public:
	virtual PackedStringArray _get_supported_languages() const override { return PackedStringArray{ "ron" }; }
	virtual String _get_name() const override { return TTR("RON"); }

	virtual Ref<EditorSyntaxHighlighter> _create() const override;

	// Called by the module at the editor level, in both directions.
	static void register_highlighters();
	static void unregister_highlighters();

	EditorRONSyntaxHighlighter() :
			EditorDataSyntaxHighlighter(DataTable::FORMAT_RON) {}
};
