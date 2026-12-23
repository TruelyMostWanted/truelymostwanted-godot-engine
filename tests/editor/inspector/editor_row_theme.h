/**************************************************************************/
/*  editor_row_theme.h                                                    */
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

#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_theme.h"
#include "editor/themes/theme_modern.h"
#include "editor/themes/theme_truely.h"
#include "scene/resources/style_box_flat.h"

// The colors that a row of the inspector takes from the editor theme, without the fonts and icons of the whole theme.
struct EditorRowTheme {
	Ref<EditorTheme> theme;
	EditorThemeManager::ThemeConfiguration config;

	EditorRowTheme(const String &p_style, const Color &p_base_color, bool p_dark = true) {
		EditorSettings::get_singleton()->set_setting("interface/theme/style", p_style);
		EditorSettings::get_singleton()->set_setting("interface/theme/base_color", p_base_color);
		config.style = p_style;
		config.base_color = p_base_color;
		config.contrast = p_dark ? 0.3 : -0.06;
		config.dark_theme = p_dark;
		config.dark_icon_and_font = p_dark;
		if (p_style == ThemeTruely::STYLE_NAME) {
			ThemeTruely::configure(config);
		}
		theme.instantiate();
		ThemeModern::populate_shared_styles(theme, config);

		// As in ThemeModern::populate_standard_styles() and populate_editor_styles().
		Ref<StyleBoxFlat> box;
		box.instantiate();
		box->set_bg_color(config.surface_lower_color);
		theme->set_stylebox("child_bg", "EditorProperty", box);
		theme->set_stylebox("label_bg", "EditorSpinSlider", box->duplicate());
		theme->set_color("label_color", "EditorSpinSlider", config.font_color);
		theme->set_color("read_only_label_color", "EditorSpinSlider", config.font_readonly_color);
		theme->set_color("font_color", "LineEdit", config.font_color);
		theme->set_color("font_uneditable_color", "LineEdit", config.font_readonly_color);
		theme->set_color("font_color", "Button", config.font_color);
		theme->set_color("font_focus_color", "Button", config.font_focus_color);
		theme->set_color("font_pressed_color", "Button", config.font_pressed_color);
		theme->set_color("font_hover_pressed_color", "Button", config.font_hover_pressed_color);
		theme->set_color("font_disabled_color", "Button", config.font_disabled_color);
		theme->set_color("icon_normal_color", "Button", config.icon_normal_color);
		theme->set_color("icon_focus_color", "Button", config.icon_focus_color);
		theme->set_color("icon_pressed_color", "Button", config.icon_pressed_color);
		theme->set_color("icon_hover_pressed_color", "Button", config.icon_pressed_color);
		theme->set_color("icon_disabled_color", "Button", config.icon_disabled_color);
	}

	// Whether a color on its background looks like the one of the mockup. Nobody sees a difference of 3 in 255.
	static bool looks_like(const Color &p_background, const Color &p_color, const char *p_expected) {
		const Color seen = p_background.blend(p_color);
		const Color expected = Color::html(p_expected);
		const float tolerance = 3.5 / 255.0;
		return Math::abs(seen.r - expected.r) < tolerance && Math::abs(seen.g - expected.g) < tolerance && Math::abs(seen.b - expected.b) < tolerance;
	}
};

#endif // TOOLS_ENABLED
