/**************************************************************************/
/*  responsive_container_editor_plugin.h                                  */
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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/responsive_container.h"

class HBoxContainer;
class Label;
class PanelContainer;
class VBoxContainer;

// A picture of every layout of a ResponsiveContainer with the names of its children. Only to look at, it never changes the container.
class ResponsiveLayoutsPreview : public MarginContainer {
	GDCLASS(ResponsiveLayoutsPreview, MarginContainer);

	struct Box {
		String name;
		int width = 0; // The real one of the child.
	};

	struct Card {
		PanelContainer *panel = nullptr;
		Label *used = nullptr;
		Ref<ResponsiveRule> rule; // Null: the own values of the container.
	};

	ObjectID container_id;
	PanelContainer *back = nullptr;
	Label *title = nullptr;
	Label *now = nullptr;
	VBoxContainer *list = nullptr;
	Vector<Card> cards;
	Array shown; // What the cards show, to build them again only after a change.
	bool update_queued = false;

	ResponsiveContainer *_get_container() const;
	Vector<Box> _get_boxes(const ResponsiveContainer *p_container) const;
	Label *_add_label(Node *p_parent, const String &p_text, const Color &p_color, int p_font_size) const;
	Control *_make_picture(const ResponsiveContainer *p_container, const Ref<ResponsiveRule> &p_rule, const Vector<Box> &p_boxes) const;
	void _add_card(const ResponsiveContainer *p_container, const Ref<ResponsiveRule> &p_rule, const String &p_name, const String &p_limits, const Vector<Box> &p_boxes);

	void _queue_update();
	void _update();
	void _node_renamed(Node *p_node);

protected:
	void _notification(int p_what);

public:
	// "ratio from 1.0", "width from 600 px" or both.
	static String describe_limits(const Ref<ResponsiveRule> &p_rule);

	virtual Size2 get_desired_size() const override;

	void edit(ResponsiveContainer *p_container);

	ResponsiveLayoutsPreview();
};

class EditorInspectorPluginResponsiveContainer : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginResponsiveContainer, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class ResponsiveContainerEditorPlugin : public EditorPlugin {
	GDCLASS(ResponsiveContainerEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "ResponsiveContainer"; }

	ResponsiveContainerEditorPlugin();
};
