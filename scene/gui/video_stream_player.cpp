/**************************************************************************/
/*  video_stream_player.cpp                                               */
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

#include "video_stream_player.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "scene/audio/audio_fade.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/blit_material.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/video_command.h"
#include "scene/resources/video_stream_playlist.h"
#include "scene/resources/video_stream_transitions.h"
#include "servers/audio/audio_server.h"
#include "servers/display/accessibility_server.h"
#include "servers/rendering/rendering_server.h"
#include "servers/subtitle/subtitle.h"

// Largest side of a drawable texture that every renderer accepts.
static constexpr int TARGET_MAX_SIZE = 16383;
// Size of a target texture before any film is chosen.
static constexpr int TARGET_EMPTY_SIZE = 64;
// Seconds that a change waits for the first picture of a format that never reports one.
static constexpr double MAX_PICTURE_WAIT = 0.5;
// An ended film is silent after this time, also if the audio driver stands still.
static constexpr uint64_t MAX_SOUND_END_MSEC = 100;
// The next film of a playlist is opened so many seconds before it is needed.
static constexpr double NEXT_FILM_SECONDS = 0.5;

Mutex VideoStreamPlayer::target_mutex;
LocalVector<VideoStreamPlayer::VideoTargetWriter> VideoStreamPlayer::target_writers;
Ref<BlitMaterial> VideoStreamPlayer::target_material;
int VideoStreamPlayer::target_count = 0;

int VideoStreamPlayer::sp_get_channel_count() const {
	if (track->playback.is_null()) {
		return 0;
	}

	return track->playback->get_channels();
}

bool VideoStreamPlayer::mix(VideoTrack *p_track, AudioFrame *p_buffer, int p_frames) {
	AudioRBResampler &resampler = p_track->resampler;
	int &wait_resampler = p_track->wait_resampler;

	// Check the amount resampler can really handle.
	// If it cannot, wait "wait_resampler_phase_limit" times.
	// This mechanism contributes to smoother pause/unpause operation.
	if (p_frames <= resampler.get_num_of_ready_frames() ||
			wait_resampler_limit <= wait_resampler) {
		wait_resampler = 0;
		return resampler.mix(p_buffer, p_frames);
	}
	wait_resampler++;
	return false;
}

// Called from main thread (e.g. VideoStreamPlaybackTheora::update).
int VideoStreamPlayer::_audio_mix_callback(void *p_udata, const float *p_data, int p_frames) {
	ERR_FAIL_NULL_V(p_udata, 0);
	ERR_FAIL_NULL_V(p_data, 0);

	AudioRBResampler &resampler = static_cast<VideoTrack *>(p_udata)->resampler;

	int todo = MIN(resampler.get_writer_space(), p_frames);

	float *wb = resampler.get_write_buffer();
	int c = resampler.get_channel_count();

	for (int i = 0; i < todo * c; i++) {
		wb[i] = p_data[i];
	}
	// Short, nothing is decoded here. When the buffer runs empty, the audio thread reads the frames that are written now.
	AudioServer::get_singleton()->lock();
	resampler.write(todo);
	AudioServer::get_singleton()->unlock();

	return todo;
}

void VideoStreamPlayer::_mix_audios(void *p_self) {
	ERR_FAIL_NULL(p_self);
	static_cast<VideoStreamPlayer *>(p_self)->_mix_audio();
}

// Called from audio thread
void VideoStreamPlayer::_mix_audio() {
	const float volume_from = mixed_volume;
	mixed_volume = volume;
	for (VideoTrack *sounding_track : sounding_tracks) {
		_mix_audio_of(sounding_track, volume_from);
	}
}

// Called from audio thread
void VideoStreamPlayer::_mix_audio_of(VideoTrack *p_track, float p_volume_from) {
	// Not the playback itself: the main thread changes it without a lock.
	if (!p_track->mixing.is_set()) {
		return;
	}

	AudioFrame *buffer = mix_buffer.ptrw();
	int buffer_size = mix_buffer.size();

	// Resample
	if (!mix(p_track, buffer, buffer_size)) {
		return;
	}

	// The gain of a change moves once per frame. A ramp over the block keeps it free of clicks.
	const float gain_from = p_track->mixed_gain;
	const float gain_to = p_track->gain;
	p_track->mixed_gain = gain_to;
	if (gain_from != 1.0f || gain_to != 1.0f) {
		for (int j = 0; j < buffer_size; j++) {
			buffer[j] *= Math::lerp(gain_from, gain_to, float(j + 1) / buffer_size);
		}
	}

	AudioFrame vol = AudioFrame(volume, volume);
	if (p_volume_from != volume) { // A volume move, which steps once per frame too.
		for (int j = 0; j < buffer_size; j++) {
			buffer[j] *= Math::lerp(p_volume_from, volume, float(j + 1) / buffer_size);
		}
		vol = AudioFrame(1.0f, 1.0f);
	}

	int cc = AudioServer::get_singleton()->get_channel_count();

	if (cc == 1) {
		AudioFrame *target = AudioServer::get_singleton()->thread_get_channel_mix_buffer(bus_index, 0);
		ERR_FAIL_NULL(target);

		for (int j = 0; j < buffer_size; j++) {
			target[j] += buffer[j] * vol;
		}

	} else {
		AudioFrame *targets[4];

		for (int k = 0; k < cc; k++) {
			targets[k] = AudioServer::get_singleton()->thread_get_channel_mix_buffer(bus_index, k);
			ERR_FAIL_NULL(targets[k]);
		}

		for (int j = 0; j < buffer_size; j++) {
			AudioFrame frame = buffer[j] * vol;
			for (int k = 0; k < cc; k++) {
				targets[k][j] += frame;
			}
		}
	}
}

// Tells the audio thread whether there is sound to mix. To be called after each change of the playback.
void VideoStreamPlayer::_update_mixing(VideoTrack *p_track) {
	const Ref<VideoStreamPlayback> &playback = p_track->playback;
	p_track->mixing.set_to(playback.is_valid() && playback->is_playing() && !playback->is_paused());
}

void VideoStreamPlayer::_flush_sound(VideoTrack *p_track) {
	AudioServer::get_singleton()->lock();
	p_track->resampler.flush();
	AudioServer::get_singleton()->unlock();
}

// Gets the buffer ready for the sound of the playback.
void VideoStreamPlayer::_set_up_sound(VideoTrack *p_track) {
	const int channels = p_track->playback.is_valid() ? p_track->playback->get_channels() : 0;

	AudioServer::get_singleton()->lock();
	mix_buffer.resize(AudioServer::get_singleton()->thread_get_mix_buffer_size());
	if (channels > 0) {
		p_track->resampler.setup(channels, p_track->playback->get_mix_rate(), AudioServer::get_singleton()->get_mix_rate(), buffering_ms, 0);
	} else {
		p_track->resampler.clear();
	}
	AudioServer::get_singleton()->unlock();

	if (channels > 0) {
		p_track->playback->set_mix_callback(_audio_mix_callback, p_track);
	}
}

void VideoStreamPlayer::_notification(int p_notification) {
	switch (p_notification) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());

			AccessibilityServer::get_singleton()->update_set_role(ae, AccessibilityServerEnums::AccessibilityRole::ROLE_VIDEO);
		} break;

		case NOTIFICATION_ENTER_TREE: {
			AudioServer::get_singleton()->add_mix_callback(_mix_audios, this);

			if (track->get_source().is_valid() && autoplay && !Engine::get_singleton()->is_editor_hint()) {
				play();
			}
		} break;

		case NOTIFICATION_PREDELETE: {
			being_freed = true; // Before the player leaves the tree.
			_drop_change(); // Else stop() starts the film that waits.
		} break;

		case NOTIFICATION_EXIT_TREE: {
			stop();
			_drop_change(); // A listener of `playing_changed` may have started another one.
			_end_list();
			_free_ending_tracks(true);
			_end_volume_move();
			// After this lock, the audio thread does not use the player any more, so it can be freed.
			AudioServer::get_singleton()->lock();
			AudioServer::get_singleton()->remove_mix_callback(_mix_audios, this);
			AudioServer::get_singleton()->unlock();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			if (volume_move.active) {
				_advance_volume_move(get_process_delta_time());
			}
			if (!film_processing) {
				return;
			}

			const int new_bus_index = MAX(AudioServer::get_singleton()->get_bus_index(bus), 0);
			if (bus_index != new_bus_index) {
				AudioServer::get_singleton()->lock();
				bus_index = new_bus_index;
				AudioServer::get_singleton()->unlock();
			}

			const ObjectID player_id = get_instance_id();
			_free_ending_tracks(false);
			if (paused || !is_playing()) {
				return;
			}

			const double playback_speed = Engine::get_singleton()->get_effective_time_scale() * speed_scale;
			for (VideoTrack *sounding_track : sounding_tracks) {
				if (sounding_track->resampler.get_playback_speed() != playback_speed) {
					AudioServer::get_singleton()->lock();
					sounding_track->resampler.set_playback_speed(playback_speed);
					AudioServer::get_singleton()->unlock();
				}
			}

			const double step = get_process_delta_time() * speed_scale;
			if (change != nullptr) {
				_process_change(step);
				if (_is_freed(player_id)) {
					return;
				}
				_show_change();
				return;
			}

			if (run == nullptr || track->playback->is_playing()) { // A film of a list can be over at its first picture.
				const uint32_t id = change_id;
				_update_film(track, step); // The playback does not play any more in the last video frame.
				if (id != change_id) {
					return; // A script of its format changed the player.
				}
				_update_mixing(track);
				_write_unreported_picture();
			}

			if (change == nullptr && run != nullptr) {
				_process_list();
				return;
			}
			if (change == nullptr && !is_playing()) {
				_flush_sound(track);
				if (loop) {
					_play(false); // Not a new start: another player with the same target stays visible.
					return;
				}
				_update_playing_state();
				if (_is_freed(player_id)) {
					return;
				}
				emit_signal(SceneStringName(finished));
			}
		} break;

		case NOTIFICATION_DRAW: {
			const Ref<Texture2D> picture = get_shown_picture();
			if (picture.is_null() || !_is_drawing_itself()) {
				return;
			}
			if (picture->get_width() == 0) {
				return;
			}

			Size2 s = expand ? get_size() : texture_size;
			draw_texture_rect(picture, Rect2(Point2(), s), false);
		} break;

		case NOTIFICATION_SUSPENDED:
		case NOTIFICATION_PAUSED: {
			if (is_playing() && !is_paused()) {
				paused_from_tree = true;
				_set_films_paused(true);
				_set_film_processing(false);
			}
		} break;

		case NOTIFICATION_UNSUSPENDED: {
			if (get_tree()->is_paused()) {
				break;
			}
			[[fallthrough]];
		}

		case NOTIFICATION_UNPAUSED: {
			if (paused_from_tree) {
				paused_from_tree = false;
				if (is_playing() || track->playback.is_valid()) {
					_set_films_paused(false);
					_set_film_processing(true);
				}
			}
		} break;
	}
}

void VideoStreamPlayer::texture_changed(const Ref<Texture2D> &p_texture) {
	const Size2 new_texture_size = p_texture.is_valid() ? p_texture->get_size() : Size2();
	const bool size_changed = new_texture_size != texture_size;

	texture_size = new_texture_size;
	if (size_changed) {
		_update_target_error();
	}
	if (get_shown_picture() == texture) {
		_write_new_picture(); // The picture of a change is written once per frame, when it is mixed.
	}

	if (!size_changed) {
		return;
	}

	queue_redraw();

	if (!expand) {
		update_minimum_size();
	}
}

