/**************************************************************************/
/*  test_subtitles_dock.cpp                                               */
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

TEST_FORCE_LINK(test_subtitles_dock)

#ifdef TOOLS_ENABLED

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "editor/audio/animation_subtitle_strip.h"
#include "editor/audio/subtitle_segment_panel.h"
#include "editor/audio/subtitles_dock.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/text_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/cutscene.h"
#include "scene/scene_string_names.h"
#include "servers/subtitle/dialogue_speaker.h"
#include "servers/subtitle/subtitle_server.h"
#include "servers/tts/tts_persona.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For flow_graph.

#ifdef MODULE_FLOW_GRAPH_ENABLED
#include "modules/flow_graph/dialogue/dialogue_nodes.h"
#endif

namespace TestSubtitlesDock {

TEST_CASE("[SubtitlesDock] Silence edges for snapping") {
	// 10 ms windows: silence, speech from 0.03 s to 0.07 s, silence.
	const Vector<float> levels = { 0.0f, 0.01f, 0.0f, 0.5f, 0.8f, 0.6f, 0.4f, 0.0f, 0.02f, 0.0f };
	double time = -1.0;
	// Speech starts at 0.03 s, stops at 0.07 s.
	CHECK(SubtitlesDock::find_silence_edge(levels, 0.01, 0.045, 0.02, true, 0.1f, time));
	CHECK(time == doctest::Approx(0.03));
	CHECK(SubtitlesDock::find_silence_edge(levels, 0.01, 0.055, 0.02, false, 0.1f, time));
	CHECK(time == doctest::Approx(0.07));
	// Exactly on the edge.
	CHECK(SubtitlesDock::find_silence_edge(levels, 0.01, 0.03, 0.001, true, 0.1f, time));
	CHECK(time == doctest::Approx(0.03));
	// Out of reach, or the wrong direction within reach.
	CHECK_FALSE(SubtitlesDock::find_silence_edge(levels, 0.01, 0.0, 0.015, true, 0.1f, time));
	CHECK_FALSE(SubtitlesDock::find_silence_edge(levels, 0.01, 0.02, 0.015, false, 0.1f, time));
	// Below the threshold, the small bumps are no speech.
	CHECK_FALSE(SubtitlesDock::find_silence_edge(levels, 0.01, 0.085, 0.01, true, 0.1f, time));
	CHECK_FALSE(SubtitlesDock::find_silence_edge(Vector<float>(), 0.01, 1.0, 1.0, true, 0.1f, time));
}

TEST_CASE("[SubtitlesDock] Signed times for Shift All Segments") {
	double seconds = 0.0;
	CHECK(SubtitlesDock::parse_signed_time("1.5", seconds));
	CHECK(seconds == 1.5);
	CHECK(SubtitlesDock::parse_signed_time("-1.5", seconds));
	CHECK(seconds == -1.5);
	CHECK(SubtitlesDock::parse_signed_time(" - 0:01.250 ", seconds));
	CHECK(seconds == doctest::Approx(-1.25));
	CHECK(SubtitlesDock::parse_signed_time("+1:00:00.000", seconds));
	CHECK(seconds == 3600.0);
	CHECK_FALSE(SubtitlesDock::parse_signed_time("-", seconds));
	CHECK_FALSE(SubtitlesDock::parse_signed_time("soon", seconds));
}

static Ref<SubtitleSegment> make_segment(double p_start, double p_end, const String &p_text, const StringName &p_speaker) {
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_start_time(p_start);
	segment->set_end_time(p_end);
	segment->set_text(p_text);
	segment->set_speaker(p_speaker);
	return segment;
}

TEST_CASE("[SubtitlesDock] Automatic timeline length without a stream") {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	CHECK(SubtitlesDock::get_auto_length(Ref<Subtitle>()) == 30.0);
	CHECK(SubtitlesDock::get_auto_length(subtitle) == 30.0);
	subtitle->add_segment(make_segment(1.0, 20.0, "Short", StringName()));
	CHECK(SubtitlesDock::get_auto_length(subtitle) == 30.0); // At least 30 seconds.
	subtitle->add_segment(make_segment(90.0, 100.0, "Late", StringName()));
	CHECK(SubtitlesDock::get_auto_length(subtitle) == 105.0); // The last end and room to spot new segments.
	// A line or cutscene fits its own length: a 7 second speech estimate is not shown over 30 seconds.
	CHECK(SubtitlesDock::get_auto_length(Ref<Subtitle>(), true) == 5.0);
	CHECK(SubtitlesDock::get_auto_length(subtitle, true) == 102.0);
}

TEST_CASE("[SubtitlesDock][SceneTree] Segment panel shows the selected segment and follows edits made elsewhere") {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	subtitle->set_time_offset(1.0);
	const Ref<SubtitleSegment> hello = make_segment(0.0, 2.0, "Hello", "anna");
	const Ref<SubtitleSegment> hi = make_segment(3.0, 5.0, "Hi", "ben");
	const Ref<SubtitleSegment> bye = make_segment(6.0, 8.0, "Bye", "anna");
	subtitle->add_segment(hello);
	subtitle->add_segment(hi);
	subtitle->add_segment(bye);

	SubtitleSegmentPanel *panel = memnew(SubtitleSegmentPanel);
	const TextEdit *text = Object::cast_to<TextEdit>(panel->find_child("Text", true, false));
	const LineEdit *speaker = Object::cast_to<LineEdit>(panel->find_child("Speaker", true, false));
	const LineEdit *start = Object::cast_to<LineEdit>(panel->find_child("Start", true, false));
	const OptionButton *kind = Object::cast_to<OptionButton>(panel->find_child("Kind", true, false));
	REQUIRE(text != nullptr);
	REQUIRE(speaker != nullptr);
	REQUIRE(start != nullptr);
	REQUIRE(kind != nullptr);

	// Selected in the timeline or the table: the dock passes the index.
	panel->edit(subtitle, 1);
	CHECK(panel->get_segment() == hi);
	CHECK(panel->get_segment_index() == 1);
	CHECK(text->get_text() == "Hi");
	CHECK(speaker->get_text() == "ben");
	CHECK(start->get_text() == "0:04.000"); // Stream time: with the time offset, as on the timeline.

	// Edits in the table, on the timeline, in the Inspector or by undo show at once.
	hi->set_text("Hi there");
	CHECK(text->get_text() == "Hi there");
	hi->set_kind(SubtitleSegment::KIND_SOUND);
	CHECK(kind->get_selected_id() == SubtitleSegment::KIND_SOUND);
	hi->set_start_time(3.5);
	CHECK(start->get_text() == "0:04.500");

	// The segments replaced (undo of an added segment, a split): the shown segment is found again.
	TypedArray<SubtitleSegment> segments;
	segments.push_back(make_segment(0.0, 0.5, "New", StringName()));
	segments.push_back(hello);
	segments.push_back(hi);
	segments.push_back(bye);
	subtitle->set_segments(segments);
	CHECK(panel->get_segment() == hi);
	CHECK(panel->get_segment_index() == 2);

	// The shown segment removed: the one at its index, or none.
	subtitle->remove_segment(2);
	CHECK(panel->get_segment() == bye);
	subtitle->remove_segment(2);
	CHECK(panel->get_segment().is_null());
	CHECK(panel->get_segment_index() == -1);

	panel->edit(subtitle, 0);
	CHECK(text->get_text() == "New");
	panel->edit(Ref<Subtitle>(), 0);
	CHECK(panel->get_segment().is_null());

	memdelete(panel);
}

TEST_CASE("[SubtitlesDock][SceneTree] Segment panel applies typed fields to the segment they were typed for") {
	// Without the editor's undo history the panel sets the values directly; the undo steps are checked by the
	// editor playtest.
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	const Ref<SubtitleSegment> hello = make_segment(0.0, 2.0, "Hello", "anna");
	const Ref<SubtitleSegment> hi = make_segment(3.0, 5.0, "Hi", "ben");
	subtitle->add_segment(hello);
	subtitle->add_segment(hi);

	SubtitleSegmentPanel *panel = memnew(SubtitleSegmentPanel);
	TextEdit *text = Object::cast_to<TextEdit>(panel->find_child("Text", true, false));
	LineEdit *speaker = Object::cast_to<LineEdit>(panel->find_child("Speaker", true, false));
	LineEdit *start = Object::cast_to<LineEdit>(panel->find_child("Start", true, false));
	LineEdit *end = Object::cast_to<LineEdit>(panel->find_child("End", true, false));
	REQUIRE(text != nullptr);
	REQUIRE(speaker != nullptr);
	REQUIRE(start != nullptr);
	REQUIRE(end != nullptr);
	panel->edit(subtitle, 1);

	// The text is applied while typing.
	text->set_text("Hi there");
	text->emit_signal(SceneStringName(text_changed));
	CHECK(hi->get_text() == "Hi there");

	// Speaker and times typed but not submitted go to the segment shown before a selection change.
	speaker->set_text("carl");
	start->set_text("3.5");
	panel->edit(subtitle, 0);
	CHECK(hi->get_speaker() == StringName("carl"));
	CHECK(hi->get_start_time() == doctest::Approx(3.5));
	CHECK(hello->get_speaker() == StringName("anna"));
	CHECK(speaker->get_text() == "anna");

	// An end not after the start is not applied (as on the timeline), nor a text that is no time.
	end->set_text("0:00.000");
	panel->commit_pending();
	CHECK(hello->get_end_time() == 2.0);
	CHECK(end->get_text() == "0:02.000");
	start->set_text("soon");
	panel->commit_pending();
	CHECK(hello->get_start_time() == 0.0);
	CHECK(start->get_text() == "0:00.000");

	// Start and end typed together are checked together.
	start->set_text("2.5");
	end->set_text("2.8");
	panel->commit_pending();
	CHECK(hello->get_start_time() == doctest::Approx(2.5));
	CHECK(hello->get_end_time() == doctest::Approx(2.8));

	// Unchanged fields change nothing: a shown time is not rounded again.
	hi->set_end_time(5.0004);
	panel->edit(subtitle, 1);
	panel->commit_pending();
	CHECK(hi->get_end_time() == 5.0004);

	memdelete(panel);
}

TEST_CASE("[SubtitlesDock][SceneTree] Animation dock strip caches each key stream until a source changes") {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_end_time(1.0);
	segment->set_text("Hi");
	subtitle->add_segment(segment);
	const String path = TestUtils::get_temp_path("animation_subtitle_strip.srt");
	REQUIRE(ResourceSaver::save(subtitle, path) == OK);
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_subtitle_path(path);
	Ref<AudioStreamWAV> hidden;
	hidden.instantiate();
	hidden->set_subtitle_path(path);
	Ref<Animation> animation;
	animation.instantiate();
	Control *control = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(control);
	Ref<AnimationSubtitleStrip> strip;
	strip.instantiate();

	CHECK(strip->get_key_subtitle(animation, stream).is_valid());
	strip->draw_key(control, animation, hidden, 0.0, 10.0, Rect2(0, 0, 0, 20), 0.0, 10.0); // Not visible: returns before drawing.
	CHECK(strip->is_cached(stream));
	CHECK_FALSE(strip->is_cached(hidden)); // Culled before its subtitle is looked up.

	// An edit of the subtitle (the instance the strip loaded) drops the cache.
	CHECK(strip->get_key_subtitle(animation, stream)->get_segment(0)->get_text() == "Hi");
	const Ref<Subtitle> loaded = ResourceLoader::load(path, "Subtitle");
	REQUIRE(loaded.is_valid());
	loaded->get_segment(0)->set_text("Hello");
	CHECK_FALSE(strip->is_cached(stream));

	// So does an edit of the animation or of the stream.
	strip->get_key_subtitle(animation, stream);
	CHECK(strip->is_cached(stream));
	animation->set_length(2.0);
	CHECK_FALSE(strip->is_cached(stream));
	strip->get_key_subtitle(animation, stream);
	stream->emit_changed();
	CHECK_FALSE(strip->is_cached(stream));

	memdelete(control);
}

TEST_CASE("[SubtitlesDock] Video cutscenes are timing sources, scene cutscenes are not") {
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	CHECK_FALSE(SubtitlesDock::is_timing_source(cutscene.ptr())); // SOURCE_NONE.
	cutscene->set_scene_path("res://door.tscn");
	CHECK_FALSE(SubtitlesDock::is_timing_source(cutscene.ptr())); // Its subtitles are the audio keys.
	CHECK_FALSE(SubtitlesDock::can_edit(cutscene.ptr()));
	cutscene->set_scene_path(String());
	cutscene->set_video_path("res://ending.ogv");
	CHECK(SubtitlesDock::is_timing_source(cutscene.ptr()));
	CHECK(SubtitlesDock::can_edit(cutscene.ptr()));
	CHECK_FALSE(SubtitlesDock::is_timing_source(nullptr));

	// A video starts from an empty subtitle: its segments are spotted against the picture.
	const Ref<Subtitle> empty = SubtitlesDock::make_source_subtitle(cutscene.ptr(), Ref<Resource>());
	REQUIRE(empty.is_valid());
	CHECK(empty->get_segment_count() == 0);
	cutscene->set_video_path(String());
	CHECK(SubtitlesDock::load_source_media(cutscene.ptr()).is_null());
}

#ifdef MODULE_FLOW_GRAPH_ENABLED
// [Audio]: AudioStreamWAV::set_data() locks the AudioServer, so the case needs one (like the AudioStreamWAV tests).
TEST_CASE("[SubtitlesDock][Audio] Dialogue lines with a voice start from the line text") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_speaker("anna");
	line->set_text("Ready?");
	CHECK_FALSE(SubtitlesDock::is_timing_source(line.ptr())); // No voice: nothing to time against.

