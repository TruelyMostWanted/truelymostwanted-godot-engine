/**************************************************************************/
/*  statistics_server.cpp                                                 */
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

#include "statistics_server.h"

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
#include "core/templates/hash_set.h"

StatisticsServer *StatisticsServer::singleton = nullptr;

#define STATISTICS_MAIN_THREAD_V(m_retval) \
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), m_retval, "StatisticsServer: call it on the main thread only.")

static bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

static bool _is_lower(const Variant &p_value, const Variant &p_than) {
	if (p_value.get_type() == Variant::INT && p_than.get_type() == Variant::INT) {
		return int64_t(p_value) < int64_t(p_than);
	}
	return double(p_value) < double(p_than);
}

StatisticsServer::Entry *StatisticsServer::_find_registered(const StringName &p_id, const char *p_method) {
	Entry *entry = entries.getptr(p_id);
	ERR_FAIL_COND_V_MSG(!entry || entry->statistic.is_null(), nullptr, vformat("StatisticsServer.%s(): unknown statistic \"%s\".", p_method, p_id));
	return entry;
}

Error StatisticsServer::_change(const StringName &p_id, const Variant &p_value, ChangeMode p_mode) {
	static const char *const methods[] = { "set_value", "add_value", "subtract_value", "raise_value", "lower_value", "sync_value" };
	const char *method = methods[p_mode];
	const bool from_sync = p_mode == CHANGE_SYNC;
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	Entry *entry = _find_registered(p_id, method);
	if (!entry) {
		return ERR_DOES_NOT_EXIST;
	}
	ERR_FAIL_COND_V_MSG(!_is_number(p_value), ERR_INVALID_PARAMETER, vformat("StatisticsServer.%s(): \"%s\" needs an int or a float, got %s.", method, p_id, Variant::get_type_name(p_value.get_type())));

	const Variant old_value = entry->value;
	Variant target = p_value;
	if (p_mode == CHANGE_ADD || p_mode == CHANGE_SUBTRACT) {
		const bool subtract = p_mode == CHANGE_SUBTRACT;
		if (old_value.get_type() == Variant::INT && p_value.get_type() == Variant::INT) {
			const int64_t old_int = old_value;
			const int64_t amount = p_value;
			// Saturates instead of wrapping around.
			int64_t result;
			if (subtract) {
				result = (amount < 0 && old_int > INT64_MAX + amount) ? INT64_MAX : ((amount > 0 && old_int < INT64_MIN + amount) ? INT64_MIN : old_int - amount);
			} else {
				result = (amount > 0 && old_int > INT64_MAX - amount) ? INT64_MAX : ((amount < 0 && old_int < INT64_MIN - amount) ? INT64_MIN : old_int + amount);
			}
			target = result;
		} else {
			target = subtract ? double(old_value) - double(p_value) : double(old_value) + double(p_value);
		}
	} else if (p_mode == CHANGE_RAISE && !_is_lower(old_value, p_value)) {
		return OK;
	} else if (p_mode == CHANGE_LOWER && !_is_lower(p_value, old_value)) {
		return OK;
	}
	Variant new_value;
	ERR_FAIL_COND_V_MSG(!entry->statistic->convert_value(target, new_value), ERR_INVALID_PARAMETER, vformat("StatisticsServer.%s(): \"%s\" got NaN.", method, p_id));
	if (new_value == old_value) {
		return OK;
	}
	ERR_FAIL_COND_V_MSG(!from_sync && entry->statistic->is_increment_only() && _is_lower(new_value, old_value), ERR_INVALID_PARAMETER,
			vformat("StatisticsServer.%s(): \"%s\" is increment-only; %s is lower than %s.", method, p_id, new_value, old_value));

	entry->value = new_value;
	entry->changed_time = int64_t(Time::get_singleton()->get_unix_time_from_system());
	entry->from_sync = from_sync;
	dirty = true;
	emit_signal(SNAME("statistic_changed"), p_id, old_value, new_value, from_sync);
	return OK;
}

void StatisticsServer::_statistic_changed(const StringName &p_id) {
	// A limit or the type of a registered statistic changed: the stored value must follow.
	Entry *entry = entries.getptr(p_id);
	if (!entry || entry->statistic.is_null()) {
		return;
	}
	Variant new_value;
	if (!entry->statistic->convert_value(entry->value, new_value) || new_value == entry->value) {
		return;
	}
	const Variant old_value = entry->value;
	entry->value = new_value;
	entry->changed_time = int64_t(Time::get_singleton()->get_unix_time_from_system());
	entry->from_sync = false;
	dirty = true;
	emit_signal(SNAME("statistic_changed"), p_id, old_value, new_value, false);
}

