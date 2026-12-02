/**************************************************************************/
/*  markdown_inspector_plugin.cpp                                         */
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

#include "markdown_inspector_plugin.h"

#include "../markdown.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/timer.h"

String MarkdownInspectorView::get_summary_text(const Ref<Markdown> &p_markdown) {
	const int sections = p_markdown->get_section_count();
	const Ref<DataTableValidation> validation = p_markdown->validate();
	const int issues = validation.is_valid() ? validation->get_issue_count() : 0;
	return vformat(TTR("%s, %s"), vformat(TTRN("%d section", "%d sections", sections), sections), vformat(TTRN("%d issue", "%d issues", issues), issues));
}

void MarkdownInspectorView::_queue_update() {
	update_timer->start(); // Once after a burst of changes (the text editor parses the file again while typing).
}

void MarkdownInspectorView::_update() {
	summary_label->set_text(get_summary_text(markdown));
	if (markdown->get_text().length() > MAX_PREVIEW_LENGTH) {
		preview->set_text(TTR("The file is too long for a preview."));
		return;
	}
	preview->clear();
	preview->append_text(markdown->to_bbcode(14));
}

void MarkdownInspectorView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			markdown->connect_changed(callable_mp(this, &MarkdownInspectorView::_queue_update));
			_update();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			markdown->disconnect_changed(callable_mp(this, &MarkdownInspectorView::_queue_update));
		} break;
	}
}

MarkdownInspectorView::MarkdownInspectorView(const Ref<Markdown> &p_markdown) {
	markdown = p_markdown;

	summary_label = memnew(Label);
	summary_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(summary_label);

	preview = memnew(RichTextLabel);
	preview->set_use_bbcode(true);
	preview->set_selection_enabled(true);
	preview->set_context_menu_enabled(true);
	preview->set_custom_minimum_size(Size2(100, 240) * EDSCALE);
	preview->set_tooltip_text(TTR("The rendered text of the file (read-only). Edit it in the text editor."));
	add_child(preview);

	update_timer = memnew(Timer);
	update_timer->set_one_shot(true);
	update_timer->set_wait_time(UPDATE_DELAY);
	update_timer->connect("timeout", callable_mp(this, &MarkdownInspectorView::_update));
	add_child(update_timer);
}

bool EditorInspectorPluginMarkdown::can_handle(Object *p_object) {
	return Object::cast_to<Markdown>(p_object) != nullptr;
}

void EditorInspectorPluginMarkdown::parse_begin(Object *p_object) {
	add_custom_control(memnew(MarkdownInspectorView(Ref<Markdown>(Object::cast_to<Markdown>(p_object)))));
}

bool EditorInspectorPluginMarkdown::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	return p_path == "text";
}

void EditorInspectorPluginMarkdown::register_plugin() {
	Ref<EditorInspectorPluginMarkdown> plugin;
	plugin.instantiate();
	EditorInspector::add_inspector_plugin(plugin);
}
