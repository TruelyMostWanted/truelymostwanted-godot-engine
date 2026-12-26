/**************************************************************************/
/*  color_tokens.cpp                                                      */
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

#include "color_tokens.h"

#include "core/object/class_db.h"
#include "servers/settings/accessibility_color_scheme.h"

namespace {

struct CommonToken {
	const char *name;
	const char *scheme_role; // Role of AccessibilityColorScheme, or nullptr.
	uint32_t light;
	uint32_t dark;
};

// The names that always have a color.
constexpr CommonToken COMMON_TOKENS[] = {
	{ "background", "surface", 0xF1F3F6FF, 0x1B1D22FF },
	{ "surface", "surface", 0xFFFFFFFF, 0x272A31FF },
	{ "surface_hover", "accent", 0xE6EBF2FF, 0x343842FF },
	{ "text", "text", 0x1B1F24FF, 0xE8EAEDFF },
	{ "text_muted", "text", 0x5B6470FF, 0xA3ABB8FF },
	{ "field_text", "field_text", 0x1B1F24FF, 0xE8EAEDFF },
	{ "accent", "accent", 0x2F6BD0FF, 0x3A68BFFF },
	{ "accent_text", "text", 0xFFFFFFFF, 0xFFFFFFFF },
	{ "accent_border", "accent_border", 0x1D4F9EFF, 0x8DB4FFFF },
	{ "selection", "selection", 0xB9D3FFFF, 0x34507FFF },
	{ "focus", "focus", 0x1D4F9EFF, 0x9CC0FFFF },
	{ "border", "border", 0x848D9AFF, 0x787F8DFF },
	{ "ok", "ok", 0x1E7A3CFF, 0x6FD08CFF },
	{ "caution", "caution", 0x8A5A00FF, 0xF0C05AFF },
	{ "problem", "problem", 0xC02B2BFF, 0xFF8A80FF },
	{ "info", "text", 0x2563B8FF, 0x82B4FFFF },
	{ "series_1", nullptr, 0x0072B2FF, 0x56B4E9FF },
	{ "series_2", nullptr, 0xC75000FF, 0xFF9340FF },
	{ "series_3", nullptr, 0x00876AFF, 0x2FBF95FF },
	{ "series_4", nullptr, 0xB04A86FF, 0xE58FC0FF },
	{ "series_5", nullptr, 0x8A7000FF, 0xF0E442FF },
	{ "series_6", nullptr, 0x5B3FA8FF, 0xA99BFFFF },
	{ "series_7", nullptr, 0x3D4650FF, 0xF2F2F2FF },
	{ "series_8", nullptr, 0x8C2A1AFF, 0xD8654FFF },
};

const CommonToken *find_common_token(const StringName &p_name) {
	for (const CommonToken &token : COMMON_TOKENS) {
		if (p_name == token.name) {
			return &token;
		}
	}
	return nullptr;
}

bool is_name_allowed(const StringName &p_name) {
	return String(p_name).is_valid_ascii_identifier();
}

bool is_alphabetical(const LocalVector<StringName> &p_names) {
	for (uint32_t i = 1; i < p_names.size(); i++) {
		if (StringName::AlphCompare::compare(p_names[i], p_names[i - 1])) {
			return false;
		}
	}
	return true;
}

String get_name_not_allowed_message(const StringName &p_name) {
	return vformat("The color token name \"%s\" is not allowed. A name has only letters, digits and \"_\", and does not start with a digit.", p_name);
}

} // namespace

const TypedDictionary<StringName, Color> &ColorTokens::_get_colors(Appearance p_appearance) const {
	switch (p_appearance) {
		case APPEARANCE_DARK:
			return dark;
		case APPEARANCE_HIGH_CONTRAST_LIGHT:
			return high_contrast_light;
		case APPEARANCE_HIGH_CONTRAST_DARK:
			return high_contrast_dark;
		default:
			return light;
	}
}

