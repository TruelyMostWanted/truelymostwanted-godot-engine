/**************************************************************************/
/*  audio_stream_pad.cpp                                                  */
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

#include "audio_stream_pad.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/resources/audio/audio_stream_wav.h"

void AudioStreamPad::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POST_ENTER_TREE: {
			// The loop of a pad that is lit in the scene. In `NOTIFICATION_ENTER_TREE` the players of an earlier stay are not in the tree yet.
			if (is_toggle_mode() && is_pressed() && !is_disabled() && !is_playing()) {
				_play_sounds();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_stop_voices();
		} break;

		case NOTIFICATION_UNSUSPENDED:
		case NOTIFICATION_UNPAUSED: {
			// A player that was stopped while it was paused sent no signal.
			_update_voices(false);
		} break;
	}
}

String AudioStreamPad::_get_offered_names() const {
	String names;
	if (sound_bank.is_valid()) {
		for (const KeyValue<Variant, Variant> &sound : sound_bank->get_sounds()) {
			const String sound_name = sound.key;
			if (sound_name.is_empty() || sound_name.contains_char(',')) {
				continue; // The list is separated by commas. Such a name can be typed.
			}
			names += names.is_empty() ? sound_name : "," + sound_name;
		}
	}
	return names;
}

void AudioStreamPad::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "sound_names") {
		p_property.hint_string = vformat("%d/%d:%s", Variant::STRING, PROPERTY_HINT_ENUM_SUGGESTION, _get_offered_names());
	}
}

void AudioStreamPad::_sound_bank_changed() {
	update_configuration_warnings();
	const String names = _get_offered_names();
	if (names != offered_names) { // Not for each new sound, the inspector is built again.
		offered_names = names;
		notify_property_list_changed();
	}
}

PackedStringArray AudioStreamPad::get_configuration_warnings() const {
	PackedStringArray warnings = Pad::get_configuration_warnings();

	bool has_name = false;
	for (const String &sound_name : sound_names) {
		has_name = has_name || !sound_name.is_empty();
	}
	if (sound_bank.is_null() || !has_name) {
		warnings.push_back(RTR("This pad is silent. Set Sound Bank and add a name to Sound Names."));
		return warnings;
	}

	const Dictionary sounds = sound_bank->get_sounds();
	const String file = sound_bank->is_built_in() ? String() : sound_bank->get_path().get_file();
	for (const String &sound_name : sound_names) {
		const Variant *entry = sounds.getptr(StringName(sound_name));
		if (!entry) {
			if (file.is_empty()) {
				warnings.push_back(vformat(RTR("The sound \"%s\" is not in the bank."), sound_name));
			} else {
				warnings.push_back(vformat(RTR("The sound \"%s\" is not in the bank \"%s\"."), sound_name, file));
			}
			continue;
		}
		const Ref<AudioStream> sound = *entry;
		if (sound.is_null()) {
			if (file.is_empty()) {
				warnings.push_back(vformat(RTR("The name \"%s\" has no sound in the bank."), sound_name));
			} else {
				warnings.push_back(vformat(RTR("The name \"%s\" has no sound in the bank \"%s\"."), sound_name, file));
			}
			continue;
		}
		const Ref<AudioStreamWAV> wav = sound; // Does not tell its loop by `has_loop()`.
		const bool loops = sound->has_loop() || (wav.is_valid() && wav->get_loop_mode() != AudioStreamWAV::LOOP_DISABLED);
		if (loops && !is_toggle_mode()) {
			warnings.push_back(vformat(RTR("The sound \"%s\" loops and cannot be stopped with this pad. Turn on Toggle Mode."), sound_name));
		}
	}
	return warnings;
}

void AudioStreamPad::pressed() {
	if (!is_toggle_mode()) {
		_play_sounds();
	}
}

void AudioStreamPad::toggled(bool p_pressed) {
	if (!voices.is_empty() && !voices[0].player->is_inside_tree()) {
		return; // The pad is just entering the tree, `NOTIFICATION_POST_ENTER_TREE` starts the loop.
	}
	// A lit pad of a group that is pressed again plays on. `_pressed_cleared()` stops the loop.
	if (p_pressed && is_pressed() && !(_is_press_repeated() && is_playing())) {
		_play_sounds();
	}
}

void AudioStreamPad::_pressed_cleared() {
	_stop_voices();
}

void AudioStreamPad::_toggle_mode_changed() {
	for (PadVoice &voice : voices) {
		if (!voice.player->has_stream_playback()) {
			voice.hit = 0; // Ended while nobody watched it.
		}
		_watch_player(voice.player, is_toggle_mode());
	}
}

// Only a pad with `toggle_mode` goes out with its last sound. For the others the signal would make each press slower for nothing.
void AudioStreamPad::_watch_player(AudioStreamPlayer *p_player, bool p_watch) {
	const Callable update = callable_mp(this, &AudioStreamPad::_update_voices);
	if (p_watch) {
		p_player->connect(SNAME("playing_changed"), update);
	} else {
		p_player->disconnect(SNAME("playing_changed"), update);
	}
}

