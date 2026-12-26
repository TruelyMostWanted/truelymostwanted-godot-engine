/**************************************************************************/
/*  clip_recorder_web.h                                                   */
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

#include "godot_js.h"

#include "core/io/file_access.h"
#include "scene/main/clip_recorder_server.h"

// Records a WebM (or an MP4, as the browser decides) of the canvas with the `MediaRecorder` of the browser. The browser sends
// the file in small parts, which go straight to `<path>.part`, so only the file itself takes memory.
class ClipRecorderWeb : public ClipPlatformRecorder {
	static ClipRecorderWeb *singleton;
	static bool is_registered;

	Ref<FileAccess> file; // Only while a clip is recorded or saved.
	String path;
	int clip_id = 0; // A part that arrives late does not get into the next clip.
	bool is_ended = false; // Nothing more comes.
	Error error = OK;

	static ClipPlatformRecorder *_create();

	WASM_EXPORT static void _data_callback(int p_clip_id, const uint8_t *p_data, int p_size);
	static void _add_data(int p_clip_id, const PackedByteArray &p_data);
	WASM_EXPORT static void _end_callback(int p_clip_id, int p_failed);
	static void _end(int p_clip_id, bool p_failed);

	void _remove_part();

public:
	virtual String get_extension() const override;
	virtual Error start(const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length) override;
	virtual void stop() override;
	virtual bool is_done() const override;
	virtual Error finish() override;
	virtual void cancel() override;

	ClipRecorderWeb();
	virtual ~ClipRecorderWeb() override;
};
