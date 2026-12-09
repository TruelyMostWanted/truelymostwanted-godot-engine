/**************************************************************************/
/*  test_flow_graph_dialogue.h                                            */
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

#include "../dialogue/dialogue_nodes.h"
#include "../flow_graph_player.h"

#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/string/text_insertion_server.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/subtitle/subtitle_server.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/translations/resource_translation_parser_plugin.h"
#endif

namespace TestFlowGraphDialogue {

[[maybe_unused]] static Ref<DialogueOption> make_option(const StringName &p_port, const String &p_text, const String &p_condition = String(), bool p_once = false) {
	Ref<DialogueOption> option;
	option.instantiate();
	option->set_port(p_port);
	option->set_text(p_text);
	option->set_condition(p_condition);
	option->set_once(p_once);
	return option;
}

// Saves a short silent WAV as a .tres file and returns its path.
[[maybe_unused]] static String save_voice(const String &p_file) {
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	Vector<uint8_t> data;
	data.resize(4410 * 2);
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	const String path = TestUtils::get_temp_path(p_file);
	CHECK(ResourceSaver::save(wav, path) == OK);
	return path;
}

// Start -> Line -> Choice [buy (gold >= 10) -> End "bought", chat (once) -> News line -> back to Choice, bye -> End "bye"].
[[maybe_unused]] static Ref<FlowGraph> make_shop_graph(int &r_line, int &r_choice) {
	Ref<FlowGraph> graph;
	graph.instantiate();
	Ref<FlowVariable> gold;
	gold.instantiate();
	gold->set_variable_name("gold");
	gold->set_default_value(5);
	TypedArray<FlowVariable> variables;
	variables.push_back(gold);
	graph->set_variables(variables);

	const int start = graph->add_node(memnew(FlowStartNode));
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_speaker("merchant");
	line->set_text("DLG_SHOP_HELLO");
	r_line = graph->add_node(line);
	Ref<DialogueChoiceNode> choice;
	choice.instantiate();
	TypedArray<DialogueOption> options;
	options.push_back(make_option("buy", "Buy a sword", "gold >= 10"));
	options.push_back(make_option("chat", "Any news?", String(), true));
	options.push_back(make_option(StringName(), "Bye"));
	choice->set_options(options);
	r_choice = graph->add_node(choice);
	Ref<DialogueLineNode> news;
	news.instantiate();
	news->set_speaker("merchant");
	news->set_text("DLG_SHOP_NEWS");
	const int news_id = graph->add_node(news);
	Ref<FlowEndNode> bought;
	bought.instantiate();
	bought->set_end_name("bought");
	const int bought_id = graph->add_node(bought);
	Ref<FlowEndNode> bye;
	bye.instantiate();
	bye->set_end_name("bye");
	const int bye_id = graph->add_node(bye);

	CHECK(graph->connect_nodes(start, "out", r_line, "in") == OK);
	CHECK(graph->connect_nodes(r_line, "out", r_choice, "in") == OK);
	CHECK(graph->connect_nodes(r_choice, "buy", bought_id, "in") == OK);
	CHECK(graph->connect_nodes(r_choice, "chat", news_id, "in") == OK);
	CHECK(graph->connect_nodes(news_id, "out", r_choice, "in") == OK);
	CHECK(graph->connect_nodes(r_choice, "option_2", bye_id, "in") == OK);
	return graph;
}

TEST_CASE("[FlowGraphDialogue] Ports, titles and translated text") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	CHECK(line->get_title() == "Dialogue Line");
	CHECK(line->get_category() == "Dialogue");
	CHECK(line->get_input_ports().size() == 1);
	CHECK(line->get_output_ports().size() == 1);
	CHECK(line->get_inline_properties() == PackedStringArray({ "speaker", "text" }));
	CHECK(line->get_configuration_warnings().size() == 1); // No text.

	line->set_speaker("hero");
	CHECK(line->get_translated_speaker_name() == "hero"); // Falls back to the speaker id.
	line->set_text("DLG_TEST_HELLO");
	line->set_translation_context("tests");

