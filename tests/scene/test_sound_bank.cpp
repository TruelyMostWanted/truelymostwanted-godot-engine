/**************************************************************************/
/*  test_sound_bank.cpp                                                   */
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

TEST_FORCE_LINK(test_sound_bank)

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/audio/sound_bank.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestSoundBank {

static Ref<AudioStreamWAV> make_sound(int p_mix_rate) {
	Ref<AudioStreamWAV> sound;
	sound.instantiate();
	sound->set_mix_rate(p_mix_rate);
	return sound;
}

TEST_CASE("[SoundBank] REQ-11: Names map to sounds") {
	Ref<SoundBank> drums;
	drums.instantiate();
	CHECK(drums->get_sounds().is_empty());

	const Ref<AudioStream> kick = make_sound(22050);
	TypedDictionary<StringName, AudioStream> sounds;
	CHECK(sounds.set(StringName("drum_1"), kick));
	SIGNAL_WATCH(drums.ptr(), "changed");
	drums->set_sounds(sounds);
	SIGNAL_CHECK("changed", Array({ {} }));
	SIGNAL_UNWATCH(drums.ptr(), "changed");

	CHECK(drums->get_sounds().has(StringName("drum_1")));
	CHECK_FALSE(drums->get_sounds().has(StringName("Drum_1"))); // Upper and lower case matter.
	CHECK(Ref<AudioStream>(drums->get_sounds().get(StringName("drum_1"), Variant())) == kick);
}

TEST_CASE("[SoundBank] REQ-11: A script adds and removes entries") {
	Ref<SoundBank> drums;
	drums.instantiate();
	Dictionary sounds = drums->get("sounds");
	CHECK(sounds.set(StringName("drum_1"), make_sound(22050)));
	CHECK(drums->get_sounds().size() == 1);
	CHECK(sounds.erase(StringName("drum_1")));
	CHECK(drums->get_sounds().is_empty());
}

TEST_CASE("[SoundBank] REQ-11: A value that is no sound is refused") {
	Ref<SoundBank> drums;
	drums.instantiate();
	Dictionary sounds = drums->get_sounds();
	Ref<Resource> no_sound;
	no_sound.instantiate();
	ERR_PRINT_OFF;
	CHECK_FALSE(sounds.set(StringName("drum_1"), no_sound));
	CHECK_FALSE(sounds.set(StringName("drum_2"), 5));
	ERR_PRINT_ON;
	CHECK(drums->get_sounds().is_empty());
}

TEST_CASE("[SoundBank] REQ-11: One file holds the names, also empty entries") {
	TypedDictionary<StringName, AudioStream> sounds;
	CHECK(sounds.set(StringName("drum_1"), make_sound(22050)));
	CHECK(sounds.set(StringName("drum_2"), make_sound(11025)));
	CHECK(sounds.set(StringName("later"), Variant())); // No sound yet.
	CHECK(sounds.set(StringName(), make_sound(8000))); // No name yet.
	Ref<SoundBank> drums;
	drums.instantiate();
	drums->set_sounds(sounds);

	const String path = TestUtils::get_temp_path("sound_bank_drums.tres");
	REQUIRE(ResourceSaver::save(drums, path) == OK);
	Ref<SoundBank> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());

	const Dictionary loaded_sounds = loaded->get_sounds();
	CHECK(loaded_sounds.is_same_typed(sounds));
	CHECK(loaded_sounds.size() == 4);
	const Ref<AudioStreamWAV> kick = loaded_sounds.get(StringName("drum_1"), Variant());
	REQUIRE(kick.is_valid());
	CHECK(kick->get_mix_rate() == 22050);
	const Ref<AudioStreamWAV> clap = loaded_sounds.get(StringName("drum_2"), Variant());
	REQUIRE(clap.is_valid());
	CHECK(clap->get_mix_rate() == 11025);
	CHECK(loaded_sounds.has(StringName("later")));
	CHECK(Ref<AudioStream>(loaded_sounds.get(StringName("later"), Variant())).is_null());
	CHECK(loaded_sounds.has(StringName()));
}

} // namespace TestSoundBank
