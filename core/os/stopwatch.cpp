/**************************************************************************/
/*  stopwatch.cpp                                                         */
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

#include "stopwatch.h"

#include "core/object/class_db.h"
#include "core/os/os.h"

String Stopwatch::_to_string() {
	return get_elapsed().to_text();
}

Ref<Stopwatch> Stopwatch::start_new() {
	Ref<Stopwatch> stopwatch;
	stopwatch.instantiate();
	stopwatch->start();
	return stopwatch;
}

void Stopwatch::start() {
	if (running) {
		return;
	}
	running = true;
	started_at = OS::get_singleton()->get_ticks_usec();
}

void Stopwatch::stop() {
	if (!running) {
		return;
	}
	elapsed_before += OS::get_singleton()->get_ticks_usec() - started_at;
	running = false;
}

void Stopwatch::reset() {
	running = false;
	elapsed_before = 0;
}

void Stopwatch::restart() {
	reset();
	start();
}

TimeSpan Stopwatch::get_elapsed() const {
	uint64_t elapsed = elapsed_before;
	if (running) {
		elapsed += OS::get_singleton()->get_ticks_usec() - started_at;
	}
	return TimeSpan::from_microseconds(elapsed);
}

void Stopwatch::_bind_methods() {
	ClassDB::bind_static_method("Stopwatch", D_METHOD("start_new"), &Stopwatch::start_new);

	ClassDB::bind_method(D_METHOD("start"), &Stopwatch::start);
	ClassDB::bind_method(D_METHOD("stop"), &Stopwatch::stop);
	ClassDB::bind_method(D_METHOD("reset"), &Stopwatch::reset);
	ClassDB::bind_method(D_METHOD("restart"), &Stopwatch::restart);
	ClassDB::bind_method(D_METHOD("is_running"), &Stopwatch::is_running);
	ClassDB::bind_method(D_METHOD("get_elapsed"), &Stopwatch::get_elapsed);

	// Visible in the debugger, never stored, no setter. The inspector grays out a row only with `PROPERTY_USAGE_READ_ONLY`.
	ADD_PROPERTY(PropertyInfo(Variant::TIME_SPAN, "elapsed", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY), "", "get_elapsed");
}
