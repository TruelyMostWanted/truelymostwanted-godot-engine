/**************************************************************************/
/*  audio_stream_player_server.cpp                                        */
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

#include "audio_stream_player_server.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/os/thread.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

AudioStreamPlayerServer *AudioStreamPlayerServer::singleton = nullptr;

#define AUDIO_PLAYERS_MAIN_THREAD_V(m_retval) \
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), m_retval, "AudioStreamPlayerServer: call it on the main thread only.")

// Calls `p_function` with the player as its own class. The three players share only Node.
template <typename F>
static bool _with_player(Node *p_player, F p_function) {
	if (AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(p_player)) {
		return p_function(player);
	}
#ifndef _2D_DISABLED
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(p_player)) {
		return p_function(player_2d);
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(p_player)) {
		return p_function(player_3d);
	}
#endif // _3D_DISABLED
	return false;
}

// Returns for how many players `p_function` returned true. A handler of `playing_changed` may free or remove
// players that are still to come, these are skipped.
template <typename F>
static int _change_players(const TypedArray<Node> &p_players, F p_function) {
	int changed = 0;
	for (int i = 0; i < p_players.size(); i++) {
		Node *player = Object::cast_to<Node>(p_players[i].get_validated_object());
		if (player && player->is_inside_tree() && _with_player(player, p_function)) {
			changed++;
		}
	}
	return changed;
}

int64_t AudioStreamPlayerServer::_find_entry(ObjectID p_player_id) const {
	// From the end: players that come and go are mostly the newest ones.
	for (int64_t i = int64_t(players.size()) - 1; i >= 0; i--) {
		if (players[i].player_id == p_player_id) {
			return i;
		}
	}
	return -1;
}

bool AudioStreamPlayerServer::_is_playing(Node *p_player) {
	// The same rule as `playing_changed`: a playback that is not paused.
	return _with_player(p_player, [](auto *p_typed) { return p_typed->has_stream_playback() && !p_typed->get_stream_paused(); });
}

bool AudioStreamPlayerServer::_is_paused(Node *p_player) {
	return _with_player(p_player, [](auto *p_typed) { return p_typed->has_stream_playback() && p_typed->get_stream_paused(); });
}

String AudioStreamPlayerServer::_get_pattern_error(const String &p_pattern) {
	if (p_pattern.is_empty()) {
		return "The pattern is empty. Use \"*\" to find every player.";
	}
	if (p_pattern.contains_char('/') && p_pattern[0] != '/' && p_pattern[0] != '*' && p_pattern[0] != '?') {
		return vformat("The pattern \"%s\" can never fit: a path starts with \"/root\". Did you mean \"*/%s\"?", p_pattern, p_pattern);
	}
	return String();
}

bool AudioStreamPlayerServer::_fits_pattern(const Node *p_player, const String &p_pattern) {
	const String text = p_pattern.contains_char('/') ? String(p_player->get_path()) : String(p_player->get_name());
	return text.match(p_pattern);
}

TypedArray<Node> AudioStreamPlayerServer::get_players() const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	for (const PlayerEntry &entry : players) {
		if (Node *player = ObjectDB::get_instance<Node>(entry.player_id)) {
			found.push_back(player);
		}
	}
	return found;
}

TypedArray<Node> AudioStreamPlayerServer::get_playing_players() const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _is_playing(player)) {
			found.push_back(player);
		}
	}
	return found;
}

Node *AudioStreamPlayerServer::find_player(const String &p_pattern) const {
	AUDIO_PLAYERS_MAIN_THREAD_V(nullptr);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), nullptr, error);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _fits_pattern(player, p_pattern)) {
			return player;
		}
	}
	return nullptr;
}

TypedArray<Node> AudioStreamPlayerServer::find_players(const String &p_pattern) const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), found, error);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _fits_pattern(player, p_pattern)) {
			found.push_back(player);
		}
	}
	return found;
}

int AudioStreamPlayerServer::play(const String &p_pattern, float p_from_position) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	ERR_FAIL_COND_V_MSG(p_from_position < 0.0f, 0, "The position to play from cannot be negative.");
	return _change_players(find_players(p_pattern), [p_from_position](auto *p_player) {
		if (p_player->get_stream().is_null()) {
			return false;
		}
		p_player->play(p_from_position);
		return p_player->has_stream_playback();
	});
}

int AudioStreamPlayerServer::stop(const String &p_pattern, float p_fade_time) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [p_fade_time](auto *p_player) {
		if (!p_player->has_stream_playback()) {
			return false;
		}
		if (p_fade_time > 0.0f && !p_player->get_stream_paused()) {
			p_player->fade_out(p_fade_time);
		} else {
			p_player->stop(); // A fade does not run on a paused player.
		}
		return true;
	});
}

