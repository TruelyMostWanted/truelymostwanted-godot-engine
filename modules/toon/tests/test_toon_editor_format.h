/**************************************************************************/
/*  test_toon_editor_format.h                                             */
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

#ifdef TOOLS_ENABLED

#include "../editor/toon_editor_format.h"

#include "tests/test_macros.h"

namespace TestTOONEditorFormat {

TEST_CASE("[TOONEditorFormat] An edit is put into its place, the other lines stay") {
	Ref<TOONEditorFormat> format;
	format.instantiate();
	const Dictionary add = EditorDataFormat::make_edit(EditorDataFormat::ACTION_ADD_VALUE, PackedStringArray({ "tags" }), String(), "c");
	Ref<DataResult> result = format->edit_text("tags[2]:\n  - 1.50\n  - b\nmode: 1\n", add);
	CHECK(String(result->get_value()) == "tags[3]:\n  - 1.50\n  - b\n  - c\nmode: 1\n");

	const Dictionary set = EditorDataFormat::make_edit(EditorDataFormat::ACTION_SET_VALUE, PackedStringArray({ "items", "1", "price" }), String(), 90);
	result = format->edit_text("# Shop\nitems[2|]{id|price}:\n    sword|120\n    bow|80\n", set);
	CHECK(String(result->get_value()) == "# Shop\nitems[2|]{id|price}:\n    sword|120\n    bow|90\n");
}

} // namespace TestTOONEditorFormat

#endif // TOOLS_ENABLED
