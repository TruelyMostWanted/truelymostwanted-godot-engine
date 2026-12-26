/**************************************************************************/
/*  responsive_container.cpp                                              */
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

#include "responsive_container.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

FlexContainer::FlexLayout ResponsiveContainer::_get_rule_layout(const Ref<ResponsiveRule> &p_rule) const {
	FlexLayout layout = _get_own_layout();
	if (p_rule.is_null()) {
		return layout;
	}
	layout.direction = p_rule->get_direction();
	layout.wrap = p_rule->get_wrap();
	layout.justify = p_rule->get_justify();
	layout.align_items = p_rule->get_align_items();
	if (p_rule->get_gap() >= 0) {
		layout.gap = p_rule->get_gap();
	}
	if (p_rule->get_line_gap() >= 0) {
		layout.line_gap = p_rule->get_line_gap();
	}
	return layout;
}

FlexContainer::FlexLayout ResponsiveContainer::_get_used_layout() const {
	return _get_rule_layout(active_rule);
}

real_t ResponsiveContainer::_get_layout_width(const Ref<ResponsiveRule> &p_rule, const FlexContent &p_content) const {
	return _get_layout_size(_get_rule_layout(p_rule), p_content, 0).width;
}

// The height of the layout in use, but the width of the narrowest one: a wide layout never keeps the container wide.
Size2 ResponsiveContainer::_get_narrowest_size(const FlexContent &p_content) const {
	Size2 size = _get_layout_size(_get_used_layout(), p_content, _get_lines_size());
	if (active_rule.is_valid()) {
		size.width = MIN(size.width, _get_layout_width(Ref<ResponsiveRule>(), p_content));
	}
	for (const Ref<ResponsiveRule> &rule : rules) {
		if (rule.is_valid() && rule != active_rule) {
			size.width = MIN(size.width, _get_layout_width(rule, p_content));
		}
	}
	return size;
}

Ref<ResponsiveRule> ResponsiveContainer::_find_rule(const FlexContent &p_content, int p_width, float p_aspect_ratio, const Vector<Ref<ResponsiveRule>> &p_skipped) const {
	Ref<ResponsiveRule> best;
	for (const Ref<ResponsiveRule> &rule : rules) {
		if (rule.is_null() || p_skipped.has(rule) || rule->get_min_width() > p_width || rule->get_min_aspect_ratio() > p_aspect_ratio) {
			continue;
		}
		if (best.is_valid()) {
			const bool higher = rule->get_min_width() != best->get_min_width() ? rule->get_min_width() > best->get_min_width() : rule->get_min_aspect_ratio() > best->get_min_aspect_ratio();
			if (!higher) {
				continue;
			}
		}
		if (_get_layout_width(rule, p_content) <= p_width) {
			best = rule;
		}
	}
	return best;
}

float ResponsiveContainer::get_window_aspect_ratio() const {
	if (!is_inside_tree()) {
		return 0.0f;
	}
	const Viewport *viewport = get_viewport();
	Size2 size;
	if (is_part_of_edited_scene() && !viewport->is_part_of_edited_scene()) {
		// The viewport of the 2D editor has the size of a dock, not the one of the game.
		size = Size2(GLOBAL_GET("display/window/size/viewport_width"), GLOBAL_GET("display/window/size/viewport_height"));
	} else if (const Window *viewport_window = Object::cast_to<Window>(viewport)) {
		size = viewport_window->get_size();
		const Size2 picture = viewport_window->get_content_scale_size();
		bool scaled = viewport_window->get_content_scale_mode() != Window::CONTENT_SCALE_MODE_DISABLED && picture.width > 0 && picture.height > 0;
#ifndef XR_DISABLED
		scaled = scaled && !viewport_window->is_using_xr();
#endif // XR_DISABLED
		if (scaled) {
			// Black bars do not count. With them the picture has the ratio of the project, not of its size in whole pixels.
			const bool wider = size.width * picture.height > picture.width * size.height;
			bool has_bars = false;
			switch (viewport_window->get_content_scale_aspect()) {
				case Window::CONTENT_SCALE_ASPECT_IGNORE: {
					has_bars = viewport_window->get_content_scale_stretch() == Window::CONTENT_SCALE_STRETCH_INTEGER;
				} break;
				case Window::CONTENT_SCALE_ASPECT_KEEP: {
					has_bars = true;
				} break;
				case Window::CONTENT_SCALE_ASPECT_KEEP_WIDTH: {
					has_bars = wider;
				} break;
				case Window::CONTENT_SCALE_ASPECT_KEEP_HEIGHT: {
					has_bars = !wider;
				} break;
				case Window::CONTENT_SCALE_ASPECT_EXPAND: {
				} break;
			}
			if (has_bars) {
				size = picture;
			}
		}
	} else {
		size = viewport->get_visible_rect().size;
	}
	return size.height > 0 ? float(size.width / size.height) : 0.0f;
}

