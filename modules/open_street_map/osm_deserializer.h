/**************************************************************************/
/*  osm_deserializer.h                                                    */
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

#include "open_street_map.h"
#include "osm_options.h"

#include "core/io/data_result.h"

class LoadRequest;
class OSMMapBuilder;
class OSMSource;

// Reads map files of OpenStreetMap into an OpenStreetMap. Static calls only, nothing is loaded from the internet.
class OSMDeserializer : public Object {
	GDCLASS(OSMDeserializer, Object);

protected:
	static void _bind_methods();

public:
	// One reading of a file that can stop after each step. C++ only.
	class Job {
		String path;
		OSMSource *source = nullptr;
		OSMMapBuilder *builder = nullptr;
		Ref<DataResult> failure;

		void _fail(Error p_error, const String &p_message, int p_line = 0, const String &p_variable = String());

	public:
		// True as long as there is more to do.
		bool step(uint64_t p_max_usec = UINT64_MAX);
		// How much of the file is read, over all passes, from 0 to 1.
		float get_progress() const;
		// Null if everything went well.
		Ref<DataResult> get_failure() const { return failure; }
		// Puts the finished lists into the map and gives the result. Without a failure only.
		Ref<DataResult> finish(const Ref<OpenStreetMap> &p_target);

		// Opens the file. The options are copied.
		Job(const String &p_path, const Ref<OSMOptions> &p_options);
		~Job();
		Job(const Job &) = delete;
		Job &operator=(const Job &) = delete;
	};

	static Ref<OpenStreetMap> deserialize_from_file(const String &p_path, const Ref<OSMOptions> &p_options = Ref<OSMOptions>());
	static Ref<DataResult> try_deserialize_from_file(const String &p_path, const Ref<OSMOptions> &p_options = Ref<OSMOptions>());
	static Ref<LoadRequest> request_deserialize_from_file_into(const String &p_path, const Ref<OpenStreetMap> &p_target, const Ref<OSMOptions> &p_options = Ref<OSMOptions>());
};
