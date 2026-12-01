/**************************************************************************/
/*  audio_device_property.h                                               */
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
#include "editor/plugins/editor_plugin.h"

class Button;
class LineEdit;
class PopupMenu;

// The Inspector editor of `AudioDeviceSettings.output_device` and `input_device` (#500): a text field that takes
// any name, and a search button that opens the list of the devices of the system (AudioDeviceOptionButton).
class EditorPropertyAudioDevice : public EditorProperty {
	GDCLASS(EditorPropertyAudioDevice, EditorProperty);

	bool input = false;
	LineEdit *line_edit = nullptr;
	Button *search_button = nullptr;
	PopupMenu *menu = nullptr;

	void _commit();
	void _text_submitted(const String &p_text);
	void _open_menu();
	void _device_picked(int p_idx);

protected:
	void _notification(int p_what);

public:
	virtual void update_property() override;

	EditorPropertyAudioDevice(bool p_input);
};

class EditorInspectorPluginAudioDevice : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAudioDevice, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class AudioDeviceEditorPlugin : public EditorPlugin {
	GDCLASS(AudioDeviceEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "AudioDevice"; }

	AudioDeviceEditorPlugin();
};
