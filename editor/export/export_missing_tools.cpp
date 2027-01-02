/**************************************************************************/
/*  export_missing_tools.cpp                                              */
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

#include "export_missing_tools.h"

#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_preset.h"
#include "scene/gui/label.h"
#include "scene/gui/link_button.h"

void ExportMissingTools::show_for(const Ref<EditorExportPreset> &p_preset, const Callable &p_installed) {
	while (get_child_count() > 0) {
		Node *line = get_child(0);
		remove_child(line);
		line->queue_free();
	}

	const Ref<EditorExportPlatform> platform = p_preset->get_platform();
	const Color error_color = EditorNode::get_singleton()->get_editor_theme()->get_color(SNAME("error_color"), EditorStringName(Editor));
	for (const EditorExportPlatform::MissingTool &tool : platform->get_missing_tools(p_preset)) {
		HBoxContainer *line = memnew(HBoxContainer);
		add_child(line);

		Label *message = memnew(Label(String::utf8("•  ") + tool.message));
		message->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
		message->add_theme_color_override(SceneStringName(font_color), error_color);
		line->add_child(message);

		LinkButton *install = memnew(LinkButton(tool.action));
		install->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
		install->connect(SceneStringName(pressed), callable_mp(platform.ptr(), &EditorExportPlatform::install_missing_tool).bind(tool.id, p_installed));
		line->add_child(install);
	}
	set_visible(get_child_count() > 0);
}
