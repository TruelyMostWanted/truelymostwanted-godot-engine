/**************************************************************************/
/*  cheat_code.h                                                          */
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

#include "core/input/input_event.h"
#include "core/io/resource.h"
#include "core/variant/typed_array.h"

// One step of a CheatCode: at most one event per kind. The kinds are alternatives, so one step can be typed on a
// keyboard, clicked or pressed on a gamepad. Mouse motion and touch are not steps.
class CheatStep : public Resource {
	GDCLASS(CheatStep, Resource);

	Ref<InputEventKey> key;
	Ref<InputEventMouseButton> mouse_button;
	Ref<InputEventJoypadButton> joypad_button;
	Ref<InputEventJoypadMotion> joypad_motion;

protected:
	static void _bind_methods();

public:
	// Bits of the kinds; a hold step needs every kind it has to be pressed.
	enum KindBit {
		KIND_BIT_KEY = 1,
		KIND_BIT_MOUSE_BUTTON = 2,
		KIND_BIT_JOYPAD_BUTTON = 4,
		KIND_BIT_JOYPAD_MOTION = 8,
	};

	void set_key(const Ref<InputEventKey> &p_key);
	Ref<InputEventKey> get_key() const { return key; }
	void set_mouse_button(const Ref<InputEventMouseButton> &p_mouse_button);
	Ref<InputEventMouseButton> get_mouse_button() const { return mouse_button; }
	void set_joypad_button(const Ref<InputEventJoypadButton> &p_joypad_button);
	Ref<InputEventJoypadButton> get_joypad_button() const { return joypad_button; }
	void set_joypad_motion(const Ref<InputEventJoypadMotion> &p_joypad_motion);
	Ref<InputEventJoypadMotion> get_joypad_motion() const { return joypad_motion; }

	// The field of the event's kind (KIND_BIT_*), or null; sets r_kind_bit to the kind of the event or 0.
	Ref<InputEvent> get_event_of_kind(const Ref<InputEvent> &p_event, int &r_kind_bit) const;
	// The KIND_BIT_* of the fields that are set.
	int get_kind_mask() const;
	bool is_empty() const { return get_kind_mask() == 0; }
	// True if the event equals the field of its kind; modifiers count, except the ones in p_ignored_modifiers.
	// A joypad motion compares the axis and the direction (p_motion_direction -1 or 1; 0 takes the sign of the event).
	bool matches_event(const Ref<InputEvent> &p_event, uint32_t p_ignored_modifiers = 0, int p_motion_direction = 0) const;
	bool matches(const Ref<InputEvent> &p_event) const { return matches_event(p_event); }

	// `{ "key": InputEventKey, ... }` with the fields that are set; the format of the `cheat_codes/<name>` setting.
	Dictionary to_dictionary() const;
	static Ref<CheatStep> from_dictionary(const Dictionary &p_dictionary);
};

// A sequence of CheatSteps that runs `command_line` through the CommandServer when it is typed: `IDDQD`, or hold Ctrl
// and type `TRIBLADE2002`. Register it with CommandServer.add_cheat_code() or in the Project Settings tab "Cheat Codes".
class CheatCode : public Resource {
	GDCLASS(CheatCode, Resource);

	String code_name;
	Ref<CheatStep> hold;
	TypedArray<CheatStep> steps;
	double step_time = 1.0;
	String command_line;
	bool once = false;

protected:
	static void _bind_methods();

public:
	static constexpr const char *SETTING_PREFIX = "cheat_codes/";

	void set_code_name(const String &p_name);
	String get_code_name() const { return code_name; }
	void set_hold(const Ref<CheatStep> &p_hold);
	Ref<CheatStep> get_hold() const { return hold; }
	void set_steps(const TypedArray<CheatStep> &p_steps);
	TypedArray<CheatStep> get_steps() const { return steps; }
	void set_step_time(double p_seconds);
	double get_step_time() const { return step_time; }
	void set_command_line(const String &p_command_line);
	String get_command_line() const { return command_line; }
	void set_once(bool p_once);
	bool is_once() const { return once; }

	// One step per character of `name` with the key of that character (A-Z, 0-9, space and ASCII punctuation); keeps
	// the other kinds of existing steps and drops steps beyond the length of the name.
	void fill_keys_from_name();
	// The key of one character, or Key::NONE.
	static Key get_key_for_char(char32_t p_char);

	// `{ "hold": step, "steps": [step, ...], "step_time": 1.0, "command_line": "...", "once": false }`.
	Dictionary to_dictionary() const;
	static Ref<CheatCode> from_dictionary(const String &p_name, const Dictionary &p_dictionary);
};