	Ref<Translation> translation;
	translation.instantiate();
	translation->set_locale("en");
	translation->add_message("DLG_TEST_HELLO", "Hello there!", "tests");
	const String old_locale = TranslationServer::get_singleton()->get_locale();
	TranslationServer::get_singleton()->set_locale("en");
	// Line texts follow the subtitles channel.
	const Ref<TranslationDomain> subtitles = TranslationServer::get_singleton()->get_or_add_domain("subtitles");
	subtitles->add_translation(translation);
	CHECK(line->get_translated_text() == "Hello there!");
	subtitles->remove_translation(translation);
	TranslationServer::get_singleton()->set_locale(old_locale);
	CHECK(line->get_translated_text() == "DLG_TEST_HELLO"); // Untranslated key.

	Ref<DialogueChoiceNode> choice;
	choice.instantiate();
	CHECK(choice->get_output_ports().is_empty());
	TypedArray<DialogueOption> options;
	options.push_back(make_option("yes", "Yes"));
	options.push_back(make_option(StringName(), "No"));
	choice->set_options(options);
	CHECK(choice->get_option_port(1) == StringName("option_1"));
	REQUIRE(choice->get_output_ports().size() == 2);
	const Ref<DialogueOption> first = options[0];
	first->set_port("accept"); // Changing an option refreshes the ports of its choice.
	CHECK(choice->find_output_port("accept").is_valid());
	CHECK(choice->find_output_port("yes").is_null());
}

TEST_CASE("[FlowGraphDialogue] Lines and choices with conditions and once") {
	int line_id, choice_id;
	const Ref<FlowGraph> graph = make_shop_graph(line_id, choice_id);
	Ref<FlowGraphPlayback> playback;
	playback.instantiate();

	CHECK(playback->start(graph) == OK);
	CHECK(playback->is_waiting());
	CHECK(playback->get_current_node_id() == line_id);
	CHECK(playback->advance() == OK);
	CHECK(playback->get_current_node_id() == choice_id);

	TypedArray<FlowExit> exits = playback->get_available_exits();
	REQUIRE(exits.size() == 3);
	CHECK_FALSE(Ref<FlowExit>(exits[0])->is_enabled()); // gold 5 < 10.
	CHECK(Ref<FlowExit>(exits[1])->is_enabled());
	CHECK(Ref<FlowExit>(exits[1])->get_label() == "Any news?");
	CHECK(Ref<FlowExit>(exits[2])->get_port() == StringName("option_2"));

	ERR_PRINT_OFF;
	CHECK(playback->choose(0) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;

	// "chat" shows a line, loops back to the choice and is gone afterwards.
	CHECK(playback->choose(1) == OK);
	CHECK(Object::cast_to<DialogueLineNode>(playback->get_current_node().ptr()) != nullptr);
	CHECK(playback->advance() == OK);
	CHECK(playback->get_current_node_id() == choice_id);
	exits = playback->get_available_exits();
	CHECK_FALSE(Ref<FlowExit>(exits[1])->is_enabled());

	// The state keeps the taken option and the waiting choice.
	const Ref<FlowGraphState> state = playback->get_state();
	Ref<FlowGraphPlayback> restored;
	restored.instantiate();
	restored->start(graph);
	CHECK(restored->set_state(state) == OK);
	CHECK(restored->is_waiting());
	CHECK(restored->get_current_node_id() == choice_id);
	CHECK_FALSE(Ref<FlowExit>(restored->get_available_exits()[1])->is_enabled());

	restored->set_variable("gold", 12);
	CHECK(Ref<FlowExit>(restored->get_available_exits()[0])->is_enabled());
	CHECK(restored->advance() == OK); // advance() takes the first available option.
	CHECK_FALSE(restored->is_playing());
	CHECK(Ref<FlowEndNode>(graph->get_node(restored->get_history()[restored->get_history().size() - 1]))->get_end_name() == StringName("bought"));

	// A new run forgets the taken options.
	CHECK(playback->start(graph) == OK);
	CHECK(playback->advance() == OK);
	CHECK(Ref<FlowExit>(playback->get_available_exits()[1])->is_enabled());
	CHECK(playback->choose(2) == OK);
	CHECK_FALSE(playback->is_playing());
}

TEST_CASE("[FlowGraphDialogue] Translatable strings") {
	int line_id, choice_id;
	const Ref<FlowGraph> graph = make_shop_graph(line_id, choice_id);
	const TypedArray<PackedStringArray> strings = graph->get_translatable_strings();
	PackedStringArray ids;
	for (int i = 0; i < strings.size(); i++) {
		const PackedStringArray entry = strings[i];
		REQUIRE(entry.size() == 4);
		ids.push_back(entry[0]);
	}
	CHECK(ids.size() == 5);
	CHECK(ids.has("DLG_SHOP_NEWS"));
	CHECK(ids.has("DLG_SHOP_HELLO"));
	CHECK(ids.has("Buy a sword"));
	CHECK(ids.has("Any news?"));
	CHECK(ids.has("Bye"));
}

TEST_CASE("[Audio][FlowGraphDialogue] Voice source, lazy voice and portrait") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	CHECK(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_NONE);
	CHECK(line->load_voice().is_null());
	CHECK(line->get_advance_mode() == DialogueLineNode::ADVANCE_MODE_INPUT);
	line->set_advance_delay(-1.0);
	CHECK(line->get_advance_delay() == 0.0);
	line->set_portrait_path("res://portraits/anna_angry.png");
	CHECK(line->get_portrait_path() == "res://portraits/anna_angry.png");

	// A speaker with a TTS persona voices lines without a recording.
	Ref<TTSPersona> persona;
	persona.instantiate();
	Ref<DialogueSpeaker> anna;
	anna.instantiate();
	anna->set_id("anna");
	anna->set_display_name("Anna Smith");
	anna->set_tts_persona(persona);
	Ref<DialogueSpeakers> speakers;
	speakers.instantiate();
	speakers->add_speaker(anna);
	SubtitleServer::get_singleton()->set_speakers(speakers);
	line->set_speaker("anna");
	CHECK(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_TTS);
	CHECK(line->get_translated_speaker_name() == "Anna Smith");
	anna->set_tts_persona(Ref<TTSPersona>());
	CHECK(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_NONE);

	// Recorded audio always wins; it is loaded only when asked for.
	anna->set_tts_persona(persona);
	line->set_voice_path(save_voice("dialogue_voice.tres"));
	CHECK(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_STREAM);
	CHECK(line->load_voice().is_valid());
	// A negative duration is the voice length (4410 samples at 44100 Hz).
	const Ref<SubtitleSegment> segment = line->to_subtitle()->get_segments()[0];
	CHECK(segment->get_end_time() == doctest::Approx(0.1));
	SubtitleServer::get_singleton()->set_speakers(Ref<DialogueSpeakers>());
}

