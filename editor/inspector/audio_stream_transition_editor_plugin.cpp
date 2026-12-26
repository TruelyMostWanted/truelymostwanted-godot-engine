/**************************************************************************/
/*  audio_stream_transition_editor_plugin.cpp                             */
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

#include "audio_stream_transition_editor_plugin.h"

#include "core/core_string_names.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_fade.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"

// Adds the points of one fade that starts at p_x and is p_width wide. Volume 0 is at p_bottom, volume 1 at p_top.
static void _add_fade(PackedVector2Array &r_points, float p_from, float p_to, int p_curve, float p_x, float p_width, float p_top, float p_bottom) {
	const int steps = CLAMP((int)(p_width / (3.0f * EDSCALE)), 1, 128);
	AudioFade fade;
	fade.start(p_from, p_to, 1.0, p_curve);
	for (int i = 0; i <= steps; i++) {
		fade.elapsed = (double)i / steps;
		r_points.push_back(Vector2(p_x + p_width * i / steps, Math::lerp(p_bottom, p_top, fade.get_value())));
	}
}

void AudioStreamTransitionPreview::_draw_volume(const PackedVector2Array &p_points, float p_bottom, const Color &p_color, bool p_dashed) {
	// The area below the line, one piece per step: a polygon of the whole area cannot be triangulated in every case.
	const Color area(p_color, p_color.a * (p_dashed ? 0.1f : 0.2f));
	for (int i = 1; i < p_points.size(); i++) {
		const Vector2 &a = p_points[i - 1];
		const Vector2 &b = p_points[i];
		if (b.x > a.x) {
			draw_primitive({ a, b, Vector2(b.x, p_bottom), Vector2(a.x, p_bottom) }, { area, area, area, area }, PackedVector2Array());
		}
	}
	const float width = Math::round(2.0f * EDSCALE);
	if (!p_dashed) {
		draw_polyline(p_points, p_color, width, true);
		return;
	}
	// `draw_dashed_line()` starts a new dash at every call, so the dashes of a curve are measured along all its points.
	const float dash = 5.0f * EDSCALE;
	const float period = 9.0f * EDSCALE;
	PackedVector2Array dashes;
	float phase = 0.0f;
	for (int i = 1; i < p_points.size(); i++) {
		const Vector2 &a = p_points[i - 1];
		const float length = a.distance_to(p_points[i]);
		const Vector2 direction = a.direction_to(p_points[i]);
		for (float done = 0.0f; done < length;) {
			const bool visible_part = phase < dash;
			const float step = (visible_part ? dash : period) - phase;
			const float next = MIN(done + step, length);
			if (visible_part) {
				dashes.push_back(a + direction * done);
				dashes.push_back(a + direction * next);
			}
			if (done + step > length) {
				phase += length - done;
			} else {
				phase = visible_part ? dash : 0.0f;
			}
			done = next;
		}
	}
	draw_multiline(dashes, p_color, width, true);
}

String AudioStreamTransitionPreview::get_time_text(float p_seconds) {
	return vformat(TTR("%s s", "Seconds"), String::num(p_seconds, 2).trim_suffix(".0"));
}

