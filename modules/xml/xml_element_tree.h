/**************************************************************************/
/*  xml_element_tree.h                                                    */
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
#include "core/variant/dictionary.h"

// The element tree of an XML document (#879): one Dictionary per element with the keys `TextValues::XML_KEY_*`: the tag name,
// the attributes (name -> String), the children in document order (an element or a text as String) and the text of the
// element. The Tree dock, the localization catalog and the settings files use it. Internal, not bound.
namespace XMLElementTree {

// The frame of a parsed text outside the elements, to write the text back like it was read.
struct Layout {
	bool known = false;
	String prolog; // Everything before the root element: declaration, comments, doctype.
	String epilog; // Everything after the root element: comments, the final line break.
	String indent; // The indentation of the first level (empty: no line breaks).
};

// ERR_PARSE_ERROR with the 1-based line; `r_error` starts with "Line <n>: ".
Error parse(const String &p_text, Dictionary &r_root, String &r_error, int &r_line, Layout *r_layout = nullptr);
// A new document with a declaration, one element per line; `p_indent` empty writes one line. ERR_INVALID_DATA for a tree that
// is no XML document. Without the children key of an element its text is written.
Error write(const Dictionary &p_root, const String &p_indent, String &r_text, String &r_error);
// Like write(), with the frame and the indentation of the parsed text.
Error write(const Dictionary &p_root, const Layout &p_layout, String &r_text, String &r_error);

} // namespace XMLElementTree