	Ref<AudioStreamWAV> voice;
	voice.instantiate();
	Vector<uint8_t> voice_data;
	voice_data.resize(4410);
	memset(voice_data.ptrw(), 0, voice_data.size());
	voice->set_data(voice_data); // A .wav file needs samples.
	const String voice_path = TestUtils::get_temp_path("subtitles_dock_line_voice.wav");
	REQUIRE(ResourceSaver::save(voice, voice_path) == OK);
	line->set_voice_path(voice_path);
	CHECK(SubtitlesDock::is_timing_source(line.ptr()));
	CHECK(SubtitlesDock::can_edit(line.ptr()));
	const Ref<AudioStream> media = SubtitlesDock::load_source_media(line.ptr());
	REQUIRE(media.is_valid());
	CHECK(media->get_path() == voice_path);
	// Saved next to the voice, where SubtitlePlayer finds it.
	CHECK(SubtitlePlayer::get_stream_sidecar_path(media.ptr()) == voice_path.get_basename() + ".srt");

	// One segment with speaker and text, as long as the voice (4410 samples at 44100 Hz).
	const Ref<Subtitle> subtitle = SubtitlesDock::make_source_subtitle(line.ptr(), media);
	REQUIRE(subtitle.is_valid());
	REQUIRE(subtitle->get_segment_count() == 1);
	const Ref<SubtitleSegment> segment = subtitle->get_segment(0);
	CHECK(segment->get_text() == "Ready?");
	CHECK(segment->get_speaker() == StringName("anna"));
	CHECK(segment->get_start_time() == 0.0);
	CHECK(segment->get_end_time() == doctest::Approx(0.1));