void AudioStreamTransitionPreview::_draw_picture() {
	const Size2 size = get_size();
	draw_rect(Rect2(Point2(), size), get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));

	const bool is_cut = transition->get_mode() == AudioStreamTransition::MODE_CUT;
	const float fade_out = is_cut ? 0.0f : transition->get_fade_out_duration();
	const float fade_in = is_cut ? 0.0f : transition->get_fade_in_duration();
	const float in_start = transition->get_mode() == AudioStreamTransition::MODE_FADE_OUT_IN ? fade_out : 0.0f;
	const float total = MAX(fade_out, in_start + fade_in);

	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const Color old_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	const Color new_color = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const String old_name = TTR("Old", "Audio Stream");
	const String new_name = TTR("New", "Audio Stream");
	const float old_width = font->get_string_size(old_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
	const float new_width = font->get_string_size(new_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;

	const float gap = 5.0f * EDSCALE;
	const float left = 12.0f * EDSCALE;
	const float right = size.x - left;
	const float top = 12.0f * EDSCALE;
	const float bottom = size.y - font->get_height(font_size) - 4.0f * EDSCALE;
	// Room before and after the change, wide enough for the names of both streams.
	const float margin = MAX((right - left) / 7.0f, MAX(old_width, new_width) + gap * 2.0f);
	const float change_width = right - left - margin * 2.0f;
	if (change_width <= 0.0f || bottom <= top || !Math::is_finite(total)) {
		return;
	}
	const float start = total > 0.0f ? left + margin : (left + right) * 0.5f;
	const float second = total > 0.0f ? change_width / total : 0.0f; // Width of one second.

	// Time axis: the start, the end, and in between the end of the first fade if its text has room.
	const Color axis_color(old_color, old_color.a * 0.25f);
	const float line_width = MAX(1.0f, Math::floor(EDSCALE));
	draw_line(Point2(left, bottom), Point2(right, bottom), axis_color, line_width);
	const float first_end = in_start > 0.0f ? in_start : MIN(fade_out, fade_in);
	const float marks[3] = { 0.0f, total, first_end };
	float text_from[3] = {};
	float text_to[3] = {};
	for (int i = 0; i < 3; i++) {
		if (i > 0 && (marks[i] <= 0.0f || (i == 2 && marks[i] >= total))) {
			continue;
		}
		const float x = start + marks[i] * second;
		draw_line(Point2(x, top - gap), Point2(x, bottom), axis_color, line_width);
		const String text = get_time_text(marks[i]);
		const float text_width = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
		text_from[i] = x - text_width * 0.5f;
		text_to[i] = x + text_width * 0.5f;
		if (i == 2 && (text_from[2] < text_to[0] + gap || text_to[2] > text_from[1] - gap)) {
			continue;
		}
		draw_string(font, Point2(text_from[i], bottom + 2.0f * EDSCALE + font->get_ascent(font_size)), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(old_color, old_color.a * 0.75f));
	}

	PackedVector2Array old_line;
	old_line.push_back(Vector2(left, top));
	if (fade_out > 0.0f) {
		_add_fade(old_line, 1.0f, 0.0f, transition->get_curve(), start, fade_out * second, top, bottom);
	} else {
		old_line.push_back(Vector2(start, top));
		old_line.push_back(Vector2(start, bottom));
	}
	_draw_volume(old_line, bottom, old_color, true);

	PackedVector2Array new_line;
	if (fade_in > 0.0f) {
		_add_fade(new_line, 0.0f, 1.0f, transition->get_curve(), start + in_start * second, fade_in * second, top, bottom);
	} else {
		new_line.push_back(Vector2(start + in_start * second, top));
	}
	new_line.push_back(Vector2(right, top));
	_draw_volume(new_line, bottom, new_color, false);

	const float name_y = top + 2.0f * EDSCALE + font->get_ascent(font_size);
	draw_string(font, Point2(left + gap, name_y), old_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, old_color);
	draw_string(font, Point2(right - gap - new_width, name_y), new_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, new_color);
}

void AudioStreamTransitionPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			set_custom_minimum_size(Size2(0, 124 * EDSCALE));
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			_draw_picture();
		} break;
	}
}

AudioStreamTransitionPreview::AudioStreamTransitionPreview(const Ref<AudioStreamTransition> &p_transition) {
	transition = p_transition;
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_focus_mode(FOCUS_NONE);
	set_clip_contents(true);
	// Every setter emits `changed`, also when an undo calls it.
	transition->connect_changed(callable_mp(static_cast<CanvasItem *>(this), &CanvasItem::queue_redraw));
}

