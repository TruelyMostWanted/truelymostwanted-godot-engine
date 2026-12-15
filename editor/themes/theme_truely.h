/**************************************************************************/
/*  theme_truely.h                                                        */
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

#include "editor/themes/data_file_styles.h"
#include "editor/themes/editor_theme_manager.h"

// The Truely editor style (#894): the colors of the mock-ups of the data docks (wiki Planned-Version-0.3.3) for the whole editor.
// It is Modern with another palette: ThemeModern builds every style, and the three hooks below replace the colors it uses.
class ThemeTruely {
public:
	static constexpr const char *STYLE_NAME = "Truely";

	// The basic properties (base and accent color, contrast, corner radius, borders), before the config is generated.
	static void configure(EditorThemeManager::ThemeConfiguration &p_config);
	// The font colors, called by ThemeModern after it derived them.
	static void apply_text_colors(EditorThemeManager::ThemeConfiguration &p_config);
	// The surfaces, buttons and borders, called by ThemeModern after it derived them.
	static void apply_surface_colors(EditorThemeManager::ThemeConfiguration &p_config);
	// The colors of the data docks and dialogs in this theme.
	static DataFileStyles::Palette make_data_file_palette(const EditorThemeManager::ThemeConfiguration &p_config);
	static void populate_data_file_styles(const Ref<EditorTheme> &p_theme, EditorThemeManager::ThemeConfiguration &p_config);
};
