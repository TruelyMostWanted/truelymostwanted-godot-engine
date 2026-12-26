/**************************************************************************/
/*  color_token_theme.cpp                                                 */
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

#include "color_token_theme.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/thread.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/theme/theme_db.h"
#include "servers/color_tokens/color_token_server.h"

// The color properties of StyleBoxFlat, StyleBoxLine and StyleBoxTexture.
static const char *const STYLE_PROPERTIES[] = { "bg_color", "border_color", "shadow_color", "color", "modulate_color" };

// The rules for the links of the engine, by the name of a theme item. The first one that fits counts.
namespace {

// Items that no rule by name fits. Without a type: for every type.
struct ColorException {
	const char *type;
	const char *item;
	const char *token; // nullptr: keeps its color.
};

constexpr ColorException COLOR_EXCEPTIONS[] = {
	{ "Chart", "font_color", "text_muted" },
	{ "BarChart", "marker_color", "surface" },
	{ "PieChart", "marker_color", "surface" },
	{ "PieChart", "empty_color", "border" },
	{ "LineChartEdit", "selected_color", "accent_border" },
	{ "AudioWaveform", "waveform_color", "text_muted" },
	{ "AudioWaveform", "played_color", "accent" },
	{ "AudioWaveform", "playhead_color", "text" },
	{ "GraphEdit", "activity", "accent" },
	{ "GraphEdit", "selection_stroke", "accent_border" },
	{ "GraphEdit", "grid_major", "border" },
	{ "GraphEdit", "grid_minor", "surface_hover" },
	// Their icons have two colors and stay. The box behind the check mark takes this one.
	{ "CheckBox", "checkbox_checked_color", "ok" },
	{ "CheckButton", "button_checked_color", "ok" },
	{ nullptr, "axis_color", "text_muted" },
	{ nullptr, "brace_mismatch_color", "problem" },
	{ nullptr, "caret_background_color", "background" },
	{ nullptr, "caret_color", "field_text" },
	{ nullptr, "code_folding_color", "text_muted" },
	{ nullptr, "collapsed_font_color", "text" },
	{ nullptr, "command_color", "info" },
	{ nullptr, "completion_background_color", "surface" },
	{ nullptr, "completion_scroll_color", "border" },
	{ nullptr, "completion_scroll_hovered_color", "text_muted" },
	{ nullptr, "completion_selected_color", "selection" },
	{ nullptr, "current_line_color", "surface_hover" },
	{ nullptr, "custom_button_font_highlight", "text" },
	{ nullptr, "day_picked_font_color", "accent_text" },
	{ nullptr, "default_color", "text" },
	{ nullptr, "description_color", "text_muted" },
	{ nullptr, "drop_on_item_color", "accent" },
	{ nullptr, "drop_position_color", "accent" },
	{ nullptr, "error_color", "problem" },
	{ nullptr, "executing_line_color", nullptr },
	{ nullptr, "file_disabled_color", "text_muted" },
	{ nullptr, "grid_color", "border" },
	{ nullptr, "hover_font_color", "text" },
	{ nullptr, "info_color", "info" },
	{ nullptr, "line_number_color", "text_muted" },
	{ nullptr, "row_header_duplicate_color", "problem" },
	{ nullptr, "search_result_border_color", "border" },
	{ nullptr, "search_result_color", "selection" },
	{ nullptr, "selection_color", "selection" },
	{ nullptr, "sign_pressed_font_color", "accent_text" },
	{ nullptr, "success_color", "ok" },
	{ nullptr, "title_button_color", "text" },
	{ nullptr, "title_color", "text" },
	{ nullptr, "title_invalid_color", "problem" },
	{ nullptr, "title_type_color", "text_muted" },
	{ nullptr, "warning_color", "caution" },
};

struct StyleException {
	const char *type;
	const char *item;
	const char *background; // Both nullptr: keeps its colors.
	const char *border;
};

constexpr StyleException STYLE_EXCEPTIONS[] = {
	{ "ColorPresetButton", "preset_fg", nullptr, nullptr }, // Shows a color of the user.
	// Without this a set bit looks like an empty one. The text is the same in both, a bit weaker if it is disabled.
	{ "BitmaskEdit", "on", "accent", "accent_border" },
	{ "BitmaskEdit", "on_disabled", "accent", "border" },
	{ "GraphEditMinimap", "camera", nullptr, nullptr },
	{ "GraphEditMinimap", "node", nullptr, nullptr },
	{ "VirtualJoystick", nullptr, nullptr, nullptr }, // Lies over the game, not on a panel.
	// The text of the title does not change with these boxes.
	{ "GraphNode", "panel_selected", "surface", "accent_border" },
	{ "GraphNode", "titlebar", "surface_hover", "border" },
	{ "GraphNode", "titlebar_selected", "surface_hover", "accent_border" },
	{ "GraphFrame", "panel_selected", "surface", "accent_border" },
	{ "Tree", "title_button_pressed", "surface_hover", "border" },
	{ "Tree", "custom_button_pressed", "surface_hover", "border" },
	// The text lies on the filled and on the empty part.
	{ "ProgressBar", "fill", "selection", "accent_border" },
	{ "HScrollBar", "grabber", "border", "border" },
	{ "HScrollBar", "grabber_highlight", "text_muted", "border" },
	{ "VScrollBar", "grabber", "border", "border" },
	{ "VScrollBar", "grabber_highlight", "text_muted", "border" },
	{ nullptr, "embedded_unfocused_border", "surface_hover", "border" },
	{ nullptr, "title_type_chip", "surface_hover", "border" },
};

struct StyleTokens {
	const char *background = nullptr;
	const char *border = nullptr;
};

StyleTokens find_style_tokens(const String &p_type, const String &p_item) {
	const String item = p_item.trim_suffix("_mirrored");
	for (const StyleException &exception : STYLE_EXCEPTIONS) {
		if ((!exception.type || p_type == exception.type) && (!exception.item || item == exception.item)) {
			return { exception.background, exception.border };
		}
	}
	const bool is_selected = item.contains("selected") && !item.contains("unselected");
	if (is_selected || item.contains("pressed") || item.contains("picked") || item == "fill" || item.begins_with("grabber_area")) {
		return { "accent", "accent_border" };
	}
	if (item.contains("focus") || item.begins_with("cursor")) {
		return { nullptr, "focus" };
	}
	if (item.contains("hover") || item.contains("highlight")) {
		return { "surface_hover", "border" };
	}
	const bool is_field = p_type == "LineEdit" || p_type == "TextEdit" || p_type == "CodeEdit";
	if ((is_field && (item == "normal" || item == "read_only")) || item == "background" || item == "slider" || item == "scroll") {
		return { "background", "border" };
	}
	return { "surface", "border" };
}

// Boxes that stand on a panel of the same color need a line around them. Most of the default theme have none.
bool needs_border(const String &p_type, const String &p_item) {
	static const char *const ITEMS[] = { "normal", "hover", "pressed", "hover_pressed", "disabled", "read_only", "background", "completion", "embedded_border", "embedded_unfocused_border" };
	const String item = p_item.trim_suffix("_mirrored");
	if (item == "panel" || p_type == "BitmaskEdit") {
		return true;
	}
	if (p_type == "PopupMenu") {
		return false; // Its boxes are rows.
	}
	for (const char *name : ITEMS) {
		if (item == name) {
			return true;
		}
	}
	return false;
}

bool has_border(const Ref<StyleBoxFlat> &p_style) {
	for (int i = 0; i < 4; i++) {
		if (p_style->get_border_width(Side(i)) > 0) {
			return true;
		}
	}
	return false;
}

// The box behind a text or an icon with this state, such as "hover_pressed".
Ref<StyleBox> find_state_style(const Ref<Theme> &p_theme, const Vector<StringName> &p_types, const String &p_state, String &r_type, String &r_item) {
	Vector<String> items = { p_state, "tab_" + p_state };
	if (p_state == "hover_pressed") {
		items.push_back("pressed");
	}
	for (const StringName &type : p_types) {
		for (const String &item : items) {
			if (p_theme->has_stylebox(item, type)) {
				r_type = type;
				r_item = item;
				return p_theme->get_stylebox(item, type);
			}
		}
	}
	return Ref<StyleBox>();
}

StringName find_color_token(const Ref<Theme> &p_theme, const Vector<StringName> &p_types, const String &p_item) {
	const String type = p_types[0];
	for (const ColorException &exception : COLOR_EXCEPTIONS) {
		if ((!exception.type || type == exception.type) && p_item == exception.item) {
			return exception.token ? StringName(exception.token) : StringName();
		}
	}
	if (!p_item.ends_with("_color") || p_item.contains("outline") || p_item.contains("shadow")) {
		return StringName();
	}
	if (p_item.begins_with("series_")) {
		return p_item.trim_suffix("_color"); // Of a chart, "series_1" to "series_8".
	}
	if (p_item.ends_with("guide_color") || p_item.ends_with("guideline_color") || p_item.ends_with("_line_color")) {
		return SNAME("border");
	}
	if (!p_item.begins_with("font_") && !p_item.begins_with("icon_")) {
		return StringName();
	}
	static const char *const MUTED[] = { "disabled", "uneditable", "readonly", "placeholder", "accelerator", "separator" };
	for (const char *word : MUTED) {
		if (p_item.contains(word)) {
			return SNAME("text_muted");
		}
	}
	String style_type;
	String style_item;
	const Ref<StyleBoxFlat> style = find_state_style(p_theme, p_types, p_item.substr(5).trim_suffix("_color"), style_type, style_item);
	if (style.is_valid()) {
		const char *background = find_style_tokens(style_type, style_item).background;
		if (background && String(background) == "accent") {
			return SNAME("accent_text");
		}
	}
	const bool is_field = p_types.has("LineEdit") || p_types.has("TextEdit");
	return is_field ? SNAME("field_text") : SNAME("text");
}

// The colors in the source of an icon, if it has only one: grays of the same shape count as one.
Dictionary find_icon_colors(const Ref<DPITexture> &p_icon) {
	const String source = p_icon->get_source();
	Dictionary colors;
	for (const char *property : { "fill=\"", "stroke=\"", "stop-color=\"" }) {
		const String prefix = property;
		int position = source.find(prefix);
		while (position >= 0) {
			position += prefix.length();
			const String code = source.substr(position, source.find_char('"', position) - position);
			if (code != "none" && !code.begins_with("url(")) {
				colors[Color(code)] = true;
			}
			position = source.find(prefix, position);
		}
	}
	if (colors.size() < 2) {
		return colors;
	}
	for (const KeyValue<Variant, Variant> &kv : colors) {
		const Color color = kv.key;
		if (color.get_s() > 0.05 || color.get_v() < 0.65) {
			return Dictionary();
		}
	}
	return colors;
}

// Icons that already get a color of their own when they are drawn, or that lie on a color of the user.
bool has_own_icon_color(const String &p_type, const String &p_item) {
	if (p_type == "ToastView") {
		return true;
	}
	// The checkerboard behind a transparent color. Its "gray" is light in Godot, so it looks like an icon with one color.
	if ((p_type == "ColorPicker" && p_item == "sample_bg") || (p_type == "ColorPickerButton" && p_item == "bg") || (p_type == "ColorPresetButton" && p_item == "preset_bg") || (p_type == "CodeEdit" && p_item == "completion_color_bg")) {
		return true;
	}
	if (p_type == "ColorPicker") {
		return p_item.begins_with("picker_cursor") || p_item == "overbright_indicator" || p_item == "bar_arrow" || p_item == "color_hue";
	}
	if (p_type == "CodeEdit") {
		return p_item == "breakpoint" || p_item == "bookmark" || p_item == "executing_line";
	}
	return p_type == "GraphNode" && p_item == "port";
}

} // namespace

