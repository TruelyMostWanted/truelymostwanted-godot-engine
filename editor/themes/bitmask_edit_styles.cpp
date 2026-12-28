/**************************************************************************/
/*  bitmask_edit_styles.cpp                                               */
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

#include "bitmask_edit_styles.h"

#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"

void BitmaskEditStyles::populate(const Ref<EditorTheme> &p_theme, const EditorThemeManager::ThemeConfiguration &p_config, const Ref<StyleBoxFlat> &p_focus_style) {
	// The accent color as in the layer cells of the inspector.
	const Color off_color = Color(p_config.accent_color, 0.2);
	const Color on_color = Color(p_config.accent_color, 0.75);
	const Ref<StyleBoxFlat> off_style = EditorThemeManager::make_flat_stylebox(off_color, 0, 0, 0, 0, 3);
	const Ref<StyleBoxFlat> mixed_style = off_style->duplicate();
	mixed_style->set_border_width_all(EDSCALE_RND(1));
	// With 1, the edge between border and background lies on pixel centers: the background is blended twice there.
	mixed_style->set_aa_size(0.9);
	// A border replaces the background, so its color contains the background.
	mixed_style->set_border_color(off_color.blend(p_config.mono_color * Color(1, 1, 1, 0.55)));

	p_theme->set_stylebox("off", "BitmaskEdit", off_style);
	p_theme->set_stylebox(SceneStringName(hover), "BitmaskEdit", EditorThemeManager::make_flat_stylebox(Color(p_config.accent_color, 0.35), 0, 0, 0, 0, 3));
	p_theme->set_stylebox("on", "BitmaskEdit", EditorThemeManager::make_flat_stylebox(on_color, 0, 0, 0, 0, 3));
	p_theme->set_stylebox("mixed", "BitmaskEdit", mixed_style);
	p_theme->set_stylebox("disabled", "BitmaskEdit", EditorThemeManager::make_flat_stylebox(Color(p_config.highlight_disabled_color, 0.2), 0, 0, 0, 0, 3));
	p_theme->set_stylebox("on_disabled", "BitmaskEdit", EditorThemeManager::make_flat_stylebox(Color(p_config.highlight_disabled_color, 0.6), 0, 0, 0, 0, 3));

	// The accent color alone has less than 3:1 contrast to a cell that is off in some themes, most of all in light ones.
	const Ref<StyleBoxFlat> focus_style = p_focus_style->duplicate();
	focus_style->set_border_color(p_config.accent_color.lerp(p_config.mono_color, 0.35));
	p_theme->set_stylebox("focus", "BitmaskEdit", focus_style);

	p_theme->set_icon("checked", "BitmaskEdit", p_theme->get_icon(SNAME("GuiChecked"), EditorStringName(EditorIcons)));
	p_theme->set_icon("checked_disabled", "BitmaskEdit", p_theme->get_icon(SNAME("GuiCheckedDisabled"), EditorStringName(EditorIcons)));
	p_theme->set_icon("unchecked", "BitmaskEdit", p_theme->get_icon(SNAME("GuiUnchecked"), EditorStringName(EditorIcons)));
	p_theme->set_icon("unchecked_disabled", "BitmaskEdit", p_theme->get_icon(SNAME("GuiUncheckedDisabled"), EditorStringName(EditorIcons)));
	p_theme->set_icon("indeterminate", "BitmaskEdit", p_theme->get_icon(SNAME("GuiIndeterminate"), EditorStringName(EditorIcons)));
	p_theme->set_icon("indeterminate_disabled", "BitmaskEdit", p_theme->get_icon(SNAME("GuiIndeterminateDisabled"), EditorStringName(EditorIcons)));

	// White, except where it has less than 3:1 contrast to the cell: light themes and light accent colors.
	const bool is_on_cell_light = p_config.base_color.blend(on_color).srgb_to_linear().get_luminance() > 0.3;
	p_theme->set_color(SceneStringName(font_color), "BitmaskEdit", p_config.font_color);
	p_theme->set_color("font_hover_color", "BitmaskEdit", p_config.font_hover_color);
	p_theme->set_color("font_on_color", "BitmaskEdit", is_on_cell_light ? Color(0.1, 0.1, 0.1) : Color(1, 1, 1));
	p_theme->set_color("font_disabled_color", "BitmaskEdit", p_config.font_disabled_color);

	p_theme->set_constant("cell_height", "BitmaskEdit", EDSCALE_RND(24));
	p_theme->set_constant("h_separation", "BitmaskEdit", EDSCALE_RND(2));
	p_theme->set_constant("v_separation", "BitmaskEdit", EDSCALE_RND(2));
	p_theme->set_constant("name_max_width", "BitmaskEdit", EDSCALE_RND(200));
}
