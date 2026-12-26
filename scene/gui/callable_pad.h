/**************************************************************************/
/*  callable_pad.h                                                        */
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

#include "core/object/named_call.h"
#include "scene/gui/pad.h"

// A pad that runs named calls of the CallableServer when it is pressed, and others when it goes off (#955).
class CallablePad : public Pad {
	GDCLASS(CallablePad, Pad);

	Ref<NamedCalls> calls;
	Ref<NamedCalls> calls_when_off;

	void _calls_changed();
	void _set_calls(Ref<NamedCalls> &r_calls, const Ref<NamedCalls> &p_new_calls);
	void _run(const Ref<NamedCalls> &p_calls);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void pressed() override;
	virtual void toggled(bool p_pressed) override;

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_calls(const Ref<NamedCalls> &p_calls);
	Ref<NamedCalls> get_calls() const { return calls; }
	void set_calls_when_off(const Ref<NamedCalls> &p_calls_when_off);
	Ref<NamedCalls> get_calls_when_off() const { return calls_when_off; }
};