bool ColorTokenTheme::_parse_path(const String &p_path, Link &r_link) {
	const Vector<String> parts = p_path.split("/");
	if (parts.size() != 3 || parts[0].is_empty() || !is_valid_type_name(parts[0])) {
		return false;
	}
	r_link.type = parts[0];
	r_link.property = StringName();
	if (parts[1] == "colors") {
		r_link.item = parts[2];
		return is_valid_item_name(parts[2]);
	}
	if (parts[1] != "styles") {
		return false;
	}
	const Vector<String> style = parts[2].split(":");
	if (style.size() != 2 || !is_valid_item_name(style[0])) {
		return false;
	}
	r_link.item = style[0];
	for (const char *property : STYLE_PROPERTIES) {
		if (style[1] == property) {
			r_link.property = property;
			return true;
		}
	}
	return false;
}

Vector<StringName> ColorTokenTheme::_get_type_chain(const StringName &p_type) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	Vector<StringName> types;
	StringName type = p_type;
	while (!type.is_empty() && !types.has(type)) {
		types.push_back(type);
		StringName base = source.is_valid() ? source->get_type_variation_base(type) : StringName();
		if (base.is_empty() && default_theme.is_valid()) {
			base = default_theme->get_type_variation_base(type);
		}
		type = base;
	}
	Vector<StringName> classes;
	ThemeDB::get_singleton()->get_native_type_dependencies(types[types.size() - 1], classes);
	for (const StringName &class_name : classes) {
		if (!types.has(class_name)) {
			types.push_back(class_name);
		}
	}
	return types;
}