void StatisticsServer::_rebuild() {
	// Lower priority first, so a higher one overwrites a statistic of the same id; equal: the later load wins.
	struct ResourceOrder {
		_FORCE_INLINE_ bool operator()(const Loaded *p_a, const Loaded *p_b) const {
			const int priority_a = p_a->statistics->get_priority();
			const int priority_b = p_b->statistics->get_priority();
			return priority_a != priority_b ? priority_a < priority_b : p_a->sequence < p_b->sequence;
		}
	};
	LocalVector<const Loaded *> order;
	for (const KeyValue<StringName, Loaded> &kv : resources) {
		order.push_back(&kv.value);
	}
	order.sort_custom<ResourceOrder>();
	HashMap<StringName, Ref<Statistic>> winners;
	for (const Loaded *loaded_resource : order) {
		for (const Ref<Statistic> &statistic : loaded_resource->definitions) {
			winners[statistic->get_id()] = statistic;
		}
	}

	// A statistic that is not defined any more keeps its value: it is saved again and applied when it comes back.
	for (KeyValue<StringName, Entry> &kv : entries) {
		if (kv.value.statistic.is_valid() && !winners.has(kv.key)) {
			kv.value.statistic->disconnect_changed(callable_mp(this, &StatisticsServer::_statistic_changed).bind(kv.key));
			kv.value.statistic.unref();
		}
	}
	for (const KeyValue<StringName, Ref<Statistic>> &kv : winners) {
		Entry *entry = entries.getptr(kv.key);
		if (entry && entry->statistic == kv.value) {
			continue;
		}
		// A value loaded before the definition wins over the default.
		const bool replaced = entry && entry->statistic.is_valid();
		Variant value = kv.value->get_typed_default();
		const Variant old_value = entry ? entry->value : Variant();
		if (entry) {
			Variant stored;
			if (kv.value->convert_value(entry->value, stored)) {
				value = stored;
			}
			if (replaced) {
				entry->statistic->disconnect_changed(callable_mp(this, &StatisticsServer::_statistic_changed).bind(kv.key));
			}
			entry->statistic = kv.value;
			entry->value = value;
		} else {
			entries.insert(kv.key, Entry{ kv.value, value });
		}
		kv.value->connect_changed(callable_mp(this, &StatisticsServer::_statistic_changed).bind(kv.key));
		if (replaced && old_value != value) {
			entry->changed_time = int64_t(Time::get_singleton()->get_unix_time_from_system());
			entry->from_sync = false;
			dirty = true;
			emit_signal(SNAME("statistic_changed"), kv.key, old_value, value, false);
		}
	}
}

Error StatisticsServer::_load_statistics(const String &p_path, StringName *r_id, bool p_skip_loaded) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_FILE_BAD_PATH, "StatisticsServer.load_statistics(): the path is empty.");
	Ref<Statistics> statistics;
	if (p_path.get_extension().to_lower() == "json") {
		Error error = OK;
		const String text = FileAccess::get_file_as_string(p_path, &error);
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("StatisticsServer.load_statistics(): could not read \"%s\".", p_path));
		statistics.instantiate();
		error = statistics->parse_json(text);
		ERR_FAIL_COND_V_MSG(error != OK, error, vformat("StatisticsServer.load_statistics(): \"%s\" is not a valid statistics.json.", p_path));
	} else {
		statistics = ResourceLoader::load(p_path);
		ERR_FAIL_COND_V_MSG(statistics.is_null(), ERR_FILE_UNRECOGNIZED, vformat("StatisticsServer.load_statistics(): \"%s\" is not a Statistics resource.", p_path));
	}
	if (p_skip_loaded && resources.has(statistics->get_id())) {
		return ERR_ALREADY_EXISTS; // Silent: a pack may carry statistics that are loaded already.
	}
	const Error error = add_statistics(statistics);
	if (error == OK && r_id) {
		*r_id = statistics->get_id();
	}
	return error;
}

Error StatisticsServer::load_statistics(const String &p_path) {
	return _load_statistics(p_path, nullptr, false);
}

