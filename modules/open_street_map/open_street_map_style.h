/**************************************************************************/
/*  open_street_map_style.h                                               */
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

#include "open_street_map.h"
#include "open_street_map_style_rule.h"

#include "core/templates/hash_map.h"

// The look of a map: a background and rules from bottom to top. The last rule that fits a feature draws it.
class OpenStreetMapStyle : public Resource {
	GDCLASS(OpenStreetMapStyle, Resource);

	Color background_color = Color(0.94, 0.93, 0.89);
	LocalVector<Ref<OpenStreetMapStyleRule>> rules;

protected:
	static void _bind_methods();

public:
	// The rules of a style for the texts of one map. Built once, then a feature is matched without comparing a text.
	class Matcher {
		struct Key {
			int32_t any_value = -1; // The last rule that takes every value.
			HashMap<int32_t, int32_t> values;
		};
		HashMap<int32_t, Key> keys;

	public:
		// The place of the rule in the list of the style, or -1 if the feature is not drawn.
		int get_rule(const OpenStreetMapData &p_data, const OpenStreetMapFeature &p_feature) const;
		Matcher(const OpenStreetMapStyle &p_style, const OpenStreetMapData &p_data);
	};

	static Ref<OpenStreetMapStyle> create_default();

	void set_background_color(const Color &p_background_color);
	Color get_background_color() const { return background_color; }
	void set_rules(const TypedArray<OpenStreetMapStyleRule> &p_rules);
	TypedArray<OpenStreetMapStyleRule> get_rules() const;
	// C++ only. An entry can be null.
	const LocalVector<Ref<OpenStreetMapStyleRule>> &get_rule_list() const { return rules; }
	// C++ only. The OpenStreetMap2D::ColorCategory of what a rule fills: that of its first known value, or -1.
	static int get_rule_category(const Ref<OpenStreetMapStyleRule> &p_rule);
};
