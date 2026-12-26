/**************************************************************************/
/*  audio_stream_playlist.cpp                                             */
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

#include "audio_stream_playlist.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "servers/audio/audio_server.h"

Ref<AudioStreamPlayback> AudioStreamPlaylist::instantiate_playback() {
	Ref<AudioStreamPlaybackPlaylist> playback_playlist;
	playback_playlist.instantiate();
	playback_playlist->playlist = Ref<AudioStreamPlaylist>(this);
	playback_playlist->_update_playback_instances();
	playbacks.insert(playback_playlist.operator->());
	return playback_playlist;
}

void AudioStreamPlaylist::set_list_stream(int p_stream_index, Ref<AudioStream> p_stream) {
	ERR_FAIL_COND(p_stream == this);
	ERR_FAIL_INDEX(p_stream_index, MAX_STREAMS);

	AudioServer::get_singleton()->lock();
	audio_streams[p_stream_index] = p_stream;
	for (AudioStreamPlaybackPlaylist *E : playbacks) {
		E->_update_playback_instances();
	}
	AudioServer::get_singleton()->unlock();
}

Ref<AudioStream> AudioStreamPlaylist::get_list_stream(int p_stream_index) const {
	ERR_FAIL_INDEX_V(p_stream_index, MAX_STREAMS, Ref<AudioStream>());

	return audio_streams[p_stream_index];
}

Vector<Ref<AudioStream>> AudioStreamPlaylist::_get_list() const {
	Vector<Ref<AudioStream>> list;
	list.resize(stream_count);
	for (int i = 0; i < stream_count; i++) {
		list.write[i] = audio_streams[i];
	}
	return list;
}

void AudioStreamPlaylist::_set_list(const Vector<Ref<AudioStream>> &p_list) {
	ERR_FAIL_COND_MSG(p_list.size() > MAX_STREAMS, vformat("An AudioStreamPlaylist holds at most %d streams.", (int)MAX_STREAMS));
	for (const Ref<AudioStream> &stream : p_list) {
		ERR_FAIL_COND_MSG(stream.ptr() == this, "An AudioStreamPlaylist cannot contain itself.");
	}

	AudioServer::get_singleton()->lock();
	stream_count = p_list.size();
	for (int i = 0; i < MAX_STREAMS; i++) {
		audio_streams[i] = i < stream_count ? p_list[i] : Ref<AudioStream>();
	}
	for (AudioStreamPlaybackPlaylist *E : playbacks) {
		E->_update_playback_instances();
	}
	AudioServer::get_singleton()->unlock();
}

void AudioStreamPlaylist::set_streams(const TypedArray<AudioStream> &p_streams) {
	Vector<Ref<AudioStream>> list;
	for (int i = 0; i < p_streams.size(); i++) {
		list.push_back(p_streams[i]);
	}
	_set_list(list);
}

TypedArray<AudioStream> AudioStreamPlaylist::get_streams() const {
	TypedArray<AudioStream> streams;
	for (int i = 0; i < stream_count; i++) {
		streams.push_back(audio_streams[i]);
	}
	return streams;
}

void AudioStreamPlaylist::add_stream(const Ref<AudioStream> &p_stream) {
	insert_stream(stream_count, p_stream);
}

void AudioStreamPlaylist::insert_stream(int p_index, const Ref<AudioStream> &p_stream) {
	ERR_FAIL_INDEX(p_index, stream_count + 1);
	Vector<Ref<AudioStream>> list = _get_list();
	list.insert(p_index, p_stream);
	_set_list(list);
}

void AudioStreamPlaylist::remove_stream(int p_index) {
	ERR_FAIL_INDEX(p_index, stream_count);
	Vector<Ref<AudioStream>> list = _get_list();
	list.remove_at(p_index);
	_set_list(list);
}

void AudioStreamPlaylist::move_stream(int p_from, int p_to) {
	ERR_FAIL_INDEX(p_from, stream_count);
	ERR_FAIL_INDEX(p_to, stream_count);
	Vector<Ref<AudioStream>> list = _get_list();
	const Ref<AudioStream> stream = list[p_from];
	list.remove_at(p_from);
	list.insert(p_to, stream);
	_set_list(list);
}

int AudioStreamPlaylist::find_stream(const Ref<AudioStream> &p_stream) const {
	for (int i = 0; i < stream_count; i++) {
		if (audio_streams[i] == p_stream) {
			return i;
		}
	}
	return -1;
}

String AudioStreamPlaylist::get_stream_name(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, stream_count, String());
	const Ref<AudioStream> &stream = audio_streams[p_index];
	if (stream.is_null()) {
		return String();
	}
	if (!stream->get_name().is_empty()) {
		return stream->get_name();
	}
	// Built-in resources have no file name of their own.
	return stream->get_path().is_resource_file() ? stream->get_path().get_file().get_basename() : String();
}

double AudioStreamPlaylist::get_bpm() const {
	for (int i = 0; i < stream_count; i++) {
		if (audio_streams[i].is_valid()) {
			double bpm = audio_streams[i]->get_bpm();
			if (bpm != 0.0) {
				return bpm;
			}
		}
	}
	return 0.0;
}

double AudioStreamPlaylist::get_length() const {
	double total_length = 0.0;
	for (int i = 0; i < stream_count; i++) {
		total_length += get_stream_length(i);
	}
	return total_length;
}