Ref<StyleBox> ColorTokenTheme::_find_style(const Link &p_link, const HashMap<String, Ref<StyleBox>> &p_own_styles) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	for (const StringName &type : _get_type_chain(p_link.type)) {
		const Ref<StyleBox> *own_style = p_own_styles.getptr(String(type) + "/" + String(p_link.item));
		if (own_style) {
			return *own_style;
		}
		if (source.is_valid() && source->has_stylebox(p_link.item, type)) {
			return source->get_stylebox(p_link.item, type);
		}
		if (default_theme.is_valid() && default_theme->has_stylebox(p_link.item, type)) {
			return default_theme->get_stylebox(p_link.item, type);
		}
	}
	return Ref<StyleBox>();
}

bool ColorTokenTheme::_is_known_color(const Link &p_link) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	for (const StringName &type : _get_type_chain(p_link.type)) {
		if (source.is_valid() && source->has_color(p_link.item, type)) {
			return true;
		}
		if (default_theme.is_valid() && default_theme->has_color(p_link.item, type)) {
			return true;
		}
	}
	return false;
}

const HashMap<String, ColorTokenTheme::EngineLink> &ColorTokenTheme::_get_engine_links() const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	const ObjectID theme_id = default_theme.is_valid() ? default_theme->get_instance_id() : ObjectID();
	if (engine_links_theme == theme_id) {
		return engine_links;
	}
	engine_links_theme = theme_id;
	engine_links.clear();
	if (default_theme.is_null()) {
		return engine_links;
	}

	List<StringName> types;
	default_theme->get_type_list(&types);
	types.sort_custom<StringName::AlphCompare>();
	for (const StringName &type : types) {
		const Vector<StringName> type_chain = _get_type_chain(type);
		List<StringName> items;
		default_theme->get_color_list(type, &items);
		for (const StringName &item : items) {
			if (default_theme->get_color(item, type).a == 0.0) {
				continue; // Switched off.
			}
			const StringName token = find_color_token(default_theme, type_chain, item);
			if (!token.is_empty()) {
				engine_links.insert(vformat("%s/colors/%s", type, item), { { type, item, StringName() }, token });
			}
		}

		items.clear();
		default_theme->get_stylebox_list(type, &items);
		for (const StringName &item : items) {
			const Ref<StyleBox> style = default_theme->get_stylebox(item, type);
			const StyleTokens tokens = find_style_tokens(type, item);
			const String path = vformat("%s/styles/%s:", type, item);
			const Ref<StyleBoxLine> line = style;
			if (line.is_valid() && tokens.border) {
				engine_links.insert(path + "color", { { type, item, "color" }, tokens.border });
			}
			const Ref<StyleBoxFlat> flat = style;
			if (flat.is_null()) {
				continue;
			}
			if (tokens.background && flat->is_draw_center_enabled() && flat->get_bg_color().a > 0.0) {
				engine_links.insert(path + "bg_color", { { type, item, "bg_color" }, tokens.background });
			}
			if (tokens.border && (has_border(flat) || needs_border(type, item))) {
				engine_links.insert(path + "border_color", { { type, item, "border_color" }, tokens.border });
			}
		}
	}
	return engine_links;
}

