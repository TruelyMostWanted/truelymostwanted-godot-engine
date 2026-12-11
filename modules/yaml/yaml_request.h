/**************************************************************************/
/*  yaml_request.h                                                        */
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

#include "yaml_options.h"
#include "yaml_reader.h"
#include "yaml_writer.h"

#include "core/object/ref_counted.h"
#include "scene/main/load_request.h"

// The work behind the request_ calls: reads or writes a file in slices of the frame, on the main thread (one thread model
// on every platform, the Web export included). The request is a custom step; the result goes in with finish().
class YAMLRequestJob : public RefCounted {
	GDCLASS(YAMLRequestJob, RefCounted);

public:
	enum Kind {
		KIND_READ,
		KIND_WRITE,
	};

private:
	static constexpr uint64_t SLICE_USEC = 4000;
	static inline LocalVector<Ref<YAMLRequestJob>> running;

	Kind kind = KIND_READ;
	Ref<LoadRequest> request;
	Ref<YAMLOptions> options;
	String path;
	Variant target; // Read: the target of deserialize_from_file_into. Write: the value.
	int phase = 0;
	bool done = false;
	Ref<YAMLReader> reader;
	Ref<YAMLWriter> writer;
	Variant stream_type; // The element type of a typed array target, records are built one by one.
	bool streaming = false;
	Array plain;
	Variant single;
	Array write_records;
	int write_index = 0;
	Ref<DataResult> result;
	PackedStringArray warnings;
	int64_t reported = 0;

	void _step();
	void _schedule();
	bool _run_slice();
	bool _read_slice();
	bool _write_slice();
	void _end(const Ref<DataResult> &p_result);
	void _report_progress(int64_t p_position, int64_t p_size);

protected:
	static void _bind_methods() {}

public:
	static Ref<LoadRequest> start_read(const String &p_path, const Variant &p_target, const Ref<YAMLOptions> &p_options);
	static Ref<LoadRequest> start_write(const String &p_path, const Variant &p_value, const Ref<YAMLOptions> &p_options);
	static void cancel_all();
};
