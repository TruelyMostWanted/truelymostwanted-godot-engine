/**************************************************************************/
/*  subtitle_player.cpp                                                   */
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

#include "subtitle_player.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/audio/audio_stream.h"

// A String property of `p_object`, empty when it has none (`AnimationPlayer` has no `subtitle_path`).
static String _get_string_property(const Object *p_object, const StringName &p_property) {
	const Variant value = p_object->get(p_property);
	return value.get_type() == Variant::STRING ? String(value) : String();
}

// The file a sidecar subtitle sits next to: the video file of a video stream, else the stream's own file.
static String _get_stream_file(const Resource *p_stream) {
	String file = _get_string_property(p_stream, SNAME("file")); // Video streams.
	if (file.is_empty() && !p_stream->is_built_in()) {
		file = p_stream->get_path();
	}
	return file;
}

String SubtitlePlayer::get_stream_sidecar_path(const Resource *p_stream) {
	ERR_FAIL_NULL_V(p_stream, String());
	const String path = get_stream_subtitle_path(p_stream);
	if (!path.is_empty()) {
		return path;
	}
	const String file = _get_stream_file(p_stream);
	return file.is_empty() ? String() : file.get_basename() + ".srt";
}

String SubtitlePlayer::get_stream_subtitle_path(const Resource *p_stream) {
	ERR_FAIL_NULL_V(p_stream, String());
	const String path = _get_string_property(p_stream, SNAME("subtitle_path"));
	if (!path.is_empty()) {
		return path;
	}
	const String file = _get_stream_file(p_stream);
	if (file.is_empty()) {
		return String();
	}
	static const char *const sidecar_extensions[] = { ".srt", ".vtt" };
	for (const char *extension : sidecar_extensions) {
		const String sidecar = file.get_basename() + extension;
		if (ResourceLoader::exists(sidecar, "Subtitle")) {
			return sidecar;
		}
	}
	return String();
}

Node *SubtitlePlayer::_get_sync_node() {
	if (sync_id.is_valid()) {
		Node *node = ObjectDB::get_instance<Node>(sync_id);
		if (node != nullptr) {
			return sync_position_method.is_empty() ? nullptr : node;
		}
		sync_id = ObjectID();
	}
	Node *node = is_inside_tree() ? get_node_or_null(sync_node) : nullptr;
	if (node == nullptr) {
		return nullptr;
	}
	// Resolved once per node: audio players, VideoStreamPlayer and AnimationPlayer, read through their bound methods.
	sync_id = node->get_instance_id();
	sync_position_method = StringName();
	sync_signals = false;
	if (node->has_method(SNAME("is_playing"))) {
		// Audio players: the position in the current track of a playlist.
		static const char *const methods[] = { "get_track_position", "get_stream_position", "get_current_animation_position" };
		for (const char *method : methods) {
			if (node->has_method(method)) {
				sync_position_method = method;
				break;
			}
		}
	}
	ERR_FAIL_COND_V_MSG(sync_position_method.is_empty(), nullptr, vformat("SubtitlePlayer cannot follow a %s: use an AudioStreamPlayer, AudioStreamPlayer2D, AudioStreamPlayer3D, VideoStreamPlayer or AnimationPlayer.", node->get_class()));
	sync_signals = node->has_signal(SNAME("playing_changed"));
	sync_paused_method = node->has_method(SNAME("get_stream_paused")) ? SNAME("get_stream_paused") : (node->has_method(SNAME("is_paused")) ? SNAME("is_paused") : StringName());
	_connect_sync(true);
	_update_source();
	return node;
}

