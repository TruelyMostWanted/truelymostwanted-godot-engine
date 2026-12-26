/**************************************************************************/
/*  video_list_run.cpp                                                    */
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

#include "video_list_run.h"

#include "core/math/math_funcs.h"

// With `p_first_not` or `p_last_not`, a random round does not repeat the film next to it by chance.
Vector<int> VideoListRun::_make_round(int p_first_not, int p_last_not) const {
	Vector<int> new_round;
	const int count = films.size();
	new_round.resize(count);
	int *indices = new_round.ptrw();
	for (int i = 0; i < count; i++) {
		indices[i] = i;
	}
	if (!is_shuffled || count < 2) {
		return new_round;
	}
	for (int i = count - 1; i > 0; i--) {
		SWAP(indices[i], indices[Math::rand() % (i + 1)]);
	}
	if (indices[0] == p_first_not) {
		SWAP(indices[0], indices[1 + Math::rand() % (count - 1)]);
	}
	if (indices[count - 1] == p_last_not) {
		SWAP(indices[count - 1], indices[Math::rand() % (count - 1)]);
	}
	return new_round;
}

void VideoListRun::start(const Ref<VideoStreamPlaylist> &p_playlist, int p_index) {
	*this = VideoListRun();
	playlist = p_playlist;
	films = playlist->get_films();
	is_shuffled = playlist->get_shuffle();
	round = _make_round(-1, -1);
	if (p_index >= 0 && p_index < films.size()) {
		go_to(p_index);
	} else if (!round.is_empty()) {
		position = 0;
	}
}

bool VideoListRun::is_up_to_date() const {
	return is_shuffled == playlist->get_shuffle() && films == playlist->get_films();
}

// By old index, -1 for a removed film. The unchanged start and end of the list keep their films, the ones between are looked up.
Vector<int> VideoListRun::_find_new_indices(const Vector<Ref<VideoStream>> &p_old, const Vector<Ref<VideoStream>> &p_new) {
	const int shorter = MIN(p_old.size(), p_new.size());
	int first = 0;
	while (first < shorter && p_old[first] == p_new[first]) {
		first++;
	}
	int last = 0; // Counted from the end.
	while (last < shorter - first && p_old[p_old.size() - 1 - last] == p_new[p_new.size() - 1 - last]) {
		last++;
	}

	const int new_end = p_new.size() - last;
	Vector<bool> is_known; // By new index.
	is_known.resize_initialized(p_new.size());
	Vector<int> new_indices;
	for (int i = 0; i < p_old.size(); i++) {
		int index = i;
		if (i >= p_old.size() - last) {
			index = i + p_new.size() - p_old.size();
		} else if (i >= first) {
			index = p_new.find(p_old[i], first);
			while (index >= 0 && index < new_end && is_known[index]) {
				index = p_new.find(p_old[i], index + 1);
			}
			index = index < new_end ? index : -1;
		}
		if (index >= 0) {
			is_known.write[index] = true;
		}
		new_indices.push_back(index);
	}
	return new_indices;
}

int VideoListRun::find_new_index(int p_index, const Vector<Ref<VideoStream>> &p_old, const Vector<Ref<VideoStream>> &p_new) {
	if (p_index < 0 || p_index >= p_old.size()) {
		return -1;
	}
	return p_old == p_new ? p_index : _find_new_indices(p_old, p_new)[p_index];
}

void VideoListRun::_move_indices(Vector<int> &r_round, const Vector<int> &p_new_indices) const {
	Vector<int> moved;
	for (int index : r_round) {
		if (p_new_indices[index] >= 0) {
			moved.push_back(p_new_indices[index]);
		}
	}
	r_round = moved;
}

// The list was changed while it plays. The current film and the films that were shown keep their places.
void VideoListRun::follow_edits() {
	if (is_up_to_date()) {
		return;
	}
	const Vector<Ref<VideoStream>> new_films = playlist->get_films();
	const bool was_shuffled = is_shuffled;
	is_shuffled = playlist->get_shuffle();

	const Vector<int> new_indices = _find_new_indices(films, new_films);
	Vector<bool> is_known; // By new index.
	is_known.resize_initialized(new_films.size());
	for (int index : new_indices) {
		if (index >= 0) {
			is_known.write[index] = true;
		}
	}
	films = new_films;

	int kept = 0; // Films of the round up to the current one that are still in the list.
	for (int i = 0; i <= position; i++) {
		kept += new_indices[round[i]] >= 0 ? 1 : 0;
	}
	is_removed = is_removed || (position >= 0 && new_indices[round[position]] < 0);
	position = kept - 1;
	_move_indices(previous_round, new_indices);
	_move_indices(round, new_indices);
	_move_indices(next_round, new_indices);

	if (!is_shuffled || !was_shuffled) {
		const int index = position >= 0 ? round[position] : -1;
		previous_round.clear();
		next_round.clear();
		if (!is_shuffled) {
			round = _make_round(-1, -1);
			position = index;
			return;
		}
		// From now on random: the current film is the first one of the round.
		round = _make_round(-1, -1);
		position = -1;
		if (index >= 0 && !is_removed) {
			round.erase(index);
			round.insert(0, index);
			position = 0;
		}
		return;
	}
	next_round.clear();
	for (int i = 0; i < is_known.size(); i++) {
		if (!is_known[i]) {
			round.insert(position + 1 + Math::rand() % (round.size() - position), i);
		}
	}
}

bool VideoListRun::step(int p_amount) {
	follow_edits();
	if (films.is_empty() || p_amount == 0) {
		return false;
	}
	const VideoListRun before = *this;
	const int old_index = get_index();
	const bool loop = playlist->has_loop();
	const bool forward = p_amount > 0;
	int64_t amount = Math::abs(int64_t(p_amount));
	if (amount > 2 * films.size()) {
		amount = films.size() + amount % films.size(); // The same place in a round, without walking through all of them.
	}

	// Once more if a random order leads to the same film by chance.
	for (int64_t i = 0; i < amount || (is_shuffled && films.size() > 1 && get_index() == old_index && i < 2 * amount + 2); i++) {
		if (forward) {
			position++;
		} else if (!is_removed) {
			position--;
		}
		is_removed = false;
		if (position >= round.size()) {
			if (!loop) {
				*this = before;
				return false;
			}
			previous_round = round;
			round = next_round.is_empty() ? _make_round(round.is_empty() ? -1 : round[round.size() - 1], -1) : next_round;
			next_round.clear();
			position = 0;
		} else if (position < 0) {
			if (!loop) {
				position = 0;
				break;
			}
			next_round = round;
			round = previous_round.is_empty() ? _make_round(-1, round.is_empty() ? -1 : round[0]) : previous_round;
			previous_round.clear();
			position = round.size() - 1;
		}
	}
	return forward || loop || position != before.position || before.is_removed;
}

void VideoListRun::go_to(int p_index) {
	follow_edits();
	is_removed = false;
	if (!is_shuffled) {
		position = p_index;
		return;
	}
	// The films of the round that were not shown yet still come.
	const int place = round.find(p_index, position + 1);
	if (place >= 0) {
		round.remove_at(place);
	}
	position++;
	round.insert(position, p_index);
}

int VideoListRun::get_index() const {
	return position < 0 || is_removed ? -1 : round[position];
}

Ref<VideoStream> VideoListRun::get_film() const {
	const int index = get_index();
	return index < 0 ? Ref<VideoStream>() : films[index];
}
