/**************************************************************************/
/*  sprite_set_entry_editor_plugin.cpp                                    */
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

#include "sprite_set_entry_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/scene/2d/sprite_layer_dock.h"
#include "editor/themes/editor_scale.h"
#include "scene/resources/sprite_frames.h"
#include "scene/resources/style_box.h"

// Sizes and colors of the MOCKUP, before the scale of the editor.
static constexpr float PREVIEW_HEIGHT = 132;
static constexpr float PREVIEW_MARGIN = 10;
static constexpr Color FRAME_COLOR = Color(0.949, 0.722, 0.294, 0.8);
static constexpr Color FRAME_FILL_COLOR = Color(0.949, 0.722, 0.294, 0.13);
static constexpr Color ORIGIN_CROSS_COLOR = Color(1, 0.55, 0.353);

Rect2 SpriteSetEntryPreview::get_bounds(const Ref<SpriteSetEntry> &p_entry) {
	Rect2 result;
	if (p_entry.is_null()) {
		return result;
	}
	const Ref<SpriteFrames> frames = p_entry->get_sprite_frames();
	if (frames.is_null()) {
		if (p_entry->get_texture().is_valid()) {
			result = p_entry->get_texture_rect(p_entry->get_texture());
		}
	} else {
		const StringName animation = p_entry->resolve_animation();
		const int count = frames->has_animation(animation) ? frames->get_frame_count(animation) : 0;
		for (int i = 0; i < count; i++) {
			const Ref<Texture2D> texture = frames->get_frame_texture(animation, i);
			if (texture.is_valid()) {
				const Rect2 rect = p_entry->get_texture_rect(texture);
				result = result.has_area() ? result.merge(rect) : rect;
			}
		}
	}
	return result.has_area() ? result.expand(Vector2()) : Rect2();
}

real_t SpriteSetEntryPreview::get_zoom(const Size2 &p_size, const Size2 &p_room) {
	if (p_size.x <= 0 || p_size.y <= 0) {
		return 1;
	}
	const real_t fit = MIN(p_room.x / p_size.x, p_room.y / p_size.y);
	return fit >= 1 ? Math::floor(fit) : MAX(fit, (real_t)0);
}

bool SpriteSetEntryPreview::_is_playing() const {
	return entry.is_valid() && SpriteLayerDock::get_animation_length(entry->get_sprite_frames(), entry->resolve_animation()) > 0;
}

Ref<Texture2D> SpriteSetEntryPreview::_get_picture() const {
	if (entry.is_null()) {
		return Ref<Texture2D>();
	}
	const Ref<SpriteFrames> frames = entry->get_sprite_frames();
	const StringName animation = entry->resolve_animation();
	if (frames.is_valid() && frames->has_animation(animation) && frame < frames->get_frame_count(animation)) {
		return frames->get_frame_texture(animation, frame);
	}
	return entry->get_first_texture();
}

Rect2 SpriteSetEntryPreview::_get_area() const {
	return Rect2(Point2(), get_size()).grow(-PREVIEW_MARGIN * EDSCALE);
}

void SpriteSetEntryPreview::_update() {
	bounds = get_bounds(entry);
	const bool playing = _is_playing();
	frame = playing ? SpriteLayerDock::get_frame_at(entry->get_sprite_frames(), entry->resolve_animation(), time) : 0;
	set_process(playing && is_visible_in_tree());
	// Pixels that grow stay sharp.
	set_texture_filter(get_zoom(bounds.size, _get_area().size) >= 1 ? TEXTURE_FILTER_NEAREST : TEXTURE_FILTER_LINEAR);
	queue_redraw();
}

void SpriteSetEntryPreview::edit(const Ref<SpriteSetEntry> &p_entry) {
	const Callable on_changed = callable_mp(this, &SpriteSetEntryPreview::_update);
	if (entry.is_valid()) {
		entry->disconnect_changed(on_changed);
	}
	entry = p_entry;
	if (entry.is_valid()) {
		entry->connect_changed(on_changed);
	}
	time = 0;
	_update();
}

void SpriteSetEntryPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			queue_redraw();
		} break;

		case NOTIFICATION_RESIZED:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update();
		} break;

		case NOTIFICATION_PROCESS: {
			time += get_process_delta_time();
			const int next = SpriteLayerDock::get_frame_at(entry->get_sprite_frames(), entry->resolve_animation(), time);
			if (next != frame) {
				frame = next;
				queue_redraw();
			}
		} break;

		case NOTIFICATION_DRAW: {
			draw_style_box(get_theme_stylebox(SceneStringName(panel), SNAME("ItemList")), Rect2(Point2(), get_size()));

			const Rect2 area = _get_area();
			const real_t zoom = get_zoom(bounds.size, area.size);
			// Where the figure stands.
			const Vector2 origin = (area.get_center() - bounds.get_center() * zoom).round();
			const real_t width = Math::round(2 * EDSCALE);

			const Ref<Texture2D> picture = _get_picture();
			if (picture.is_valid() && bounds.has_area()) {
				Rect2 rect = entry->get_texture_rect(picture);
				rect = Rect2(origin + rect.position * zoom, rect.size * zoom);
				draw_rect(rect, FRAME_FILL_COLOR);
				draw_texture_rect(picture, rect);
				draw_rect(rect, FRAME_COLOR, false, width);
			}

			const real_t reach = 5 * EDSCALE;
			draw_line(origin - Vector2(reach, 0), origin + Vector2(reach, 0), ORIGIN_CROSS_COLOR, width);
			draw_line(origin - Vector2(0, reach), origin + Vector2(0, reach), ORIGIN_CROSS_COLOR, width);
		} break;
	}
}

SpriteSetEntryPreview::SpriteSetEntryPreview() {
	set_custom_minimum_size(Size2(0, PREVIEW_HEIGHT) * EDSCALE);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_clip_contents(true);
	set_accessibility_name(TTRC("Preview"));
}

/////////////////////////////// Plugins //////////////////////////////////////////

bool EditorInspectorPluginSpriteSetEntry::can_handle(Object *p_object) {
	return Object::cast_to<SpriteSetEntry>(p_object) != nullptr;
}

void EditorInspectorPluginSpriteSetEntry::parse_end(Object *p_object) {
	SpriteSetEntryPreview *preview = memnew(SpriteSetEntryPreview);
	preview->edit(Ref<SpriteSetEntry>(Object::cast_to<SpriteSetEntry>(p_object)));
	add_custom_control(preview);
}

SpriteSetEntryEditorPlugin::SpriteSetEntryEditorPlugin() {
	Ref<EditorInspectorPluginSpriteSetEntry> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