Size2 VideoStreamPlayer::get_minimum_size() const {
	if (!expand && texture.is_valid() && _is_drawing_itself()) {
		return texture_size;
	} else {
		return Size2();
	}
}

void VideoStreamPlayer::set_expand(bool p_expand) {
	if (expand == p_expand) {
		return;
	}

	expand = p_expand;
	queue_redraw();
	update_minimum_size();
}

bool VideoStreamPlayer::has_expand() const {
	return expand;
}

void VideoStreamPlayer::set_loop(bool p_loop) {
	loop = p_loop;
	update_configuration_warnings();
}

bool VideoStreamPlayer::has_loop() const {
	return loop;
}

void VideoStreamPlayer::_remove_texture() {
	if (texture.is_valid()) {
		texture->disconnect_changed(callable_mp(this, &VideoStreamPlayer::texture_changed));
		texture.unref();
	}
}

void VideoStreamPlayer::_disconnect_film() {
	_remove_texture();
	if (track->stream.is_valid() && track->playlist.is_null()) {
		track->stream->disconnect_changed(callable_mp(this, &VideoStreamPlayer::set_stream));
	}
}

// Shows the pictures of the current track from now on.
void VideoStreamPlayer::_connect_film() {
	// Make sure to handle stream changes seamlessly, e.g. when done via
	// translation remapping. Not in a playlist: this would replace the list by its film.
	if (track->stream.is_valid() && track->playlist.is_null()) {
		track->stream->connect_changed(callable_mp(this, &VideoStreamPlayer::set_stream).bind(track->stream));
	}
	if (track->playback.is_valid()) {
		texture = track->playback->get_texture();
		if (texture.is_valid()) {
			texture_size = texture->get_size();
			texture->connect_changed(callable_mp(this, &VideoStreamPlayer::texture_changed).bind(texture));
		}
	}

	_mix_pictures();
	_update_target_error();
	_refresh_target();

	queue_redraw();

	if (!expand) {
		update_minimum_size();
	}
}

void VideoStreamPlayer::set_stream(const Ref<VideoStream> &p_stream) {
	const Ref<VideoStream> new_stream = p_stream; // A change that ends may hold the last reference.
	const bool stream_changed = track->get_source() != new_stream;
	const ObjectID player_id = get_instance_id();

	// Before the old film stops, because its empty picture must not reach the target texture.
	_remove_texture();
	_drop_change();
	stop();
	if (_is_freed(player_id)) {
		return;
	}
	_drop_change(); // A listener of `playing_changed` may have set another film.
	_end_list();
	_disconnect_film();
	change_id++;

	AudioServer::get_singleton()->lock();
	track->mixing.clear(); // Until the resampler is ready for the new film.
	track->mixed_gain = 1.0f;
	track->playlist = new_stream;
	track->stream = track->playlist.is_valid() ? Ref<VideoStream>() : new_stream; // The films of a list are opened by play().
	track->playback.unref();
	if (track->stream.is_valid()) {
		track->stream->set_audio_track(audio_track);
		const Ref<VideoStreamPlayback> new_playback = new_stream->instantiate_playback();
		if (_is_freed(player_id)) { // By a script of its format.
			AudioServer::get_singleton()->unlock();
			return;
		}
		track->playback = new_playback;
	}
	AudioServer::get_singleton()->unlock();

	if (track->playback.is_valid()) {
		track->playback->set_paused(paused);
	}
	_set_up_sound(track);
	_update_mixing(track);

	_connect_film();
	update_configuration_warnings();
	if (stream_changed) {
		emit_signal(SNAME("stream_changed"), new_stream);
	}
}

bool VideoStreamPlayer::set_cached_video_stream(const String &p_path) {
	const Ref<VideoStream> cached = ResourceLoader::get_loaded_ref(p_path);
	if (cached.is_null()) {
		return false;
	}
	set_stream(cached);
	return true; // No member from here on: a handler of `stream_changed` may have freed the player.
}

Ref<VideoStream> VideoStreamPlayer::get_stream() const {
	return track->get_source();
}

void VideoStreamPlayer::set_subtitle_path(const String &p_subtitle_path) {
	subtitle_path = p_subtitle_path;
}

String VideoStreamPlayer::get_subtitle_path() const {
	return subtitle_path;
}

void VideoStreamPlayer::_update_playing_state() {
	// Playing and not paused; emitted on changes only.
	const bool now = is_playing() && !paused;
	if (now != playing_state && !being_freed) {
		playing_state = now;
		emit_signal(SNAME("playing_changed"), now);
	}
}

void VideoStreamPlayer::play() {
	const ObjectID player_id = get_instance_id();
	const bool change_ended = _end_change();
	if (_is_freed(player_id) || change != nullptr) {
		return; // The film a listener asked for comes later than this call.
	}
	if (track->playlist.is_null()) {
		_play(true);
	} else if (run == nullptr) {
		_start_list();
	}
	if (change_ended && !_is_freed(player_id)) {
		emit_signal(SNAME("transition_finished"));
	}
}

void VideoStreamPlayer::_play(bool p_new_start) {
	ERR_FAIL_COND(!is_inside_tree());
	if (track->playback.is_null()) {
		return;
	}
	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	const ObjectID player_id = get_instance_id();
	const Ref<VideoStreamPlayback> playback = track->playback;
	playback->play();
	if (_is_freed(player_id)) { // By a script of its format.
		return;
	}
	_update_mixing(track);
	_set_film_processing(true);
	track->first_frame = true;

	if (p_new_start) {
		_claim_target();
	}

	if (!can_process()) {
		_notification(NOTIFICATION_PAUSED);
	}
	_update_playing_state();
}

void VideoStreamPlayer::stop() {
	if (!is_inside_tree()) {
		return;
	}
	change_id++; // Also for a list that is just about to start.
	if (change != nullptr && !change->is_started && !change->backwards && change->next_film.playlist.is_valid()) {
		// The next film of a list does not start only to be stopped.
		const Ref<VideoStream> next_source = change->next_film.get_source();
		_drop_change();
		if (next_source != track->get_source()) {
			set_stream(next_source);
			return;
		}
	}
	const ObjectID player_id = get_instance_id();
	_end_change();
	if (_is_freed(player_id)) {
		return;
	}
	_drop_change(); // Of a listener. This call ends every film.
	_end_list();
	_free_ending_tracks(true);
	if (track->playback.is_null()) {
		_update_playing_state();
		return;
	}

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, false);
	track->playback->stop();
	_update_mixing(track);
	_flush_sound(track);
	_set_film_processing(false);
	_write_unreported_picture();
	_update_playing_state();
}

void VideoStreamPlayer::set_transitions(const Ref<VideoStreamTransitions> &p_transitions) {
	transitions = p_transitions;
}

Ref<VideoStreamTransitions> VideoStreamPlayer::get_transitions() const {
	return transitions;
}

bool VideoStreamPlayer::is_transitioning() const {
	return change != nullptr;
}

// A rule of the player, a rule of the project, the general one of the player, the general one of the project.
// A rule can also name the playlist of a film. If two are equally close, the one with the film counts.
Ref<VideoStreamTransition> VideoStreamPlayer::_find_transition(const VideoFilm &p_from, const VideoFilm &p_to) const {
	const Ref<VideoStreamTransitions> project_list = VideoStreamTransitions::get_project_list();
	for (const Ref<VideoStreamTransitions> &list : { transitions, project_list }) {
		if (list.is_null()) {
			continue;
		}
		Ref<VideoStreamTransitionRule> closest;
		int closest_closeness = 0;
		for (const Ref<VideoStream> &from : { p_from.stream, Ref<VideoStream>(p_from.playlist) }) {
			for (const Ref<VideoStream> &to : { p_to.stream, Ref<VideoStream>(p_to.playlist) }) {
				int closeness = 0;
				const Ref<VideoStreamTransitionRule> rule = list->find_closest_rule(from, to, closeness);
				if (closeness > closest_closeness) {
					closest = rule;
					closest_closeness = closeness;
				}
			}
		}
		if (closest.is_valid()) {
			return closest->get_transition();
		}
	}
	for (const Ref<VideoStreamTransitions> &list : { transitions, project_list }) {
		if (list.is_valid() && list->get_default_transition().is_valid()) {
			return list->get_default_transition();
		}
	}
	return Ref<VideoStreamTransition>();
}

void VideoStreamPlayer::_picture_arrived() {
	picture_arrived = true;
}

// Goes on with a film that is not shown yet, and finds out whether it has its first picture.
void VideoStreamPlayer::_prepare_film(VideoTrack *p_track, double p_step) {
	const Ref<VideoStreamPlayback> playback = p_track->playback;
	const Ref<Texture2D> image_texture = Ref<ImageTexture>(playback->get_texture());
	const Callable arrived = callable_mp(this, &VideoStreamPlayer::_picture_arrived);
	const ObjectID player_id = get_instance_id();

	picture_arrived = image_texture.is_null(); // Only an ImageTexture reports its pictures.
	if (image_texture.is_valid()) {
		image_texture->connect_changed(arrived);
	}
	playback->update(p_step);
	if (_is_freed(player_id)) {
		return; // The connection is gone with the player.
	}
	if (image_texture.is_valid()) {
		image_texture->disconnect_changed(arrived);
	}

	p_track->wait_time += p_step;
	// A format that reports nothing does not keep the old film forever.
	p_track->has_picture = picture_arrived || playback->get_playback_position() > 0.0 || !playback->is_playing() || p_track->wait_time > MAX_PICTURE_WAIT;
}

// Opens a film and decodes its first picture. Returns null and gives an error if that fails.
VideoStreamPlayer::VideoTrack *VideoStreamPlayer::_open_film(const VideoFilm &p_film, bool p_is_quiet) {
	VideoTrack *new_track = memnew(VideoTrack);
	const VideoFilm film = p_film; // A script of a format may free the original.
	*static_cast<VideoFilm *>(new_track) = film;
	const ObjectID player_id = get_instance_id(); // A script of a format may even free the player.
	// Null: an empty entry of a playlist. A missing file is reported below, once.
	if (new_track->stream.is_valid() && !new_track->stream->is_file_missing()) {
		new_track->stream->set_audio_track(audio_track);
		new_track->playback = new_track->stream->instantiate_playback();
		if (_is_freed(player_id)) {
			_drop_opened_track(new_track);
			return nullptr;
		}
	}

	bool is_open = false;
	if (new_track->playback.is_valid()) {
		_set_up_sound(new_track);
		new_track->playback->set_paused(false);
		new_track->playback->play();
		if (!_is_freed(player_id)) {
			_prepare_film(new_track, 0.0);
		}
		if (_is_freed(player_id)) {
			_drop_opened_track(new_track);
			return nullptr;
		}
		const Ref<Texture2D> new_texture = new_track->playback->get_texture();
		is_open = new_texture.is_valid() && new_texture->get_width() > 0 && new_texture->get_height() > 0;
	}
	if (!is_open) {
		_close_track(new_track);
		if (p_is_quiet) {
			return nullptr;
		}
		const bool in_list = film.playlist.is_valid();
		String film_name = VideoStreamTransitions::get_film_path(film.stream);
		if (film_name.is_empty()) {
			film_name = in_list ? vformat("at index %d", film.index) : film.stream->to_string();
		}
		ERR_FAIL_V_MSG(nullptr, vformat(in_list ? "The film %s cannot be opened. The playlist goes on with the next one." : "The film %s cannot be opened. The old film goes on.", film_name));
	}
	return new_track;
}

