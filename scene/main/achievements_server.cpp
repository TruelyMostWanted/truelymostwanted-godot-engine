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
	struct CatalogOrder {
		_FORCE_INLINE_ bool operator()(const Catalog *p_a, const Catalog *p_b) const {
			const int priority_a = p_a->catalog->get_priority();
			const int priority_b = p_b->catalog->get_priority();
			return priority_a != priority_b ? priority_a < priority_b : p_a->sequence < p_b->sequence;
		}
	};
	LocalVector<const Catalog *> order;
	for (const KeyValue<StringName, Catalog> &kv : catalogs) {
		order.push_back(&kv.value);
	}
	order.sort_custom<CatalogOrder>();

	for (const Catalog *entry : order) {
		const Ref<AchievementCatalog> &catalog = entry->catalog;
		HashSet<StringName> own_statistics;
		for (const Variant &item : catalog->get_statistics()) {
			const Ref<Statistic> statistic = item;
			if (statistic.is_valid()) {
				own_statistics.insert(statistic->get_id());
			}
		}
		for (const Variant &item : catalog->get_achievements()) {
			const Ref<Achievement> achievement = item;
			if (achievement.is_null() || achievement->get_id() == StringName()) {
				continue;
			}
			Definition definition;
			definition.achievement = achievement;
			for (const Variant &condition_item : achievement->get_conditions()) {
				const Ref<AchievementCondition> condition = condition_item;
				const StringName statistic = condition.is_valid() ? condition->get_statistic() : StringName();
				definition.statistics.push_back(own_statistics.has(statistic) ? catalog->get_prefixed_id(statistic) : statistic);
			}
			achievements[catalog->get_prefixed_id(achievement->get_id())] = definition;
		}
	}

	for (const KeyValue<StringName, Definition> &kv : achievements) {
		for (const StringName &statistic : kv.value.statistics) {
			LocalVector<StringName> &users = index[statistic];
			if (!users.has(kv.key)) {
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
	if (started && GLOBAL_GET_CACHED(int, StatisticsServer::SETTING_AUTO_SAVE) == StatisticsServer::AUTO_SAVE_ON_UNLOCK) {
		StatisticsServer *statistics = StatisticsServer::get_singleton();
		if (statistics && statistics->is_dirty()) {
			statistics->save();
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
	// A copy: a listener of the signals may load or unload a catalog, which rebuilds the index.
	const LocalVector<StringName> ids(*users);
	for (const StringName &id : ids) {
		_check(id);
	}
}

void AchievementsServer::_statistics_loaded() {
	_check_all();
}

void AchievementsServer::_pack_mounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	if (p_result.is_null() || !GLOBAL_GET(SETTING_AUTO_LOAD_PACKS)) {
		return;
	}
	for (const String &file : p_result->get_added_files()) {
		if (file.get_file() != "achievements.json") {
			continue;
		}
		StringName id;
		if (_load_catalog(file, &id, true) == OK) {
			LocalVector<StringName> &ids = pack_catalogs[p_path];
			if (!ids.has(id)) {
				ids.push_back(id);
			}
		}
	}
}

void AchievementsServer::_pack_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	LocalVector<StringName> *ids = pack_catalogs.getptr(p_path);
	if (!ids) {
		return;
	}
	const LocalVector<StringName> loaded(*ids);
	pack_catalogs.erase(p_path);
	for (const StringName &id : loaded) {
		if (catalogs.has(id)) {
			unload_catalog(id); // The unlock state stays.
		}
	}
}

Error AchievementsServer::_load_catalog(const String &p_path, StringName *r_id, bool p_skip_loaded) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.load_catalog(): the path is empty.");
	Ref<AchievementCatalog> catalog;
	if (p_path.get_extension().to_lower() == "json") {
		Error error = OK;
		const String text = FileAccess::get_file_as_string(p_path, &error);
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("AchievementsServer.load_catalog(): could not read \"%s\".", p_path));
		catalog.instantiate();
		error = catalog->parse_json(text, p_path.get_base_dir());
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("AchievementsServer.load_catalog(): \"%s\" is not a valid achievements.json.", p_path));
	} else {
		catalog = ResourceLoader::load(p_path);
		ERR_FAIL_COND_V_MSG(catalog.is_null(), ERR_FILE_UNRECOGNIZED, vformat("AchievementsServer.load_catalog(): \"%s\" is not an AchievementCatalog.", p_path));
	}
	if (p_skip_loaded && catalogs.has(catalog->get_id())) {
		return ERR_ALREADY_EXISTS; // Silent: a pack may carry a catalog that is loaded already.
	}
	const Error error = add_catalog(catalog);
	if (error == OK && r_id) {
		*r_id = catalog->get_id();
	}
	return error;
}

