/**************************************************************************/
/*  application_server.h                                                  */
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

#include "core/object/object.h"

// Reports focus and background of the whole game (#944, #1783), the same on every platform. It keeps what the platform
// reported and sends a signal only when the answer changes: first the focus is lost, then the game is in the
// background, on the way back the other way round. `SceneTree` hands on the reports and saves after a leaving signal.
// The editor and the project manager never report anything. Main thread only.
class ApplicationServer : public Object {
	GDCLASS(ApplicationServer, Object);

	static ApplicationServer *singleton;

	// Reported by the platform.
	bool application_paused = false; // Phones, web and the editor button.
	bool picture_in_picture = false;
	bool window_was_visible = false; // Never set on a server without a window.
	bool windows_hidden = false; // No window can be seen, but one could before.
	bool focus_reported = true;

	// The answer, the signals follow these two.
	bool in_background = false;
	bool in_focus = true;

	void _update();

protected:
	static void _bind_methods();

public:
	static ApplicationServer *get_singleton();

	bool is_application_in_background() const;

	// Engine hooks, not bound. start(): Main::start() of a game, before the autoloads.
	void start();
	void set_application_paused(bool p_paused);
	void set_picture_in_picture(bool p_enabled);
	void set_windows_visible(bool p_visible);
	void set_focus_reported(bool p_focused);
	// Unlike is_application_in_background(), also true in picture-in-picture.
	bool is_application_paused() const { return application_paused; }

	ApplicationServer();
	~ApplicationServer();
};