// Opens the film that waits. Returns false if a script of its format changed the player.
bool VideoStreamPlayer::_open_next_film() {
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	VideoTrack *new_track = _open_film(change->next_film);
	if (_is_freed(player_id)) {
		return false;
	}
	if (id == change_id) {
		change->next_track = new_track;
		return true;
	}
	_close_track(new_track);
	return false;
}

// Ends the playback. What is left in the buffer can still be heard.
void VideoStreamPlayer::_close_playback(VideoTrack *p_track) {
	if (p_track->playback.is_valid()) {
		// Without another reference it is freed here. A stop() before would make WebM open the file again for nothing.
		if (p_track->playback->get_reference_count() > 1) {
			p_track->playback->stop();
		}
		p_track->playback->set_mix_callback(nullptr, nullptr);
		p_track->playback.unref();
	}
}

// Null is allowed: a film that could not be opened.
// For a film that never was in the player, because the player was freed while it was opened.
void VideoStreamPlayer::_drop_opened_track(VideoTrack *p_track) {
	_close_playback(p_track);
	memdelete(p_track);
}

void VideoStreamPlayer::_close_track(VideoTrack *p_track) {
	if (p_track == nullptr) {
		return;
	}
	AudioServer::get_singleton()->lock();
	sounding_tracks.erase(p_track);
	AudioServer::get_singleton()->unlock();
	_close_playback(p_track);
	memdelete(p_track);
}

// Closes a film and lets its sound fade out within one block of the mix, so it does not click.
void VideoStreamPlayer::_end_track(VideoTrack *p_track) {
	AudioServer::get_singleton()->lock();
	const bool is_heard = p_track->mixing.is_set() && p_track->mixed_gain > 0.0f && sounding_tracks.has(p_track);
	p_track->gain = 0.0f;
	AudioServer::get_singleton()->unlock();
	if (!is_heard) {
		_close_track(p_track);
		return;
	}
	_close_playback(p_track);
	p_track->end_msec = OS::get_singleton()->get_ticks_msec() + MAX_SOUND_END_MSEC;
}

// Frees the tracks of _end_track() that are silent now, or all of them.
void VideoStreamPlayer::_free_ending_tracks(bool p_all) {
	if (sounding_tracks.size() == 1) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	AudioServer::get_singleton()->lock();
	for (uint32_t i = 0; i < sounding_tracks.size();) {
		VideoTrack *ending_track = sounding_tracks[i];
		if (ending_track->end_msec != 0 && (p_all || ending_track->mixed_gain == 0.0f || now >= ending_track->end_msec)) {
			sounding_tracks.remove_at(i);
			memdelete(ending_track);
		} else {
			i++;
		}
	}
	AudioServer::get_singleton()->unlock();
}

void VideoStreamPlayer::_update_film(VideoTrack *p_track, double p_step) {
	const Ref<VideoStreamPlayback> playback = p_track->playback; // A script of a format may change the player.
	const bool is_first_frame = p_track->first_frame;
	p_track->first_frame = false;
	playback->update(is_first_frame ? 0.0 : p_step);
}

void VideoStreamPlayer::_set_films_paused(bool p_paused) {
	for (VideoTrack *film : { track, change != nullptr ? change->old_track : nullptr }) {
		if (film == nullptr || film->playback.is_null() || (film == track && change != nullptr && change->is_frozen)) {
			continue;
		}
		film->playback->set_paused(p_paused);
		_update_mixing(film);
	}
}

// Returns false if nothing changes, because the film cannot be opened.
bool VideoStreamPlayer::_transition_to(const Ref<VideoStream> &p_stream, const Ref<VideoStreamTransition> &p_transition) {
	ERR_FAIL_COND_V_MSG(p_stream.is_null(), false, "Cannot change to a null stream; use stop() to end the video.");
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), false, "Cannot change the video outside the scene tree.");

	const Ref<VideoStream> new_stream = p_stream; // The end of a film may free the last reference.
	const bool is_cut = p_transition.is_valid() && p_transition->get_mode() == VideoStreamTransition::MODE_CUT;
	if (change != nullptr) {
		if (_turn_change(new_stream, is_cut)) {
			return true;
		}
	} else if (track->get_source() == new_stream && is_playing()) {
		return true; // The same film goes on.
	}

	const bool nothing_plays = change != nullptr ? change->from_nothing && !change->is_started : !is_playing();

	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	VideoTrack *new_track = nullptr;
	const Ref<VideoStreamPlaylist> new_list = new_stream;
	if (new_list.is_valid()) {
		ERR_FAIL_COND_V_MSG(new_list->get_films().is_empty(), false, "The playlist is empty. The old film goes on.");
		VideoListRun new_run;
		new_run.start(new_list);
		new_track = _open_list_film(new_run, 1);
	} else {
		VideoFilm new_film;
		new_film.stream = new_stream;
		new_track = _open_film(new_film);
	}
	if (_is_freed(player_id)) {
		return false;
	}
	if (new_track == nullptr || id != change_id || !is_inside_tree()) { // The film is broken, or a script of its format changed the player.
		_close_track(new_track);
		return false;
	}
	const VideoFilm old_film = nothing_plays ? VideoFilm() : *track;
	_start_change(new_track, p_transition.is_valid() ? p_transition : _find_transition(old_film, *new_track), nothing_plays);
	return true;
}

void VideoStreamPlayer::transition_to(const Ref<VideoStream> &p_stream, const Ref<VideoStreamTransition> &p_transition) {
	_transition_to(p_stream, p_transition);
}

// Without a transition it is a crossfade of one second.
void VideoStreamPlayer::_start_change(VideoTrack *p_new_track, const Ref<VideoStreamTransition> &p_transition, bool p_nothing_plays) {
	_drop_plan();
	VideoChange *new_change = memnew(VideoChange);
	if (p_transition.is_valid()) {
		// Copied, so an edit of the file counts from the next change on.
		new_change->mode = p_transition->get_mode();
		new_change->fade_out_duration = p_transition->get_fade_out_duration();
		new_change->fade_in_duration = new_change->mode == VideoStreamTransition::MODE_FADE_OUT_IN ? p_transition->get_fade_in_duration() : p_transition->get_duration();
		if (new_change->mode == VideoStreamTransition::MODE_SHADER && !p_transition->is_material_usable()) {
			new_change->mode = VideoStreamTransition::MODE_CROSSFADE;
			ERR_PRINT("The material of the transition is missing or has no texture_blit shader. A crossfade is used.");
		}
	}
	if (!p_nothing_plays && p_new_track->playlist.is_valid() && p_new_track->playlist == track->playlist) {
		// Between two films of a list, the change ends with the old film.
		const double length = track->playback->get_length();
		const double longest = _get_longest_change(p_new_track);
		const double rest = length > 0.0 ? MAX(length - track->playback->get_playback_position(), 0.0) : longest;
		float &until_end = new_change->mode == VideoStreamTransition::MODE_FADE_OUT_IN ? new_change->fade_out_duration : new_change->fade_in_duration;
		new_change->fade_in_duration = MIN(double(new_change->fade_in_duration), longest);
		until_end = MIN(double(until_end), MIN(longest, rest));
	}
	new_change->mixer.setup(new_change->mode, p_transition.is_valid() ? p_transition->get_color() : Color(), p_transition.is_valid() ? p_transition->get_material() : Ref<ShaderMaterial>());
	new_change->from_nothing = p_nothing_plays;
	new_change->old_texture = texture;
	if (get_shown_picture() != texture) {
		new_change->old_picture = get_shown_picture(); // The change before does not write into it any more.
	}
	// A third film: the picture of this moment stands still, and both films end.
	new_change->is_frozen = change != nullptr && change->is_mixed();

	_free_change(change);
	change = new_change;
	change_id++;
	_copy_old_picture();
	queue_redraw();
	if (change->is_frozen) {
		track->playback->set_paused(true); // Closed when the new film starts, until then its picture stays.
	}

	change->next_film = *p_new_track;
	if (change->mode == VideoStreamTransition::MODE_FADE_OUT_IN && !p_nothing_plays) {
		_close_track(p_new_track); // It can be opened. That happens again behind the color, so two films never play at once.
	} else {
		change->next_track = p_new_track;
		if (change->mode == VideoStreamTransition::MODE_FADE_OUT_IN) {
			change->progress = 0.5f;
		}
	}
	_update_gains();

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	_set_film_processing(!paused);
	if (!can_process()) {
		_notification(NOTIFICATION_PAUSED);
	} else if (!paused && change->next_track != nullptr && change->next_track->has_picture) {
		const ObjectID player_id = get_instance_id();
		_start_next_film();
		if (_is_freed(player_id)) {
			return;
		}
	}
	_update_playing_state();
}

// Handles a call during a change that asks for one of its two films. Returns false for any other film.
bool VideoStreamPlayer::_turn_change(const Ref<VideoStream> &p_stream, bool p_cut) {
	const bool has_target = change->is_started || change->backwards; // The current film stays.
	if (p_stream == (has_target ? track->get_source() : change->next_film.get_source())) {
		return true; // It is on its way already.
	}

	if (change->is_started) {
		VideoTrack *old_track = change->old_track;
		if (old_track == nullptr || old_track->get_source() != p_stream || old_track->playback.is_null() || !old_track->playback->is_playing()) {
			return false;
		}
		// Back to the old film: both change places, and the progress runs the other way.
		const Ref<VideoStream> new_source = track->get_source();
		_disconnect_film();
		SWAP(track, change->old_track);
		change->backwards = !change->backwards;
		change_id++;
		if (p_cut) {
			change->mode = VideoStreamTransition::MODE_CUT;
			change->backwards = false;
			change->progress = 1.0f;
			_end_track(change->old_track);
			change->old_track = nullptr;
		}
		_update_gains();
		_connect_film();
		_film_started(new_source);
		return true;
	}

	if (change->backwards) {
		if (change->next_film.get_source() != p_stream || p_cut) {
			return false;
		}
		change->backwards = false; // The color comes back.
		return true;
	}

	if (track->get_source() != p_stream || change->is_frozen || track->playback.is_null() || !track->playback->is_playing()) {
		return false;
	}
	// The new film has not started: the old one just stays.
	_close_track(change->next_track);
	change->next_track = nullptr;
	change_id++;
	change->backwards = true;
	if (p_cut || change->mode != VideoStreamTransition::MODE_FADE_OUT_IN) {
		change->progress = 0.0f;
		change->next_film = VideoFilm();
	}
	_update_gains();
	return true;
}

// Puts an open film in the place of the current one, which is returned: it is not closed yet.
VideoStreamPlayer::VideoTrack *VideoStreamPlayer::_switch_film(VideoTrack *p_new_track) {
	VideoTrack *old_track = track;
	_disconnect_film();
	track = p_new_track;
	change_id++;
	if (change != nullptr) {
		_update_gains();
	}
	AudioServer::get_singleton()->lock();
	track->mixed_gain = track->gain;
	sounding_tracks.push_back(track);
	AudioServer::get_singleton()->unlock();
	track->playback->set_paused(paused || paused_from_tree);
	_update_mixing(track);

	_connect_film();
	return old_track;
}