double AudioStreamPlaylist::get_stream_length(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, stream_count, 0.0);
	const Ref<AudioStream> &stream = audio_streams[p_index];
	if (stream.is_null()) {
		return 0.0;
	}
	// Same rule as the playback: beats when the stream has a BPM, else its length.
	const double bpm = stream->get_bpm();
	const int beat_count = stream->get_beat_count();
	return bpm > 0.0 && beat_count > 0 ? beat_count * 60.0 / bpm : stream->get_length();
}

double AudioStreamPlaylist::get_stream_start_time(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, stream_count, 0.0);
	double start = 0.0;
	for (int i = 0; i < p_index; i++) {
		start += get_stream_length(i);
	}
	return start;
}

int AudioStreamPlaylist::get_stream_index_at(double p_time) const {
	const double length = get_length();
	if (p_time < 0.0 || length <= 0.0) {
		return -1;
	}
	if (p_time >= length) {
		if (!loop) {
			return -1;
		}
		p_time = Math::fmod(p_time, length); // Like start() of the playback.
	}
	for (int i = 0; i < stream_count; i++) {
		const double stream_length = get_stream_length(i);
		if (p_time < stream_length) {
			return i;
		}
		p_time -= stream_length;
	}
	return -1;
}

void AudioStreamPlaylist::set_stream_count(int p_count) {
	ERR_FAIL_COND(p_count < 0 || p_count > MAX_STREAMS);
	AudioServer::get_singleton()->lock();
	stream_count = p_count;
	AudioServer::get_singleton()->unlock();
	notify_property_list_changed();
}

int AudioStreamPlaylist::get_stream_count() const {
	return stream_count;
}

void AudioStreamPlaylist::set_fade_time(float p_time) {
	fade_time = p_time;
}

float AudioStreamPlaylist::get_fade_time() const {
	return fade_time;
}

void AudioStreamPlaylist::set_shuffle(bool p_shuffle) {
	shuffle = p_shuffle;
}

bool AudioStreamPlaylist::get_shuffle() const {
	return shuffle;
}

void AudioStreamPlaylist::set_loop(bool p_loop) {
	loop = p_loop;
}

bool AudioStreamPlaylist::has_loop() const {
	return loop;
}

void AudioStreamPlaylist::set_loop_track(bool p_loop_track) {
	loop_track = p_loop_track;
}

bool AudioStreamPlaylist::has_loop_track() const {
	return loop_track;
}

bool AudioStreamPlaylist::can_play_track(int p_index) const {
	return p_index >= 0 && p_index < stream_count && audio_streams[p_index].is_valid() && get_stream_length(p_index) > 0.0;
}

void AudioStreamPlaylist::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream_count", "stream_count"), &AudioStreamPlaylist::set_stream_count);
	ClassDB::bind_method(D_METHOD("get_stream_count"), &AudioStreamPlaylist::get_stream_count);

	ClassDB::bind_method(D_METHOD("get_bpm"), &AudioStreamPlaylist::get_bpm);

	ClassDB::bind_method(D_METHOD("set_list_stream", "stream_index", "audio_stream"), &AudioStreamPlaylist::set_list_stream);
	ClassDB::bind_method(D_METHOD("get_list_stream", "stream_index"), &AudioStreamPlaylist::get_list_stream);

	ClassDB::bind_method(D_METHOD("set_streams", "streams"), &AudioStreamPlaylist::set_streams);
	ClassDB::bind_method(D_METHOD("get_streams"), &AudioStreamPlaylist::get_streams);
	ClassDB::bind_method(D_METHOD("add_stream", "stream"), &AudioStreamPlaylist::add_stream);
	ClassDB::bind_method(D_METHOD("insert_stream", "index", "stream"), &AudioStreamPlaylist::insert_stream);
	ClassDB::bind_method(D_METHOD("remove_stream", "index"), &AudioStreamPlaylist::remove_stream);
	ClassDB::bind_method(D_METHOD("move_stream", "from", "to"), &AudioStreamPlaylist::move_stream);
	ClassDB::bind_method(D_METHOD("find_stream", "stream"), &AudioStreamPlaylist::find_stream);
	ClassDB::bind_method(D_METHOD("get_stream_name", "index"), &AudioStreamPlaylist::get_stream_name);
	ClassDB::bind_method(D_METHOD("get_stream_length", "index"), &AudioStreamPlaylist::get_stream_length);
	ClassDB::bind_method(D_METHOD("get_stream_start_time", "index"), &AudioStreamPlaylist::get_stream_start_time);
	ClassDB::bind_method(D_METHOD("get_stream_index_at", "time"), &AudioStreamPlaylist::get_stream_index_at);

	ClassDB::bind_method(D_METHOD("set_shuffle", "shuffle"), &AudioStreamPlaylist::set_shuffle);
	ClassDB::bind_method(D_METHOD("get_shuffle"), &AudioStreamPlaylist::get_shuffle);

	ClassDB::bind_method(D_METHOD("set_fade_time", "dec"), &AudioStreamPlaylist::set_fade_time);
	ClassDB::bind_method(D_METHOD("get_fade_time"), &AudioStreamPlaylist::get_fade_time);

	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &AudioStreamPlaylist::set_loop);
	ClassDB::bind_method(D_METHOD("has_loop"), &AudioStreamPlaylist::has_loop);

	ClassDB::bind_method(D_METHOD("set_loop_track", "loop_track"), &AudioStreamPlaylist::set_loop_track);
	ClassDB::bind_method(D_METHOD("has_loop_track"), &AudioStreamPlaylist::has_loop_track);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shuffle"), "set_shuffle", "get_shuffle");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "has_loop");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop_track"), "set_loop_track", "has_loop_track");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_time", PROPERTY_HINT_RANGE, "0,1,0.01,suffix:s"), "set_fade_time", "get_fade_time");

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "streams", PROPERTY_HINT_ARRAY_TYPE, AudioStream::get_class_static()), "set_streams", "get_streams");

	// Not stored any more (`streams` is), but still set when old files load.
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stream_count", PROPERTY_HINT_RANGE, "0," + itos(MAX_STREAMS), PROPERTY_USAGE_NONE), "set_stream_count", "get_stream_count");

	for (int i = 0; i < MAX_STREAMS; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "stream_" + itos(i), PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static(), PROPERTY_USAGE_INTERNAL), "set_list_stream", "get_list_stream", i);
	}

	BIND_CONSTANT(MAX_STREAMS);
}

