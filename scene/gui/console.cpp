/**************************************************************************/
/*  console.cpp                                                           */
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

#include "console.h"

#include "core/config/engine.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/console_server.h"
#include "core/os/os.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/viewport.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"

bool Console::_is_runtime() const {
	return !Engine::get_singleton()->is_editor_hint();
}

bool Console::_is_available() const {
	ConsoleServer *server = ConsoleServer::get_singleton();
	return server && server->is_available();
}

void Console::_update_state() {
	if (!_is_runtime() || !is_ready()) {
		return;
	}
	bool now = is_visible_in_tree();
	if (now && !_is_available()) {
		// Without the console server (release gate) the control stays hidden.
		hide();
		now = false;
	}
	if (now != open_state) {
		open_state = now;
		if (now) {
			Control *owner = get_viewport() ? get_viewport()->gui_get_focus_owner() : nullptr;
			previous_focus = (owner && !is_ancestor_of(owner)) ? owner->get_instance_id() : ObjectID();
			input_edit->grab_focus();
			emit_signal(SNAME("opened"));
		} else {
			if (input_edit->has_focus()) {
				input_edit->release_focus();
				Control *previous = Object::cast_to<Control>(ObjectDB::get_instance(previous_focus));
				if (previous && previous->is_visible_in_tree()) {
					previous->grab_focus();
				}
			}
			previous_focus = ObjectID();
			emit_signal(SNAME("closed"));
		}
	}
	// Input events are only needed while a shortcut or the tap can toggle the console.
	set_process_input(_is_available() && (!open_action.is_empty() || touch_open_enabled));
}

void Console::_set_input_text(const String &p_text) {
	input_edit->set_text(p_text);
	input_edit->set_caret_column(p_text.length());
}

void Console::_reset_navigation() {
	history_index = -1;
	draft = String();
	completion_list.clear();
	completion_index = -1;
	completion_text = String();
}

void Console::_history_step(int p_direction) {
	ConsoleServer *server = ConsoleServer::get_singleton();
	if (!server) {
		return;
	}
	const PackedStringArray history = server->get_history();
	const int count = history.size();
	if (p_direction < 0) {
		if (count == 0) {
			return;
		}
		if (history_index == -1) {
			draft = input_edit->get_text();
			history_index = count - 1;
		} else {
			history_index = MAX(history_index - 1, 0);
		}
		_set_input_text(history[history_index]);
	} else if (history_index != -1) {
		history_index++;
		if (history_index >= count) {
			history_index = -1;
			_set_input_text(draft);
		} else {
			_set_input_text(history[history_index]);
		}
	}
}

void Console::_complete() {
	ConsoleServer *server = ConsoleServer::get_singleton();
	if (!server) {
		return;
	}
	const String text = input_edit->get_text();
	if (!completion_list.is_empty() && text == completion_text) {
		completion_index = (completion_index + 1) % completion_list.size();
		completion_text = completion_list[completion_index];
		_set_input_text(completion_text);
		return;
	}
	completion_list = server->complete(text);
	completion_index = -1;
	completion_text = String();
	const int count = completion_list.size();
	if (count == 0) {
		return;
	}
	if (count == 1) {
		_set_input_text(completion_list[0] + " ");
		completion_list.clear();
		return;
	}
	String common = completion_list[0];
	for (const String &candidate : completion_list) {
		int length = 0;
		while (length < common.length() && length < candidate.length() && common[length] == candidate[length]) {
			length++;
		}
		common = common.substr(0, length);
	}
	if (common.length() > text.length()) {
		_set_input_text(common);
	}
	completion_text = input_edit->get_text();
	_append(String("  ").join(completion_list), ConsoleServer::OUTPUT_INFO);
}

void Console::_append(const String &p_text, int p_level) {
	Color color = theme_cache.font_color;
	String text = p_text;
	switch (p_level) {
		case ConsoleServer::OUTPUT_WARNING: {
			color = theme_cache.warning_color;
		} break;
		case ConsoleServer::OUTPUT_ERROR: {
			color = theme_cache.error_color;
		} break;
		case ConsoleServer::OUTPUT_COMMAND: {
			color = theme_cache.command_color;
			text = "> " + p_text;
		} break;
		default: {
		} break;
	}
	if (!log_empty) {
		log_label->add_newline();
	}
	log_empty = false;
	log_label->push_color(color);
	log_label->add_text(text);
	log_label->pop();
	_trim_log();
}

void Console::_trim_log() {
	while (log_label->get_paragraph_count() > MAX(max_lines, 1)) {
		if (!log_label->remove_paragraph(0)) {
			break;
		}
	}
}

void Console::_fit(Control *p_child, const Rect2 &p_rect) {
	p_child->set_position(p_rect.position);
	p_child->set_size(p_rect.size);
}