// An empty side misses nothing. An unknown `uid://` does: its file is gone.
static bool _is_stream_missing(const String &p_rule_path) {
	if (p_rule_path.is_empty()) {
		return false;
	}
	const String path = ResourceUID::ensure_path_nocheck(p_rule_path);
	return path.is_empty() || !FileAccess::exists(path.get_slice("::", 0)); // A stream inside of a scene has the path of the scene.
}

// The path that a person knows. An unknown `uid://` has none.
static String _get_shown_path(const String &p_rule_path) {
	const String path = ResourceUID::ensure_path_nocheck(p_rule_path);
	return path.is_empty() ? p_rule_path : path;
}

// The type of the file, for its icon. Empty as long as the editor does not know the file.
static String _get_stream_type(const String &p_rule_path) {
	const EditorFileSystem *file_system = EditorFileSystem::get_singleton(); // Unit tests have none.
	return p_rule_path.is_empty() || !file_system ? String() : file_system->get_file_type(_get_shown_path(p_rule_path));
}

void StreamTransitionSide::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			arrow_button->set_button_icon(get_theme_icon(SNAME("select_arrow"), SNAME("Tree")));
			file_button->add_theme_constant_override("icon_max_width", get_theme_constant(SNAME("class_icon_size"), EditorStringName(Editor)));
			if (path.is_empty()) {
				const Color color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));
				file_button->add_theme_color_override(SceneStringName(font_color), color);
			} else if (_is_stream_missing(path)) {
				file_button->set_button_icon(get_editor_theme_icon(SNAME("Breakpoint"))); // A dot, red as in the script editor.
				const Color color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
				for (const char *name : { "icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color", "icon_disabled_color" }) {
					file_button->add_theme_color_override(name, color);
				}
			} else {
				const String type = _get_stream_type(path);
				file_button->set_button_icon(EditorNode::get_singleton()->get_class_icon(type.is_empty() ? stream_type : StringName(type), stream_type));
			}
		} break;
		case NOTIFICATION_DRAW: {
			draw_style_box(get_theme_stylebox(SNAME("child_bg"), SNAME("EditorProperty")), Rect2(Point2(), get_size())); // As behind the value of every other row.
		} break;
	}
}

StreamTransitionSide::StreamTransitionSide(const String &p_path, const StringName &p_stream_type, const String &p_any_tooltip, bool p_read_only, const Callable &p_pressed, const Callable &p_can_drop, const Callable &p_drop) {
	path = p_path;
	stream_type = p_stream_type;
	set_h_size_flags(SIZE_EXPAND_FILL);
	add_theme_constant_override("separation", 0);

	file_button = memnew(Button);
	file_button->set_flat(true);
	file_button->set_theme_type_variation(SNAME("EditorInspectorButton"));
	file_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	file_button->set_text(path.is_empty() ? TTR("Any stream") : _get_shown_path(path).get_file());
	file_button->set_tooltip_text(path.is_empty() ? p_any_tooltip : _get_shown_path(path));
	file_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	file_button->set_clip_text(true);
	file_button->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE);
	file_button->set_h_size_flags(SIZE_EXPAND_FILL);
	file_button->set_disabled(p_read_only);
	file_button->set_drag_forwarding(Callable(), p_can_drop, p_drop);
	file_button->connect(SceneStringName(pressed), p_pressed.bind(this));
	add_child(file_button);

	arrow_button = memnew(Button);
	arrow_button->set_theme_type_variation(SNAME("EditorInspectorFlatButton"));
	arrow_button->set_tooltip_text(TTRC("Choose a stream."));
	arrow_button->set_disabled(p_read_only);
	arrow_button->set_drag_forwarding(Callable(), p_can_drop, p_drop);
	arrow_button->connect(SceneStringName(pressed), p_pressed.bind(this));
	add_child(arrow_button);
}

