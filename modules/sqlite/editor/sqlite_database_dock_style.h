/**************************************************************************/
/*  sqlite_database_dock_style.h                                          */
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

#include "core/object/ref_counted.h"
#include "scene/resources/style_box_flat.h"

class Button;
class ConfirmationDialog;
class Control;
class DataTableGrid;
class Label;
class LineEdit;
class OptionButton;
class PanelContainer;
class Tree;
class Window;

// The look of the SQLite Database dock and its dialogs, as drawn in the mock-ups (#877): flat panels, a title bar, a
// header bar per list, flat buttons with a blue main button, dark inputs. All colors are here; sizes are scaled with
// EDSCALE. The dark theme uses the colors of the mock-ups, a light theme derives them from the editor theme.
struct SQLiteDatabaseDockStyle {
private:
	static SQLiteDatabaseDockStyle _make(const Color &p_base, const Color &p_accent, const Color &p_font);

public:
	Color panel; // The dock and dialog body.
	Color title; // The title bar, the status line.
	Color head; // The header bar of a list, the toolbar.
	Color table_header; // The column titles of a grid.
	Color button;
	Color primary;
	Color primary_text;
	Color input;
	Color selected; // The selected list item.
	Color border;
	Color text;
	Color text_head;
	Color text_dim;
	Color text_faint;
	Color number;
	Color row_alt;
	Color type_name; // The declared type in a column title.
	Color warning_text;
	Color accent; // A pending cell.

	static SQLiteDatabaseDockStyle make(const Control *p_for);
	static SQLiteDatabaseDockStyle make(const Window *p_for);

	Ref<StyleBoxFlat> box(const Color &p_color, int p_radius = 0, int p_margin_x = 0, int p_margin_y = 0) const;
	void style_button(Button *p_button, bool p_primary = false, bool p_flat = false) const;
	void style_line_edit(LineEdit *p_edit) const;
	void style_option_button(OptionButton *p_button) const;
	void style_tree(Tree *p_tree, bool p_list) const;
	void style_grid(DataTableGrid *p_grid) const;
	// A bar: a PanelContainer with the color and the padding.
	void style_bar(PanelContainer *p_panel, const Color &p_color, int p_margin_x, int p_margin_y) const;
	// The body, the main button (the OK button) and the Cancel button of a dialog.
	void style_dialog(ConfirmationDialog *p_dialog) const;
	void style_label(Label *p_label, const Color &p_color, int p_size_delta = 0) const;
};