//////////////////////
//////////////////////

// What has to stop at once is silent after this time, so that nothing clicks.
static constexpr float NO_CLICK_TIME = 0.01f;

AudioStreamPlaybackPlaylist::~AudioStreamPlaybackPlaylist() {
	if (playlist.is_valid()) {
		playlist->playbacks.erase(this);
	}
}

void AudioStreamPlaybackPlaylist::stop() {
	active = false;
	moved = false;
	ending = false;
	restarting = false;
	change.wait = 0.0f;
	_publish_track();
	for (int i = 0; i < playlist->stream_count; i++) {
		if (playback[i].is_valid()) {
			playback[i]->stop();
		}
	}
}

void AudioStreamPlaybackPlaylist::_draw_round(int32_t *r_round) const {
	for (int i = 0; i < playlist->stream_count; i++) {
		r_round[i] = i;
	}

	if (playlist->shuffle) {
		for (int i = 0; i < playlist->stream_count; i++) {
			int swap_with = Math::rand() % uint32_t(playlist->stream_count);
			SWAP(r_round[i], r_round[swap_with]);
		}
	}
}

void AudioStreamPlaybackPlaylist::_go_to_next_round() {
	const bool same_count = order_count == playlist->stream_count;
	if (same_count) {
		memcpy(order.previous_round, order.current_round, sizeof(order.previous_round));
	}
	if (same_count && order.next_ready) {
		memcpy(order.current_round, order.next_round, sizeof(order.current_round));
	} else {
		_draw_round(order.current_round); // Not drawn yet, or the number of tracks has changed since.
	}
	if (!same_count) {
		memcpy(order.previous_round, order.current_round, sizeof(order.previous_round));
		order_count = playlist->stream_count;
	}
	order.next_ready = false;
	order.position = 0;
}

// Before the last round nothing is remembered, so from there on it goes around in that round.
void AudioStreamPlaybackPlaylist::_go_to_previous_round() {
	memcpy(order.next_round, order.current_round, sizeof(order.next_round));
	memcpy(order.current_round, order.previous_round, sizeof(order.current_round));
	order.next_ready = true;
	order.position = playlist->stream_count - 1;
}

bool AudioStreamPlaybackPlaylist::_can_play(int p_index) const {
	return playlist->can_play_track(p_index) && playback[p_index].is_valid();
}

// `stream_count` can change while the playlist plays. The rounds then start anew with the current track.
void AudioStreamPlaybackPlaylist::_update_order_count() {
	const int count = playlist->stream_count;
	if (order_count == count || count == 0) {
		return;
	}
	order_count = count;
	_draw_round(order.current_round);
	order.position = 0;
	for (int i = 0; i < count; i++) {
		if (order.current_round[i] == change.new_index) {
			order.position = i;
		}
	}
	memcpy(order.previous_round, order.current_round, sizeof(order.previous_round));
	order.next_ready = false;
}

// One track forward or back. Returns false, and stays, if there is none.
bool AudioStreamPlaybackPlaylist::_advance(int p_direction) {
	const int count = playlist->stream_count;
	int place = order.position;
	for (int i = 0; i < count * 2; i++) {
		place += p_direction;
		if (place < 0 || place >= count) {
			if (!playlist->loop) {
				return false;
			}
			if (p_direction > 0) {
				_go_to_next_round();
				loop_count++;
			} else {
				_go_to_previous_round();
			}
			place = order.position;
		}
		if (_can_play(order.current_round[place])) {
			order.position = place;
			return true;
		}
	}
	return false;
}

// Behind the last track.
void AudioStreamPlaybackPlaylist::_end_order() {
	list_ended = true;
	for (int i = 0; i < playlist->stream_count; i++) {
		if (_can_play(order.current_round[i])) {
			order.position = i;
		}
	}
}