void AudioStreamTransitionPicker::_notification(int p_what) {
	if (p_what == NOTIFICATION_DRAW) {
		draw_style_box(get_theme_stylebox(SNAME("child_bg"), SNAME("EditorProperty")), Rect2(Point2(), get_size()));
	}
}

AudioStreamTransitionPicker::AudioStreamTransitionPicker() {
	get_assign_button()->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE);
}

void AudioStreamTransitionWarning::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			icon->set_texture(get_editor_theme_icon(SNAME("NodeWarning")));
			text->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		} break;
		case NOTIFICATION_SORT_CHILDREN: {
			// The container has placed both at the top. A line is higher than the sign, and the label has a margin above it.
			const float middle = text->get_theme_stylebox(CoreStringName(normal))->get_offset().y + text->get_line_height(0) * 0.5f;
			icon->set_position(Point2(icon->get_position().x, Math::round(text->get_position().y + middle - icon->get_size().y * 0.5f)));
		} break;
	}
}

AudioStreamTransitionWarning::AudioStreamTransitionWarning(const String &p_text) {
	icon = memnew(TextureRect);
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	icon->set_v_size_flags(SIZE_SHRINK_BEGIN);
	add_child(icon);

	text = memnew(Label(p_text));
	text->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	text->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(text);
}

void AudioStreamTransitionAddButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED:
			set_button_icon(get_editor_theme_icon(SNAME("Add")));
			[[fallthrough]];
		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_RESIZED: {
			// The same space on both sides moves icon and text to the middle. The button adds the separation to it.
			const float space = (get_size().x - get_minimum_size().x) * 0.5f - get_theme_constant(SNAME("h_separation"));
			_set_internal_margin(SIDE_LEFT, MAX(0.0f, space));
			_set_internal_margin(SIDE_RIGHT, MAX(0.0f, space));
			queue_redraw();
		} break;
	}
}

Vector<String> EditorPropertyStreamTransitionRules::get_warnings(const Array &p_rules) {
	Vector<String> warnings;
	HashMap<String, int> used_rules; // Both streams -> number of the first rule that is used for them.
	for (int i = 0; i < p_rules.size(); i++) {
		const Ref<Resource> rule = p_rules[i];
		const String from = rule.is_valid() ? String(rule->get(SNAME("from_path"))) : String();
		const String to = rule.is_valid() ? String(rule->get(SNAME("to_path"))) : String();
		const String streams = _get_shown_path(from) + "\n" + _get_shown_path(to);
		String warning;
		if (_is_stream_missing(from) || _is_stream_missing(to)) {
			warning = vformat(TTR("The file is missing: %s"), _get_shown_path(_is_stream_missing(from) ? from : to));
		} else if (from.is_empty() && to.is_empty()) {
			warning = TTR("Choose a stream, or use Default Transition.");
		} else if (_get_shown_path(from) == _get_shown_path(to)) {
			warning = TTR("Never used. The same stream goes on.");
		} else if (Ref<Resource>(rule->get(SNAME("transition"))).is_null()) {
			warning = TTR("No transition. This rule is skipped.");
		} else if (used_rules.has(streams)) {
			warning = vformat(TTR("Never used. Rule %d has the same streams."), used_rules[streams]);
		} else {
			used_rules[streams] = i + 1;
		}
		warnings.push_back(warning);
	}
	return warnings;
}

Ref<Resource> EditorPropertyStreamTransitionRules::_create_rule() const {
	return Ref<Resource>(Object::cast_to<Resource>(ClassDB::instantiate(rule_type)));
}

