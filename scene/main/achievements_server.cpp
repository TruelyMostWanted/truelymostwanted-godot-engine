/**************************************************************************/
/*  achievements_server.cpp                                               */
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

#include "achievements_server.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/pck_mount_result.h"
#include "core/io/pck_package_server.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/os/time.h"
#include "scene/main/statistics_server.h"

AchievementsServer *AchievementsServer::singleton = nullptr;

#define ACHIEVEMENTS_MAIN_THREAD_V(m_retval) \
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), m_retval, "AchievementsServer: call it on the main thread only.")

static int64_t _achievement_now() {
	return int64_t(Time::get_singleton()->get_unix_time_from_system());
}

const AchievementsServer::Definition *AchievementsServer::_find(const StringName &p_id, const char *p_method) const {
	const Definition *definition = achievements.getptr(p_id);
	ERR_FAIL_NULL_V_MSG(definition, nullptr, vformat("AchievementsServer.%s(): unknown achievement \"%s\".", p_method, p_id));
	return definition;
}

void AchievementsServer::_rebuild() {
	achievements.clear();
	index.clear();

	// Lower priority first, so a higher one overwrites an achievement of the same id; equal: the later load wins.
	struct ResourceOrder {
		_FORCE_INLINE_ bool operator()(const Loaded *p_a, const Loaded *p_b) const {
			const int priority_a = p_a->achievements->get_priority();
			const int priority_b = p_b->achievements->get_priority();
			return priority_a != priority_b ? priority_a < priority_b : p_a->sequence < p_b->sequence;
		}
	};
	LocalVector<const Loaded *> order;
	for (const KeyValue<StringName, Loaded> &kv : resources) {
		order.push_back(&kv.value);
	}
	order.sort_custom<ResourceOrder>();

	for (const Loaded *entry : order) {
		const Ref<Achievements> &resource = entry->achievements;
		for (const Variant &item : resource->get_entries()) {
			const Ref<Achievement> achievement = item;
			if (achievement.is_null() || achievement->get_id() == StringName()) {
				continue;
			}
			Definition definition;
			definition.achievement = achievement;
			for (const Variant &condition_item : achievement->get_conditions()) {
				const Ref<AchievementCondition> condition = condition_item;
				definition.statistics.push_back(condition.is_valid() ? condition->get_statistic() : StringName());
			}
			achievements[resource->get_prefixed_id(achievement->get_id())] = definition;
		}
	}

	for (const KeyValue<StringName, Definition> &kv : achievements) {
		for (const StringName &statistic : kv.value.statistics) {
			LocalVector<StringName> &users = index[statistic];
			// Keys are unique, so a duplicate can only be the previous entry (one achievement names a statistic twice).
			if (users.is_empty() || users[users.size() - 1] != kv.key) {
				users.push_back(kv.key);
			}
		}
	}
}

bool AchievementsServer::_get_statistic_value(const StringName &p_statistic, double &r_value) const {
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (!statistics || !statistics->has_statistic(p_statistic)) {
		r_value = 0.0;
		return false;
	}
	r_value = statistics->get_value(p_statistic);
	return true;
}

bool AchievementsServer::_is_met(const Definition &p_definition) const {
	const TypedArray<AchievementCondition> conditions = p_definition.achievement->get_conditions();
	if (conditions.is_empty()) {
		return false; // Unlocked by code only.
	}
	const bool match_any = p_definition.achievement->get_match_mode() == Achievement::MATCH_ANY;
	for (int i = 0; i < conditions.size(); i++) {
		const Ref<AchievementCondition> condition = conditions[i];
		double value;
		const bool met = condition.is_valid() && i < (int)p_definition.statistics.size() && _get_statistic_value(p_definition.statistics[i], value) && condition->is_met(value);
		if (met && match_any) {
			return true;
		}
		if (!met && !match_any) {
			return false;
		}
	}
	return !match_any;
}

void AchievementsServer::_check(const StringName &p_id) {
	const Definition *definition = achievements.getptr(p_id);
	if (!definition || unlocks.has(p_id)) {
		return;
	}
	if (_is_met(*definition)) {
		_unlock(p_id, _achievement_now(), false);
	} else {
		emit_signal(SNAME("achievement_progress_changed"), p_id);
	}
}

void AchievementsServer::_check_all() {
	LocalVector<StringName> ids;
	for (const KeyValue<StringName, Definition> &kv : achievements) {
		if (!unlocks.has(kv.key) && _is_met(kv.value)) {
			ids.push_back(kv.key);
		}
	}
	for (const StringName &id : ids) {
		_unlock(id, _achievement_now(), false);
	}
}

