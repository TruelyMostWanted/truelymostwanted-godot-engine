/**************************************************************************/
/*  data_file_styles.cpp                                                  */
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

#include "data_file_styles.h"

#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"

static Ref<StyleBoxFlat> _box(const Color &p_color, int p_radius = 0, int p_margin_x = 0, int p_margin_y = 0) {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(p_color);
	box->set_corner_radius_all(EDSCALE_RND(p_radius));
	box->set_content_margin_individual(EDSCALE_RND(p_margin_x), EDSCALE_RND(p_margin_y), EDSCALE_RND(p_margin_x), EDSCALE_RND(p_margin_y));
	return box;
}

static Ref<StyleBoxFlat> _bordered_box(const Color &p_color, const Color &p_border, int p_radius, int p_margin_x = 0, int p_margin_y = 0) {
	Ref<StyleBoxFlat> box = _box(p_color, p_radius, p_margin_x, p_margin_y);
	box->set_border_color(p_border);
	box->set_border_width_all(EDSCALE_RND(1));
	return box;
}

static Color _faded(const Color &p_color, float p_alpha) {
	return Color(p_color.r, p_color.g, p_color.b, p_color.a * p_alpha);
}

// The WCAG contrast ratio of two colors.
static float _contrast(const Color &p_a, const Color &p_b) {
	const float a = p_a.srgb_to_linear().get_luminance();
	const float b = p_b.srgb_to_linear().get_luminance();
	return (MAX(a, b) + 0.05f) / (MIN(a, b) + 0.05f);
}

// Black or white text on a filled surface, whichever reads better.
static Color _text_on(const Color &p_fill) {
	return _contrast(p_fill, Color(1, 1, 1)) >= _contrast(p_fill, Color(0, 0, 0)) ? Color(1, 1, 1) : Color(0, 0, 0);
}

float DataFileStyles::get_lowest_contrast(const Palette &p_palette, const Color &p_text) {
	float lowest = 21.0f;
	for (const Color &surface : { p_palette.panel, p_palette.head, p_palette.table_header, p_palette.input, p_palette.row_alt, p_palette.selected }) {
		const Color background = p_palette.panel.blend(surface);
		lowest = MIN(lowest, _contrast(background.blend(p_text), background));
	}
	return lowest;
}

// The text color, moved toward black or white (`p_limit`) only as far as it needs to reach the contrast on every surface.
Color DataFileStyles::make_readable(const Palette &p_palette, const Color &p_text, const Color &p_limit, float p_contrast) {
	for (int i = 0; i < 20; i++) {
		const Color text = p_text.lerp(p_limit, i / 20.0f);
		if (get_lowest_contrast(p_palette, text) >= p_contrast) {
			return text;
		}
	}
	return p_limit;
}

void DataFileStyles::fill_state_colors(Palette &r_palette, const EditorThemeManager::ThemeConfiguration &p_config) {
	r_palette.primary = p_config.accent_color;
	r_palette.primary_text = _text_on(r_palette.primary);
	// Every text tone derives from the main font color of the theme, which is light on dark surfaces and dark on light ones.
	// Classic uses the accent as the pressed color, so that one cannot be used.
	r_palette.text = p_config.font_color;
	r_palette.text_strong = p_config.font_hover_color;
	// The selection is as close to the accent as the text allows.
	for (int weight = 35; weight >= 10; weight -= 5) {
		r_palette.selected = r_palette.panel.lerp(p_config.accent_color, weight / 100.0f);
		if (_contrast(r_palette.selected.blend(r_palette.text), r_palette.selected) >= MIN_CONTRAST) {
			break;
		}
	}
	// Every tone stays readable on every surface, also on the selected row (#879).
	const Color limit = p_config.mono_color_font;
	r_palette.text_dim = make_readable(r_palette, p_config.font_secondary_color, limit, MIN_CONTRAST);
	r_palette.text_head = make_readable(r_palette, r_palette.text_dim.lerp(p_config.font_color, 0.5), limit, MIN_CONTRAST);
	// Faint text (placeholders, disabled items): at least half of the font color.
	r_palette.text_faint = p_config.font_disabled_color;
	r_palette.text_faint.a = MAX(r_palette.text_faint.a, 0.5f);
	r_palette.text_faint = make_readable(r_palette, r_palette.text_faint, limit, MIN_FAINT_CONTRAST);
	r_palette.number = make_readable(r_palette, p_config.success_color, limit, MIN_CONTRAST);
	r_palette.type_name = make_readable(r_palette, p_config.accent_color.lerp(p_config.font_color, 0.35), limit, MIN_CONTRAST);
	r_palette.warning_text = p_config.warning_color;
	r_palette.accent = p_config.accent_color;
	r_palette.notice_background = p_config.warning_color.lerp(r_palette.panel, 0.75);
	r_palette.notice_text = p_config.warning_color;
	r_palette.bad_background = p_config.error_color.lerp(r_palette.panel, 0.7);
	r_palette.bad_text = p_config.error_color;
	r_palette.row_line = r_palette.border.lerp(r_palette.panel, 0.5);
	r_palette.radius = p_config.corner_radius;
}