	// A voice without samples has no length, so the reading time is used (at least 1 s).
	Ref<AudioStreamWAV> empty_voice;
	empty_voice.instantiate();
	CHECK(SubtitlesDock::make_source_subtitle(line.ptr(), empty_voice)->get_segment(0)->get_end_time() == doctest::Approx(1.0));
	line->set_text(String("Long line. ").repeat(4)); // 44 characters at 15 per second.
	CHECK(SubtitlesDock::make_source_subtitle(line.ptr(), empty_voice)->get_segment(0)->get_end_time() == doctest::Approx(44.0 / 15.0));
}

static SubtitlesDock *make_dock() {
	// The zoom widget of the timeline takes this shortcut from the canvas item editor.
	ED_SHORTCUT("canvas_item_editor/zoom_100_percent", "Zoom Reset", KeyModifierMask::CMD_OR_CTRL | Key::KEY_0);
	return memnew(SubtitlesDock);
}

static void free_dock(SubtitlesDock *p_dock) {
	memdelete(p_dock);
	MessageQueue::get_singleton()->flush(); // The updates the dock queued for itself.
	// The dock's shortcut commands created the command palette, which the EditorNode owns in the editor.
	memdelete(EditorCommandPalette::get_singleton());
}

// The tests below use lines without a loaded media file: the stream picker of the dock needs the EditorNode for a
// loaded stream. The first save to the sidecar is covered by the editor playtest (pt_487).
TEST_CASE("[SubtitlesDock][SceneTree][Editor][Audio] A TTS line has no file to save, the Inspector changes follow") {
	Ref<TTSPersona> persona;
	persona.instantiate();
	Ref<DialogueSpeaker> anna;
	anna.instantiate();
	anna->set_id("anna");
	anna->set_tts_persona(persona);
	Ref<DialogueSpeakers> speakers;
	speakers.instantiate();
	speakers->add_speaker(anna);
	const Ref<DialogueSpeakers> previous = SubtitleServer::get_singleton()->get_speakers();
	SubtitleServer::get_singleton()->set_speakers(speakers);

	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_speaker("anna");
	line->set_text("Hello there");
	REQUIRE(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_TTS);

	SubtitlesDock *dock = make_dock();
	dock->edit(line);
	REQUIRE(dock->get_subtitle().is_valid());
	CHECK(dock->get_subtitle()->get_segment_count() == 1);
	CHECK(dock->is_tts_line());
	CHECK_FALSE(dock->is_save_enabled());
	CHECK(dock->get_file_text() == "Line Text (Text to Speech)");

	// Changes of a subtitle built from the line are not unsaved work: it is built again from the line.
	dock->get_subtitle()->set_time_offset(0.5);
	CHECK(dock->get_unsaved_status().is_empty());

	// The text of the line in the Inspector: the subtitle follows while it has no changes of its own.
	dock->get_subtitle()->set_edited(false);
	line->set_text("Go!");
	CHECK(dock->get_subtitle()->get_segment(0)->get_text() == "Go!");
	CHECK(dock->is_tts_line());

	// A recorded line whose file is missing is not a TTS line: nothing to speak, no file to sit next to.
	line->set_voice_path("res://missing_voice.ogg"); // Not loaded: no errors for a missing file.
	CHECK_FALSE(dock->is_tts_line());
	CHECK_FALSE(dock->is_save_enabled());
	CHECK(dock->get_missing_media_path() == "res://missing_voice.ogg");
	CHECK_FALSE(dock->is_editing_enabled()); // Nothing to time against.
	CHECK_FALSE(dock->is_play_enabled());
	CHECK(dock->get_file_text().begins_with("New subtitle for "));
	CHECK(dock->get_status_text().contains("missing_voice.srt")); // Where it would be saved.

	// The recording is removed again: back to the TTS line.
	line->set_voice_path(String());
	CHECK(dock->is_tts_line());
	CHECK_FALSE(dock->is_save_enabled());
	CHECK(dock->is_editing_enabled());

	// Without a voice the dock has nothing to time the line against.
	line->set_speaker(StringName());
	CHECK_FALSE(dock->is_tts_line());
	CHECK(dock->get_subtitle().is_null());

	free_dock(dock);
	SubtitleServer::get_singleton()->set_speakers(previous);
}

