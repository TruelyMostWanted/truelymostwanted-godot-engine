/**************************************************************************/
/*  video_list_run.h                                                      */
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

#include "scene/resources/video_stream_playlist.h"

// Where a player is in a playlist. A round plays each film once: in the order of the list, or in a random one.
// Copied to look ahead: the player takes the copy over when the film really changes.
class VideoListRun {
	Ref<VideoStreamPlaylist> playlist;
	Vector<Ref<VideoStream>> films; // The list that the rounds were made for.
	bool is_shuffled = false;

	// Indices of films. The rounds before and after are kept, so that back and forward find the same films again.
	Vector<int> previous_round;
	Vector<int> round;
	Vector<int> next_round;
	int position = -1; // In `round`.
	bool is_removed = false; // The current film is not in the list any more. `position` is the film before it.

	Vector<int> _make_round(int p_first_not, int p_last_not) const;
	static Vector<int> _find_new_indices(const Vector<Ref<VideoStream>> &p_old, const Vector<Ref<VideoStream>> &p_new);
	void _move_indices(Vector<int> &r_round, const Vector<int> &p_new_indices) const;

public:
	// Where a film of a list is after an edit, or -1 if it is not in the list any more. The same film can be in a list several times.
	static int find_new_index(int p_index, const Vector<Ref<VideoStream>> &p_old, const Vector<Ref<VideoStream>> &p_new);

	// A negative index starts with the first film of the order.
	void start(const Ref<VideoStreamPlaylist> &p_playlist, int p_index = -1);
	// Returns false, and changes nothing, if there is no film in this direction. Back stops at the first film if the list does not repeat.
	bool step(int p_amount);
	void go_to(int p_index);

	void follow_edits(); // The list may be changed while it plays.

	int get_index() const; // -1 if the film is not in the list any more.
	Ref<VideoStream> get_film() const;
	const Vector<Ref<VideoStream>> &get_films() const { return films; }
	int get_film_count() const { return films.size(); }
	Ref<VideoStreamPlaylist> get_playlist() const { return playlist; }
	bool is_up_to_date() const;
};
