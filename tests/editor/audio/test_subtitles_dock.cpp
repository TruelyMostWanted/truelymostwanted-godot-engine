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
#include "editor/audio/animation_subtitle_strip.h"
#include "editor/audio/subtitle_segment_panel.h"
#include "editor/audio/subtitles_dock.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/text_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/scene_string_names.h"
#include "tests/test_utils.h"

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

	ERR_PRINT_OFF; // Drawing outside of `draw` is refused; the cache is filled anyway.
	strip->draw_key(control, animation, stream, 0.0, 10.0, Rect2(0, 0, 100, 20), 0.0, 10.0);
	strip->draw_key(control, animation, hidden, 0.0, 10.0, Rect2(0, 0, 0, 20), 0.0, 10.0); // Not visible.
	ERR_PRINT_ON;
	CHECK(strip->is_cached(stream));
	CHECK_FALSE(strip->is_cached(hidden)); // Culled before its subtitle is looked up.

	// An edit of the subtitle (the instance the strip loaded) drops the cache.
	const Ref<Subtitle> loaded = ResourceLoader::load(path, "Subtitle");
	REQUIRE(loaded.is_valid());
	loaded->get_segment(0)->set_text("Hello");
	CHECK_FALSE(strip->is_cached(stream));

	// So does an edit of the animation or of the stream.
	ERR_PRINT_OFF;
	strip->draw_key(control, animation, stream, 0.0, 10.0, Rect2(0, 0, 100, 20), 0.0, 10.0);
	ERR_PRINT_ON;
	CHECK(strip->is_cached(stream));
	animation->set_length(2.0);
	CHECK_FALSE(strip->is_cached(stream));
	ERR_PRINT_OFF;
	strip->draw_key(control, animation, stream, 0.0, 10.0, Rect2(0, 0, 100, 20), 0.0, 10.0);
	ERR_PRINT_ON;
	stream->emit_changed();
	CHECK_FALSE(strip->is_cached(stream));

	memdelete(control);
}

} // namespace TestSubtitlesDock

#endif // TOOLS_ENABLED
