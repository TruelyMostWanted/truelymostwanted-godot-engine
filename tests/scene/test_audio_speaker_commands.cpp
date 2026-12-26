/**************************************************************************/
/*  test_audio_speaker_commands.cpp                                       */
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

TEST_FORCE_LINK(test_audio_speaker_commands)

#include "scene/audio/audio_command.h"
#include "scene/audio/audio_speaker.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/window.h"
#include "tests/audio_speaker_mixer.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_speaker_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_speaker_3d.h"
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED

namespace TestAudioSpeakerCommands {

using namespace TestAudioSpeakerMixer;

Ref<AudioCommand> make_command(AudioCommand::Command p_type, float p_volume_db = 0.0f, float p_fade_time = -1.0f) {
	Ref<AudioCommand> command;
	command.instantiate();
	command->set_command(p_type);
	command->set_volume_db(p_volume_db);
	command->set_fade_time(p_fade_time);
	return command;
}

Ref<AudioCommand> make_volume(float p_volume_db, float p_fade_time = -1.0f) {
	return make_command(AudioCommand::COMMAND_SET_VOLUME, p_volume_db, p_fade_time);
}

void process(double p_time) {
	SceneTree::get_singleton()->process(p_time);
}

// The text of every error, whether it comes from `ERR_PRINT` or from a failed condition.
struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> errors;

	static void _record(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_ERROR) {
			static_cast<ErrorRecorder *>(p_self)->errors.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
		}
	}

	ErrorRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// A speaker of the bus "DJ" in the tree.
template <typename T>
struct SpeakerNode {
	SpeakerMixer mixer;
	Window *root = SceneTree::get_singleton()->get_root();
	T *speaker = memnew(T);

	SpeakerNode() {
		speaker->set_name("Box");
		speaker->set_bus("DJ");
		root->add_child(speaker);
	}
	~SpeakerNode() {
		SceneTree::get_singleton()->set_pause(false);
		memdelete(speaker);
	}
};

template <typename T>
void check_volume_move() {
	SpeakerNode<T> scene;
	T *speaker = scene.speaker;

	CHECK(speaker->execute(make_volume(-12, 1)) == OK);
	CHECK(speaker->get_volume_db() == 0);
	process(0.25);
	CHECK(speaker->get_volume_db() == doctest::Approx(-3));
	process(0.5);
	CHECK(speaker->get_volume_db() == doctest::Approx(-9));
	process(0.5); // Longer than the rest of the move.
	CHECK(speaker->get_volume_db() == -12);
	process(0.5);
	CHECK(speaker->get_volume_db() == -12);

	CHECK(speaker->execute(make_volume(3)) == OK); // A negative time.
	CHECK(speaker->get_volume_db() == 3);
	CHECK(speaker->execute(make_volume(-4, 0)) == OK);
	CHECK(speaker->get_volume_db() == -4);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-13: Set Volume moves the volume over the time, a negative time sets it at once") {
	SUBCASE("AudioSpeaker") {
		check_volume_move<AudioSpeaker>();
	}
#ifndef _2D_DISABLED
	SUBCASE("AudioSpeaker2D") {
		check_volume_move<AudioSpeaker2D>();
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	SUBCASE("AudioSpeaker3D") {
		check_volume_move<AudioSpeaker3D>();
	}
#endif // _3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-13: The channel of the command is not read") {
	SpeakerNode<AudioSpeaker> scene;
	const Ref<AudioCommand> command = make_volume(-6);
	command->set_channel("Somewhere else");
	CHECK(scene.speaker->execute(command) == OK);
	CHECK(scene.speaker->get_volume_db() == -6);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-13: A move from and to silence has a level at every step") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->set_volume_linear(0);
	CHECK(scene.speaker->execute(make_volume(0, 1)) == OK);
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-40));
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == 0);

	CHECK(scene.speaker->execute(make_volume(-Math::INF, 1)) == OK);
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-40));
	process(0.5);
	CHECK(scene.speaker->get_volume_linear() == 0);
}

