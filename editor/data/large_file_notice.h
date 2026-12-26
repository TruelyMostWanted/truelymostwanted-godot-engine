/**************************************************************************/
/*  large_file_notice.h                                                   */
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

#include "scene/gui/panel_container.h"

class Button;
class HBoxContainer;
class RichTextLabel;
class TextureRect;

// The notice of the Script tab for a data file above the size limit of its format (#919, `script-tab-notice.png`). It stands in
// the place of the text, which is not read until "Open as text anyway" is pressed. CSV and JSON files also open in the Tables
// dock; the other formats open only as text.
class LargeFileNotice : public PanelContainer {
	GDCLASS(LargeFileNotice, PanelContainer);

public:
	enum State {
		STATE_TABLE, // The file is open in the Tables dock too.
		STATE_TEXT_ONLY, // The format has no pages in the Tables dock.
		STATE_LOADING, // The text loads after this state is on the screen.
		STATE_CHANGED, // The dock has unsaved changes: the text waits.
	};

private:
	String path;
	Callable open_request; // Loads the text; may free this notice.
	State state = STATE_TEXT_ONLY;

	TextureRect *icon = nullptr;
	RichTextLabel *text = nullptr;
	HBoxContainer *buttons = nullptr;
	Button *dock_button = nullptr;
	Button *text_button = nullptr;

	void _update();
	void _link_clicked(const Variant &p_setting);
	void _dock_pressed();
	void _text_pressed();
	void _loading_drawn();

protected:
	void _notification(int p_what);

public:
	// A data file whose text is above the limit of its format. Asks the size only, never reads the file. False for Markdown,
	// for files without a text (binary, SQLite) and for files that load as something else (translations, catalogs).
	static bool is_needed(const String &p_path);
	// Shows the file in the Tables dock without reading its text.
	static void show_in_tables_dock(const String &p_path);

	// `p_open_request` is called, without arguments, to load the text.
	void set_file(const String &p_path, const Callable &p_open_request);
	// Reads the size, the limit and the unsaved changes again; nothing while the text loads.
	void refresh();
	void focus_main_button();
	State get_state() const { return state; }

	LargeFileNotice();
};