Error StatisticsServer::add_statistics(const Ref<Statistics> &p_statistics) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_statistics.is_null(), ERR_INVALID_PARAMETER, "StatisticsServer.add_statistics(): the statistics resource is null.");
	const StringName id = p_statistics->get_id();
	ERR_FAIL_COND_V_MSG(resources.has(id), ERR_ALREADY_EXISTS, vformat("StatisticsServer.add_statistics(): a statistics resource with the id \"%s\" is already loaded.", id));

	Loaded entry;
	entry.statistics = p_statistics;
	entry.sequence = next_sequence++;
	HashSet<StringName> seen_ids;
	for (const Variant &item : p_statistics->get_entries()) {
		Ref<Statistic> statistic = item;
		if (statistic.is_null() || statistic->get_id() == StringName()) {
			continue;
		}
		if (seen_ids.has(statistic->get_id())) {
			WARN_PRINT(vformat("StatisticsServer.add_statistics(): \"%s\" has the statistic id \"%s\" more than once; the last one counts.", id, statistic->get_id()));
		}
		seen_ids.insert(statistic->get_id());
		const StringName statistic_id = p_statistics->get_prefixed_id(statistic->get_id());
		if (statistic_id != statistic->get_id()) {
			// The resource keeps its local ids; the server gets a copy with the prefix.
			statistic = statistic->duplicate();
			statistic->set_id(statistic_id);
		}
		entry.definitions.push_back(statistic);
	}
	resources.insert(id, entry);
	_rebuild();
	emit_signal(SNAME("statistics_loaded"), id);
	return OK;
}

Error StatisticsServer::unload_statistics(const StringName &p_id) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(!resources.has(p_id), ERR_DOES_NOT_EXIST, vformat("StatisticsServer.unload_statistics(): no statistics resource with the id \"%s\" is loaded.", p_id));
	resources.erase(p_id);
	_rebuild();
	emit_signal(SNAME("statistics_unloaded"), p_id);
	return OK;
}

bool StatisticsServer::has_statistics(const StringName &p_id) const {
	return resources.has(p_id);
}

Ref<Statistics> StatisticsServer::get_statistics(const StringName &p_id) const {
	const Loaded *entry = resources.getptr(p_id);
	return entry ? entry->statistics : Ref<Statistics>();
}

TypedArray<StringName> StatisticsServer::get_loaded_ids() const {
	TypedArray<StringName> result;
	for (const KeyValue<StringName, Loaded> &kv : resources) {
		result.push_back(kv.key);
	}
	return result;
}

void StatisticsServer::_pack_mounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	if (p_result.is_null() || !GLOBAL_GET(SETTING_ENABLED) || !GLOBAL_GET(SETTING_AUTO_LOAD_PACKS)) {
		return;
	}
	for (const String &file : p_result->get_added_files()) {
		if (file.get_file() != "statistics.json") {
			continue;
		}
		StringName id;
		if (_load_statistics(file, &id, true) == OK) {
			LocalVector<StringName> &ids = pack_statistics[p_path];
			if (!ids.has(id)) {
				ids.push_back(id);
			}
		}
	}
}

void StatisticsServer::_pack_unmounted(const String &p_path, const Ref<PCKMountResult> &p_result) {
	LocalVector<StringName> *ids = pack_statistics.getptr(p_path);
	if (!ids) {
		return;
	}
	const LocalVector<StringName> loaded_ids(*ids);
	pack_statistics.erase(p_path);
	for (const StringName &id : loaded_ids) {
		if (resources.has(id)) {
			unload_statistics(id); // The values stay.
		}
	}
}

bool StatisticsServer::has_statistic(const StringName &p_id) const {
	const Entry *entry = entries.getptr(p_id);
	return entry && entry->statistic.is_valid();
}

Ref<Statistic> StatisticsServer::get_statistic(const StringName &p_id) const {
	const Entry *entry = entries.getptr(p_id);
	return entry ? entry->statistic : Ref<Statistic>();
}

TypedArray<StringName> StatisticsServer::get_statistic_ids() const {
	TypedArray<StringName> result;
	for (const KeyValue<StringName, Entry> &kv : entries) {
		if (kv.value.statistic.is_valid()) {
			result.push_back(kv.key);
		}
	}
	return result;
}

Error StatisticsServer::set_value(const StringName &p_id, const Variant &p_value) {
	return _change(p_id, p_value, CHANGE_SET);
}

Error StatisticsServer::add_value(const StringName &p_id, const Variant &p_amount) {
	return _change(p_id, p_amount, CHANGE_ADD);
}

Error StatisticsServer::subtract_value(const StringName &p_id, const Variant &p_amount) {
	return _change(p_id, p_amount, CHANGE_SUBTRACT);
}

