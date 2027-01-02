/**************************************************************************/
/*  statistics_server.h                                                   */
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
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/statistic_state.h"
#include "scene/resources/statistics.h"

class PCKMountResult;

// Holds the values of the statistics of the loaded `Statistics` resources (#651, #659), clamps and converts them, and
// saves them per player as a ConfigFile (section `statistics`, file `analytics/statistics/values`). With `analytics/statistics/enabled` a game
// loads the file and `analytics/statistics/definitions` in Main::start() before its autoloads, loads `statistics.json` of mounted
// packs with `analytics/statistics/auto_load_packs`, saves on quit, on focus loss and in the background, and every `auto_save_interval` with
// AUTO_SAVE_INTERVAL; the editor never saves on its own. The calls from code work without `enabled`. Main thread only.
class StatisticsServer : public Object {
	GDCLASS(StatisticsServer, Object);

public:
	enum AutoSave {
		AUTO_SAVE_ON_UNLOCK,
		AUTO_SAVE_INTERVAL,
		AUTO_SAVE_NEVER,
	};

	static constexpr const char *SETTING_ENABLED = "analytics/statistics/enabled";
	static constexpr const char *SETTING_DEFINITIONS = "analytics/statistics/definitions";
	static constexpr const char *SETTING_VALUES = "analytics/statistics/values";
	static constexpr const char *SETTING_AUTO_SAVE = "analytics/statistics/auto_save";
	static constexpr const char *SETTING_AUTO_SAVE_INTERVAL = "analytics/statistics/auto_save_interval";
	static constexpr const char *SETTING_AUTO_LOAD_PACKS = "analytics/statistics/auto_load_packs";
	static constexpr const char *SAVE_SECTION = "statistics";
	static constexpr const char *SAVE_TIME_SECTION = "statistics_changed_time"; // Unix time of the last change per id; old files have none.

private:
	// A registered statistic with its value, or only a value from the save file whose id is not registered (yet).
	struct Entry {
		Ref<Statistic> statistic;
		Variant value;
		int64_t changed_time = 0; // Unix time of the last change; 0 for a loaded value.
		bool from_sync = false;
	};

	struct Loaded {
		Ref<Statistics> statistics;
		LocalVector<Ref<Statistic>> definitions; // With the id prefix of the resource.
		uint64_t sequence = 0; // Load order: on equal priority the later resource wins.
	};

	static StatisticsServer *singleton;

	HashMap<StringName, Loaded> resources;
	HashMap<String, LocalVector<StringName>> pack_statistics; // Pack path -> ids loaded by auto_load_packs.
	uint64_t next_sequence = 0;
	HashMap<StringName, Entry> entries;
	String save_path;
	bool started = false;
	bool dirty = false;
	uint64_t last_save_msec = 0;

	Entry *_find_registered(const StringName &p_id, const char *p_method);
	enum ChangeMode {
		CHANGE_SET,
		CHANGE_ADD,
		CHANGE_SUBTRACT,
		CHANGE_RAISE,
		CHANGE_LOWER,
		CHANGE_SYNC,
	};

	Error _change(const StringName &p_id, const Variant &p_value, ChangeMode p_mode);
	void _statistic_changed(const StringName &p_id);
	void _rebuild();
	// Moves <file>.tmp to a missing <file> when every line in it is whole: the last copy after a failed move.
	// Returns false if such a <file>.tmp cannot be moved.
	static bool _restore_temp_file(const String &p_path);
	Error _load_statistics(const String &p_path, StringName *r_id, bool p_skip_loaded);
	void _pack_mounted(const String &p_path, const Ref<PCKMountResult> &p_result);
	void _pack_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result);

protected:
	static void _bind_methods();

public:
	static StatisticsServer *get_singleton() { return singleton; }

	Error load_statistics(const String &p_path);
	Error add_statistics(const Ref<Statistics> &p_statistics);
	Error unload_statistics(const StringName &p_id);
	bool has_statistics(const StringName &p_id) const;
	Ref<Statistics> get_statistics(const StringName &p_id) const;
	TypedArray<StringName> get_loaded_ids() const;

	bool has_statistic(const StringName &p_id) const;
	Ref<Statistic> get_statistic(const StringName &p_id) const;
	TypedArray<StringName> get_statistic_ids() const;

	Error set_value(const StringName &p_id, const Variant &p_value);
	Error add_value(const StringName &p_id, const Variant &p_amount);
	Error subtract_value(const StringName &p_id, const Variant &p_amount);
	Error raise_value(const StringName &p_id, const Variant &p_value);
	Error lower_value(const StringName &p_id, const Variant &p_value);
	Variant get_value(const StringName &p_id) const;
	Ref<StatisticState> get_state(const StringName &p_id) const;
	TypedArray<StatisticState> get_states() const;
	Error reset_value(const StringName &p_id);
	Error sync_value(const StringName &p_id, const Variant &p_value);

	void set_save_path(const String &p_path);
	String get_save_path() const;
	bool is_dirty() const { return dirty; }
	Error save();
	Error load();

	// Engine hooks, not bound. start(): Main::start() of a game with `analytics/statistics/enabled` loads the file and the definitions
	// and enables the auto saves.
	void start();
	// Main::iteration(): saves when AUTO_SAVE_INTERVAL is due.
	void process();
	// SceneTree on focus loss and in the background, after the signals of ApplicationServer: saves unless AUTO_SAVE_NEVER.
	void save_on_suspend();
	// AchievementsServer after an unlock: saves a dirty file with AUTO_SAVE_ON_UNLOCK.
	void save_on_unlock();
	// Main::cleanup(): saves on quit and releases the definitions.
	void finish();

	StatisticsServer();
	~StatisticsServer();
};

VARIANT_ENUM_CAST(StatisticsServer::AutoSave);