void ColorTokens::_replace_colors(Appearance p_appearance, const TypedDictionary<StringName, Color> &p_colors) {
	TypedDictionary<StringName, Color> &colors = const_cast<TypedDictionary<StringName, Color> &>(_get_colors(p_appearance));
	colors = p_colors;
	colors.make_read_only();
}

void ColorTokens::_assign_colors(Appearance p_appearance, const TypedDictionary<StringName, Color> &p_colors) {
	TypedDictionary<StringName, Color> colors;
	LocalVector<StringName> assigned_names;
	const bool was_alphabetical = is_alphabetical(names);
	for (const KeyValue<Variant, Variant> &kv : p_colors) {
		const StringName token_name = kv.key;
		ERR_CONTINUE_MSG(!is_name_allowed(token_name), get_name_not_allowed_message(token_name));
		colors.set(token_name, kv.value);
		assigned_names.push_back(token_name);
		if (!names.has(token_name)) {
			names.push_back(token_name);
		}
	}
	_replace_colors(p_appearance, colors);
	// A .tres file has sorted names, but sets one look after the other: a name without a color for light comes later.
	if (was_alphabetical && is_alphabetical(assigned_names)) {
		names.sort_custom<StringName::AlphCompare>();
	}

	for (uint32_t i = names.size(); i > 0; i--) {
		if (!has_token(names[i - 1])) {
			names.remove_at(i - 1);
		}
	}
	emit_changed();
}

void ColorTokens::set_light(const TypedDictionary<StringName, Color> &p_value) {
	_assign_colors(APPEARANCE_LIGHT, p_value);
}

TypedDictionary<StringName, Color> ColorTokens::get_light() const {
	return light;
}

void ColorTokens::set_dark(const TypedDictionary<StringName, Color> &p_value) {
	_assign_colors(APPEARANCE_DARK, p_value);
}

TypedDictionary<StringName, Color> ColorTokens::get_dark() const {
	return dark;
}

void ColorTokens::set_high_contrast_light(const TypedDictionary<StringName, Color> &p_value) {
	_assign_colors(APPEARANCE_HIGH_CONTRAST_LIGHT, p_value);
}

TypedDictionary<StringName, Color> ColorTokens::get_high_contrast_light() const {
	return high_contrast_light;
}

void ColorTokens::set_high_contrast_dark(const TypedDictionary<StringName, Color> &p_value) {
	_assign_colors(APPEARANCE_HIGH_CONTRAST_DARK, p_value);
}

TypedDictionary<StringName, Color> ColorTokens::get_high_contrast_dark() const {
	return high_contrast_dark;
}

void ColorTokens::set_color(const StringName &p_token, Appearance p_appearance, const Color &p_color) {
	ERR_FAIL_INDEX(p_appearance, APPEARANCE_MAX);
	ERR_FAIL_COND_MSG(!is_name_allowed(p_token), get_name_not_allowed_message(p_token));

	TypedDictionary<StringName, Color> colors = _get_colors(p_appearance).duplicate();
	colors.set(p_token, p_color);
	_replace_colors(p_appearance, colors);
	if (!names.has(p_token)) {
		names.push_back(p_token);
	}
	emit_changed();
}

