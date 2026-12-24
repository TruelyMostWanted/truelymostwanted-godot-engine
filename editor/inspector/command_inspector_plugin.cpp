/**************************************************************************/
/*  command_inspector_plugin.cpp                                          */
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

#include "command_inspector_plugin.h"

#include "core/object/class_db.h"
#include "editor/doc/editor_help.h"
#include "editor/inspector/editor_properties.h"
#include "scene/gui/option_button.h"

String EditorInspectorPluginCommand::get_constant_text(const StringName &p_class, const StringName &p_enum, int p_value) {
	List<StringName> constants;
	ClassDB::get_enum_constants(p_class, p_enum, &constants);
	for (const StringName &constant : constants) {
		if (ClassDB::get_integer_constant(p_class, constant) == p_value) {
			return EditorHelpBit::get_as_plain_text(vformat("constant|%s|%s", p_class, constant)).strip_edges().get_slicec('\n', 0);
		}
	}
	return String();
}

void EditorInspectorPluginCommand::add_command_editor(const String &p_path, const String &p_hint_text, String (*p_get_tooltip)(int p_value)) {
	EditorPropertyEnum *editor = memnew(EditorPropertyEnum);
	editor->setup(p_hint_text.split(","));
	OptionButton *options = editor->get_option_button();
	for (int i = 0; i < options->get_item_count(); i++) {
		options->set_item_tooltip(i, p_get_tooltip(options->get_item_metadata(i)));
	}
	add_property_editor(p_path, editor);
}