Error AchievementsServer::_unlock(const StringName &p_id, int64_t p_time, bool p_from_sync) {
	if (unlocks.has(p_id)) {
		return OK; // No second signal.
	}
	unlocks.insert(p_id, Unlock{ p_time, p_from_sync });
	dirty = true;
	emit_signal(SNAME("achievement_unlocked"), p_id, p_from_sync);
	if (started && GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) == AUTO_SAVE_ON_UNLOCK) {
		StatisticsServer *statistics = StatisticsServer::get_singleton();
		if (statistics) {
			statistics->save_on_unlock();
		}
		save();
	}
	return OK;
}

void AchievementsServer::_statistic_changed(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync) {
	const LocalVector<StringName> *users = index.getptr(p_id);
	if (!users) {
		return; // Most changes end here: no achievement reads this statistic.
	}
	// A copy: a listener of the signals may load or unload achievements, which rebuilds the index.
	const LocalVector<StringName> ids(*users);
	for (const StringName &id : ids) {
		_check(id);
	}
}

void AchievementsServer::_statistics_loaded() {
	_check_all();
}

void AchievementsServer::_pack_mounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	if (p_result.is_null() || !GLOBAL_GET(SETTING_ENABLED) || !GLOBAL_GET(SETTING_AUTO_LOAD_PACKS)) {
		return;
	}
	for (const String &file : p_result->get_added_files()) {
		if (file.get_file() != "achievements.json") {
			continue;
		}
		StringName id;
		if (_load_achievements(file, &id, true) == OK) {
			LocalVector<StringName> &ids = pack_achievements[p_path];
			if (!ids.has(id)) {
				ids.push_back(id);
			}
		}
	}
}

void AchievementsServer::_pack_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	LocalVector<StringName> *ids = pack_achievements.getptr(p_path);
	if (!ids) {
		return;
	}
	const LocalVector<StringName> loaded(*ids);
	pack_achievements.erase(p_path);
	for (const StringName &id : loaded) {
		if (resources.has(id)) {
			unload_achievements(id); // The unlock state stays.
		}
	}
}

Error AchievementsServer::_load_achievements(const String &p_path, StringName *r_id, bool p_skip_loaded) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.load_achievements(): the path is empty.");
	Ref<Achievements> loaded;
	if (p_path.get_extension().to_lower() == "json") {
		Error error = OK;
		const String text = FileAccess::get_file_as_string(p_path, &error);
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("AchievementsServer.load_achievements(): could not read \"%s\".", p_path));
		loaded.instantiate();
		error = loaded->parse_json(text, p_path.get_base_dir());
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("AchievementsServer.load_achievements(): \"%s\" is not a valid achievements.json.", p_path));
	} else {
		loaded = ResourceLoader::load(p_path);
		ERR_FAIL_COND_V_MSG(loaded.is_null(), ERR_FILE_UNRECOGNIZED, vformat("AchievementsServer.load_achievements(): \"%s\" is not an Achievements resource.", p_path));
	}
	if (p_skip_loaded && resources.has(loaded->get_id())) {
		return ERR_ALREADY_EXISTS; // Silent: a pack may carry achievements that are loaded already.
	}
	const Error error = add_achievements(loaded);
	if (error == OK && r_id) {
		*r_id = loaded->get_id();
	}
	return error;
}

Error AchievementsServer::load_achievements(const String &p_path) {
	return _load_achievements(p_path, nullptr, false);
}

Error AchievementsServer::add_achievements(const Ref<Achievements> &p_achievements) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_achievements.is_null(), ERR_INVALID_PARAMETER, "AchievementsServer.add_achievements(): the achievements resource is null.");
	const StringName id = p_achievements->get_id();
	ERR_FAIL_COND_V_MSG(resources.has(id), ERR_ALREADY_EXISTS, vformat("AchievementsServer.add_achievements(): an achievements resource with the id \"%s\" is already loaded.", id));

	HashSet<StringName> seen_ids;
	for (const Variant &item : p_achievements->get_entries()) {
		const Ref<Achievement> achievement = item;
		if (achievement.is_null() || achievement->get_id() == StringName()) {
			continue;
		}
		const uint32_t count = seen_ids.size();
		seen_ids.insert(achievement->get_id());
		if (seen_ids.size() == count) {
			WARN_PRINT(vformat("AchievementsServer.add_achievements(): \"%s\" has the achievement id \"%s\" more than once; the last one counts.", id, achievement->get_id()));
		}
	}

	Loaded entry;
	entry.achievements = p_achievements;
	entry.sequence = next_sequence++;
	resources.insert(id, entry);
	_rebuild();
	emit_signal(SNAME("achievements_loaded"), id);
	// Saved statistic values may already meet the conditions of the new achievements.
	_check_all();
	return OK;
}