Color ColorTokens::get_color(const StringName &p_token, Appearance p_appearance) const {
	const Color unknown_color = Color(1, 0, 1);
	ERR_FAIL_INDEX_V(p_appearance, APPEARANCE_MAX, unknown_color);

	const Variant *own_color = _get_colors(p_appearance).getptr(p_token);
	if (own_color) {
		return *own_color;
	}

	const CommonToken *common = find_common_token(p_token);
	const bool is_light = p_appearance == APPEARANCE_LIGHT || p_appearance == APPEARANCE_HIGH_CONTRAST_LIGHT;
	if (p_appearance == APPEARANCE_HIGH_CONTRAST_LIGHT || p_appearance == APPEARANCE_HIGH_CONTRAST_DARK) {
		if (common && common->scheme_role) {
			const Ref<AccessibilityColorScheme> scheme = is_light ? AccessibilityColorScheme::create_high_contrast_light() : AccessibilityColorScheme::create_high_contrast_dark();
			return scheme->get_role_color(common->scheme_role);
		}
		own_color = _get_colors(is_light ? APPEARANCE_LIGHT : APPEARANCE_DARK).getptr(p_token);
		if (own_color) {
			return *own_color;
		}
	}

	if (common) {
		return Color::hex(is_light ? common->light : common->dark);
	}
	own_color = _get_colors(is_light ? APPEARANCE_DARK : APPEARANCE_LIGHT).getptr(p_token);
	if (own_color) {
		return *own_color;
	}
	ERR_FAIL_COND_V_MSG(has_token(p_token), unknown_color, vformat("The color token \"%s\" has no color for light or dark.", p_token));
	ERR_FAIL_V_MSG(unknown_color, vformat("There is no color token \"%s\".", p_token));
}

void ColorTokens::clear_color(const StringName &p_token, Appearance p_appearance) {
	ERR_FAIL_INDEX(p_appearance, APPEARANCE_MAX);
	if (!_get_colors(p_appearance).has(p_token)) {
		return;
	}

	TypedDictionary<StringName, Color> colors = _get_colors(p_appearance).duplicate();
	colors.erase(p_token);
	_replace_colors(p_appearance, colors);
	if (!has_token(p_token)) {
		names.erase(p_token);
	}
	emit_changed();
}

bool ColorTokens::has_color(const StringName &p_token, Appearance p_appearance) const {
	ERR_FAIL_INDEX_V(p_appearance, APPEARANCE_MAX, false);
	return _get_colors(p_appearance).has(p_token);
}

bool ColorTokens::has_token(const StringName &p_token) const {
	return light.has(p_token) || dark.has(p_token) || high_contrast_light.has(p_token) || high_contrast_dark.has(p_token);
}

void ColorTokens::rename_token(const StringName &p_old_name, const StringName &p_new_name) {
	const int64_t index = names.find(p_old_name);
	ERR_FAIL_COND_MSG(index < 0, vformat("Cannot rename the color token \"%s\": there is no such name.", p_old_name));
	ERR_FAIL_COND_MSG(!is_name_allowed(p_new_name), get_name_not_allowed_message(p_new_name));
	ERR_FAIL_COND_MSG(names.has(p_new_name), vformat("Cannot rename the color token \"%s\": the name \"%s\" exists already.", p_old_name, p_new_name));

	const StringName old_name = p_old_name;
	for (int i = 0; i < APPEARANCE_MAX; i++) {
		const Appearance appearance = Appearance(i);
		if (!_get_colors(appearance).has(old_name)) {
			continue;
		}
		// Built again, so the name keeps its place in the dictionary too. A .tres file sorts the names.
		TypedDictionary<StringName, Color> colors;
		for (const KeyValue<Variant, Variant> &kv : _get_colors(appearance)) {
			const StringName token_name = kv.key;
			colors.set(token_name == old_name ? p_new_name : token_name, kv.value);
		}
		_replace_colors(appearance, colors);
	}
	names[uint32_t(index)] = p_new_name;
	emit_changed();
}

void ColorTokens::remove_token(const StringName &p_token) {
	if (!has_token(p_token)) {
		return;
	}

	for (int i = 0; i < APPEARANCE_MAX; i++) {
		const Appearance appearance = Appearance(i);
		if (_get_colors(appearance).has(p_token)) {
			TypedDictionary<StringName, Color> colors = _get_colors(appearance).duplicate();
			colors.erase(p_token);
			_replace_colors(appearance, colors);
		}
	}
	names.erase(p_token);
	emit_changed();
}

