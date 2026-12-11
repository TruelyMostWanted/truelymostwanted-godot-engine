/**************************************************************************/
/*  file_data_lock_bar.h                                                  */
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
class Label;

// The amber bar above a locked Script tab in Edit Mode (mock-up `modes.png`): "Edited in the Tree dock. Read-only here." and
// the button "Switch to View Mode". Hidden in View Mode.
class FileDataLockBar : public PanelContainer {
	GDCLASS(FileDataLockBar, PanelContainer);

	Label *note = nullptr;
	Button *switch_button = nullptr;
	Ref<EditorDataDocument> document;

	bool updating = false; // An override on self sends THEME_CHANGED again.
	void _update();
	void _switch_pressed();
	void _mode_changed(int p_mode) { _update(); }

protected:
	void _notification(int p_what);

public:
	void set_document(const Ref<EditorDataDocument> &p_document);

	FileDataLockBar();
};