TEST_CASE("[SubtitlesDock][SceneTree][Editor][Audio] A line without a voice opens its subtitle_path file") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("Over there!");
	REQUIRE(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_NONE);
	CHECK_FALSE(SubtitlesDock::can_edit(line.ptr())); // No voice, no subtitle file: nothing to edit.

	line->set_subtitle_path("res://missing_line_subtitle.vtt"); // Not loaded: no errors for a missing file.
	CHECK(SubtitlesDock::get_line_subtitle_path(line.ptr()).is_empty());
	CHECK_FALSE(SubtitlesDock::can_edit(line.ptr()));

	Ref<Subtitle> file;
	file.instantiate();
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_start_time(0.0);
	segment->set_end_time(1.5);
	segment->set_text("Over there!");
	file->add_segment(segment);
	const String path = TestUtils::get_temp_path("subtitles_dock_line_subtitle.srt");
	REQUIRE(ResourceSaver::save(file, path) == OK);
	line->set_subtitle_path(path);
	CHECK(SubtitlesDock::get_line_subtitle_path(line.ptr()) == path);
	CHECK(SubtitlesDock::can_edit(line.ptr()));
	CHECK_FALSE(SubtitlesDock::is_timing_source(line.ptr())); // The file is edited, not the line.

	SubtitlesDock *dock = make_dock();
	dock->edit(line);
	REQUIRE(dock->get_subtitle().is_valid());
	REQUIRE(dock->get_subtitle()->get_segment_count() == 1);
	CHECK(dock->get_subtitle()->get_segment(0)->get_end_time() == doctest::Approx(1.5));
	CHECK_FALSE(dock->is_tts_line());
	CHECK(dock->get_missing_media_path().is_empty());
	CHECK(dock->is_editing_enabled());

	// The same line again keeps the file.
	const Ref<Subtitle> opened = dock->get_subtitle();
	dock->edit(line);
	CHECK(dock->get_subtitle() == opened);

	free_dock(dock);
}