Error AchievementsServer::load_catalog(const String &p_path) {
	return _load_catalog(p_path, nullptr, false);
}

Error AchievementsServer::add_catalog(const Ref<AchievementCatalog> &p_catalog) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_catalog.is_null(), ERR_INVALID_PARAMETER, "AchievementsServer.add_catalog(): the catalog is null.");
	const StringName id = p_catalog->get_id();
	ERR_FAIL_COND_V_MSG(catalogs.has(id), ERR_ALREADY_EXISTS, vformat("AchievementsServer.add_catalog(): a catalog with the id \"%s\" is already loaded.", id));

	HashSet<StringName> seen_ids;
	for (const Variant &item : p_catalog->get_achievements()) {
		const Ref<Achievement> achievement = item;
		if (achievement.is_null() || achievement->get_id() == StringName()) {
			continue;
		}
		if (seen_ids.has(achievement->get_id())) {
			WARN_PRINT(vformat("AchievementsServer.add_catalog(): the catalog \"%s\" has the achievement id \"%s\" more than once; the last one counts.", id, achievement->get_id()));
		}
		seen_ids.insert(achievement->get_id());
	}

	Catalog entry;
	entry.catalog = p_catalog;
	entry.sequence = next_sequence++;
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (statistics) {
		for (const Variant &item : p_catalog->get_statistics()) {
			Ref<Statistic> statistic = item;
			if (statistic.is_null() || statistic->get_id() == StringName()) {
				continue;
			}
			const StringName statistic_id = p_catalog->get_prefixed_id(statistic->get_id());
			if (statistics->has_statistic(statistic_id)) {
				continue; // Registered by the game or another catalog: that definition stays.
			}
			if (statistic_id != statistic->get_id()) {
				// The catalog keeps its local ids; the server gets a copy with the prefix.
				statistic = statistic->duplicate();
				statistic->set_id(statistic_id);
			}
			if (statistics->register_statistic(statistic) == OK) {
				entry.owned_statistics.push_back(statistic_id);
			}
		}
	}
	catalogs.insert(id, entry);
	_rebuild();
	emit_signal(SNAME("catalog_loaded"), id);
	// Saved statistic values may already meet the conditions of the new achievements.
	_check_all();
	return OK;
}

Error AchievementsServer::unload_catalog(const StringName &p_id) {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	Catalog *entry = catalogs.getptr(p_id);
	ERR_FAIL_NULL_V_MSG(entry, ERR_DOES_NOT_EXIST, vformat("AchievementsServer.unload_catalog(): no catalog with the id \"%s\" is loaded.", p_id));
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (statistics) {
		for (const StringName &statistic : entry->owned_statistics) {
			if (statistics->has_statistic(statistic)) {
				statistics->unregister_statistic(statistic); // The value stays in the save file.
			}
		}
	}
	catalogs.erase(p_id);
	_rebuild();
	emit_signal(SNAME("catalog_unloaded"), p_id);
	return OK;
}

bool AchievementsServer::has_catalog(const StringName &p_id) const {
	return catalogs.has(p_id);
}

Ref<AchievementCatalog> AchievementsServer::get_catalog(const StringName &p_id) const {
	const Catalog *entry = catalogs.getptr(p_id);
	return entry ? entry->catalog : Ref<AchievementCatalog>();
}

