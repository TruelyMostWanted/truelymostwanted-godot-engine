/**************************************************************************/
/*  achievements_server.h                                                 */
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
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/achievement_state.h"
#include "scene/resources/achievements.h"

class PCKMountResult;

// Holds the achievements of the loaded `Achievements` resources and their unlock state (#652, #659). It reacts to the
// signals of StatisticsServer: an index statistic -> achievements makes a statistic change check only the achievements
// that use it. The unlock times are saved as the section `achievements` of the file `analytics/achievements/states`. With
// `analytics/achievements/enabled` a game loads the file and `analytics/achievements/definitions` in Main::start() before its autoloads,
// loads `achievements.json` of mounted packs with `analytics/achievements/auto_load_packs` and saves by `analytics/achievements/auto_save`.
// The calls from code work without `enabled`. Main thread only.
class AchievementsServer : public Object {
	GDCLASS(AchievementsServer, Object);

public:
	enum AutoSave {
		AUTO_SAVE_ON_UNLOCK,
		AUTO_SAVE_INTERVAL,
		AUTO_SAVE_NEVER,
	};

	static constexpr const char *SETTING_ENABLED = "analytics/achievements/enabled";
	static constexpr const char *SETTING_DEFINITIONS = "analytics/achievements/definitions";
	static constexpr const char *SETTING_STATES = "analytics/achievements/states";
	static constexpr const char *SETTING_AUTO_SAVE = "analytics/achievements/auto_save";
	static constexpr const char *SETTING_AUTO_SAVE_INTERVAL = "analytics/achievements/auto_save_interval";
	static constexpr const char *SETTING_AUTO_LOAD_PACKS = "analytics/achievements/auto_load_packs";
	static constexpr const char *SAVE_SECTION = "achievements";

private:
	struct Loaded {
		Ref<Achievements> achievements;
		uint64_t sequence = 0; // Load order: on equal priority the later resource wins.
	};

	struct Definition {
		Ref<Achievement> achievement;
		LocalVector<StringName> statistics; // The statistic id of each condition.
	};

	struct Unlock {
		int64_t time = 0;
		bool from_sync = false;
	};

	static AchievementsServer *singleton;

	HashMap<StringName, Loaded> resources;
	HashMap<StringName, Definition> achievements;
	HashMap<StringName, LocalVector<StringName>> index; // statistic -> achievements that use it.
	HashMap<StringName, Unlock> unlocks; // Also of achievements whose resource is not loaded.
	HashMap<String, LocalVector<StringName>> pack_achievements; // Pack path -> ids loaded by auto_load_packs.
	uint64_t next_sequence = 0;
	String save_path;
	bool started = false;
	bool dirty = false;
	uint64_t last_save_msec = 0;

	const Definition *_find(const StringName &p_id, const char *p_method) const;
	void _rebuild();
	// The current value of the statistic of a condition; false if the statistic is not registered.
	bool _get_statistic_value(const StringName &p_statistic, double &r_value) const;
	bool _is_met(const Definition &p_definition) const;
	void _check(const StringName &p_id);
	void _check_all();
	Error _unlock(const StringName &p_id, int64_t p_time, bool p_from_sync);
	Error _load_achievements(const String &p_path, StringName *r_id, bool p_skip_loaded);
	// Moves <file>.tmp to a missing <file> when every line in it is whole: the last copy after a failed move.
	// Returns false if such a <file>.tmp cannot be moved.
	static bool _restore_temp_file(const String &p_path);

	void _statistic_changed(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync);
	void _statistics_loaded();
	void _pack_mounted(const String &p_path, const Ref<PCKMountResult> &p_result);
	void _pack_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result);

protected:
	static void _bind_methods();

public:
	static AchievementsServer *get_singleton() { return singleton; }

	Error load_achievements(const String &p_path);
	Error add_achievements(const Ref<Achievements> &p_achievements);
	Error unload_achievements(const StringName &p_id);
	bool has_achievements(const StringName &p_id) const;
	Ref<Achievements> get_achievements(const StringName &p_id) const;
	TypedArray<StringName> get_loaded_ids() const;

	bool has_achievement(const StringName &p_id) const;
	Ref<Achievement> get_achievement(const StringName &p_id) const;
	TypedArray<StringName> get_achievement_ids() const;

	Error unlock(const StringName &p_id);
	Error sync_unlock(const StringName &p_id, int64_t p_time = 0);
	Error reset(const StringName &p_id);
	bool is_unlocked(const StringName &p_id) const;
	int64_t get_unlock_time(const StringName &p_id) const;
	double get_progress(const StringName &p_id) const;
	PackedFloat64Array get_condition_progress(const StringName &p_id, int p_index) const;
	Ref<AchievementState> get_state(const StringName &p_id) const;
	TypedArray<AchievementState> get_states() const;

	void set_save_path(const String &p_path);
	String get_save_path() const;
	bool is_dirty() const { return dirty; }
	Error save();
	Error load();

	// Engine hooks, not bound; called next to the StatisticsServer hooks, they do nothing without `analytics/achievements/enabled`. start(): Main::start() of a game.
	void start();
	void process();
	// SceneTree on focus loss and in the background, after the signals of ApplicationServer.
	void save_on_suspend();
	void finish();

	AchievementsServer();
	~AchievementsServer();
};

VARIANT_ENUM_CAST(AchievementsServer::AutoSave);