TEST_CASE("[SubtitlesDock][SceneTree][Editor][Audio] A TTS line with a subtitle_path opens the file, not its text") {
	Ref<TTSPersona> persona;
	persona.instantiate();
	Ref<DialogueSpeaker> anna;
	anna.instantiate();
	anna->set_id("anna");
	anna->set_tts_persona(persona);
	Ref<DialogueSpeakers> speakers;
	speakers.instantiate();
	speakers->add_speaker(anna);
	const Ref<DialogueSpeakers> previous = SubtitleServer::get_singleton()->get_speakers();
	SubtitleServer::get_singleton()->set_speakers(speakers);

	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_speaker("anna");
	line->set_text("Line text");
	REQUIRE(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_TTS);

	Ref<Subtitle> file;
	file.instantiate();
	for (int i = 0; i < 2; i++) {
		Ref<SubtitleSegment> segment;
		segment.instantiate();
		segment->set_start_time(i * 1.0);
		segment->set_end_time(i * 1.0 + 1.0);
		segment->set_text(i == 0 ? "From the file" : "Second segment");
		file->add_segment(segment);
	}
	const String path = TestUtils::get_temp_path("subtitles_dock_tts_line_subtitle.srt");
	REQUIRE(ResourceSaver::save(file, path) == OK);
	line->set_subtitle_path(path);
	CHECK(SubtitlesDock::get_line_subtitle_path(line.ptr()) == path);
	CHECK(SubtitlesDock::can_edit(line.ptr()));

	SubtitlesDock *dock = make_dock();
	dock->edit(line);
	REQUIRE(dock->get_subtitle().is_valid());
	REQUIRE(dock->get_subtitle()->get_segment_count() == 2); // The file, not the line text as one segment.
	CHECK(dock->get_subtitle()->get_segment(0)->get_text() == "From the file");
	CHECK_FALSE(dock->is_tts_line());
	CHECK(dock->is_save_enabled()); // The file is saved like a Subtitle resource.

	free_dock(dock);
	SubtitleServer::get_singleton()->set_speakers(previous);
}

TEST_CASE("[SubtitlesDock][SceneTree][Editor][Audio] A video cutscene whose file is missing says so") {
	Ref<Cutscene> cutscene;
	cutscene.instantiate();
	cutscene->set_video_path("res://missing_ending.ogv");

	SubtitlesDock *dock = make_dock();
	dock->edit(cutscene); // No loader errors for the missing file.
	REQUIRE(dock->get_subtitle().is_valid());
	CHECK(dock->get_subtitle()->get_segment_count() == 0);
	CHECK_FALSE(dock->is_tts_line());
	CHECK_FALSE(dock->is_save_enabled());
	CHECK(dock->get_missing_media_path() == "res://missing_ending.ogv");
	CHECK_FALSE(dock->is_editing_enabled());
	CHECK(dock->get_status_text().contains("missing_ending.srt"));
	CHECK_FALSE(dock->is_play_enabled());

	// The video path changed in the Inspector: still missing, but the dock follows the new path.
	cutscene->set_video_path("res://missing_other.ogv");
	CHECK(dock->get_missing_media_path() == "res://missing_other.ogv");

	free_dock(dock);
}
#endif // MODULE_FLOW_GRAPH_ENABLED

} // namespace TestSubtitlesDock

#endif // TOOLS_ENABLED