Array EditorPropertyStreamTransitionRules::get_shown_state(const Array &p_rules, const Vector<String> &p_warnings, bool p_read_only) {
	Array state;
	state.push_back(p_read_only);
	for (int i = 0; i < p_rules.size(); i++) {
		const Ref<Resource> rule = p_rules[i];
		Array row;
		for (const bool is_to : { false, true }) {
			const String path = rule.is_null() ? String() : String(rule->get(is_to ? SNAME("to_path") : SNAME("from_path")));
			row.push_back(path);
			row.push_back(_get_shown_path(path)); // A moved file keeps its uid.
			row.push_back(_is_stream_missing(path));
			row.push_back(_get_stream_type(path));
		}
		const Ref<Resource> transition = rule.is_valid() ? Ref<Resource>(rule->get(SNAME("transition"))) : Ref<Resource>();
		row.push_back(transition.is_valid() ? (int64_t)transition->get_instance_id() : (int64_t)0);
		row.push_back(transition.is_valid() ? transition->get_name() : String());
		row.push_back(transition.is_valid() ? transition->get_path() : String());
		row.push_back(p_warnings[i]);
		state.push_back(row);
	}
	return state;
}

void EditorPropertyStreamTransitionRules::_set_rules(const String &p_action, const Array &p_rules) {
	// One undo step per action, as in the list of a playlist.
	Object *edited_object = get_edited_object();
	const StringName edited_property = get_edited_property();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, edited_object);
	undo_redo->add_do_property(edited_object, edited_property, p_rules);
	undo_redo->add_do_method(this, "update_property");
	undo_redo->add_undo_property(edited_object, edited_property, get_edited_property_value());
	undo_redo->add_undo_method(this, "update_property");
	undo_redo->commit_action();
}

void EditorPropertyStreamTransitionRules::_set_rule_property(int p_index, const StringName &p_property, const Variant &p_value, const String &p_action) {
	Array rules = Array(get_edited_property_value()).duplicate();
	if (p_index < 0 || p_index >= rules.size()) {
		return;
	}
	Ref<Resource> rule = rules[p_index];
	if (rule.is_null()) {
		// An empty entry of a script: its box edits a new rule.
		rule = _create_rule();
		rule->set(p_property, p_value);
		rules.set(p_index, rule);
		_set_rules(p_action, rules);
		return;
	}
	const Variant before = rule->get(p_property);
	if (before == p_value) {
		update_property();
		return;
	}
	Object *edited_object = get_edited_object();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, edited_object);
	undo_redo->force_fixed_history(); // A new rule has no path yet, but belongs to the history of its list.
	undo_redo->add_do_property(rule.ptr(), p_property, p_value);
	undo_redo->add_do_method(edited_object, "emit_changed"); // The rule is saved in the file of the list.
	undo_redo->add_do_method(this, "update_property");
	undo_redo->add_undo_property(rule.ptr(), p_property, before);
	undo_redo->add_undo_method(edited_object, "emit_changed");
	undo_redo->add_undo_method(this, "update_property");
	undo_redo->commit_action();
}

void EditorPropertyStreamTransitionRules::_set_stream(int p_index, bool p_is_to, const String &p_file) {
	const String path = p_file.is_empty() ? String() : ResourceUID::path_to_uid(p_file);
	_set_rule_property(p_index, p_is_to ? SNAME("to_path") : SNAME("from_path"), path, TTR("Set Stream of Transition Rule"));
}

void EditorPropertyStreamTransitionRules::_transition_changed(const Ref<Resource> &p_transition, int p_index) {
	_set_rule_property(p_index, SNAME("transition"), p_transition, TTR("Set Transition of Rule"));
}

void EditorPropertyStreamTransitionRules::_transition_selected(const Ref<Resource> &p_transition, bool p_inspect) {
	emit_signal(SNAME("resource_selected"), get_edited_property(), p_transition);
}

bool EditorPropertyStreamTransitionRules::_can_drop_stream(const Point2 &p_point, const Variant &p_data, int p_index, bool p_is_to) const {
	const Dictionary drag_data = p_data;
	if (is_read_only() || String(drag_data.get("type", "")) != "files") {
		return false;
	}
	const PackedStringArray files = drag_data.get("files", PackedStringArray());
	return files.size() == 1 && ClassDB::is_parent_class(EditorFileSystem::get_singleton()->get_file_type(files[0]), stream_type);
}

