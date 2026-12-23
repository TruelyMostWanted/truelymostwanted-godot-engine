/**************************************************************************/
/*  picker_number_field.cpp                                               */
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

#include "picker_number_field.h"

#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/main/timer.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box.h"

String PickerNumberField::_number_to_text(int64_t p_number) {
	return String::num_int64(p_number);
}

// Only digits are a number, also those of the player's language. SpinBox alone would calculate `2*30`.
bool PickerNumberField::_text_to_number(const String &p_text, int64_t &r_number) const {
	const String text = TranslationServer::get_singleton()->parse_number(p_text.strip_edges(), _get_locale());
	const String digits = text.lstrip("0");
	r_number = digits.length() > 18 ? MAX_TYPED_NUMBER : digits.to_int();
	return !text.is_empty() && text.lstrip("0123456789").is_empty();
}

String PickerNumberField::_get_shown_text() const {
	if (empty) {
		return "--";
	}
	return two_digits ? _number_to_text(number).lpad(2, "0") : _number_to_text(number);
}

void PickerNumberField::_write_number() {
	value->set_value_no_signal(number);
	line_edit->set_text(_number_to_text(number));
	const String shown_text = _get_shown_text();
	if (line_edit->get_text() != shown_text) {
		value->apply(); // SpinBox remembers its own text now, else it writes that text while drawing.
		line_edit->set_text(shown_text);
	}
	if (changing || line_edit->is_editing()) {
		line_edit->select_all(); // The next digit replaces the number, as after focusing the field.
	}
}

// SpinBox writes its number without `--` and the leading zero when it enters the tree and after the typing starts or ends.
void PickerNumberField::_restore_shown_text() {
	const String shown_text = _get_shown_text();
	if (line_edit->get_text() == shown_text || line_edit->get_text() != _number_to_text(number)) {
		return;
	}
	const bool selected = line_edit->has_selection();
	line_edit->set_text(shown_text);
	if (selected) {
		line_edit->select_all();
	}
}

// Puts the number back into the field and returns true if the player typed another one. The text has to be clean before
// any signal: SpinBox reads it one call later and would bring a number back that the picker has already carried over.
bool PickerNumberField::_take_typed_number(int64_t &r_number) {
	if (line_edit->is_editing()) {
		line_edit->apply_ime();
	}
	const String text = line_edit->get_text();
	if (text == _get_shown_text()) {
		return false;
	}
	_write_number();
	return _text_to_number(text, r_number) && (empty || r_number != number);
}

void PickerNumberField::_submit_typed_number() {
	int64_t typed = 0;
	if (_take_typed_number(typed)) {
		emit_signal(SNAME("number_submitted"), typed);
	}
}

void PickerNumberField::_accept() {
	int64_t typed = 0;
	const bool submitted = _take_typed_number(typed);
	if (!instant_keys) {
		_stop_changing();
	}
	line_edit->accept_event();
	if (submitted) {
		emit_signal(SNAME("number_submitted"), typed);
	}
	emit_signal(SNAME("accepted"));
}

void PickerNumberField::_end_change() {
	changing = false;
	if (repeat_action != StringName()) {
		_stop_repeat(); // The stick may still be held.
	}
}

// Without `editing_toggled`, so the text has to be clean before.
void PickerNumberField::_stop_changing() {
	_end_change();
	line_edit->unedit();
	line_edit->deselect();
}

void PickerNumberField::_deselect_if_idle() {
	if (!changing && !line_edit->is_editing()) {
		line_edit->deselect();
	}
}

bool PickerNumberField::_can_step(int p_direction) const {
	return editable && (p_direction > 0 ? can_step_up : can_step_down);
}

void PickerNumberField::_step(int p_direction, bool p_repeat, const StringName &p_action) {
	_submit_typed_number();
	// The picker may have changed it just now, or a script has removed or hidden the picker.
	if (!_can_step(p_direction) || !is_visible_in_tree()) {
		return;
	}
	if (p_repeat) {
		// Before the step: the picker may forbid the next one in the middle of the signal, and that stops the timer.
		repeat_direction = p_direction;
		repeat_action = p_action;
		repeat_timer->start(REPEAT_DELAY);
	}
	emit_signal(SNAME("stepped"), p_direction);
}

void PickerNumberField::_stop_repeat() {
	repeat_direction = 0;
	repeat_action = StringName();
	repeat_timer->stop();
}