bool ColorTokenTheme::_is_set_in_source(DataType p_data_type, const StringName &p_item, const Vector<StringName> &p_types) const {
	if (source.is_null()) {
		return false;
	}
	for (const StringName &type : p_types) {
		if (source->has_theme_item(p_data_type, p_item, type)) {
			return true;
		}
	}
	return false;
}

bool ColorTokenTheme::_is_set_in_source(const Link &p_link, const Vector<StringName> &p_types) const {
	return _is_set_in_source(p_link.property.is_empty() ? DATA_TYPE_COLOR : DATA_TYPE_STYLEBOX, p_link.item, p_types);
}

void ColorTokenTheme::_add_engine_links(HashMap<String, Ref<StyleBox>> &r_own_styles) {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	if (default_theme.is_null()) {
		return;
	}
	const int line_width = MAX(1, int(Math::round(default_theme->get_default_base_scale())));
	Vector<StringName> type_chain;
	for (const KeyValue<String, EngineLink> &kv : _get_engine_links()) {
		const Link &link = kv.value.link;
		if (type_chain.is_empty() || type_chain[0] != link.type) {
			type_chain = _get_type_chain(link.type); // The links are in the order of the types.
		}
		if (_is_set_in_source(link, type_chain)) {
			continue;
		}
		if (link.property.is_empty()) {
			color_targets.push_back({ link.type, link.item, kv.value.token });
			continue;
		}
		const Ref<StyleBoxFlat> flat = _add_style_target(link, default_theme->get_stylebox(link.item, link.type), kv.value.token, r_own_styles);
		if (flat.is_valid() && link.property == SNAME("border_color") && needs_border(link.type, link.item) && !has_border(flat)) {
			flat->set_border_width_all(line_width);
		}
	}

	List<StringName> types;
	default_theme->get_icon_type_list(&types);
	for (const StringName &type : types) {
		type_chain = _get_type_chain(type);
		List<StringName> items;
		default_theme->get_icon_list(type, &items);
		for (const StringName &item : items) {
			const Ref<DPITexture> icon = default_theme->get_icon(item, type);
			if (icon.is_valid() && !_is_set_in_source(DATA_TYPE_ICON, item, type_chain) && !has_own_icon_color(type, item) && !find_icon_colors(icon).is_empty()) {
				icon_targets.push_back({ type, item, icon });
			}
		}
	}
	_keep_default_items(r_own_styles);
}