void EditorPropertyStreamTransitionRules::_drop_stream(const Point2 &p_point, const Variant &p_data, int p_index, bool p_is_to) {
	const PackedStringArray files = Dictionary(p_data).get("files", PackedStringArray());
	if (!files.is_empty()) {
		_set_stream(p_index, p_is_to, files[0]);
	}
}

void EditorPropertyStreamTransitionRules::_open_menu(Control *p_side, int p_index, bool p_is_to) {
	menu_index = p_index;
	menu_is_to = p_is_to;
	if (!side_menu) {
		side_menu = memnew(PopupMenu);
		side_menu->add_item(TTRC("Any stream"), MENU_ANY_STREAM);
		side_menu->add_item(TTRC("Load..."), MENU_LOAD);
		side_menu->connect(SceneStringName(id_pressed), callable_mp(this, &EditorPropertyStreamTransitionRules::_menu_pressed));
		add_child(side_menu, false, INTERNAL_MODE_BACK);
	}
	side_menu->set_item_icon(MENU_LOAD, get_editor_theme_icon(SNAME("Load")));
	const Rect2 side = p_side->get_screen_rect();
	side_menu->set_min_size(Size2(side.size.x, 0));
	side_menu->reset_size();
	side_menu->set_position(side.position + Vector2(0, side.size.y));
	side_menu->popup();
}

void EditorPropertyStreamTransitionRules::_menu_pressed(int p_id) {
	if (p_id == MENU_ANY_STREAM) {
		_set_stream(menu_index, menu_is_to, String());
		return;
	}
	if (!dialog) {
		dialog = memnew(EditorFileDialog);
		dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
		List<String> extensions;
		ResourceLoader::get_recognized_extensions_for_type(stream_type, &extensions);
		for (const String &extension : extensions) {
			dialog->add_filter("*." + extension, extension.to_upper());
		}
		dialog->connect("file_selected", callable_mp(this, &EditorPropertyStreamTransitionRules::_file_selected));
		add_child(dialog, false, INTERNAL_MODE_BACK);
	}
	dialog->popup_file_dialog();
}

void EditorPropertyStreamTransitionRules::_file_selected(const String &p_file) {
	// A `.tres` file can hold anything. Only its type is read, the stream is not loaded.
	const String type = ResourceLoader::get_resource_type(p_file);
	if (!ClassDB::is_parent_class(type, stream_type)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("The selected resource (%s) does not match any type expected for this property (%s)."), type, stream_type));
		return;
	}
	_set_stream(menu_index, menu_is_to, p_file);
}

void EditorPropertyStreamTransitionRules::_move(int p_index, int p_offset) {
	Array rules = Array(get_edited_property_value()).duplicate();
	const int target = p_index + p_offset;
	if (p_index < 0 || p_index >= rules.size() || target < 0 || target >= rules.size()) {
		return;
	}
	const Variant rule = rules.get(p_index);
	rules.set(p_index, rules.get(target));
	rules.set(target, rule);
	_set_rules(TTR("Move Transition Rule"), rules);
}

void EditorPropertyStreamTransitionRules::_remove(int p_index) {
	Array rules = Array(get_edited_property_value()).duplicate();
	if (p_index >= 0 && p_index < rules.size()) {
		rules.remove_at(p_index);
		_set_rules(TTR("Remove Transition Rule"), rules);
	}
}

void EditorPropertyStreamTransitionRules::_add() {
	Array rules = Array(get_edited_property_value()).duplicate();
	rules.push_back(_create_rule());
	_set_rules(TTR("Add Transition Rule"), rules);
}

