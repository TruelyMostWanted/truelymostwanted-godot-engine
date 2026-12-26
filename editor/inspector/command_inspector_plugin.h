/**************************************************************************/
/*  command_inspector_plugin.h                                            */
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

#include "editor/inspector/editor_inspector.h"

// What the inspectors of the command resources share: the list of commands, each with a tooltip that says what it does.
class EditorInspectorPluginCommand : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginCommand, EditorInspectorPlugin);

protected:
	// What a value of an enum does: the first line of its text in the class reference, in the words of the inspector.
	static String get_constant_text(const StringName &p_class, const StringName &p_enum, int p_value);

	// Adds the editor of the property with the commands. `p_get_tooltip` gets the value of an entry.
	void add_command_editor(const String &p_path, const String &p_hint_text, String (*p_get_tooltip)(int p_value));

public:
	// The name of a property as the inspector shows it.
	static String get_property_label(const StringName &p_class, const String &p_property);
	// A text of the class reference without its tags: properties and values by their names in the inspector, without the sentences "See [method ...].".
	static String get_readable_text(const StringName &p_class, const StringName &p_enum, const String &p_bbcode);
};