TEST_CASE("[FlowGraphDialogue] Placeholders, plurals and the subtitles channel") {
	Ref<FlowBlackboard> blackboard;
	blackboard.instantiate();
	blackboard->set_variable("coins", 3);
	TextInsertionServer::get_singleton()->set_value("hero", "Ann");
	TextInsertionServer::get_singleton()->set_value("coins", 99);

	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("{hero} has {coins} coins.");
	CHECK(line->get_translated_text() == "Ann has 99 coins."); // TextInsertionServer only.
	CHECK(line->get_translated_text(blackboard) == "Ann has 3 coins."); // The blackboard first.

	Ref<Translation> translation;
	translation.instantiate();
	translation->set_locale("en");
	translation->add_plural_message("DLG_COINS", Vector<String>({ "You found {coins} coin.", "You found {coins} coins." }));
	const String old_locale = TranslationServer::get_singleton()->get_locale();
	TranslationServer::get_singleton()->set_locale("en");
	const Ref<TranslationDomain> subtitles = TranslationServer::get_singleton()->get_or_add_domain("subtitles");
	subtitles->add_translation(translation);
	line->set_text("DLG_COINS");
	line->set_count_variable("coins");
	CHECK(line->get_translated_text(blackboard) == "You found 3 coins.");
	blackboard->set_variable("coins", 1);
	CHECK(line->get_translated_text(blackboard) == "You found 1 coin.");
	CHECK(line->get_translated_text() == "You found 99 coins."); // The count from TextInsertionServer.

	// The subtitle keeps the raw key and is translated when it is shown.
	line->set_speaker("anna");
	line->set_translation_context("shop");
	const Ref<Subtitle> subtitle = line->to_subtitle(2.5);
	REQUIRE(subtitle->get_segments().size() == 1);
	const Ref<SubtitleSegment> segment = subtitle->get_segments()[0];
	CHECK(segment->get_text() == "DLG_COINS");
	CHECK(segment->get_speaker() == StringName("anna"));
	CHECK(segment->get_translation_context() == StringName("shop"));
	CHECK(segment->get_end_time() == doctest::Approx(2.5));
	CHECK(segment->get_kind() == SubtitleSegment::KIND_DIALOG);
	CHECK(subtitle->is_auto_translate());
	CHECK(line->to_subtitle()->get_segments().size() == 1); // No voice: a zero-length segment.

	subtitles->remove_translation(translation);
	TranslationServer::get_singleton()->set_locale(old_locale);
	TextInsertionServer::get_singleton()->remove_value("hero");
	TextInsertionServer::get_singleton()->remove_value("coins");
}