PackedStringArray ColorTokens::get_token_names() const {
	PackedStringArray result;
	result.reserve(names.size());
	for (const StringName &token_name : names) {
		result.push_back(token_name);
	}
	return result;
}

Ref<ColorTokens> ColorTokens::create_default() {
	TypedDictionary<StringName, Color> light_colors;
	TypedDictionary<StringName, Color> dark_colors;
	for (const CommonToken &token : COMMON_TOKENS) {
		const StringName token_name = token.name;
		light_colors.set(token_name, Color::hex(token.light));
		dark_colors.set(token_name, Color::hex(token.dark));
	}

	Ref<ColorTokens> tokens;
	tokens.instantiate();
	tokens->set_light(light_colors);
	tokens->set_dark(dark_colors);
	return tokens;
}

StringName ColorTokens::get_scheme_role(const StringName &p_token) {
	const CommonToken *common = find_common_token(p_token);
	return common && common->scheme_role ? StringName(common->scheme_role) : StringName();
}

void ColorTokens::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_light", "value"), &ColorTokens::set_light);
	ClassDB::bind_method(D_METHOD("get_light"), &ColorTokens::get_light);
	ClassDB::bind_method(D_METHOD("set_dark", "value"), &ColorTokens::set_dark);
	ClassDB::bind_method(D_METHOD("get_dark"), &ColorTokens::get_dark);
	ClassDB::bind_method(D_METHOD("set_high_contrast_light", "value"), &ColorTokens::set_high_contrast_light);
	ClassDB::bind_method(D_METHOD("get_high_contrast_light"), &ColorTokens::get_high_contrast_light);
	ClassDB::bind_method(D_METHOD("set_high_contrast_dark", "value"), &ColorTokens::set_high_contrast_dark);
	ClassDB::bind_method(D_METHOD("get_high_contrast_dark"), &ColorTokens::get_high_contrast_dark);

	ClassDB::bind_method(D_METHOD("set_color", "token", "appearance", "color"), &ColorTokens::set_color);
	ClassDB::bind_method(D_METHOD("get_color", "token", "appearance"), &ColorTokens::get_color);
	ClassDB::bind_method(D_METHOD("clear_color", "token", "appearance"), &ColorTokens::clear_color);
	ClassDB::bind_method(D_METHOD("has_color", "token", "appearance"), &ColorTokens::has_color);
	ClassDB::bind_method(D_METHOD("has_token", "token"), &ColorTokens::has_token);
	ClassDB::bind_method(D_METHOD("rename_token", "old_name", "new_name"), &ColorTokens::rename_token);
	ClassDB::bind_method(D_METHOD("remove_token", "token"), &ColorTokens::remove_token);
	ClassDB::bind_method(D_METHOD("get_token_names"), &ColorTokens::get_token_names);
	ClassDB::bind_static_method("ColorTokens", D_METHOD("create_default"), &ColorTokens::create_default);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "light", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;Color"), "set_light", "get_light");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "dark", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;Color"), "set_dark", "get_dark");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "high_contrast_light", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;Color"), "set_high_contrast_light", "get_high_contrast_light");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "high_contrast_dark", PROPERTY_HINT_DICTIONARY_TYPE, "StringName;Color"), "set_high_contrast_dark", "get_high_contrast_dark");

	BIND_ENUM_CONSTANT(APPEARANCE_LIGHT);
	BIND_ENUM_CONSTANT(APPEARANCE_DARK);
	BIND_ENUM_CONSTANT(APPEARANCE_HIGH_CONTRAST_LIGHT);
	BIND_ENUM_CONSTANT(APPEARANCE_HIGH_CONTRAST_DARK);
	BIND_ENUM_CONSTANT(APPEARANCE_MAX);
}

ColorTokens::ColorTokens() {
	light.make_read_only();
	dark.make_read_only();
	high_contrast_light.make_read_only();
	high_contrast_dark.make_read_only();
}