// Tells the scripts about the current film. `p_old_source` is the stream before.
void VideoStreamPlayer::_film_started(const Ref<VideoStream> &p_old_source) {
	const Ref<VideoStream> source = track->get_source();
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	if (run != nullptr && run->get_playlist() != track->playlist) {
		memdelete(run);
		run = nullptr;
	}
	if (run == nullptr && track->playlist.is_valid()) {
		run = memnew(VideoListRun);
		run->start(track->playlist, get_current_track_index());
	}
	if (source != p_old_source) {
		update_configuration_warnings();
		emit_signal(SNAME("stream_changed"), source);
		if (_is_freed(player_id)) {
			return;
		}
	}
	if (id == change_id && track->playlist.is_valid()) {
		emit_signal(SNAME("track_changed"), get_current_track_index(), track->stream);
	}
}

// The new film becomes the current one. Its first picture is there. Returns false if a listener freed or changed the player.
bool VideoStreamPlayer::_start_next_film() {
	const Ref<VideoStream> old_source = track->get_source();
	const bool keeps_old_film = !change->from_nothing && !change->is_frozen && (change->mode == VideoStreamTransition::MODE_CROSSFADE || change->mode == VideoStreamTransition::MODE_SHADER);

	VideoTrack *new_track = change->next_track;
	change->next_track = nullptr;
	change->next_film = VideoFilm();
	change->is_started = true;
	change->is_frozen = false;
	if (change->mode == VideoStreamTransition::MODE_CUT) {
		change->progress = 1.0f;
	}
	if (keeps_old_film) {
		change->old_track = track;
	}

	VideoTrack *old_track = _switch_film(new_track);
	// A film of one single picture can be over already when it is opened.
	if (!track->playback->is_playing() && !(loop && track->playlist.is_null())) {
		_flush_sound(track); // Else a later play() starts with the rest of it.
		track->end_position = track->playback->get_length(); // The playback itself is back at 0.
	}
	if (change->from_nothing) {
		_claim_target();
	}
	if (!keeps_old_film) {
		_end_track(old_track); // After the switch: its empty picture is not shown.
	}
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	_film_started(old_source);
	return !_is_freed(player_id) && id == change_id;
}

static float _get_fade_gain(float p_from, float p_to, float p_progress) {
	AudioFade fade;
	fade.start(p_from, p_to, 1.0, AudioFade::CURVE_EQUAL_POWER);
	fade.elapsed = p_progress;
	return fade.get_value();
}

// One film gets quiet as the other one gets loud. Both follow the progress, so a change can turn around.
void VideoStreamPlayer::_update_gains() {
	float gain = 1.0f;
	float old_gain = 0.0f;
	if (change->is_frozen) {
		gain = 0.0f;
	} else if (change->mode == VideoStreamTransition::MODE_FADE_OUT_IN) {
		gain = change->is_started ? _get_fade_gain(0.0f, 1.0f, change->progress * 2.0f - 1.0f) : _get_fade_gain(1.0f, 0.0f, change->progress * 2.0f);
	} else if (change->is_started && change->mode != VideoStreamTransition::MODE_CUT) {
		gain = _get_fade_gain(0.0f, 1.0f, change->progress);
		old_gain = _get_fade_gain(1.0f, 0.0f, change->progress);
		if (change->backwards) {
			SWAP(gain, old_gain);
		}
	}

	AudioServer::get_singleton()->lock();
	track->gain = gain;
	if (change->old_track != nullptr) {
		change->old_track->gain = old_gain;
	}
	AudioServer::get_singleton()->unlock();
}

void VideoStreamPlayer::_process_change(double p_step) {
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id; // A script of a format may change the player in each update.

	if (change->old_track != nullptr && change->old_track->playback->is_playing()) {
		_update_film(change->old_track, p_step);
		if (id != change_id) {
			return;
		}
		_update_mixing(change->old_track);
	}
	if (!change->is_frozen && track->playback.is_valid() && track->playback->is_playing()) {
		const double previous_position = track->playback->get_playback_position();
		_update_film(track, p_step);
		if (id != change_id) {
			return;
		}
		_update_mixing(track);
		_write_unreported_picture();
		if (!track->playback->is_playing()) {
			_flush_sound(track); // Else a later play() starts with the rest of it.
			// The film that goes away keeps its last picture. The other one may start again.
			if (loop && track->playlist.is_null() && (change->is_started || change->backwards)) {
				_play(false);
				if (_is_freed(player_id) || id != change_id) {
					return;
				}
			} else {
				track->end_position = previous_position; // The playback itself goes back to 0.
			}
		}
	}

	_copy_old_picture();

	if (change->next_track == nullptr) {
		const bool is_through_color = change->mode == VideoStreamTransition::MODE_FADE_OUT_IN;
		const bool is_first_half = is_through_color && !change->is_started;
		const float goal = change->backwards ? 0.0f : (is_first_half ? 0.5f : 1.0f);
		const double duration = (is_through_color ? 2.0 : 1.0) * (is_first_half ? change->fade_out_duration : change->fade_in_duration);
		if (duration > 0.0) {
			change->progress = Math::move_toward(change->progress, goal, float(p_step / duration));
		}
		if (duration <= 0.0 || Math::is_equal_approx(change->progress, goal)) {
			change->progress = goal;
		}
		_update_gains();
		if (change->progress != goal) {
			return;
		}
		if (!is_first_half || change->backwards) {
			_finish_change();
			return;
		}

		// Only the color is visible.
		if (!_open_next_film()) {
			return;
		}
		if (change->next_track == nullptr) {
			change->backwards = true; // The old film comes out of the color again.
			_unfreeze_film();
			return;
		}
	} else if (!change->next_track->has_picture) {
		_prepare_film(change->next_track, p_step);
		if (_is_freed(player_id) || id != change_id) {
			return;
		}
	}
	if (change->next_track->has_picture) {
		_start_next_film();
	}
}

// To be called after each picture of the old film, also while the new one is not there yet.
void VideoStreamPlayer::_copy_old_picture() {
	if (change->is_frozen || change->old_texture.is_null()) {
		return;
	}
	// A film that ended before the change is still visible. Only these two modes start from its picture.
	if (change->from_nothing && change->mode != VideoStreamTransition::MODE_CROSSFADE && change->mode != VideoStreamTransition::MODE_SHADER) {
		return;
	}
	const VideoTrack *old_film = change->is_started && !change->backwards ? change->old_track : track;
	const Size2i size = change->old_texture->get_size();
	if (old_film == nullptr || size.width <= 0 || size.height <= 0) {
		return;
	}
	if (change->old_picture.is_null() || (old_film->playback.is_valid() && old_film->playback->is_playing())) {
		VideoTransitionMixer::copy(change->old_texture, size, change->old_picture);
	}
}

void VideoStreamPlayer::_mix_pictures() {
	if (change == nullptr || !_has_picture()) {
		return;
	}
	if (change->is_started && !change->backwards) {
		change->new_texture = texture;
	}
	if (change->has_mixed_picture()) {
		change->mixer.mix(change->old_picture, change->new_texture, change->progress, texture_size, change->mixed_picture);
	}
}

// Shows the pictures of a running change, once per frame.
void VideoStreamPlayer::_show_change() {
	_mix_pictures();
	if (get_shown_picture() != texture) {
		queue_redraw();
		_write_new_picture();
	}
}

Ref<Texture2D> VideoStreamPlayer::get_shown_picture() const {
	Ref<Texture2D> picture;
	if (change != nullptr) {
		if (change->has_mixed_picture()) {
			picture = change->mixed_picture;
		} else if (!change->is_started && !change->from_nothing) {
			picture = change->old_picture;
		}
	}
	return picture.is_valid() ? picture : texture;
}

void VideoStreamPlayer::_unfreeze_film() {
	if (change->is_frozen) {
		change->is_frozen = false;
		track->playback->set_paused(paused || paused_from_tree);
		_update_mixing(track);
	}
}

// Closes the films that only the change has.
void VideoStreamPlayer::_free_change(VideoChange *p_change) {
	if (p_change == nullptr) {
		return;
	}
	if (p_change->old_track != nullptr) {
		_end_track(p_change->old_track);
	}
	_close_track(p_change->next_track);
	memdelete(p_change);
}

// Ends a change without a signal. The current film stays.
void VideoStreamPlayer::_drop_change() {
	if (change == nullptr) {
		return;
	}
	_unfreeze_film();
	VideoChange *ended_change = change;
	change = nullptr;
	change_id++;
	track->end_position = -1.0;
	AudioServer::get_singleton()->lock();
	track->gain = 1.0f;
	AudioServer::get_singleton()->unlock();
	_free_change(ended_change);
	queue_redraw();
	_write_new_picture();
}

// Another call ends the change: only the new film counts, also if it has not started. Returns false if there was no change,
// or if a listener freed or changed the player. A change that it started goes on, `change` is not null then.
bool VideoStreamPlayer::_end_change() {
	if (change == nullptr) {
		return false;
	}
	if (!change->is_started && !change->backwards) {
		if (change->next_track == nullptr && !_open_next_film()) {
			return false; // Also if the player was freed.
		}
		if (change->next_track != nullptr && !_start_next_film()) {
			return false;
		}
	}
	_drop_change();
	return true;
}

void VideoStreamPlayer::_finish_change() {
	const bool film_ended = track->playback.is_null() || !track->playback->is_playing();
	_drop_change();
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	emit_signal(SNAME("transition_finished"));
	if (_is_freed(player_id) || !film_ended || id != change_id) {
		return;
	}
	if (run != nullptr) {
		_process_list();
	} else if (!is_playing()) {
		_flush_sound(track);
		_update_playing_state();
		if (!_is_freed(player_id)) {
			emit_signal(SceneStringName(finished));
		}
	}
}

// Drops what was looked up for the end of the current film.
void VideoStreamPlayer::_drop_plan() {
	if (plan != nullptr) {
		VideoPlan *dropped_plan = plan;
		plan = nullptr;
		_close_track(dropped_plan->track);
		memdelete(dropped_plan);
	}
}

// The films stay as they are, but no other one comes.
void VideoStreamPlayer::_end_list() {
	_drop_plan();
	if (run != nullptr) {
		memdelete(run);
		run = nullptr;
	}
	track->index = -1;
	track->films.clear();
}

void VideoStreamPlayer::_finish_list() {
	const ObjectID player_id = get_instance_id();
	_drop_change();
	if (track->playback.is_valid() && track->playback->is_playing()) {
		stop();
	} else {
		_end_list(); // The last picture stays, as with a film alone.
		_flush_sound(track);
		_update_playing_state();
	}
	if (!_is_freed(player_id)) {
		emit_signal(SceneStringName(finished));
	}
}

// Opens the film of the run. One that cannot be opened is passed over in the given direction, with one error, also if a random
// order leads to it again. Returns null if no film is left, or if the way leads to `p_current_index`.
VideoStreamPlayer::VideoTrack *VideoStreamPlayer::_open_list_film(VideoListRun &r_run, int p_direction, int p_current_index) {
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	HashSet<int> failed;
	// Two rounds have every film, wherever they start. The limit is for a script that edits the list all the time.
	for (int steps = 3 * r_run.get_film_count(); steps > 0 && int(failed.size()) < r_run.get_film_count(); steps--) {
		if (failed.has(r_run.get_index())) {
			if (!r_run.step(p_direction) || r_run.get_index() == p_current_index) {
				break;
			}
			continue;
		}
		VideoFilm film;
		film.stream = r_run.get_film();
		film.playlist = r_run.get_playlist();
		film.index = r_run.get_index();
		film.films = r_run.get_films();
		VideoTrack *new_track = _open_film(film);
		if (new_track != nullptr || _is_freed(player_id) || id != change_id) {
			return new_track;
		}
		failed.insert(film.index);
		if (!r_run.step(p_direction) || r_run.get_index() == p_current_index) {
			break;
		}
	}
	return nullptr;
}

