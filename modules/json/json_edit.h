/**************************************************************************/
/*  json_edit.h                                                           */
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

#include "json_options.h"

#include "core/io/data_result.h"
#include "scene/gui/code_edit.h"

class Timer;

// A code editor for JSON text: after `check_delay` seconds without typing it parses the text and marks the line of the first
// error. The Script tab of a `.json` file uses it (#879).
class JSONEdit : public CodeEdit {
	GDCLASS(JSONEdit, CodeEdit);

	Ref<JSONOptions> options;
	float check_delay = 0.5f;
	int max_check_size = -1;
	Ref<DataResult> result;
	Timer *timer = nullptr;
	Color marked_color = Color(0, 0, 0, 0); // The color of the mark that is shown; transparent: none.

	struct ThemeCache {
		Color mark_color;
	} theme_cache;

	void _text_changed();
	void _text_set();
	void _clear_mark();

protected:
	static void _bind_methods();

public:
	void set_options(const Ref<JSONOptions> &p_options);
	Ref<JSONOptions> get_options() const { return options; }
	void set_check_delay(float p_seconds);
	float get_check_delay() const { return check_delay; }
	void set_max_check_size(int p_bytes);
	int get_max_check_size() const { return max_check_size; }
	Ref<DataResult> get_result() const { return result; }
	// Parses the text now and emits `checked`.
	void check();

	JSONEdit();
};
