/**************************************************************************/
/*  export_result_view.cpp                                                */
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

#include "export_result_view.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/script_language.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export_platform.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/window.h"

void ExportResultView::_open_link(const Variant &p_meta, RichTextLabel *p_log) {
	const Array place = p_meta;
	ERR_FAIL_COND(place.size() != 2);
	const Ref<Script> script = ResourceLoader::load(place[0]);
	// Lines start at 0 here, and at 1 in the message.
	if (script.is_null() || !ScriptEditor::get_singleton()->edit(script, int(place[1]) - 1, 0)) {
		return;
	}
	ScriptEditor::get_singleton()->focus_editor();
	// The windows of the export lie over the script.
	Window *window = p_log->get_window();
	while (Window *parent = window->get_parent_visible_window()) {
		window->hide();
		window = parent;
	}
}

void ExportResultView::add_message_text(RichTextLabel *p_log, const String &p_text) {
	// `res://My - Scripts/Main.cs:10 - text`: a path may hold " - ", but no colon.
	const int colon = p_text.find_char(':', String("res://").length());
	const int end = colon == -1 ? -1 : p_text.find(" - ", colon);
	const String place = p_text.left(MAX(end, 0));
	if (!p_text.begins_with("res://") || end == -1 || !place.substr(colon + 1).is_valid_int()) {
		p_log->add_text(p_text);
		return;
	}

	const Callable open_link = callable_mp_static(&ExportResultView::_open_link);
	if (!p_log->is_connected("meta_clicked", open_link)) {
		p_log->connect("meta_clicked", open_link.bind(p_log));
	}
	p_log->push_meta(Array{ place.left(colon), place.substr(colon + 1).to_int() });
	p_log->add_text(place);
	p_log->pop();
	p_log->add_text(p_text.substr(place.length()));
}

bool ExportResultView::add_exported_files(RichTextLabel *p_log, const EditorExportPlatform *p_platform) {
	const Vector<EditorExportPlatform::ExportedFile> files = p_platform->get_exported_files();
	if (files.is_empty()) {
		return false;
	}
	const Color faint = p_log->get_theme_color(SceneStringName(font_color), EditorStringName(Editor)) * Color(1, 1, 1, 0.6);
	p_log->push_table(3);
	p_log->set_table_column_expand(0, false);
	p_log->set_table_column_expand(1, true, 1, false); // The sizes stand at the right edge.
	p_log->set_table_column_expand(2, false);
	for (const EditorExportPlatform::ExportedFile &file : files) {
		p_log->push_cell();
		p_log->push_color(faint);
		p_log->add_text("\t" + file.label + "\t");
		p_log->pop();
		p_log->pop();
		p_log->push_cell();
		p_log->add_text(file.path);
		p_log->pop();
		p_log->push_cell();
		p_log->add_text("\t" + String::num(file.size / 1'000'000.0, 1) + " MB");
		p_log->pop();
	}
	p_log->pop();
	p_log->add_newline();
	const String hint = p_platform->get_exported_hint();
	if (!hint.is_empty()) {
		p_log->add_text("\t" + hint);
		p_log->add_newline();
	}
	return true;
}