void ResponsiveContainer::_choose_rule() {
	if (!is_visible_in_tree()) {
		return;
	}

	(void)get_combined_minimum_size(); // Measures the children if one of them changed.
	const int width = int(Math::floor(get_size().width + CMP_EPSILON));
	const float aspect_ratio = get_window_aspect_ratio();
	const bool new_width = width != chosen_width;
	const bool new_aspect_ratio = aspect_ratio != chosen_aspect_ratio;

	if (new_aspect_ratio || (width != int(swing_widths.x) && width != int(swing_widths.y))) {
		swing_widths = Vector2(-1, -1);
	}
	if (new_width || new_aspect_ratio) {
		left_rules.clear();
	}
	Ref<ResponsiveRule> rule = _find_rule(content, swing_widths.x >= 0 ? int(swing_widths.x) : width, aspect_ratio, left_rules);

	if (new_width) {
		if (!new_aspect_ratio && width == previous_width && rule != active_rule) {
			// Back at the last width in the same frame: the layout itself changes the width, as a scroll bar does. Stay at the narrower one.
			swing_widths = Vector2(MIN(width, chosen_width), MAX(width, chosen_width));
			rule = _find_rule(content, int(swing_widths.x), aspect_ratio, left_rules);
		}
		previous_width = chosen_width;
		chosen_width = width;
	}
	chosen_aspect_ratio = aspect_ratio;

	if (rule != active_rule) {
		if (active_rule.is_valid()) {
			left_rules.push_back(active_rule);
		}
		active_rule = rule;
		update_minimum_size();
	}

	if ((previous_width >= 0 || !left_rules.is_empty()) && !waiting_for_frame) {
		waiting_for_frame = true;
		// A frame starts with its physics steps, if it has any. They sort too.
		const Callable frame_started = callable_mp(this, &ResponsiveContainer::_frame_started);
		get_tree()->connect(SNAME("physics_frame"), frame_started);
		get_tree()->connect(SNAME("process_frame"), frame_started);
	}
}

void ResponsiveContainer::_announce_rule() {
	if (active_rule == announced_rule || !is_visible_in_tree()) {
		return;
	}
	announced_rule = active_rule;
	emit_signal(SNAME("rule_changed"), active_rule.is_valid() ? Variant(active_rule) : Variant()); // A real null, not an empty object: they differ inside an array.
}

void ResponsiveContainer::_forget_frame() {
	previous_width = -1;
	left_rules.clear();
}

void ResponsiveContainer::_frame_started() {
	if (!waiting_for_frame) {
		return; // It left the tree while the signal was sent.
	}
	waiting_for_frame = false;
	const Callable frame_started = callable_mp(this, &ResponsiveContainer::_frame_started);
	get_tree()->disconnect(SNAME("physics_frame"), frame_started);
	get_tree()->disconnect(SNAME("process_frame"), frame_started);
	_forget_frame();
}

void ResponsiveContainer::_rules_changed() {
	chosen_width = -1;
	_forget_frame();
	swing_widths = Vector2(-1, -1);
	update_minimum_size();
	queue_sort();
	update_configuration_warnings();
}

void ResponsiveContainer::_window_changed() {
	if (get_window_aspect_ratio() != chosen_aspect_ratio) {
		queue_sort();
	}
}

void ResponsiveContainer::set_rules(const TypedArray<ResponsiveRule> &p_rules) {
	ERR_MAIN_THREAD_GUARD;
	const Callable changed = callable_mp(this, &ResponsiveContainer::_rules_changed);
	for (const Ref<ResponsiveRule> &rule : rules) {
		if (rule.is_valid()) {
			rule->disconnect_changed(changed);
		}
	}
	rules.clear();
	for (int i = 0; i < p_rules.size(); i++) {
		const Ref<ResponsiveRule> rule = p_rules[i];
		rules.push_back(rule);
		if (rule.is_valid()) {
			rule->connect_changed(changed, CONNECT_REFERENCE_COUNTED); // The same rule can stand in the list twice.
		}
	}
	if (active_rule.is_valid() && !rules.has(active_rule)) {
		active_rule.unref();
	}
	_rules_changed();
}

TypedArray<ResponsiveRule> ResponsiveContainer::get_rules() const {
	TypedArray<ResponsiveRule> result;
	for (const Ref<ResponsiveRule> &rule : rules) {
		result.push_back(rule);
	}
	return result;
}

Ref<ResponsiveRule> ResponsiveContainer::find_rule(int p_width, float p_aspect_ratio) const {
	ERR_READ_THREAD_GUARD_V(Ref<ResponsiveRule>());
	ERR_FAIL_COND_V_MSG(p_width < 0, Ref<ResponsiveRule>(), vformat("The width of the container cannot be negative: %d.", p_width));
	ERR_FAIL_COND_V_MSG(!Math::is_finite(p_aspect_ratio) || p_aspect_ratio < 0, Ref<ResponsiveRule>(), vformat("The aspect ratio of the visible picture must be a number from 0: %s.", p_aspect_ratio));
	return _find_rule(_measure_content(false), p_width, p_aspect_ratio, Vector<Ref<ResponsiveRule>>());
}

int ResponsiveContainer::get_content_width(const Ref<ResponsiveRule> &p_rule) const {
	return int(Math::ceil(_get_layout_width(p_rule, _measure_content(false))));
}

