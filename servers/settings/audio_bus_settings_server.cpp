/**************************************************************************/
/*  audio_bus_settings_server.cpp                                         */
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

#include "audio_bus_settings_server.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/audio/audio_server.h"

static constexpr const char *SETTING_PLAYER_BUSES = "settings/audio_bus/player_buses";
static constexpr const char *SETTING_STORE_VOLUME = "settings/audio_bus/store_volume";
static constexpr const char *SETTING_STORE_MUTE = "settings/audio_bus/store_mute";
static constexpr const char *SETTING_STORE_SOLO = "settings/audio_bus/store_solo";

AudioBusSettingsServer *AudioBusSettingsServer::singleton = nullptr;

AudioBusSettingsServer *AudioBusSettingsServer::get_singleton() {
	return singleton;
}

void AudioBusSettingsServer::register_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::PACKED_STRING_ARRAY, SETTING_PLAYER_BUSES), PackedStringArray());
	GLOBAL_DEF(SETTING_STORE_VOLUME, true);
	GLOBAL_DEF(SETTING_STORE_MUTE, true);
	GLOBAL_DEF(SETTING_STORE_SOLO, false);
}

/////////////////////////////////////////////////////////////////////////////
// Domain.

StringName AudioBusSettingsServer::get_domain() const {
	return SNAME("audio_bus");
}

SettingsServer::ApplyPhase AudioBusSettingsServer::get_apply_phase() const {
	// After AudioServer::init() and load_default_bus_layout(), before any AudioStreamPlayer can play.
	return APPLY_PHASE_SERVERS;
}

StringName AudioBusSettingsServer::get_records_property() const {
	return SNAME("buses");
}

Dictionary AudioBusSettingsServer::_get_legacy_type_names(const String &p_text) const {
	// The file and the buses had the types AudioBusSettingsRows and AudioBusSettingsRow before #499.
	Dictionary names;
	names["AudioBusSettingsRows"] = "AudioBusSettings";
	names["AudioBusSettingsRow"] = "AudioBusSetting";
	return names;
}

StringName AudioBusSettingsServer::get_record_key() const {
	return SNAME("bus_name");
}

Ref<Resource> AudioBusSettingsServer::_create_default_settings() const {
	Ref<AudioBusSettings> default_settings;
	default_settings.instantiate();
	return default_settings;
}

uint32_t AudioBusSettingsServer::_get_stored_values() const {
	uint32_t values = 0;
	if (store_volume) {
		values |= AudioBusSetting::STORED_VOLUME;
	}
	if (store_mute) {
		values |= AudioBusSetting::STORED_MUTE;
	}
	if (store_solo) {
		values |= AudioBusSetting::STORED_SOLO;
	}
	return values;
}

static Ref<AudioBusSetting> _make_record_from_engine(int p_bus) {
	const AudioServer *audio_server = AudioServer::get_singleton();
	Ref<AudioBusSetting> record;
	record.instantiate();
	record->set_bus_name(audio_server->get_bus_name(p_bus));
	record->set_volume_db(audio_server->get_bus_volume_db(p_bus));
	record->set_mute(audio_server->is_bus_mute(p_bus));
	record->set_solo(audio_server->is_bus_solo(p_bus));
	return record;
}

static int _find_bus_record(const Array &p_list, const String &p_bus) {
	for (int i = 0; i < p_list.size(); i++) {
		const Ref<AudioBusSetting> record = p_list[i];
		if (record.is_valid() && record->get_bus_name() == p_bus) {
			return i;
		}
	}
	return -1;
}

