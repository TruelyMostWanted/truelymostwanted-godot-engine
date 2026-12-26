/**************************************************************************/
/*  safe_area_container.cpp                                               */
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

#include "safe_area_container.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

Vector4i SafeAreaContainer::get_test_margins() {
#if defined(TOOLS_ENABLED) && !defined(ANDROID_ENABLED) && !defined(APPLE_EMBEDDED_ENABLED)
	const Vector4i margins = ProjectSettings::get_singleton()->get_setting("debug/safe_area/test_margins", Vector4i());
	return margins.maxi(0);
#else
	return Vector4i();
#endif
}

Vector4i SafeAreaContainer::calculate_covered_margins(const Rect2i &p_safe_area, const Rect2i &p_screen, const Rect2i &p_window) {
	if (!p_safe_area.has_area()) {
		return Vector4i();
	}
	const Point2i begin = p_window.position - p_screen.position;
	const Point2i end = begin + p_window.size;
	const Point2i safe_end = p_safe_area.get_end();
	return Vector4i(p_safe_area.position.x - MAX(begin.x, 0), p_safe_area.position.y - MAX(begin.y, 0), MIN(end.x, p_screen.size.x) - safe_end.x, MIN(end.y, p_screen.size.y) - safe_end.y).maxi(0);
}

Vector4i SafeAreaContainer::get_covered_margins(const Window *p_window) {
// Elsewhere the safe area of the screen only leaves out a taskbar, and a window does not lie under it.
#if defined(ANDROID_ENABLED) || defined(IOS_ENABLED) || defined(MACOS_ENABLED)
	const DisplayServer *display = DisplayServer::get_singleton();
	const int screen = p_window->get_current_screen();
	const Rect2i screen_rect(display->screen_get_position(screen), display->screen_get_size(screen));
	return calculate_covered_margins(display->get_display_safe_area(screen), screen_rect, Rect2i(p_window->get_position(), p_window->get_size()));
#else
	return Vector4i();
#endif
}

void SafeAreaContainer::_update_safe_margins() {
	Vector4i covered;
	Size2 window_size;
	Transform2D to_window; // From the units of this container to the pixels of the window.

	const Viewport *viewport = get_viewport();
	if (is_part_of_edited_scene()) {
		if (!viewport->is_part_of_edited_scene()) {
			// The 2D editor shows the window of the game, without a stretch.
			covered = get_test_margins();
			window_size = Size2(GLOBAL_GET("display/window/size/viewport_width"), GLOBAL_GET("display/window/size/viewport_height"));
			to_window = get_global_transform();
		}
	} else if (const Window *viewport_window = Object::cast_to<Window>(viewport)) {
		if (!viewport_window->is_embedded()) {
			if (viewport_window == get_tree()->get_root() && !Engine::get_singleton()->is_editor_hint()) {
				covered = get_test_margins();
			}
			if (covered == Vector4i()) {
				covered = get_covered_margins(viewport_window);
			}
			window_size = viewport_window->get_size();
			to_window = viewport_window->get_final_transform() * get_global_transform_with_canvas();
		}
	}

	float margins[4] = {};
	if (covered != Vector4i()) {
		const Rect2 rect = to_window.xform(Rect2(Point2(), get_size()));
		const Size2 scale = to_window.get_scale().abs();
		const real_t reach[4] = {
			covered.x - rect.position.x,
			covered.y - rect.position.y,
			rect.get_end().x - (window_size.x - covered.z),
			rect.get_end().y - (window_size.y - covered.w),
		};
		for (int i = 0; i < 4; i++) {
			const real_t side_scale = scale[i & 1];
			if (safe_sides.has_flag(SafeSide(1 << i)) && side_scale > 0) {
				// Whole units, so the children stay sharp. Never more than what is covered, otherwise a growing container would never come to rest.
				margins[i] = Math::ceil(CLAMP(reach[i], real_t(0), real_t(covered[i])) / side_scale - real_t(0.01));
			}
		}
	}

	bool changed = false;
	for (int i = 0; i < 4; i++) {
		margins[i] = MAX(margins[i], 0.0f);
		changed = changed || margins[i] != safe_margins[i];
		safe_margins[i] = margins[i];
	}
	if (changed) {
		update_minimum_size();
		update_maximum_size();
	}
}

void SafeAreaContainer::_window_changed() {
	queue_sort();
}

void SafeAreaContainer::_orientation_changed(int p_orientation) {
	queue_sort();
}

Size2 SafeAreaContainer::_get_margins_size() const {
	return Size2(safe_margins[SIDE_LEFT] + safe_margins[SIDE_RIGHT], safe_margins[SIDE_TOP] + safe_margins[SIDE_BOTTOM]);
}

