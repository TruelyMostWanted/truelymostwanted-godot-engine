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
class SyntaxHighlighter;
class Tree;
class Window;

// The look of the SQLite Database dock and its dialogs, as drawn in the mock-ups (#877): flat panels, a title bar, a header
// bar per list, flat buttons with a blue main button, dark inputs. The editor theme owns it (DataFileStyles, #893): the controls
// get a type variation here, and the palette is read from the theme type "FileData" for the code that colors single items.
struct SQLiteDatabaseDockStyle {
	Color panel; // The dock and dialog body.
	Color title; // The title bar, the status line.
	Color head; // The header bar of a list, the toolbar.
	Color table_header; // The column titles of a grid.
	Color input;
	Color text;
	Color text_head;
	Color text_dim;
	Color text_faint;
	Color number;
	Color accent; // A pending cell.
	Color bad_background; // The row of a failed write.

	static SQLiteDatabaseDockStyle make(const Control *p_for);
	static SQLiteDatabaseDockStyle make(const Window *p_for);

	static void style_button(Button *p_button, bool p_primary = false, bool p_flat = false);
	static void style_line_edit(LineEdit *p_edit);
	static void style_option_button(OptionButton *p_button);
	static void style_tree(Tree *p_tree, bool p_list);
	static void style_grid(DataTableGrid *p_grid);
	// A bar: a PanelContainer with the variation (FileDataPanel, FileDataTabBar, FileDataHeadBar, FileDataTitleBar).
	static void style_bar(PanelContainer *p_panel, const StringName &p_variation);
	// The body, the main button (the OK button) and the Cancel button of a dialog. Call it once, in the constructor.
	static void style_dialog(ConfirmationDialog *p_dialog);
	static void style_label(Label *p_label, const StringName &p_variation);

	// The colors of SQL, from the script editor. `p_table_words` adds the types and rules of a CREATE TABLE statement.
	Ref<SyntaxHighlighter> make_sql_highlighter(bool p_table_words = false) const;
};