Ref<AudioBusSetting> AudioBusSettingsServer::_get_layout_record(const String &p_bus) const {
	// The values of the layout as AudioServer had them when the defaults were captured; a bus added since: its current values.
	const int index = _find_bus_record(layout_buses, p_bus);
	if (index >= 0) {
		return copy_value(layout_buses[index]);
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	const int bus = audio_server != nullptr ? audio_server->get_bus_index(p_bus) : -1;
	return bus >= 0 ? _make_record_from_engine(bus) : Ref<AudioBusSetting>();
}

Ref<AudioBusSetting> AudioBusSettingsServer::_make_first_record(const String &p_bus) {
	const Ref<AudioBusSetting> record = _get_layout_record(p_bus);
	if (record.is_valid()) {
		const int index = _find_bus_record(start_buses, p_bus);
		if (index >= 0) {
			start_buses[index] = copy_value(record);
		} else {
			start_buses.push_back(copy_value(record));
		}
	}
	return record;
}

Array AudioBusSettingsServer::_make_layout_records() const {
	TypedArray<AudioBusSetting> records;
	const AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server == nullptr) {
		return records;
	}
	for (int i = 0; i < audio_server->get_bus_count(); i++) {
		const String bus_name = audio_server->get_bus_name(i);
		if (is_player_bus(bus_name)) {
			records.push_back(_get_layout_record(bus_name));
		}
	}
	return records;
}

// Sets the values that the project does not store to the values of the layout.
static void _set_unstored_values(const Ref<AudioBusSetting> &p_record, const Ref<AudioBusSetting> &p_layout, uint32_t p_stored) {
	if (p_record.is_null()) {
		return;
	}
	Ref<AudioBusSetting> layout = p_layout;
	if (layout.is_null()) {
		layout.instantiate();
	}
	if (!(p_stored & AudioBusSetting::STORED_VOLUME) && p_record->get_volume_db() != layout->get_volume_db()) {
		p_record->set_volume_db(layout->get_volume_db());
	}
	if (!(p_stored & AudioBusSetting::STORED_MUTE) && p_record->is_mute() != layout->is_mute()) {
		p_record->set_mute(layout->is_mute());
	}
	if (!(p_stored & AudioBusSetting::STORED_SOLO) && p_record->is_solo() != layout->is_solo()) {
		p_record->set_solo(layout->is_solo());
	}
}

void AudioBusSettingsServer::_apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names) {
	const StringName property = get_records_property();
	AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server == nullptr || !p_names.has(String(property))) {
		return;
	}
	_connect_audio_server();
	const uint32_t stored = _get_stored_values();
	const Array buses = p_settings->get(property);
	PackedStringArray missing;
	for (int i = 0; i < buses.size(); i++) {
		const Ref<AudioBusSetting> record = buses[i];
		if (record.is_null()) {
			continue;
		}
		const String bus_name = record->get_bus_name();
		// Other buses (mix buses, sends) keep what the layout or the game set.
		if (bus_name.is_empty() || !is_player_bus(bus_name)) {
			continue;
		}
		const int bus = audio_server->get_bus_index(bus_name);
		if (bus < 0) {
			// Kept in the settings, so the value comes back if a later layout has the bus again.
			if (!warned_buses.has(bus_name)) {
				warned_buses.insert(bus_name);
				missing.push_back(bus_name);
			}
			continue;
		}
		if (stored & AudioBusSetting::STORED_VOLUME) {
			audio_server->set_bus_volume_db(bus, record->get_volume_db());
		}
		if (stored & AudioBusSetting::STORED_MUTE) {
			audio_server->set_bus_mute(bus, record->is_mute());
		}
		if (stored & AudioBusSetting::STORED_SOLO) {
			audio_server->set_bus_solo(bus, record->is_solo());
		}
	}
	if (!missing.is_empty()) {
		WARN_PRINT(vformat("Audio bus settings: the bus layout has no bus %s; the stored values are kept but not applied.", String(", ").join(missing)));
	}
}

void AudioBusSettingsServer::_read_settings_from_engine(const Ref<Resource> &p_settings) {
	const AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server == nullptr) {
		return;
	}
	_connect_audio_server();
	if (layout_buses.is_empty()) {
		// The first read (the defaults): the layout before the player's values.
		for (int i = 0; i < audio_server->get_bus_count(); i++) {
			layout_buses.push_back(_make_record_from_engine(i));
		}
	}
	const uint32_t stored = _get_stored_values();
	const StringName property = get_records_property();
	const Array previous = p_settings->get(property);
	TypedArray<AudioBusSetting> buses;
	for (int i = 0; i < audio_server->get_bus_count(); i++) {
		const String bus_name = audio_server->get_bus_name(i);
		if (!is_player_bus(bus_name)) {
			continue;
		}
		const Ref<AudioBusSetting> record = _make_record_from_engine(i);
		_set_unstored_values(record, _get_layout_record(bus_name), stored);
		buses.push_back(record);
	}
	// Records of player buses that the current layout does not have stay.
	for (int j = 0; j < previous.size(); j++) {
		const Ref<AudioBusSetting> record = previous[j];
		if (record.is_valid() && is_player_bus(record->get_bus_name()) && audio_server->get_bus_index(record->get_bus_name()) < 0) {
			buses.push_back(copy_value(record));
		}
	}
	p_settings->set(property, buses);
	signaled_buses = Array(copy_value(buses));
}