void AudioStreamPlaybackPlaylist::_step(int p_amount) {
	const int direction = p_amount < 0 ? -1 : 1;
	int64_t amount = Math::abs(int64_t(p_amount));
	int playable = 0;
	for (int i = 0; i < playlist->stream_count; i++) {
		playable += _can_play(i) ? 1 : 0;
	}
	if (playable == 0 || amount == 0) {
		return;
	}
	if (amount > playable * 3) {
		amount = playable * 2 + amount % playable; // Leads to the same place.
	}

	int from = order.current_round[order.position];
	if (list_ended) {
		if (direction > 0) {
			return;
		}
		// The first step back leads to the last track.
		list_ended = false;
		from = -1;
		amount--;
	}
	for (int64_t i = 0; i < amount; i++) {
		if (!_advance(direction)) {
			if (direction > 0) {
				_end_order();
			}
			break;
		}
	}
	if (!list_ended && playlist->shuffle && playable > 1) {
		// The same track again only by chance. Twice, because a new round can begin with it too.
		for (int i = 0; i < 2 && order.current_round[order.position] == from; i++) {
			_advance(direction);
		}
	}
	restart_requested = restart_requested && order.current_round[order.position] == from;
	moved = true;
}

// Puts a track at the place of the order that plays. With `shuffle` it moves behind the current one, so no other track gets lost.
void AudioStreamPlaybackPlaylist::_choose_track(int p_index) {
	const int count = playlist->stream_count;
	int place = 0;
	while (place < count - 1 && order.current_round[place] != p_index) {
		place++;
	}
	if (playlist->shuffle && place != order.position) {
		const int target = place > order.position ? order.position + 1 : order.position;
		const int step = place > target ? -1 : 1;
		for (int i = place; i != target; i += step) {
			order.current_round[i] = order.current_round[i + step];
		}
		order.current_round[target] = p_index;
		place = target;
	}
	order.position = place;
}

void AudioStreamPlaybackPlaylist::_go_to(int p_index) {
	if (p_index < 0 || p_index >= playlist->stream_count) {
		return;
	}
	const int from = order.current_round[order.position];
	if (p_index == from && !list_ended) {
		return; // Goes on.
	}
	list_ended = false;
	restart_requested = false;
	_choose_track(p_index);
	if (!_can_play(p_index)) {
		if (!_advance(1)) {
			_end_order();
		} else if (playlist->shuffle && order.current_round[order.position] == from) {
			_advance(1); // Stays if there is no other track.
		}
	}
	moved = true;
}

void AudioStreamPlaybackPlaylist::_finish() {
	if (list_ended) {
		return;
	}
	const int from = order.current_round[order.position];
	bool repeat = playlist->loop_track;
	if (!repeat && playlist->loop) {
		// The only track of the list starts again.
		repeat = true;
		for (int i = 0; i < playlist->stream_count && repeat; i++) {
			repeat = i == from || !_can_play(i);
		}
	}
	if (repeat) {
		restart_requested = true;
		moved = true;
	} else {
		_step(1);
	}
}

void AudioStreamPlaybackPlaylist::_apply_order_move(const Move &p_move) {
	_update_order_count();
	switch (p_move.move) {
		case TRACK_MOVE_STEP: {
			_step(p_move.value);
		} break;
		case TRACK_MOVE_TO: {
			_go_to(p_move.value);
		} break;
		case TRACK_MOVE_RESTART: {
			list_ended = false; // The last track starts again while it fades out.
			restart_requested = true;
			moved = true;
		} break;
		case TRACK_MOVE_FINISH: {
			_finish();
		} break;
	}
}

// Starts a track from its beginning, at full volume or with a fade in.
void AudioStreamPlaybackPlaylist::_start_track(int p_index, float p_fade_in, int p_curve) {
	if (change.old_index == p_index) {
		change.old_index = -1; // Uses the same playback.
	}
	change.new_index = p_index;
	change.new_gain = p_fade_in > 0.0f ? 0.0f : 1.0f;
	change.wait = 0.0f;
	restarting = false;
	fading_to_next = false;
	track_fade.start(change.new_gain, 1.0f, p_fade_in, p_curve);
	playback[p_index]->start(0);
	track_length = playlist->get_stream_length(p_index);
	stream_todo = track_length;
	track_started = true;
	_update_track_start();
	offset = track_start;
	_find_next_transition();
}

void AudioStreamPlaybackPlaylist::_shorten_old_track(double p_duration) {
	if (change.old_index == -1) {
		return;
	}
	const double left = old_track_fade.active ? old_track_fade.time - old_track_fade.elapsed : change.old_gain * playlist->fade_time;
	if (left > p_duration) {
		old_track_fade.start(change.old_gain, 0.0f, p_duration, AudioFade::CURVE_LINEAR);
	}
}

// The track that still fades out gets loud again where it is, and the current one gets quiet.
void AudioStreamPlaybackPlaylist::_swap_tracks(float p_fade_out, float p_fade_in, int p_curve) {
	const float old_gain = change.new_gain;
	SWAP(change.old_index, change.new_index);
	SWAP(old_todo, stream_todo);
	change.new_gain = (float)change.old_gain;
	change.old_gain = old_gain;
	change.wait = 0.0f;
	old_track_fade.start(old_gain, 0.0f, p_fade_out, p_curve);
	track_fade.start(change.new_gain, 1.0f, p_fade_in, p_curve);
	track_length = playlist->get_stream_length(change.new_index);
	track_started = true;
	_update_track_start();
	offset = track_start + track_length - stream_todo;
	_find_next_transition();
}