TEST_CASE("[FlowGraphDialogue] Options get blackboard placeholders") {
	int line_id, choice_id;
	const Ref<FlowGraph> graph = make_shop_graph(line_id, choice_id);
	const Ref<DialogueChoiceNode> choice = graph->get_node(choice_id);
	const Ref<DialogueOption> buy = choice->get_options()[0];
	buy->set_text("Buy a sword ({gold} gold left)");
	Ref<FlowGraphPlayback> playback;
	playback.instantiate();
	CHECK(playback->start(graph) == OK);
	CHECK(playback->advance() == OK);
	CHECK(Ref<FlowExit>(playback->get_available_exits()[0])->get_label() == "Buy a sword (5 gold left)");
}

TEST_CASE("[FlowGraphDialogue] Auto-advance after the delay") {
	Ref<FlowGraph> graph;
	graph.instantiate();
	const int start = graph->add_node(memnew(FlowStartNode));
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("Ready?");
	line->set_advance_mode(DialogueLineNode::ADVANCE_MODE_AFTER_VOICE);
	line->set_advance_delay(0.5);
	const int line_id = graph->add_node(line);
	const int end = graph->add_node(memnew(FlowEndNode));
	CHECK(graph->connect_nodes(start, "out", line_id, "in") == OK);
	CHECK(graph->connect_nodes(line_id, "out", end, "in") == OK);

	Ref<FlowGraphPlayback> playback;
	playback.instantiate();
	CHECK(playback->start(graph) == OK);
	CHECK(playback->is_processing_needed());
	playback->process(0.3);
	CHECK(playback->get_current_node_id() == line_id);
	playback->process(0.3);
	CHECK_FALSE(playback->is_playing());

	line->set_advance_mode(DialogueLineNode::ADVANCE_MODE_INPUT);
	CHECK(playback->start(graph) == OK);
	CHECK_FALSE(playback->is_processing_needed()); // Waits for advance().
}

TEST_CASE("[SceneTree][Audio][FlowGraphDialogue] FlowGraphPlayer voices lines") {
	Ref<FlowGraph> graph;
	graph.instantiate();
	const int start = graph->add_node(memnew(FlowStartNode));
	Ref<DialogueLineNode> first;
	first.instantiate();
	first->set_text("Ready?");
	first->set_voice_path(save_voice("dialogue_voice_player.tres"));
	first->set_advance_mode(DialogueLineNode::ADVANCE_MODE_AFTER_VOICE);
	const int first_id = graph->add_node(first);
	Ref<DialogueLineNode> second;
	second.instantiate();
	second->set_text("Let's go.");
	second->set_voice_path(first->get_voice_path());
	const int second_id = graph->add_node(second);
	Ref<DialogueLineNode> third;
	third.instantiate();
	third->set_text("Text only.");
	const int third_id = graph->add_node(third);
	CHECK(graph->connect_nodes(start, "out", first_id, "in") == OK);
	CHECK(graph->connect_nodes(first_id, "out", second_id, "in") == OK);
	CHECK(graph->connect_nodes(second_id, "out", third_id, "in") == OK);

	FlowGraphPlayer *player = memnew(FlowGraphPlayer);
	AudioStreamPlayer *voice = memnew(AudioStreamPlayer);
	voice->set_name("Voice");
	player->add_child(voice);
	SceneTree::get_singleton()->get_root()->add_child(player);
	player->set_graph(graph);
	player->set_voice_player(NodePath("Voice"));
	CHECK(player->get_voice_player() == NodePath("Voice"));

	CHECK(player->play() == OK);
	CHECK(player->is_voicing());
	CHECK(voice->get_stream().is_valid());
	// The delay of AFTER_VOICE (0 s) waits for the end of the voice.
	player->notification(Node::NOTIFICATION_INTERNAL_PROCESS);
	CHECK(player->get_playback()->get_current_node_id() == first_id);
	voice->emit_signal(SNAME("finished"));
	CHECK_FALSE(player->is_voicing());
	player->notification(Node::NOTIFICATION_INTERNAL_PROCESS);
	CHECK(player->get_playback()->get_current_node_id() == second_id);

	// Advancing stops the voice; a line without a voice source is text only.
	CHECK(player->is_voicing());
	CHECK(player->get_playback()->advance() == OK);
	CHECK(player->get_playback()->get_current_node_id() == third_id);
	CHECK_FALSE(player->is_voicing());
	CHECK_FALSE(voice->is_playing());

	// The voice is released when it is over.
	CHECK(voice->get_stream().is_null());

	// Manual processing: FlowGraphPlayer.process() holds the time back while the line is voiced.
	player->set_callback_mode_process(FlowGraphPlayer::CALLBACK_MODE_PROCESS_MANUAL);
	CHECK(player->play() == OK);
	CHECK(player->is_voicing());
	player->process(1.0);
	CHECK(player->get_playback()->get_current_node_id() == first_id);
	voice->emit_signal(SNAME("finished"));
	CHECK(voice->get_stream().is_null());
	player->process(0.0);
	CHECK(player->get_playback()->get_current_node_id() == second_id);
	player->stop();

	// Without a voice player recorded voices are not played.
	player->set_voice_player(NodePath());
	CHECK(player->play() == OK);
	CHECK_FALSE(player->is_voicing());

	memdelete(player);
}

