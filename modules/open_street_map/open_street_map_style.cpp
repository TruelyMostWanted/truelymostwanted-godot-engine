/**************************************************************************/
/*  open_street_map_style.cpp                                             */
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

#include "open_street_map_style.h"

#include "open_street_map_2d.h" // For the names of the categories.

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

int OpenStreetMapStyle::Matcher::get_rule(const OpenStreetMapData &p_data, const OpenStreetMapFeature &p_feature) const {
	int32_t rule = -1;
	for (int i = 0; i < p_feature.tag_count; i++) {
		const OpenStreetMapTag &tag = p_data.tags[p_feature.first_tag + i];
		const Key *key = keys.getptr(tag.key);
		if (!key) {
			continue;
		}
		rule = MAX(rule, key->any_value);
		const int32_t *value = key->values.getptr(tag.value);
		if (value) {
			rule = MAX(rule, *value);
		}
	}
	return rule;
}

OpenStreetMapStyle::Matcher::Matcher(const OpenStreetMapStyle &p_style, const OpenStreetMapData &p_data) {
	HashMap<String, int32_t> places;
	places.reserve(p_data.strings.size());
	for (uint32_t i = 0; i < p_data.strings.size(); i++) {
		places.insert(p_data.strings[i], i);
	}
	for (uint32_t i = 0; i < p_style.rules.size(); i++) {
		const Ref<OpenStreetMapStyleRule> &rule = p_style.rules[i];
		if (rule.is_null() || rule->get_tag_key().is_empty()) {
			continue;
		}
		const int32_t *key_place = places.getptr(rule->get_tag_key());
		if (!key_place) {
			continue;
		}
		Key &key = keys[*key_place];
		const PackedStringArray values = rule->get_tag_values();
		if (values.is_empty()) {
			key.any_value = i;
		}
		for (const String &value : values) {
			const int32_t *value_place = places.getptr(value);
			if (value_place) {
				key.values[*value_place] = i;
			}
		}
	}
}

// The built-in look, from bottom to top. It also names the category of its tags, for the rules of every style.
static const struct {
	OpenStreetMap2D::ColorCategory category;
	const char *tag_key;
	const char *tag_values; // Empty = all.
	uint32_t color;
	float width;
	uint32_t outline_color;
	float outline_width;
	float min_pixels_per_meter;
} built_in_looks[] = {
	{ OpenStreetMap2D::COLOR_CATEGORY_BUILT_UP_AREA, "landuse", "residential,commercial,retail,industrial,construction", 0xe6e1d5, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_GRASS, "landuse", "meadow,grass,village_green,recreation_ground,cemetery,allotments,greenfield", 0xcfe0b0, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_GRASS, "natural", "grassland,scrub,heath", 0xcfe0b0, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_GRASS, "leisure", "park,garden,pitch,playground", 0xb9d998, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_FARMLAND, "landuse", "farmland", 0xe6dfb4, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_FARMLAND, "landuse", "orchard,vineyard", 0xc5d49a, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_FOREST, "landuse", "forest", 0x9cc487, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_FOREST, "natural", "wood", 0x9cc487, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_SAND, "natural", "beach,sand", 0xf3e2ab, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_WATER, "natural", "water", 0x8fbfe0, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_WATER, "landuse", "reservoir,basin", 0x8fbfe0, 0, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_RIVERS, "waterway", "river,stream,canal,drain,ditch", 0x8fbfe0, 3, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_RAILS, "railway", "rail,light_rail,narrow_gauge,tram", 0xb9b1a3, 2, 0, 0, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_PATHS, "highway", "footway,path,steps,track,cycleway", 0xc9a27a, 1.6f, 0, 0, 0.6f },
	{ OpenStreetMap2D::COLOR_CATEGORY_SIDE_STREETS, "highway", "residential,living_street,unclassified,service", 0xffffff, 5, 0xb9b1a3, 0.8f, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_SIDE_STREETS, "highway", "pedestrian", 0xf3e3cf, 6, 0xb9b1a3, 0.8f, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_MAIN_ROADS, "highway", "motorway,motorway_link,trunk,trunk_link,primary,primary_link,secondary,secondary_link,tertiary,tertiary_link", 0xfad473, 9, 0xb88c33, 1, 0 },
	{ OpenStreetMap2D::COLOR_CATEGORY_BUILDINGS, "building", "", 0xc9b7a6, 0, 0x93806f, 0.8f, 0 },
};