Error StatisticsServer::raise_value(const StringName &p_id, const Variant &p_value) {
	return _change(p_id, p_value, CHANGE_RAISE);
}

Error StatisticsServer::lower_value(const StringName &p_id, const Variant &p_value) {
	return _change(p_id, p_value, CHANGE_LOWER);
}

Error StatisticsServer::sync_value(const StringName &p_id, const Variant &p_value) {
	return _change(p_id, p_value, CHANGE_SYNC);
}

Variant StatisticsServer::get_value(const StringName &p_id) const {
	const Entry *entry = entries.getptr(p_id);
	ERR_FAIL_COND_V_MSG(!entry || entry->statistic.is_null(), Variant(), vformat("StatisticsServer.get_value(): unknown statistic \"%s\".", p_id));
	return entry->value;
}

Ref<StatisticState> StatisticsServer::get_state(const StringName &p_id) const {
	const Entry *entry = entries.getptr(p_id);
	ERR_FAIL_COND_V_MSG(!entry || entry->statistic.is_null(), Ref<StatisticState>(), vformat("StatisticsServer.get_state(): unknown statistic \"%s\".", p_id));
	return StatisticState::create(p_id, entry->value, entry->changed_time, entry->from_sync);
}

TypedArray<StatisticState> StatisticsServer::get_states() const {
	TypedArray<StatisticState> result;
	for (const KeyValue<StringName, Entry> &kv : entries) {
		if (kv.value.statistic.is_valid()) {
			result.push_back(StatisticState::create(kv.key, kv.value.value, kv.value.changed_time, kv.value.from_sync));
		}
	}
	return result;
}

Error StatisticsServer::reset_value(const StringName &p_id) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	Entry *entry = _find_registered(p_id, "reset_value");
	if (!entry) {
		return ERR_DOES_NOT_EXIST;
	}
	const Variant old_value = entry->value;
	const Variant new_value = entry->statistic->get_typed_default();
	if (new_value == old_value) {
		return OK;
	}
	entry->value = new_value;
	entry->changed_time = int64_t(Time::get_singleton()->get_unix_time_from_system());
	entry->from_sync = false;
	dirty = true;
	emit_signal(SNAME("statistic_changed"), p_id, old_value, new_value, false);
	return OK;
}

void StatisticsServer::set_save_path(const String &p_path) {
#ifdef WEB_ENABLED
	ERR_FAIL_COND_MSG(!p_path.is_empty() && !p_path.begins_with("user://"), "StatisticsServer: on the web the save path must start with user://.");
#endif
	save_path = p_path;
}

String StatisticsServer::get_save_path() const {
	return save_path.is_empty() ? String(GLOBAL_GET(SETTING_VALUES)) : save_path;
}

bool StatisticsServer::_restore_temp_file(const String &p_path) {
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

Error StatisticsServer::save() {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	last_save_msec = OS::get_singleton()->get_ticks_msec(); // A failed save waits for the next interval too.
	const String path = get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "StatisticsServer.save(): the save path is empty.");
#ifdef WEB_ENABLED
	ERR_FAIL_COND_V_MSG(!path.begins_with("user://"), ERR_FILE_BAD_PATH, "StatisticsServer.save(): on the web the save path must start with user://.");
#endif
	// The file is written whole: a damaged one never blocks a save.
	Ref<ConfigFile> file;
	file.instantiate();
	const String folder = path.get_base_dir();
	if (!DirAccess::exists(folder)) {
		DirAccess::make_dir_recursive_absolute(folder);
	}
	for (const KeyValue<StringName, Entry> &kv : entries) {
		file->set_value(SAVE_SECTION, kv.key, kv.value.value);
		if (kv.value.changed_time != 0) {
			file->set_value(SAVE_TIME_SECTION, kv.key, kv.value.changed_time);
		}
	}
	// Written whole to <file>.tmp and moved over the old file: a failed save leaves the old file as it was.
	const String temp_path = path + ".tmp";
	ERR_FAIL_COND_V_MSG(!_restore_temp_file(path), ERR_FILE_CANT_WRITE, vformat("StatisticsServer.save(): \"%s\" is missing and its last copy \"%s\" could not be moved there; the copy is not overwritten.", path, temp_path));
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
		ERR_FAIL_COND_V_MSG(had_file && !FileAccess::exists(path), error, vformat("StatisticsServer.save(): \"%s\" is gone after a failed move; the values are in \"%s\".", path, temp_path));
		if (FileAccess::exists(temp_path)) {
			DirAccess::remove_absolute(temp_path);
		}
		ERR_FAIL_V_MSG(error, vformat("StatisticsServer.save(): could not write \"%s\".", path));
	}
	dirty = false;
	emit_signal(SNAME("saved"));
	return OK;
}

