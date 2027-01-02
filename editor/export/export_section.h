/**************************************************************************/
/*  export_section.h                                                      */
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

#include "scene/gui/foldable_container.h"

class Label;
class VBoxContainer;

// One part of the export options that folds. It knows its options by their control, and can show only some of them.
class ExportSection : public FoldableContainer {
	GDCLASS(ExportSection, FoldableContainer);

	struct Option {
		Control *control = nullptr;
		Control *row = nullptr; // The control with its label.
		Vector<String> words; // What the search looks at, not translated.
		bool note = false; // Only a text, hidden while something is searched.
		bool available = true;
		bool is_default = true;
	};
	LocalVector<Option> options;

	StringName id;
	VBoxContainer *content = nullptr;
	Label *summary = nullptr;
	String summary_text;
	bool summary_is_error = false;
	String filter_text;
	bool only_not_default = false;
	bool updating_style = false;

	bool _is_found(const Option &p_option) const;
	void _update_style();
	void _update_summary(const String &p_text, bool p_is_error);
	void _add(Control *p_control, Control *p_row, const Vector<String> &p_words, bool p_note);
	Option *_find_option(const Control *p_control);
	static void _wrap(Label *p_label);

protected:
	void _notification(int p_what);

public:
	StringName get_id() const { return id; }
	VBoxContainer *get_content() const { return content; }

	// Adds a label with the control below it. Returns the row, for what belongs to the same option.
	VBoxContainer *add_option(const String &p_label, Control *p_control);
	// Adds a control that has its text itself.
	void add_control(Control *p_control, const Vector<String> &p_words);
	void add_note(Control *p_control);

	void set_option_default(const Control *p_control, bool p_is_default);
	void set_option_available(const Control *p_control, bool p_available);

	// What is set in here, at the right of the title.
	void set_summary(const String &p_text, bool p_is_error = false);

	// Shows the options that match and returns their number. An empty text and `false` show everything again.
	int filter_options(const String &p_text, bool p_only_not_default);
	// The text of a search at the right of the title.
	void show_found(int p_count);

	ExportSection(const StringName &p_id, const String &p_title);
};
