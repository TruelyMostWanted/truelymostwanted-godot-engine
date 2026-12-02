/**************************************************************************/
/*  markdown_edit.cpp                                                     */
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

#include "markdown_edit.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/timer.h"
#include "scene/resources/syntax_highlighter.h"

void MarkdownEdit::_setup_highlighter() {
	Ref<CodeHighlighter> highlighter;
	highlighter.instantiate();
	// Headings, code and quotes by their delimiters; the colors are fixed (readable on dark and light backgrounds).
	highlighter->add_color_region("```", "```", Color(0.82, 0.62, 0.4));
	highlighter->add_color_region("~~~", "~~~", Color(0.82, 0.62, 0.4));
	highlighter->add_color_region("`", "`", Color(0.82, 0.62, 0.4), true);
	highlighter->add_color_region("<!--", "-->", Color(0.5, 0.55, 0.6));
	highlighter->add_color_region("#", "", Color(0.45, 0.7, 1.0), true);
	highlighter->add_color_region("> ", "", Color(0.6, 0.65, 0.7), true);
	set_syntax_highlighter(highlighter);
}

void MarkdownEdit::_clear_marks() {
	const int lines = get_line_count();
	for (int line : marked_lines) {
		if (line >= 0 && line < lines) {
			set_line_gutter_text(line, issue_gutter, String());
			set_line_gutter_metadata(line, issue_gutter, Variant());
		}
	}
	marked_lines.clear();
}

// The Markdown to check: the bound one, else an own one that holds the text of the edit.
Ref<Markdown> MarkdownEdit::_get_source() {
	if (markdown.is_valid()) {
		return markdown;
	}
	if (own_markdown.is_null()) {
		own_markdown.instantiate();
	}
	syncing = true;
	own_markdown->set_text(get_text());
	syncing = false;
	return own_markdown;
}

void MarkdownEdit::_run_checks() {
	if (!live_checks) {
		_clear_marks();
		return;
	}
	const Ref<Markdown> source = _get_source();
	validation = source->validate();

	// The outline signal fires when a heading, its level or its line changed.
	uint32_t hash = 5381;
	for (int i = 0; i < source->get_section_count(); i++) {
		hash = hash * 33 + source->get_section_title(i).hash();
		hash = hash * 33 + uint32_t(source->get_section_level(i) * 100003 + source->get_section_line_start(i));
	}
	const bool outline_changed = hash != outline_hash;
	outline_hash = hash;

	_clear_marks();
	HashMap<int, String> messages;
	for (int i = 0; i < validation->get_issue_count(); i++) {
		const int line = validation->get_issue_line(i) - 1;
		if (line < 0 || line >= get_line_count()) {
			continue;
		}
		String &message = messages[line];
		message += (message.is_empty() ? "" : "\n") + validation->get_issue_message(i);
	}
	for (const KeyValue<int, String> &kv : messages) {
		set_line_gutter_text(kv.key, issue_gutter, "!");
		set_line_gutter_item_color(kv.key, issue_gutter, Color(1.0, 0.75, 0.25));
		set_line_gutter_metadata(kv.key, issue_gutter, kv.value);
		marked_lines.push_back(kv.key);
	}
	emit_signal(SNAME("validation_changed"));
	if (outline_changed) {
		emit_signal(SNAME("outline_changed"));
	}
}

void MarkdownEdit::_flush() {
	timer->stop();
	if (markdown.is_valid()) {
		syncing = true;
		markdown->set_text(get_text());
		syncing = false;
	}
	_run_checks();
}

void MarkdownEdit::_text_changed() {
	if (syncing) {
		return;
	}
	if (markdown.is_null() && !live_checks) {
		return;
	}
	if (is_inside_tree() && check_delay > 0.0) {
		timer->start(check_delay);
	} else {
		_flush();
	}
}

void MarkdownEdit::_markdown_changed() {
	if (syncing || markdown.is_null() || markdown->get_text() == get_text()) {
		return;
	}
	const int line = get_caret_line();
	const int column = get_caret_column();
	syncing = true;
	set_text(markdown->get_text());
	syncing = false;
	if (line < get_line_count()) {
		set_caret_line(line);
		set_caret_column(MIN(column, get_line(line).length()));
	}
	timer->stop();
	_run_checks();
}

