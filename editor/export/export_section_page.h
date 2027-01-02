/**************************************************************************/
/*  export_section_page.h                                                 */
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

#include "editor/export/editor_export_preset.h"
#include "scene/gui/box_container.h"

class Button;
class CheckButton;
class EditorInspector;
class EditorProperty;
class ExportSection;
class HFlowContainer;
class Label;
class LineEdit;
class ScrollContainer;
class TextureRect;

// All options of a preset on one page: the ones of the platform in an Inspector, the others in sections below it,
// with one search for everything.
class ExportSectionPage : public VBoxContainer {
	GDCLASS(ExportSectionPage, VBoxContainer);

	Ref<EditorExportPreset> preset;
	ScrollContainer *scroll_area = nullptr;
	LocalVector<ExportSection *> sections; // The first one holds the Inspector.
	PackedStringArray open_sections;
	bool folding = false; // Sections are folded by code.
	bool leaving_field = false;

	HFlowContainer *filter_bar = nullptr;
	LineEdit *options_filter = nullptr;
	CheckButton *not_default = nullptr;
	CheckButton *advanced_options = nullptr;

	ExportSection *platform_section = nullptr;
	TextureRect *platform_logo = nullptr;
	EditorInspector *parameters = nullptr;

	VBoxContainer *nothing_found = nullptr;
	Label *nothing_found_label = nullptr;
	Button *show_all_button = nullptr;

	bool _is_filtering() const;
	void _update_preset_flags();
	void _filter_changed();
	void _not_default_pressed();
	void _advanced_options_pressed();
	void _rebuild_options();
	void _leave_field();
	void _option_edited(const String &p_option);
	void _section_folded(bool p_folded, ExportSection *p_section);
	void _show_option_step(const StringName &p_option, int p_frames);

	static int _count_options(const Node *p_node);
	static EditorProperty *_find_option(Node *p_node, const StringName &p_option);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The search and its switches. It stands outside of the page, so that it stays visible while the page scrolls.
	Control *get_filter_bar() const;
	void set_scroll_area(ScrollContainer *p_scroll_area) { scroll_area = p_scroll_area; }

	ExportSection *add_section(const StringName &p_id, const String &p_title);

	// Shows the options of a preset. `apply_filter()` or `update_summary()` follows when the other sections are filled.
	void edit(const Ref<EditorExportPreset> &p_preset);
	void apply_filter();
	// After a change of an option. It hides nothing, so that no field goes away while somebody types.
	void update_summary();
	// Forgets the Inspector, because the options themselves are different ones now.
	void clear_options();
	// Without a search and with all options, as at the start.
	void show_all();
	void show_option(const StringName &p_option);
	void focus_filter();

	ExportSectionPage();
};