Error AchievementsServer::unload_achievements(const StringName &p_id) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(!resources.has(p_id), ERR_DOES_NOT_EXIST, vformat("AchievementsServer.unload_achievements(): no achievements resource with the id \"%s\" is loaded.", p_id));
	resources.erase(p_id);
	_rebuild();
	emit_signal(SNAME("achievements_unloaded"), p_id);
	return OK;
}

bool AchievementsServer::has_achievements(const StringName &p_id) const {
	return resources.has(p_id);
}

Ref<Achievements> AchievementsServer::get_achievements(const StringName &p_id) const {
	const Loaded *entry = resources.getptr(p_id);
	return entry ? entry->achievements : Ref<Achievements>();
}

TypedArray<StringName> AchievementsServer::get_loaded_ids() const {
	TypedArray<StringName> result;
	for (const KeyValue<StringName, Loaded> &kv : resources) {
		result.push_back(kv.key);
	}
	return result;
}

bool AchievementsServer::has_achievement(const StringName &p_id) const {
	return achievements.has(p_id);
}

Ref<Achievement> AchievementsServer::get_achievement(const StringName &p_id) const {
	const Definition *definition = achievements.getptr(p_id);
	return definition ? definition->achievement : Ref<Achievement>();
}

TypedArray<StringName> AchievementsServer::get_achievement_ids() const {
	TypedArray<StringName> result;
	for (const KeyValue<StringName, Definition> &kv : achievements) {
		result.push_back(kv.key);
	}
	return result;
}

Error AchievementsServer::unlock(const StringName &p_id) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	if (!_find(p_id, "unlock")) {
		return ERR_DOES_NOT_EXIST;
	}
	return _unlock(p_id, _achievement_now(), false);
}

Error AchievementsServer::sync_unlock(const StringName &p_id, int64_t p_time) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	if (!_find(p_id, "sync_unlock")) {
		return ERR_DOES_NOT_EXIST;
	}
	return _unlock(p_id, p_time > 0 ? p_time : _achievement_now(), true);
}

Error AchievementsServer::reset(const StringName &p_id) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	// Also the saved state of an achievement whose resource is not loaded.
	ERR_FAIL_COND_V_MSG(!achievements.has(p_id) && !unlocks.has(p_id), ERR_DOES_NOT_EXIST, vformat("AchievementsServer.reset(): unknown achievement \"%s\".", p_id));
	if (!unlocks.erase(p_id)) {
		return OK;
	}
	dirty = true;
	emit_signal(SNAME("achievement_reset"), p_id);
	return OK;
}

bool AchievementsServer::is_unlocked(const StringName &p_id) const {
	return unlocks.has(p_id);
}

int64_t AchievementsServer::get_unlock_time(const StringName &p_id) const {
	const Unlock *state = unlocks.getptr(p_id);
	return state ? state->time : 0;
}

double AchievementsServer::get_progress(const StringName &p_id) const {
	const Definition *definition = _find(p_id, "get_progress");
	if (!definition) {
		return 0.0;
	}
	if (unlocks.has(p_id)) {
		return 1.0;
	}
	const TypedArray<AchievementCondition> conditions = definition->achievement->get_conditions();
	if (conditions.is_empty()) {
		return 0.0;
	}
	int met = 0;
	for (int i = 0; i < conditions.size(); i++) {
		const Ref<AchievementCondition> condition = conditions[i];
		double value;
		if (condition.is_valid() && i < (int)definition->statistics.size() && _get_statistic_value(definition->statistics[i], value) && condition->is_met(value)) {
			met++;
		}
	}
	return double(met) / double(conditions.size());
}

