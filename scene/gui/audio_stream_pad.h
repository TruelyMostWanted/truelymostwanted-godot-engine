/**************************************************************************/
/*  audio_stream_pad.h                                                    */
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

#include "core/templates/local_vector.h"
#include "scene/gui/pad.h"
#include "scene/resources/audio/sound_bank.h"

class AudioStreamPlayer;

// A pad that plays sounds of a SoundBank by name, as hits that overlap or as a loop (#929).
class AudioStreamPad : public Pad {
	GDCLASS(AudioStreamPad, Pad);

	// A name of `sound_names`, ready for the press.
	struct PadSound {
		StringName name; // In the bank.
		StringName player_name; // The same without characters that no node can have.
	};

	// One sound of one hit. The player is an internal child and is used again. The voice ends when the player leaves the pad.
	struct PadVoice {
		AudioStreamPlayer *player = nullptr;
		StringName player_name; // Without a number, players of the same name overlap.
		uint32_t hit = 0; // Number of the press, 0 if the voice is free.
		float strength_db = 0.0f; // Fixed per hit, added to `volume_db`.
	};

	Ref<SoundBank> sound_bank;
	PackedStringArray sound_names;
	Vector<PadSound> pad_sounds; // One for each of `sound_names`.
	String offered_names; // The list of the inspector for `sound_names`, from the bank.
	StringName bus = "Master";
	LocalVector<PadVoice> voices;
	float volume_db = 0.0f;
	int32_t max_polyphony = 4;
	uint32_t last_hit = 0;
	bool velocity_sensitive = true;

	String _get_offered_names() const;
	void _sound_bank_changed();
	AudioStreamPlayer *_get_free_player(const StringName &p_player_name);
	PadVoice *_find_voice(const Node *p_player);
	void _start_hit();
	void _play_sounds();
	void _go_out_if_silent();
	void _stop_hit(uint32_t p_hit);
	void _stop_oldest_hits();
	void _stop_voices();
	void _watch_player(AudioStreamPlayer *p_player, bool p_watch);
	void _update_voices(bool p_playing);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	virtual void remove_child_notify(Node *p_child) override;
	virtual void pressed() override;
	virtual void toggled(bool p_pressed) override;
	virtual void _pressed_cleared() override;
	virtual void _toggle_mode_changed() override;
	virtual bool _has_press_sound() const override { return false; }

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_sound_bank(const Ref<SoundBank> &p_sound_bank);
	Ref<SoundBank> get_sound_bank() const { return sound_bank; }
	void set_sound_names(const PackedStringArray &p_sound_names);
	PackedStringArray get_sound_names() const { return sound_names; }
	void set_bus(const StringName &p_bus);
	StringName get_bus() const { return bus; }
	void set_volume_db(float p_volume_db);
	float get_volume_db() const { return volume_db; }
	void set_max_polyphony(int p_max_polyphony);
	int get_max_polyphony() const { return max_polyphony; }
	void set_velocity_sensitive(bool p_velocity_sensitive) { velocity_sensitive = p_velocity_sensitive; }
	bool is_velocity_sensitive() const { return velocity_sensitive; }

	void stop();
	bool is_playing() const;
};