// Brings the sound to the place in the order. Two calls between two mix blocks are one change.
void AudioStreamPlaybackPlaylist::_run_move() {
	const float fade_time = MAX(NO_CLICK_TIME, (float)playlist->fade_time);
	const float time_left = MAX(NO_CLICK_TIME, (float)stream_todo);

	if (list_ended) {
		moved = false;
		restart_requested = false;
		restarting = false;
		change.wait = 0.0f;
		if (!ending) {
			ending = true;
			const float duration = MIN(fade_time, time_left);
			track_fade.start(change.new_gain, 0.0f, duration, AudioFade::CURVE_LINEAR);
			_shorten_old_track(duration);
		}
		return;
	}

	const int target = order.current_round[order.position];
	if (target == change.new_index) {
		const bool gets_quiet = !fading_to_next && !restarting && (track_fade.active ? track_fade.to : change.new_gain) < 1.0f;
		moved = false;
		ending = false;
		if (restart_requested) {
			if (!restarting) {
				restarting = true;
				fading_to_next = false;
				change.wait = NO_CLICK_TIME;
				track_fade.start(change.new_gain, 0.0f, NO_CLICK_TIME, AudioFade::CURVE_LINEAR);
			}
		} else {
			if (gets_quiet) {
				change.wait = 0.0f;
				fading_to_next = false;
				track_fade.start(change.new_gain, 1.0f, MIN(fade_time, MAX(NO_CLICK_TIME, (float)stream_todo * 0.5f)), AudioFade::CURVE_LINEAR);
			}
			_update_track_start();
			_find_next_transition();
		}
		restart_requested = false;
		return;
	}

	const bool waited = change.wait > 0.0f && !restarting;
	ending = false;
	restarting = false;
	fading_to_next = false;

	if (nothing_heard) {
		moved = false;
		restart_requested = false;
		playback[change.new_index]->stop();
		_start_track(target, 0.0f, AudioFade::CURVE_LINEAR);
		return;
	}

	// The same change as at the end of a track, only now.
	float fade_out = fade_time;
	float fade_in = 0.0f;
	int curve = AudioFade::CURVE_LINEAR;
	bool waits = playlist->fade_time <= NO_CLICK_TIME;
	bool has_transition = false;
	if (change.new_index < transitions_track_count && target < transitions_track_count) {
		const uint16_t index = track_transitions.pairs[change.new_index * transitions_track_count + target];
		if (index > 0) {
			const TrackTransition &transition = track_transitions.transitions[index - 1];
			has_transition = true;
			fade_out = transition.fade_out_duration;
			fade_in = transition.fade_in_duration;
			curve = transition.curve;
			waits = transition.mode != AudioStreamTransition::MODE_CROSSFADE;
		}
	}
	fade_out = CLAMP(fade_out, NO_CLICK_TIME, time_left);

	// With less time left, it could not get loud and quiet again without a click. Then it starts from its beginning.
	if (target == change.old_index && old_todo > NO_CLICK_TIME * 2.0 && !restart_requested) {
		moved = false;
		// Both fades end in the first half of the time it has left, so its own change to the next track finds only this one.
		const float half_left = (float)old_todo * 0.5f;
		_swap_tracks(MIN(fade_out, half_left), MIN(MAX(NO_CLICK_TIME, has_transition ? fade_in : fade_time), half_left), curve);
		return;
	}

	if (waits) {
		moved = false;
		restart_requested = false;
		if (waited) {
			fade_out = MIN(fade_out, change.wait); // Many quick calls do not make it longer.
		}
		change.wait = fade_out;
		wait_fade_in = fade_in;
		wait_curve = curve;
		track_fade.start(change.new_gain, 0.0f, fade_out, curve);
		_shorten_old_track(fade_out);
		return;
	}

	change.wait = 0.0f;
	if (change.old_index != -1) {
		_shorten_old_track(NO_CLICK_TIME); // Never three tracks at once. The move runs when it is silent.
		return;
	}
	moved = false;
	restart_requested = false;
	change.old_index = change.new_index;
	change.old_gain = change.new_gain;
	old_todo = stream_todo;
	old_track_fade.start(change.new_gain, 0.0f, fade_out, curve);
	_start_track(target, fade_in, curve);
}

// Before the first sound, a move to another track runs at once, so that no track is published that is never heard.
void AudioStreamPlaybackPlaylist::_run_silent_move() {
	if (moved && nothing_heard && !list_ended && order.current_round[order.position] != change.new_index) {
		_run_move();
	}
}

void AudioStreamPlaybackPlaylist::_end_wait() {
	const int target = order.current_round[order.position];
	if (restarting) {
		_start_track(target, 0.0f, AudioFade::CURVE_LINEAR);
		return;
	}
	if (change.old_index != -1) {
		playback[change.old_index]->stop();
		change.old_index = -1;
	}
	playback[change.new_index]->stop();
	_start_track(target, wait_fade_in, wait_curve);
}

