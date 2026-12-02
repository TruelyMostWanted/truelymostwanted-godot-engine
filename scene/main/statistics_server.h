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
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"
#include "scene/resources/statistic.h"
#include "scene/resources/statistic_state.h"

// Holds the values of the registered statistics (#651), clamps and converts them, and saves them per player as a
// ConfigFile (section `statistics`). A game loads the file in Main::start() before its autoloads, saves on quit, on focus
// loss and pause, and every `auto_save_interval` with AUTO_SAVE_INTERVAL; the editor never saves on its own. Main thread only.
class StatisticsServer : public Object {
	GDCLASS(StatisticsServer, Object);

public:
	enum AutoSave {
		AUTO_SAVE_ON_UNLOCK,
		AUTO_SAVE_INTERVAL,
		AUTO_SAVE_NEVER,
	};

	static constexpr const char *SETTING_SAVE_PATH = "application/achievements/save_path";
	static constexpr const char *SETTING_AUTO_SAVE = "application/achievements/auto_save";
	static constexpr const char *SETTING_AUTO_SAVE_INTERVAL = "application/achievements/auto_save_interval";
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

	static StatisticsServer *singleton;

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

protected:
	static void _bind_methods();

public:
	static StatisticsServer *get_singleton() { return singleton; }

	Error register_statistic(const Ref<Statistic> &p_statistic);
	Error unregister_statistic(const StringName &p_id);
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

	// Engine hooks, not bound. start(): Main::start() of a game loads the file and enables the auto saves.
	void start();
	// Main::iteration(): saves when AUTO_SAVE_INTERVAL is due.
	void process();
	// SceneTree on focus loss and pause (the web has no visibilitychange hook): saves unless AUTO_SAVE_NEVER.
	void save_on_suspend();
	// Main::cleanup(): saves on quit and releases the definitions.
	void finish();

	StatisticsServer();
	~StatisticsServer();
};

VARIANT_ENUM_CAST(StatisticsServer::AutoSave);