Ref<Resource> AudioBusSettingsServer::_settings_to_storage(const Ref<Resource> &p_settings) const {
	ERR_FAIL_COND_V(p_settings.is_null(), Ref<Resource>());
	if (p_settings != get_default_settings()) {
		// save() converts the data to write first (load() and the format check convert the defaults): from here
		// until `saved` or `save_failed`, the buses write only the stored values.
		AudioBusSetting::set_written_values(_get_stored_values());
	}
	return p_settings;
}

Ref<Resource> AudioBusSettingsServer::_settings_from_storage(const Ref<Resource> &p_storage) const {
	const Ref<AudioBusSettings> storage = p_storage;
	ERR_FAIL_COND_V(storage.is_null(), Ref<Resource>());
	// Values the project does not store (any more) are ignored; stored values missing in the file come from the layout.
	const uint32_t stored = _get_stored_values();
	TypedArray<AudioBusSetting> buses;
	const TypedArray<AudioBusSetting> read_buses = storage->get_buses();
	for (int i = 0; i < read_buses.size(); i++) {
		const Ref<AudioBusSetting> file_bus = read_buses[i];
		if (file_bus.is_null() || file_bus->get_bus_name().is_empty()) {
			continue;
		}
		Ref<AudioBusSetting> record = _get_layout_record(file_bus->get_bus_name());
		if (record.is_null()) {
			record.instantiate();
			record->set_bus_name(file_bus->get_bus_name());
		}
		if ((stored & AudioBusSetting::STORED_VOLUME) && file_bus->has_value(AudioBusSetting::STORED_VOLUME)) {
			record->set_volume_db(file_bus->get_volume_db());
		}
		if ((stored & AudioBusSetting::STORED_MUTE) && file_bus->has_value(AudioBusSetting::STORED_MUTE)) {
			record->set_mute(file_bus->is_mute());
		}
		if ((stored & AudioBusSetting::STORED_SOLO) && file_bus->has_value(AudioBusSetting::STORED_SOLO)) {
			record->set_solo(file_bus->is_solo());
		}
		buses.push_back(record);
	}
	Ref<AudioBusSettings> result;
	result.instantiate();
	result->set_buses(buses);
	return result;
}

void AudioBusSettingsServer::_on_save_finished() {
	// Buses read from files accept every value again.
	AudioBusSetting::set_written_values(AudioBusSetting::STORED_ALL);
}