// Runs when a track starts, because a crossfade starts the next one before this one ends.
void AudioStreamPlaybackPlaylist::_find_next_transition() {
	has_next_transition = false;
	const int count = playlist->stream_count;
	if (transitions_track_count == 0 || order_count != count) {
		return; // Without transitions the next round is drawn when it starts, as before.
	}

	int next = -1;
	for (int i = order.position + 1; i < count && next == -1; i++) {
		if (playback[order.current_round[i]].is_valid()) {
			next = order.current_round[i];
		}
	}
	next_starts_over = next == -1;
	if (next_starts_over) {
		if (!order.next_ready) {
			_draw_round(order.next_round);
			order.next_ready = true;
		}
		for (int i = 0; i < count && next == -1; i++) {
			if (playback[order.next_round[i]].is_valid()) {
				next = order.next_round[i];
			}
		}
	}

	const int current = change.new_index;
	if (next == -1 || current >= transitions_track_count || next >= transitions_track_count) {
		return;
	}
	const uint16_t transition = track_transitions.pairs[current * transitions_track_count + next];
	if (transition > 0) {
		next_transition = track_transitions.transitions[transition - 1];
		has_next_transition = true;

		// It waits for the fades that still run. After a move back, the track can be in its last seconds already.
		double fade_left = track_fade.active ? track_fade.time - track_fade.elapsed : 0.0;
		if (change.old_index != -1 && old_track_fade.active) {
			fade_left = MAX(fade_left, old_track_fade.time - old_track_fade.elapsed);
		}
		if (fade_left > 0.0) {
			next_transition.fade_out_duration = CLAMP((float)(stream_todo - fade_left), 0.0f, next_transition.fade_out_duration);
		}
	}
}

void AudioStreamPlaybackPlaylist::start(double p_from_pos) {
	_start(p_from_pos);
	started = true;
	start_track = -1;
	if (active) {
		for (const Move &move : early_moves) {
			_apply_order_move(move);
		}
		_run_silent_move();
	}
	early_moves.clear();
	_publish_track();
}

void AudioStreamPlaybackPlaylist::_start(double p_from_pos) {
	if (active) {
		stop();
	}

	p_from_pos = MAX(0, p_from_pos);

	float pl_length = playlist->get_length();
	if (p_from_pos >= pl_length) {
		if (!playlist->loop) {
			return; // No loop, end.
		}
		p_from_pos = Math::fmod((float)p_from_pos, (float)pl_length);
	}

	_draw_round(order.current_round);
	order_count = playlist->stream_count;
	order.next_ready = false;
	order.position = 0;
	list_ended = false;
	loop_count = 0;

	int place = -1; // In the order.
	double play_ofs = p_from_pos;
	if (start_track >= 0 && start_track < playlist->stream_count) {
		if (playlist->shuffle) {
			// It comes first, the others keep their random order behind it.
			for (int i = 1; i < playlist->stream_count; i++) {
				if (order.current_round[i] == start_track) {
					SWAP(order.current_round[i], order.current_round[0]);
					break;
				}
			}
		} else {
			order.position = start_track;
		}
		if (_can_play(start_track) || _advance(1)) {
			place = order.position;
			play_ofs = 0.0;
			track_length = playlist->get_stream_length(order.current_round[place]);
			stream_todo = track_length;
		}
	} else {
		for (int i = 0; i < playlist->stream_count; i++) {
			const int idx = order.current_round[i];
			if (playlist->audio_streams[idx].is_valid()) {
				const double length = playlist->get_stream_length(idx);
				if (play_ofs < length) {
					place = i;
					track_length = length;
					stream_todo = length - play_ofs;
					break;
				} else {
					play_ofs -= length;
				}
			}
		}
	}
	memcpy(order.previous_round, order.current_round, sizeof(order.previous_round));

	if (place == -1) {
		return;
	}

	order.position = place;
	change = PlaylistChange();
	change.new_index = order.current_round[place];
	playback[change.new_index]->start(play_ofs);
	old_track_fade.active = false;
	track_fade.active = false;
	fading_to_next = false;
	moved = false;
	restart_requested = false;
	restarting = false;
	ending = false;
	nothing_heard = true;

	active = true;
	track_started = true;
	_update_track_start();
	offset = start_track == -1 ? p_from_pos : track_start;
	_find_next_transition();
}

void AudioStreamPlaybackPlaylist::seek(double p_time) {
	stop();
	start(p_time);
}