[[maybe_unused]] static String save_two_speaker_subtitle(const String &p_file) {
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	const char *speakers[] = { "anna", "ben" };
	for (int i = 0; i < 2; i++) {
		Ref<SubtitleSegment> segment;
		segment.instantiate();
		segment->set_start_time(i * 1.0);
		segment->set_end_time(i * 1.0 + 1.0);
		segment->set_text(i == 0 ? "Ready?" : "Let's go.");
		segment->set_speaker(speakers[i]);
		subtitle->add_segment(segment);
	}
	const String path = TestUtils::get_temp_path(p_file);
	CHECK(ResourceSaver::save(subtitle, path) == OK);
	return path;
}

TEST_CASE("[FlowGraphDialogue] load_subtitle: voice, subtitle_path, then the line text") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("Hello");
	// Neither a voice nor a file: the text.
	Ref<Subtitle> subtitle = line->load_subtitle();
	REQUIRE(subtitle.is_valid());
	CHECK(subtitle->get_segment_count() == 1);
	CHECK(subtitle->get_segment(0)->get_text() == "Hello");

	// The file of the line.
	line->set_subtitle_path(save_two_speaker_subtitle("dialogue_line_subtitle.vtt"));
	subtitle = line->load_subtitle();
	REQUIRE(subtitle.is_valid());
	CHECK(subtitle->get_segment_count() == 2);
	CHECK(subtitle->get_segment(1)->get_speaker() == StringName("ben"));

	// A file that does not exist is skipped.
	line->set_subtitle_path("res://missing_subtitle_for_test.srt");
	ERR_PRINT_OFF;
	subtitle = line->load_subtitle();
	ERR_PRINT_ON;
	REQUIRE(subtitle.is_valid());
	CHECK(subtitle->get_segment_count() == 1);
}

TEST_CASE("[FlowGraphDialogue] A line timed by its subtitle_path has no warning about the advance delay") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("Ready?");
	line->set_advance_mode(DialogueLineNode::ADVANCE_MODE_AFTER_VOICE);
	line->set_advance_delay(0.0);
	REQUIRE(line->get_voice_source() == DialogueLineNode::VOICE_SOURCE_NONE);
	CHECK(line->get_configuration_warnings().size() == 1); // No voice and no advance delay.

	line->set_subtitle_path(save_two_speaker_subtitle("dialogue_line_warning.vtt"));
	CHECK(line->get_configuration_warnings().is_empty()); // The file times the line.

	line->set_subtitle_path("res://missing_subtitle_for_warning_test.vtt"); // Not loaded: no errors for a missing file.
	CHECK(line->get_configuration_warnings().size() == 1);
}

