/**************************************************************************/
/*  markdown_edit.h                                                       */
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

#include "markdown.h"

#include "scene/gui/code_edit.h"

class Timer;

// A Control to edit Markdown in a game (#617): a CodeEdit with a Markdown highlighter and live checks. The `markdown`
// property is two-way: the text of the edit goes into the Markdown (after `check_delay`), and a change of the
// Markdown from outside shows in the edit. The checks of Markdown.validate() mark the lines in a gutter (the tooltip
// of the mark shows the messages). Without a bound Markdown the control checks its own text.
class MarkdownEdit : public CodeEdit {
	GDCLASS(MarkdownEdit, CodeEdit);

	Ref<Markdown> markdown;
	Ref<Markdown> own_markdown; // The text to check while no Markdown is bound.
	Ref<DataTableValidation> validation;
	Timer *timer = nullptr;
	bool syncing = false; // The text moves between the edit and the Markdown.
	bool live_checks = true;
	double check_delay = 0.3;
	int issue_gutter = -1;
	uint32_t outline_hash = 0;
	LocalVector<int> marked_lines;

	void _text_changed();
	void _markdown_changed();
	void _flush();
	void _run_checks();
	void _clear_marks();
	void _setup_highlighter();
	Ref<Markdown> _get_source();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual String get_tooltip(const Point2 &p_pos) const override;

	void set_markdown(const Ref<Markdown> &p_markdown);
	Ref<Markdown> get_markdown();
	void set_live_checks(bool p_enabled);
	bool is_live_checks() const { return live_checks; }
	void set_check_delay(double p_seconds);
	double get_check_delay() const { return check_delay; }

	// Writes the text into the Markdown and checks it now (otherwise this happens `check_delay` after the last key).
	void check_now();
	Ref<DataTableValidation> get_validation() const { return validation; }
	TypedArray<MarkdownSection> get_sections();

	MarkdownEdit();
};