HFlowContainer *EditorPropertyStreamTransitionRules::create_with_line(Control *p_label, Control *p_picker, Control *p_buttons) {
	HFlowContainer *line = memnew(HFlowContainer);
	line->set_alignment(FlowContainer::ALIGNMENT_END); // On a line of their own the buttons stay at the right.

	HBoxContainer *transition = memnew(HBoxContainer); // The label never leaves its picker.
	transition->set_h_size_flags(SIZE_EXPAND_FILL);
	line->add_child(transition);
	transition->add_child(p_label);
	p_picker->set_h_size_flags(SIZE_EXPAND_FILL);
	// A clipped name asks for no width of its own. This leaves room for one like "crossfade.tres".
	p_picker->set_custom_minimum_size(Size2(190 * EDSCALE, 0));
	transition->add_child(p_picker);

	line->add_child(p_buttons);
	return line;
}

void EditorPropertyStreamTransitionRules::_add_row(const Ref<Resource> &p_rule, int p_index, int p_count, const String &p_warning) {
	const bool locked = is_read_only();
	const Color faint_color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));

	PanelContainer *box = memnew(PanelContainer);
	box->add_theme_style_override(SceneStringName(panel), row_style);
	rows->add_child(box);
	VBoxContainer *lines = memnew(VBoxContainer);
	box->add_child(lines);

	HBoxContainer *streams = memnew(HBoxContainer);
	lines->add_child(streams);
	for (const bool is_to : { false, true }) {
		if (is_to) {
			Label *to_label = memnew(Label(TTRC("to")));
			to_label->add_theme_color_override(SceneStringName(font_color), faint_color);
			streams->add_child(to_label);
		}
		const String path = p_rule.is_null() ? String() : String(p_rule->get(is_to ? SNAME("to_path") : SNAME("from_path")));
		streams->add_child(memnew(StreamTransitionSide(path, stream_type, any_tooltip, locked,
				callable_mp(this, &EditorPropertyStreamTransitionRules::_open_menu).bind(p_index, is_to),
				callable_mp(this, &EditorPropertyStreamTransitionRules::_can_drop_stream).bind(p_index, is_to),
				callable_mp(this, &EditorPropertyStreamTransitionRules::_drop_stream).bind(p_index, is_to))));
	}

	Label *with_label = memnew(Label(TTRC("with")));
	with_label->add_theme_color_override(SceneStringName(font_color), faint_color);

	AudioStreamTransitionPicker *picker = memnew(AudioStreamTransitionPicker);
	picker->set_base_type(transition_type);
	picker->set_edited_resource(p_rule.is_valid() ? Ref<Resource>(p_rule->get(SNAME("transition"))) : Ref<Resource>());
	picker->set_editable(!locked);
	picker->connect(SNAME("resource_changed"), callable_mp(this, &EditorPropertyStreamTransitionRules::_transition_changed).bind(p_index));
	picker->connect(SNAME("resource_selected"), callable_mp(this, &EditorPropertyStreamTransitionRules::_transition_selected));

	struct RowButton {
		const char *icon;
		String tooltip;
		Callable callback;
		bool disabled;
	};
	const RowButton buttons[] = {
		{ "MoveUp", TTR("Move up: wins over the rules below that fit equally."), callable_mp(this, &EditorPropertyStreamTransitionRules::_move).bind(p_index, -1), p_index == 0 },
		{ "MoveDown", TTR("Move down: the rules above that fit equally win."), callable_mp(this, &EditorPropertyStreamTransitionRules::_move).bind(p_index, 1), p_index == p_count - 1 },
		{ "Remove", TTR("Remove."), callable_mp(this, &EditorPropertyStreamTransitionRules::_remove).bind(p_index), false },
	};
	HBoxContainer *actions = memnew(HBoxContainer);
	for (const RowButton &info : buttons) {
		Button *button = memnew(Button);
		button->set_flat(true);
		button->set_button_icon(get_editor_theme_icon(info.icon));
		button->set_tooltip_text(info.tooltip);
		button->set_disabled(locked || info.disabled);
		button->connect(SceneStringName(pressed), info.callback);
		actions->add_child(button);
	}
	lines->add_child(create_with_line(with_label, picker, actions));

	if (!p_warning.is_empty()) {
		lines->add_child(memnew(AudioStreamTransitionWarning(p_warning)));
	}
}

