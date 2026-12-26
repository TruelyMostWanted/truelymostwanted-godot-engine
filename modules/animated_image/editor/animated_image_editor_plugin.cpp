/**************************************************************************/
/*  animated_image_editor_plugin.cpp                                      */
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

#include "animated_image_editor_plugin.h"

#include "../animated_image_texture.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/clock_inspector_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/scene_string_names.h"

/* AnimatedImagePreview */

String AnimatedImagePreview::get_info_text(const Ref<AnimatedImage> &p_animated_image) {
	if (p_animated_image.is_null() || p_animated_image->get_frame_count() == 0) {
		return String();
	}
	const Vector2i size = p_animated_image->get_size();
	const int frame_count = p_animated_image->get_frame_count();
	const String format = p_animated_image->get_format() == AnimatedImage::FORMAT_GIF ? "GIF" : "PNG";
	const String frames = vformat(TTRN("%d frame", "%d frames", frame_count), frame_count);
	return vformat("%dx%d %s\n%s, %s s", size.x, size.y, format, frames, String::num(p_animated_image->get_length(), 2));
}

void AnimatedImagePreview::_update_info() {
	const String text = get_info_text(animated_texture->get_animated_image());
	info_label->set_text(text);
	info_label->set_visible(!text.is_empty());
}

void AnimatedImagePreview::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED && is_inside_tree()) {
		info_label->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("expression"), EditorStringName(EditorFonts)));
	}
}

AnimatedImagePreview::AnimatedImagePreview(const Ref<AnimatedImageTexture> &p_texture) :
		TexturePreview(p_texture, false) {
	animated_texture = p_texture;

	// The look of the label that TexturePreview has for other textures.
	info_label = memnew(Label);
	info_label->set_focus_mode(FOCUS_ACCESSIBILITY);
	info_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	info_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	info_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
	info_label->add_theme_color_override("font_shadow_color", Color(0, 0, 0));
	info_label->add_theme_font_size_override(SceneStringName(font_size), 14 * EDSCALE);
	info_label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
	info_label->add_theme_constant_override("outline_size", 8 * EDSCALE);
	info_label->set_h_size_flags(Control::SIZE_SHRINK_END);
	info_label->set_v_size_flags(Control::SIZE_SHRINK_END);
	add_child(info_label);

	_update_info();
	animated_texture->connect_changed(callable_mp(this, &AnimatedImagePreview::_update_info));
}

/* EditorInspectorPluginAnimatedImage */

bool EditorInspectorPluginAnimatedImage::can_handle(Object *p_object) {
	// Null for a value of type Variant (EditorPropertyVariant asks the plugins without an object).
	return p_object != nullptr && (Object::cast_to<AnimatedImageTexture>(p_object) != nullptr || p_object->is_class("ImportDockParameters"));
}

void EditorInspectorPluginAnimatedImage::parse_begin(Object *p_object) {
	const Ref<AnimatedImageTexture> texture(Object::cast_to<AnimatedImageTexture>(p_object));
	if (texture.is_valid()) {
		add_custom_control(memnew(AnimatedImagePreview(texture)));
	}
}

bool EditorInspectorPluginAnimatedImage::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "clock" && p_type == Variant::STRING_NAME) {
		add_property_editor(p_path, memnew(EditorPropertyClock));
		return true;
	}
	return false;
}