TypedArray<StringName> AchievementsServer::get_catalog_ids() const {
	TypedArray<StringName> result;
	for (const KeyValue<StringName, Catalog> &kv : catalogs) {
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
	// Also the saved state of an achievement whose catalog is not loaded.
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
	// A condition added after the catalog was loaded has no statistic in the snapshot: not met.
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

Error AchievementsServer::save() {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	ERR_FAIL_NULL_V(statistics, ERR_UNAVAILABLE);
	const String path = statistics->get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.save(): the save path is empty.");
#ifdef WEB_ENABLED
	ERR_FAIL_COND_V_MSG(!path.begins_with("user://"), ERR_FILE_BAD_PATH, "AchievementsServer.save(): on the web the save path must start with user://.");
#endif
	// Other sections of the file (statistics) stay.
	Ref<ConfigFile> file;
	file.instantiate();
	if (FileAccess::exists(path)) {
		if (file->load(path) != OK) {
			WARN_PRINT(vformat("AchievementsServer.save(): could not read \"%s\"; its content is replaced.", path));
			file.instantiate();
		}
		if (file->has_section(SAVE_SECTION)) {
			file->erase_section(SAVE_SECTION);
		}
	} else {
		const String folder = path.get_base_dir();
		if (!DirAccess::exists(folder)) {
			DirAccess::make_dir_recursive_absolute(folder);
		}
	}
	for (const KeyValue<StringName, Unlock> &kv : unlocks) {
		file->set_value(SAVE_SECTION, kv.key, kv.value.time);
	}
	const Error error = file->save(path);
	ERR_FAIL_COND_V_MSG(error != OK, error, vformat("AchievementsServer.save(): could not write \"%s\".", path));
	dirty = false;
	last_save_msec = OS::get_singleton()->get_ticks_msec();
	emit_signal(SNAME("saved"));
	return OK;
}

Error AchievementsServer::load() {
	ACHIEVEMENTS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	ERR_FAIL_NULL_V(statistics, ERR_UNAVAILABLE);
	const String path = statistics->get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "AchievementsServer.load(): the save path is empty.");
	Ref<ConfigFile> file;
	file.instantiate();
	Error result = ERR_FILE_NOT_FOUND;
	if (FileAccess::exists(path)) {
		result = file->load(path);
		ERR_FAIL_COND_V_MSG(result != OK, result, vformat("AchievementsServer.load(): could not read \"%s\".", path));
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
	started = true;
	load();
	const String catalog_path = GLOBAL_GET(SETTING_CATALOG);
	if (!catalog_path.is_empty()) {
		load_catalog(catalog_path);
	}
}

void AchievementsServer::process() {
	if (!started || !dirty || GLOBAL_GET_CACHED(int, StatisticsServer::SETTING_AUTO_SAVE) != StatisticsServer::AUTO_SAVE_INTERVAL) {
		return;
	}
	const uint64_t interval_msec = uint64_t(MAX(1.0, GLOBAL_GET_CACHED(double, StatisticsServer::SETTING_AUTO_SAVE_INTERVAL)) * 1000.0);
	if (OS::get_singleton()->get_ticks_msec() - last_save_msec >= interval_msec) {
		save();
	}
}

void AchievementsServer::save_on_suspend() {
	if (started && dirty && GLOBAL_GET_CACHED(int, StatisticsServer::SETTING_AUTO_SAVE) != StatisticsServer::AUTO_SAVE_NEVER) {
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
	catalogs.clear();
	pack_catalogs.clear();
}

void AchievementsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_catalog", "path"), &AchievementsServer::load_catalog);
	ClassDB::bind_method(D_METHOD("add_catalog", "catalog"), &AchievementsServer::add_catalog);
	ClassDB::bind_method(D_METHOD("unload_catalog", "id"), &AchievementsServer::unload_catalog);
	ClassDB::bind_method(D_METHOD("has_catalog", "id"), &AchievementsServer::has_catalog);
	ClassDB::bind_method(D_METHOD("get_catalog", "id"), &AchievementsServer::get_catalog);
	ClassDB::bind_method(D_METHOD("get_catalog_ids"), &AchievementsServer::get_catalog_ids);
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
	ClassDB::bind_method(D_METHOD("is_dirty"), &AchievementsServer::is_dirty);
	ClassDB::bind_method(D_METHOD("save"), &AchievementsServer::save);
	ClassDB::bind_method(D_METHOD("load"), &AchievementsServer::load);

	ADD_SIGNAL(MethodInfo("achievement_unlocked", PropertyInfo(Variant::STRING_NAME, "id"), PropertyInfo(Variant::BOOL, "from_sync")));
	ADD_SIGNAL(MethodInfo("achievement_progress_changed", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("achievement_reset", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("catalog_loaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("catalog_unloaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("saved"));
}

AchievementsServer::AchievementsServer() {
	singleton = this;
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_CATALOG, PROPERTY_HINT_FILE, "*.tres,*.res,*.json"), "");
	GLOBAL_DEF(SETTING_AUTO_LOAD_PACKS, false);

	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (statistics) {
		statistics->connect(SNAME("statistic_changed"), callable_mp(this, &AchievementsServer::_statistic_changed));
		statistics->connect(SNAME("loaded"), callable_mp(this, &AchievementsServer::_statistics_loaded));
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
	}
	PCKPackageServer *packs = PCKPackageServer::get_singleton();
	if (packs) {
		packs->disconnect(SNAME("pack_mounted"), callable_mp(this, &AchievementsServer::_pack_mounted));
		packs->disconnect(SNAME("pack_unmounted"), callable_mp(this, &AchievementsServer::_pack_unmounted));
	}
	singleton = nullptr;
}