// Nothing plays: the list starts with the film at `p_index`, or with the first one of its order.
void VideoStreamPlayer::_start_list(int p_index) {
	ERR_FAIL_COND(!is_inside_tree());
	const ObjectID player_id = get_instance_id();
	VideoListRun new_run;
	new_run.start(track->playlist, p_index);
	const uint32_t id = change_id;
	VideoTrack *new_track = _open_list_film(new_run, 1);
	if (_is_freed(player_id)) {
		return;
	}
	if (id != change_id || !is_inside_tree()) {
		_close_track(new_track);
		return;
	}
	if (new_track == nullptr) {
		if (is_start_failing) {
			return; // A listener of `finished` tried again. Another signal would never end.
		}
		if (new_run.get_film_count() == 0) {
			ERR_PRINT("The playlist is empty.");
		}
		is_start_failing = true;
		_finish_list();
		if (!_is_freed(player_id)) {
			is_start_failing = false;
		}
		return;
	}

	_end_list();
	run = memnew(VideoListRun(new_run));
	const Ref<VideoStream> old_source = track->get_source();
	_drop_change();
	_end_track(_switch_film(new_track));

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	_set_film_processing(true);
	_claim_target();
	if (!can_process()) {
		_notification(NOTIFICATION_PAUSED);
	}
	const uint32_t started_id = change_id;
	_update_playing_state();
	if (!_is_freed(player_id) && started_id == change_id) {
		_film_started(old_source);
	}
}

// At most half of the shorter film.
double VideoStreamPlayer::_get_longest_change(const VideoTrack *p_next_track) const {
	double longest = 3600.0;
	for (const VideoTrack *film : { (const VideoTrack *)track, p_next_track }) {
		if (film != nullptr && film->playback.is_valid() && film->playback->get_length() > 0.0) {
			longest = MIN(longest, film->playback->get_length() * 0.5);
		}
	}
	return longest;
}

// Finds out how the current film turns into the planned one.
void VideoStreamPlayer::_plan_change() {
	VideoFilm next_film;
	next_film.stream = plan->run.get_film();
	next_film.playlist = track->playlist;
	plan->lead = 0.0;
	plan->transition = next_film.stream == track->stream ? Ref<VideoStreamTransition>() : _find_transition(*track, next_film);
	if (plan->transition.is_valid() && plan->transition->get_mode() != VideoStreamTransition::MODE_CUT) {
		const bool is_through_color = plan->transition->get_mode() == VideoStreamTransition::MODE_FADE_OUT_IN;
		plan->lead = MIN(double(is_through_color ? plan->transition->get_fade_out_duration() : plan->transition->get_duration()), _get_longest_change(plan->track));
	}
}

// Looks up, opens and starts the next film of the list, each in its time.
void VideoStreamPlayer::_process_list() {
	const bool is_over = !track->playback->is_playing();
	const double length = track->playback->get_length();
	const double rest = is_over ? 0.0 : length - track->playback->get_playback_position();
	if (!is_over && length <= 0.0) {
		return; // Nobody knows when it ends.
	}
	const Ref<VideoStreamPlaylist> list = track->playlist;
	if (plan != nullptr && (!plan->run.is_up_to_date() || plan->loop != list->has_loop() || plan->loop_track != list->has_loop_track())) {
		_drop_plan(); // The list was changed.
	}

	if (plan == nullptr) {
		if (rest > length * 0.5 + NEXT_FILM_SECONDS) {
			return; // Also the longest change does not start yet.
		}
		plan = memnew(VideoPlan);
		plan->loop = list->has_loop();
		plan->loop_track = list->has_loop_track();
		plan->run = *run;
		plan->run.follow_edits();
		const bool is_repeated = plan->loop_track && plan->run.get_index() >= 0;
		if (is_repeated || plan->run.step(1)) {
			_plan_change();
		} else {
			plan->is_open = true; // This is the last film.
		}
	}
	if (!plan->is_open) {
		if (rest > plan->lead + NEXT_FILM_SECONDS) {
			return;
		}
		plan->is_open = true;
		const uint32_t id = change_id;
		const ObjectID player_id = get_instance_id();
		const VideoPlan *opened_plan = plan;
		VideoTrack *new_track = _open_list_film(plan->run, 1);
		if (_is_freed(player_id)) {
			return;
		}
		if (id != change_id || plan != opened_plan) { // A script of its format changed the player.
			_close_track(new_track);
			return;
		}
		plan->track = new_track;
		plan->lead = 0.0;
		if (new_track != nullptr) {
			_plan_change(); // Now its length is known, and another film may have been passed over.
		}
	}
	if (!is_over && (plan->lead <= 0.0 || rest > plan->lead)) {
		return;
	}

	VideoTrack *new_track = plan->track;
	const Ref<VideoStreamTransition> transition = is_over ? Ref<VideoStreamTransition>() : plan->transition;
	plan->track = nullptr;
	if (new_track == nullptr) {
		_finish_list();
		return;
	}
	*run = plan->run;
	_drop_plan();
	_change_to(new_track, transition);
}

// Goes to an open film of the list. Without a transition it cuts, and also in a pause, so that the film is seen at once.
void VideoStreamPlayer::_change_to(VideoTrack *p_new_track, const Ref<VideoStreamTransition> &p_transition) {
	Ref<VideoStreamTransition> transition = p_transition;
	if (transition.is_null()) {
		transition.instantiate();
		transition->set_mode(VideoStreamTransition::MODE_CUT);
	}
	const bool stands_still = paused || paused_from_tree || !can_process();
	if (!stands_still && (transition->get_mode() != VideoStreamTransition::MODE_CUT || !p_new_track->has_picture)) {
		_start_change(p_new_track, transition, false);
		return;
	}

	_drop_plan();
	_drop_change();
	const Ref<VideoStream> old_source = track->get_source();
	_end_track(_switch_film(p_new_track));
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	_film_started(old_source);
	if (!_is_freed(player_id) && id == change_id) {
		emit_signal(SNAME("transition_finished"));
	}
}

// Goes to the film of `r_new_run`, which was made from the current run. If it is the same place, the film goes on, or starts
// again at the end of a film.
void VideoStreamPlayer::_go_to(VideoListRun &r_new_run, int p_direction, bool p_is_end) {
	run->follow_edits();
	const int current_index = run->get_index();
	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	VideoTrack *new_track = nullptr;
	if (r_new_run.get_index() != current_index) {
		_drop_plan();
		new_track = _open_list_film(r_new_run, p_direction, current_index);
		if (_is_freed(player_id)) {
			return;
		}
		if (id != change_id || !is_inside_tree()) {
			_close_track(new_track);
			return;
		}
	}
	if (new_track != nullptr) {
		*run = r_new_run;
		_change_to(new_track, new_track->stream == track->stream ? Ref<VideoStreamTransition>() : _find_transition(*track, *new_track));
	} else if (r_new_run.get_index() == current_index) {
		if (p_is_end) {
			restart_track();
		}
	} else if (p_direction > 0) {
		_finish_list(); // No film is left.
	}
}

bool VideoStreamPlayer::_can_go_through_list() const {
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), false, "Cannot change the video outside the scene tree.");
	ERR_FAIL_COND_V_MSG(track->playlist.is_null(), false, "The stream of the player is not a playlist.");
	ERR_FAIL_COND_V_MSG(track->playlist->get_films().is_empty(), false, "The playlist is empty.");
	return true;
}

void VideoStreamPlayer::_step_track(int p_amount, bool p_is_end) {
	if (!_can_go_through_list()) {
		return;
	}
	if (run == nullptr) {
		_start_list();
		return;
	}
	if (p_amount == 0) {
		return;
	}
	VideoListRun new_run = *run;
	if (new_run.step(p_amount)) {
		_go_to(new_run, SIGN(p_amount), p_is_end);
	} else if (p_amount > 0) {
		_finish_list();
	}
}

void VideoStreamPlayer::play_next_track(int p_amount) {
	ERR_FAIL_COND_MSG(p_amount < 0, "The amount must not be negative.");
	_step_track(p_amount, false);
}

void VideoStreamPlayer::play_previous_track(int p_amount) {
	ERR_FAIL_COND_MSG(p_amount < 0, "The amount must not be negative.");
	_step_track(-p_amount, false);
}

void VideoStreamPlayer::play_track(int p_index) {
	if (!_can_go_through_list()) {
		return;
	}
	const int count = track->playlist->get_films().size();
	ERR_FAIL_INDEX_MSG(p_index, count, vformat("Track %d is not in the playlist, it has %d films.", p_index, count));
	if (run == nullptr) {
		_start_list(p_index);
		return;
	}
	VideoListRun new_run = *run;
	new_run.follow_edits();
	if (new_run.get_index() != p_index) {
		new_run.go_to(p_index);
		_go_to(new_run, 1, false);
	}
}

void VideoStreamPlayer::finish_track() {
	if (run != nullptr && track->playlist->has_loop_track() && get_current_track_index() >= 0) { // A removed film does not repeat.
		restart_track();
	} else {
		_step_track(1, true);
	}
}

void VideoStreamPlayer::restart_track() {
	if (!_can_go_through_list()) {
		return;
	}
	if (run == nullptr) {
		_start_list();
		return;
	}
	if (change != nullptr && !change->is_started && !change->backwards) {
		return; // The film that comes in has not started yet.
	}

	const ObjectID player_id = get_instance_id();
	const uint32_t id = change_id;
	VideoTrack *new_track = _open_film(*track);
	if (_is_freed(player_id)) {
		return;
	}
	if (new_track == nullptr || id != change_id || !is_inside_tree()) {
		_close_track(new_track);
		return;
	}
	if (change == nullptr) {
		_change_to(new_track, Ref<VideoStreamTransition>());
		return;
	}
	// The film before still fades out.
	const Ref<VideoStream> source = track->get_source();
	_end_track(_switch_film(new_track));
	if (change->backwards) {
		change->old_texture = texture;
	}
	_film_started(source);
}

int VideoStreamPlayer::get_current_track_index() const {
	if (track->playlist.is_null()) {
		return track->stream.is_valid() && is_playing() ? 0 : -1;
	}
	return VideoListRun::find_new_index(track->index, track->films, track->playlist->get_films()); // The list may have been changed.
}

Ref<VideoStream> VideoStreamPlayer::get_current_track_stream() const {
	const bool is_current = track->playlist.is_null() ? is_playing() : track->index >= 0;
	return is_current ? track->stream : Ref<VideoStream>();
}

bool VideoStreamPlayer::is_playing() const {
	if (change != nullptr || run != nullptr) {
		return true; // Also while the last picture of a film stays, and between two films of a list.
	}
	if (track->playback.is_null()) {
		return false;
	}

	return track->playback->is_playing();
}

void VideoStreamPlayer::set_paused(bool p_paused) {
	if (paused == p_paused) {
		return;
	}

	paused = p_paused;
	const ObjectID player_id = get_instance_id();
	_update_playing_state();
	if (_is_freed(player_id)) {
		return;
	}
	if (!p_paused && !can_process()) {
		paused_from_tree = true;
		return;
	} else if (p_paused && paused_from_tree) {
		paused_from_tree = false;
		return;
	}

	if (change != nullptr || track->playback.is_valid()) {
		_set_films_paused(p_paused);
		_set_film_processing(!p_paused);
	}
}

