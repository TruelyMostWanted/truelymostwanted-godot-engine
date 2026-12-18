/**************************************************************************/
/*  data_file_styles.h                                                    */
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

#include "editor/themes/editor_theme_manager.h"

// The styling of the data file docks, dialogs and popups (#893): the theme type "FileData" with the palette colors, and the type
// variations the controls of those docks use (FileDataButton, FileDataLineEdit, ...). Modern, Classic and Truely each fill a
// palette from their own colors and call populate(), so the controls hold no color, stylebox or constant of their own.
class DataFileStyles {
public:
	struct Palette {
		Color panel; // The dock and dialog body.
		Color title; // The title bar, the status line.
		Color head; // The header bar of a list, the toolbar.
		Color table_header; // The column titles of a table.
		Color button;
		Color primary; // The main button, the active mode.
		Color primary_text;
		Color input;
		Color selected; // The selected list item.
		Color border;
		Color text;
		Color text_strong;
		Color text_head;
		Color text_dim;
		Color text_faint;
		Color number;
		Color row_alt;
		Color row_line;
		Color type_name; // The declared type in a column title.
		Color warning_text;
		Color accent; // A pending cell.
		Color notice_background; // The lock bar.
		Color notice_text;
		Color bad_background;
		Color bad_text;
		int radius = 3;
	};

	static constexpr float MIN_CONTRAST = 4.5f; // Of a text on its surface (WCAG AA).
	static constexpr float MIN_FAINT_CONTRAST = 3.0f; // Of placeholders and disabled items.
	// The contrast of a text color on the surface of the docks where it is lowest.
	static float get_lowest_contrast(const Palette &p_palette, const Color &p_text);
	// The text color, moved toward `p_limit` (black or white) only as far as it needs to reach `p_contrast` on every surface.
	static Color make_readable(const Palette &p_palette, const Color &p_text, const Color &p_limit, float p_contrast);

	// Fills the colors every theme derives the same way from the configuration (text, states); the caller sets the surfaces first.
	static void fill_state_colors(Palette &r_palette, const EditorThemeManager::ThemeConfiguration &p_config);
	static void populate(const Ref<EditorTheme> &p_theme, const EditorThemeManager::ThemeConfiguration &p_config, const Palette &p_palette);
};
