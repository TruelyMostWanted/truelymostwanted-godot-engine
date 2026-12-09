/**************************************************************************/
/*  markdown_inspector_plugin.h                                           */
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
#include "scene/gui/box_container.h"

class Label;
class Markdown;
class RichTextLabel;
class Timer;

// The inspector view of a Markdown file: the section and issue count and the rendered preview (to_bbcode), read-only.
// The text is edited in the text editor, the outline in the Data Tree dock (#617).
class MarkdownInspectorView : public VBoxContainer {
	GDCLASS(MarkdownInspectorView, VBoxContainer);

	static constexpr double UPDATE_DELAY = 0.3;
	// Longer texts show the counts only: the preview is rendered again after each change.
	static constexpr int MAX_PREVIEW_LENGTH = 200000;

	Ref<Markdown> markdown;
	Label *summary_label = nullptr;
	RichTextLabel *preview = nullptr;
	Timer *update_timer = nullptr;

	void _queue_update();
	void _update();

protected:
	void _notification(int p_what);

public:
	// "N sections, M issues".
	static String get_summary_text(const Ref<Markdown> &p_markdown);

	MarkdownInspectorView(const Ref<Markdown> &p_markdown);
};

class EditorInspectorPluginMarkdown : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginMarkdown, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	// The text is shown by the preview, not as one long property.
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;

	static void register_plugin();
};
