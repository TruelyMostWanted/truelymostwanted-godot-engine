/**************************************************************************/
/*  sqlite_database_dock_style.cpp                                        */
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

#include "sqlite_database_dock_style.h"

#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/tree.h"
#include "scene/main/window.h"
#include "scene/resources/syntax_highlighter.h"

template <typename T>
static SQLiteDatabaseDockStyle _read(const T *p_for) {
	const StringName type = SNAME("FileData");
	SQLiteDatabaseDockStyle style;
	style.panel = p_for->get_theme_color(SNAME("panel"), type);
	style.title = p_for->get_theme_color(SNAME("title"), type);
	style.head = p_for->get_theme_color(SNAME("head"), type);
	style.table_header = p_for->get_theme_color(SNAME("table_header"), type);
	style.input = p_for->get_theme_color(SNAME("input"), type);
	style.text = p_for->get_theme_color(SNAME("text"), type);
	style.text_head = p_for->get_theme_color(SNAME("text_head"), type);
	style.text_dim = p_for->get_theme_color(SNAME("text_dim"), type);
	style.text_faint = p_for->get_theme_color(SNAME("text_faint"), type);
	style.number = p_for->get_theme_color(SNAME("number"), type);
	style.accent = p_for->get_theme_color(SNAME("accent"), type);
	style.bad_background = p_for->get_theme_color(SNAME("bad_background"), type);
	return style;
}

SQLiteDatabaseDockStyle SQLiteDatabaseDockStyle::make(const Control *p_for) {
	return _read(p_for);
}

SQLiteDatabaseDockStyle SQLiteDatabaseDockStyle::make(const Window *p_for) {
	return _read(p_for);
}

void SQLiteDatabaseDockStyle::style_button(Button *p_button, bool p_primary, bool p_flat) {
	p_button->set_theme_type_variation(p_primary ? SNAME("FileDataPrimaryButton") : (p_flat ? SNAME("FileDataTabButton") : SNAME("FileDataButton")));
	p_button->set_custom_minimum_size(Size2(24, 24) * EDSCALE);
}

void SQLiteDatabaseDockStyle::style_line_edit(LineEdit *p_edit) {
	p_edit->set_theme_type_variation(SNAME("FileDataLineEdit"));
}

void SQLiteDatabaseDockStyle::style_option_button(OptionButton *p_button) {
	p_button->set_theme_type_variation(SNAME("FileDataOptionButton"));
}

void SQLiteDatabaseDockStyle::style_tree(Tree *p_tree, bool p_list) {
	p_tree->set_theme_type_variation(p_list ? SNAME("FileDataList") : SNAME("FileDataColumnTree"));
}

void SQLiteDatabaseDockStyle::style_grid(DataTableGrid *p_grid) {
	p_grid->set_theme_type_variation(SNAME("FileDataGrid"));
}

void SQLiteDatabaseDockStyle::style_bar(PanelContainer *p_panel, const StringName &p_variation) {
	p_panel->set_theme_type_variation(p_variation);
}

void SQLiteDatabaseDockStyle::style_label(Label *p_label, const StringName &p_variation) {
	p_label->set_theme_type_variation(p_variation);
}

void SQLiteDatabaseDockStyle::style_dialog(ConfirmationDialog *p_dialog) {
	p_dialog->set_theme_type_variation(SNAME("FileDataDialog"));
	style_button(p_dialog->get_ok_button(), true);
	style_button(p_dialog->get_cancel_button());
}

Ref<SyntaxHighlighter> SQLiteDatabaseDockStyle::make_sql_highlighter(bool p_table_words) const {
	Ref<CodeHighlighter> highlighter;
	highlighter.instantiate();
	highlighter->set_number_color(EDITOR_GET("text_editor/theme/highlighting/number_color"));
	highlighter->set_symbol_color(text);
	highlighter->set_function_color(text);
	highlighter->set_member_variable_color(text);
	const Color keyword = EDITOR_GET("text_editor/theme/highlighting/keyword_color");
	const Color string_color = EDITOR_GET("text_editor/theme/highlighting/string_color");
	for (const char *word : { "SELECT", "FROM", "WHERE", "ORDER", "BY", "GROUP", "HAVING", "LIMIT", "OFFSET", "INSERT", "INTO", "VALUES", "UPDATE", "SET", "DELETE", "CREATE", "TABLE", "DROP", "ALTER", "ADD", "COLUMN", "INDEX", "VIEW", "TRIGGER", "JOIN", "LEFT", "INNER", "OUTER", "ON", "AS", "AND", "OR", "NOT", "NULL", "IS", "IN", "LIKE", "BETWEEN", "DISTINCT", "UNION", "ALL", "CASE", "WHEN", "THEN", "ELSE", "END", "BEGIN", "COMMIT", "ROLLBACK", "PRAGMA", "PRIMARY", "KEY", "DEFAULT", "REFERENCES", "UNIQUE", "CHECK", "ASC", "DESC", "WITH", "EXISTS", "REPLACE", "TRANSACTION" }) {
		highlighter->add_keyword_color(word, keyword);
		highlighter->add_keyword_color(String(word).to_lower(), keyword);
	}
	if (p_table_words) {
		for (const char *word : { "INTEGER", "INT", "TEXT", "REAL", "BLOB", "NUMERIC", "VARCHAR", "DECIMAL", "AUTOINCREMENT", "FOREIGN", "CONSTRAINT", "COLLATE", "CASCADE", "RESTRICT", "STRICT", "WITHOUT", "ROWID" }) {
			highlighter->add_keyword_color(word, keyword);
			highlighter->add_keyword_color(String(word).to_lower(), keyword);
		}
	}
	highlighter->add_color_region("'", "'", string_color);
	highlighter->add_color_region("\"", "\"", string_color);
	highlighter->add_color_region("--", "", text_faint, true);
	highlighter->add_color_region("/*", "*/", text_faint);
	return highlighter;
}