TEST_CASE("[SceneTree][FlowGraphDialogue] A line without a voice plays its subtitle_path on a clock") {
	Ref<FlowGraph> graph;
	graph.instantiate();
	const int start = graph->add_node(memnew(FlowStartNode));
	Ref<DialogueLineNode> first;
	first.instantiate();
	first->set_text("Unused, the file decides");
	first->set_subtitle_path(save_two_speaker_subtitle("dialogue_line_clock.vtt"));
	first->set_advance_mode(DialogueLineNode::ADVANCE_MODE_AFTER_VOICE);
	const int first_id = graph->add_node(first);
	Ref<DialogueLineNode> second;
	second.instantiate();
	second->set_text("Next.");
	const int second_id = graph->add_node(second);
	CHECK(graph->connect_nodes(start, "out", first_id, "in") == OK);
	CHECK(graph->connect_nodes(first_id, "out", second_id, "in") == OK);

	FlowGraphPlayer *player = memnew(FlowGraphPlayer);
	SubtitlePlayer *subtitles = memnew(SubtitlePlayer);
	subtitles->set_name("Subtitles");
	player->add_child(subtitles);
	SceneTree::get_singleton()->get_root()->add_child(player);
	player->set_graph(graph);
	player->set_callback_mode_process(FlowGraphPlayer::CALLBACK_MODE_PROCESS_MANUAL);
	player->set_subtitle_player(NodePath("Subtitles"));
	CHECK(player->get_subtitle_player() == NodePath("Subtitles"));

	CHECK(player->play() == OK);
	CHECK(player->is_voicing());
	REQUIRE(subtitles->get_subtitle().is_valid());
	REQUIRE(subtitles->get_playback()->get_current_segment().is_valid());
	CHECK(subtitles->get_playback()->get_current_segment()->get_speaker() == StringName("anna"));

	// The segment times of the file decide.
	player->process(0.5);
	CHECK(subtitles->get_playback()->get_current_segment()->get_speaker() == StringName("anna"));
	player->process(0.75);
	REQUIRE(subtitles->get_playback()->get_current_segment().is_valid());
	CHECK(subtitles->get_playback()->get_current_segment()->get_speaker() == StringName("ben"));
	CHECK(player->get_playback()->get_current_node_id() == first_id);

	// After the last segment the line ends and advance_delay (0 s) applies.
	player->process(1.0);
	CHECK_FALSE(player->is_voicing());
	player->process(0.0);
	CHECK(player->get_playback()->get_current_node_id() == second_id);

	// Leaving the line early stops the clock.
	CHECK(player->play() == OK);
	CHECK(player->is_voicing());
	CHECK(player->get_playback()->advance() == OK);
	CHECK_FALSE(player->is_voicing());
	CHECK(subtitles->get_playback()->get_current_segment().is_null());

	memdelete(player);
}

TEST_CASE("[SceneTree][FlowGraphDialogue] subtitle_path: advance_delay counts from the line end, a bad file is skipped") {
	Ref<FlowGraph> graph;
	graph.instantiate();
	const int start = graph->add_node(memnew(FlowStartNode));
	Ref<DialogueLineNode> first;
	first.instantiate();
	first->set_text("Unused, the file decides");
	first->set_subtitle_path(save_two_speaker_subtitle("dialogue_line_delay.vtt")); // Ends at 2 s.
	first->set_advance_mode(DialogueLineNode::ADVANCE_MODE_AFTER_VOICE);
	first->set_advance_delay(0.5);
	const int first_id = graph->add_node(first);
	Ref<DialogueLineNode> second;
	second.instantiate();
	second->set_text("Next.");
	const int second_id = graph->add_node(second);
	CHECK(graph->connect_nodes(start, "out", first_id, "in") == OK);
	CHECK(graph->connect_nodes(first_id, "out", second_id, "in") == OK);

	FlowGraphPlayer *player = memnew(FlowGraphPlayer);
	SceneTree::get_singleton()->get_root()->add_child(player);
	player->set_graph(graph);
	player->set_callback_mode_process(FlowGraphPlayer::CALLBACK_MODE_PROCESS_MANUAL);

	// Without a subtitle_player the clock runs on an internal playback.
	CHECK(player->play() == OK);
	CHECK(player->is_voicing());
	player->process(1.5);
	CHECK(player->is_voicing());
	player->process(1.0); // The line ends at 2 s: 0.5 s of this frame counts, which is the whole delay.
	CHECK_FALSE(player->is_voicing());
	player->process(0.0);
	CHECK(player->get_playback()->get_current_node_id() == second_id);

	CHECK(player->play() == OK);
	player->process(2.25); // 0.25 s after the end.
	CHECK_FALSE(player->is_voicing());
	player->process(0.2);
	CHECK(player->get_playback()->get_current_node_id() == first_id);
	player->process(0.1);
	CHECK(player->get_playback()->get_current_node_id() == second_id);

	// A file that cannot be loaded: the line is voiced as if it had none (no voice here, so only the delay).
	first->set_subtitle_path("res://missing_subtitle_for_player_test.vtt");
	ERR_PRINT_OFF;
	CHECK(player->play() == OK);
	ERR_PRINT_ON;
	CHECK_FALSE(player->is_voicing());
	player->process(0.6);
	CHECK(player->get_playback()->get_current_node_id() == second_id);

	memdelete(player);
}