void PickerNumberField::_repeat_timeout() {
	if (repeat_timer->get_wait_time() != REPEAT_INTERVAL) {
		repeat_timer->start(REPEAT_INTERVAL);
	}
	if (repeat_action != StringName()) {
		if (!Input::get_singleton()->is_action_pressed(repeat_action)) {
			_stop_repeat();
			return;
		}
	} else if ((repeat_direction > 0 ? up : down)->get_draw_mode() != BaseButton::DRAW_PRESSED) {
		return; // The pointer left the arrow, it may come back.
	}
	_step(repeat_direction);
}

void PickerNumberField::_update_buttons() {
	if (repeat_direction != 0 && !_can_step(repeat_direction)) {
		_stop_repeat();
	}
	up->set_disabled(!_can_step(1));
	down->set_disabled(!_can_step(-1));
}

void PickerNumberField::_arrow_down(int p_direction) {
	(p_direction > 0 ? up_held : down_held) = true;
	_submit_typed_number();
	if (!is_visible_in_tree()) {
		return; // A script has removed or hidden the picker in the signal.
	}
	if (!line_edit->has_focus() && line_edit->get_focus_mode_with_override() == FOCUS_ALL) {
		// Ends the typing in another field, but starts none here: no caret, no selection, no on-screen keyboard.
		line_edit->grab_focus(true);
		line_edit->unedit();
		line_edit->clear_pending_select_all_on_focus();
		callable_mp(this, &PickerNumberField::_deselect_if_idle).call_deferred(); // SpinBox selects all one call later.
	}
	_step(p_direction, true);
}

void PickerNumberField::_arrow_up(int p_direction) {
	(p_direction > 0 ? up_held : down_held) = false; // `pressed` came before.
	if (repeat_direction == p_direction && repeat_action == StringName()) {
		_stop_repeat();
	}
}

void PickerNumberField::_arrow_pressed(int p_direction) {
	// A screen reader clicks without `button_down`. An arrow that is hidden while held sends `pressed` too.
	if (!(p_direction > 0 ? up_held : down_held) && is_visible_in_tree()) {
		_step(p_direction);
	}
}

// Comes before LineEdit and SpinBox handle the event, an accepted one never reaches them.
void PickerNumberField::_number_gui_input(const Ref<InputEvent> &p_event) {
	if (!editable) {
		return;
	}
	const Ref<InputEventMouseButton> mouse_button = p_event;
	if (mouse_button.is_valid()) {
		const MouseButton button = mouse_button->get_button_index();
		// SpinBox would change the value itself. While not typing, a list around the field scrolls.
		if (mouse_button->is_pressed() && line_edit->is_editing() && (button == MouseButton::WHEEL_UP || button == MouseButton::WHEEL_DOWN)) {
			line_edit->accept_event();
			_step(button == MouseButton::WHEEL_UP ? 1 : -1);
		}
		return;
	}
	if (Ref<InputEventKey>(p_event).is_valid()) {
		_key_input(p_event);
	} else if (Ref<InputEventJoypadButton>(p_event).is_valid() || Ref<InputEventJoypadMotion>(p_event).is_valid()) {
		_joypad_input(p_event);
	}
}

void PickerNumberField::_key_input(const Ref<InputEvent> &p_event) {
	if (!p_event->is_pressed() || line_edit->has_ime_text()) {
		return;
	}
	if (p_event->is_action_pressed("ui_text_submit")) {
		if (line_edit->is_editing() || instant_keys) {
			_accept();
		} // Else LineEdit starts the typing.
	} else if (p_event->is_action("ui_cancel")) {
		if (line_edit->is_editing()) {
			_end_change(); // Then LineEdit ends the typing.
		} else if (changing) {
			line_edit->accept_event();
			_stop_changing();
		}
		_write_number(); // Also while not typing, the text may be cut.
	} else if (p_event->is_action_pressed("ui_up", true, true)) {
		line_edit->accept_event();
		_step(1);
	} else if (p_event->is_action_pressed("ui_down", true, true)) {
		line_edit->accept_event();
		_step(-1);
	}
}

// A stick sends many events while it is held, only the one that pressed the action counts.
static bool _picker_is_first_press(const Ref<InputEvent> &p_event, const StringName &p_action) {
	return Ref<InputEventJoypadMotion>(p_event).is_null() || Input::get_singleton()->is_action_just_pressed_by_event(p_action, p_event);
}