bool VideoStreamPlayer::is_paused() const {
	return paused;
}

void VideoStreamPlayer::set_buffering_msec(int p_msec) {
	buffering_ms = p_msec;
}

int VideoStreamPlayer::get_buffering_msec() const {
	return buffering_ms;
}

void VideoStreamPlayer::set_audio_track(int p_track) {
	audio_track = p_track;
	if (track->stream.is_valid()) {
		track->stream->set_audio_track(audio_track);
	}
	if (track->playback.is_valid()) {
		track->playback->set_audio_track(audio_track);
	}
	if (change != nullptr && change->next_track != nullptr) {
		change->next_track->stream->set_audio_track(audio_track);
		change->next_track->playback->set_audio_track(audio_track);
	}
	if (plan != nullptr && plan->track != nullptr) {
		plan->track->stream->set_audio_track(audio_track);
		plan->track->playback->set_audio_track(audio_track);
	}
}

int VideoStreamPlayer::get_audio_track() const {
	return audio_track;
}

void VideoStreamPlayer::set_volume(float p_vol) {
	_end_volume_move(); // The last call wins.
	if (volume == p_vol) {
		return;
	}
	AudioServer::get_singleton()->lock();
	volume = p_vol;
	mixed_volume = p_vol;
	AudioServer::get_singleton()->unlock();
}

float VideoStreamPlayer::get_volume() const {
	return volume;
}

static float _db_to_volume(float p_db) {
	return p_db < -79 ? 0.0f : Math::db_to_linear(p_db);
}

void VideoStreamPlayer::set_volume_db(float p_db) {
	set_volume(_db_to_volume(p_db));
}

float VideoStreamPlayer::get_volume_db() const {
	if (volume == 0) {
		return -80;
	} else {
		return Math::linear_to_db(volume);
	}
}

void VideoStreamPlayer::set_speed_scale(float p_speed_scale) {
	ERR_FAIL_COND(p_speed_scale < 0.0);
	speed_scale = p_speed_scale;
}

float VideoStreamPlayer::get_speed_scale() const {
	return speed_scale;
}

/////////////////////////////////////////////////////////////////////////////
// Video commands.

void VideoStreamPlayer::_set_film_processing(bool p_enabled) {
	film_processing = p_enabled;
	set_process_internal(film_processing || volume_move.active);
}

// A step of a move. The audio thread spreads it over one mix block, so it does not click.
void VideoStreamPlayer::_apply_volume_db(float p_db) {
	const bool plays = is_playing();
	AudioServer::get_singleton()->lock();
	volume = _db_to_volume(p_db);
	if (!plays) {
		mixed_volume = volume; // Nothing is mixed, and the next film starts with this volume.
	}
	AudioServer::get_singleton()->unlock();
}

void VideoStreamPlayer::_advance_volume_move(double p_delta) {
	volume_move.elapsed += p_delta;
	if (volume_move.elapsed >= volume_move.duration) {
		_end_volume_move();
		_apply_volume_db(volume_move.to_db);
		return;
	}
	_apply_volume_db(Math::lerp(volume_move.from_db, volume_move.to_db, volume_move.elapsed / volume_move.duration));
}

void VideoStreamPlayer::_end_volume_move() {
	if (volume_move.active) {
		volume_move.active = false;
		_set_film_processing(film_processing);
	}
}

// Null for a file that is missing or of another type. The caller names the path in its message.
template <typename T>
static Ref<T> _load_for_command(const String &p_path) {
	Ref<T> loaded;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path)) {
		loaded = ResourceLoader::load(p_path);
	}
	return loaded;
}

// Whether the film, or one film of the playlist, can play. It prints nothing: a playlist names its broken films when it starts.
bool VideoStreamPlayer::_can_open(const Ref<VideoStream> &p_stream) {
	const Ref<VideoStreamPlaylist> playlist = p_stream;
	const Vector<Ref<VideoStream>> films = playlist.is_valid() ? playlist->get_films() : Vector<Ref<VideoStream>>({ p_stream });
	const ObjectID player_id = get_instance_id();
	for (const Ref<VideoStream> &stream : films) {
		VideoFilm film;
		film.stream = stream;
		VideoTrack *opened_track = _open_film(film, true);
		if (opened_track != nullptr) {
			_close_track(opened_track);
			return true;
		}
		if (_is_freed(player_id)) {
			return false;
		}
	}
	return false;
}

// For the commands: a position past the end ends the film, as at its end. The formats ignore such a position.
void VideoStreamPlayer::_seek_or_finish(double p_position) {
	const ObjectID player_id = get_instance_id();
	set_stream_position(p_position); // Ends a running change first, so the length is the one of the film that comes in.
	if (_is_freed(player_id) || change != nullptr || !is_playing()) {
		return;
	}
	const double length = get_stream_length();
	if (length <= 0.0 || p_position < length) {
		return;
	}
	if (track->playlist.is_valid()) {
		finish_track();
		return;
	}
	if (loop) {
		set_stream_position(0.0);
		return;
	}
	stop();
	if (!_is_freed(player_id)) {
		emit_signal(SceneStringName(finished));
	}
}

Error VideoStreamPlayer::execute(const Ref<VideoCommand> &p_command) {
	ERR_FAIL_COND_V_MSG(p_command.is_null(), ERR_INVALID_PARAMETER, "The video command is null.");
	const String player_name = get_name();
	ERR_FAIL_COND_V_MSG(!is_inside_tree(), ERR_UNCONFIGURED, vformat("The player '%s' is not in the scene tree. Nothing was changed.", player_name));

	// All checks come before the first call, so an error changes nothing.
	const Ref<VideoCommand> held = p_command; // A signal handler may drop the last reference while it runs.
	const VideoCommand::Command type = held->get_command();
	const String label = VideoCommand::get_command_label(type);
	const String unchanged = is_playing() ? "The film goes on." : "Nothing was changed.";
	switch (type) {
		case VideoCommand::COMMAND_PLAY:
		case VideoCommand::COMMAND_TOGGLE: {
			if (type == VideoCommand::COMMAND_TOGGLE && is_playing()) { // Also a paused film.
				stop();
				return OK;
			}
			// Toggle uses no fields: it plays the film that is set, from its start.
			const bool is_play = type == VideoCommand::COMMAND_PLAY;
			const String path = is_play ? held->get_stream_path() : String();
			const Ref<VideoStream> new_stream = _load_for_command<VideoStream>(path);
			ERR_FAIL_COND_V_MSG(new_stream.is_null() && !path.is_empty(), ERR_FILE_NOT_FOUND, vformat("'%s' cannot load '%s'. %s", label, path, unchanged));
			ERR_FAIL_COND_V_MSG(new_stream.is_null() && get_stream().is_null() && !is_playing(), ERR_UNCONFIGURED, vformat("'%s' needs a stream on the player '%s'.", label, player_name));
			const Ref<VideoStreamPlaylist> playlist = new_stream.is_valid() ? new_stream : get_stream();
			const bool starts_film = new_stream.is_valid() || !is_playing();
			ERR_FAIL_COND_V_MSG(starts_film && playlist.is_valid() && playlist->get_films().is_empty(), ERR_FILE_NOT_FOUND, vformat("'%s' needs a film in the playlist of the player '%s'.", label, player_name));
			const float position = is_play ? held->get_position() : 0.0f;
			ERR_FAIL_COND_V_MSG(!Math::is_finite(position), ERR_INVALID_PARAMETER, vformat("'%s' needs a finite number as position.", label));
			const ObjectID player_id = get_instance_id();
			if (starts_film) {
				const Ref<VideoStream> source = new_stream.is_valid() ? new_stream : get_stream();
				const String film_name = path.is_empty() ? vformat("the stream of the player '%s'", player_name) : vformat("'%s'", path);
				const bool can_open = _can_open(source);
				ERR_FAIL_COND_V_MSG(_is_freed(player_id), ERR_UNAVAILABLE, vformat("'%s' ended early: the player '%s' was freed while the film was opened.", label, player_name));
				ERR_FAIL_COND_V_MSG(!can_open, ERR_FILE_NOT_FOUND, vformat("'%s' cannot open %s. %s", label, film_name, unchanged));
			}
			if (new_stream.is_valid()) {
				set_stream(new_stream);
				ERR_FAIL_COND_V_MSG(_is_freed(player_id), ERR_UNAVAILABLE, vformat("'%s' ended early: the player '%s' was freed by a signal.", label, player_name));
				ERR_FAIL_COND_V_MSG(!is_inside_tree(), ERR_UNAVAILABLE, vformat("'%s' ended early: a signal took the player '%s' out of the scene tree.", label, player_name));
			}
			play();
			if (!_is_freed(player_id) && change == nullptr && is_playing() && get_stream_position() != MAX(position, 0.0f)) {
				_seek_or_finish(MAX(position, 0.0f));
			}
			return OK;
		}
		case VideoCommand::COMMAND_STOP: {
			stop();
			return OK;
		}
		case VideoCommand::COMMAND_PAUSE:
		case VideoCommand::COMMAND_RESUME: {
			set_paused(type == VideoCommand::COMMAND_PAUSE);
			return OK;
		}
		case VideoCommand::COMMAND_PLAY_TRACK:
		case VideoCommand::COMMAND_PLAY_NEXT:
		case VideoCommand::COMMAND_PLAY_PREVIOUS:
		case VideoCommand::COMMAND_RESTART_TRACK:
		case VideoCommand::COMMAND_FINISH_TRACK: {
			const Ref<VideoStreamPlaylist> playlist = get_stream();
			ERR_FAIL_COND_V_MSG(playlist.is_null(), ERR_UNAVAILABLE, vformat("'%s' needs a VideoStreamPlaylist as stream of the player '%s'.", label, player_name));
			const int count = playlist->get_films().size();
			if (type == VideoCommand::COMMAND_PLAY_TRACK) {
				const int index = held->get_track_index();
				ERR_FAIL_COND_V_MSG(index < 0 || index >= count, ERR_INVALID_PARAMETER, vformat("'%s' needs a film of the playlist, got %d. The playlist has %d films.", label, index, count));
				play_track(index);
				return OK;
			}
			ERR_FAIL_COND_V_MSG(count == 0, ERR_UNAVAILABLE, vformat("'%s' needs a film in the playlist of the player '%s'.", label, player_name));
			if (type == VideoCommand::COMMAND_PLAY_NEXT) {
				play_next_track();
			} else if (type == VideoCommand::COMMAND_PLAY_PREVIOUS) {
				play_previous_track();
			} else if (type == VideoCommand::COMMAND_RESTART_TRACK) {
				restart_track();
			} else {
				finish_track();
			}
			return OK;
		}
		case VideoCommand::COMMAND_SET_VOLUME: {
			const float volume_db = held->get_volume_db(); // Minus infinity is silence.
			ERR_FAIL_COND_V_MSG(Math::is_nan(volume_db) || volume_db == Math::INF, ERR_INVALID_PARAMETER, vformat("'%s' needs a number as volume.", label));
			ERR_FAIL_COND_V_MSG(!Math::is_finite(held->get_fade_time()), ERR_INVALID_PARAMETER, vformat("'%s' needs a finite number as time.", label));
			const float target_db = MAX(volume_db, -80.0f);
			if (held->get_fade_time() > 0.0f) {
				const float current_db = Math::linear_to_db(Math::abs(volume)); // A negative volume is as loud as a positive one.
				volume_move.from_db = Math::is_finite(current_db) ? current_db : -80.0f;
				volume_move.to_db = target_db;
				volume_move.duration = held->get_fade_time();
				volume_move.elapsed = 0.0f;
				volume_move.active = true;
				_set_film_processing(film_processing);
			} else {
				set_volume_db(target_db);
			}
			return OK;
		}
		case VideoCommand::COMMAND_SET_SPEED: {
			const float speed = held->get_speed_scale();
			ERR_FAIL_COND_V_MSG(!(speed > 0.0f), ERR_INVALID_PARAMETER, vformat("'%s' needs a speed above 0, got %s.", label, String::num_scientific(speed)));
			set_speed_scale(speed);
			return OK;
		}
		case VideoCommand::COMMAND_SEEK: {
			ERR_FAIL_COND_V_MSG(!is_playing(), ERR_UNCONFIGURED, vformat("'%s' needs a film that plays on the player '%s'.", label, player_name));
			ERR_FAIL_COND_V_MSG(!Math::is_finite(held->get_position()), ERR_INVALID_PARAMETER, vformat("'%s' needs a finite number as position.", label));
			_seek_or_finish(MAX(held->get_position(), 0.0f));
			return OK;
		}
		case VideoCommand::COMMAND_TRANSITION_TO: {
			const String path = held->get_stream_path();
			ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_NOT_FOUND, vformat("'%s' needs the path of a film. %s", label, unchanged));
			const Ref<VideoStream> new_stream = _load_for_command<VideoStream>(path);
			ERR_FAIL_COND_V_MSG(new_stream.is_null(), ERR_FILE_NOT_FOUND, vformat("'%s' cannot load '%s'. %s", label, path, unchanged));
			const String transition_path = held->get_transition_path();
			const Ref<VideoStreamTransition> transition = _load_for_command<VideoStreamTransition>(transition_path);
			ERR_FAIL_COND_V_MSG(transition.is_null() && !transition_path.is_empty(), ERR_FILE_NOT_FOUND, vformat("'%s' cannot load '%s'. %s", label, transition_path, unchanged));
			const ObjectID player_id = get_instance_id();
			const bool is_done = _transition_to(new_stream, transition);
			ERR_FAIL_COND_V_MSG(!is_done && _is_freed(player_id), ERR_UNAVAILABLE, vformat("'%s' ended early: the player '%s' was freed while the film was opened.", label, player_name));
			return is_done ? OK : ERR_FILE_NOT_FOUND; // The film cannot be opened, which has its own message.
		}
	}
	ERR_FAIL_V_MSG(ERR_INVALID_PARAMETER, vformat("%d is not a valid video command. %s", (int)type, unchanged));
}