Size2 ResponsiveContainer::get_minimum_size() const {
	content = _measure_content(false);
	return _get_narrowest_size(content);
}

Size2 ResponsiveContainer::get_desired_size() const {
	return _get_narrowest_size(_measure_content(true));
}

Vector<int> ResponsiveContainer::get_allowed_size_flags_horizontal() const {
	bool row = !_get_own_layout().is_vertical();
	for (const Ref<ResponsiveRule> &rule : rules) {
		row = row || (rule.is_valid() && !_get_rule_layout(rule).is_vertical());
	}
	Vector<int> flags = { SIZE_FILL };
	if (row) {
		flags.append(SIZE_EXPAND);
		flags.append(SIZE_MAXIMIZE);
	}
	return flags;
}

Vector<int> ResponsiveContainer::get_allowed_size_flags_vertical() const {
	bool column = _get_own_layout().is_vertical();
	for (const Ref<ResponsiveRule> &rule : rules) {
		column = column || (rule.is_valid() && _get_rule_layout(rule).is_vertical());
	}
	Vector<int> flags = { SIZE_FILL };
	if (column) {
		flags.append(SIZE_EXPAND);
		flags.append(SIZE_MAXIMIZE);
	}
	return flags;
}

PackedStringArray ResponsiveContainer::get_configuration_warnings() const {
	PackedStringArray warnings = FlexContainer::get_configuration_warnings();

	bool has_rule = false;
	for (int i = 0; i < rules.size(); i++) {
		if (rules[i].is_null()) {
			continue;
		}
		has_rule = true;
		for (int j = 0; j < i; j++) {
			if (rules[j].is_valid() && rules[j]->get_min_width() == rules[i]->get_min_width() && rules[j]->get_min_aspect_ratio() == rules[i]->get_min_aspect_ratio()) {
				warnings.push_back(vformat(RTR("Rules %d and %d have the same limits. Only rule %d can apply."), j, i, j));
				break;
			}
		}
	}
	for (int i = 0; i < rules.size(); i++) {
		if (rules[i].is_null()) {
			warnings.push_back(vformat(RTR("Rule %d is empty."), i));
		}
	}
	if (has_rule && Object::cast_to<Container>(get_parent()) && !is_set_as_top_level() && !get_h_size_flags().has_flag(SIZE_FILL)) {
		warnings.push_back(RTR("This container is as narrow as its content, so a wider layout can never apply. Set its horizontal size to Fill."));
	}
	return warnings;
}

void ResponsiveContainer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_viewport()->connect(SNAME("size_changed"), callable_mp(this, &ResponsiveContainer::_window_changed));
			if (const Window *viewport_window = Object::cast_to<Window>(get_viewport())) {
				add_to_group(viewport_window->get_size_group());
			}
#ifdef TOOLS_ENABLED
			if (is_part_of_edited_scene()) {
				ProjectSettings::get_singleton()->connect(SNAME("settings_changed"), callable_mp(this, &ResponsiveContainer::_window_changed));
			}
#endif // TOOLS_ENABLED
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_viewport()->disconnect(SNAME("size_changed"), callable_mp(this, &ResponsiveContainer::_window_changed));
			if (const Window *viewport_window = Object::cast_to<Window>(get_viewport())) {
				remove_from_group(viewport_window->get_size_group());
			}
#ifdef TOOLS_ENABLED
			const Callable window_changed = callable_mp(this, &ResponsiveContainer::_window_changed);
			if (ProjectSettings::get_singleton()->is_connected(SNAME("settings_changed"), window_changed)) {
				ProjectSettings::get_singleton()->disconnect(SNAME("settings_changed"), window_changed);
			}
#endif // TOOLS_ENABLED
			_frame_started();
		} break;

		// Before FlexContainer places the children.
		case NOTIFICATION_PRE_SORT_CHILDREN: {
			_choose_rule();
		} break;

		case NOTIFICATION_SORT_CHILDREN: {
			if (active_rule != announced_rule) {
				// Later, so a script can change the children there: during the sort it would get lost.
				callable_mp(this, &ResponsiveContainer::_announce_rule).call_deferred();
			}
		} break;
	}
}

void ResponsiveContainer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rules", "rules"), &ResponsiveContainer::set_rules);
	ClassDB::bind_method(D_METHOD("get_rules"), &ResponsiveContainer::get_rules);
	ClassDB::bind_method(D_METHOD("find_rule", "width", "aspect_ratio"), &ResponsiveContainer::find_rule);
	ClassDB::bind_method(D_METHOD("get_active_rule"), &ResponsiveContainer::get_active_rule);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rules", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("ResponsiveRule")), "set_rules", "get_rules");

	ADD_SIGNAL(MethodInfo("rule_changed", PropertyInfo(Variant::OBJECT, "rule", PROPERTY_HINT_RESOURCE_TYPE, "ResponsiveRule")));
}

ResponsiveContainer::ResponsiveContainer() {
	connect(SceneStringName(size_flags_changed), callable_mp((Node *)this, &Node::update_configuration_warnings));
}
