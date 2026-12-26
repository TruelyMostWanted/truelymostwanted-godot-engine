/**************************************************************************/
/*  video_stream_transition_editor_plugin.h                               */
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
#include "scene/gui/margin_container.h"
#include "scene/resources/video_stream_transition.h"
#include "scene/resources/video_transition_mixer.h"

class Label;
class TextureRect;

// The pictures of a `VideoStreamTransition` in the Inspector (#2579): the change at five moments, mixed with the code of
// the player from two example pictures, and the times below them. It only shows; the rows below change the values.
class VideoStreamTransitionPreview : public Control {
	GDCLASS(VideoStreamTransitionPreview, Control);

	static constexpr int PICTURE_COUNT = 5;

	Ref<VideoStreamTransition> transition;
	Ref<ShaderMaterial> watched_material;

	VideoTransitionMixer mixer;
	Ref<DrawableTexture2D> pictures[PICTURE_COUNT];
	bool is_dirty = true; // The pictures are mixed only when a value changed, not at each redraw.

	void _transition_changed();
	void _history_changed();
	void _mix_pictures();
	void _draw_pictures();

protected:
	void _notification(int p_what);

public:
	VideoStreamTransitionPreview(const Ref<VideoStreamTransition> &p_transition);
};

// The yellow line below the row of the material (#2579): why the change is a crossfade. Hidden if the material fits.
class VideoStreamTransitionWarning : public MarginContainer {
	GDCLASS(VideoStreamTransitionWarning, MarginContainer);

	Ref<VideoStreamTransition> transition;
	Ref<ShaderMaterial> watched_material;

	TextureRect *icon = nullptr;
	Label *label = nullptr;

	void _transition_changed();
	void _center_icon();

protected:
	void _notification(int p_what);

public:
	// Empty if the transition is shown and played as it is set.
	static String get_warning(const Ref<VideoStreamTransition> &p_transition);

	VideoStreamTransitionWarning(const Ref<VideoStreamTransition> &p_transition);
};

class EditorInspectorPluginVideoStreamTransition : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginVideoStreamTransition, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class VideoStreamTransitionEditorPlugin : public EditorPlugin {
	GDCLASS(VideoStreamTransitionEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "VideoStreamTransition"; }

	VideoStreamTransitionEditorPlugin();
};