void MarkdownEdit::set_markdown(const Ref<Markdown> &p_markdown) {
	if (markdown == p_markdown) {
		return;
	}
	const Callable changed = callable_mp(this, &MarkdownEdit::_markdown_changed);
	if (markdown.is_valid()) {
		markdown->disconnect(SNAME("changed"), changed);
	}
	markdown = p_markdown;
	if (markdown.is_valid()) {
		markdown->connect(SNAME("changed"), changed);
		syncing = true;
		set_text(markdown->get_text());
		syncing = false;
	}
	timer->stop();
	_run_checks();
}

Ref<Markdown> MarkdownEdit::get_markdown() {
	if (markdown.is_valid() && !timer->is_stopped()) {
		_flush(); // The text typed since the last check.
	}
	return markdown;
}

void MarkdownEdit::set_live_checks(bool p_enabled) {
	if (live_checks == p_enabled) {
		return;
	}
	live_checks = p_enabled;
	_run_checks();
}

void MarkdownEdit::set_check_delay(double p_seconds) {
	check_delay = MAX(p_seconds, 0.0);
}

void MarkdownEdit::check_now() {
	_flush();
}

TypedArray<MarkdownSection> MarkdownEdit::get_sections() {
	if (markdown.is_valid() && !timer->is_stopped()) {
		_flush();
	}
	return _get_source()->get_sections();
}

String MarkdownEdit::get_tooltip(const Point2 &p_pos) const {
	const Vector2i hovered = get_hovered_gutter();
	if (hovered.x == issue_gutter && hovered.y >= 0 && hovered.y < get_line_count()) {
		const String message = get_line_gutter_metadata(hovered.y, issue_gutter);
		if (!message.is_empty()) {
			return message;
		}
	}
	return CodeEdit::get_tooltip(p_pos);
}

void MarkdownEdit::_notification(int p_what) {
	// The default highlighter comes with the tree, not the constructor: a default value of the property must not be
	// an instance (docs and the C# glue read the defaults).
	if (p_what == NOTIFICATION_ENTER_TREE && get_syntax_highlighter().is_null()) {
		_setup_highlighter();
	}
}

void MarkdownEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_markdown", "markdown"), &MarkdownEdit::set_markdown);
	ClassDB::bind_method(D_METHOD("get_markdown"), &MarkdownEdit::get_markdown);
	ClassDB::bind_method(D_METHOD("set_live_checks", "enabled"), &MarkdownEdit::set_live_checks);
	ClassDB::bind_method(D_METHOD("is_live_checks"), &MarkdownEdit::is_live_checks);
	ClassDB::bind_method(D_METHOD("set_check_delay", "seconds"), &MarkdownEdit::set_check_delay);
	ClassDB::bind_method(D_METHOD("get_check_delay"), &MarkdownEdit::get_check_delay);
	ClassDB::bind_method(D_METHOD("check_now"), &MarkdownEdit::check_now);
	ClassDB::bind_method(D_METHOD("get_validation"), &MarkdownEdit::get_validation);
	ClassDB::bind_method(D_METHOD("get_sections"), &MarkdownEdit::get_sections);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "markdown", PROPERTY_HINT_RESOURCE_TYPE, "Markdown"), "set_markdown", "get_markdown");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "live_checks"), "set_live_checks", "is_live_checks");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "check_delay", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:s"), "set_check_delay", "get_check_delay");

	ADD_SIGNAL(MethodInfo("outline_changed"));
	ADD_SIGNAL(MethodInfo("validation_changed"));
}

MarkdownEdit::MarkdownEdit() {
	timer = memnew(Timer);
	timer->set_one_shot(true);
	timer->set_wait_time(check_delay);
	add_child(timer, false, INTERNAL_MODE_FRONT);
	timer->connect("timeout", callable_mp(this, &MarkdownEdit::_flush));

	// The gutter of the marks of the checks.
	add_gutter();
	issue_gutter = get_gutter_count() - 1;
	set_gutter_name(issue_gutter, "markdown_issues");
	set_gutter_type(issue_gutter, TextEdit::GUTTER_TYPE_STRING);
	set_gutter_width(issue_gutter, 16);
	set_gutter_draw(issue_gutter, true);
	set_gutter_overwritable(issue_gutter, false);

	// `text_changed` comes from typing, `text_set` from set_text() (which does not emit `text_changed`).
	connect("text_changed", callable_mp(this, &MarkdownEdit::_text_changed));
	connect("text_set", callable_mp(this, &MarkdownEdit::_text_changed));
}