void AudioBusSettingsServer::_on_loaded() {
	if (AudioServer::get_singleton() == nullptr) {
		return;
	}
	const StringName property = get_records_property();
	const Array layout = _make_layout_records();
	// The layout is the default of this domain, also if the project names a defaults resource for it.
	const Ref<Resource> default_settings = get_default_settings();
	if (!values_equal(default_settings->get(property), layout)) {
		default_settings->set(property, copy_value(layout));
	}

	start_buses = layout;

	// One record per player bus of the layout, in layout order. A file from an older game version has no records for
	// buses added since: they keep their layout values. Records of player buses the layout does not have follow.
	const uint32_t stored = _get_stored_values();
	const Ref<Resource> pending = get_pending_settings();
	const Array current = pending->get(property);
	TypedArray<AudioBusSetting> merged;
	HashSet<String> used;
	for (int i = 0; i < layout.size(); i++) {
		const Ref<AudioBusSetting> layout_record = layout[i];
		const String bus_name = layout_record->get_bus_name();
		used.insert(bus_name);
		const int index = _find_bus_record(current, bus_name);
		if (index < 0) {
			merged.push_back(copy_value(layout_record));
			continue;
		}
		const Ref<AudioBusSetting> record = copy_value(current[index]);
		_set_unstored_values(record, layout_record, stored);
		merged.push_back(record);
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	for (int j = 0; j < current.size(); j++) {
		const Ref<AudioBusSetting> record = current[j];
		if (record.is_null() || used.has(record->get_bus_name())) {
			continue;
		}
		// Buses of the layout that are not player buses are dropped; unknown player buses stay in the file.
		if (is_player_bus(record->get_bus_name()) && audio_server->get_bus_index(record->get_bus_name()) < 0) {
			merged.push_back(copy_value(record));
		}
	}
	if (!values_equal(merged, current)) {
		pending->set(property, merged);
	}
}

void AudioBusSettingsServer::_connect_audio_server() {
	// AudioServer does not exist yet when this server is constructed: connected on the first read or apply (startup).
	AudioServer *audio_server = AudioServer::get_singleton();
	if (audio_server == nullptr) {
		return;
	}
	const Callable callback = callable_mp(this, &AudioBusSettingsServer::_on_bus_layout_changed);
	if (!audio_server->is_connected(SNAME("bus_layout_changed"), callback)) {
		audio_server->connect(SNAME("bus_layout_changed"), callback);
	}
}

void AudioBusSettingsServer::_on_bus_layout_changed() {
	// A new layout (set_bus_layout(), add_bus(), remove_bus(), ...) resets the bus values: the applied values of the
	// player buses are pushed again; other buses keep the values of the new layout. Before startup the layout becomes
	// the defaults instead.
	if (!is_started()) {
		return;
	}
	const Ref<Resource> applied_settings = get_applied_settings();
	if (applied_settings.is_null()) {
		return;
	}
	PackedStringArray names;
	names.push_back(get_records_property());
	_apply_settings(applied_settings, names);
	emit_signal(SNAME("bus_layout_changed"));
}

/////////////////////////////////////////////////////////////////////////////
// Player buses and stored values.

void AudioBusSettingsServer::set_player_buses(const PackedStringArray &p_buses) {
	player_buses = p_buses;
}

PackedStringArray AudioBusSettingsServer::get_player_buses() const {
	return player_buses;
}

bool AudioBusSettingsServer::is_player_bus(const StringName &p_bus) const {
	if (String(p_bus).is_empty()) {
		return false;
	}
	return player_buses.is_empty() || player_buses.has(String(p_bus));
}

void AudioBusSettingsServer::set_store_volume(bool p_enabled) {
	store_volume = p_enabled;
}

bool AudioBusSettingsServer::is_storing_volume() const {
	return store_volume;
}

void AudioBusSettingsServer::set_store_mute(bool p_enabled) {
	store_mute = p_enabled;
}

bool AudioBusSettingsServer::is_storing_mute() const {
	return store_mute;
}

void AudioBusSettingsServer::set_store_solo(bool p_enabled) {
	store_solo = p_enabled;
}

bool AudioBusSettingsServer::is_storing_solo() const {
	return store_solo;
}

/////////////////////////////////////////////////////////////////////////////
// Typed API.

PackedStringArray AudioBusSettingsServer::get_bus_names() const {
	PackedStringArray names;
	const TypedArray<Resource> records = get_records();
	for (int i = 0; i < records.size(); i++) {
		const Ref<Resource> record = records[i];
		if (record.is_valid()) {
			names.push_back(record->get(SNAME("bus_name")));
		}
	}
	return names;
}

bool AudioBusSettingsServer::has_bus(const StringName &p_bus) const {
	if (find_record(String(p_bus)) >= 0) {
		return true;
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	return audio_server != nullptr && audio_server->get_bus_index(p_bus) >= 0;
}

bool AudioBusSettingsServer::_check_settable(const StringName &p_bus, bool p_stored, const char *p_value) const {
	if (!p_stored) {
		WARN_PRINT(vformat("Audio bus settings: the %s of a bus is not stored; enable the project setting \"settings/audio_bus/store_%s\" to let the player change it.", p_value, p_value));
		return false;
	}
	if (!is_player_bus(p_bus)) {
		WARN_PRINT(vformat("Audio bus settings: \"%s\" is not a player bus (project setting \"%s\"); its values come from the bus layout.", p_bus, SETTING_PLAYER_BUSES));
		return false;
	}
	return true;
}

void AudioBusSettingsServer::_set_bus_value(const StringName &p_bus, const StringName &p_name, const Variant &p_value) {
	const int index = find_record(String(p_bus));
	if (index >= 0) {
		set_record_value(index, p_name, p_value);
		return;
	}
	// A player bus of the layout without an record yet (a layout set by the game): the record starts from the layout values.
	const Ref<AudioBusSetting> record = _make_first_record(p_bus);
	ERR_FAIL_COND_MSG(record.is_null(), vformat("Audio bus settings: there is no bus \"%s\".", p_bus));
	record->set(p_name, p_value);
	add_record(record);
}

Variant AudioBusSettingsServer::_get_bus_value(const StringName &p_bus, const StringName &p_name) const {
	const int index = find_record(String(p_bus));
	if (index >= 0) {
		return get_record_value(index, p_name);
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	const int bus = audio_server != nullptr ? audio_server->get_bus_index(p_bus) : -1;
	ERR_FAIL_COND_V_MSG(bus < 0, Variant(), vformat("Audio bus settings: there is no bus \"%s\".", p_bus));
	return _make_record_from_engine(bus)->get(p_name);
}

void AudioBusSettingsServer::set_bus_volume_db(const StringName &p_bus, float p_volume_db) {
	if (!_check_settable(p_bus, store_volume, "volume")) {
		return;
	}
	const float volume_db = Math::is_nan(p_volume_db) ? 0.0f : CLAMP(p_volume_db, AudioBusSetting::MIN_VOLUME_DB, AudioBusSetting::MAX_VOLUME_DB);
	_set_bus_value(p_bus, SNAME("volume_db"), volume_db);
}

float AudioBusSettingsServer::get_bus_volume_db(const StringName &p_bus) const {
	const Variant value = _get_bus_value(p_bus, SNAME("volume_db"));
	return value.get_type() == Variant::NIL ? 0.0f : float(value);
}

void AudioBusSettingsServer::set_bus_volume_linear(const StringName &p_bus, float p_volume_linear) {
	set_bus_volume_db(p_bus, p_volume_linear > 0.0f ? Math::linear_to_db(p_volume_linear) : AudioBusSetting::MIN_VOLUME_DB);
}

float AudioBusSettingsServer::get_bus_volume_linear(const StringName &p_bus) const {
	const Variant value = _get_bus_value(p_bus, SNAME("volume_db"));
	if (value.get_type() == Variant::NIL) {
		return 0.0f;
	}
	const float volume_db = value;
	return volume_db <= AudioBusSetting::MIN_VOLUME_DB ? 0.0f : Math::db_to_linear(volume_db);
}

void AudioBusSettingsServer::set_bus_mute(const StringName &p_bus, bool p_mute) {
	if (!_check_settable(p_bus, store_mute, "mute")) {
		return;
	}
	_set_bus_value(p_bus, SNAME("mute"), p_mute);
}

bool AudioBusSettingsServer::is_bus_mute(const StringName &p_bus) const {
	const Variant value = _get_bus_value(p_bus, SNAME("mute"));
	return value.get_type() != Variant::NIL && bool(value);
}

bool AudioBusSettingsServer::is_bus_mute_waiting(const StringName &p_bus) const {
	if (get_apply_mode() == APPLY_MODE_IMMEDIATE) {
		return false;
	}
	// AudioBusMuteButton asks once per frame: the lists are shared, not copied, and the names are compared as String.
	const Ref<AudioBusSettings> pending_settings = get_pending_settings();
	const Ref<AudioBusSettings> applied_settings = get_applied_settings();
	if (pending_settings.is_null() || applied_settings.is_null()) {
		return false;
	}
	const String bus_name = p_bus;
	const Array pending_buses = pending_settings->get_buses();
	const int pending_index = _find_bus_record(pending_buses, bus_name);
	if (pending_index < 0) {
		return false;
	}
	const bool chosen = Ref<AudioBusSetting>(pending_buses[pending_index])->is_mute();
	const Array applied_buses = applied_settings->get_buses();
	const int applied_index = _find_bus_record(applied_buses, bus_name);
	if (applied_index >= 0) {
		return Ref<AudioBusSetting>(applied_buses[applied_index])->is_mute() != chosen;
	}
	// A bus added after the settings were read. AudioServer cannot answer: a script may have muted the bus since.
	const int start_index = _find_bus_record(start_buses, bus_name);
	if (start_index >= 0) {
		return Ref<AudioBusSetting>(start_buses[start_index])->is_mute() != chosen;
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	const int bus = audio_server != nullptr ? audio_server->get_bus_index(p_bus) : -1;
	return bus >= 0 && audio_server->is_bus_mute(bus) != chosen;
}

void AudioBusSettingsServer::set_bus_solo(const StringName &p_bus, bool p_solo) {
	if (!_check_settable(p_bus, store_solo, "solo")) {
		return;
	}
	_set_bus_value(p_bus, SNAME("solo"), p_solo);
}

bool AudioBusSettingsServer::is_bus_solo(const StringName &p_bus) const {
	const Variant value = _get_bus_value(p_bus, SNAME("solo"));
	return value.get_type() != Variant::NIL && bool(value);
}

/////////////////////////////////////////////////////////////////////////////
// Presets.

Error AudioBusSettingsServer::apply_preset(const Ref<AudioBusSettings> &p_preset) {
	ERR_FAIL_COND_V_MSG(p_preset.is_null(), ERR_INVALID_PARAMETER, "Audio bus settings: the preset is null.");
	const StringName property = get_records_property();
	const uint32_t stored = _get_stored_values();
	Array list = copy_value(Array(get_settings()->get(property)));
	const TypedArray<AudioBusSetting> preset_buses = p_preset->get_buses();
	for (int i = 0; i < preset_buses.size(); i++) {
		const Ref<AudioBusSetting> preset_record = preset_buses[i];
		if (preset_record.is_null() || !is_player_bus(preset_record->get_bus_name())) {
			continue;
		}
		int index = _find_bus_record(list, preset_record->get_bus_name());
		if (index < 0) {
			const Ref<AudioBusSetting> layout_record = _make_first_record(preset_record->get_bus_name());
			if (layout_record.is_null()) {
				continue; // Neither stored nor in the layout.
			}
			list.push_back(layout_record);
			index = list.size() - 1;
		}
		const Ref<AudioBusSetting> record = list[index];
		if (stored & AudioBusSetting::STORED_VOLUME) {
			record->set_volume_db(preset_record->get_volume_db());
		}
		if (stored & AudioBusSetting::STORED_MUTE) {
			record->set_mute(preset_record->is_mute());
		}
		if (stored & AudioBusSetting::STORED_SOLO) {
			record->set_solo(preset_record->is_solo());
		}
	}
	current_preset = p_preset;
	// One change of the list: applied at once in APPLY_MODE_IMMEDIATE.
	set_value(property, list);
	return OK;
}

bool AudioBusSettingsServer::matches_preset(const Ref<AudioBusSettings> &p_preset) const {
	if (p_preset.is_null()) {
		return false;
	}
	const uint32_t stored = _get_stored_values();
	const Array list = get_settings()->get(get_records_property());
	const TypedArray<AudioBusSetting> preset_buses = p_preset->get_buses();
	for (int i = 0; i < preset_buses.size(); i++) {
		const Ref<AudioBusSetting> preset_record = preset_buses[i];
		if (preset_record.is_null() || !is_player_bus(preset_record->get_bus_name())) {
			continue;
		}
		const int index = _find_bus_record(list, preset_record->get_bus_name());
		if (index < 0) {
			continue;
		}
		const Ref<AudioBusSetting> record = list[index];
		if ((stored & AudioBusSetting::STORED_VOLUME) && !Math::is_equal_approx(record->get_volume_db(), preset_record->get_volume_db())) {
			return false;
		}
		if ((stored & AudioBusSetting::STORED_MUTE) && record->is_mute() != preset_record->is_mute()) {
			return false;
		}
		if ((stored & AudioBusSetting::STORED_SOLO) && record->is_solo() != preset_record->is_solo()) {
			return false;
		}
	}
	return true;
}

Ref<AudioBusSettings> AudioBusSettingsServer::get_current_preset() const {
	// A change of a single value makes the current preset "Custom" until the values match the preset again.
	if (current_preset.is_valid() && matches_preset(current_preset)) {
		return current_preset;
	}
	return Ref<AudioBusSettings>();
}

bool AudioBusSettingsServer::is_custom() const {
	return get_current_preset().is_null();
}

/////////////////////////////////////////////////////////////////////////////
// Signals.

void AudioBusSettingsServer::_notify_value_applied(const StringName &p_name, const Variant &p_value) {
	RecordSettingsServer::_notify_value_applied(p_name, p_value);
	if (p_name != get_records_property()) {
		return;
	}
	const AudioServer *audio_server = AudioServer::get_singleton();
	const uint32_t stored = _get_stored_values();
	const Array buses = p_value;
	const Array previous = signaled_buses;
	signaled_buses = Array(copy_value(buses));
	PackedStringArray previous_names;
	Array previous_records;
	for (int j = 0; j < previous.size(); j++) {
		const Ref<Resource> record = previous[j];
		if (record.is_valid()) {
			previous_names.push_back(record->get(SNAME("bus_name")));
			previous_records.push_back(record);
		}
	}
	PackedStringArray bus_names;
	for (int i = 0; i < buses.size(); i++) {
		const Ref<Resource> record = buses[i];
		if (record.is_null()) {
			continue;
		}
		const String bus_name = record->get(SNAME("bus_name"));
		bus_names.push_back(bus_name);
		// Values of buses that the layout does not have, or that are not player buses, did not reach AudioServer.
		if (!is_player_bus(bus_name) || (audio_server != nullptr && audio_server->get_bus_index(bus_name) < 0)) {
			continue;
		}
		Ref<Resource> old_record;
		const int64_t old_index = previous_names.find(bus_name);
		if (old_index >= 0) {
			old_record = previous_records[old_index];
		}
		const float volume_db = record->get(SNAME("volume_db"));
		const bool mute = record->get(SNAME("mute"));
		const bool solo = record->get(SNAME("solo"));
		if ((stored & AudioBusSetting::STORED_VOLUME) && (old_record.is_null() || !Math::is_equal_approx(float(old_record->get(SNAME("volume_db"))), volume_db))) {
			// The 32-bit member reads back as -12.300000190734863; the signal carries -12.3 (#189).
			emit_signal(SNAME("bus_volume_changed"), StringName(bus_name), snap_property_value(record.ptr(), SNAME("volume_db"), double(volume_db)));
		}
		if ((stored & AudioBusSetting::STORED_MUTE) && (old_record.is_null() || bool(old_record->get(SNAME("mute"))) != mute)) {
			emit_signal(SNAME("bus_mute_changed"), StringName(bus_name), mute);
		}
		if ((stored & AudioBusSetting::STORED_SOLO) && (old_record.is_null() || bool(old_record->get(SNAME("solo"))) != solo)) {
			emit_signal(SNAME("bus_solo_changed"), StringName(bus_name), solo);
		}
	}
	if (!(bus_names == previous_names)) {
		emit_signal(SNAME("bus_layout_changed"));
	}
}

void AudioBusSettingsServer::_bind_methods() {
	ADD_SIGNAL(MethodInfo("bus_volume_changed", PropertyInfo(Variant::STRING_NAME, "bus_name"), PropertyInfo(Variant::FLOAT, "volume_db")));
	ADD_SIGNAL(MethodInfo("bus_mute_changed", PropertyInfo(Variant::STRING_NAME, "bus_name"), PropertyInfo(Variant::BOOL, "muted")));
	ADD_SIGNAL(MethodInfo("bus_solo_changed", PropertyInfo(Variant::STRING_NAME, "bus_name"), PropertyInfo(Variant::BOOL, "solo")));
	ADD_SIGNAL(MethodInfo("bus_layout_changed"));

	ClassDB::bind_method(D_METHOD("set_player_buses", "buses"), &AudioBusSettingsServer::set_player_buses);
	ClassDB::bind_method(D_METHOD("get_player_buses"), &AudioBusSettingsServer::get_player_buses);
	ClassDB::bind_method(D_METHOD("is_player_bus", "bus"), &AudioBusSettingsServer::is_player_bus);
	ClassDB::bind_method(D_METHOD("set_store_volume", "enabled"), &AudioBusSettingsServer::set_store_volume);
	ClassDB::bind_method(D_METHOD("is_storing_volume"), &AudioBusSettingsServer::is_storing_volume);
	ClassDB::bind_method(D_METHOD("set_store_mute", "enabled"), &AudioBusSettingsServer::set_store_mute);
	ClassDB::bind_method(D_METHOD("is_storing_mute"), &AudioBusSettingsServer::is_storing_mute);
	ClassDB::bind_method(D_METHOD("set_store_solo", "enabled"), &AudioBusSettingsServer::set_store_solo);
	ClassDB::bind_method(D_METHOD("is_storing_solo"), &AudioBusSettingsServer::is_storing_solo);

	ClassDB::bind_method(D_METHOD("get_bus_names"), &AudioBusSettingsServer::get_bus_names);
	ClassDB::bind_method(D_METHOD("has_bus", "bus"), &AudioBusSettingsServer::has_bus);
	ClassDB::bind_method(D_METHOD("set_bus_volume_db", "bus", "volume_db"), &AudioBusSettingsServer::set_bus_volume_db);
	ClassDB::bind_method(D_METHOD("get_bus_volume_db", "bus"), &AudioBusSettingsServer::get_bus_volume_db);
	ClassDB::bind_method(D_METHOD("set_bus_volume_linear", "bus", "volume_linear"), &AudioBusSettingsServer::set_bus_volume_linear);
	ClassDB::bind_method(D_METHOD("get_bus_volume_linear", "bus"), &AudioBusSettingsServer::get_bus_volume_linear);
	ClassDB::bind_method(D_METHOD("set_bus_mute", "bus", "mute"), &AudioBusSettingsServer::set_bus_mute);
	ClassDB::bind_method(D_METHOD("is_bus_mute", "bus"), &AudioBusSettingsServer::is_bus_mute);
	ClassDB::bind_method(D_METHOD("set_bus_solo", "bus", "solo"), &AudioBusSettingsServer::set_bus_solo);
	ClassDB::bind_method(D_METHOD("is_bus_solo", "bus"), &AudioBusSettingsServer::is_bus_solo);

	ClassDB::bind_method(D_METHOD("apply_preset", "preset"), &AudioBusSettingsServer::apply_preset);
	ClassDB::bind_method(D_METHOD("matches_preset", "preset"), &AudioBusSettingsServer::matches_preset);
	ClassDB::bind_method(D_METHOD("get_current_preset"), &AudioBusSettingsServer::get_current_preset);
	ClassDB::bind_method(D_METHOD("is_custom"), &AudioBusSettingsServer::is_custom);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "player_buses"), "set_player_buses", "get_player_buses");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store_volume"), "set_store_volume", "is_storing_volume");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store_mute"), "set_store_mute", "is_storing_mute");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "store_solo"), "set_store_solo", "is_storing_solo");
}

AudioBusSettingsServer::AudioBusSettingsServer() {
	if (singleton == nullptr) {
		singleton = this;
	}
	register_settings();
	const ProjectSettings *project_settings = ProjectSettings::get_singleton();
	if (project_settings != nullptr) {
		player_buses = project_settings->get_setting_with_override(SETTING_PLAYER_BUSES);
		store_volume = project_settings->get_setting_with_override(SETTING_STORE_VOLUME);
		store_mute = project_settings->get_setting_with_override(SETTING_STORE_MUTE);
		store_solo = project_settings->get_setting_with_override(SETTING_STORE_SOLO);
	}
	connect(SNAME("loaded"), callable_mp(this, &AudioBusSettingsServer::_on_loaded));
	connect(SNAME("saved"), callable_mp(this, &AudioBusSettingsServer::_on_save_finished));
	connect(SNAME("save_failed"), callable_mp(this, &AudioBusSettingsServer::_on_save_finished).unbind(2));
}

AudioBusSettingsServer::~AudioBusSettingsServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