void ColorTokenTheme::_keep_default_items(const HashMap<String, Ref<StyleBox>> &p_own_styles) {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	HashSet<String> linked_items[DATA_TYPE_MAX]; // Such as "Button/normal".
	for (const ColorTarget &target : color_targets) {
		linked_items[DATA_TYPE_COLOR].insert(String(target.type) + "/" + String(target.item));
	}
	for (const KeyValue<String, Ref<StyleBox>> &kv : p_own_styles) {
		linked_items[DATA_TYPE_STYLEBOX].insert(kv.key);
	}
	for (const IconTarget &target : icon_targets) {
		linked_items[DATA_TYPE_ICON].insert(String(target.type) + "/" + String(target.item));
	}

	for (const DataType data_type : { DATA_TYPE_COLOR, DATA_TYPE_STYLEBOX, DATA_TYPE_ICON }) {
		List<StringName> types;
		default_theme->get_theme_item_type_list(data_type, &types);
		for (const StringName &type : types) {
			const Vector<StringName> type_chain = _get_type_chain(type);
			List<StringName> items;
			default_theme->get_theme_item_list(data_type, type, &items);
			for (const StringName &item : items) {
				if (linked_items[data_type].has(String(type) + "/" + String(item)) || !default_theme->has_theme_item(data_type, item, type) || _is_set_in_source(data_type, item, type_chain)) {
					continue;
				}
				for (int i = 1; i < type_chain.size(); i++) {
					if (linked_items[data_type].has(String(type_chain[i]) + "/" + String(item))) {
						set_theme_item(data_type, item, type, default_theme->get_theme_item(data_type, item, type));
						break;
					}
				}
			}
		}
	}
}

Ref<DPITexture> ColorTokenTheme::_get_colored_icon(const Ref<DPITexture> &p_icon, const Color &p_color) {
	constexpr int MAX_COLORS = 4; // Light, dark and both high contrast looks.
	if (!colored_icons.has(p_color) && colored_icons.size() >= MAX_COLORS) {
		colored_icons.clear();
	}
	HashMap<Ref<DPITexture>, Ref<DPITexture>> &icons = colored_icons[p_color];
	const Ref<DPITexture> *existing = icons.getptr(p_icon);
	if (existing) {
		return *existing;
	}
	Dictionary new_colors;
	for (const KeyValue<Variant, Variant> &kv : find_icon_colors(p_icon)) {
		new_colors[kv.key] = p_color;
	}
	const Ref<DPITexture> icon = DPITexture::create_from_string(p_icon->get_source(), p_icon->get_base_scale(), p_icon->get_saturation(), new_colors);
	icons.insert(p_icon, icon);
	return icon;
}

void ColorTokenTheme::_queue_change() {
	if (change_queued) {
		return;
	}
	change_queued = true;
	callable_mp(this, &ColorTokenTheme::_update_deferred).call_deferred();
}

void ColorTokenTheme::_update_deferred() {
	if (!Thread::is_main_thread()) {
		// Loaded in a thread, which calls this when the whole file is read. The colors belong to the main thread.
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &ColorTokenTheme::_update_deferred));
		return;
	}
	update();
}

void ColorTokenTheme::update() {
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (!is_listening && server) {
		server->add_listener(callable_mp(this, &ColorTokenTheme::_on_colors_changed));
		is_listening = true;
	}
	const Ref<ColorTokenTheme> token_source = source;
	if (token_source.is_valid()) {
		token_source->update(); // Its signal can build this theme already.
	}
	if (change_queued) {
		_build();
	}
}