void DataFileStyles::populate(const Ref<EditorTheme> &p_theme, const EditorThemeManager::ThemeConfiguration &p_config, const Palette &p) {
	const StringName file_data = SNAME("FileData");
	const Color clear(0, 0, 0, 0);
	const int radius = p.radius;

	// The palette, for the code that draws or colors single items (cells, list entries).
	{
		const HashMap<StringName, Color> colors = {
			{ "panel", p.panel }, { "title", p.title }, { "head", p.head }, { "table_header", p.table_header }, { "button", p.button },
			{ "primary", p.primary }, { "primary_text", p.primary_text }, { "input", p.input }, { "selected", p.selected },
			{ "border", p.border }, { "text", p.text }, { "text_strong", p.text_strong }, { "text_head", p.text_head },
			{ "text_dim", p.text_dim }, { "text_faint", p.text_faint }, { "number", p.number }, { "row_alt", p.row_alt },
			{ "row_line", p.row_line }, { "type_name", p.type_name }, { "warning_text", p.warning_text }, { "accent", p.accent },
			{ "notice_background", p.notice_background }, { "notice_text", p.notice_text }, { "bad_background", p.bad_background },
			{ "bad_text", p.bad_text }
		};
		for (const KeyValue<StringName, Color> &kv : colors) {
			p_theme->set_color(kv.key, file_data, kv.value);
		}
	}

	// The marks of the file kinds in the Files list and of a table in the Tables list: one color per format, the same in every theme.
	{
		const HashMap<StringName, Color> kinds = {
			{ "file_json", Color::html("e5c07b") }, { "file_ini", Color::html("98c379") }, { "file_csv", Color::html("56b6c2") },
			{ "file_xml", Color::html("e06c75") }, { "file_yaml", Color::html("c678dd") }, { "file_toml", Color::html("d19a66") },
			{ "file_toon", Color::html("b8e04c") }, { "file_ron", Color::html("f78fb3") },
			{ "file_db", Color::html("61afef") }, { "file_table", Color::html("8d96a5") }, { "file_binary", Color::html("abb2bf") }
		};
		for (const KeyValue<StringName, Color> &kv : kinds) {
			p_theme->set_color(kv.key, file_data, kv.value);
		}
	}

	const int font_size = p_theme->get_default_font_size();
	const int small_size = MAX(font_size - int(EDSCALE_RND(1)), 1);

	// The colors of the file kinds and node kinds in the lists of the Tree dock (`tree-dock-edit.png`): one square per kind.
	for (const KeyValue<StringName, Color> &kv : HashMap<StringName, Color>{
				 { "kind_ini", Color::html("98c379") }, { "kind_json", Color::html("e5c07b") }, { "kind_xml", Color::html("e06c75") },
				 { "kind_toml", Color::html("d19a66") }, { "kind_toon", Color::html("b8e04c") }, { "kind_ron", Color::html("f78fb3") },
				 { "kind_yaml", Color::html("c678dd") }, { "kind_object", Color::html("699ce8") },
				 { "kind_list", Color::html("c678dd") } }) {
		p_theme->set_color(kv.key, file_data, kv.value);
	}

	// Labels.
	{
		const struct {
			const char *name;
			Color color;
			int size;
		} labels[] = {
			{ "FileDataLabel", p.text, 0 },
			{ "FileDataStrongLabel", p.text_strong, 0 },
			{ "FileDataTitleLabel", p.text_strong, font_size + int(EDSCALE_RND(1)) },
			{ "FileDataHeadLabel", p.text_head, 0 },
			{ "FileDataSmallHeadLabel", p.text_head, small_size },
			{ "FileDataDimLabel", p.text_dim, 0 },
			{ "FileDataSmallDimLabel", p.text_dim, small_size },
			{ "FileDataFaintLabel", p.text_faint, 0 },
			{ "FileDataTypeLabel", p.type_name, 0 },
			{ "FileDataWarningLabel", p.warning_text, 0 },
			{ "FileDataNoticeLabel", p.notice_text, 0 },
			{ "FileDataBadLabel", p.bad_text, 0 },
		};
		for (const auto &label : labels) {
			p_theme->set_type_variation(label.name, "Label");
			p_theme->set_color("font_color", label.name, label.color);
			if (label.size > 0) {
				p_theme->set_font_size("font_size", label.name, label.size);
			}
		}
		p_theme->set_type_variation("FileDataCheckBox", "CheckBox");
		p_theme->set_color("font_color", "FileDataCheckBox", p.text_strong);
		p_theme->set_color("font_hover_color", "FileDataCheckBox", p.text_strong);
		p_theme->set_color("font_pressed_color", "FileDataCheckBox", p.text_strong);
		p_theme->set_color("font_hover_pressed_color", "FileDataCheckBox", p.text_strong);
	}

	// Buttons: flat, the main button in the accent color, the flat tab button, the buttons of the mode switch and the lock bar.
	{
		const struct {
			const char *name;
			Color fill;
			Color font;
			Color pressed_fill;
			Color pressed_font;
		} buttons[] = {
			{ "FileDataButton", p.button, p.text_strong, p.button.darkened(0.12), p.text_strong },
			{ "FileDataPrimaryButton", p.primary, p.primary_text, p.primary.darkened(0.12), p.primary_text },
			{ "FileDataFlatButton", clear, p.text_head, clear.darkened(0.12), p.text_head },
			{ "FileDataTabButton", clear, p.text_dim, p.title, p.text_strong },
			{ "FileDataModeButton", p.button, p.text_strong, p.button, p.text_strong },
			{ "FileDataActiveModeButton", p.primary, p.primary_text, p.primary, p.primary_text },
			{ "FileDataNoticeButton", p.button, p.text_strong, p.button.darkened(0.12), p.text_strong },
			{ "FileDataNoticePrimaryButton", p.primary, p.primary_text, p.primary.darkened(0.12), p.primary_text },
		};
		for (const auto &button : buttons) {
			const StringName name = button.name;
			const bool mode = String(button.name).contains("Mode");
			const bool wide = mode || String(button.name).contains("Notice"); // The large-file notice (#919).
			const int margin_x = wide ? 10 : 7;
			const int margin_y = wide ? 4 : 3;
			const int box_radius = mode ? 0 : radius;
			p_theme->set_type_variation(name, "Button");
			p_theme->set_stylebox("normal", name, _box(button.fill, box_radius, margin_x, margin_y));
			p_theme->set_stylebox("hover", name, _box(mode ? button.fill : button.fill.lightened(0.12), box_radius, margin_x, margin_y));
			p_theme->set_stylebox("pressed", name, _box(button.pressed_fill, box_radius, margin_x, margin_y));
			p_theme->set_stylebox("hover_pressed", name, _box(button.pressed_fill, box_radius, margin_x, margin_y));
			p_theme->set_stylebox("focus", name, _box(clear, box_radius, margin_x, margin_y));
			// Both mode buttons get the same gray while they are off, also the active one. It is opaque: the frame lies behind them.
			const Color disabled_fill = mode ? p.head.lerp(p.button, 0.38) : _faded(button.fill, 0.38);
			const Color disabled_font = _faded(mode ? p.text_strong : button.font, 0.38);
			p_theme->set_stylebox("disabled", name, _box(disabled_fill, box_radius, margin_x, margin_y));
			for (const char *color : { "font_color", "font_hover_color", "font_focus_color", "icon_normal_color", "icon_hover_color" }) {
				p_theme->set_color(color, name, button.font);
			}
			for (const char *color : { "font_pressed_color", "font_hover_pressed_color", "icon_pressed_color", "icon_hover_pressed_color" }) {
				p_theme->set_color(color, name, button.pressed_font);
			}
			p_theme->set_color("font_disabled_color", name, disabled_font);
			p_theme->set_color("icon_disabled_color", name, disabled_font);
			if (!mode) {
				p_theme->set_constant("h_separation", name, EDSCALE_RND(4));
			}
		}
		// The tab button shows its selected state with the title bar color; the others do not toggle.
		p_theme->set_stylebox("pressed", "FileDataTabButton", _box(p.title, radius, 10, 3));
		p_theme->set_stylebox("hover_pressed", "FileDataTabButton", _box(p.title, radius, 10, 3));
		p_theme->set_stylebox("normal", "FileDataTabButton", _box(clear, radius, 10, 3));
		p_theme->set_stylebox("hover", "FileDataTabButton", _box(clear, radius, 10, 3));
		p_theme->set_stylebox("focus", "FileDataTabButton", _box(clear, radius, 10, 3));
		p_theme->set_stylebox("disabled", "FileDataTabButton", _box(clear, radius, 10, 3));
		p_theme->set_stylebox("hover", "FileDataFlatButton", _box(p.button, radius, 7, 3));
		p_theme->set_stylebox("pressed", "FileDataFlatButton", _box(p.button.darkened(0.12), radius, 7, 3));
		p_theme->set_stylebox("hover_pressed", "FileDataFlatButton", _box(p.button.darkened(0.12), radius, 7, 3));
	}

	// Inputs.
	{
		p_theme->set_type_variation("FileDataLineEdit", "LineEdit");
		for (const char *name : { "normal", "focus", "read_only" }) {
			p_theme->set_stylebox(name, "FileDataLineEdit", _box(p.input, radius, 8, 4));
		}
		p_theme->set_color("font_color", "FileDataLineEdit", p.text_strong);
		p_theme->set_color("font_uneditable_color", "FileDataLineEdit", p.text_strong);
		p_theme->set_color("font_placeholder_color", "FileDataLineEdit", p.text_faint);
		p_theme->set_color("font_selected_color", "FileDataLineEdit", p.text_strong);
		// A field that is locked for a while, not one that only shows a text.
		p_theme->set_type_variation("FileDataLockableLineEdit", "FileDataLineEdit");
		p_theme->set_color("font_uneditable_color", "FileDataLockableLineEdit", p.text_faint);

		p_theme->set_type_variation("FileDataOptionButton", "OptionButton");
		p_theme->set_stylebox("normal", "FileDataOptionButton", _box(p.input, radius, 8, 4));
		p_theme->set_stylebox("hover", "FileDataOptionButton", _box(p.input.lightened(0.08), radius, 8, 4));
		for (const char *name : { "pressed", "hover_pressed", "focus", "disabled" }) {
			p_theme->set_stylebox(name, "FileDataOptionButton", _box(p.input, radius, 8, 4));
		}
		for (const char *name : { "font_color", "font_hover_color", "font_pressed_color", "font_hover_pressed_color", "font_focus_color" }) {
			p_theme->set_color(name, "FileDataOptionButton", p.text);
		}
		p_theme->set_color("font_disabled_color", "FileDataOptionButton", p.text_faint);

		p_theme->set_type_variation("FileDataQueryEdit", "CodeEdit");
		p_theme->set_stylebox("normal", "FileDataQueryEdit", _box(p.input, 0, 10, 8));
		p_theme->set_stylebox("focus", "FileDataQueryEdit", _box(p.input, 0, 10, 8));
		p_theme->set_color("font_color", "FileDataQueryEdit", p.text);
		p_theme->set_color("background_color", "FileDataQueryEdit", p.input);
		p_theme->set_font("font", "FileDataQueryEdit", p_theme->get_font(SNAME("source"), EditorStringName(EditorFonts)));
		p_theme->set_font_size("font_size", "FileDataQueryEdit", p_theme->get_font_size(SNAME("source_size"), EditorStringName(EditorFonts)));
	}

	// Lists and tables.
	{
		// The list of databases and tables; the column editor of a new table (input panel behind it); the table of a dialog.
		const struct {
			const char *name;
			Color panel;
			int separation_v;
			int separation_h;
			int margin_x;
			int title_margin_x;
			int title_margin_y;
			bool dialog;
		} trees[] = {
			{ "FileDataList", clear, 4, 7, 10, 0, 5, false },
			{ "FileDataColumnTree", p.input, 4, 7, 10, 0, 5, false },
			{ "FileDataDialogTable", p.input, 6, 9, 9, 9, 5, true },
			// The attribute table of the Tree dock: the panel color of the dock, the selected row as in the lists.
			{ "FileDataAttributeTable", p.panel, 5, 9, 9, 9, 7, false },
		};
		for (const auto &tree : trees) {
			const StringName name = tree.name;
			const bool dialog_table = tree.dialog;
			p_theme->set_type_variation(name, "Tree");
			p_theme->set_stylebox("panel", name, _box(tree.panel));
			p_theme->set_stylebox("focus", name, _box(clear));
			const Color selected = dialog_table ? p.primary.darkened(0.2) : p.selected;
			p_theme->set_stylebox("selected", name, _box(selected));
			p_theme->set_stylebox("selected_focus", name, _box(selected));
			p_theme->set_stylebox("cursor", name, _box(clear));
			p_theme->set_stylebox("cursor_unfocused", name, _box(clear));
			p_theme->set_stylebox("hovered", name, _box(dialog_table ? clear : p.selected.lerp(p.panel, 0.6)));
			p_theme->set_stylebox("hovered_selected", name, _box(selected));
			p_theme->set_stylebox("hovered_selected_focus", name, _box(selected));
			for (const char *title : { "title_button_normal", "title_button_hover", "title_button_pressed" }) {
				p_theme->set_stylebox(title, name, _box(p.table_header, 0, tree.title_margin_x > 0 ? tree.title_margin_x : 8, tree.title_margin_y));
			}
			p_theme->set_color("title_button_color", name, p.text_head);
			p_theme->set_color("font_color", name, p.text);
			// The selected row: light text on the accent of a dialog table, the strong text on the soft selection of a list.
			const Color selected_text = dialog_table ? _text_on(selected) : p.text_strong;
			for (const char *color : { "font_selected_color", "font_hovered_selected_color" }) {
				p_theme->set_color(color, name, selected_text);
			}
			p_theme->set_color("font_hovered_color", name, p.text_strong);
			p_theme->set_color("font_disabled_color", name, p.text_faint);
			p_theme->set_color("guide_color", name, clear);
			p_theme->set_color("relationship_line_color", name, dialog_table ? p.border : clear);
			p_theme->set_constant("v_separation", name, EDSCALE_RND(tree.separation_v));
			p_theme->set_constant("h_separation", name, EDSCALE_RND(tree.separation_h));
			p_theme->set_constant("item_margin", name, 0);
			p_theme->set_constant("inner_item_margin_left", name, EDSCALE_RND(tree.margin_x));
			p_theme->set_constant("inner_item_margin_right", name, EDSCALE_RND(tree.margin_x));
		}

		// The Nodes list of the Tree dock is a tree: indented children and fold arrows (`tree-dock-view.png`).
		p_theme->set_type_variation("FileDataNodeList", "FileDataList");
		p_theme->set_constant("item_margin", "FileDataNodeList", EDSCALE_RND(16));

		// The list of targets in New Table: 4 px above the first and below the last one. Below, the hidden root of
		// the tree already adds its separation.
		Ref<StyleBox> target_popup = p_theme->get_stylebox("panel", SNAME("PopupPanel"))->duplicate();
		target_popup->set_content_margin(SIDE_TOP, EDSCALE_RND(4));
		target_popup->set_content_margin(SIDE_BOTTOM, 0);
		p_theme->set_type_variation("FileDataTargetPopup", "PopupPanel");
		p_theme->set_stylebox("panel", "FileDataTargetPopup", target_popup);

		p_theme->set_type_variation("FileDataGrid", "DataTableGrid");
		p_theme->set_stylebox("panel", "FileDataGrid", _box(p.panel));
		p_theme->set_stylebox("title_button_normal", "FileDataGrid", _box(p.table_header, 0, 0, 2)); // The focus frame keeps a distance to the names.
		p_theme->set_stylebox("selected", "FileDataGrid", _box(p.selected));
		p_theme->set_stylebox("selected_focus", "FileDataGrid", _box(p.selected));
		p_theme->set_stylebox("hovered", "FileDataGrid", _box(p.selected.lerp(p.panel, 0.6)));
		p_theme->set_color("font_color", "FileDataGrid", p.text);
		p_theme->set_color("font_selected_color", "FileDataGrid", p.text_strong);
		p_theme->set_color("title_button_color", "FileDataGrid", p.text_head);
		p_theme->set_color("title_type_color", "FileDataGrid", p.type_name);
		p_theme->set_color("title_invalid_color", "FileDataGrid", p.bad_text); // A column name that is empty or taken (#893).
		p_theme->set_color("font_disabled_color", "FileDataGrid", p.text_dim); // NULL, row numbers, the empty note.
		p_theme->set_color("guide_color", "FileDataGrid", p.border.lerp(p.panel, 0.5));
		// NULL is drawn in italics: the font of the cells, slanted.
		Ref<FontVariation> italic;
		italic.instantiate();
		italic->set_base_font(p_theme->get_font(SNAME("font"), SNAME("DataTableGrid")));
		italic->set_variation_transform(Transform2D(Vector2(1, 0), Vector2(0.2, 1), Vector2()));
		p_theme->set_font("absent_font", "FileDataGrid", italic);
	}

	// Bars, panels and cells.
	{
		const struct {
			const char *name;
			Color fill;
			int margin_x;
			int margin_y;
		} panels[] = {
			{ "FileDataPanel", p.panel, 0, 0 },
			{ "FileDataTabBar", p.panel, 8, 6 },
			{ "FileDataHeadBar", p.head, 8, 5 },
			{ "FileDataTitleBar", p.title, 10, 5 },
			{ "FileDataNoticeBar", p.notice_background, 10, 5 },
			{ "FileDataErrorBar", p.bad_background, 10, 5 },
			{ "FileDataHeaderCell", p.table_header, 9, 4 },
			{ "FileDataCell", p.panel, 9, 4 },
			{ "FileDataAltCell", p.row_alt, 9, 4 },
		};
		for (const auto &panel : panels) {
			p_theme->set_type_variation(panel.name, "PanelContainer");
			p_theme->set_stylebox("panel", panel.name, _box(panel.fill, 0, panel.margin_x, panel.margin_y));
		}
		// The large-file notice of the Script tab (#919): the colors of the notice bar with rounded corners and more room.
		p_theme->set_type_variation("FileDataNoticePanel", "PanelContainer");
		p_theme->set_stylebox("panel", "FileDataNoticePanel", _box(p.notice_background, radius, 14, 12));
		p_theme->set_type_variation("FileDataNoticeText", "RichTextLabel");
		p_theme->set_stylebox("normal", "FileDataNoticeText", _box(clear));
		p_theme->set_color("default_color", "FileDataNoticeText", p.notice_text);
		p_theme->set_type_variation("FileDataModeFrame", "PanelContainer");
		p_theme->set_stylebox("panel", "FileDataModeFrame", _bordered_box(p.border, p.border, radius));
		p_theme->set_type_variation("FileDataCard", "PanelContainer");
		p_theme->set_stylebox("panel", "FileDataCard", _bordered_box(p.panel, p.border, radius + 1));
		p_theme->set_type_variation("FileDataRowLine", "PanelContainer");
		Ref<StyleBoxFlat> line = _box(clear, 0, 10, 5);
		line->set_border_color(p.row_line);
		line->set_border_width(SIDE_BOTTOM, EDSCALE_RND(1));
		p_theme->set_stylebox("panel", "FileDataRowLine", line);
	}

	// The spacing of the containers that lay out the docks, dialogs and the Inspector preview (as drawn in the mock-ups).
	{
		const struct {
			const char *name;
			const char *base;
			int separation;
		} boxes[] = {
			{ "FileDataStack", "VBoxContainer", 0 }, // Panes and bars stacked without a gap.
			{ "FileDataGapStack", "VBoxContainer", 6 },
			{ "FileDataDialogBody", "VBoxContainer", 8 }, // The body of a dialog or prompt.
			{ "FileDataEmptyBox", "VBoxContainer", 10 }, // The empty state of a dock.
			{ "FileDataJoinedRow", "HBoxContainer", 0 }, // The two halves of the mode switch.
			{ "FileDataTightRow", "HBoxContainer", 4 }, // Tabs, small buttons side by side.
			{ "FileDataToolRow", "HBoxContainer", 6 }, // Toolbars and list headers.
			{ "FileDataFieldRow", "HBoxContainer", 8 },
			{ "FileDataNoticeRow", "HBoxContainer", 10 }, // The icon and the text of the large-file notice.
			{ "FileDataListsRow", "HBoxContainer", 12 },
			{ "FileDataStatusRow", "HBoxContainer", 16 },
		};
		for (const auto &box : boxes) {
			p_theme->set_type_variation(box.name, box.base);
			p_theme->set_constant("separation", box.name, EDSCALE_RND(box.separation));
		}

		const struct {
			const char *name;
			int left;
			int top;
			int right;
			int bottom;
		} margins[] = {
			{ "FileDataFilterMargin", 8, 6, 8, 6 }, // The filter line under a list header.
			{ "FileDataCardMargin", 10, 10, 10, 8 }, // The table inside the Inspector preview card.
			{ "FileDataNoticeMargin", 20, 20, 20, 20 }, // Around the large-file notice in the Script tab.
		};
		for (const auto &margin : margins) {
			p_theme->set_type_variation(margin.name, "MarginContainer");
			p_theme->set_constant("margin_left", margin.name, EDSCALE_RND(margin.left));
			p_theme->set_constant("margin_top", margin.name, EDSCALE_RND(margin.top));
			p_theme->set_constant("margin_right", margin.name, EDSCALE_RND(margin.right));
			p_theme->set_constant("margin_bottom", margin.name, EDSCALE_RND(margin.bottom));
		}

		p_theme->set_type_variation("FileDataToolFlow", "HFlowContainer"); // A toolbar that wraps in a narrow dock.
		p_theme->set_constant("h_separation", "FileDataToolFlow", EDSCALE_RND(6));
		p_theme->set_constant("v_separation", "FileDataToolFlow", EDSCALE_RND(4));

		p_theme->set_type_variation("FileDataFormGrid", "GridContainer"); // Label and field pairs of a dialog.
		p_theme->set_constant("h_separation", "FileDataFormGrid", EDSCALE_RND(8));
		p_theme->set_constant("v_separation", "FileDataFormGrid", EDSCALE_RND(8));
		p_theme->set_type_variation("FileDataCellGrid", "GridContainer"); // Cells that touch, as in a table.
		p_theme->set_constant("h_separation", "FileDataCellGrid", 0);
		p_theme->set_constant("v_separation", "FileDataCellGrid", 0);
	}

	// The path line of the Tree dock in the code font; the marks of the file kinds in the Tables dock lists.
	p_theme->set_type_variation("FileDataPathLabel", "FileDataTypeLabel");
	p_theme->set_font("font", "FileDataPathLabel", p_theme->get_font(SNAME("source"), EditorStringName(EditorFonts)));
	p_theme->set_constant("kind_mark_size", file_data, EDSCALE_RND(14));
	p_theme->set_constant("kind_mark_radius", file_data, EDSCALE_RND(3));

	// The dialogs: the body panel; their buttons use FileDataPrimaryButton and FileDataButton.
	p_theme->set_type_variation("FileDataDialog", "ConfirmationDialog");
	p_theme->set_stylebox("panel", "FileDataDialog", _box(p.panel, radius + 2, 12, 12));
}