void EditorPropertyStreamTransitionRules::update_property() {
	const Array rules = get_edited_property_value();
	const Vector<String> warnings = get_warnings(rules);
	const Array state = get_shown_state(rules, warnings, is_read_only());
	if (state == shown_state) {
		return; // The inspector and each scan of the files call this too. New rows would swallow a click that is held right now.
	}
	shown_state = state;

	for (int i = rows->get_child_count() - 1; i >= 0; i--) {
		Node *row = rows->get_child(i);
		rows->remove_child(row);
		row->queue_free();
	}
	for (int i = 0; i < rules.size(); i++) {
		_add_row(rules[i], i, rules.size(), warnings[i]);
	}
	add_button->set_disabled(is_read_only());
}

void EditorPropertyStreamTransitionRules::_set_read_only(bool p_read_only) {
	update_property();
}

void EditorPropertyStreamTransitionRules::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		row_style->set_bg_color(get_theme_color(SNAME("bg"), SNAME("EditorInspectorArray")).darkened(-0.1)); // As the boxes of other arrays.
		row_style->set_corner_radius_all(EDITOR_GET("interface/theme/corner_radius").operator int() * EDSCALE);
		row_style->set_content_margin_all(6 * EDSCALE);
		shown_state.clear(); // The rows hold colors and icons of the old theme.
		update_property();
	}
}

EditorPropertyStreamTransitionRules::EditorPropertyStreamTransitionRules(const StringName &p_stream_type, const StringName &p_transition_type, const StringName &p_rule_type, const String &p_any_tooltip) :
		stream_type(p_stream_type), transition_type(p_transition_type), rule_type(p_rule_type), any_tooltip(p_any_tooltip) {
	row_style.instantiate();

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);
	set_bottom_editor(box);

	rows = memnew(VBoxContainer);
	box->add_child(rows);

	add_button = memnew(AudioStreamTransitionAddButton);
	add_button->set_text(TTRC("Add Rule"));
	add_button->set_tooltip_text(TTRC("Add a rule for two streams at the end of the list."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyStreamTransitionRules::_add));
	box->add_child(add_button);

	// A file that was added, moved or deleted changes the names and the yellow lines.
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(static_cast<EditorProperty *>(this), &EditorProperty::update_property));
}

EditorPropertyAudioStreamTransitionRules::EditorPropertyAudioStreamTransitionRules() :
		EditorPropertyStreamTransitionRules(AudioStream::get_class_static(), AudioStreamTransition::get_class_static(), AudioStreamTransitionRule::get_class_static(), TTR("Fits any stream. Drop a sound file here to choose one.")) {
}

bool EditorInspectorPluginAudioStreamTransition::can_handle(Object *p_object) {
	return Object::cast_to<AudioStreamTransition>(p_object) || Object::cast_to<AudioStreamTransitions>(p_object);
}

void EditorInspectorPluginAudioStreamTransition::parse_category(Object *p_object, const String &p_category) {
	// Below the class header, above the first row.
	if (p_category == "AudioStreamTransition") {
		add_custom_control(memnew(AudioStreamTransitionPreview(Ref<AudioStreamTransition>(Object::cast_to<AudioStreamTransition>(p_object)))));
	}
}

bool EditorInspectorPluginAudioStreamTransition::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path != "rules" || !Object::cast_to<AudioStreamTransitions>(p_object)) {
		return false;
	}
	add_property_editor(p_path, memnew(EditorPropertyAudioStreamTransitionRules));
	return true;
}

AudioStreamTransitionEditorPlugin::AudioStreamTransitionEditorPlugin() {
	Ref<EditorInspectorPluginAudioStreamTransition> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