void ColorTokenTheme::_build() {
	change_queued = false;
	const ColorTokenServer *server = ColorTokenServer::get_singleton();
	colors_flush = server ? server->get_flush_count() : 0;
	_block_emit_changed(); // One signal for all items.

	clear();
	set_default_base_scale(0.0);
	set_default_font(Ref<Font>());
	set_default_font_size(-1);
	color_targets.clear();
	style_targets.clear();
	icon_targets.clear();
	merge_with(source);

	HashMap<String, Ref<StyleBox>> own_styles;
	if (built_in_links) {
		_add_engine_links(own_styles);
	}
	// Base types first, so a type variation takes over their links. The order in the dictionary must not count: saving
	// sorts the paths.
	LocalVector<OwnLink> own_links;
	for (const KeyValue<Variant, Variant> &kv : color_links) {
		OwnLink own_link = { kv.key, kv.value, 0, own_links.size() };
		Link link;
		if (_parse_path(own_link.path, link)) {
			own_link.depth = _get_type_chain(link.type).size();
		}
		own_links.push_back(own_link);
	}
	own_links.sort();
	// After those of the engine: the last color of an item counts.
	for (const OwnLink &own_link : own_links) {
		_add_link(own_link.path, own_link.token, own_styles);
	}
	_set_target_colors();

	_unblock_emit_changed();
}

void ColorTokenTheme::_add_link(const String &p_path, const StringName &p_token, HashMap<String, Ref<StyleBox>> &r_own_styles) {
	Link link;
	ERR_FAIL_COND(!_parse_path(p_path, link));
	// The project theme is loaded before the default theme exists, and is built again then.
	const bool can_report = ThemeDB::get_singleton()->get_default_theme().is_valid() && !reported_links.has(p_path);

	if (link.property.is_empty()) {
		if (can_report && !_is_known_color(link)) {
			reported_links.insert(p_path);
			WARN_PRINT(vformat("ColorTokenTheme: no theme has the color item \"%s\". It is created, but may be a typo.", p_path));
		}
		color_targets.push_back({ link.type, link.item, p_token });
		return;
	}

	const Ref<StyleBox> style = _find_style(link, r_own_styles);
	if (style.is_null()) {
		if (can_report) {
			reported_links.insert(p_path);
			ERR_PRINT(vformat("ColorTokenTheme: there is no style box for the link \"%s\", neither in the source nor in the default theme.", p_path));
		}
		return;
	}
	bool has_property = false;
	style->get(link.property, &has_property);
	if (!has_property) {
		if (can_report) {
			reported_links.insert(p_path);
			ERR_PRINT(vformat("ColorTokenTheme: the style box of the link \"%s\" is a %s, which has no \"%s\".", p_path, style->get_class(), link.property));
		}
		return;
	}
	const uint32_t target_count = style_targets.size();
	const Ref<StyleBox> own_style = _add_style_target(link, style, p_token, r_own_styles);
	if (own_style == style) {
		return;
	}
	// A type variation of a linked box: its other colors follow the same tokens, and the own link comes last.
	for (uint32_t i = 0; i < target_count; i++) {
		const StyleTarget target = style_targets[i];
		if (target.style == style && target.property != link.property) {
			style_targets.push_back({ own_style, target.property, target.token });
		}
	}
}

Ref<StyleBox> ColorTokenTheme::_add_style_target(const Link &p_link, const Ref<StyleBox> &p_style, const StringName &p_token, HashMap<String, Ref<StyleBox>> &r_own_styles) {
	const String style_key = String(p_link.type) + "/" + String(p_link.item);
	Ref<StyleBox> style;
	const Ref<StyleBox> *own_style = r_own_styles.getptr(style_key);
	if (own_style) {
		style = *own_style;
	} else {
		style = p_style->duplicate();
		set_stylebox(p_link.item, p_link.type, style);
		r_own_styles.insert(style_key, style);
	}
	style_targets.push_back({ style, p_link.property, p_token });
	return style;
}

void ColorTokenTheme::_set_target_colors() {
	const ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (!server) {
		return;
	}
	for (const ColorTarget &target : color_targets) {
		set_color(target.item, target.type, server->get_color(target.token));
	}
	for (const StyleTarget &target : style_targets) {
		target.style->set(target.property, server->get_color(target.token));
	}
	if (!icon_targets.is_empty()) {
		const Color text_color = server->get_color(SNAME("text"));
		for (const IconTarget &target : icon_targets) {
			set_icon(target.item, target.type, _get_colored_icon(target.icon, text_color));
		}
	}
}