void SubtitlePlayer::_connect_sync(bool p_connect) {
	Node *node = ObjectDB::get_instance<Node>(sync_id);
	if (node == nullptr) {
		return;
	}
	static const char *const signals[] = { "playing_changed", "stream_changed", "track_changed", "current_animation_changed", "animation_libraries_updated" };
	const Callable callables[] = { callable_mp(this, &SubtitlePlayer::_sync_playing_changed), callable_mp(this, &SubtitlePlayer::_sync_stream_changed), callable_mp(this, &SubtitlePlayer::_sync_track_changed), callable_mp(this, &SubtitlePlayer::_sync_animation_changed), callable_mp(this, &SubtitlePlayer::_queue_compose) };
	for (int i = 0; i < 5; i++) {
		// Each sync node has only some of them: is_connected() would report a nonexistent signal.
		if (!node->has_signal(signals[i])) {
			continue;
		}
		if (p_connect) {
			node->connect(signals[i], callables[i]);
		} else if (node->is_connected(signals[i], callables[i])) {
			node->disconnect(signals[i], callables[i]);
		}
	}
}

void SubtitlePlayer::_release_sync() {
	_connect_sync(false);
	_release_composed();
	sync_id = ObjectID();
	if (is_ready() && !Engine::get_singleton()->is_editor_hint()) {
		set_process_internal(true); // Resolves the sync node again in the next frame.
	}
}

void SubtitlePlayer::_update_source(const Ref<Resource> &p_stream) {
	Node *node = subtitle.is_null() && sync_id.is_valid() ? ObjectDB::get_instance<Node>(sync_id) : nullptr;
	if (node == nullptr) {
		return;
	}
	if (const AnimationPlayer *animation_player = Object::cast_to<AnimationPlayer>(node)) {
		_compose_animation(animation_player);
		return;
	}
	// The player's override, else the current stream (or playlist track), else a sidecar file next to the stream file.
	String path = _get_string_property(node, SNAME("subtitle_path"));
	if (path.is_empty()) {
		Ref<Resource> stream = p_stream;
		if (stream.is_null() && node->has_method(SNAME("get_current_track_stream"))) {
			stream = node->call(SNAME("get_current_track_stream"));
		}
		if (stream.is_null()) {
			stream = node->get(SNAME("stream"));
		}
		if (stream.is_valid()) {
			path = get_stream_subtitle_path(stream.ptr());
		}
	}
	if (path == source_path) {
		return;
	}
	source_path = path;
	// Through the ResourceLoader, so translation remaps apply and loaded subtitles are shared.
	playback->set_subtitle(path.is_empty() ? Ref<Subtitle>() : Ref<Subtitle>(ResourceLoader::load(path, "Subtitle")));
}

bool SubtitlePlayer::_is_sync_paused(Node *p_node) const {
	// An audio player with a paused stream, or a video that is paused while it plays (`paused` stays set after stop()).
	if (sync_paused_method.is_empty() || !bool(p_node->call(sync_paused_method))) {
		return false;
	}
	return sync_paused_method == SNAME("get_stream_paused") || bool(p_node->call(SNAME("is_playing")));
}

void SubtitlePlayer::_sync_stopped(Node *p_node) {
	playing = false;
	if (p_node != nullptr && _is_sync_paused(p_node)) {
		// Paused: the text stays. Checked every frame, since a stop while paused emits no `playing_changed`.
		set_process_internal(true);
		return;
	}
	// Stopped or finished: hide what it showed.
	playback->reset();
	if (p_node != nullptr && sync_signals) {
		set_process_internal(false); // Until `playing_changed(true)`.
	}
}

void SubtitlePlayer::_sync_playing_changed(bool p_playing) {
	if (p_playing) {
		set_process_internal(true);
		_update_source(); // Picks up a changed override; the position is read in the next frame.
	} else {
		_sync_stopped(_get_sync_node());
	}
}

void SubtitlePlayer::_sync_stream_changed(const Ref<Resource> &p_stream) {
	_update_source(p_stream);
}

void SubtitlePlayer::_sync_track_changed(int p_index, const Ref<Resource> &p_stream) {
	_update_source(p_stream);
}

void SubtitlePlayer::_sync_animation_changed(const StringName &p_name) {
	// Also emitted with an empty name when the animation stops or finishes: nothing to build then.
	if (p_name != StringName()) {
		_update_source();
	}
}

void SubtitlePlayer::_queue_compose() {
	compose_dirty = true; // Built once in the next frame, however many sources changed.
}