void PickerNumberField::_joypad_input(const Ref<InputEvent> &p_event) {
	if (p_event->is_action_pressed("ui_accept")) {
		line_edit->accept_event();
		if (!_picker_is_first_press(p_event, "ui_accept")) {
			return;
		}
		if (instant_keys || changing) {
			_accept();
			return;
		}
		int64_t typed = 0;
		const bool submitted = _take_typed_number(typed);
		line_edit->unedit();
		line_edit->clear_pending_select_all_on_focus();
		changing = true;
		line_edit->select_all();
		if (submitted) {
			emit_signal(SNAME("number_submitted"), typed);
		}
	} else if (p_event->is_action_pressed("ui_cancel")) {
		if (changing) {
			line_edit->accept_event();
			_write_number();
			_stop_changing();
		}
	} else if (changing || instant_keys) {
		const bool is_up = p_event->is_action_pressed("ui_up", false, true);
		if (is_up || p_event->is_action_pressed("ui_down", false, true)) {
			line_edit->accept_event();
			const StringName action = is_up ? SNAME("ui_up") : SNAME("ui_down");
			if (_picker_is_first_press(p_event, action)) {
				_step(is_up ? 1 : -1, true, action);
			}
		}
	}
}

void PickerNumberField::_editing_toggled(bool p_editing) {
	if (p_editing) {
		return;
	}
	if (Input::get_singleton()->is_action_pressed("ui_cancel")) {
		_write_number(); // Esc closed the popup or dialog around the field.
	} else {
		_submit_typed_number();
	}
}

// LineEdit reports only the end of typing. Cut and a screen reader change the text without it.
void PickerNumberField::_focus_exited() {
	_end_change();
	if (!line_edit->is_editing()) {
		_editing_toggled(false);
	}
}

// Only a screen reader changes the value of the SpinBox directly, with its plus and minus.
void PickerNumberField::_range_value_changed(double p_value) {
	value->set_value_no_signal(number);
	_step(p_value > number ? 1 : -1);
}

void PickerNumberField::_update_widths() {
	const Ref<Font> number_font = line_edit->get_theme_font(SceneStringName(font));
	const int number_font_size = line_edit->get_theme_font_size(SceneStringName(font_size));
	const String widest = String("8").repeat(_number_to_text(max_number).length());
	const float margins = MAX(line_edit->get_theme_stylebox(CoreStringName(normal))->get_minimum_size().width, line_edit->get_theme_stylebox(SNAME("read_only"))->get_minimum_size().width);
	const float number_width = number_font->get_string_size(widest, HORIZONTAL_ALIGNMENT_LEFT, -1, number_font_size).width + margins + line_edit->get_theme_constant(SNAME("caret_width"));
	// At least 3.5 x the font size, the name of the unit needs it. 3 x is enough for two digits without a name.
	value->set_custom_minimum_size(Size2(MAX(Math::ceil(number_width), Math::round(number_font_size * (name_visible ? 3.5f : 3.0f))), 0));

	// A name of up to 5 x the font size widens the field, a longer one is cut at 4.5 x the font size.
	const String shown_name = unit->atr(unit->get_text());
	const int unit_font_size = unit->get_theme_font_size(SceneStringName(font_size));
	const float unit_width = unit->get_theme_font(SceneStringName(font))->get_string_size(shown_name, HORIZONTAL_ALIGNMENT_LEFT, -1, unit_font_size).width;
	const bool cut = unit_width > unit_font_size * 5;
	unit->set_text_overrun_behavior(cut ? TextServer::OVERRUN_TRIM_ELLIPSIS : TextServer::OVERRUN_NO_TRIMMING);
	unit->set_custom_minimum_size(Size2(cut ? Math::round(unit_font_size * 4.5) : 0, 0));
	unit->set_tooltip_text(cut || unit->atr(unit_full_name) != shown_name ? unit_full_name : String());
	line_edit->set_tooltip_text(name_visible ? String() : unit_full_name);
}

