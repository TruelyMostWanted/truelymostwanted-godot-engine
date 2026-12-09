/**************************************************************************/
/*  test_subtitle_player.cpp                                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_subtitle_player)

#include "core/io/dir_access.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "scene/animation/animation_player.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestSubtitlePlayer {

// Collects the text of every segment_changed signal ("" for none).
class ChangeLog : public Object {
public:
	Vector<String> texts;

	void on_changed(const Ref<SubtitleSegment> &p_segment) { texts.push_back(p_segment.is_valid() ? p_segment->get_text() : String()); }

	String take() {
		const String result = String("|").join(texts);
		texts.clear();
		return result;
	}
};

static Ref<SubtitleSegment> make_segment(double p_start, double p_end, const String &p_text) {
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_start_time(p_start);
	segment->set_end_time(p_end);
	segment->set_text(p_text);
	return segment;
}

// 0-1 "A", 2-4 "B".
static Ref<Subtitle> make_subtitle() {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	subtitle->add_segment(make_segment(0.0, 1.0, "A"));
	subtitle->add_segment(make_segment(2.0, 4.0, "B"));
	return subtitle;
}

TEST_CASE("[SceneTree][SubtitlePlayer] Own clock: play, process, seek back, stop") {
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	player->set_subtitle(make_subtitle());
	SceneTree::get_singleton()->get_root()->add_child(player);

	SceneTree::get_singleton()->process(1.0);
	CHECK_FALSE(player->is_playing()); // No autoplay.
	CHECK(log->take().is_empty());

	player->play(0.5);
	CHECK(player->is_playing());
	CHECK(log->take() == "A");

	SceneTree::get_singleton()->process(2.0); // 2.5
	CHECK(log->take() == "B");
	CHECK(player->get_playback_position() == doctest::Approx(2.5));

	player->seek(0.25);
	CHECK(log->take() == "A");

	player->set_time_offset(2.0); // Segments appear 2 s earlier: 0.25 + 1.0 + 2.0 = 3.25 is in B.
	SceneTree::get_singleton()->process(1.0);
	CHECK(log->take() == "B");

	player->stop();
	CHECK_FALSE(player->is_playing());
	CHECK(log->texts.size() == 1);
	CHECK(log->take().is_empty());

	memdelete(player);
	memdelete(log);
}

TEST_CASE("[SceneTree][SubtitlePlayer] Sync with an AnimationPlayer") {
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(10.0);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("talk", animation);

	Node *root = SceneTree::get_singleton()->get_root();
	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	animation_player->set_name("AnimationPlayer");
	animation_player->add_animation_library("", library);
	root->add_child(animation_player);

	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	player->set_subtitle(make_subtitle());
	root->add_child(player);
	player->set_sync_node(player->get_path_to(animation_player));

	ERR_PRINT_OFF;
	player->play(); // The sync node decides.
	ERR_PRINT_ON;
	CHECK_FALSE(player->is_playing());

	animation_player->play("talk");
	animation_player->seek(2.5, true);
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->is_playing());
	CHECK(player->get_playback_position() == doctest::Approx(2.5));
	CHECK(log->take() == "B");

	animation_player->seek(0.5, true); // Backwards.
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A");

	animation_player->stop();
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(player->is_playing());
	CHECK(log->texts.size() == 1);
	CHECK(log->take().is_empty());

	memdelete(player);
	memdelete(animation_player);
	memdelete(log);
}

TEST_CASE("[SceneTree][SubtitlePlayer] Unsupported sync node") {
	Node *root = SceneTree::get_singleton()->get_root();
	Node *other = memnew(Node);
	root->add_child(other);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	player->set_subtitle(make_subtitle());
	root->add_child(player);
	player->set_sync_node(player->get_path_to(other));

	ERR_PRINT_OFF;
	SceneTree::get_singleton()->process(1.0);
	ERR_PRINT_ON;
	CHECK_FALSE(player->is_playing());
	CHECK(player->get_playback()->get_active_segments().is_empty());

	memdelete(player);
	memdelete(other);
}

// Saves a subtitle with 0-1 "<prefix>1" and 2-60 "<prefix>2" and returns its path.
static String save_subtitle(const String &p_file, const String &p_prefix) {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	subtitle->add_segment(make_segment(0.0, 1.0, p_prefix + "1"));
	subtitle->add_segment(make_segment(2.0, 60.0, p_prefix + "2"));
	const String path = TestUtils::get_temp_path(p_file);
	CHECK(ResourceSaver::save(subtitle, path) == OK);
	return path;
}

// A silent 10 s stream with a subtitle path.
static Ref<AudioStreamWAV> make_stream(const String &p_subtitle_path) {
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	Vector<uint8_t> data;
	data.resize(10 * 44100 * 2);
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	wav->set_subtitle_path(p_subtitle_path);
	return wav;
}

// The first segment of the subtitle the player plays, "" without one.
static String get_source_text(SubtitlePlayer *p_player) {
	const Ref<Subtitle> subtitle = p_player->get_playback()->get_subtitle();
	return subtitle.is_valid() && subtitle->get_segment_count() > 0 ? subtitle->get_segment(0)->get_text() : String();
}

TEST_CASE("[SceneTree][Audio][SubtitlePlayer] Subtitle of the synced AudioStreamPlayer: play, pause, seek, stop") {
	AudioStreamPlayer *audio = memnew(AudioStreamPlayer);
	audio->set_stream(make_stream(save_subtitle("subtitle_player_sync_a.srt", "A")));
	SceneTree::get_singleton()->get_root()->add_child(audio);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	player->set_sync_node(NodePath(".."));
	audio->add_child(player);
	SIGNAL_WATCH(audio, "playing_changed");
	Array started;
	started.push_back(Array({ true }));
	Array stopped;
	stopped.push_back(Array({ false }));

	SceneTree::get_singleton()->process(0.0); // Resolves the sync node and loads its subtitle.
	CHECK(player->get_subtitle().is_null());
	CHECK(get_source_text(player) == "A1");
	CHECK_FALSE(player->is_playing());

	audio->play();
	SIGNAL_CHECK("playing_changed", started);
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->is_playing());
	CHECK(log->take() == "A1");

	audio->seek(2.5); // Stops and starts internally, without playing_changed.
	SIGNAL_CHECK_FALSE("playing_changed");
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A2");

	// Paused: the text stays.
	audio->set_stream_paused(true);
	SIGNAL_CHECK("playing_changed", stopped);
	SceneTree::get_singleton()->process(0.0);
	CHECK_FALSE(player->is_playing());
	CHECK(log->texts.is_empty());

	audio->set_stream_paused(false);
	SIGNAL_CHECK("playing_changed", started);
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->is_playing());
	CHECK(log->texts.is_empty()); // Still "A2".

	// Stopped while paused (no playing_changed): the text is hidden in the next frame.
	audio->set_stream_paused(true);
	SIGNAL_DISCARD("playing_changed");
	audio->stop();
	SIGNAL_CHECK_FALSE("playing_changed");
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->texts.size() == 1);
	CHECK(log->take().is_empty());

	audio->play();
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A1");
	SIGNAL_DISCARD("playing_changed");
	audio->stop();
	SIGNAL_CHECK("playing_changed", stopped);
	CHECK_FALSE(player->is_playing());
	CHECK(log->texts.size() == 1);
	CHECK(log->take().is_empty());

	SIGNAL_UNWATCH(audio, "playing_changed");
	memdelete(player);
	memdelete(audio);
	memdelete(log);
}

TEST_CASE("[SceneTree][Audio][SubtitlePlayer] Track change, crossfade, sidecar, player override and explicit subtitle") {
	const Ref<AudioStreamWAV> stream_a = make_stream(save_subtitle("subtitle_player_track_a.srt", "A"));
	const Ref<AudioStreamWAV> stream_b = make_stream(save_subtitle("subtitle_player_track_b.srt", "B"));
	const Ref<AudioStreamWAV> stream_c = make_stream(save_subtitle("subtitle_player_track_c.srt", "C"));
	AudioStreamPlayer *audio = memnew(AudioStreamPlayer);
	audio->set_stream(stream_a);
	SceneTree::get_singleton()->get_root()->add_child(audio);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	player->set_sync_node(NodePath(".."));
	audio->add_child(player);
	audio->play();
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A1");

	// A playlist reports its next track; its own subtitle replaces the shown one.
	audio->emit_signal(SNAME("track_changed"), 1, stream_b);
	CHECK(get_source_text(player) == "B1");
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "|B1"); // The old text ends, the new track's text starts.

	// A crossfade switches with the new stream.
	audio->crossfade_to(stream_c, 0.5f);
	CHECK(get_source_text(player) == "C1");
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "|C1");

	// Without subtitle_path: a sidecar file with the same base name next to the stream file.
	const Ref<AudioStreamWAV> voice = make_stream(String());
	(void)save_subtitle("subtitle_player_voice.srt", "V");
	voice->set_path_cache(TestUtils::get_temp_path("subtitle_player_voice.wav"));
	audio->set_stream(voice);
	CHECK(get_source_text(player) == "V1");

	// The player's override wins over the stream; it is picked up when the player starts.
	audio->set_subtitle_path(save_subtitle("subtitle_player_override.srt", "O"));
	audio->play();
	CHECK(get_source_text(player) == "O1");

	// An explicit subtitle wins over everything and stays on track changes.
	const Ref<Subtitle> explicit_subtitle = make_subtitle();
	player->set_subtitle(explicit_subtitle);
	audio->emit_signal(SNAME("track_changed"), 1, stream_b);
	CHECK(player->get_subtitle() == explicit_subtitle);
	CHECK(player->get_playback()->get_subtitle() == explicit_subtitle);

	// Cleared again: back to the player's override.
	player->set_subtitle(Ref<Subtitle>());
	CHECK(get_source_text(player) == "O1");

	memdelete(player);
	memdelete(audio);
	memdelete(log);
}

TEST_CASE("[SceneTree][Audio][SubtitlePlayer] Subtitles of the audio keys of the current animation") {
	// Track 0: A at 1 s (0-1 "A1", 2-10 "A2", the stream is 10 s). Track 1: B at 5 s, playing stream time 0.5-5.
	const Ref<AudioStreamWAV> stream_a = make_stream(save_subtitle("subtitle_player_key_a.srt", "A"));
	const Ref<AudioStreamWAV> stream_b = make_stream(save_subtitle("subtitle_player_key_b.srt", "B"));
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(20.0);
	animation->add_track(Animation::TYPE_AUDIO);
	animation->track_set_path(0, NodePath("VoiceA"));
	animation->audio_track_insert_key(0, 1.0, stream_a);
	animation->add_track(Animation::TYPE_AUDIO);
	animation->track_set_path(1, NodePath("VoiceB"));
	animation->audio_track_insert_key(1, 5.0, stream_b, 0.5, 5.0);
	Ref<Animation> silent;
	silent.instantiate();
	silent->set_length(5.0);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("cutscene", animation);
	library->add_animation("silent", silent);

	Node *root = SceneTree::get_singleton()->get_root();
	AudioStreamPlayer *voice_a = memnew(AudioStreamPlayer);
	voice_a->set_name("VoiceA");
	root->add_child(voice_a);
	AudioStreamPlayer *voice_b = memnew(AudioStreamPlayer);
	voice_b->set_name("VoiceB");
	root->add_child(voice_b);
	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	animation_player->set_name("AnimationPlayer");
	animation_player->add_animation_library("", library);
	root->add_child(animation_player);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	root->add_child(player);
	player->set_sync_node(player->get_path_to(animation_player));
	SceneTree::get_singleton()->process(0.0); // Resolves the sync node.

	// Built when the animation starts: shifted to the key times and cut to the part that plays.
	animation_player->play("cutscene");
	Ref<Subtitle> built = player->get_playback()->get_subtitle();
	REQUIRE(built.is_valid());
	REQUIRE(built->get_segment_count() == 4);
	const char *const texts[] = { "A1", "A2", "B1", "B2" };
	const double times[][2] = { { 1.0, 2.0 }, { 3.0, 11.0 }, { 5.0, 5.5 }, { 6.5, 9.5 } };
	for (int idx = 0; idx < 4; idx++) {
		CHECK(built->get_segment(idx)->get_text() == texts[idx]);
		CHECK(built->get_segment(idx)->get_start_time() == doctest::Approx(times[idx][0]));
		CHECK(built->get_segment(idx)->get_end_time() == doctest::Approx(times[idx][1]));
	}

	// Seek: two keys overlap, the later one is the current segment.
	animation_player->seek(7.0, true);
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->get_playback()->get_active_segments().size() == 2);
	CHECK(log->take() == "B2");
	animation_player->seek(1.5, true); // Backwards.
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A1");

	// Speed: the position is read every frame.
	animation_player->set_speed_scale(2.0);
	SceneTree::get_singleton()->process(1.0);
	CHECK(player->get_playback_position() == doctest::Approx(3.5));
	CHECK(log->take() == "A2");

	// An edit of the animation builds the subtitle again in the next frame.
	animation->track_set_enabled(1, false);
	SceneTree::get_singleton()->process(0.0);
	built = player->get_playback()->get_subtitle();
	REQUIRE(built.is_valid());
	CHECK(built->get_segment_count() == 2);

	// An animation without subtitled audio keys has no subtitle.
	animation_player->play("silent");
	CHECK(player->get_playback()->get_subtitle().is_null());

	// An explicit subtitle wins and plays at the animation position.
	const Ref<Subtitle> explicit_subtitle = make_subtitle();
	player->set_subtitle(explicit_subtitle);
	animation_player->play("cutscene");
	CHECK(player->get_playback()->get_subtitle() == explicit_subtitle);

	memdelete(player);
	memdelete(animation_player);
	memdelete(voice_b);
	memdelete(voice_a);
	memdelete(log);
}

TEST_CASE("[SceneTree][Audio][SubtitlePlayer] A rebuild keeps the active segments; a stop builds nothing") {
	// Track 0: A at 1 s (1-2 "A1", 3-11 "A2").
	const Ref<AudioStreamWAV> stream_a = make_stream(save_subtitle("subtitle_player_rebuild_a.srt", "A"));
	const Ref<AudioStreamWAV> stream_b = make_stream(save_subtitle("subtitle_player_rebuild_b.srt", "B"));
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(20.0);
	animation->add_track(Animation::TYPE_AUDIO);
	animation->track_set_path(0, NodePath("Voice"));
	animation->audio_track_insert_key(0, 1.0, stream_a);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("cutscene", animation);

	Node *root = SceneTree::get_singleton()->get_root();
	AudioStreamPlayer *voice = memnew(AudioStreamPlayer);
	voice->set_name("Voice");
	root->add_child(voice);
	AnimationPlayer *animation_player = memnew(AnimationPlayer);
	animation_player->add_animation_library("", library);
	root->add_child(animation_player);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	ChangeLog *log = memnew(ChangeLog);
	player->connect("segment_changed", callable_mp(log, &ChangeLog::on_changed));
	root->add_child(player);
	player->set_sync_node(player->get_path_to(animation_player));
	SceneTree::get_singleton()->process(0.0); // Resolves the sync node.

	animation_player->play("cutscene");
	animation_player->seek(1.5, true);
	SceneTree::get_singleton()->process(0.0);
	CHECK(log->take() == "A1");
	const Ref<Subtitle> built = player->get_playback()->get_subtitle();
	REQUIRE(built.is_valid());
	const Ref<SubtitleSegment> a1 = built->get_segment(0);

	// An edit that changes no segment keeps the subtitle as it is.
	animation->add_track(Animation::TYPE_VALUE);
	animation->track_set_path(1, NodePath("Voice:volume_db"));
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->get_playback()->get_subtitle() == built);
	CHECK(built->get_segment_count() == 2);
	CHECK(built->get_segment(0) == a1);
	CHECK(log->take().is_empty());

	// A new key: the subtitle changes in place, A1 stays active, B1 starts over it.
	animation->add_track(Animation::TYPE_AUDIO);
	animation->track_set_path(2, NodePath("Voice"));
	animation->audio_track_insert_key(2, 1.2, stream_b);
	SceneTree::get_singleton()->process(0.0);
	CHECK(player->get_playback()->get_subtitle() == built);
	CHECK(built->get_segment_count() == 4);
	const TypedArray<SubtitleSegment> active = player->get_playback()->get_active_segments();
	REQUIRE(active.size() == 2);
	CHECK(Ref<SubtitleSegment>(active[0]) == a1);
	CHECK(Ref<SubtitleSegment>(active[1])->get_text() == "B1");
	CHECK(log->take() == "B1");

	// A stop builds nothing; playing the animation again keeps the same segments.
	animation_player->stop();
	CHECK(built->get_segment(0) == a1);
	animation_player->play("cutscene");
	CHECK(player->get_playback()->get_subtitle() == built);
	CHECK(built->get_segment(0) == a1);

	memdelete(player);
	memdelete(animation_player);
	memdelete(voice);
	memdelete(log);
}

TEST_CASE("[SceneTree][Audio][SubtitlePlayer] VideoStreamPlayer: a stream change switches the subtitle") {
	Ref<VideoStream> video_a;
	video_a.instantiate();
	video_a->set_subtitle_path(save_subtitle("subtitle_player_video_a.srt", "VA"));
	Ref<VideoStream> video_b;
	video_b.instantiate();
	video_b->set_subtitle_path(save_subtitle("subtitle_player_video_b.srt", "VB"));
	VideoStreamPlayer *video = memnew(VideoStreamPlayer);
	ERR_PRINT_OFF; // The base VideoStream has no playback.
	video->set_stream(video_a);
	ERR_PRINT_ON;
	SceneTree::get_singleton()->get_root()->add_child(video);
	SubtitlePlayer *player = memnew(SubtitlePlayer);
	player->set_sync_node(NodePath(".."));
	video->add_child(player);
	SceneTree::get_singleton()->process(0.0); // Resolves the sync node.
	CHECK(get_source_text(player) == "VA1");

	ERR_PRINT_OFF;
	video->set_stream(video_b); // `stream_changed`
	ERR_PRINT_ON;
	CHECK(get_source_text(player) == "VB1");

	memdelete(video);
}

TEST_CASE("[SubtitlePlayer] Subtitle path of a stream") {
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	CHECK(SubtitlePlayer::get_stream_subtitle_path(stream.ptr()).is_empty()); // Built in, no subtitle_path.
	const String sidecar = save_subtitle("subtitle_player_rule.srt", "R");
	stream->set_path_cache(TestUtils::get_temp_path("subtitle_player_rule.wav"));
	CHECK(SubtitlePlayer::get_stream_subtitle_path(stream.ptr()) == sidecar);
	stream->set_subtitle_path("res://override.srt"); // Wins over the sidecar.
	CHECK(SubtitlePlayer::get_stream_subtitle_path(stream.ptr()) == "res://override.srt");
}

TEST_CASE("[SubtitlePlayer] Where a new subtitle of a stream is saved") {
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	CHECK(SubtitlePlayer::get_stream_sidecar_path(stream.ptr()).is_empty()); // Built in: no file to sit next to.
	// No subtitle yet: `.srt` next to the stream, the first file get_stream_subtitle_path() looks for.
	DirAccess::remove_absolute(TestUtils::get_temp_path("subtitle_player_new_voice.vtt")); // From an earlier run.
	stream->set_path_cache(TestUtils::get_temp_path("subtitle_player_new_voice.wav"));
	CHECK(SubtitlePlayer::get_stream_subtitle_path(stream.ptr()).is_empty());
	CHECK(SubtitlePlayer::get_stream_sidecar_path(stream.ptr()) == TestUtils::get_temp_path("subtitle_player_new_voice.srt"));
	// An existing sidecar (also .vtt) and the stream's own subtitle_path are kept.
	const String vtt = save_subtitle("subtitle_player_new_voice.vtt", "V");
	CHECK(SubtitlePlayer::get_stream_sidecar_path(stream.ptr()) == vtt);
	stream->set_subtitle_path("res://voices/override.srt");
	CHECK(SubtitlePlayer::get_stream_sidecar_path(stream.ptr()) == "res://voices/override.srt");
}

} // namespace TestSubtitlePlayer