int OpenStreetMapStyle::get_rule_category(const Ref<OpenStreetMapStyleRule> &p_rule) {
	const String key = p_rule->get_tag_key();
	const PackedStringArray values = p_rule->get_tag_values();
	for (const auto &look : built_in_looks) {
		if (key == look.tag_key && look.tag_values[0] == '\0') {
			return look.category;
		}
	}
	for (const String &value : values) {
		for (const auto &look : built_in_looks) {
			if (key == look.tag_key && String(look.tag_values).split(",").has(value)) {
				return look.category;
			}
		}
	}
	return -1;
}

Ref<OpenStreetMapStyle> OpenStreetMapStyle::create_default() {
	TypedArray<OpenStreetMapStyleRule> list;
	for (const auto &look : built_in_looks) {
		Ref<OpenStreetMapStyleRule> rule;
		rule.instantiate();
		rule->set_tag_key(look.tag_key);
		rule->set_tag_values(String(look.tag_values).split(",", false));
		rule->set_color(Color::hex((look.color << 8) | 0xff));
		if (look.width > 0.0f) {
			rule->set_width(look.width);
		}
		if (look.outline_width > 0.0f) {
			rule->set_outline_color(Color::hex((look.outline_color << 8) | 0xff));
			rule->set_outline_width(look.outline_width);
		}
		rule->set_min_pixels_per_meter(look.min_pixels_per_meter);
		list.push_back(rule);
	}
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	style->set_rules(list);
	return style;
}

void OpenStreetMapStyle::set_background_color(const Color &p_background_color) {
	if (background_color == p_background_color) {
		return;
	}
	background_color = p_background_color;
	emit_changed();
}

void OpenStreetMapStyle::set_rules(const TypedArray<OpenStreetMapStyleRule> &p_rules) {
	// Counted connections: the same rule can stand in the list twice.
	const Callable rule_changed = callable_mp((Resource *)this, &Resource::emit_changed);
	for (const Ref<OpenStreetMapStyleRule> &rule : rules) {
		if (rule.is_valid()) {
			rule->disconnect_changed(rule_changed);
		}
	}
	rules.resize(p_rules.size());
	for (uint32_t i = 0; i < rules.size(); i++) {
		rules[i] = p_rules[i];
		if (rules[i].is_valid()) {
			rules[i]->connect_changed(rule_changed, CONNECT_REFERENCE_COUNTED);
		}
	}
	emit_changed();
}

TypedArray<OpenStreetMapStyleRule> OpenStreetMapStyle::get_rules() const {
	TypedArray<OpenStreetMapStyleRule> list;
	list.resize(rules.size());
	for (uint32_t i = 0; i < rules.size(); i++) {
		list[i] = rules[i];
	}
	return list;
}

void OpenStreetMapStyle::_bind_methods() {
	ClassDB::bind_static_method("OpenStreetMapStyle", D_METHOD("create_default"), &OpenStreetMapStyle::create_default);
	ClassDB::bind_method(D_METHOD("set_background_color", "background_color"), &OpenStreetMapStyle::set_background_color);
	ClassDB::bind_method(D_METHOD("get_background_color"), &OpenStreetMapStyle::get_background_color);
	ClassDB::bind_method(D_METHOD("set_rules", "rules"), &OpenStreetMapStyle::set_rules);
	ClassDB::bind_method(D_METHOD("get_rules"), &OpenStreetMapStyle::get_rules);

	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "background_color"), "set_background_color", "get_background_color");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rules", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("OpenStreetMapStyleRule")), "set_rules", "get_rules");
}