int AudioStreamPlaybackPlaylist::mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) {
	if (!active) {
		return 0;
	}

	double time_dec = (1.0 / AudioServer::get_singleton()->get_mix_rate());
	double fade_dec = (1.0 / playlist->fade_time) / AudioServer::get_singleton()->get_mix_rate();

	// The block after a pause was set only fades out. A move that waits then runs when the sound goes on.
	const bool pausing = moved && AudioServer::get_singleton()->is_playback_paused(Ref<AudioStreamPlayback>(this));

	int todo = p_frames;

	while (todo) {
		if (moved && !pausing) {
			_run_move();
		}

		int to_mix = MIN(todo, MIX_BUFFER_SIZE);
		if (change.wait > 0.0f) {
			to_mix = MIN(to_mix, MAX(1, int(Math::round(change.wait / time_dec)))); // The next track starts right after the wait.
		}

		playback[change.new_index]->mix(mix_buffer, 1.0, to_mix);
		if (change.old_index != -1) {
			playback[change.old_index]->mix(fade_buffer, 1.0, to_mix);
		}

		offset += time_dec * to_mix;

		for (int i = 0; i < to_mix; i++) {
			*p_buffer = mix_buffer[i] * change.new_gain;
			track_fade.advance(time_dec, change.new_gain);
			stream_todo -= time_dec;

			// While a move runs, it decides what comes next. A track without a length cannot repeat.
			const bool move_runs = moved || ending || change.wait > 0.0f;
			const bool repeat_track = playlist->loop_track && track_length > 0.0;
			// The last track of a playlist without a loop has no next one.
			const bool in_transition = has_next_transition && !move_runs && !repeat_track && (!next_starts_over || playlist->loop);
			bool start_next = stream_todo < 0 && !move_runs;
			if (in_transition && !start_next && stream_todo < next_transition.fade_out_duration) {
				if (next_transition.mode == AudioStreamTransition::MODE_CROSSFADE) {
					start_next = true;
				} else if (!fading_to_next) {
					// After a seek, the fade takes the time that is left.
					fading_to_next = true;
					track_fade.start(change.new_gain, 0.0f, stream_todo, next_transition.curve);
				}
			}

			if (start_next && repeat_track) {
				// From its start without a fade. The order stays, and an older track still fades out.
				const int idx = change.new_index;
				playback[idx]->start(0);
				playback[idx]->mix(mix_buffer + i, 1.0, to_mix - i); // Fill rest of mix buffer
				track_fade.active = false;
				change.new_gain = 1.0f;
				fading_to_next = false;
				track_length = playlist->get_stream_length(idx);
				stream_todo = track_length;
				offset = track_start + time_dec * (to_mix - i);
				track_started = true;
			} else if (start_next) {
				//find next stream.
				int prev = change.new_index;
				const double overlap = MAX(0.0, stream_todo);
				bool started_over = false;

				for (int j = 0; j < playlist->stream_count; j++) {
					order.position++;
					if (order.position >= playlist->stream_count) {
						// No loop, exit.
						if (!playlist->loop) {
							// `p_buffer` stands at the last frame of the last track.
							for (int k = 1; k < todo - i; k++) {
								p_buffer[k] = AudioFrame(0, 0);
							}
							todo = to_mix;
							active = false;
							break;
						}

						_go_to_next_round();
						loop_count++;
						offset = time_dec * (to_mix - i);
						started_over = true;
					}
					if (playback[order.current_round[order.position]].is_valid()) {
						break;
					}
				}

				if (!active) {
					break;
				}

				if (playback[order.current_round[order.position]].is_null()) {
					todo = to_mix; // Weird error.
					active = false;
					break;
				}
				change.new_index = order.current_round[order.position];

				if (!started_over) {
					offset += overlap; // The next track is early.
				}

				track_fade.active = false;
				float next_gain = 1.0f;
				bool restart = true;
				if (prev == change.new_index) {
					// Went back to the same one, continue loop (if it loops) or restart if it does not.
					if (playlist->audio_streams[prev]->has_loop()) {
						restart = false;
					}
					change.old_index = -1;
				} else {
					// Index i was already mixed but will be accessed later already, so set it to 0.
					fade_buffer[i] = AudioFrame(0.0, 0.0);
					// Move remaining mixed data to fade buffer.
					for (int j = i + 1; j < to_mix; j++) {
						fade_buffer[j] = mix_buffer[j];
					}

					if (in_transition && change.old_index != -1 && change.old_index != prev) {
						playback[change.old_index]->stop(); // Never three tracks at once.
					}
					change.old_index = prev;
					change.old_gain = change.new_gain;
					old_todo = overlap;
					old_track_fade.active = false;
					if (in_transition) {
						// Silent exactly at its end. If it has ended already, nothing of it is left.
						old_track_fade.start(change.new_gain, 0.0f, overlap, next_transition.curve);
						if (!old_track_fade.active) {
							playback[prev]->stop();
							change.old_index = -1;
						}
						if (next_transition.fade_in_duration > 0.0f) {
							next_gain = 0.0f;
							track_fade.start(0.0f, 1.0f, next_transition.fade_in_duration, next_transition.curve);
						}
					}
				}
				change.new_gain = next_gain;
				fading_to_next = false;

				int idx = change.new_index;

				if (restart) {
					playback[idx]->start(0); // No loop, just cold-restart.
					playback[idx]->mix(mix_buffer + i, 1.0, to_mix - i); // Fill rest of mix buffer
				}

				// Update fade todo.
				stream_todo = playlist->get_stream_length(idx);
				track_length = stream_todo;
				track_started = true;
				_update_track_start();
				_find_next_transition();
			}

			if (change.old_index != -1) {
				old_todo -= time_dec;
				*p_buffer += fade_buffer[i] * change.old_gain;
				if (old_track_fade.active) {
					float gain = 0.0f;
					old_track_fade.advance(time_dec, gain);
					change.old_gain = gain;
				} else {
					change.old_gain -= fade_dec;
				}
				if (change.old_gain <= 0.0) {
					playback[change.old_index]->stop();
					change.old_index = -1;
				}
			}

			p_buffer++;
		}

		todo -= to_mix;
		nothing_heard = false;

		if (pausing) {
			continue; // The move that waits decides what starts or ends.
		}

		if (active && change.wait > 0.0f) {
			change.wait -= to_mix * time_dec;
			if (change.wait < time_dec * 0.5) {
				_end_wait();
			}
		} else if (active && ending && !track_fade.active) {
			// The last track is silent, the list is over.
			for (int i = 0; i < todo; i++) {
				p_buffer[i] = AudioFrame(0, 0);
			}
			todo = 0;
			active = false;
			ending = false;
		}
	}

	_publish_track();
	return p_frames;
}