void ColorTokenTheme::_on_source_changed() {
	const Ref<ColorTokenTheme> token_source = source;
	if (token_source.is_valid() && Thread::is_main_thread()) {
		// It is finished with its own change, and this one belongs to the same frame.
		change_queued = true;
		update();
		return;
	}
	_queue_change();
}

void ColorTokenTheme::_on_colors_changed() {
	const Ref<ColorTokenTheme> token_source = source;
	if (token_source.is_valid()) {
		token_source->_on_colors_changed(); // First, also if it listens later than this theme. Its signal builds this one.
	}
	if (change_queued) {
		update();
		return;
	}
	const uint64_t flush_count = ColorTokenServer::get_singleton()->get_flush_count();
	if (colors_flush == flush_count) {
		return; // Has the new colors already, a second signal would update all controls again.
	}
	colors_flush = flush_count;
	_block_emit_changed();
	_set_target_colors();
	_unblock_emit_changed();
}

void ColorTokenTheme::reset_state() {
	Theme::reset_state();
	_queue_change(); // The items are gone, also if all properties get the values they have.
}

void ColorTokenTheme::set_source(const Ref<Theme> &p_value) {
	if (source == p_value) {
		return;
	}
	for (Ref<ColorTokenTheme> theme = p_value; theme.is_valid(); theme = theme->source) {
		ERR_FAIL_COND_MSG(theme.ptr() == this, "ColorTokenTheme: the source leads back to this theme. The old source stays.");
	}
	const Callable callback = callable_mp(this, &ColorTokenTheme::_on_source_changed);
	if (source.is_valid()) {
		source->disconnect_changed(callback);
	}
	source = p_value;
	if (source.is_valid()) {
		source->connect_changed(callback);
	}
	reported_links.clear();
	_queue_change();
}

void ColorTokenTheme::set_color_links(const TypedDictionary<String, StringName> &p_value) {
	TypedDictionary<String, StringName> links;
	for (const KeyValue<Variant, Variant> &kv : p_value) {
		Link link;
		ERR_CONTINUE_MSG(!_parse_path(kv.key, link), vformat("ColorTokenTheme: \"%s\" is no path of a color, such as \"Label/colors/font_color\" or \"Button/styles/normal:bg_color\". The link is left out.", kv.key));
		links.set(kv.key, kv.value);
	}
	color_links = links;
	color_links.make_read_only();
	reported_links.clear();
	_queue_change();
}

void ColorTokenTheme::set_built_in_links(bool p_value) {
	if (built_in_links == p_value) {
		return;
	}
	built_in_links = p_value;
	_queue_change();
}

void ColorTokenTheme::set_color_link(const String &p_path, const StringName &p_token) {
	Link link;
	ERR_FAIL_COND_MSG(!_parse_path(p_path, link), vformat("ColorTokenTheme: \"%s\" is no path of a color, such as \"Label/colors/font_color\" or \"Button/styles/normal:bg_color\".", p_path));
	TypedDictionary<String, StringName> links = color_links.duplicate();
	links.set(p_path, p_token);
	color_links = links;
	color_links.make_read_only();
	reported_links.erase(p_path);
	_queue_change();
}

void ColorTokenTheme::clear_color_link(const String &p_path) {
	if (!color_links.has(p_path)) {
		return;
	}
	TypedDictionary<String, StringName> links = color_links.duplicate();
	links.erase(p_path);
	color_links = links;
	color_links.make_read_only();
	reported_links.erase(p_path);
	_queue_change();
}

StringName ColorTokenTheme::get_color_link(const String &p_path) const {
	const Variant *token = color_links.getptr(p_path);
	if (token) {
		return *token;
	}
	const EngineLink *engine_link = built_in_links ? _get_engine_links().getptr(p_path) : nullptr;
	return engine_link && !_is_set_in_source(engine_link->link, _get_type_chain(engine_link->link.type)) ? engine_link->token : StringName();
}

bool ColorTokenTheme::has_linked_item(const String &p_path) const {
	Link link;
	if (!_parse_path(p_path, link)) {
		return false;
	}
	if (link.property.is_empty()) {
		return _is_known_color(link);
	}
	const Ref<StyleBox> style = _find_style(link, HashMap<String, Ref<StyleBox>>());
	bool has_property = false;
	if (style.is_valid()) {
		style->get(link.property, &has_property);
	}
	return has_property;
}