PackedFloat64Array AchievementsServer::get_condition_progress(const StringName &p_id, int p_index) const {
	const Definition *definition = _find(p_id, "get_condition_progress");
	if (!definition) {
		return PackedFloat64Array();
	}
	const TypedArray<AchievementCondition> conditions = definition->achievement->get_conditions();
	ERR_FAIL_INDEX_V_MSG(p_index, conditions.size(), PackedFloat64Array(), vformat("AchievementsServer.get_condition_progress(): \"%s\" has no condition %d.", p_id, p_index));
	const Ref<AchievementCondition> condition = conditions[p_index];
	PackedFloat64Array result;
	if (condition.is_null()) {
		result.push_back(0.0);
		result.push_back(0.0);
		return result;
	}
	const double goal = condition->get_value();
	double value = 0.0;
	// A condition added after the achievements were loaded has no statistic in the snapshot: not met.
	const bool known = p_index < (int)definition->statistics.size() && _get_statistic_value(definition->statistics[p_index], value);
	// A met condition (or an unlocked achievement) reports the goal, so a bar is full.
	result.push_back(unlocks.has(p_id) || (known && condition->is_met(value)) ? goal : value);
	result.push_back(goal);
	return result;
}

Ref<AchievementState> AchievementsServer::get_state(const StringName &p_id) const {
	const Definition *definition = _find(p_id, "get_state");
	if (!definition) {
		return Ref<AchievementState>();
	}
	Ref<AchievementState> state;
	state.instantiate();
	state->id = p_id;
	const Unlock *unlock_state = unlocks.getptr(p_id);
	if (unlock_state) {
		state->unlocked = true;
		state->unlock_time = unlock_state->time;
		state->from_sync = unlock_state->from_sync;
	}
	state->progress = get_progress(p_id);
	const int count = definition->achievement->get_conditions().size();
	for (int i = 0; i < count; i++) {
		const PackedFloat64Array progress = get_condition_progress(p_id, i);
		state->condition_values.push_back(progress[0]);
		state->condition_goals.push_back(progress[1]);
	}
	return state;
}

TypedArray<AchievementState> AchievementsServer::get_states() const {
	TypedArray<AchievementState> result;
	for (const KeyValue<StringName, Definition> &kv : achievements) {
		result.push_back(get_state(kv.key));
	}
	return result;
}

void AchievementsServer::set_save_path(const String &p_path) {
#ifdef WEB_ENABLED
	ERR_FAIL_COND_MSG(!p_path.is_empty() && !p_path.begins_with("user://"), "AchievementsServer: on the web the save path must start with user://.");
#endif
	save_path = p_path;
}

String AchievementsServer::get_save_path() const {
	return save_path.is_empty() ? String(GLOBAL_GET(SETTING_STATES)) : save_path;
}

bool AchievementsServer::_restore_temp_file(const String &p_path) {
	const String temp_path = p_path + ".tmp";
	if (FileAccess::exists(p_path) || !FileAccess::exists(temp_path)) {
		return true;
	}
	// The text has no length. A file cut off inside a line never comes out the same again; one cut off between two
	// lines does: its values are right, the rest was never in a finished save.
	const String text = FileAccess::get_file_as_string(temp_path);
	Ref<ConfigFile> file;
	file.instantiate();
	if (!text.ends_with("\n") || file->parse(text) != OK || file->encode_to_text() != text) {
		return true;
	}
	Ref<DirAccess> dir = DirAccess::create_for_path(p_path);
	return dir.is_valid() && dir->replace_file(temp_path, p_path) == OK;
}

Error AchievementsServer::save() {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	last_save_msec = OS::get_singleton()->get_ticks_msec(); // A failed save waits for the next interval too.
	const String path = get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.save(): the save path is empty.");
#ifdef WEB_ENABLED
	ERR_FAIL_COND_V_MSG(!path.begins_with("user://"), ERR_FILE_BAD_PATH, "AchievementsServer.save(): on the web the save path must start with user://.");
#endif
	// The file is written whole: a damaged one never blocks a save.
	Ref<ConfigFile> file;
	file.instantiate();
	const String folder = path.get_base_dir();
	if (!DirAccess::exists(folder)) {
		DirAccess::make_dir_recursive_absolute(folder);
	}
	for (const KeyValue<StringName, Unlock> &kv : unlocks) {
		file->set_value(SAVE_SECTION, kv.key, kv.value.time);
	}
	// Written whole to <file>.tmp and moved over the old file: a failed save leaves the old file as it was.
	const String temp_path = path + ".tmp";
	ERR_FAIL_COND_V_MSG(!_restore_temp_file(path), ERR_FILE_CANT_WRITE, vformat("AchievementsServer.save(): \"%s\" is missing and its last copy \"%s\" could not be moved there; the copy is not overwritten.", path, temp_path));
	const bool had_file = FileAccess::exists(path);
	Error error = file->save(temp_path);
	// Read back before the move: a short or broken <file>.tmp (disk full) never replaces the good file.
	if (error == OK && FileAccess::get_file_as_string(temp_path) != file->encode_to_text()) {
		error = ERR_FILE_CANT_WRITE;
	}
	if (error == OK) {
		Ref<DirAccess> dir = DirAccess::create_for_path(path);
		error = dir.is_valid() ? dir->replace_file(temp_path, path) : ERR_CANT_CREATE;
	}
	if (error != OK) {
		// On Windows a failed move can leave the old file gone: <file>.tmp is then the last copy.
		ERR_FAIL_COND_V_MSG(had_file && !FileAccess::exists(path), error, vformat("AchievementsServer.save(): \"%s\" is gone after a failed move; the values are in \"%s\".", path, temp_path));
		if (FileAccess::exists(temp_path)) {
			DirAccess::remove_absolute(temp_path);
		}
		ERR_FAIL_V_MSG(error, vformat("AchievementsServer.save(): could not write \"%s\".", path));
	}
	dirty = false;
	emit_signal(SNAME("saved"));
	return OK;
}

