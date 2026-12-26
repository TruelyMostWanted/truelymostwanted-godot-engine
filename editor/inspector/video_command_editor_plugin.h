/**************************************************************************/
/*  video_command_editor_plugin.h                                         */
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

#include "editor/inspector/command_inspector_plugin.h"
#include "editor/inspector/editor_properties.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/resources/video_command.h"

class Label;

// One row of a list of `VideoCommand` (#1602): the command, and its `command_name` at the right.
class EditorPropertyVideoCommand : public EditorPropertyResource {
	GDCLASS(EditorPropertyVideoCommand, EditorPropertyResource);

	Label *name_label = nullptr;
	Ref<VideoCommand> shown_command;

	void _update_name();

protected:
	void _notification(int p_what);

public:
	// Shows the name, as wide as it is. A long one leaves room for the command.
	static void show_name(Label *p_label, const String &p_name);

	virtual void update_property() override;

	EditorPropertyVideoCommand();
};

// The inspector of a `VideoCommand` and the rows of a list of them (#1602).
class EditorInspectorPluginVideoCommand : public EditorInspectorPluginCommand {
	GDCLASS(EditorInspectorPluginVideoCommand, EditorInspectorPluginCommand);

public:
	static String get_field_label(const String &p_field);
	// The line "Needs: ... Uses: ..." of a command.
	static String get_usage_text(VideoCommand::Command p_command);
	static String get_command_tooltip(int p_command);

	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class VideoCommandEditorPlugin : public EditorPlugin {
	GDCLASS(VideoCommandEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "VideoCommand"; }

	VideoCommandEditorPlugin();
};