AudioStreamPlayer *AudioStreamPad::_get_free_player(const StringName &p_player_name) {
	for (const PadVoice &voice : voices) {
		if (voice.player_name == p_player_name && !voice.player->has_stream_playback()) {
			return voice.player;
		}
	}

	// The first player has the name of the sound, those that overlap are "name #2", "name #3".
	String node_name = p_player_name;
	for (int number = 2; has_node(NodePath(node_name)); number++) {
		node_name = vformat("%s #%d", p_player_name, number);
	}
	PadVoice voice;
	voice.player = memnew(AudioStreamPlayer);
	voice.player_name = p_player_name;
	voice.player->set_name(node_name);
	voice.player->set_bus(bus);
	if (is_toggle_mode()) {
		_watch_player(voice.player, true);
	}
	voices.push_back(voice);
	add_child(voice.player, true, INTERNAL_MODE_BACK);
	if (!voice.player->get_parent()) { // A child of the pad pressed it while the children enter the tree.
		voices.resize(voices.size() - 1);
		memdelete(voice.player);
		return nullptr;
	}
	return voice.player;
}

AudioStreamPad::PadVoice *AudioStreamPad::_find_voice(const Node *p_player) {
	for (PadVoice &voice : voices) {
		if (voice.player == p_player) {
			return &voice;
		}
	}
	return nullptr;
}

void AudioStreamPad::remove_child_notify(Node *p_child) {
	Pad::remove_child_notify(p_child);

	// A script took or freed a player. It does not belong to the pad anymore.
	const PadVoice *voice = _find_voice(p_child);
	if (!voice) {
		return;
	}
	if (is_toggle_mode()) {
		_watch_player(voice->player, false);
	}
	const bool was_playing = voice->hit != 0;
	voices.remove_at(uint32_t(voice - voices.ptr()));
	if (was_playing) {
		callable_mp(this, &AudioStreamPad::_go_out_if_silent).call_deferred();
	}
}

void AudioStreamPad::_start_hit() {
	const Dictionary sounds = sound_bank->get_sounds();
	const float strength_db = velocity_sensitive ? Math::linear_to_db(get_press_velocity()) : 0.0f;
	uint32_t hit = 0;
	for (const PadSound &pad_sound : Vector<PadSound>(pad_sounds)) { // A handler may set other names.
		// The errors name the press, not this helper.
		const Variant *entry = pad_sound.name.is_empty() ? nullptr : sounds.getptr(pad_sound.name);
		if (!entry) {
			_err_print_error("pressed", __FILE__, __LINE__, vformat("The pad \"%s\" cannot play \"%s\": the bank \"%s\" has no such name.", String(get_path()), pad_sound.name, sound_bank->get_path()));
			continue;
		}
		const Ref<AudioStream> sound = *entry;
		if (sound.is_null()) {
			_err_print_error("pressed", __FILE__, __LINE__, vformat("The pad \"%s\" cannot play \"%s\": the name has no sound in the bank \"%s\".", String(get_path()), pad_sound.name, sound_bank->get_path()));
			continue;
		}

		if (hit == 0) {
			if (!is_toggle_mode()) {
				_stop_oldest_hits();
			}
			hit = ++last_hit;
		}

		AudioStreamPlayer *player = _get_free_player(pad_sound.player_name);
		if (!player) {
			return;
		}
		// Bus and volume cost as much as the start itself, so only what is new is set. The bus is always the one of the pad.
		if (player->get_stream() != sound) {
			player->set_stream(sound);
		}
		const float player_volume_db = volume_db + strength_db;
		if (player->get_volume_db() != player_volume_db) {
			player->set_volume_db(player_volume_db);
		}
		PadVoice *voice = _find_voice(player);
		if (!voice) {
			continue; // A handler took the player away.
		}
		voice->strength_db = strength_db;
		voice->hit = hit;
		player->play();
	}
}