Error AchievementsServer::load() {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	const String path = get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.load(): the save path is empty.");
	Ref<ConfigFile> file;
	file.instantiate();
	Error result = ERR_FILE_NOT_FOUND;
	const String source_path = _restore_temp_file(path) ? path : path + ".tmp";
	if (FileAccess::exists(source_path)) {
		result = file->load(source_path);
		ERR_FAIL_COND_V_MSG(result != OK, result, vformat("AchievementsServer.load(): could not read \"%s\".", source_path));
	}
	// The file replaces the unlock state.
	unlocks.clear();
	if (file->has_section(SAVE_SECTION)) {
		for (const String &key : file->get_section_keys(SAVE_SECTION)) {
			const Variant time = file->get_value(SAVE_SECTION, key);
			unlocks.insert(key, Unlock{ time.get_type() == Variant::INT ? int64_t(time) : int64_t(0), false });
		}
	}
	dirty = false;
	last_save_msec = OS::get_singleton()->get_ticks_msec();
	emit_signal(SNAME("loaded"));
	_check_all();
	return result;
}

void AchievementsServer::start() {
	if (!GLOBAL_GET(SETTING_ENABLED)) {
		return;
	}
	started = true;
	if (String(GLOBAL_GET(SETTING_STATES)) == String(GLOBAL_GET("analytics/statistics/values"))) {
		WARN_PRINT("AchievementsServer: analytics/achievements/states and analytics/statistics/values are the same file; each save writes the whole file, so use two files.");
	}
	load();
	const String definitions_path = GLOBAL_GET(SETTING_DEFINITIONS);
	if (!definitions_path.is_empty()) {
		load_achievements(definitions_path);
	}
}

void AchievementsServer::process() {
	if (!started || !dirty || GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) != AUTO_SAVE_INTERVAL) {
		return;
	}
	const uint64_t interval_msec = uint64_t(MAX(1.0, GLOBAL_GET_CACHED(double, SETTING_AUTO_SAVE_INTERVAL)) * 1000.0);
	if (OS::get_singleton()->get_ticks_msec() - last_save_msec >= interval_msec) {
		save();
	}
}

void AchievementsServer::save_on_suspend() {
	if (started && dirty && GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) != AUTO_SAVE_NEVER) {
		save();
	}
}

void AchievementsServer::finish() {
	if (started && dirty) {
		save();
	}
	started = false;
	achievements.clear();
	index.clear();
	resources.clear();
	pack_achievements.clear();
}

void AchievementsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_achievements", "path"), &AchievementsServer::load_achievements);
	ClassDB::bind_method(D_METHOD("add_achievements", "achievements"), &AchievementsServer::add_achievements);
	ClassDB::bind_method(D_METHOD("unload_achievements", "id"), &AchievementsServer::unload_achievements);
	ClassDB::bind_method(D_METHOD("has_achievements", "id"), &AchievementsServer::has_achievements);
	ClassDB::bind_method(D_METHOD("get_achievements", "id"), &AchievementsServer::get_achievements);
	ClassDB::bind_method(D_METHOD("get_loaded_ids"), &AchievementsServer::get_loaded_ids);
	ClassDB::bind_method(D_METHOD("has_achievement", "id"), &AchievementsServer::has_achievement);
	ClassDB::bind_method(D_METHOD("get_achievement", "id"), &AchievementsServer::get_achievement);
	ClassDB::bind_method(D_METHOD("get_achievement_ids"), &AchievementsServer::get_achievement_ids);
	ClassDB::bind_method(D_METHOD("unlock", "id"), &AchievementsServer::unlock);
	ClassDB::bind_method(D_METHOD("sync_unlock", "id", "time"), &AchievementsServer::sync_unlock, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("reset", "id"), &AchievementsServer::reset);
	ClassDB::bind_method(D_METHOD("is_unlocked", "id"), &AchievementsServer::is_unlocked);
	ClassDB::bind_method(D_METHOD("get_unlock_time", "id"), &AchievementsServer::get_unlock_time);
	ClassDB::bind_method(D_METHOD("get_progress", "id"), &AchievementsServer::get_progress);
	ClassDB::bind_method(D_METHOD("get_condition_progress", "id", "index"), &AchievementsServer::get_condition_progress);
	ClassDB::bind_method(D_METHOD("get_state", "id"), &AchievementsServer::get_state);
	ClassDB::bind_method(D_METHOD("get_states"), &AchievementsServer::get_states);
	ClassDB::bind_method(D_METHOD("set_save_path", "path"), &AchievementsServer::set_save_path);
	ClassDB::bind_method(D_METHOD("get_save_path"), &AchievementsServer::get_save_path);
	ClassDB::bind_method(D_METHOD("is_dirty"), &AchievementsServer::is_dirty);
	ClassDB::bind_method(D_METHOD("save"), &AchievementsServer::save);
	ClassDB::bind_method(D_METHOD("load"), &AchievementsServer::load);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "save_path"), "set_save_path", "get_save_path");

	ADD_SIGNAL(MethodInfo("achievement_unlocked", PropertyInfo(Variant::STRING_NAME, "id"), PropertyInfo(Variant::BOOL, "from_sync")));
	ADD_SIGNAL(MethodInfo("achievement_progress_changed", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("achievement_reset", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("achievements_loaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("achievements_unloaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("saved"));

	BIND_ENUM_CONSTANT(AUTO_SAVE_ON_UNLOCK);
	BIND_ENUM_CONSTANT(AUTO_SAVE_INTERVAL);
	BIND_ENUM_CONSTANT(AUTO_SAVE_NEVER);
}

AchievementsServer::AchievementsServer() {
	singleton = this;
	GLOBAL_DEF_BASIC(SETTING_ENABLED, false);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_DEFINITIONS, PROPERTY_HINT_FILE, "*.tres,*.res,*.json"), "");
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_STATES, PROPERTY_HINT_FILE, "*.cfg"), "user://achievements.cfg");
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_AUTO_SAVE, PROPERTY_HINT_ENUM, "On Unlock,Interval,Never"), AUTO_SAVE_ON_UNLOCK);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, SETTING_AUTO_SAVE_INTERVAL, PROPERTY_HINT_RANGE, "1,3600,1,or_greater,suffix:s"), 60.0);
	GLOBAL_DEF(SETTING_AUTO_LOAD_PACKS, false);

	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (statistics) {
		statistics->connect(SNAME("statistic_changed"), callable_mp(this, &AchievementsServer::_statistic_changed));
		statistics->connect(SNAME("loaded"), callable_mp(this, &AchievementsServer::_statistics_loaded));
		statistics->connect(SNAME("statistics_loaded"), callable_mp(this, &AchievementsServer::_statistics_loaded).unbind(1));
	}
	PCKPackageServer *packs = PCKPackageServer::get_singleton();
	if (packs) {
		packs->connect(SNAME("pack_mounted"), callable_mp(this, &AchievementsServer::_pack_mounted));
		packs->connect(SNAME("pack_unmounted"), callable_mp(this, &AchievementsServer::_pack_unmounted));
	}
}

AchievementsServer::~AchievementsServer() {
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (statistics) {
		statistics->disconnect(SNAME("statistic_changed"), callable_mp(this, &AchievementsServer::_statistic_changed));
		statistics->disconnect(SNAME("loaded"), callable_mp(this, &AchievementsServer::_statistics_loaded));
		statistics->disconnect(SNAME("statistics_loaded"), callable_mp(this, &AchievementsServer::_statistics_loaded).unbind(1));
	}
	PCKPackageServer *packs = PCKPackageServer::get_singleton();
	if (packs) {
		packs->disconnect(SNAME("pack_mounted"), callable_mp(this, &AchievementsServer::_pack_mounted));
		packs->disconnect(SNAME("pack_unmounted"), callable_mp(this, &AchievementsServer::_pack_unmounted));
	}
	singleton = nullptr;
}
