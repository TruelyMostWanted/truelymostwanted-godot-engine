/**************************************************************************/
/*  color_token_theme.h                                                   */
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

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_dictionary.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/theme.h"

// A theme that takes its colors from ColorTokenServer (#938). It has the items of `source` and puts the color of a
// token into each linked one, in memory. Only its own three properties are saved.
class ColorTokenTheme : public Theme {
	GDCLASS(ColorTokenTheme, Theme);

	// A path such as "Label/colors/font_color" or "Button/styles/normal:bg_color".
	struct Link {
		StringName type;
		StringName item;
		StringName property; // Of the style box. Empty for a color item.
	};

	// A link of the engine, for an item of the default theme.
	struct EngineLink {
		Link link;
		StringName token;
	};

	struct IconTarget {
		StringName type;
		StringName item;
		Ref<DPITexture> icon; // Of the default theme.
	};

	struct ColorTarget {
		StringName type;
		StringName item;
		StringName token;
	};

	struct StyleTarget {
		Ref<StyleBox> style;
		StringName property;
		StringName token;
	};

	// An entry of `color_links`, in the order in which they are added.
	struct OwnLink {
		String path;
		StringName token;
		int depth = 0; // Number of types up to the last base type: a base type has fewer.
		uint32_t index = 0; // In the dictionary.

		bool operator<(const OwnLink &p_other) const { return depth != p_other.depth ? depth < p_other.depth : index < p_other.index; }
	};

	Ref<Theme> source;
	TypedDictionary<String, StringName> color_links; // Always read-only: a change replaces the whole dictionary.
	bool built_in_links = true;
	bool change_queued = false;
	uint64_t colors_flush = 0; // The flush of ColorTokenServer whose colors this theme has.

	bool is_listening = false; // To ColorTokenServer, since the first update on the main thread.
	// What the links color. Another look only sets these colors, the items stay.
	LocalVector<ColorTarget> color_targets;
	LocalVector<StyleTarget> style_targets;
	LocalVector<IconTarget> icon_targets;
	HashMap<Color, HashMap<Ref<DPITexture>, Ref<DPITexture>>> colored_icons; // By color, so each look draws its icons once.
	HashSet<String> reported_links; // Each wrong link is reported once.

	// By path, made once for a default theme.
	mutable HashMap<String, EngineLink> engine_links;
	mutable ObjectID engine_links_theme;

	const HashMap<String, EngineLink> &_get_engine_links() const;
	// Also for a parent class: a control would take that item before one of the default theme.
	bool _is_set_in_source(DataType p_data_type, const StringName &p_item, const Vector<StringName> &p_types) const;
	bool _is_set_in_source(const Link &p_link, const Vector<StringName> &p_types) const;
	void _add_engine_links(HashMap<String, Ref<StyleBox>> &r_own_styles);
	// A control looks for an item in this theme with all its types before it looks in the default theme. So an item
	// without a link needs a place here if a base type has a linked one: CheckBox has an empty box, Button a filled one.
	void _keep_default_items(const HashMap<String, Ref<StyleBox>> &p_own_styles);
	Ref<DPITexture> _get_colored_icon(const Ref<DPITexture> &p_icon, const Color &p_color);

	static bool _parse_path(const String &p_path, Link &r_link);
	// The type, its bases as a type variation, and the classes above it.
	Vector<StringName> _get_type_chain(const StringName &p_type) const;
	Ref<StyleBox> _find_style(const Link &p_link, const HashMap<String, Ref<StyleBox>> &p_own_styles) const;
	bool _is_known_color(const Link &p_link) const;

	void _queue_change();
	void _update_deferred();
	void _build();
	void _add_link(const String &p_path, const StringName &p_token, HashMap<String, Ref<StyleBox>> &r_own_styles);
	// Copies the style box if this theme has no own one yet.
	Ref<StyleBox> _add_style_target(const Link &p_link, const Ref<StyleBox> &p_style, const StringName &p_token, HashMap<String, Ref<StyleBox>> &r_own_styles);
	void _set_target_colors();
	void _on_source_changed();
	void _on_colors_changed();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

	virtual void reset_state() override;
	virtual bool _is_listing_items() const override { return false; } // Built from the links, never saved.

public:
	// An item that can be linked. A style box has the names of its colors, a color item has none.
	struct LinkableItem {
		StringName name;
		Vector<StringName> properties;
	};

	void set_source(const Ref<Theme> &p_value);
	Ref<Theme> get_source() const { return source; }
	void set_color_links(const TypedDictionary<String, StringName> &p_value);
	TypedDictionary<String, StringName> get_color_links() const { return color_links; }
	void set_built_in_links(bool p_value);
	bool is_built_in_links() const { return built_in_links; }

	void set_color_link(const String &p_path, const StringName &p_token);
	void clear_color_link(const String &p_path);
	StringName get_color_link(const String &p_path) const;

	// C++ only, on the main thread. Builds the items now if a change waits for the end of the frame.
	void update();

	// C++ only, for the inspector. The items of the source and the default theme, only those with a color.
	PackedStringArray get_linkable_types() const;
	// With the items of the base type and of the classes above it. Color items first.
	LocalVector<LinkableItem> get_linkable_items(const StringName &p_type) const;
	// C++ only. False if a link with this path has nothing to color.
	bool has_linked_item(const String &p_path) const;
	// C++ only. The token of the engine for this item, also from the base type, or the usual one for such a color.
	StringName get_suggested_token(const String &p_path) const;

	ColorTokenTheme();
	~ColorTokenTheme();
};
