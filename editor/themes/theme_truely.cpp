/**************************************************************************/
/*  theme_truely.cpp                                                      */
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

#include "theme_truely.h"

#include "editor/themes/data_file_styles.h"
#include "editor/themes/editor_scale.h"

// The values are the CSS colors of the mock-ups (`mock-src/gen.py`), named by their role.
namespace {
const Color BACKGROUND = Color::html("1d2229"); // body, inputs
const Color TITLE = Color::html("21262e"); // .title, .status
const Color HEAD = Color::html("252a33"); // .head, .tool
const Color TABLE_HEADER = Color::html("232831"); // th
const Color PANEL = Color::html("2a303b"); // .dock
const Color POPUP = Color::html("2f3541"); // .menu
const Color BUTTON = Color::html("363d4a"); // .btn
const Color ACCENT = Color::html("3d6fc4"); // .btn.pri
const Color SELECTION = Color::html("3a4a66"); // .item.on
const Color BORDER = Color::html("171b21");
const Color ROW_LINE = Color::html("1f242c"); // td
const Color ROW_ALT = Color::html("272d37"); // tr:nth-child(even)
const Color TEXT = Color::html("cdd3de");
const Color TEXT_STRONG = Color::html("e6e9ef");
const Color TEXT_LABEL = Color::html("aeb6c4");
// The mock-up tones of small text, lightened to a contrast of at least 4.5 on every panel (#881).
const Color TEXT_DIM = Color::html("98a1b0");
const Color TEXT_HINT = Color::html("949dac");
const Color TEXT_DISABLED = Color::html("6f7888");
} //namespace

void ThemeTruely::configure(EditorThemeManager::ThemeConfiguration &p_config) {
	p_config.base_color = PANEL;
	p_config.accent_color = ACCENT;
	// With this contrast Modern's surface ladder lands close to the mock-up steps; apply_surface_colors() sets them exactly.
	p_config.contrast = 0.18;
	p_config.corner_radius = 3;
	p_config.border_width = MAX(1, int(EDSCALE));
	p_config.draw_extra_borders = false;
	// A dark style: the colors of the mock-ups do not change with the preset.
	p_config.dark_theme = true;
	p_config.dark_icon_and_font = true;
}

void ThemeTruely::apply_text_colors(EditorThemeManager::ThemeConfiguration &p_config) {
	p_config.font_color = TEXT;
	p_config.font_secondary_color = TEXT_DIM;
	p_config.font_focus_color = TEXT_STRONG;
	p_config.font_hover_color = TEXT_STRONG;
	p_config.font_pressed_color = TEXT_STRONG;
	p_config.font_hover_pressed_color = Color(1, 1, 1);
	p_config.font_disabled_color = TEXT_DISABLED;
	// Read-only text (a locked script) is dimmed through the alpha, as in the mock-up and in Classic.
	p_config.font_readonly_color = Color(TEXT.r, TEXT.g, TEXT.b, 0.65);
	p_config.font_placeholder_color = TEXT_HINT;
}

void ThemeTruely::apply_surface_colors(EditorThemeManager::ThemeConfiguration &p_config) {
	p_config.surface_popup_color = POPUP;
	p_config.surface_lowest_color = BACKGROUND;
	p_config.surface_lower_color = TITLE;
	p_config.surface_low_color = HEAD;
	p_config.surface_base_color = PANEL;
	p_config.surface_high_color = BUTTON;
	// The mock-ups have no lighter steps: the next ones continue the ladder.
	p_config.surface_higher_color = BUTTON.lightened(0.08);
	p_config.surface_highest_color = BUTTON.lightened(0.16);

	p_config.button_normal_color = BUTTON;
	p_config.button_hover_color = BUTTON.lightened(0.1);
	p_config.button_pressed_color = BUTTON.darkened(0.12);
	p_config.button_disabled_color = BUTTON.darkened(0.2);
	p_config.button_border_normal_color = BORDER;
	p_config.button_border_hover_color = BORDER;
	p_config.button_border_pressed_color = BORDER;
	p_config.flat_button_hover_color = BUTTON;
	p_config.flat_button_pressed_color = TITLE;
	p_config.flat_button_hover_pressed_color = TITLE;

	p_config.selection_color = SELECTION;
	p_config.disabled_border_color = BORDER;
}

DataFileStyles::Palette ThemeTruely::make_data_file_palette(const EditorThemeManager::ThemeConfiguration &p_config) {
	DataFileStyles::Palette palette;
	palette.panel = PANEL;
	palette.title = TITLE;
	palette.head = HEAD;
	palette.table_header = TABLE_HEADER;
	palette.button = BUTTON;
	palette.primary = ACCENT;
	palette.primary_text = Color(1, 1, 1);
	palette.input = BACKGROUND;
	palette.selected = SELECTION;
	palette.border = BORDER;
	palette.text = TEXT;
	palette.text_strong = TEXT_STRONG;
	palette.text_head = TEXT_LABEL;
	palette.text_dim = TEXT_DIM;
	palette.text_faint = TEXT_HINT;
	palette.number = Color::html("a5d6a7"); // td.num
	palette.row_alt = ROW_ALT;
	palette.row_line = ROW_LINE;
	palette.type_name = Color::html("7fa0d8"); // th small
	palette.warning_text = Color::html("e0a458");
	palette.accent = ACCENT;
	palette.notice_background = Color::html("4a3d1f"); // .bar
	palette.notice_text = Color::html("ffd98a");
	palette.bad_background = Color::html("5a2a2e"); // td.bad
	palette.bad_text = Color::html("ffb4b4");
	palette.radius = 3;
	// The mock-up tones, lightened as far as the selected row needs (#879): every text reads with 4.5 there, too.
	const Color white(1, 1, 1);
	palette.text_head = DataFileStyles::make_readable(palette, palette.text_head, white, DataFileStyles::MIN_CONTRAST);
	palette.text_dim = DataFileStyles::make_readable(palette, palette.text_dim, white, DataFileStyles::MIN_CONTRAST);
	palette.type_name = DataFileStyles::make_readable(palette, palette.type_name, white, DataFileStyles::MIN_CONTRAST);
	palette.text_faint = DataFileStyles::make_readable(palette, palette.text_faint, white, DataFileStyles::MIN_FAINT_CONTRAST);
	return palette;
}

void ThemeTruely::populate_data_file_styles(const Ref<EditorTheme> &p_theme, EditorThemeManager::ThemeConfiguration &p_config) {
	DataFileStyles::populate(p_theme, p_config, make_data_file_palette(p_config));
}