void SubtitlePlayer::_unwatch_composed() {
	const Callable callable = callable_mp(this, &SubtitlePlayer::_queue_compose);
	for (const Ref<Resource> &source : composed_sources) {
		source->disconnect_changed(callable);
	}
	composed_sources.clear();
	compose_dirty = false;
}

void SubtitlePlayer::_release_composed() {
	_unwatch_composed();
	if (composed.is_valid() && playback->get_subtitle() == composed) {
		playback->set_subtitle(Ref<Subtitle>());
	}
	composed.unref();
	composed_segments.clear();
}

// True if `p_shifted` is `p_source` moved to [p_start, p_end], so a rebuild can keep it.
static bool _is_shifted_segment(const Ref<SubtitleSegment> &p_shifted, const Ref<SubtitleSegment> &p_source, double p_start, double p_end) {
	return p_shifted->get_start_time() == p_start && p_shifted->get_end_time() == p_end && p_shifted->get_text() == p_source->get_text() && p_shifted->get_kind() == p_source->get_kind() && p_shifted->get_speaker() == p_source->get_speaker() && p_shifted->is_off_screen() == p_source->is_off_screen() && p_shifted->get_placement() == p_source->get_placement() && p_shifted->get_translation_context() == p_source->get_translation_context();
}

void SubtitlePlayer::_compose_animation(const AnimationPlayer *p_player) {
	_unwatch_composed();
	source_path = String();
	const StringName animation_name = p_player->get_assigned_animation();
	const Ref<Animation> animation = !animation_name.is_empty() && p_player->has_animation(animation_name) ? p_player->get_animation(animation_name) : Ref<Animation>();
	const Callable callable = callable_mp(this, &SubtitlePlayer::_queue_compose);
	const auto watch = [&](const Ref<Resource> &p_source) {
		if (!composed_sources.has(p_source)) {
			composed_sources.push_back(p_source);
			p_source->connect_changed(callable);
		}
	};
	// The segments of the previous build by text (a reloaded subtitle has new segment objects).
	HashMap<String, LocalVector<Ref<SubtitleSegment>>> previous;
	for (const Ref<SubtitleSegment> &segment : composed_segments) {
		previous[segment->get_text()].push_back(segment);
	}
	LocalVector<Ref<SubtitleSegment>> segments;
	bool auto_translate = false;
	if (animation.is_valid()) {
		watch(animation);
		for (int track = 0; track < animation->get_track_count(); track++) {
			if (animation->track_get_type(track) != Animation::TYPE_AUDIO || !animation->track_is_enabled(track)) {
				continue;
			}
			for (int key = 0; key < animation->track_get_key_count(track); key++) {
				const Ref<AudioStream> stream = animation->audio_track_get_key_stream(track, key);
				if (stream.is_null()) {
					continue;
				}
				watch(stream);
				const String path = get_stream_subtitle_path(stream.ptr());
				// Through the ResourceLoader, so translation remaps apply and loaded subtitles are shared.
				const Ref<Subtitle> source = path.is_empty() ? Ref<Subtitle>() : Ref<Subtitle>(ResourceLoader::load(path, "Subtitle"));
				if (source.is_null()) {
					continue;
				}
				watch(source);
				auto_translate = auto_translate || source->is_auto_translate();
				// Stream time `t` plays at `key_time + t - start_offset`; only the audible part [start_offset, length - end_offset] shows.
				const double start_offset = animation->audio_track_get_key_start_offset(track, key);
				const double length = stream->get_length();
				const double audible_end = length > 0.0 ? length - animation->audio_track_get_key_end_offset(track, key) : Math::INF;
				const double shift = animation->track_get_key_time(track, key) - start_offset;
				for (const Ref<SubtitleSegment> &segment : source->get_segment_list()) {
					if (segment.is_null()) {
						continue;
					}
					const double start = MAX(segment->get_start_time() + source->get_time_offset(), start_offset) + shift;
					const double end = MIN(segment->get_end_time() + source->get_time_offset(), audible_end) + shift;
					if (end <= start) {
						continue;
					}
					Ref<SubtitleSegment> shifted;
					LocalVector<Ref<SubtitleSegment>> *candidates = previous.getptr(segment->get_text());
					for (uint32_t idx = 0; candidates != nullptr && idx < candidates->size(); idx++) {
						if (_is_shifted_segment((*candidates)[idx], segment, start, end)) {
							shifted = (*candidates)[idx];
							candidates->remove_at_unordered(idx);
							break;
						}
					}
					if (shifted.is_null()) {
						shifted = segment->duplicate();
						shifted->set_start_time(start);
						shifted->set_end_time(end);
					}
					segments.push_back(shifted);
				}
			}
		}
	}
	// Unchanged: keep the subtitle as it is, so nothing flickers or ends.
	bool unchanged = composed.is_valid() && composed->is_auto_translate() == auto_translate && segments.size() == composed_segments.size();
	for (uint32_t idx = 0; unchanged && idx < segments.size(); idx++) {
		unchanged = segments[idx] == composed_segments[idx];
	}
	if (unchanged) {
		return;
	}
	if (segments.is_empty()) {
		composed.unref();
		composed_segments.clear();
		playback->set_subtitle(Ref<Subtitle>()); // The sources stay watched: an edit may add a subtitle.
		return;
	}
	composed_segments = std::move(segments);
	if (composed.is_null()) {
		composed.instantiate();
	}
	// Changed in place: the playback keeps the segments that are still there active.
	composed->set_auto_translate(auto_translate);
	composed->clear_segments();
	for (const Ref<SubtitleSegment> &segment : composed_segments) {
		composed->add_segment(segment);
	}
	playback->set_subtitle(composed);
}

