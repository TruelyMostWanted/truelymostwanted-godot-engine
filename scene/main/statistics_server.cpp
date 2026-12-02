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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/os/time.h"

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

Error StatisticsServer::register_statistic(const Ref<Statistic> &p_statistic) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_statistic.is_null(), ERR_INVALID_PARAMETER, "StatisticsServer.register_statistic(): the statistic is null.");
	const StringName id = p_statistic->get_id();
	ERR_FAIL_COND_V_MSG(id == StringName(), ERR_INVALID_PARAMETER, "StatisticsServer.register_statistic(): the statistic has no id.");
	Entry *entry = entries.getptr(id);
	if (entry && entry->statistic == p_statistic) {
		return OK;
	}
	ERR_FAIL_COND_V_MSG(entry && entry->statistic.is_valid(), ERR_ALREADY_EXISTS, vformat("StatisticsServer.register_statistic(): another statistic is registered as \"%s\".", id));

	// A value loaded before the registration wins over the default.
	Variant value = p_statistic->get_typed_default();
	if (entry) {
		Variant stored;
		if (p_statistic->convert_value(entry->value, stored)) {
			value = stored;
		}
		entry->statistic = p_statistic;
		entry->value = value;
	} else {
		entries.insert(id, Entry{ p_statistic, value });
	}
	p_statistic->connect_changed(callable_mp(this, &StatisticsServer::_statistic_changed).bind(id));
	emit_signal(SNAME("statistics_changed"));
	return OK;
}

Error StatisticsServer::unregister_statistic(const StringName &p_id) {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	Entry *entry = _find_registered(p_id, "unregister_statistic");
	if (!entry) {
		return ERR_DOES_NOT_EXIST;
	}
	// The value stays: it is saved again and applied when the statistic comes back.
	entry->statistic->disconnect_changed(callable_mp(this, &StatisticsServer::_statistic_changed).bind(p_id));
	entry->statistic.unref();
	emit_signal(SNAME("statistics_changed"));
	return OK;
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
	return save_path.is_empty() ? String(GLOBAL_GET(SETTING_SAVE_PATH)) : save_path;
}

Error StatisticsServer::save() {
	STATISTICS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	const String path = get_save_path();
	ERR_FAIL_COND_V_MSG(path.is_empty(), ERR_FILE_BAD_PATH, "StatisticsServer.save(): the save path is empty.");
#ifdef WEB_ENABLED
	ERR_FAIL_COND_V_MSG(!path.begins_with("user://"), ERR_FILE_BAD_PATH, "StatisticsServer.save(): on the web the save path must start with user://.");
#endif
	// Other sections of the file (achievements) stay.
	Ref<ConfigFile> file;
	file.instantiate();
	if (FileAccess::exists(path)) {
		if (file->load(path) != OK) {
			// A damaged file must not block every later save: it is replaced.
			WARN_PRINT(vformat("StatisticsServer.save(): could not read \"%s\"; its content is replaced.", path));
			file.instantiate();
		}
		if (file->has_section(SAVE_SECTION)) {
			file->erase_section(SAVE_SECTION);
		}
		if (file->has_section(SAVE_TIME_SECTION)) {
			file->erase_section(SAVE_TIME_SECTION);
		}
	} else {
		const String folder = path.get_base_dir();
		if (!DirAccess::exists(folder)) {
			DirAccess::make_dir_recursive_absolute(folder);
		}
	}
	for (const KeyValue<StringName, Entry> &kv : entries) {
		file->set_value(SAVE_SECTION, kv.key, kv.value.value);
		if (kv.value.changed_time != 0) {
			file->set_value(SAVE_TIME_SECTION, kv.key, kv.value.changed_time);
		}
	}
	const Error error = file->save(path);
	ERR_FAIL_COND_V_MSG(error != OK, error, vformat("StatisticsServer.save(): could not write \"%s\".", path));
	dirty = false;
	last_save_msec = OS::get_singleton()->get_ticks_msec();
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
	if (FileAccess::exists(path)) {
		result = file->load(path);
		ERR_FAIL_COND_V_MSG(result != OK, result, vformat("StatisticsServer.load(): could not read \"%s\".", path));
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
	started = true;
	load();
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

void StatisticsServer::finish() {
	if (started && dirty) {
		save();
	}
	started = false;
	entries.clear();
}

void StatisticsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_statistic", "statistic"), &StatisticsServer::register_statistic);
	ClassDB::bind_method(D_METHOD("unregister_statistic", "id"), &StatisticsServer::unregister_statistic);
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
	ADD_SIGNAL(MethodInfo("statistics_changed"));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("saved"));

	BIND_ENUM_CONSTANT(AUTO_SAVE_ON_UNLOCK);
	BIND_ENUM_CONSTANT(AUTO_SAVE_INTERVAL);
	BIND_ENUM_CONSTANT(AUTO_SAVE_NEVER);
}

StatisticsServer::StatisticsServer() {
	singleton = this;
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, SETTING_SAVE_PATH), "user://achievements.cfg");
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_AUTO_SAVE, PROPERTY_HINT_ENUM, "On Unlock,Interval,Never"), AUTO_SAVE_ON_UNLOCK);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, SETTING_AUTO_SAVE_INTERVAL, PROPERTY_HINT_RANGE, "1,3600,1,or_greater,suffix:s"), 60.0);
}

StatisticsServer::~StatisticsServer() {
	singleton = nullptr;
}