int AudioStreamPlayerServer::pause(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](auto *p_player) {
		if (!_is_playing(p_player)) {
			return false;
		}
		p_player->set_stream_paused(true);
		return p_player->get_stream_paused();
	});
}

int AudioStreamPlayerServer::resume(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](auto *p_player) {
		if (!_is_paused(p_player)) {
			return false;
		}
		p_player->set_stream_paused(false);
		return true;
	});
}

AudioStreamPlayer *AudioStreamPlayerServer::get_or_add_global_player(const StringName &p_name) {
	AUDIO_PLAYERS_MAIN_THREAD_V(nullptr);
	const String name = p_name;
	ERR_FAIL_COND_V_MSG(name.is_empty(), nullptr, "A global player needs a name.");
	const String valid_name = name.validate_node_name();
	for (int i = 0; i < name.length(); i++) {
		ERR_FAIL_COND_V_MSG(name[i] != valid_name[i], nullptr, vformat("A global player cannot be called \"%s\": a node name must not contain \"%s\".", name, String::chr(name[i])));
	}

	const SceneTree *tree = SceneTree::get_singleton();
	const Window *root = tree && !Engine::get_singleton()->is_editor_hint() ? tree->get_root() : nullptr;
	Node *global_players = root ? root->get_node_or_null(NodePath("GlobalPlayers")) : nullptr;
	ERR_FAIL_COND_V_MSG(!global_players || !global_players->is_inside_tree(), nullptr, vformat("The global player \"%s\" is not available: global players exist only in the scene tree of the running game.", name));

	if (Node *existing = global_players->get_node_or_null(NodePath(name))) {
		if (!existing->is_queued_for_deletion()) {
			AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(existing);
			ERR_FAIL_NULL_V_MSG(player, nullptr, vformat("The global player \"%s\" is not available: a node of another class has this name.", name));
			return player;
		}
		global_players->remove_child(existing); // Still freed at the end of the frame.
	}

	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_name(name);
	global_players->add_child(player);
	if (!player->get_parent()) {
		memdelete(player); // Called while another global player leaves the tree, `add_child()` printed the error.
		return nullptr;
	}
	return player;
}

void AudioStreamPlayerServer::add_player(Node *p_player) {
	const ObjectID player_id = p_player->get_instance_id();
	if (Engine::get_singleton()->is_editor_hint() || ignored_players.has(player_id)) {
		return;
	}
	PlayerEntry entry;
	entry.player_id = player_id;
	players.push_back(entry);
}

void AudioStreamPlayerServer::remove_player(Node *p_player) {
	const ObjectID player_id = p_player->get_instance_id();
	ignored_players.erase(player_id);
	const int64_t index = _find_entry(player_id);
	if (index >= 0) {
		players.remove_at(index); // Keeps the order.
	}
}

void AudioStreamPlayerServer::ignore_player(Node *p_player) {
	ignored_players.insert(p_player->get_instance_id());
}

void AudioStreamPlayerServer::notify_playing_changed(Node *p_player, bool p_playing) {
	if (_find_entry(p_player->get_instance_id()) >= 0) {
		emit_signal(SNAME("playing_changed"), p_player, p_playing);
	}
}

void AudioStreamPlayerServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_players"), &AudioStreamPlayerServer::get_players);
	ClassDB::bind_method(D_METHOD("get_playing_players"), &AudioStreamPlayerServer::get_playing_players);
	ClassDB::bind_method(D_METHOD("find_player", "pattern"), &AudioStreamPlayerServer::find_player);
	ClassDB::bind_method(D_METHOD("find_players", "pattern"), &AudioStreamPlayerServer::find_players);
	ClassDB::bind_method(D_METHOD("play", "pattern", "from_position"), &AudioStreamPlayerServer::play, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("stop", "pattern", "fade_time"), &AudioStreamPlayerServer::stop, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("pause", "pattern"), &AudioStreamPlayerServer::pause);
	ClassDB::bind_method(D_METHOD("resume", "pattern"), &AudioStreamPlayerServer::resume);
	ClassDB::bind_method(D_METHOD("get_or_add_global_player", "name"), &AudioStreamPlayerServer::get_or_add_global_player);

	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_RESOURCE_TYPE, Node::get_class_static()), PropertyInfo(Variant::BOOL, "playing")));
}

AudioStreamPlayerServer::AudioStreamPlayerServer() {
	singleton = this;
}

AudioStreamPlayerServer::~AudioStreamPlayerServer() {
	singleton = nullptr;
}