void SubtitlePlayer::_advance(double p_delta) {
	if (sync_node.is_empty()) {
		if (playing) {
			position += p_delta;
			playback->update(position + time_offset);
		}
		return;
	}
	Node *node = _get_sync_node();
	if (compose_dirty) {
		compose_dirty = false; // Also when the source is not built (explicit subtitle, unresolved sync node).
		_update_source();
	}
	// A node with `playing_changed` is known to play while this processes; others are asked every frame.
	if (node != nullptr && ((sync_signals && playing) || (bool(node->call(SNAME("is_playing"))) && !_is_sync_paused(node)))) {
		playing = true;
		position = node->call(sync_position_method);
		playback->update(position + time_offset);
		return;
	}
	_sync_stopped(node);
}

void SubtitlePlayer::_segment_changed(const Ref<SubtitleSegment> &p_segment) {
	emit_signal(SNAME("segment_changed"), p_segment);
}

void SubtitlePlayer::_segment_started(const Ref<SubtitleSegment> &p_segment) {
	emit_signal(SNAME("segment_started"), p_segment);
}

void SubtitlePlayer::_segment_ended(const Ref<SubtitleSegment> &p_segment) {
	emit_signal(SNAME("segment_ended"), p_segment);
}

void SubtitlePlayer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				break;
			}
			set_process_internal(true);
			if (autoplay && sync_node.is_empty()) {
				play();
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_advance(get_process_delta_time());
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_release_sync();
		} break;
	}
}

void SubtitlePlayer::set_subtitle(const Ref<Subtitle> &p_subtitle) {
	subtitle = p_subtitle;
	source_path = String();
	_release_composed();
	playback->set_subtitle(subtitle);
	_update_source();
}

Ref<Subtitle> SubtitlePlayer::get_subtitle() const {
	return subtitle;
}

void SubtitlePlayer::set_sync_node(const NodePath &p_path) {
	if (sync_node == p_path) {
		return;
	}
	_release_sync();
	sync_node = p_path;
	playing = false;
	playback->reset();
	if (subtitle.is_null()) {
		source_path = String();
		playback->set_subtitle(Ref<Subtitle>());
	}
}

NodePath SubtitlePlayer::get_sync_node() const {
	return sync_node;
}

void SubtitlePlayer::set_time_offset(double p_offset) {
	time_offset = p_offset;
}

double SubtitlePlayer::get_time_offset() const {
	return time_offset;
}

void SubtitlePlayer::set_autoplay(bool p_enabled) {
	autoplay = p_enabled;
}

bool SubtitlePlayer::is_autoplay_enabled() const {
	return autoplay;
}

