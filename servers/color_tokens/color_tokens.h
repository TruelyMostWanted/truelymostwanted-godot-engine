/**************************************************************************/
/*  color_tokens.h                                                        */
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

#include "core/io/resource.h"
#include "core/math/color.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_dictionary.h"

// The colors of a project by name, each for light, dark and high contrast (#938). A look without a color of its own
// takes the next best one, see get_color().
class ColorTokens : public Resource {
	GDCLASS(ColorTokens, Resource);

public:
	enum Appearance {
		APPEARANCE_LIGHT,
		APPEARANCE_DARK,
		APPEARANCE_HIGH_CONTRAST_LIGHT,
		APPEARANCE_HIGH_CONTRAST_DARK,
		APPEARANCE_MAX,
	};

private:
	// Always read-only: a change replaces the whole dictionary, so one that a script holds never changes.
	TypedDictionary<StringName, Color> light;
	TypedDictionary<StringName, Color> dark;
	TypedDictionary<StringName, Color> high_contrast_light;
	TypedDictionary<StringName, Color> high_contrast_dark;

	// Not saved: the names of all looks in the order in which they were added (alphabetical after loading), which four dictionaries cannot tell.
	LocalVector<StringName> names;

	const TypedDictionary<StringName, Color> &_get_colors(Appearance p_appearance) const;
	void _replace_colors(Appearance p_appearance, const TypedDictionary<StringName, Color> &p_colors);
	void _assign_colors(Appearance p_appearance, const TypedDictionary<StringName, Color> &p_colors);

protected:
	static void _bind_methods();

public:
	void set_light(const TypedDictionary<StringName, Color> &p_value);
	TypedDictionary<StringName, Color> get_light() const;
	void set_dark(const TypedDictionary<StringName, Color> &p_value);
	TypedDictionary<StringName, Color> get_dark() const;
	void set_high_contrast_light(const TypedDictionary<StringName, Color> &p_value);
	TypedDictionary<StringName, Color> get_high_contrast_light() const;
	void set_high_contrast_dark(const TypedDictionary<StringName, Color> &p_value);
	TypedDictionary<StringName, Color> get_high_contrast_dark() const;

	void set_color(const StringName &p_token, Appearance p_appearance, const Color &p_color);
	Color get_color(const StringName &p_token, Appearance p_appearance) const;
	void clear_color(const StringName &p_token, Appearance p_appearance);
	bool has_color(const StringName &p_token, Appearance p_appearance) const;
	bool has_token(const StringName &p_token) const;
	void rename_token(const StringName &p_old_name, const StringName &p_new_name);
	void remove_token(const StringName &p_token);
	PackedStringArray get_token_names() const;

	static Ref<ColorTokens> create_default();
	// C++ only. The role of AccessibilityColorScheme that gives this name its color, or an empty name.
	static StringName get_scheme_role(const StringName &p_token);

	ColorTokens();
};

VARIANT_ENUM_CAST(ColorTokens::Appearance);