void Console::_layout() {
	if (!input_edit) {
		return;
	}
	const Ref<StyleBox> &panel = theme_cache.panel_style;
	const Point2 offset = panel.is_valid() ? panel->get_offset() : Point2();
	const Size2 panel_size = panel.is_valid() ? panel->get_minimum_size() : Size2();
	const Size2 inner = (get_size() - panel_size).max(Size2());
	const real_t input_height = input_edit->get_combined_minimum_size().height;
	const real_t log_height = MAX(inner.height - input_height - theme_cache.separation, 0);
	_fit(log_label, Rect2(offset, Size2(inner.width, log_height)));
	_fit(input_edit, Rect2(offset + Point2(0, inner.height - input_height), Size2(inner.width, input_height)));
}

void Console::_input_gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	switch (key->get_keycode()) {
		case Key::UP: {
			_history_step(-1);
		} break;
		case Key::DOWN: {
			_history_step(1);
		} break;
		case Key::TAB: {
			_complete();
		} break;
		case Key::ESCAPE: {
			close();
		} break;
		default: {
			return;
		}
	}
	input_edit->accept_event();
}

void Console::_text_submitted(const String &p_text) {
	submit(p_text);
}

void Console::_text_changed(const String &p_text) {
	// Typing leaves the history; our own set_text() calls do not emit text_changed.
	history_index = -1;
}

void Console::_output_added(const String &p_text, int p_level) {
	_append(p_text, p_level);
}

void Console::_handle_touch(const Ref<InputEvent> &p_event) {
	Ref<InputEventScreenTouch> touch = p_event;
	if (touch.is_valid()) {
		if (touch->is_pressed()) {
			if (touches_down.is_empty()) {
				tap_start_msec = OS::get_singleton()->get_ticks_msec();
				tap_move = 0;
			}
			touches_down.insert(touch->get_index());
			tap_candidate = touches_down.size() == 3;
		} else {
			const bool tapped = tap_candidate && (OS::get_singleton()->get_ticks_msec() - tap_start_msec) <= TAP_MAX_MSEC && tap_move <= TAP_MAX_MOVE;
			tap_candidate = false;
			touches_down.erase(touch->get_index());
			if (tapped) {
				toggle();
			}
		}
		return;
	}
	Ref<InputEventScreenDrag> drag = p_event;
	if (drag.is_valid() && tap_candidate) {
		tap_move += drag->get_relative().length();
	}
}

void Console::input(const Ref<InputEvent> &p_event) {
	if (!_is_runtime() || !is_inside_tree() || !_is_available()) {
		return;
	}
	if (!open_action.is_empty() && InputMap::get_singleton()->has_action(open_action) && p_event->is_action_pressed(open_action, false, true)) {
		toggle();
		get_viewport()->set_input_as_handled();
		return;
	}
	// Touch is only watched on devices with a touchscreen, or while open (to close again).
	if (touch_open_enabled && (open_state || DisplayServer::get_singleton()->is_touchscreen_available())) {
		_handle_touch(p_event);
	}
}

void Console::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			ConsoleServer *server = ConsoleServer::get_singleton();
			const Callable added = callable_mp(this, &Console::_output_added);
			if (_is_runtime() && server && !server->is_connected(SNAME("output_added"), added)) {
				server->connect(SNAME("output_added"), added);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			ConsoleServer *server = ConsoleServer::get_singleton();
			const Callable added = callable_mp(this, &Console::_output_added);
			if (server && server->is_connected(SNAME("output_added"), added)) {
				server->disconnect(SNAME("output_added"), added);
			}
			touches_down.clear();
			tap_candidate = false;
			open_state = false;
			previous_focus = ObjectID();
		} break;
		case NOTIFICATION_READY: {
			if (_is_runtime()) {
				// A console starts closed; open() or the shortcut shows it.
				hide();
				open_state = false;
			}
			_update_state();
			_layout();
		} break;
		case NOTIFICATION_APPLICATION_FOCUS_OUT:
		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			// A release can be missed while the window is not focused: forget the touches.
			touches_down.clear();
			tap_candidate = false;
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_state();
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (theme_cache.font.is_valid()) {
				input_edit->add_theme_font_override(SceneStringName(font), theme_cache.font);
				log_label->add_theme_font_override("normal_font", theme_cache.font);
			} else {
				input_edit->remove_theme_font_override(SceneStringName(font));
				log_label->remove_theme_font_override("normal_font");
			}
			if (theme_cache.font_size > 0) {
				input_edit->add_theme_font_size_override(SceneStringName(font_size), theme_cache.font_size);
				log_label->add_theme_font_size_override("normal_font_size", theme_cache.font_size);
			} else {
				input_edit->remove_theme_font_size_override(SceneStringName(font_size));
				log_label->remove_theme_font_size_override("normal_font_size");
			}
			log_label->add_theme_color_override("default_color", theme_cache.font_color);
			input_edit->add_theme_color_override(SceneStringName(font_color), theme_cache.font_color);
			update_minimum_size();
			_layout();
			queue_redraw();
		} break;
		case NOTIFICATION_RESIZED: {
			_layout();
		} break;
		case NOTIFICATION_DRAW: {
			if (theme_cache.panel_style.is_valid()) {
				theme_cache.panel_style->draw(get_canvas_item(), Rect2(Point2(), get_size()));
			}
		} break;
	}
}

