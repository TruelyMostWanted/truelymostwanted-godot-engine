/**************************************************************************/
/*  open_street_map_editor_plugin.h                                       */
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

#include "../open_street_map_2d.h"

#include "editor/inspector/editor_inspector.h"
#include "editor/inspector/editor_properties.h"
#include "editor/plugins/editor_plugin.h"

class ColorPickerButton;

// The row of a color override. Off: it shows the color of the style, dimmed, and the tick starts with that color.
class EditorPropertyOpenStreetMapColor : public EditorPropertyColor {
	GDCLASS(EditorPropertyOpenStreetMapColor, EditorPropertyColor);

	ColorPickerButton *color_button = nullptr;
	OpenStreetMap2D::ColorCategory category = OpenStreetMap2D::COLOR_CATEGORY_BACKGROUND;
	Ref<OpenStreetMapStyle> shown_style; // Followed, so that the row shows its new colors.

	OpenStreetMap2D *_get_node() const;
	bool _is_on() const { return get_edited_property_value().get_type() == Variant::COLOR; }
	void _toggle();
	void _accessibility_toggle(const Variant &p_data);

protected:
	void _notification(int p_what);
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

public:
	virtual void update_property() override;
	virtual bool is_cache_valid() const override;

	// Where a click sets or clears the tick, as EditorProperty draws it.
	Rect2 get_tick_rect();
	ColorPickerButton *get_color_button() const { return color_button; }

	EditorPropertyOpenStreetMapColor(OpenStreetMap2D::ColorCategory p_category);
};

// The row of a rule in the list of a style. Its text is what the rule draws, such as "highway: primary".
class EditorPropertyOpenStreetMapRule : public EditorPropertyResource {
	GDCLASS(EditorPropertyOpenStreetMapRule, EditorPropertyResource);

	static constexpr int MAX_SHOWN_VALUES = 3;

	Button *rule_button = nullptr;
	Ref<OpenStreetMapStyleRule> shown_rule; // Followed, so that the row shows its new key and values.

	void _update_text();

protected:
	void _notification(int p_what);

public:
	virtual void update_property() override;

	static String get_rule_text(const Ref<OpenStreetMapStyleRule> &p_rule);

	EditorPropertyOpenStreetMapRule(Object *p_object, const String &p_path);
};

class EditorInspectorPluginOpenStreetMap : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginOpenStreetMap, EditorInspectorPlugin);

	void _create_style(const Variant &p_object);

public:
	// The node of the inspector, the first one if several are selected. Null if it is no OpenStreetMap2D.
	static OpenStreetMap2D *get_map_node(Object *p_object);

	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class OpenStreetMapEditorPlugin : public EditorPlugin {
	GDCLASS(OpenStreetMapEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "OpenStreetMap"; }

	OpenStreetMapEditorPlugin();
};
