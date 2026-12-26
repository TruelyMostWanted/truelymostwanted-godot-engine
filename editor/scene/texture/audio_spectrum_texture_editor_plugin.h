/**************************************************************************/
/*  audio_spectrum_texture_editor_plugin.h                                */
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
#include "scene/resources/audio/audio_spectrum_texture.h"

class Label;
class PanelContainer;

// The picture of an AudioSpectrumTexture as bars or as a line, and below it what it shows. No input.
class AudioSpectrumTexturePreview : public MarginContainer {
	GDCLASS(AudioSpectrumTexturePreview, MarginContainer);

	Ref<AudioSpectrumTexture> texture;

	// What is on the screen now.
	Ref<Image> picture;
	AudioSpectrumTexture::SourceState state = AudioSpectrumTexture::SOURCE_EXAMPLE;

	PanelContainer *background = nullptr;
	Control *picture_display = nullptr;
	Control *mark = nullptr;
	Label *source_label = nullptr;

	Color _get_still_color() const;
	String _get_source_text(AudioSpectrumTexture::SourceState p_state) const;
	void _update_preview();
	void _draw_picture();
	void _draw_mark();

protected:
	void _notification(int p_what);

public:
	AudioSpectrumTexturePreview(const Ref<AudioSpectrumTexture> &p_texture);
};

class EditorInspectorPluginAudioSpectrumTexture : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAudioSpectrumTexture, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
};

class AudioSpectrumTextureEditorPlugin : public EditorPlugin {
	GDCLASS(AudioSpectrumTextureEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "AudioSpectrumTexture"; }

	AudioSpectrumTextureEditorPlugin();
};
