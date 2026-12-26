/**************************************************************************/
/*  animated_image_editor_plugin.h                                        */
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
#include "editor/scene/texture/texture_editor_plugin.h"

class AnimatedImage;
class AnimatedImageTexture;

// The playing picture with its size, format, number of frames and length in the lower right corner.
class AnimatedImagePreview : public TexturePreview {
	GDCLASS(AnimatedImagePreview, TexturePreview);

	Ref<AnimatedImageTexture> animated_texture;
	Label *info_label = nullptr;

	void _update_info();

protected:
	void _notification(int p_what);

public:
	// "96x96 GIF" and "24 frames, 2.4 s", one line each. Empty without a picture.
	static String get_info_text(const Ref<AnimatedImage> &p_animated_image);

	AnimatedImagePreview(const Ref<AnimatedImageTexture> &p_texture);
};

// The preview of an `AnimatedImageTexture`, and the drop-down of its clock in the Inspector and in the Import dock.
class EditorInspectorPluginAnimatedImage : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAnimatedImage, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};