void AudioStreamPad::_play_sounds() {
	if (!is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (sound_bank.is_valid()) {
		_start_hit();
	}
	if (is_toggle_mode() && !is_playing()) {
		// Nothing to play, so the pad is not lit. Later, because `toggled(true)` is sent after this.
		callable_mp(this, &AudioStreamPad::_go_out_if_silent).call_deferred();
	}
}

void AudioStreamPad::_go_out_if_silent() {
	if (is_inside_tree() && is_pressed() && !is_playing()) {
		set_pressed(false);
	}
}

void AudioStreamPad::_stop_hit(uint32_t p_hit) {
	for (uint32_t i = 0; i < voices.size(); i++) {
		if (voices[i].hit == p_hit) {
			voices[i].hit = 0; // Before `stop()`, so that `_update_voices()` does not take it for an end.
			voices[i].player->stop();
		}
	}
}

void AudioStreamPad::_stop_oldest_hits() {
	LocalVector<uint32_t> hits;
	for (const PadVoice &voice : voices) {
		if (voice.hit != 0 && voice.player->has_stream_playback() && !hits.has(voice.hit)) {
			hits.push_back(voice.hit);
		}
	}
	hits.sort();
	// Leaves room for one more.
	for (uint32_t i = 0; i + max_polyphony <= hits.size(); i++) {
		_stop_hit(hits[i]);
	}
}

void AudioStreamPad::_stop_voices() {
	for (uint32_t i = 0; i < voices.size(); i++) {
		voices[i].hit = 0;
		voices[i].player->stop();
	}
}

void AudioStreamPad::_update_voices(bool p_playing) {
	bool ended = false;
	for (PadVoice &voice : voices) {
		if (voice.hit != 0 && !voice.player->has_stream_playback()) {
			voice.hit = 0;
			ended = true;
		}
	}
	if (ended && !is_playing()) {
		set_pressed(false); // The pad goes out with its last sound.
	}
}

void AudioStreamPad::set_sound_bank(const Ref<SoundBank> &p_sound_bank) {
	if (sound_bank == p_sound_bank) {
		return;
	}
	if (sound_bank.is_valid()) {
		sound_bank->disconnect_changed(callable_mp(this, &AudioStreamPad::_sound_bank_changed));
	}
	sound_bank = p_sound_bank;
	if (sound_bank.is_valid()) {
		sound_bank->connect_changed(callable_mp(this, &AudioStreamPad::_sound_bank_changed));
	}
	stop();
	_sound_bank_changed();
}

void AudioStreamPad::set_sound_names(const PackedStringArray &p_sound_names) {
	sound_names = p_sound_names;
	pad_sounds.clear();
	for (const String &sound_name : sound_names) {
		pad_sounds.push_back({ sound_name, sound_name.validate_node_name() });
	}
	update_configuration_warnings();
}

void AudioStreamPad::set_bus(const StringName &p_bus) {
	bus = p_bus;
	for (const PadVoice &voice : voices) {
		voice.player->set_bus(bus);
	}
}

void AudioStreamPad::set_volume_db(float p_volume_db) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_volume_db), "The volume of a pad cannot be NAN.");
	volume_db = p_volume_db;
	for (const PadVoice &voice : voices) {
		voice.player->set_volume_db(volume_db + voice.strength_db);
	}
}

void AudioStreamPad::set_max_polyphony(int p_max_polyphony) {
	ERR_FAIL_COND_MSG(p_max_polyphony < 1, vformat("The max polyphony %d of a pad is less than 1.", p_max_polyphony));
	max_polyphony = p_max_polyphony;
}

void AudioStreamPad::stop() {
	if (!is_playing()) {
		return;
	}
	_stop_voices();
	set_pressed(false);
}

bool AudioStreamPad::is_playing() const {
	for (const PadVoice &voice : voices) {
		if (voice.player->has_stream_playback()) {
			return true;
		}
	}
	return false;
}

void AudioStreamPad::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sound_bank", "sound_bank"), &AudioStreamPad::set_sound_bank);
	ClassDB::bind_method(D_METHOD("get_sound_bank"), &AudioStreamPad::get_sound_bank);
	ClassDB::bind_method(D_METHOD("set_sound_names", "sound_names"), &AudioStreamPad::set_sound_names);
	ClassDB::bind_method(D_METHOD("get_sound_names"), &AudioStreamPad::get_sound_names);
	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &AudioStreamPad::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioStreamPad::get_bus);
	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioStreamPad::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioStreamPad::get_volume_db);
	ClassDB::bind_method(D_METHOD("set_max_polyphony", "max_polyphony"), &AudioStreamPad::set_max_polyphony);
	ClassDB::bind_method(D_METHOD("get_max_polyphony"), &AudioStreamPad::get_max_polyphony);
	ClassDB::bind_method(D_METHOD("set_velocity_sensitive", "velocity_sensitive"), &AudioStreamPad::set_velocity_sensitive);
	ClassDB::bind_method(D_METHOD("is_velocity_sensitive"), &AudioStreamPad::is_velocity_sensitive);

	ClassDB::bind_method(D_METHOD("stop"), &AudioStreamPad::stop);
	ClassDB::bind_method(D_METHOD("is_playing"), &AudioStreamPad::is_playing);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sound_bank", PROPERTY_HINT_RESOURCE_TYPE, SoundBank::get_class_static()), "set_sound_bank", "get_sound_bank");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "sound_names", PROPERTY_HINT_TYPE_STRING, vformat("%d/%d:", Variant::STRING, PROPERTY_HINT_ENUM_SUGGESTION)), "set_sound_names", "get_sound_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,or_greater,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_polyphony", PROPERTY_HINT_RANGE, "1,32,1,or_greater"), "set_max_polyphony", "get_max_polyphony");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "velocity_sensitive"), "set_velocity_sensitive", "is_velocity_sensitive");
}
