/**************************************************************************/
/*  audio_stream_player_server.h                                          */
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

#include "core/object/object.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"
#include "scene/animation/tween.h"

class Node;

// Knows every AudioStreamPlayer, AudioStreamPlayer2D and AudioStreamPlayer3D in the scene tree of the
// running game and finds them by name or path. The players add and remove themselves in
// AudioStreamPlayerInternal. Main thread only.
class AudioStreamPlayerServer : public Object {
	GDCLASS(AudioStreamPlayerServer, Object);

	static AudioStreamPlayerServer *singleton;

	struct PlayerEntry {
		ObjectID player_id;
		Ref<Tween> volume_tween; // Only while a command fades `volume_db`.
	};

	LocalVector<PlayerEntry> players; // In the order of entering the tree.
	HashSet<ObjectID> ignored_players; // Theme sounds, until they leave the tree.

	int64_t _find_entry(ObjectID p_player_id) const;
	static bool _is_playing(Node *p_player);
	// Empty if the pattern can fit a player.
	static String _get_pattern_error(const String &p_pattern);
	static bool _fits_pattern(const Node *p_player, const String &p_pattern);

protected:
	static void _bind_methods();

public:
	static AudioStreamPlayerServer *get_singleton() { return singleton; }

	TypedArray<Node> get_players() const;
	TypedArray<Node> get_playing_players() const;
	Node *find_player(const String &p_pattern) const;
	TypedArray<Node> find_players(const String &p_pattern) const;

	// Called by the players, not bound.
	void add_player(Node *p_player);
	void remove_player(Node *p_player);
	void ignore_player(Node *p_player); // Before the player enters the tree.
	void notify_playing_changed(Node *p_player, bool p_playing);

	AudioStreamPlayerServer();
	~AudioStreamPlayerServer();
};
