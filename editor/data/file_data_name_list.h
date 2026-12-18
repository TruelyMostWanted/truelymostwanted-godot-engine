/**************************************************************************/
/*  file_data_name_list.h                                                 */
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

#include "scene/gui/tree.h"

// A list of the data docks with a name and a note per row: the files with their folder, the tables with their row count (#879).
// The name comes first: its column is as wide as the longest name. Only a name wider than the room is shortened in the middle,
// and shown in full again when there is room. The list has room for three whole rows and keeps the selected one in view.
class FileDataNameList : public Tree {
	GDCLASS(FileDataNameList, Tree);

	bool trims_notes = false;
	bool fit_queued = false;

	void _queue_fit();
	void _fit();
	void _fit_names();

protected:
	void _notification(int p_what);

public:
	// Adds a row below the last one. Column 0 is the name, column 1 the note.
	TreeItem *add_row(const String &p_name, const String &p_note);
	// The text of a file row: the name, marked when the file has unsaved changes.
	static String get_file_text(const String &p_path, bool p_unsaved);

	// With `p_trims_notes` a name takes the room of its note, which is shortened with an ellipsis; else the note stays whole.
	FileDataNameList(bool p_trims_notes = false);
};
