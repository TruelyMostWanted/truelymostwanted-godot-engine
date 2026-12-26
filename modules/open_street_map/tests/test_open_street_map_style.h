/**************************************************************************/
/*  test_open_street_map_style.h                                          */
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

#include "../open_street_map_style.h"

#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

namespace TestOpenStreetMapStyle {

static Ref<OpenStreetMapStyleRule> _make_rule(const String &p_key, const PackedStringArray &p_values) {
	Ref<OpenStreetMapStyleRule> rule;
	rule.instantiate();
	rule->set_tag_key(p_key);
	rule->set_tag_values(p_values);
	return rule;
}

// One place per entry; each entry holds the tags of one feature: key, value, key, value.
static OpenStreetMapData _make_data(const Vector<PackedStringArray> &p_features) {
	OpenStreetMapData data;
	for (const PackedStringArray &tags : p_features) {
		OpenStreetMapFeature feature;
		feature.first_tag = data.tags.size();
		feature.tag_count = tags.size() / 2;
		for (int i = 0; i < tags.size(); i += 2) {
			int32_t places[2];
			for (int j = 0; j < 2; j++) {
				places[j] = data.strings.find(tags[i + j]);
				if (places[j] < 0) {
					places[j] = data.strings.size();
					data.strings.push_back(tags[i + j]);
				}
			}
			OpenStreetMapTag tag;
			tag.key = places[0];
			tag.value = places[1];
			data.tags.push_back(tag);
		}
		data.features.push_back(feature);
	}
	return data;
}

TEST_CASE("[OpenStreetMap] A new style and a new rule have the documented values") {
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	CHECK(style->get_background_color().is_equal_approx(Color(0.94, 0.93, 0.89, 1)));
	CHECK(style->get_rules().is_empty());

	Ref<OpenStreetMapStyleRule> rule;
	rule.instantiate();
	CHECK(rule->get_tag_key().is_empty());
	CHECK(rule->get_tag_values().is_empty());
	CHECK(rule->get_color().is_equal_approx(Color(0.7, 0.7, 0.7, 1)));
	CHECK(rule->get_width() == 4.0f);
	CHECK(rule->get_outline_color().is_equal_approx(Color(0.4, 0.4, 0.4, 1)));
	CHECK(rule->get_outline_width() == 0.0f);
	CHECK(rule->get_min_pixels_per_meter() == 0.0f);
}

TEST_CASE("[OpenStreetMap] A wrong number changes nothing in a rule") {
	Ref<OpenStreetMapStyleRule> rule;
	rule.instantiate();
	rule->set_width(5);
	rule->set_outline_width(1);
	rule->set_min_pixels_per_meter(2);
	for (float wrong : { -0.1f, float(Math::INF), float(Math::NaN) }) {
		for (const String &property : { String("width"), String("outline_width"), String("min_pixels_per_meter") }) {
			const Variant before = rule->get(property);
			ErrorDetector detector;
			ERR_PRINT_OFF;
			rule->set(property, wrong);
			ERR_PRINT_ON;
			CHECK_MESSAGE(detector.has_error, vformat("No error for %s = %f.", property, wrong));
			CHECK(rule->get(property) == before);
		}
	}
	rule->set_width(0);
	CHECK(rule->get_width() == 0.0f);
}

TEST_CASE("[OpenStreetMap] REQ-5: the built-in look has its 18 rules in their order") {
	const struct {
		const char *key;
		int values;
		const char *first_value;
		const char *color;
		float width;
		const char *outline_color;
		float outline_width;
		float min_pixels_per_meter;
	} expected[] = {
		{ "landuse", 5, "residential", "e6e1d5", 4, "", 0, 0 },
		{ "landuse", 7, "meadow", "cfe0b0", 4, "", 0, 0 },
		{ "natural", 3, "grassland", "cfe0b0", 4, "", 0, 0 },
		{ "leisure", 4, "park", "b9d998", 4, "", 0, 0 },
		{ "landuse", 1, "farmland", "e6dfb4", 4, "", 0, 0 },
		{ "landuse", 2, "orchard", "c5d49a", 4, "", 0, 0 },
		{ "landuse", 1, "forest", "9cc487", 4, "", 0, 0 },
		{ "natural", 1, "wood", "9cc487", 4, "", 0, 0 },
		{ "natural", 2, "beach", "f3e2ab", 4, "", 0, 0 },
		{ "natural", 1, "water", "8fbfe0", 4, "", 0, 0 },
		{ "landuse", 2, "reservoir", "8fbfe0", 4, "", 0, 0 },
		{ "waterway", 5, "river", "8fbfe0", 3, "", 0, 0 },
		{ "railway", 4, "rail", "b9b1a3", 2, "", 0, 0 },
		{ "highway", 5, "footway", "c9a27a", 1.6f, "", 0, 0.6f },
		{ "highway", 4, "residential", "ffffff", 5, "b9b1a3", 0.8f, 0 },
		{ "highway", 1, "pedestrian", "f3e3cf", 6, "b9b1a3", 0.8f, 0 },
		{ "highway", 10, "motorway", "fad473", 9, "b88c33", 1, 0 },
		{ "building", 0, "", "c9b7a6", 4, "93806f", 0.8f, 0 },
	};
	Ref<OpenStreetMapStyle> style = OpenStreetMapStyle::create_default();
	REQUIRE(style.is_valid());
	CHECK(style->get_background_color().is_equal_approx(Color(0.94, 0.93, 0.89, 1)));
	const TypedArray<OpenStreetMapStyleRule> rules = style->get_rules();
	REQUIRE(rules.size() == 18);
	for (int i = 0; i < 18; i++) {
		const Ref<OpenStreetMapStyleRule> rule = rules[i];
		INFO("Rule ", i);
		CHECK(rule->get_tag_key() == expected[i].key);
		REQUIRE(rule->get_tag_values().size() == expected[i].values);
		if (expected[i].values > 0) {
			CHECK(rule->get_tag_values()[0] == expected[i].first_value);
		}
		CHECK(rule->get_color().to_html(false) == expected[i].color);
		CHECK(rule->get_color().a == 1.0f);
		CHECK(rule->get_width() == expected[i].width);
		CHECK(rule->get_outline_width() == expected[i].outline_width);
		if (expected[i].outline_width > 0) {
			CHECK(rule->get_outline_color().to_html(false) == expected[i].outline_color);
		}
		CHECK(rule->get_min_pixels_per_meter() == expected[i].min_pixels_per_meter);
	}
	const Ref<OpenStreetMapStyleRule> main_roads = rules[16];
	for (const String &kind : { String("motorway"), String("trunk"), String("primary"), String("secondary"), String("tertiary") }) {
		CHECK(main_roads->get_tag_values().has(kind));
		CHECK(main_roads->get_tag_values().has(kind + "_link"));
	}
	CHECK(OpenStreetMapStyle::create_default() != style); // A new one each time.
}

TEST_CASE("[OpenStreetMap] REQ-7: the last rule that fits draws a feature") {
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	TypedArray<OpenStreetMapStyleRule> rules;
	rules.push_back(_make_rule("building", {}));
	rules.push_back(_make_rule("highway", { "primary", "secondary" }));
	rules.push_back(Ref<OpenStreetMapStyleRule>()); // An empty entry is skipped.
	rules.push_back(_make_rule("building", { "school" }));
	rules.push_back(_make_rule("", {})); // An empty key fits nothing.
	rules.push_back(_make_rule("highway", { "secondary", "unknown" }));
	style->set_rules(rules);

	const OpenStreetMapData data = _make_data({
			{ "building", "yes" },
			{ "building", "school" },
			{ "highway", "primary" },
			{ "highway", "secondary" },
			{ "highway", "path" },
			{ "highway", "primary", "building", "yes" },
			{ "name", "building" },
			{},
	});
	const OpenStreetMapStyle::Matcher matcher(**style, data);
	const int expected[] = { 0, 3, 1, 5, -1, 1, -1, -1 };
	for (int i = 0; i < 8; i++) {
		CHECK_MESSAGE(matcher.get_rule(data, data.features[i]) == expected[i], "Feature ", i);
	}

	// A general rule at the end wins over the exception before it.
	rules.push_back(_make_rule("building", {}));
	style->set_rules(rules);
	const OpenStreetMapStyle::Matcher second(**style, data);
	CHECK(second.get_rule(data, data.features[1]) == 6);
}

TEST_CASE("[OpenStreetMap] REQ-8: a style tells when it or one of its rules changes") {
	Ref<OpenStreetMapStyle> style;
	style.instantiate();
	Ref<OpenStreetMapStyleRule> rule = _make_rule("highway", {});
	SIGNAL_WATCH(style.ptr(), "changed");
	Array once;
	once.push_back(Array());

	TypedArray<OpenStreetMapStyleRule> rules;
	rules.push_back(rule);
	rules.push_back(Ref<OpenStreetMapStyleRule>());
	rules.push_back(rule); // Twice the same.
	style->set_rules(rules);
	SIGNAL_CHECK("changed", once);

	rule->set_color(Color(1, 0, 0));
	SIGNAL_CHECK("changed", once);
	rule->set_color(Color(1, 0, 0)); // Nothing new.
	SIGNAL_CHECK_FALSE("changed");
	rule->set_width(7);
	SIGNAL_CHECK("changed", once);
	style->set_background_color(Color(0, 0, 0));
	SIGNAL_CHECK("changed", once);

	style->set_rules(TypedArray<OpenStreetMapStyleRule>());
	SIGNAL_CHECK("changed", once);
	rule->set_width(8);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(style.ptr(), "changed");
}

} // namespace TestOpenStreetMapStyle