void SafeAreaContainer::set_safe_sides(BitField<SafeSide> p_safe_sides) {
	ERR_MAIN_THREAD_GUARD;
	const BitField<SafeSide> new_sides = int64_t(p_safe_sides) & ALL_SAFE_SIDES;
	if (safe_sides == new_sides) {
		return;
	}
	safe_sides = new_sides;
	queue_sort();
}

float SafeAreaContainer::get_safe_margin(Side p_side) const {
	ERR_READ_THREAD_GUARD_V(0.0f);
	ERR_FAIL_INDEX_V_MSG(int(p_side), 4, 0.0f, vformat("Side %d does not exist. Use SIDE_LEFT to SIDE_BOTTOM.", int(p_side)));
	return safe_margins[p_side];
}

Size2 SafeAreaContainer::get_minimum_size() const {
	return Container::_get_minimum_size() + _get_margins_size();
}

Size2 SafeAreaContainer::get_desired_size() const {
	Size2 desired;
	for (int i = 0; i < get_child_count(); i++) {
		const Control *c = as_sortable_control(get_child(i), SortableVisibilityMode::VISIBLE);
		if (c) {
			desired = desired.max(c->get_bound_desired_size());
		}
	}
	return desired + _get_margins_size();
}

Size2 SafeAreaContainer::get_inner_combined_maximum_size() const {
	return Container::get_inner_combined_maximum_size() - _get_margins_size();
}

Vector<int> SafeAreaContainer::get_allowed_size_flags_horizontal() const {
	return { SIZE_FILL, SIZE_SHRINK_BEGIN, SIZE_SHRINK_CENTER, SIZE_SHRINK_END, SIZE_MAXIMIZE };
}

Vector<int> SafeAreaContainer::get_allowed_size_flags_vertical() const {
	return { SIZE_FILL, SIZE_SHRINK_BEGIN, SIZE_SHRINK_CENTER, SIZE_SHRINK_END, SIZE_MAXIMIZE };
}

void SafeAreaContainer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_viewport()->connect(SNAME("size_changed"), callable_mp(this, &SafeAreaContainer::_window_changed));
			if (const Window *viewport_window = Object::cast_to<Window>(get_viewport())) {
				add_to_group(viewport_window->get_size_group());
			}
			DisplayServer::get_singleton()->connect(SNAME("orientation_changed"), callable_mp(this, &SafeAreaContainer::_orientation_changed));
#ifdef TOOLS_ENABLED
			ProjectSettings::get_singleton()->connect(SNAME("settings_changed"), callable_mp(this, &SafeAreaContainer::_window_changed));
#endif // TOOLS_ENABLED
			queue_sort();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_viewport()->disconnect(SNAME("size_changed"), callable_mp(this, &SafeAreaContainer::_window_changed));
			if (const Window *viewport_window = Object::cast_to<Window>(get_viewport())) {
				remove_from_group(viewport_window->get_size_group());
			}
			DisplayServer::get_singleton()->disconnect(SNAME("orientation_changed"), callable_mp(this, &SafeAreaContainer::_orientation_changed));
#ifdef TOOLS_ENABLED
			ProjectSettings::get_singleton()->disconnect(SNAME("settings_changed"), callable_mp(this, &SafeAreaContainer::_window_changed));
#endif // TOOLS_ENABLED
		} break;

		case NOTIFICATION_WM_POSITION_CHANGED:
		case NOTIFICATION_TRANSFORM_CHANGED: {
			queue_sort();
		} break;

		case NOTIFICATION_PRE_SORT_CHILDREN: {
			if (is_visible_in_tree()) {
				_update_safe_margins();
			}
		} break;

		case NOTIFICATION_SORT_CHILDREN: {
			const Rect2 free_rect(Point2(safe_margins[SIDE_LEFT], safe_margins[SIDE_TOP]), (get_size() - _get_margins_size()).maxf(0));
			for (int i = 0; i < get_child_count(); i++) {
				Control *c = as_sortable_control(get_child(i));
				if (c) {
					fit_child_in_rect(c, free_rect);
				}
			}
		} break;
	}
}

void SafeAreaContainer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_safe_sides", "safe_sides"), &SafeAreaContainer::set_safe_sides);
	ClassDB::bind_method(D_METHOD("get_safe_sides"), &SafeAreaContainer::get_safe_sides);
	ClassDB::bind_method(D_METHOD("get_safe_margin", "side"), &SafeAreaContainer::get_safe_margin);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "safe_sides", PROPERTY_HINT_FLAGS, "Left,Top,Right,Bottom"), "set_safe_sides", "get_safe_sides");

	BIND_BITFIELD_FLAG(SAFE_SIDE_LEFT);
	BIND_BITFIELD_FLAG(SAFE_SIDE_TOP);
	BIND_BITFIELD_FLAG(SAFE_SIDE_RIGHT);
	BIND_BITFIELD_FLAG(SAFE_SIDE_BOTTOM);
}

SafeAreaContainer::SafeAreaContainer() {
	set_notify_transform(true); // How far it reaches into the covered part depends on its place.
}
