/**************************************************************************/
/*  video_stream_playlist.cpp                                             */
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

#include "video_stream_playlist.h"

#include "core/object/class_db.h"

void VideoStreamPlaylist::set_loop(bool p_value) {
	loop = p_value;
	emit_changed();
}

bool VideoStreamPlaylist::has_loop() const {
	return loop;
}

void VideoStreamPlaylist::set_loop_track(bool p_value) {
	loop_track = p_value;
	emit_changed();
}

bool VideoStreamPlaylist::has_loop_track() const {
	return loop_track;
}

void VideoStreamPlaylist::set_shuffle(bool p_value) {
	shuffle = p_value;
	emit_changed();
}

bool VideoStreamPlaylist::get_shuffle() const {
	return shuffle;
}

void VideoStreamPlaylist::set_streams(const TypedArray<VideoStream> &p_streams) {
	// Every entry is kept, also an empty one: the player passes over what it cannot play.
	Vector<Ref<VideoStream>> new_streams;
	new_streams.resize(p_streams.size());
	Ref<VideoStream> *new_streams_ptr = new_streams.ptrw();
	for (int i = 0; i < p_streams.size(); i++) {
		new_streams_ptr[i] = p_streams[i];
	}
	streams = new_streams;
	emit_changed();
}

TypedArray<VideoStream> VideoStreamPlaylist::get_streams() const {
	TypedArray<VideoStream> copy;
	copy.resize(streams.size());
	for (int i = 0; i < streams.size(); i++) {
		copy[i] = streams[i];
	}
	return copy;
}

void VideoStreamPlaylist::add_stream(const Ref<VideoStream> &p_stream) {
	insert_stream(streams.size(), p_stream);
}

void VideoStreamPlaylist::insert_stream(int p_index, const Ref<VideoStream> &p_stream) {
	ERR_FAIL_COND_MSG(p_index < 0 || p_index > streams.size(), vformat("Cannot put a film at index %d, the playlist has %d. Nothing changed.", p_index, streams.size()));
	ERR_FAIL_COND_MSG(p_stream.is_null(), "The film is null. Nothing changed.");
	ERR_FAIL_COND_MSG(Object::cast_to<VideoStreamPlaylist>(p_stream.ptr()), "A playlist cannot be in a playlist. Nothing changed.");
	streams.insert(p_index, p_stream);
	emit_changed();
}

void VideoStreamPlaylist::move_stream(int p_from, int p_to) {
	ERR_FAIL_INDEX_MSG(p_from, streams.size(), vformat("There is no film at index %d. Nothing changed.", p_from));
	ERR_FAIL_INDEX_MSG(p_to, streams.size(), vformat("There is no film at index %d. Nothing changed.", p_to));
	if (p_from == p_to) {
		return;
	}
	const Ref<VideoStream> stream = streams[p_from];
	streams.remove_at(p_from);
	streams.insert(p_to, stream);
	emit_changed();
}

void VideoStreamPlaylist::remove_stream(int p_index) {
	ERR_FAIL_INDEX_MSG(p_index, streams.size(), vformat("There is no film at index %d. Nothing changed.", p_index));
	streams.remove_at(p_index);
	emit_changed();
}

int VideoStreamPlaylist::find_stream(const Ref<VideoStream> &p_stream) const {
	return streams.find(p_stream);
}

String VideoStreamPlaylist::get_stream_name(int p_index) const {
	ERR_FAIL_INDEX_V_MSG(p_index, streams.size(), String(), vformat("There is no film at index %d.", p_index));
	Ref<VideoStream> stream = streams[p_index];
	if (stream.is_null()) {
		return String();
	}
	if (!stream->get_name().is_empty()) {
		return stream->get_name();
	}
	// A film that is saved inside of a scene has the path of the scene, so only its own file counts.
	const String path = stream->is_built_in() ? stream->get_file() : stream->get_path();
	return path.get_file().get_basename();
}

Ref<VideoStreamPlayback> VideoStreamPlaylist::instantiate_playback() {
	return Ref<VideoStreamPlayback>();
}

void VideoStreamPlaylist::_validate_property(PropertyInfo &p_property) const {
	// A list has no file and no subtitles of its own, each film has them.
	if (p_property.name == "file" || p_property.name == "subtitle_path") {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void VideoStreamPlaylist::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_loop", "value"), &VideoStreamPlaylist::set_loop);
	ClassDB::bind_method(D_METHOD("has_loop"), &VideoStreamPlaylist::has_loop);
	ClassDB::bind_method(D_METHOD("set_loop_track", "value"), &VideoStreamPlaylist::set_loop_track);
	ClassDB::bind_method(D_METHOD("has_loop_track"), &VideoStreamPlaylist::has_loop_track);
	ClassDB::bind_method(D_METHOD("set_shuffle", "value"), &VideoStreamPlaylist::set_shuffle);
	ClassDB::bind_method(D_METHOD("get_shuffle"), &VideoStreamPlaylist::get_shuffle);
	ClassDB::bind_method(D_METHOD("set_streams", "value"), &VideoStreamPlaylist::set_streams);
	ClassDB::bind_method(D_METHOD("get_streams"), &VideoStreamPlaylist::get_streams);

	ClassDB::bind_method(D_METHOD("add_stream", "stream"), &VideoStreamPlaylist::add_stream);
	ClassDB::bind_method(D_METHOD("find_stream", "stream"), &VideoStreamPlaylist::find_stream);
	ClassDB::bind_method(D_METHOD("get_stream_name", "index"), &VideoStreamPlaylist::get_stream_name);
	ClassDB::bind_method(D_METHOD("insert_stream", "index", "stream"), &VideoStreamPlaylist::insert_stream);
	ClassDB::bind_method(D_METHOD("move_stream", "from", "to"), &VideoStreamPlaylist::move_stream);
	ClassDB::bind_method(D_METHOD("remove_stream", "index"), &VideoStreamPlaylist::remove_stream);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "has_loop");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop_track"), "set_loop_track", "has_loop_track");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shuffle"), "set_shuffle", "get_shuffle");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "streams", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VideoStream")), "set_streams", "get_streams");
}
