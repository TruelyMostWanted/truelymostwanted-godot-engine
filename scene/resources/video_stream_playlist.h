/**************************************************************************/
/*  video_stream_playlist.h                                               */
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

#include "core/variant/typed_array.h"
#include "scene/resources/video_stream.h"

// Several films in an order, and what repeats. It plays nothing itself: VideoStreamPlayer goes through the list.
class VideoStreamPlaylist : public VideoStream {
	GDCLASS(VideoStreamPlaylist, VideoStream);

	Vector<Ref<VideoStream>> streams;
	bool shuffle = false;
	bool loop = true;
	bool loop_track = false;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_loop(bool p_value);
	bool has_loop() const;

	void set_loop_track(bool p_value);
	bool has_loop_track() const;

	void set_shuffle(bool p_value);
	bool get_shuffle() const;

	void set_streams(const TypedArray<VideoStream> &p_streams);
	TypedArray<VideoStream> get_streams() const;
	Vector<Ref<VideoStream>> get_films() const { return streams; } // Not bound: without a copy of the list.

	void add_stream(const Ref<VideoStream> &p_stream);
	void insert_stream(int p_index, const Ref<VideoStream> &p_stream);
	void move_stream(int p_from, int p_to);
	void remove_stream(int p_index);
	int find_stream(const Ref<VideoStream> &p_stream) const;
	String get_stream_name(int p_index) const;

	// Always null: the player opens the films of the list one by one.
	virtual Ref<VideoStreamPlayback> instantiate_playback() override;
};