Error StatisticsServer::load() {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	const String path = get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "StatisticsServer.load(): the save path is empty.");
	Ref<ConfigFile> file;
	file.instantiate();
	Error result = ERR_FILE_NOT_FOUND;
	const String source_path = _restore_temp_file(path) ? path : path + ".tmp";
	if (FileAccess::exists(source_path)) {
		result = file->load(source_path);
		ERR_FAIL_COND_V_MSG(result != OK, result, vformat("StatisticsServer.load(): could not read \"%s\".", source_path));
	}

	// The file replaces every value: registered statistics missing in it go back to their default.
	LocalVector<StringName> unknown;
	for (KeyValue<StringName, Entry> &kv : entries) {
		kv.value.changed_time = 0;
		kv.value.from_sync = false;
		if (kv.value.statistic.is_valid()) {
			kv.value.value = kv.value.statistic->get_typed_default();
		} else {
			unknown.push_back(kv.key);
		}
	}
	for (const StringName &id : unknown) {
		entries.erase(id);
	}
	if (file->has_section(SAVE_SECTION)) {
		for (const String &key : file->get_section_keys(SAVE_SECTION)) {
			const Variant value = file->get_value(SAVE_SECTION, key);
			Entry *entry = entries.getptr(key);
			if (entry) {
				Variant converted;
				if (entry->statistic->convert_value(value, converted)) {
					entry->value = converted;
				}
			} else if (_is_number(value)) {
				entries.insert(key, Entry{ Ref<Statistic>(), value });
			} else {
				print_verbose(vformat("StatisticsServer.load(): dropped the saved value of the unknown statistic \"%s\", it is not a number.", key));
			}
		}
	}
	if (file->has_section(SAVE_TIME_SECTION)) {
		for (const String &key : file->get_section_keys(SAVE_TIME_SECTION)) {
			Entry *entry = entries.getptr(key);
			const Variant time = file->get_value(SAVE_TIME_SECTION, key);
			if (entry && time.get_type() == Variant::INT) {
				entry->changed_time = time;
			}
		}
	}
	dirty = false;
	last_save_msec = OS::get_singleton()->get_ticks_msec();
	emit_signal(SNAME("loaded"));
	return result;
}

void StatisticsServer::start() {
	if (!GLOBAL_GET(SETTING_ENABLED)) {
		return;
	}
	started = true;
	if (String(GLOBAL_GET(SETTING_VALUES)) == String(GLOBAL_GET("analytics/achievements/states"))) {
		WARN_PRINT("StatisticsServer: analytics/statistics/values and analytics/achievements/states are the same file; each save writes the whole file, so use two files.");
	}
	load();
	const String definitions_path = GLOBAL_GET(SETTING_DEFINITIONS);
	if (!definitions_path.is_empty()) {
		load_statistics(definitions_path);
	}
}

void StatisticsServer::process() {
	if (!started || !dirty || GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) != AUTO_SAVE_INTERVAL) {
		return;
	}
	const uint64_t interval_msec = uint64_t(MAX(1.0, GLOBAL_GET_CACHED(double, SETTING_AUTO_SAVE_INTERVAL)) * 1000.0);
	if (OS::get_singleton()->get_ticks_msec() - last_save_msec >= interval_msec) {
		save();
	}
}

void StatisticsServer::save_on_suspend() {
	if (started && dirty && GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) != AUTO_SAVE_NEVER) {
		save();
	}
}

void StatisticsServer::save_on_unlock() {
	if (started && dirty && GLOBAL_GET_CACHED(int, SETTING_AUTO_SAVE) == AUTO_SAVE_ON_UNLOCK) {
		save();
	}
}

void StatisticsServer::finish() {
	if (started && dirty) {
		save();
	}
	started = false;
	entries.clear();
	resources.clear();
	pack_statistics.clear();
}

void StatisticsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_statistics", "path"), &StatisticsServer::load_statistics);
	ClassDB::bind_method(D_METHOD("add_statistics", "statistics"), &StatisticsServer::add_statistics);
	ClassDB::bind_method(D_METHOD("unload_statistics", "id"), &StatisticsServer::unload_statistics);
	ClassDB::bind_method(D_METHOD("has_statistics", "id"), &StatisticsServer::has_statistics);
	ClassDB::bind_method(D_METHOD("get_statistics", "id"), &StatisticsServer::get_statistics);
	ClassDB::bind_method(D_METHOD("get_loaded_ids"), &StatisticsServer::get_loaded_ids);
	ClassDB::bind_method(D_METHOD("has_statistic", "id"), &StatisticsServer::has_statistic);
	ClassDB::bind_method(D_METHOD("get_statistic", "id"), &StatisticsServer::get_statistic);
	ClassDB::bind_method(D_METHOD("get_statistic_ids"), &StatisticsServer::get_statistic_ids);
	ClassDB::bind_method(D_METHOD("set_value", "id", "value"), &StatisticsServer::set_value);
	ClassDB::bind_method(D_METHOD("add_value", "id", "amount"), &StatisticsServer::add_value, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("subtract_value", "id", "amount"), &StatisticsServer::subtract_value, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("raise_value", "id", "value"), &StatisticsServer::raise_value);
	ClassDB::bind_method(D_METHOD("lower_value", "id", "value"), &StatisticsServer::lower_value);
	ClassDB::bind_method(D_METHOD("get_value", "id"), &StatisticsServer::get_value);
	ClassDB::bind_method(D_METHOD("get_state", "id"), &StatisticsServer::get_state);
	ClassDB::bind_method(D_METHOD("get_states"), &StatisticsServer::get_states);
	ClassDB::bind_method(D_METHOD("reset_value", "id"), &StatisticsServer::reset_value);
	ClassDB::bind_method(D_METHOD("sync_value", "id", "value"), &StatisticsServer::sync_value);
	ClassDB::bind_method(D_METHOD("set_save_path", "path"), &StatisticsServer::set_save_path);
	ClassDB::bind_method(D_METHOD("get_save_path"), &StatisticsServer::get_save_path);
	ClassDB::bind_method(D_METHOD("is_dirty"), &StatisticsServer::is_dirty);
	ClassDB::bind_method(D_METHOD("save"), &StatisticsServer::save);
	ClassDB::bind_method(D_METHOD("load"), &StatisticsServer::load);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "save_path"), "set_save_path", "get_save_path");

	ADD_SIGNAL(MethodInfo("statistic_changed", PropertyInfo(Variant::STRING_NAME, "id"), PropertyInfo(Variant::NIL, "old_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), PropertyInfo(Variant::NIL, "new_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), PropertyInfo(Variant::BOOL, "from_sync")));
	ADD_SIGNAL(MethodInfo("statistics_loaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("statistics_unloaded", PropertyInfo(Variant::STRING_NAME, "id")));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("saved"));

	BIND_ENUM_CONSTANT(AUTO_SAVE_ON_UNLOCK);
	BIND_ENUM_CONSTANT(AUTO_SAVE_INTERVAL);
	BIND_ENUM_CONSTANT(AUTO_SAVE_NEVER);
}

StatisticsServer::StatisticsServer() {
	singleton = this;
	GLOBAL_DEF_BASIC(SETTING_ENABLED, false);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_DEFINITIONS, PROPERTY_HINT_FILE, "*.tres,*.res,*.json"), "");
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_VALUES, PROPERTY_HINT_FILE, "*.cfg"), "user://statistics.cfg");
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_AUTO_SAVE, PROPERTY_HINT_ENUM, "On Unlock,Interval,Never"), AUTO_SAVE_ON_UNLOCK);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, SETTING_AUTO_SAVE_INTERVAL, PROPERTY_HINT_RANGE, "1,3600,1,or_greater,suffix:s"), 60.0);
	GLOBAL_DEF(SETTING_AUTO_LOAD_PACKS, false);

	PCKPackageServer *packs = PCKPackageServer::get_singleton();
	if (packs) {
		packs->connect(SNAME("pack_mounted"), callable_mp(this, &StatisticsServer::_pack_mounted));
		packs->connect(SNAME("pack_unmounted"), callable_mp(this, &StatisticsServer::_pack_unmounted));
	}
}

StatisticsServer::~StatisticsServer() {
	PCKPackageServer *packs = PCKPackageServer::get_singleton();
	if (packs) {
		packs->disconnect(SNAME("pack_mounted"), callable_mp(this, &StatisticsServer::_pack_mounted));
		packs->disconnect(SNAME("pack_unmounted"), callable_mp(this, &StatisticsServer::_pack_unmounted));
	}
	singleton = nullptr;
}