StringName ColorTokenTheme::get_suggested_token(const String &p_path) const {
	Link link;
	ERR_FAIL_COND_V(!_parse_path(p_path, link), StringName());
	const String item_path = p_path.substr(p_path.find_char('/'));
	for (const StringName &type : _get_type_chain(link.type)) {
		const EngineLink *engine_link = _get_engine_links().getptr(String(type) + item_path);
		if (engine_link) {
			return engine_link->token;
		}
	}
	if (link.property.is_empty()) {
		return SNAME("text");
	}
	return link.property == SNAME("border_color") ? SNAME("border") : SNAME("surface");
}

LocalVector<ColorTokenTheme::LinkableItem> ColorTokenTheme::get_linkable_items(const StringName &p_type) const {
	const Vector<StringName> type_chain = _get_type_chain(p_type);
	const Ref<Theme> themes[] = { source, ThemeDB::get_singleton()->get_default_theme() };
	LocalVector<LinkableItem> result;
	HashSet<StringName> known_colors;
	HashSet<StringName> known_styles;

	for (const StringName &type : type_chain) {
		for (const Ref<Theme> &theme : themes) {
			List<StringName> items;
			if (theme.is_valid()) {
				theme->get_color_list(type, &items);
			}
			for (const StringName &item : items) {
				if (!known_colors.has(item)) {
					known_colors.insert(item);
					result.push_back({ item, Vector<StringName>() });
				}
			}
		}
	}
	for (const StringName &type : type_chain) {
		for (const Ref<Theme> &theme : themes) {
			List<StringName> items;
			if (theme.is_valid()) {
				theme->get_stylebox_list(type, &items);
			}
			for (const StringName &item : items) {
				if (known_styles.has(item) || !theme->has_stylebox(item, type)) {
					continue;
				}
				known_styles.insert(item); // The first one is the one that a link colors, also if it has no color.
				const Ref<StyleBox> style = theme->get_stylebox(item, type);
				LinkableItem linkable_item = { item, Vector<StringName>() };
				for (const char *property : STYLE_PROPERTIES) {
					bool has_property = false;
					style->get(property, &has_property);
					if (has_property) {
						linkable_item.properties.push_back(property);
					}
				}
				if (!linkable_item.properties.is_empty()) {
					result.push_back(linkable_item);
				}
			}
		}
	}
	return result;
}

PackedStringArray ColorTokenTheme::get_linkable_types() const {
	HashSet<StringName> types;
	for (const Ref<Theme> &theme : { source, ThemeDB::get_singleton()->get_default_theme() }) {
		List<StringName> theme_types;
		if (theme.is_valid()) {
			theme->get_type_list(&theme_types);
		}
		for (const StringName &type : theme_types) {
			types.insert(type);
		}
	}
	PackedStringArray result;
	for (const StringName &type : types) {
		if (!type.is_empty() && !get_linkable_items(type).is_empty()) {
			result.push_back(type);
		}
	}
	result.sort();
	return result;
}

void ColorTokenTheme::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "default_base_scale" || p_property.name == "default_font" || p_property.name == "default_font_size") {
		p_property.usage = PROPERTY_USAGE_NONE; // They come from the source.
	}
}

void ColorTokenTheme::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "value"), &ColorTokenTheme::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &ColorTokenTheme::get_source);
	ClassDB::bind_method(D_METHOD("set_color_links", "value"), &ColorTokenTheme::set_color_links);
	ClassDB::bind_method(D_METHOD("get_color_links"), &ColorTokenTheme::get_color_links);
	ClassDB::bind_method(D_METHOD("set_built_in_links", "value"), &ColorTokenTheme::set_built_in_links);
	ClassDB::bind_method(D_METHOD("is_built_in_links"), &ColorTokenTheme::is_built_in_links);

	ClassDB::bind_method(D_METHOD("set_color_link", "path", "token"), &ColorTokenTheme::set_color_link);
	ClassDB::bind_method(D_METHOD("clear_color_link", "path"), &ColorTokenTheme::clear_color_link);
	ClassDB::bind_method(D_METHOD("get_color_link", "path"), &ColorTokenTheme::get_color_link);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source", PROPERTY_HINT_RESOURCE_TYPE, Theme::get_class_static()), "set_source", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "built_in_links"), "set_built_in_links", "is_built_in_links");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "color_links", PROPERTY_HINT_DICTIONARY_TYPE, "String;StringName"), "set_color_links", "get_color_links");
}

ColorTokenTheme::ColorTokenTheme() {
	color_links.make_read_only();
	_queue_change();
}

ColorTokenTheme::~ColorTokenTheme() {
	if (is_listening && ColorTokenServer::get_singleton() && Thread::is_main_thread()) {
		ColorTokenServer::get_singleton()->remove_listener(callable_mp(this, &ColorTokenTheme::_on_colors_changed));
	}
}
