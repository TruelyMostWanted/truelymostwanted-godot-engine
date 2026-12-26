/**************************************************************************/
/*  osm_request.h                                                         */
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

#include "osm_deserializer.h"

#include "core/templates/safe_refcount.h"
#include "scene/main/load_request.h"

// Reads a map file in the background: on a thread, or in small steps between the frames. The main thread fills the target
// in the last step. It frees itself after that, or when the game ends.
class OSMRequest : public Object {
	GDSOFTCLASS(OSMRequest, Object);

	Ref<LoadRequest> request;
	Ref<OpenStreetMap> target;
	String path;
	Ref<OSMOptions> options;
	OSMDeserializer::Job *job = nullptr;
	int units = 0; // The progress that the request knows.
	int64_t task = -1;
	SafeFlag stopped; // Canceled, or the game ends.

	bool _step(uint64_t p_max_usec);
	void _wait_for_frame();
	void _step_frame();
	void _request_changed();
	void _quit();
	void _finish();
#ifdef THREADS_ENABLED
	static void _run(void *p_request);
#endif // THREADS_ENABLED

public:
	// Main thread only. Without `p_on_thread`, or without threads, it works between the frames.
	static Ref<LoadRequest> start(const String &p_path, const Ref<OpenStreetMap> &p_target, const Ref<OSMOptions> &p_options, bool p_on_thread = true);

	~OSMRequest();
};
