/**************************************************************************/
/*  export_problem_panel.h                                                */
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

#include "editor/export/export_preset_check.h"
#include "scene/gui/panel_container.h"

class Button;
class HBoxContainer;
class Label;
class ScrollContainer;
class VBoxContainer;

// What is wrong with a preset, each problem with the button that helps. Hidden when there is nothing.
class ExportProblemPanel : public PanelContainer {
	GDCLASS(ExportProblemPanel, PanelContainer);

	Vector<ExportProblem> problems;
	int blocking_count = 0;
	bool compact = false;
	int height_limit = 0;
	bool updating_style = false;

	Label *heading = nullptr;
	HBoxContainer *fold_row = nullptr; // Stands in for the heading when the panel is compact.
	Button *fold_arrow = nullptr;
	Button *fold_button = nullptr;
	ScrollContainer *scroll_area = nullptr;
	VBoxContainer *rows = nullptr;

	void _fill();
	void _update_style();
	void _update_heading();
	void _update_height();
	void _fold_arrow_pressed();
	void _row_pressed(int p_index);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_problems(const Vector<ExportProblem> &p_problems, int p_blocking_count);
	const Vector<ExportProblem> &get_problems() const { return problems; }

	// One line that opens with a click.
	void set_compact(bool p_compact);
	// Scrolls in itself above this height. 0: no limit.
	void set_height_limit(int p_height);

	ExportProblemPanel();
};
