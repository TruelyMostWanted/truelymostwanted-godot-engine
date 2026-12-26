/**************************************************************************/
/*  color_token_theme_editor_plugin.h                                     */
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
#include "scene/resources/color_token_theme.h"

class Label;
class OptionButton;
class PanelContainer;
class PopupMenu;

// Fork (#938): the links of a ColorTokenTheme, one row per link. Items and tokens are chosen from lists, nobody types
// a path. Every change is one undo step.
class EditorPropertyColorLinks : public EditorProperty {
	GDCLASS(EditorPropertyColorLinks, EditorProperty);

	struct Row {
		String path;
		Label *path_label = nullptr;
		OptionButton *token_button = nullptr;
		Button *remove_button = nullptr;
		VBoxContainer *messages = nullptr;
	};

	Ref<ColorTokenTheme> theme;
	LocalVector<Row> rows;
	String added_path; // Gets the focus when its row is there.
	int removed_row = -1; // It had the focus.

	PanelContainer *container = nullptr;
	VBoxContainer *row_box = nullptr;
	Button *add_button = nullptr;
	PopupMenu *type_menu = nullptr;

	void _update_rows();
	void _build_rows(const PackedStringArray &p_paths);
	void _add_message(VBoxContainer *p_box, const String &p_text);
	void _focus_row(const String &p_path);

	void _commit(const TypedDictionary<String, StringName> &p_links, const String &p_action);
	void _token_selected(int p_index, int p_row);
	void _remove_pressed(int p_row);

	void _popup_types();
	void _fill_focused_menu();
	void _fill_item_menu(PopupMenu *p_menu, const String &p_type);
	void _item_chosen(int p_index, PopupMenu *p_menu);

protected:
	void _notification(int p_what);
	virtual void _set_read_only(bool p_read_only) override;

public:
	// What is wrong with a link: no such item, no such token, or both. Empty if it works.
	static PackedStringArray get_link_messages(const Ref<ColorTokenTheme> &p_theme, const String &p_path, const StringName &p_token);

	virtual void update_property() override;
	virtual bool is_colored(ColorationMode p_mode) override { return p_mode == COLORATION_CONTAINER_RESOURCE; }

	EditorPropertyColorLinks(const Ref<ColorTokenTheme> &p_theme);
};

class EditorInspectorPluginColorTokenTheme : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginColorTokenTheme, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class ColorTokenThemeEditorPlugin : public EditorPlugin {
	GDCLASS(ColorTokenThemeEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "ColorTokenTheme"; }

	ColorTokenThemeEditorPlugin();
};
