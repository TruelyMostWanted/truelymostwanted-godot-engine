/**************************************************************************/
/*  file_data_mode_switch.h                                               */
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

#include "editor/data/editor_data_document.h"
#include "scene/gui/panel_container.h"

class Button;

// The two-part button "View Mode | Edit Mode" at the left of the toolbar of a data dock (mock-up `modes.png`). It shows and sets
// the mode of the EditorDataDocument of the file the dock has open. The mode belongs to the file, so the switch of every dock
// shows the same part. Pressing Edit Mode asks the document; it refuses while the text has an error (a toast says why).
class FileDataModeSwitch : public PanelContainer {
	GDCLASS(FileDataModeSwitch, PanelContainer);

	Button *view_button = nullptr;
	Button *edit_button = nullptr;
	Ref<EditorDataDocument> document;
	StringName dock; // `edited_in` of the document while this dock edits.
	String unavailable_note;
	// A file without a document whose modes the dock keeps, see set_owner_mode().
	Callable owner_changed;
	bool owner_edit = false;
	String owner_note;

	void _update();
	void _view_pressed();
	void _edit_pressed();
	void _mode_changed(int p_mode) { _update(); }

public:
	// The document the switch controls (null: the switch is hidden, as for SQLite and binary files). `p_dock` names this dock
	// (EditorDataDocument::tables_dock() or tree_dock()).
	void set_document(const Ref<EditorDataDocument> &p_document, const StringName &p_dock);
	Ref<EditorDataDocument> get_document() const { return document; }
	// A file without a document that the dock edits (above the document limit): both parts are disabled and show `p_note`.
	// An empty note clears it. Shown with the dock in Edit Mode.
	void set_unavailable(const String &p_note);

	// A file without a document that has both modes (a Parquet file): the dock keeps the mode, `p_changed` gets the pressed one
	// (true: Edit Mode). With `p_edit_note` Edit Mode is disabled and shows the note. An invalid Callable ends it.
	void set_owner_mode(const Callable &p_changed, bool p_edit = false, const String &p_edit_note = String());

	FileDataModeSwitch();
};
