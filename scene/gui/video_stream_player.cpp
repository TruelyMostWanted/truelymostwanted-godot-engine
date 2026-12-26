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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/audio/audio_fade.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/blit_material.h"
#include "scene/resources/image_texture.h"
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
	for (VideoTrack *sounding_track : sounding_tracks) {
		_mix_audio_of(sounding_track);
	}
}

// Called from audio thread
void VideoStreamPlayer::_mix_audio_of(VideoTrack *p_track) {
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

			if (track->stream.is_valid() && autoplay && !Engine::get_singleton()->is_editor_hint()) {
				play();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			stop();
			_drop_change(); // A listener of `playing_changed` may have started another one.
			_free_ending_tracks(true);
			// After this lock, the audio thread does not use the player any more, so it can be freed.
			AudioServer::get_singleton()->lock();
			AudioServer::get_singleton()->remove_mix_callback(_mix_audios, this);
			AudioServer::get_singleton()->unlock();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			const int new_bus_index = MAX(AudioServer::get_singleton()->get_bus_index(bus), 0);
			if (bus_index != new_bus_index) {
				AudioServer::get_singleton()->lock();
				bus_index = new_bus_index;
				AudioServer::get_singleton()->unlock();
			}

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
				_show_change();
				return;
			}

			_update_film(track, step); // The playback does not play any more in the last video frame.
			_update_mixing(track);
			_write_unreported_picture();

			if (change == nullptr && !is_playing()) {
				_flush_sound(track);
				if (loop) {
					_play(false); // Not a new start: another player with the same target stays visible.
					return;
				}
				_update_playing_state();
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
				set_process_internal(false);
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
					set_process_internal(true);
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
	if (track->stream.is_valid()) {
		track->stream->disconnect_changed(callable_mp(this, &VideoStreamPlayer::set_stream));
	}
}

// Shows the pictures of the current track from now on.
void VideoStreamPlayer::_connect_film() {
	// Make sure to handle stream changes seamlessly, e.g. when done via
	// translation remapping.
	if (track->stream.is_valid()) {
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
	const bool stream_changed = track->stream != new_stream;

	// Before the old film stops, because its empty picture must not reach the target texture.
	_remove_texture();
	_drop_change();
	stop();
	_drop_change(); // A listener of `playing_changed` may have set another film.
	_disconnect_film();
	change_id++;

	AudioServer::get_singleton()->lock();
	track->mixing.clear(); // Until the resampler is ready for the new film.
	track->mixed_gain = 1.0f;
	track->stream = new_stream;
	track->playback.unref();
	if (track->stream.is_valid()) {
		track->stream->set_audio_track(audio_track);
		track->playback = track->stream->instantiate_playback();
	}
	AudioServer::get_singleton()->unlock();

	if (track->playback.is_valid()) {
		track->playback->set_paused(paused);
	}
	_set_up_sound(track);
	_update_mixing(track);

	_connect_film();
	if (stream_changed) {
		emit_signal(SNAME("stream_changed"), track->stream);
	}
}

Ref<VideoStream> VideoStreamPlayer::get_stream() const {
	return track->stream;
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
	if (now != playing_state) {
		playing_state = now;
		emit_signal(SNAME("playing_changed"), now);
	}
}

void VideoStreamPlayer::play() {
	const bool change_ended = _end_change();
	_play(true);
	if (change_ended) {
		emit_signal(SNAME("transition_finished"));
	}
}

void VideoStreamPlayer::_play(bool p_new_start) {
	ERR_FAIL_COND(!is_inside_tree());
	if (track->playback.is_null()) {
		return;
	}
	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	track->playback->play();
	_update_mixing(track);
	set_process_internal(true);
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
	_end_change();
	_free_ending_tracks(true);
	if (track->playback.is_null()) {
		_update_playing_state();
		return;
	}

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, false);
	track->playback->stop();
	_update_mixing(track);
	_flush_sound(track);
	set_process_internal(false);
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
Ref<VideoStreamTransition> VideoStreamPlayer::_find_transition(const Ref<VideoStream> &p_from, const Ref<VideoStream> &p_to) const {
	const Ref<VideoStreamTransitions> project_list = VideoStreamTransitions::get_project_list();
	for (const Ref<VideoStreamTransitions> &list : { transitions, project_list }) {
		const Ref<VideoStreamTransitionRule> rule = list.is_valid() ? list->find_rule(p_from, p_to) : Ref<VideoStreamTransitionRule>();
		if (rule.is_valid()) {
			return rule->get_transition();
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

	picture_arrived = image_texture.is_null(); // Only an ImageTexture reports its pictures.
	if (image_texture.is_valid()) {
		image_texture->connect_changed(arrived);
	}
	playback->update(p_step);
	if (image_texture.is_valid()) {
		image_texture->disconnect_changed(arrived);
	}

	p_track->wait_time += p_step;
	// A format that reports nothing does not keep the old film forever.
	p_track->has_picture = picture_arrived || playback->get_playback_position() > 0.0 || !playback->is_playing() || p_track->wait_time > MAX_PICTURE_WAIT;
}

// Opens a film and decodes its first picture. Returns null and gives an error if that fails.
VideoStreamPlayer::VideoTrack *VideoStreamPlayer::_open_film(const Ref<VideoStream> &p_stream) {
	VideoTrack *new_track = memnew(VideoTrack);
	new_track->stream = p_stream;
	new_track->stream->set_audio_track(audio_track);
	new_track->playback = new_track->stream->instantiate_playback();

	bool is_open = false;
	if (new_track->playback.is_valid()) {
		_set_up_sound(new_track);
		new_track->playback->set_paused(false);
		new_track->playback->play();
		_prepare_film(new_track, 0.0);
		const Ref<Texture2D> new_texture = new_track->playback->get_texture();
		is_open = new_texture.is_valid() && new_texture->get_width() > 0 && new_texture->get_height() > 0;
	}
	if (!is_open) {
		_close_track(new_track);
		const String path = VideoStreamTransitions::get_film_path(p_stream);
		ERR_FAIL_V_MSG(nullptr, vformat("The film %s cannot be opened. The old film goes on.", path.is_empty() ? p_stream->to_string() : path));
	}
	return new_track;
}

// Opens the film that waits. Returns false if a script of its format changed the player.
bool VideoStreamPlayer::_open_next_film() {
	const uint32_t id = change_id;
	VideoTrack *new_track = _open_film(change->next_stream);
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

void VideoStreamPlayer::transition_to(const Ref<VideoStream> &p_stream, const Ref<VideoStreamTransition> &p_transition) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Cannot change to a null stream; use stop() to end the video.");
	ERR_FAIL_COND_MSG(!is_inside_tree(), "Cannot change the video outside the scene tree.");

	const Ref<VideoStream> new_stream = p_stream; // The end of a film may free the last reference.
	const bool is_cut = p_transition.is_valid() && p_transition->get_mode() == VideoStreamTransition::MODE_CUT;
	if (change != nullptr) {
		if (_turn_change(new_stream, is_cut)) {
			return;
		}
	} else if (track->stream == new_stream && is_playing()) {
		return; // The same film goes on.
	}

	const bool nothing_plays = change != nullptr ? change->from_nothing && !change->is_started : !is_playing();
	const Ref<VideoStreamTransition> transition = p_transition.is_valid() ? p_transition : _find_transition(nothing_plays ? Ref<VideoStream>() : track->stream, new_stream);

	const uint32_t id = change_id;
	VideoTrack *new_track = _open_film(new_stream);
	if (new_track == nullptr || id != change_id || !is_inside_tree()) { // The film is broken, or a script of its format changed the player.
		_close_track(new_track);
		return;
	}

	VideoChange *new_change = memnew(VideoChange);
	if (transition.is_valid()) {
		// Copied, so an edit of the file counts from the next change on.
		new_change->mode = transition->get_mode();
		new_change->fade_out_duration = transition->get_fade_out_duration();
		new_change->fade_in_duration = new_change->mode == VideoStreamTransition::MODE_FADE_OUT_IN ? transition->get_fade_in_duration() : transition->get_duration();
		if (new_change->mode == VideoStreamTransition::MODE_SHADER && !transition->is_material_usable()) {
			new_change->mode = VideoStreamTransition::MODE_CROSSFADE;
			ERR_PRINT("The material of the transition is missing or has no texture_blit shader. A crossfade is used.");
		}
	}
	new_change->mixer.setup(new_change->mode, transition.is_valid() ? transition->get_color() : Color(), transition.is_valid() ? transition->get_material() : Ref<ShaderMaterial>());
	new_change->from_nothing = nothing_plays;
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

	change->next_stream = new_stream;
	if (change->mode == VideoStreamTransition::MODE_FADE_OUT_IN && !nothing_plays) {
		_close_track(new_track); // It can be opened. That happens again behind the color, so two films never play at once.
	} else {
		change->next_track = new_track;
		if (change->mode == VideoStreamTransition::MODE_FADE_OUT_IN) {
			change->progress = 0.5f;
		}
	}
	_update_gains();

	AudioServer::get_singleton()->set_mix_callback_state(_mix_audios, this, true);
	set_process_internal(!paused);
	if (!can_process()) {
		_notification(NOTIFICATION_PAUSED);
	} else if (!paused && change->next_track != nullptr && change->next_track->has_picture) {
		_start_next_film();
	}
	_update_playing_state();
}

// Handles a call during a change that asks for one of its two films. Returns false for any other film.
bool VideoStreamPlayer::_turn_change(const Ref<VideoStream> &p_stream, bool p_cut) {
	const bool has_target = change->is_started || change->backwards; // The current film stays.
	if (p_stream == (has_target ? track->stream : change->next_stream)) {
		return true; // It is on its way already.
	}

	if (change->is_started) {
		VideoTrack *old_track = change->old_track;
		if (old_track == nullptr || old_track->stream != p_stream || old_track->playback.is_null() || !old_track->playback->is_playing()) {
			return false;
		}
		// Back to the old film: both change places, and the progress runs the other way.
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
		emit_signal(SNAME("stream_changed"), track->stream);
		return true;
	}

	if (change->backwards) {
		if (change->next_stream != p_stream || p_cut) {
			return false;
		}
		change->backwards = false; // The color comes back.
		return true;
	}

	if (track->stream != p_stream || change->is_frozen || track->playback.is_null() || !track->playback->is_playing()) {
		return false;
	}
	// The new film has not started: the old one just stays.
	_close_track(change->next_track);
	change->next_track = nullptr;
	change_id++;
	change->backwards = true;
	if (p_cut || change->mode != VideoStreamTransition::MODE_FADE_OUT_IN) {
		change->progress = 0.0f;
		change->next_stream.unref();
	}
	_update_gains();
	return true;
}

// The new film becomes the current one. Its first picture is there.
void VideoStreamPlayer::_start_next_film() {
	VideoTrack *old_track = track;
	const Ref<VideoStream> old_stream = old_track->stream;
	const bool keeps_old_film = !change->from_nothing && !change->is_frozen && (change->mode == VideoStreamTransition::MODE_CROSSFADE || change->mode == VideoStreamTransition::MODE_SHADER);

	_disconnect_film();
	track = change->next_track;
	change->next_track = nullptr;
	change->next_stream.unref();
	change->is_started = true;
	change->is_frozen = false;
	if (change->mode == VideoStreamTransition::MODE_CUT) {
		change->progress = 1.0f;
	}
	if (keeps_old_film) {
		change->old_track = old_track;
	}
	change_id++;

	_update_gains();
	AudioServer::get_singleton()->lock();
	track->mixed_gain = track->gain;
	sounding_tracks.push_back(track);
	AudioServer::get_singleton()->unlock();
	track->playback->set_paused(paused || paused_from_tree);
	_update_mixing(track);

	_connect_film();
	if (change->from_nothing) {
		_claim_target();
	}
	if (!keeps_old_film) {
		_end_track(old_track); // After the switch: its empty picture is not shown.
	}
	if (track->stream != old_stream) {
		emit_signal(SNAME("stream_changed"), track->stream);
	}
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
			if (loop && (change->is_started || change->backwards)) {
				_play(false);
				if (id != change_id) {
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
		if (id != change_id) {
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

// Another call ends the change: only the new film counts, also if it has not started. Returns false if there was no change.
bool VideoStreamPlayer::_end_change() {
	if (change == nullptr) {
		return false;
	}
	if (!change->is_started && !change->backwards) {
		if (change->next_track == nullptr && !_open_next_film()) {
			return false;
		}
		if (change->next_track != nullptr) {
			_start_next_film();
		}
	}
	_drop_change();
	return true;
}

void VideoStreamPlayer::_finish_change() {
	const bool film_ended = track->playback.is_null() || !track->playback->is_playing();
	_drop_change();
	const uint32_t id = change_id;
	emit_signal(SNAME("transition_finished"));
	if (film_ended && id == change_id && !is_playing()) {
		_flush_sound(track);
		_update_playing_state();
		emit_signal(SceneStringName(finished));
	}
}

bool VideoStreamPlayer::is_playing() const {
	if (change != nullptr) {
		return true; // Also while the last picture of a film stays.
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
	_update_playing_state();
	if (!p_paused && !can_process()) {
		paused_from_tree = true;
		return;
	} else if (p_paused && paused_from_tree) {
		paused_from_tree = false;
		return;
	}

	if (change != nullptr || track->playback.is_valid()) {
		_set_films_paused(p_paused);
		set_process_internal(!p_paused);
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
}

int VideoStreamPlayer::get_audio_track() const {
	return audio_track;
}

void VideoStreamPlayer::set_volume(float p_vol) {
	if (volume == p_vol) {
		return;
	}
	AudioServer::get_singleton()->lock();
	volume = p_vol;
	AudioServer::get_singleton()->unlock();
}

float VideoStreamPlayer::get_volume() const {
	return volume;
}

void VideoStreamPlayer::set_volume_db(float p_db) {
	if (p_db < -79) {
		set_volume(0);
	} else {
		set_volume(Math::db_to_linear(p_db));
	}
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

String VideoStreamPlayer::get_stream_name() const {
	if (track->stream.is_null()) {
		return "<No Stream>";
	}
	return track->stream->get_name();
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
	const bool change_ended = _end_change();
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
	return warnings;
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

	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("stream_changed", PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, VideoStream::get_class_static())));
	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::BOOL, "playing")));
	ADD_SIGNAL(MethodInfo("transition_finished"));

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
