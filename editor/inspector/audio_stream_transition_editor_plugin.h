/**************************************************************************/
/*  audio_stream_transition_editor_plugin.h                               */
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
#include "scene/resources/audio/audio_stream_transition.h"

// The picture of an `AudioStreamTransition` in the Inspector (#1871): the volume of the old stream (dashed) and of the
// new stream (solid) over time. It only shows; the rows below change the values.
class AudioStreamTransitionPreview : public Control {
	GDCLASS(AudioStreamTransitionPreview, Control);

	Ref<AudioStreamTransition> transition;

	void _draw_volume(const PackedVector2Array &p_points, float p_bottom, const Color &p_color, bool p_dashed);
	void _draw_picture();

protected:
	void _notification(int p_what);

public:
	AudioStreamTransitionPreview(const Ref<AudioStreamTransition> &p_transition);
};

class EditorInspectorPluginAudioStreamTransition : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAudioStreamTransition, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
};

class AudioStreamTransitionEditorPlugin : public EditorPlugin {
	GDCLASS(AudioStreamTransitionEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "AudioStreamTransition"; }

	AudioStreamTransitionEditorPlugin();
};