void AudioStreamPlaybackPlaylist::tag_used_streams() {
	if (active) {
		playlist->audio_streams[change.new_index]->tag_used(playback[change.new_index]->get_playback_position());
	}

	playlist->tag_used(0);
}

int AudioStreamPlaybackPlaylist::get_loop_count() const {
	return loop_count;
}

double AudioStreamPlaybackPlaylist::get_playback_position() const {
	return offset;
}

bool AudioStreamPlaybackPlaylist::is_playing() const {
	return active;
}

void AudioStreamPlaybackPlaylist::_publish_track() {
	current_index.set(active ? change.new_index : -1);
	track_position.set(active ? (float)MAX(0.0, track_length - stream_todo) : 0.0f);
	playlist_position.set(active ? (float)(track_start + MAX(0.0, track_length - stream_todo)) : 0.0f);
	// The serial goes up only after the index is written, so a reader that sees the new serial also sees the new index.
	if (track_started) {
		track_started = false;
		track_serial.increment();
	}
}

void AudioStreamPlaybackPlaylist::_update_track_start() {
	// Runs when a track starts (at most once per track), not per mix block.
	track_start = 0.0;
	for (int i = 0; i < order.position; i++) {
		track_start += playlist->get_stream_length(order.current_round[i]);
	}
}

double AudioStreamPlaybackPlaylist::get_position_in_playlist() const {
	return playlist_position.get();
}

int AudioStreamPlaybackPlaylist::get_current_index() const {
	return current_index.get();
}

Ref<AudioStream> AudioStreamPlaybackPlaylist::get_current_stream() const {
	const int index = current_index.get();
	if (playlist.is_null() || index < 0 || index >= playlist->stream_count) {
		return Ref<AudioStream>();
	}
	return playlist->audio_streams[index];
}

double AudioStreamPlaybackPlaylist::get_position_in_stream() const {
	return track_position.get();
}

bool AudioStreamPlaybackPlaylist::get_track_info(TrackInfo &r_info) const {
	// Serial first: _publish_track() raises it after the index.
	r_info.serial = track_serial.get();
	r_info.index = current_index.get();
	r_info.position = track_position.get();
	r_info.list_position = playlist_position.get();
	r_info.stream = get_current_stream();
	return true;
}

Vector<Ref<AudioStream>> AudioStreamPlaybackPlaylist::get_track_streams() const {
	return playlist.is_valid() ? playlist->_get_list() : Vector<Ref<AudioStream>>();
}

double AudioStreamPlaybackPlaylist::get_track_length(int p_index) const {
	return playlist.is_valid() ? playlist->get_stream_length(p_index) : 0.0;
}

void AudioStreamPlaybackPlaylist::set_track_transitions(const TrackTransitions &p_transitions) {
	ERR_FAIL_COND(playlist.is_null() || active);
	ERR_FAIL_COND(p_transitions.pairs.size() != uint32_t(playlist->stream_count * playlist->stream_count));
	track_transitions = p_transitions;
	transitions_track_count = playlist->stream_count;
}

void AudioStreamPlaybackPlaylist::set_start_track(int p_index) {
	ERR_FAIL_COND(active);
	start_track = p_index;
}

bool AudioStreamPlaybackPlaylist::move_track(TrackMove p_move, int p_value) {
	ERR_FAIL_COND_V(playlist.is_null(), false);
	Move track_move;
	track_move.move = p_move;
	track_move.value = p_value;

	// mix() runs under the same lock, so it takes none of its own.
	AudioServer::get_singleton()->lock();
	const bool can_move = active || !started;
	if (active) {
		_apply_order_move(track_move);
		if (nothing_heard && !AudioServer::get_singleton()->is_playback_paused(Ref<AudioStreamPlayback>(this))) {
			_run_silent_move();
			_publish_track();
		}
	} else if (!started) {
		early_moves.push_back(track_move);
	}
	AudioServer::get_singleton()->unlock();
	return can_move;
}

void AudioStreamPlaybackPlaylist::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_current_index"), &AudioStreamPlaybackPlaylist::get_current_index);
	ClassDB::bind_method(D_METHOD("get_current_stream"), &AudioStreamPlaybackPlaylist::get_current_stream);
	ClassDB::bind_method(D_METHOD("get_position_in_stream"), &AudioStreamPlaybackPlaylist::get_position_in_stream);
	ClassDB::bind_method(D_METHOD("get_position_in_playlist"), &AudioStreamPlaybackPlaylist::get_position_in_playlist);
}

void AudioStreamPlaybackPlaylist::_update_playback_instances() {
	stop();
	transitions_track_count = 0; // The table belongs to the tracks before.

	for (int i = 0; i < playlist->stream_count; i++) {
		if (playlist->audio_streams[i].is_valid()) {
			playback[i] = playlist->audio_streams[i]->instantiate_playback();
		} else {
			playback[i].unref();
		}
	}
}