TEST_CASE("[FlowGraphDialogue] Translator comments name the speaker, voice and plural") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("DLG_COINS");
	line->set_speaker("anna");
	line->set_voice_path("res://voice/coins.ogg");
	line->set_count_variable("coins");
	const TypedArray<PackedStringArray> strings = line->get_translatable_strings();
	REQUIRE(strings.size() == 1);
	const PackedStringArray entry = strings[0];
	CHECK(entry[0] == "DLG_COINS");
	CHECK(entry[2] == "DLG_COINS"); // The plural id: the PO gets msgid_plural.
	CHECK(entry[3] == "Speaker: anna\nVoice: res://voice/coins.ogg\nPlural by: coins");

	// The inspector saves the voice as uid://: translators see the path.
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	uids->add_id(id, "res://voice/hello.ogg");
	line->set_voice_path(uids->id_to_text(id));
	line->set_count_variable(StringName());
	const PackedStringArray uid_entry = line->get_translatable_strings()[0];
	CHECK(uid_entry[2].is_empty());
	CHECK(uid_entry[3] == "Speaker: anna\nVoice: res://voice/hello.ogg");
	uids->remove_id(id);
}

TEST_CASE("[FlowGraphDialogue] Line texts fall back to the project translations") {
	Ref<DialogueLineNode> line;
	line.instantiate();
	line->set_text("DLG_FALLBACK");
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	translation_server->set_locale("en");
	Ref<Translation> project;
	project.instantiate();
	project->set_locale("de");
	project->add_message("DLG_FALLBACK", "Hallo aus dem Projekt");
	translation_server->get_main_domain()->add_translation(project);
	CHECK(line->get_translated_text() == "DLG_FALLBACK"); // The subtitles locale is "en".

	// The main domain is read for the locale of the subtitles channel.
	translation_server->set_locale_for("subtitles", "de");
	const Ref<TranslationDomain> subtitles = translation_server->get_or_add_domain("subtitles");
	CHECK(line->get_translated_text() == "Hallo aus dem Projekt");

	// A translation of the channel wins.
	Ref<Translation> own;
	own.instantiate();
	own->set_locale("de");
	own->add_message("DLG_FALLBACK", "Hallo aus dem Kanal");
	subtitles->add_translation(own);
	CHECK(line->get_translated_text() == "Hallo aus dem Kanal");

	subtitles->remove_translation(own);
	translation_server->clear_locale_for("subtitles");
	translation_server->get_main_domain()->remove_translation(project);
	translation_server->set_locale(old_locale);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[FlowGraphDialogue] POT parser reads the strings of a saved graph") {
	int line_id, choice_id;
	const Ref<FlowGraph> graph = make_shop_graph(line_id, choice_id);
	const String path = TestUtils::get_temp_path("flow_graph_dialogue.tres");
	REQUIRE(ResourceSaver::save(graph, path) == OK);

	Ref<ResourceTranslationParserPlugin> parser;
	parser.instantiate();
	List<String> extensions;
	parser->get_recognized_extensions(&extensions);
	CHECK(extensions.find("tres") != nullptr);
	CHECK(extensions.find("res") != nullptr);
	CHECK(extensions.find("mmd") != nullptr);

	Vector<Vector<String>> strings;
	CHECK(parser->parse_file(path, &strings) == OK);
	REQUIRE(strings.size() == 5);
	CHECK(strings.has(Vector<String>({ "DLG_SHOP_HELLO", "", "", "Speaker: merchant" })));
	CHECK(strings.has(Vector<String>({ "Bye", "", "", "Dialogue option" })));
}
#endif // TOOLS_ENABLED

} // namespace TestFlowGraphDialogue