void PickerNumberField::add_flat_styles(Button *p_button, const Control *p_theme_owner) {
	const float side_margin = Math::round(2 * p_theme_owner->get_theme_default_base_scale());
	p_button->begin_bulk_theme_override();
	// The editor themes have all of them and give each button the margins of the largest one.
	for (const String state : { "normal", "hover", "pressed", "hover_pressed", "disabled", "normal_mirrored", "hover_mirrored", "pressed_mirrored", "hover_pressed_mirrored", "disabled_mirrored" }) {
		p_button->remove_theme_style_override(state);
		if (!p_theme_owner->has_theme_stylebox(state, SNAME("Button"))) {
			continue;
		}
		Ref<StyleBox> style;
		if (state.begins_with("normal") || state.begins_with("disabled")) {
			style = Ref<StyleBox>(memnew(StyleBoxEmpty));
		} else {
			style = p_theme_owner->get_theme_stylebox(state, SNAME("Button"))->duplicate();
		}
		style->set_content_margin_individual(side_margin, 0, side_margin, 0);
		p_button->add_theme_style_override(state, style);
	}
	p_button->end_bulk_theme_override();
}

void PickerNumberField::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			up->set_button_icon(get_theme_icon(SNAME("up"), SNAME("SpinBox")));
			down->set_button_icon(get_theme_icon(SNAME("down"), SNAME("SpinBox")));
			add_flat_styles(up, this);
			add_flat_styles(down, this);
			callable_mp(this, &PickerNumberField::_update_widths).call_deferred(); // The children get their theme after this node.
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_widths();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				break;
			}
			[[fallthrough]];
		}
		case NOTIFICATION_SCROLL_BEGIN:
		case NOTIFICATION_EXIT_TREE: {
			// These end a press without `button_up`.
			_stop_repeat();
			up_held = false;
			down_held = false;
			if (p_what == NOTIFICATION_EXIT_TREE) {
				changing = false;
			}
		} break;

		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			_stop_repeat();
		} break;
	}
}

void PickerNumberField::_bind_methods() {
	ADD_SIGNAL(MethodInfo("number_submitted", PropertyInfo(Variant::INT, "number")));
	ADD_SIGNAL(MethodInfo("stepped", PropertyInfo(Variant::INT, "direction")));
	ADD_SIGNAL(MethodInfo("accepted"));
}

void PickerNumberField::set_unit(const String &p_name, const String &p_full_name, const String &p_more_text, const String &p_less_text) {
	unit_full_name = p_full_name;
	unit->set_text(p_name);
	value->set_accessibility_name(p_full_name);
	line_edit->queue_accessibility_update(); // It takes over the name of the SpinBox.
	up->set_tooltip_text(p_more_text);
	up->set_accessibility_name(p_more_text);
	down->set_tooltip_text(p_less_text);
	down->set_accessibility_name(p_less_text);
	_update_widths();
}

void PickerNumberField::set_number(int64_t p_number) {
	if (number == p_number && !empty) {
		return; // Leaves a half typed text alone.
	}
	number = p_number;
	empty = false;
	_write_number();
}

int64_t PickerNumberField::get_number() const {
	return number;
}

void PickerNumberField::clear_number() {
	if (!empty) {
		number = 0;
		empty = true;
		_write_number();
	}
}

void PickerNumberField::set_two_digits(bool p_enabled) {
	if (two_digits != p_enabled) {
		two_digits = p_enabled;
		_write_number();
	}
}

void PickerNumberField::set_max_number(int64_t p_max_number) {
	max_number = MAX(p_max_number, 0);
	value->set_max(max_number);
	_update_widths();
}

void PickerNumberField::set_can_step(bool p_up, bool p_down) {
	can_step_up = p_up;
	can_step_down = p_down;
	_update_buttons();
}

void PickerNumberField::set_editable(bool p_editable) {
	if (editable == p_editable) {
		return;
	}
	editable = p_editable;
	if (!editable) {
		changing = false;
		_write_number(); // Before LineEdit reports the end of the typing.
	}
	value->set_editable(editable);
	line_edit->set_focus_mode(editable ? FOCUS_ALL : FOCUS_NONE);
	unit->set_self_modulate(Color(1, 1, 1, editable ? 1.0 : 0.5)); // Label has no color for this.
	_update_buttons();
}

void PickerNumberField::set_buttons_height(int p_height) {
	const Size2 minimum_size = Size2(0, MAX(p_height, 0));
	up->set_custom_minimum_size(minimum_size);
	down->set_custom_minimum_size(minimum_size);
}

void PickerNumberField::set_unit_font_size(int p_font_size) {
	unit->add_theme_font_size_override(SceneStringName(font_size), p_font_size);
	_update_widths();
}