template <typename T>
void check_other_commands() {
	SpeakerNode<T> scene;
	T *speaker = scene.speaker;
	speaker->set_volume_db(-5);
	for (int i = 0; i <= int(AudioCommand::COMMAND_USE_TRANSITION); i++) {
		const AudioCommand::Command type = AudioCommand::Command(i);
		if (type == AudioCommand::COMMAND_SET_VOLUME) {
			continue;
		}
		ErrorRecorder recorder;
		CHECK(speaker->execute(make_command(type, -20, 1)) == ERR_UNAVAILABLE);
		REQUIRE(recorder.errors.size() == 1);
		CHECK(recorder.errors[0] == vformat("'%s' does not work on a speaker. Play the player of the bus 'DJ'.", AudioCommand::get_command_label(type)));
		CHECK(speaker->get_volume_db() == -5);
		CHECK_FALSE(speaker->is_processing_internal());
	}
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-14, REQ-33: Every other command changes nothing and names the player of the bus") {
	SUBCASE("AudioSpeaker") {
		check_other_commands<AudioSpeaker>();
	}
#ifndef _2D_DISABLED
	SUBCASE("AudioSpeaker2D") {
		check_other_commands<AudioSpeaker2D>();
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	SUBCASE("AudioSpeaker3D") {
		check_other_commands<AudioSpeaker3D>();
	}
#endif // _3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-14: No command and a volume that is no number change nothing") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->set_volume_db(-5);
	ErrorRecorder recorder;
	CHECK(scene.speaker->execute(Ref<AudioCommand>()) == ERR_INVALID_PARAMETER);
	CHECK(scene.speaker->execute_commands(Ref<AudioCommands>()) == ERR_INVALID_PARAMETER);
	CHECK(scene.speaker->execute(make_volume(NAN, 1)) == ERR_INVALID_PARAMETER);
	CHECK(recorder.errors.size() == 3);
	CHECK(scene.speaker->get_volume_db() == -5);
	CHECK_FALSE(scene.speaker->is_processing_internal());
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-14: A list runs to its end and returns the first error") {
	SpeakerNode<AudioSpeaker> scene;
	Ref<AudioCommands> list;
	list.instantiate();
	list->add_command(make_volume(-3));
	CHECK(scene.speaker->execute_commands(list) == OK);
	CHECK(scene.speaker->get_volume_db() == -3);

	list->add_command(make_command(AudioCommand::COMMAND_PLAY));
	list->add_command(make_volume(-7));
	ErrorRecorder recorder;
	CHECK(scene.speaker->execute_commands(list) == ERR_UNAVAILABLE);
	CHECK(recorder.errors.size() == 1);
	CHECK(scene.speaker->get_volume_db() == -7);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-15: A new move starts where the old one stands") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->execute(make_volume(-20, 1));
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-10));
	scene.speaker->execute(make_volume(0, 1));
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-10));
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-5));
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == 0);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-15: A volume set by hand ends the move, a wrong one does not") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->execute(make_volume(-20, 1));
	process(0.5);
	{
		ErrorRecorder recorder;
		scene.speaker->set_volume_db(NAN);
		CHECK(recorder.errors.size() == 1);
	}
	CHECK(scene.speaker->is_processing_internal());
	scene.speaker->set_volume_db(-2);
	process(0.25);
	CHECK(scene.speaker->get_volume_db() == -2);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-16: Every step of a move is spread over one mix block") {
	SpeakerNode<AudioSpeaker> scene;
	scene.mixer.play("DJ");
	scene.mixer.mix_block();
	CHECK(scene.mixer.is_block_constant(LOUDNESS));

	scene.speaker->execute(make_volume(-24, 1));
	float level = LOUDNESS;
	for (int i = 0; i < 4; i++) {
		process(0.25);
		const float next_level = LOUDNESS * Math::db_to_linear(-6.0f * (i + 1));
		CHECK(scene.mixer.is_block_ramp(level, next_level));
		CHECK(scene.mixer.is_block_constant(next_level));
		level = next_level;
	}

	// At once is one ramp too.
	scene.speaker->execute(make_volume(0));
	CHECK(scene.mixer.is_block_ramp(level, LOUDNESS));
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-16: A move of a speaker with a place is heard without a jump") {
	SpeakerNode<AudioSpeaker3D> scene;
	Camera3D *camera = memnew(Camera3D);
	scene.root->add_child(camera);
	scene.speaker->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_DISABLED);
	scene.speaker->set_attenuation_filter_db(0);
	scene.mixer.play("DJ");
	scene.mixer.settle();
	const float start = scene.mixer.mix_block()[0];
	REQUIRE(start > 0.1f);

	scene.speaker->execute(make_volume(-6, 1));
	process(1);
	SceneTree::get_singleton()->physics_process(1.0 / 60.0);
	const Vector<float> block = scene.mixer.mix_block();
	const float end = start * Math::db_to_linear(-6.0f);
	CHECK(block[0] == doctest::Approx(start).epsilon(0.001));
	for (int i = 1; i < BLOCK; i++) {
		if (Math::abs(block[i] - block[i - 1]) > 0.002f) {
			FAIL_CHECK("A jump inside the block at frame ", i);
			break;
		}
	}
	CHECK(scene.mixer.mix_block()[0] == doctest::Approx(end).epsilon(0.001));
	memdelete(camera);
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-17: A move waits in a pause, unless the speaker runs in it") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->execute(make_volume(-20, 1));
	process(0.25);
	SceneTree::get_singleton()->set_pause(true);
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-5));
	SceneTree::get_singleton()->set_pause(false);
	process(0.25);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-10));

	SceneTree::get_singleton()->set_pause(true);
	scene.speaker->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	process(0.25);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-15));
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-18: The volumes of player, bus and speaker add up") {
	SpeakerNode<AudioSpeaker> scene;
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_stream(memnew(ConstantStream));
	player->set_bus("DJ");
	player->set_volume_db(6);
	scene.root->add_child(player);
	AudioServer::get_singleton()->set_bus_volume_db(scene.mixer.dj, -3);
	player->play();
	scene.speaker->execute(make_volume(2));
	for (int i = 0; i < 4; i++) {
		scene.mixer.mix_block();
	}
	const float heard_db = Math::linear_to_db(scene.mixer.get_peaks()[0]);
	CHECK_MESSAGE(Math::abs(heard_db - 5.0f) <= 0.1f, "Heard: ", heard_db, " dB");
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-19: Outside the tree nothing changes, and leaving it ends a move") {
	SpeakerNode<AudioSpeaker> scene;
	scene.speaker->execute(make_volume(-20, 1));
	process(0.5);
	scene.root->remove_child(scene.speaker);
	CHECK_FALSE(scene.speaker->is_processing_internal());
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-10));
	{
		ErrorRecorder recorder;
		CHECK(scene.speaker->execute(make_volume(-3)) == ERR_UNCONFIGURED);
		CHECK(scene.speaker->execute(make_volume(-3, 1)) == ERR_UNCONFIGURED);
		CHECK(recorder.errors.size() == 2);
	}
	CHECK_FALSE(scene.speaker->is_processing_internal());

	scene.root->add_child(scene.speaker);
	process(0.5);
	CHECK(scene.speaker->get_volume_db() == doctest::Approx(-10));
}

template <typename T>
void check_process_only_in_move() {
	SpeakerNode<T> scene;
	T *speaker = scene.speaker;
	CHECK_FALSE(speaker->is_processing_internal());
	speaker->execute(make_volume(-3));
	CHECK_FALSE(speaker->is_processing_internal());
	speaker->execute(make_volume(-6, 0.5));
	CHECK(speaker->is_processing_internal());
	process(0.25);
	CHECK(speaker->is_processing_internal());
	process(0.25);
	CHECK_FALSE(speaker->is_processing_internal());
	CHECK(speaker->get_volume_db() == -6);
}

TEST_CASE("[SceneTree][Audio][AudioSpeakerCommands] REQ-23: A speaker processes only while a move runs") {
	SUBCASE("AudioSpeaker") {
		check_process_only_in_move<AudioSpeaker>();
	}
#ifndef _2D_DISABLED
	SUBCASE("AudioSpeaker2D") {
		check_process_only_in_move<AudioSpeaker2D>();
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	SUBCASE("AudioSpeaker3D") {
		check_process_only_in_move<AudioSpeaker3D>();
	}
#endif // _3D_DISABLED
}

} // namespace TestAudioSpeakerCommands