Error VideoStreamPlayer::execute_commands(const Ref<VideoCommands> &p_commands) {
	ERR_FAIL_COND_V_MSG(p_commands.is_null(), ERR_INVALID_PARAMETER, "The VideoCommands resource is null.");
	const TypedArray<VideoCommand> commands = p_commands->get_commands().duplicate(); // A signal handler may change the list.
	const String player_name = get_name();
	const ObjectID player_id = get_instance_id();
	Error first_error = OK;
	for (int i = 0; i < commands.size(); i++) {
		const Error err = execute(commands[i]);
		if (first_error == OK) {
			first_error = err;
		}
		const int left = commands.size() - 1 - i;
		if (left > 0 && _is_freed(player_id)) {
			ERR_PRINT(vformat("The player '%s' was freed by a signal of command %d. %d more did not run.", player_name, i + 1, left));
			return first_error == OK ? ERR_UNCONFIGURED : first_error;
		}
	}
	return first_error;
}

String VideoStreamPlayer::get_stream_name() const {
	const Ref<VideoStream> source = track->get_source();
	if (source.is_null()) {
		return "<No Stream>";
	}
	return source->get_name();
}

double VideoStreamPlayer::get_stream_length() const {
	if (track->playback.is_null()) {
		return 0;
	}
	return track->playback->get_length();
}

double VideoStreamPlayer::get_stream_position() const {
	if (track->playback.is_null()) {
		return 0;
	}
	if (change != nullptr && track->end_position >= 0.0) {
		return track->end_position;
	}
	return track->playback->get_playback_position();
}

void VideoStreamPlayer::set_stream_position(double p_position) {
	const ObjectID player_id = get_instance_id();
	const bool change_ended = _end_change();
	if (_is_freed(player_id) || change != nullptr) {
		return; // The position was meant for the film before the one a listener asked for.
	}
	_drop_plan();
	if (track->playback.is_valid()) {
		_flush_sound(track);
		track->playback->seek(p_position);
		_update_mixing(track);
		track->first_frame = true;
		_write_unreported_picture();
	}
	if (change_ended) {
		emit_signal(SNAME("transition_finished"));
	}
}

Ref<Texture2D> VideoStreamPlayer::get_video_texture() const {
	if (track->playback.is_valid()) {
		return track->playback->get_texture();
	}

	return Ref<Texture2D>();
}

void VideoStreamPlayer::set_autoplay(bool p_enable) {
	autoplay = p_enable;
}

bool VideoStreamPlayer::has_autoplay() const {
	return autoplay;
}

void VideoStreamPlayer::set_bus(const StringName &p_bus) {
	// If audio is active, must lock this.
	AudioServer::get_singleton()->lock();
	bus = p_bus;
	AudioServer::get_singleton()->unlock();
}

StringName VideoStreamPlayer::get_bus() const {
	for (int i = 0; i < AudioServer::get_singleton()->get_bus_count(); i++) {
		if (AudioServer::get_singleton()->get_bus_name(i) == bus) {
			return bus;
		}
	}
	return SceneStringName(Master);
}

void VideoStreamPlayer::set_target_texture(const Ref<DrawableTexture2D> &p_texture) {
	if (target_texture == p_texture) {
		return;
	}
	if (target_texture.is_valid()) {
		_unlink_target();
	}
	target_texture = p_texture;
	target_error = TARGET_ERROR_NONE;
	if (target_texture.is_valid()) {
		_link_target();
		_update_target_error();
		_refresh_target();
	}
	_update_drawing_itself();
}

Ref<DrawableTexture2D> VideoStreamPlayer::get_target_texture() const {
	return target_texture;
}

void VideoStreamPlayer::set_output_mode(OutputMode p_mode) {
	ERR_FAIL_COND_MSG((int)p_mode < (int)OUTPUT_MODE_AUTO || (int)p_mode > (int)OUTPUT_MODE_TEXTURE_ONLY, vformat("Invalid output mode: %d.", (int)p_mode));
	if (output_mode == p_mode) {
		return;
	}
	output_mode = p_mode;
	_update_drawing_itself();
}

VideoStreamPlayer::OutputMode VideoStreamPlayer::get_output_mode() const {
	return output_mode;
}

PackedStringArray VideoStreamPlayer::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();
	if (output_mode == OUTPUT_MODE_TEXTURE_ONLY && target_texture.is_null()) {
		warnings.push_back(RTR("Nobody sees the video: \"Output Mode\" is \"Texture Only\", but \"Target Texture\" is empty."));
	}
	if (target_error == TARGET_ERROR_PAINTED) {
		warnings.push_back(RTR("\"Target Texture\" is a painted texture. The video is not written into it. Use a new DrawableTexture2D."));
	}
	if (is_loop_ignored()) {
		warnings.push_back(get_loop_warning_text());
	}
	return warnings;
}

bool VideoStreamPlayer::is_loop_ignored() const {
	return loop && track->playlist.is_valid();
}

String VideoStreamPlayer::get_loop_warning_text() {
	return RTR("Loop does nothing with a playlist. Use Loop or Loop Track of the playlist.");
}

bool VideoStreamPlayer::_is_drawing_itself() const {
	if (output_mode == OUTPUT_MODE_AUTO) {
		return target_texture.is_null() || target_error != TARGET_ERROR_NONE;
	}
	return output_mode == OUTPUT_MODE_DIRECT_AND_TEXTURE;
}

void VideoStreamPlayer::_update_drawing_itself() {
	queue_redraw();
	update_minimum_size();
	update_configuration_warnings();
}

bool VideoStreamPlayer::_has_picture() const {
	return texture.is_valid() && texture_size.width >= 1 && texture_size.height >= 1;
}

VideoStreamPlayer *VideoStreamPlayer::_get_target_writer() const {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (const VideoTargetWriter &writer : target_writers) {
		if (writer.texture == texture_id) {
			return ObjectDB::get_instance<VideoStreamPlayer>(writer.player);
		}
	}
	return nullptr;
}

void VideoStreamPlayer::_set_target_writer() {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (VideoTargetWriter &writer : target_writers) {
		if (writer.texture == texture_id) {
			writer.player = get_instance_id();
			return;
		}
	}
	target_writers.push_back({ texture_id, get_instance_id() });
}

// The player that was started last is visible.
void VideoStreamPlayer::_claim_target() {
	if (target_texture.is_null() || target_error != TARGET_ERROR_NONE || _get_target_writer() == this) {
		return;
	}
	if (_has_picture()) {
		_write_target(true);
	} else {
		_set_target_writer();
	}
}

void VideoStreamPlayer::_remove_target_writer() {
	const ObjectID texture_id = target_texture->get_instance_id();
	MutexLock lock(target_mutex);
	for (uint32_t i = 0; i < target_writers.size(); i++) {
		if (target_writers[i].texture == texture_id && target_writers[i].player == get_instance_id()) {
			target_writers.remove_at_unordered(i);
			break;
		}
	}
	if (target_writers.is_empty()) {
		target_writers.reset();
	}
}

void VideoStreamPlayer::_link_target() {
	{
		MutexLock lock(target_mutex);
		target_count++;
	}
	target_texture->connect_changed(callable_mp(this, &VideoStreamPlayer::_target_changed));
}

void VideoStreamPlayer::_unlink_target() {
	target_texture->disconnect_changed(callable_mp(this, &VideoStreamPlayer::_target_changed));
	_remove_target_writer();

	MutexLock lock(target_mutex);
	target_count--;
	if (target_count == 0) {
		target_material.unref();
	}
}

void VideoStreamPlayer::_update_target_error() {
	if (target_texture.is_null()) {
		return;
	}

	TargetError error = TARGET_ERROR_NONE;
	// By name, because the property comes with the paint tool (#940).
	if (target_texture->get(SNAME("picture")).get_validated_object() != nullptr) {
		error = TARGET_ERROR_PAINTED;
	} else if (target_texture->get_drawable_format() != DrawableTexture2D::DRAWABLE_FORMAT_RGBA8) {
		error = TARGET_ERROR_FORMAT;
	} else if (_has_picture() && (texture_size.width > TARGET_MAX_SIZE || texture_size.height > TARGET_MAX_SIZE)) {
		error = TARGET_ERROR_TOO_LARGE;
	}
	if (error == target_error) {
		return;
	}
	target_error = error;

	switch (error) {
		case TARGET_ERROR_NONE:
			break;
		case TARGET_ERROR_PAINTED:
			ERR_PRINT("\"Target Texture\" is a painted texture. The video is not written into it. Use a new DrawableTexture2D.");
			break;
		case TARGET_ERROR_FORMAT:
			ERR_PRINT("The video needs a DrawableTexture2D with the format RGBA8.");
			break;
		case TARGET_ERROR_TOO_LARGE:
			_remove_target_writer(); // Other players can still write.
			ERR_PRINT(vformat("The video has %d x %d pixels. A DrawableTexture2D has at most %d per side.", (int)texture_size.width, (int)texture_size.height, TARGET_MAX_SIZE));
			break;
	}
	_update_drawing_itself();
}