void PickerNumberField::set_name_visible(bool p_visible) {
	name_visible = p_visible;
	unit->set_visible(name_visible);
	_update_widths();
}

float PickerNumberField::get_buttons_height() const {
	return up->get_combined_minimum_size().height;
}

float PickerNumberField::get_number_height() const {
	return value->get_combined_minimum_size().height;
}

void PickerNumberField::set_instant_keys(bool p_enabled) {
	instant_keys = p_enabled;
}

void PickerNumberField::focus_number() {
	if (is_inside_tree() && is_visible_in_tree() && line_edit->get_focus_mode_with_override() == FOCUS_ALL) {
		line_edit->grab_focus();
	}
}

PickerNumberField::PickerNumberField() {
	add_theme_constant_override("separation", 0); // The arrows and the name belong to the number.

	up = memnew(Button);
	up->set_name("Up");
	add_child(up);

	value = memnew(SpinBox);
	value->set_name("Value");
	value->set_allow_greater(true); // 90 minutes and the steps at 0 reach the picker, it carries them over.
	value->set_allow_lesser(true);
	value->set_localize_numeral_system(false);
	value->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	value->set_select_all_on_focus(true);
	// The arrows of the SpinBox take no room. It still draws their icons behind the number, so these are empty.
	value->add_theme_constant_override("buttons_width", 0);
	value->add_theme_constant_override("field_and_buttons_separation", 0);
	value->add_theme_constant_override("set_min_buttons_width_from_icons", 0);
	Ref<ImageTexture> no_icon;
	no_icon.instantiate();
	for (const char *icon : { "updown", "up", "up_hover", "up_pressed", "up_disabled", "down", "down_hover", "down_pressed", "down_disabled" }) {
		value->add_theme_icon_override(icon, no_icon);
	}
	add_child(value);

	line_edit = value->get_line_edit();
	line_edit->add_theme_constant_override("minimum_character_width", 0); // The width comes from _update_widths().
	line_edit->set_virtual_keyboard_type(LineEdit::KEYBOARD_TYPE_NUMBER);
	line_edit->set_virtual_keyboard_show_on_focus(false); // A tap on the number shows it, an arrow does not.
	line_edit->connect(SceneStringName(gui_input), callable_mp(this, &PickerNumberField::_number_gui_input));
	line_edit->connect("editing_toggled", callable_mp(this, &PickerNumberField::_editing_toggled)); // Not deferred, see _take_typed_number().
	line_edit->connect(SceneStringName(focus_exited), callable_mp(this, &PickerNumberField::_focus_exited));
	// Behind the calls of SpinBox, which are deferred too.
	line_edit->connect(SceneStringName(text_submitted), callable_mp(this, &PickerNumberField::_restore_shown_text).unbind(1), CONNECT_DEFERRED);
	line_edit->connect("editing_toggled", callable_mp(this, &PickerNumberField::_restore_shown_text).unbind(1), CONNECT_DEFERRED);
	value->connect(SceneStringName(tree_entered), callable_mp(this, &PickerNumberField::_restore_shown_text));
	value->connect(SceneStringName(value_changed), callable_mp(this, &PickerNumberField::_range_value_changed));

	down = memnew(Button);
	down->set_name("Down");
	add_child(down);

	for (Button *button : { up, down }) {
		const int direction = button == up ? 1 : -1;
		button->set_focus_mode(FOCUS_NONE); // Tab goes from number to number.
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		button->connect("button_down", callable_mp(this, &PickerNumberField::_arrow_down).bind(direction));
		button->connect("button_up", callable_mp(this, &PickerNumberField::_arrow_up).bind(direction));
		button->connect(SceneStringName(pressed), callable_mp(this, &PickerNumberField::_arrow_pressed).bind(direction));
	}
	set_buttons_height(24);

	unit = memnew(Label);
	unit->set_name("Unit");
	unit->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	unit->set_mouse_filter(MOUSE_FILTER_PASS); // For the tooltip.
	add_child(unit);

	repeat_timer = memnew(Timer);
	repeat_timer->set_ignore_time_scale(true); // Also in a pause menu with a time scale of 0.
	repeat_timer->connect("timeout", callable_mp(this, &PickerNumberField::_repeat_timeout));
	add_child(repeat_timer, false, INTERNAL_MODE_FRONT);
}