Size2 Console::get_minimum_size() const {
	Size2 size = input_edit->get_combined_minimum_size();
	size.height += MAX(theme_cache.separation, 0) + Math::round(80 * get_theme_default_base_scale());
	if (theme_cache.panel_style.is_valid()) {
		size += theme_cache.panel_style->get_minimum_size();
	}
	return size;
}

void Console::open() {
	if (_is_runtime() && !_is_available()) {
		return;
	}
	show();
}

void Console::close() {
	hide();
}

void Console::toggle() {
	if (is_visible()) {
		close();
	} else {
		open();
	}
}

bool Console::is_open() const {
	return _is_runtime() ? open_state : is_visible_in_tree();
}

Ref<ConsoleResult> Console::submit(const String &p_line) {
	if (!_is_runtime()) {
		return ConsoleResult::create(ERR_UNAVAILABLE, "The console does not run commands in the editor.");
	}
	if (!_is_available()) {
		return ConsoleResult::create(ERR_UNAVAILABLE, "The console is not available in this build.");
	}
	input_edit->clear();
	_reset_navigation();
	// The server reports the command, its result and errors through output_added, so the log shows them.
	return ConsoleServer::get_singleton()->execute(p_line);
}

void Console::clear() {
	log_label->clear();
	log_empty = true;
}

void Console::set_open_action(const StringName &p_action) {
	open_action = p_action;
	_update_state();
}

StringName Console::get_open_action() const {
	return open_action;
}

void Console::set_touch_open_enabled(bool p_enabled) {
	touch_open_enabled = p_enabled;
	touches_down.clear();
	tap_candidate = false;
	_update_state();
}

bool Console::is_touch_open_enabled() const {
	return touch_open_enabled;
}

void Console::set_max_lines(int p_lines) {
	max_lines = MAX(p_lines, 1);
	_trim_log();
}

int Console::get_max_lines() const {
	return max_lines;
}

void Console::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open"), &Console::open);
	ClassDB::bind_method(D_METHOD("close"), &Console::close);
	ClassDB::bind_method(D_METHOD("toggle"), &Console::toggle);
	ClassDB::bind_method(D_METHOD("is_open"), &Console::is_open);
	ClassDB::bind_method(D_METHOD("submit", "line"), &Console::submit);
	ClassDB::bind_method(D_METHOD("clear"), &Console::clear);

	ClassDB::bind_method(D_METHOD("set_open_action", "action"), &Console::set_open_action);
	ClassDB::bind_method(D_METHOD("get_open_action"), &Console::get_open_action);
	ClassDB::bind_method(D_METHOD("set_touch_open_enabled", "enabled"), &Console::set_touch_open_enabled);
	ClassDB::bind_method(D_METHOD("is_touch_open_enabled"), &Console::is_touch_open_enabled);
	ClassDB::bind_method(D_METHOD("set_max_lines", "lines"), &Console::set_max_lines);
	ClassDB::bind_method(D_METHOD("get_max_lines"), &Console::get_max_lines);

	ADD_SIGNAL(MethodInfo("opened"));
	ADD_SIGNAL(MethodInfo("closed"));

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "open_action", PROPERTY_HINT_INPUT_NAME, "show_builtin,loose_mode"), "set_open_action", "get_open_action");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "touch_open_enabled"), "set_touch_open_enabled", "is_touch_open_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_lines", PROPERTY_HINT_RANGE, "1,10000,1,or_greater"), "set_max_lines", "get_max_lines");

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, Console, panel_style, "panel");
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, Console, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, Console, font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, Console, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, Console, warning_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, Console, error_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, Console, command_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, Console, separation);
}

Console::Console() {
	log_label = memnew(RichTextLabel);
	log_label->set_scroll_follow(true);
	log_label->set_focus_mode(FOCUS_NONE);
	add_child(log_label, false, INTERNAL_MODE_FRONT);

	input_edit = memnew(LineEdit);
	input_edit->set_keep_editing_on_text_submit(true);
	input_edit->connect(SceneStringName(gui_input), callable_mp(this, &Console::_input_gui_input));
	input_edit->connect(SNAME("text_submitted"), callable_mp(this, &Console::_text_submitted));
	input_edit->connect(SNAME("text_changed"), callable_mp(this, &Console::_text_changed));
	add_child(input_edit, false, INTERNAL_MODE_FRONT);
}