// The settings of the target texture changed, for example by `setup()` or `set_use_mipmaps()`.
void VideoStreamPlayer::_target_changed() {
	if (target_texture.is_null()) {
		return;
	}
	const TargetError previous_error = target_error;
	_update_target_error();
	if (target_texture->is_set_up_for_video() && target_error == previous_error) {
		return; // The signal comes from the setup by a player.
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer == nullptr || writer == this) {
		_refresh_target();
	}
}

// Sets the target texture up and shows the current picture, unless another player has the texture.
void VideoStreamPlayer::_refresh_target() {
	if (target_texture.is_null()) {
		return;
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer != nullptr && writer != this && (writer->is_playing() || !is_playing())) {
		return;
	}
	if (!_has_picture() && (writer != nullptr || target_texture->is_set_up_for_video())) {
		return; // Without a film, the last picture stays.
	}
	_write_target(true);
}

void VideoStreamPlayer::_write_new_picture() {
	if (target_texture.is_null() || !_has_picture()) {
		return;
	}
	const VideoStreamPlayer *writer = _get_target_writer();
	if (writer != nullptr && writer != this && writer->is_playing()) {
		return;
	}
	_write_target(false);
}

// An ImageTexture reports every new picture with `changed`. The texture of a plugin may not.
void VideoStreamPlayer::_write_unreported_picture() {
	if (target_texture.is_null() || texture.is_null() || Object::cast_to<ImageTexture>(texture.ptr()) != nullptr) {
		return;
	}
	const Ref<Texture2D> current_texture = texture;
	texture_changed(current_texture);
}

Rect2i VideoStreamPlayer::get_fitted_rect(const Size2i &p_video_size, const Size2i &p_target_size) {
	const double fit = MIN((double)p_target_size.width / p_video_size.width, (double)p_target_size.height / p_video_size.height);
	const Size2i fitted_size = Size2i(Math::round(p_video_size.width * fit), Math::round(p_video_size.height * fit)).clamp(Size2i(1, 1), p_target_size);
	return Rect2i((p_target_size - fitted_size) / 2, fitted_size);
}

void VideoStreamPlayer::_write_target(bool p_setup) {
	if (target_error != TARGET_ERROR_NONE) {
		return;
	}

	const Ref<DrawableTexture2D> target = target_texture;
	const bool has_picture = _has_picture();
	const Size2i video_size = has_picture ? Size2i(texture_size) : Size2i(TARGET_EMPTY_SIZE, TARGET_EMPTY_SIZE);

	if (has_picture && _get_target_writer() != this) {
		_set_target_writer();
		p_setup = true;
	}
	if (p_setup || (!target->is_own_size() && Size2i(target->get_size()) != video_size)) {
		target->setup_for_video(video_size);
	}
	if (!has_picture) {
		return;
	}

	RID copy_material;
	{
		MutexLock lock(target_mutex);
		if (target_material.is_null()) {
			target_material.instantiate();
			target_material->set_blend_mode(BlitMaterial::BLEND_MODE_DISABLED);
		}
		copy_material = target_material->get_rid();
	}

	const Rect2i target_rect = Rect2i(Point2i(), target->get_size());
	const Rect2i video_rect = get_fitted_rect(video_size, target_rect.size);

	// Not `blit_rect()`: it rebuilds the inspector for every picture.
	RenderingServer *rs = RenderingServer::get_singleton();
	const TypedArray<RID> targets = { target->get_rid() };
	// The video replaces every pixel below it, also with half transparent colors. Only bars next to it need the clear.
	if (video_rect != target_rect) {
		const TypedArray<RID> white = { RID() }; // The renderer takes white for an empty source.
		rs->texture_drawable_blit_rect(targets, target_rect, copy_material, Color(0, 0, 0, 0), white);
	}
	const TypedArray<RID> video = { get_shown_picture()->get_rid() };
	rs->texture_drawable_blit_rect(targets, video_rect, copy_material, Color(1, 1, 1, 1), video);
	if (target->get_use_mipmaps()) {
		target->generate_mipmaps();
	}
}

void VideoStreamPlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &VideoStreamPlayer::set_stream);
	ClassDB::bind_method(D_METHOD("set_cached_video_stream", "path"), &VideoStreamPlayer::set_cached_video_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &VideoStreamPlayer::get_stream);
	ClassDB::bind_method(D_METHOD("set_subtitle_path", "subtitle_path"), &VideoStreamPlayer::set_subtitle_path);
	ClassDB::bind_method(D_METHOD("get_subtitle_path"), &VideoStreamPlayer::get_subtitle_path);

	ClassDB::bind_method(D_METHOD("play"), &VideoStreamPlayer::play);
	ClassDB::bind_method(D_METHOD("stop"), &VideoStreamPlayer::stop);

	ClassDB::bind_method(D_METHOD("is_playing"), &VideoStreamPlayer::is_playing);

	ClassDB::bind_method(D_METHOD("set_paused", "paused"), &VideoStreamPlayer::set_paused);
	ClassDB::bind_method(D_METHOD("is_paused"), &VideoStreamPlayer::is_paused);

	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &VideoStreamPlayer::set_loop);
	ClassDB::bind_method(D_METHOD("has_loop"), &VideoStreamPlayer::has_loop);

	ClassDB::bind_method(D_METHOD("set_volume", "volume"), &VideoStreamPlayer::set_volume);
	ClassDB::bind_method(D_METHOD("get_volume"), &VideoStreamPlayer::get_volume);

	ClassDB::bind_method(D_METHOD("set_volume_db", "db"), &VideoStreamPlayer::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &VideoStreamPlayer::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_speed_scale", "speed_scale"), &VideoStreamPlayer::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &VideoStreamPlayer::get_speed_scale);

	ClassDB::bind_method(D_METHOD("set_audio_track", "track"), &VideoStreamPlayer::set_audio_track);
	ClassDB::bind_method(D_METHOD("get_audio_track"), &VideoStreamPlayer::get_audio_track);

	ClassDB::bind_method(D_METHOD("get_stream_name"), &VideoStreamPlayer::get_stream_name);
	ClassDB::bind_method(D_METHOD("get_stream_length"), &VideoStreamPlayer::get_stream_length);

	ClassDB::bind_method(D_METHOD("set_stream_position", "position"), &VideoStreamPlayer::set_stream_position);
	ClassDB::bind_method(D_METHOD("get_stream_position"), &VideoStreamPlayer::get_stream_position);

	ClassDB::bind_method(D_METHOD("set_autoplay", "enabled"), &VideoStreamPlayer::set_autoplay);
	ClassDB::bind_method(D_METHOD("has_autoplay"), &VideoStreamPlayer::has_autoplay);

	ClassDB::bind_method(D_METHOD("set_expand", "enable"), &VideoStreamPlayer::set_expand);
	ClassDB::bind_method(D_METHOD("has_expand"), &VideoStreamPlayer::has_expand);

	ClassDB::bind_method(D_METHOD("set_buffering_msec", "msec"), &VideoStreamPlayer::set_buffering_msec);
	ClassDB::bind_method(D_METHOD("get_buffering_msec"), &VideoStreamPlayer::get_buffering_msec);

	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &VideoStreamPlayer::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &VideoStreamPlayer::get_bus);

	ClassDB::bind_method(D_METHOD("get_video_texture"), &VideoStreamPlayer::get_video_texture);

	ClassDB::bind_method(D_METHOD("set_target_texture", "texture"), &VideoStreamPlayer::set_target_texture);
	ClassDB::bind_method(D_METHOD("get_target_texture"), &VideoStreamPlayer::get_target_texture);

	ClassDB::bind_method(D_METHOD("set_output_mode", "mode"), &VideoStreamPlayer::set_output_mode);
	ClassDB::bind_method(D_METHOD("get_output_mode"), &VideoStreamPlayer::get_output_mode);

	ClassDB::bind_method(D_METHOD("set_transitions", "value"), &VideoStreamPlayer::set_transitions);
	ClassDB::bind_method(D_METHOD("get_transitions"), &VideoStreamPlayer::get_transitions);
	ClassDB::bind_method(D_METHOD("transition_to", "stream", "transition"), &VideoStreamPlayer::transition_to, DEFVAL(Ref<VideoStreamTransition>()));
	ClassDB::bind_method(D_METHOD("is_transitioning"), &VideoStreamPlayer::is_transitioning);

	ClassDB::bind_method(D_METHOD("restart_track"), &VideoStreamPlayer::restart_track);
	ClassDB::bind_method(D_METHOD("play_previous_track", "amount"), &VideoStreamPlayer::play_previous_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("play_next_track", "amount"), &VideoStreamPlayer::play_next_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("finish_track"), &VideoStreamPlayer::finish_track);
	ClassDB::bind_method(D_METHOD("play_track", "index"), &VideoStreamPlayer::play_track);
	ClassDB::bind_method(D_METHOD("get_current_track_index"), &VideoStreamPlayer::get_current_track_index);
	ClassDB::bind_method(D_METHOD("get_current_track_stream"), &VideoStreamPlayer::get_current_track_stream);

	ClassDB::bind_method(D_METHOD("execute", "command"), &VideoStreamPlayer::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &VideoStreamPlayer::execute_commands);

	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("stream_changed", PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static())));
	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::BOOL, "playing")));
	ADD_SIGNAL(MethodInfo("transition_finished"));
	ADD_SIGNAL(MethodInfo("track_changed", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static())));

	ADD_PROPERTY(PropertyInfo(Variant::INT, "audio_track", PROPERTY_HINT_RANGE, "0,128,1"), "set_audio_track", "get_audio_track");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static()), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "subtitle_path", PROPERTY_HINT_FILE, SUBTITLE_PATH_HINT), "set_subtitle_path", "get_subtitle_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.01,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_RANGE, "0,15,0.01,exp", PROPERTY_USAGE_NONE), "set_volume", "get_volume");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0,4,0.001,or_greater"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "has_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "paused"), "set_paused", "is_paused");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "expand"), "set_expand", "has_expand");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "has_loop");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "buffering_msec", PROPERTY_HINT_RANGE, "10,1000,suffix:ms"), "set_buffering_msec", "get_buffering_msec");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stream_position", PROPERTY_HINT_RANGE, "0,1280000,0.1", PROPERTY_USAGE_NONE), "set_stream_position", "get_stream_position");

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "transitions", PROPERTY_HINT_RESOURCE_TYPE, VideoStreamTransitions::get_class_static()), "set_transitions", "get_transitions");

	ADD_GROUP("Video Output", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target_texture", PROPERTY_HINT_RESOURCE_TYPE, DrawableTexture2D::get_class_static()), "set_target_texture", "get_target_texture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "output_mode", PROPERTY_HINT_ENUM, "Auto,Direct And Texture,Texture Only"), "set_output_mode", "get_output_mode");

	BIND_ENUM_CONSTANT(OUTPUT_MODE_AUTO);
	BIND_ENUM_CONSTANT(OUTPUT_MODE_DIRECT_AND_TEXTURE);
	BIND_ENUM_CONSTANT(OUTPUT_MODE_TEXTURE_ONLY);
}

VideoStreamPlayer::VideoStreamPlayer() {
	track = memnew(VideoTrack);
	sounding_tracks.push_back(track);
}

VideoStreamPlayer::~VideoStreamPlayer() {
	if (target_texture.is_valid()) {
		_unlink_target();
	}
	memdelete(track); // Every other film was closed when the player left the tree.
}