void SubtitlePlayer::play(double p_from_position) {
	ERR_FAIL_COND_MSG(!sync_node.is_empty(), "This SubtitlePlayer follows its sync node: play the sync node instead.");
	playing = true;
	position = p_from_position;
	playback->seek(position + time_offset);
}

void SubtitlePlayer::stop() {
	ERR_FAIL_COND_MSG(!sync_node.is_empty(), "This SubtitlePlayer follows its sync node: stop the sync node instead.");
	playing = false;
	position = 0.0;
	playback->reset();
}

void SubtitlePlayer::seek(double p_position) {
	ERR_FAIL_COND_MSG(!sync_node.is_empty(), "This SubtitlePlayer follows its sync node: seek the sync node instead.");
	position = p_position;
	if (playing) {
		playback->seek(position + time_offset);
	}
}

bool SubtitlePlayer::is_playing() const {
	return playing;
}

double SubtitlePlayer::get_playback_position() const {
	return position;
}

Ref<SubtitlePlayback> SubtitlePlayer::get_playback() const {
	return playback;
}

void SubtitlePlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_subtitle", "subtitle"), &SubtitlePlayer::set_subtitle);
	ClassDB::bind_method(D_METHOD("get_subtitle"), &SubtitlePlayer::get_subtitle);
	ClassDB::bind_method(D_METHOD("set_sync_node", "path"), &SubtitlePlayer::set_sync_node);
	ClassDB::bind_method(D_METHOD("get_sync_node"), &SubtitlePlayer::get_sync_node);
	ClassDB::bind_method(D_METHOD("set_time_offset", "offset"), &SubtitlePlayer::set_time_offset);
	ClassDB::bind_method(D_METHOD("get_time_offset"), &SubtitlePlayer::get_time_offset);
	ClassDB::bind_method(D_METHOD("set_autoplay", "enabled"), &SubtitlePlayer::set_autoplay);
	ClassDB::bind_method(D_METHOD("is_autoplay_enabled"), &SubtitlePlayer::is_autoplay_enabled);

	ClassDB::bind_method(D_METHOD("play", "from_position"), &SubtitlePlayer::play, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("stop"), &SubtitlePlayer::stop);
	ClassDB::bind_method(D_METHOD("seek", "position"), &SubtitlePlayer::seek);
	ClassDB::bind_method(D_METHOD("is_playing"), &SubtitlePlayer::is_playing);
	ClassDB::bind_method(D_METHOD("get_playback_position"), &SubtitlePlayer::get_playback_position);
	ClassDB::bind_method(D_METHOD("get_playback"), &SubtitlePlayer::get_playback);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "subtitle", PROPERTY_HINT_RESOURCE_TYPE, "Subtitle"), "set_subtitle", "get_subtitle");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sync_node", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D,VideoStreamPlayer,AnimationPlayer"), "set_sync_node", "get_sync_node");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_offset", PROPERTY_HINT_RANGE, "-60,60,0.001,or_less,or_greater,suffix:s"), "set_time_offset", "get_time_offset");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "is_autoplay_enabled");

	ADD_SIGNAL(MethodInfo("segment_changed", PropertyInfo(Variant::OBJECT, "segment", PROPERTY_HINT_RESOURCE_TYPE, "SubtitleSegment")));
	ADD_SIGNAL(MethodInfo("segment_started", PropertyInfo(Variant::OBJECT, "segment", PROPERTY_HINT_RESOURCE_TYPE, "SubtitleSegment")));
	ADD_SIGNAL(MethodInfo("segment_ended", PropertyInfo(Variant::OBJECT, "segment", PROPERTY_HINT_RESOURCE_TYPE, "SubtitleSegment")));
}

SubtitlePlayer::SubtitlePlayer() {
	playback.instantiate();
	playback->connect(SNAME("segment_changed"), callable_mp(this, &SubtitlePlayer::_segment_changed));
	playback->connect(SNAME("segment_started"), callable_mp(this, &SubtitlePlayer::_segment_started));
	playback->connect(SNAME("segment_ended"), callable_mp(this, &SubtitlePlayer::_segment_ended));
}
