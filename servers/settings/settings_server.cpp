/**************************************************************************/
/*  settings_server.cpp                                                   */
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

#include "settings_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/number_text.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_tree_mapper.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/os/main_loop.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport_server.h"
#include "scene/main/window.h"
#include "servers/settings/settings_server_manager.h"

static constexpr const char *SETTING_GENERAL_FOLDER = "settings/general/folder";
static constexpr const char *SETTING_GENERAL_DEFAULT_FORMAT = "settings/general/default_format";
static constexpr const char *SETTING_ONLY_CHANGED = "settings/general/only_changed_values";
static constexpr const char *SETTING_AUTOSAVE = "settings/general/autosave";
static constexpr const char *SETTING_CONFIRMATION_TIMEOUT = "settings/general/confirmation_timeout";
// Per domain: `settings/<domain>/<key>`.
static constexpr const char *SETTING_DOMAIN_PREFIX = "settings/";
static constexpr const char *SETTING_KEY_FILE_NAME = "file_name";
static constexpr const char *SETTING_KEY_OVERRIDE_FORMAT = "override_format";
static constexpr const char *SETTING_KEY_FORMAT = "format";
static constexpr const char *SETTING_KEY_DEFAULTS = "defaults";

// Metadata key in the settings file (INI and JSON) with the format version of the domain.
static constexpr const char *META_SETTINGS_VERSION = "settings_version";

/////////////////////////////////////////////////////////////////////////////
// Helpers.

// Whether a property is a stored value of a settings resource.
static bool _is_value(const PropertyInfo &p_info) {
	if (!(p_info.usage & PROPERTY_USAGE_STORAGE) || (p_info.usage & PROPERTY_USAGE_RESOURCE_NOT_PERSISTENT)) {
		return false;
	}
	return p_info.name != "script" && !p_info.name.begins_with("resource_") && !p_info.name.begins_with("metadata/") && !p_info.name.begins_with("__");
}

static bool _find_info(const List<PropertyInfo> &p_list, const StringName &p_name, PropertyInfo &r_info) {
	for (const PropertyInfo &info : p_list) {
		if (info.name == p_name) {
			r_info = info;
			return true;
		}
	}
	return false;
}

// The property `p_name` of `p_object` as Object::get_property_list() gives it, without listing the others where possible.
// Nothing is kept: _validate_property() may give another answer each time.
static bool _get_value_info(const Object *p_object, const StringName &p_name, PropertyInfo &r_info) {
	if (ClassDB::get_property_info(p_object->get_class_name(), p_name, &r_info, false, p_object) && r_info.name == p_name) {
		return true;
	}
	List<PropertyInfo> list;
	if (p_object->get_script_instance() != nullptr) {
		p_object->get_script_instance()->get_property_list(&list);
		if (_find_info(list, p_name, r_info)) {
			return true;
		}
		list.clear();
	}
	p_object->get_property_list(&list);
	return _find_info(list, p_name, r_info);
}

void SettingsServer::get_value_infos(const Object *p_object, LocalVector<PropertyInfo> &r_infos) {
	r_infos.clear();
	ERR_FAIL_NULL(p_object);
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &info : list) {
		if (_is_value(info)) {
			r_infos.push_back(info);
		}
	}
}

Variant SettingsServer::copy_value(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::OBJECT: {
			const Ref<Resource> resource = p_value;
			if (resource.is_valid() && resource->get_path().is_empty()) {
				return copy_settings(resource);
			}
			return p_value;
		}
		case Variant::ARRAY: {
			const Array source = p_value;
			Array copy = source.duplicate(false);
			for (int i = 0; i < copy.size(); i++) {
				copy[i] = copy_value(source[i]);
			}
			return copy;
		}
		case Variant::DICTIONARY: {
			const Dictionary source = p_value;
			return source.duplicate(true);
		}
		default:
			return p_value.duplicate(true);
	}
}

bool SettingsServer::values_equal(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() == Variant::OBJECT && p_b.get_type() == Variant::OBJECT) {
		const Ref<Resource> a = p_a;
		const Ref<Resource> b = p_b;
		if (a.is_null() || b.is_null() || a == b) {
			return p_a == p_b;
		}
		if (a->get_class_name() != b->get_class_name() || a->get_script() != b->get_script()) {
			return false;
		}
		LocalVector<PropertyInfo> infos;
		get_value_infos(a.ptr(), infos);
		for (const PropertyInfo &info : infos) {
			if (!values_equal(a->get(info.name), b->get(info.name))) {
				return false;
			}
		}
		return true;
	}
	if (p_a.get_type() == Variant::ARRAY && p_b.get_type() == Variant::ARRAY) {
		const Array a = p_a;
		const Array b = p_b;
		if (a.size() != b.size()) {
			return false;
		}
		for (int i = 0; i < a.size(); i++) {
			if (!values_equal(a[i], b[i])) {
				return false;
			}
		}
		return true;
	}
	if (p_a.get_type() == Variant::FLOAT && p_b.get_type() == Variant::FLOAT) {
		// A 32-bit member (0.2f read as 0.20000000298023224) equals the value it was set to (0.2).
		return snap_float(p_a) == snap_float(p_b);
	}
	return p_a == p_b;
}

Ref<Resource> SettingsServer::copy_settings(const Ref<Resource> &p_settings) {
	if (p_settings.is_null()) {
		return Ref<Resource>();
	}
	Ref<Resource> copy = p_settings->duplicate(false);
	ERR_FAIL_COND_V(copy.is_null(), Ref<Resource>());
	LocalVector<PropertyInfo> infos;
	get_value_infos(p_settings.ptr(), infos);
	for (const PropertyInfo &info : infos) {
		copy->set(info.name, copy_value(p_settings->get(info.name)));
	}
	return copy;
}

double SettingsServer::snap_float(double p_value, double p_step, double p_offset) {
	if (!Math::is_finite(p_value)) {
		return p_value;
	}
	double value = p_value;
	// Values beyond 2^40 have no three decimals left in a double; they are kept.
	if (Math::abs(value) < 1099511627776.0) {
		const double step = MAX(Math::is_finite(p_step) ? p_step : FLOAT_STEP, FLOAT_STEP);
		const double offset = Math::is_finite(p_offset) ? p_offset : 0.0;
		value = Math::round((value - offset) / step) * step + offset;
		// n / 1000 is the double nearest to the decimal value, so 3 * 0.1 is 0.3 and not 0.30000000000000004.
		value = Math::round(value * 1000.0) / 1000.0;
	}
	return value == 0.0 ? 0.0 : value;
}

void SettingsServer::get_float_step(const PropertyInfo &p_info, double &r_step, double &r_offset) {
	r_step = FLOAT_STEP;
	r_offset = 0.0;
	if (p_info.hint != PROPERTY_HINT_RANGE) {
		return;
	}
	const String step = p_info.hint_string.get_slicec(',', 2);
	if (!step.is_valid_float() || NumberText::to_float(step) < FLOAT_STEP) {
		return;
	}
	r_step = NumberText::to_float(step);
	const String offset = p_info.hint_string.get_slicec(',', 0);
	r_offset = offset.is_valid_float() ? NumberText::to_float(offset) : 0.0;
}

Variant SettingsServer::snap_property_value(const Object *p_object, const StringName &p_name, const Variant &p_value) {
	if (p_value.get_type() != Variant::FLOAT) {
		return p_value;
	}
	double step = FLOAT_STEP;
	double offset = 0.0;
	PropertyInfo info;
	if (p_object != nullptr && _get_value_info(p_object, p_name, info)) {
		get_float_step(info, step, offset);
	}
	return snap_float(p_value, step, offset);
}

void SettingsServer::snap_resource_floats(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return;
	}
	LocalVector<PropertyInfo> infos;
	get_value_infos(p_resource.ptr(), infos);
	for (const PropertyInfo &info : infos) {
		const Variant value = p_resource->get(info.name);
		if (info.type == Variant::FLOAT && value.get_type() == Variant::FLOAT) {
			double step = FLOAT_STEP;
			double offset = 0.0;
			get_float_step(info, step, offset);
			const double snapped = snap_float(value, step, offset);
			if (snapped != double(value)) {
				p_resource->set(info.name, snapped);
			}
		} else if (value.get_type() == Variant::ARRAY) {
			// List records. Records with a resource path are shared (like copy_value(), which keeps them) and left alone.
			const Array list = value;
			for (int i = 0; i < list.size(); i++) {
				const Ref<Resource> record = list[i];
				if (record.is_valid() && record != p_resource && record->get_path().is_empty()) {
					snap_resource_floats(record);
				}
			}
		}
	}
}

/////////////////////////////////////////////////////////////////////////////
// Project settings.

void SettingsServer::register_settings() {
	// No folder picker: PROPERTY_HINT_DIR browses only `res://`, and the folder belongs in `user://` (#404).
	GLOBAL_DEF(PropertyInfo(Variant::STRING, SETTING_GENERAL_FOLDER, PROPERTY_HINT_PLACEHOLDER_TEXT, "user://settings"), "user://settings");
	// Values of SettingsServer::TextFormat.
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_GENERAL_DEFAULT_FORMAT, PROPERTY_HINT_ENUM, "JSON,INI,CSV,XML,TOML"), TEXT_FORMAT_INI);
	GLOBAL_DEF(SETTING_ONLY_CHANGED, true);
	GLOBAL_DEF(SETTING_AUTOSAVE, true);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, SETTING_CONFIRMATION_TIMEOUT, PROPERTY_HINT_RANGE, "1,120,0.5,or_greater,suffix:s"), 15.0);
}

static Variant _get_project_setting(const String &p_name, const Variant &p_default) {
	const ProjectSettings *project_settings = ProjectSettings::get_singleton();
	if (project_settings == nullptr || !project_settings->has_setting(p_name)) {
		return p_default;
	}
	return project_settings->get_setting_with_override(p_name);
}

String SettingsServer::get_storage_folder() {
	const String folder = _get_project_setting(SETTING_GENERAL_FOLDER, "user://settings");
	return folder.is_empty() ? String("user://settings") : folder;
}

String SettingsServer::get_domain_setting_name(const StringName &p_domain, const String &p_key) {
	return String(SETTING_DOMAIN_PREFIX) + String(p_domain) + "/" + p_key;
}

void SettingsServer::register_domain_settings(const StringName &p_domain, bool p_csv) {
	ERR_FAIL_COND(p_domain == StringName());
	if (ProjectSettings::get_singleton() == nullptr) {
		return;
	}
	GLOBAL_DEF(PropertyInfo(Variant::STRING, get_domain_setting_name(p_domain, SETTING_KEY_FILE_NAME)), String(p_domain));
	GLOBAL_DEF(get_domain_setting_name(p_domain, SETTING_KEY_OVERRIDE_FORMAT), false);
	// Values of TextValues::Format. CSV only for list domains.
	const String formats = p_csv ? "JSON:0,INI:1,CSV:2,XML:3,TOML:4" : "JSON:0,INI:1,XML:3,TOML:4";
	GLOBAL_DEF(PropertyInfo(Variant::INT, get_domain_setting_name(p_domain, SETTING_KEY_FORMAT), PROPERTY_HINT_ENUM, formats), TEXT_FORMAT_INI);
	// The optional project defaults of the domain (read by _initialize()), with a file picker (#404).
	GLOBAL_DEF(PropertyInfo(Variant::STRING, get_domain_setting_name(p_domain, SETTING_KEY_DEFAULTS), PROPERTY_HINT_FILE, "*.tres,*.res"), String());
}

// A format value of the project settings: a Format value, or a format name written by hand into project.godot ("json", "ini", ...).
static TextValues::Format _parse_format_setting(const Variant &p_value) {
	int format = TextValues::FORMAT_INI;
	if (p_value.get_type() == Variant::STRING || p_value.get_type() == Variant::STRING_NAME) {
		format = TextValues::get_format_for_extension(p_value);
	} else if (p_value.get_type() == Variant::INT) {
		format = p_value;
	}
	// The settings accept the formats of SettingsServer.TextFormat; YAML only by the extension of a path.
	if (format < 0 || format > SettingsServer::TEXT_FORMAT_TOML) {
		return TextValues::FORMAT_INI;
	}
	return TextValues::Format(format);
}

SettingsServer::TextFormat SettingsServer::get_storage_format() {
	return TextFormat(int(_parse_format_setting(_get_project_setting(SETTING_GENERAL_DEFAULT_FORMAT, TEXT_FORMAT_INI))));
}

bool SettingsServer::_is_format_available(TextValues::Format p_format) {
	return p_format == TextValues::FORMAT_CSV || TextValues::has_format(p_format);
}

TextValues::Format SettingsServer::_get_configured_format() const {
	const StringName domain = get_domain();
	if (domain != StringName() && bool(_get_project_setting(get_domain_setting_name(domain, SETTING_KEY_OVERRIDE_FORMAT), false))) {
		return _parse_format_setting(_get_project_setting(get_domain_setting_name(domain, SETTING_KEY_FORMAT), TextValues::FORMAT_INI));
	}
	return TextValues::Format(int(get_storage_format()));
}

bool SettingsServer::is_valid_file_name(const String &p_file_name) {
	const String file_name = p_file_name.strip_edges();
	// is_absolute_path() also covers `res://`, `user://` and drive letters (`:/`, `:\`).
	if (file_name.is_empty() || file_name.is_absolute_path()) {
		return false;
	}
	// An empty part is a trailing or a double separator.
	const Vector<String> parts = file_name.replace_char('\\', '/').split("/");
	for (const String &part : parts) {
		if (part.is_empty() || part == "." || part == "..") {
			return false;
		}
	}
	return true;
}

/////////////////////////////////////////////////////////////////////////////
// Identity.

StringName SettingsServer::get_domain() const {
	StringName ret;
	GDVIRTUAL_CALL(_get_domain, ret);
	return ret;
}

int SettingsServer::get_format_version() const {
	int ret = 1;
	GDVIRTUAL_CALL(_get_format_version, ret);
	return ret;
}

SettingsServer::ApplyPhase SettingsServer::get_apply_phase() const {
	ApplyPhase ret = APPLY_PHASE_SERVERS;
	GDVIRTUAL_CALL(_get_apply_phase, ret);
	// APPLY_PHASE_NONE and out-of-range values start the server in the first or last phase.
	return ApplyPhase(CLAMP(int(ret), int(APPLY_PHASE_PRE_DISPLAY), int(APPLY_PHASE_MAX) - 1));
}

/////////////////////////////////////////////////////////////////////////////
// Overridable defaults.

Ref<Resource> SettingsServer::_create_default_settings() const {
	Ref<Resource> ret;
	GDVIRTUAL_CALL(_create_settings, ret);
	return ret;
}

void SettingsServer::_apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names) {
	GDVIRTUAL_CALL(_apply, p_settings, p_names);
}

void SettingsServer::_read_settings_from_engine(const Ref<Resource> &p_settings) {
	GDVIRTUAL_CALL(_read_from_engine, p_settings);
}

void SettingsServer::_notify_value_applied(const StringName &p_name, const Variant &p_value) {
	GDVIRTUAL_CALL(_value_applied, p_name, p_value);
}

Variant SettingsServer::_validate_setting(const StringName &p_name, const Variant &p_value) const {
	Variant ret;
	if (GDVIRTUAL_CALL(_validate_value, p_name, p_value, ret)) {
		return ret;
	}
	return p_value;
}

String SettingsServer::_get_storage_type_for_text(const String &p_text, TextValues::Format p_format) const {
	const Ref<Resource> storage_defaults = _settings_to_storage_for_format(defaults, p_format);
	return ResourceTreeMapper::get_type_name(storage_defaults.ptr());
}

String SettingsServer::_rename_type_names(const String &p_text, const Dictionary &p_names) {
	if (p_names.is_empty()) {
		return p_text;
	}
	// One pass over the identifiers, so names that swap their meaning (an old name that is the current name of
	// another class) are not renamed twice.
	String result;
	const int length = p_text.length();
	int i = 0;
	while (i < length) {
		const char32_t c = p_text[i];
		if (is_ascii_identifier_char(c)) {
			int end = i;
			while (end < length && is_ascii_identifier_char(p_text[end])) {
				end++;
			}
			const String token = p_text.substr(i, end - i);
			result += p_names.has(token) ? String(p_names[token]) : token;
			i = end;
		} else {
			result += c;
			i++;
		}
	}
	return result;
}

Dictionary SettingsServer::_migrate_settings(int p_from_version, const Dictionary &p_data) {
	Dictionary ret;
	if (GDVIRTUAL_CALL(_migrate, p_from_version, p_data, ret)) {
		return ret;
	}
	return p_data;
}

TextValues::Format SettingsServer::_get_file_format() {
	const TextValues::Format format = _get_configured_format();
	if (format == TextValues::FORMAT_CSV) {
		if (!format_warned) {
			format_warned = true;
			WARN_PRINT(vformat("Settings domain \"%s\" is not a list domain and can't be stored as CSV; INI is used.", get_domain()));
		}
		return TextValues::FORMAT_INI;
	}
	if (!_is_format_available(format)) {
		if (!format_warned) {
			format_warned = true;
			WARN_PRINT(vformat("Settings domain \"%s\": the text format %s is not available (module disabled); INI is used.", get_domain(), TextValues::get_name(format)));
		}
		return TextValues::FORMAT_INI;
	}
	return format;
}

TextValues::Format SettingsServer::_get_format_for_path(const String &p_path) {
	const TextValues::Format format = TextValues::get_format_for_extension(p_path.get_extension());
	if (format != TextValues::FORMAT_MAX && _is_format_available(format)) {
		return format;
	}
	const TextValues::Format fallback = _get_file_format();
	if (format_warned_path != p_path) {
		format_warned_path = p_path;
		if (format == TextValues::FORMAT_MAX) {
			ERR_PRINT(vformat("Settings domain \"%s\": the extension of \"%s\" belongs to no text format (use .json, .ini, .csv, .xml, .toml, .yaml or .yml); the file is read and written as %s, the format of the domain (\"%s\" or \"%s\").", get_domain(), p_path, TextValues::get_name(fallback), SETTING_GENERAL_DEFAULT_FORMAT, get_domain_setting_name(get_domain(), SETTING_KEY_FORMAT)));
		} else {
			ERR_PRINT(vformat("Settings domain \"%s\": the text format %s of \"%s\" is not available (module disabled); the file is read and written as %s, the format of the domain (\"%s\" or \"%s\").", get_domain(), TextValues::get_name(format), p_path, TextValues::get_name(fallback), SETTING_GENERAL_DEFAULT_FORMAT, get_domain_setting_name(get_domain(), SETTING_KEY_FORMAT)));
		}
	}
	return fallback;
}

void SettingsServer::_emit_settings_changed(const PackedStringArray &p_names) {
	if (!p_names.is_empty()) {
		emit_signal(SNAME("settings_changed"), p_names);
	}
}

bool SettingsServer::is_value_supported(const StringName &p_name) const {
	if (!has_setting(p_name)) {
		return false;
	}
	bool ret = true;
	GDVIRTUAL_CALL(_is_value_supported, p_name, ret);
	return ret;
}

/////////////////////////////////////////////////////////////////////////////
// Initialization.

void SettingsServer::_ensure_initialized() const {
	if (!initialized) {
		const_cast<SettingsServer *>(this)->_initialize();
	}
}

void SettingsServer::_initialize() {
	initialized = true;
	defaults = _create_default_settings();
	if (defaults.is_null()) {
		ERR_PRINT(vformat("Settings domain \"%s\" returned no settings resource from _create_settings(); an empty Resource is used.", get_domain()));
		defaults.instantiate();
	} else if (Object::cast_to<Settings>(defaults.ptr()) == nullptr) {
		// Still works (#751): the bound API keeps Ref<Resource> for script domains on Resource.
		WARN_PRINT(vformat("Settings domain \"%s\": its resource is a %s; extend Settings to show it under Settings.", get_domain(), defaults->get_class()));
	}
	// The engine state at this point (project settings, bus layout, ...) becomes the default.
	_read_from_engine_into(defaults);

	// Optional defaults of the project: a resource in `res://` named in `settings/<domain>/defaults`.
	const StringName domain = get_domain();
	if (domain != StringName()) {
		const String key = get_domain_setting_name(domain, SETTING_KEY_DEFAULTS);
		const String path = _get_project_setting(key, String());
		if (!path.is_empty()) {
			const Ref<Resource> project_defaults = ResourceLoader::load(path);
			if (project_defaults.is_valid()) {
				LocalVector<PropertyInfo> infos;
				get_value_infos(defaults.ptr(), infos);
				for (const PropertyInfo &info : infos) {
					bool valid = false;
					const Variant value = project_defaults->get(info.name, &valid);
					if (valid) {
						defaults->set(info.name, copy_value(value));
					}
				}
			} else {
				WARN_PRINT(vformat("Settings domain \"%s\": can't load the defaults \"%s\" (project setting \"%s\").", domain, path, key));
			}
		}
	}

	snap_resource_floats(defaults);
	settings = copy_settings(defaults);
	applied = copy_settings(defaults);
	restart_baseline = copy_settings(defaults);
}

Ref<Resource> SettingsServer::get_pending_settings() const {
	_ensure_initialized();
	return settings;
}

Ref<Resource> SettingsServer::_effective_settings() const {
	if (session_overrides.is_empty()) {
		return settings;
	}
	Ref<Resource> effective = copy_settings(settings);
	for (const KeyValue<StringName, Variant> &kv : session_overrides) {
		effective->set(kv.key, kv.value);
	}
	return effective;
}

bool SettingsServer::_object_has_value(const Ref<Resource> &p_settings, const StringName &p_name) const {
	if (p_settings.is_null()) {
		return false;
	}
	PropertyInfo found;
	if (_get_value_info(p_settings.ptr(), p_name, found) && _is_value(found)) {
		return true;
	}
	// A script may list a name twice, first as a plain variable and then as a stored value.
	LocalVector<PropertyInfo> infos;
	get_value_infos(p_settings.ptr(), infos);
	for (const PropertyInfo &info : infos) {
		if (info.name == p_name) {
			return true;
		}
	}
	return false;
}

/////////////////////////////////////////////////////////////////////////////
// Values.

Ref<Resource> SettingsServer::get_settings() const {
	_ensure_initialized();
	return settings;
}

Ref<Resource> SettingsServer::get_applied_settings() const {
	_ensure_initialized();
	return applied;
}

Ref<Resource> SettingsServer::get_default_settings() const {
	_ensure_initialized();
	return defaults;
}

PackedStringArray SettingsServer::get_setting_names() const {
	_ensure_initialized();
	PackedStringArray names;
	LocalVector<PropertyInfo> infos;
	get_value_infos(settings.ptr(), infos);
	for (const PropertyInfo &info : infos) {
		names.push_back(info.name);
	}
	return names;
}

bool SettingsServer::has_setting(const StringName &p_name) const {
	_ensure_initialized();
	return _object_has_value(settings, p_name);
}

Variant SettingsServer::_validate(const StringName &p_name, const Variant &p_value) const {
	// A value returned by _validate_value() is snapped too.
	return snap_property_value(settings.ptr(), p_name, _validate_setting(p_name, validate_property_value(settings.ptr(), p_name, p_value)));
}

Variant SettingsServer::validate_property_value(const Object *p_object, const StringName &p_name, const Variant &p_value) const {
	ERR_FAIL_NULL_V(p_object, p_value);
	Variant value = p_value;
	PropertyInfo info;
	if (_get_value_info(p_object, p_name, info)) {
		if (info.hint == PROPERTY_HINT_RANGE && (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT)) {
			const Vector<String> parts = info.hint_string.split(",");
			if (parts.size() >= 2 && parts[0].is_valid_float() && parts[1].is_valid_float()) {
				const double min_value = NumberText::to_float(parts[0]);
				const double max_value = NumberText::to_float(parts[1]);
				const bool or_greater = parts.has("or_greater");
				const bool or_less = parts.has("or_less");
				double number = value;
				if (info.type == Variant::FLOAT) {
					// Snapped to the step first, then clamped (like Range): a limit off the step stays reachable.
					double step = FLOAT_STEP;
					double offset = 0.0;
					get_float_step(info, step, offset);
					number = snap_float(number, step, offset);
				}
				if (!or_less && number < min_value) {
					number = min_value;
				}
				if (!or_greater && number > max_value) {
					number = max_value;
				}
				if (info.type == Variant::INT) {
					int64_t whole = number < 0.0 ? INT64_MIN : INT64_MAX; // Beyond 64 bits (or_greater, or_less): clamped (#721).
					NumberText::float_to_int(Math::round(number), whole);
					value = whole;
				} else {
					value = snap_float(number);
				}
			} else if (info.type == Variant::FLOAT) {
				value = snap_float(value);
			}
		} else if (info.type == Variant::FLOAT && (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT)) {
			// A [float] without a range hint: three decimals.
			value = snap_float(value);
		} else if (info.hint == PROPERTY_HINT_ENUM && info.type == Variant::INT && value.get_type() == Variant::INT) {
			const Vector<String> entries = info.hint_string.split(",");
			int64_t next = 0;
			bool known = false;
			for (const String &entry : entries) {
				const int colon = entry.rfind_char(':');
				const int64_t entry_value = colon >= 0 ? NumberText::to_int(entry.substr(colon + 1)) : next;
				next = int64_t(uint64_t(entry_value) + 1); // Wraps instead of overflowing (#721).
				if (entry_value == int64_t(value)) {
					known = true;
					break;
				}
			}
			if (!known && !entries.is_empty()) {
				ERR_PRINT(vformat("Settings domain \"%s\": %d is not a valid value for \"%s\"; the value is kept.", get_domain(), int64_t(value), p_name));
				return p_object->get(p_name);
			}
		} else if (info.hint == PROPERTY_HINT_ENUM && info.type == Variant::STRING && value.get_type() == Variant::STRING) {
			const Vector<String> entries = info.hint_string.split(",");
			if (!entries.is_empty() && !entries.has(String(value))) {
				ERR_PRINT(vformat("Settings domain \"%s\": \"%s\" is not a valid value for \"%s\"; the value is kept.", get_domain(), value, p_name));
				return p_object->get(p_name);
			}
		}
	}
	return value;
}

void SettingsServer::set_value(const StringName &p_name, const Variant &p_value) {
	_ensure_initialized();
	bool has = false;
	const Variant current = settings->get(p_name, &has);
	ERR_FAIL_COND_MSG(!has || !_object_has_value(settings, p_name), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	const Variant value = _validate(p_name, p_value);
	// A runtime change wins over a session override.
	const bool had_override = session_overrides.erase(p_name);
	if (values_equal(current, value)) {
		if (had_override) {
			PackedStringArray names;
			names.push_back(p_name);
			_notify_values_applied(names, _push_values(names));
		}
		return;
	}
	bool valid = false;
	settings->set(p_name, copy_value(value), &valid);
	ERR_FAIL_COND_MSG(!valid, vformat("Settings domain \"%s\": the value for \"%s\" could not be set.", get_domain(), p_name));
	notify_value_changed(p_name);
}

void SettingsServer::notify_value_changed(const StringName &p_name) {
	emit_signal(SNAME("value_changed"), p_name, snap_property_value(settings.ptr(), p_name, settings->get(p_name)));
	PackedStringArray names;
	names.push_back(p_name);
	_emit_settings_changed(names);
	if (apply_mode == APPLY_MODE_IMMEDIATE) {
		apply();
	}
}

Variant SettingsServer::get_value(const StringName &p_name) const {
	_ensure_initialized();
	bool valid = false;
	const Variant value = settings->get(p_name, &valid);
	ERR_FAIL_COND_V_MSG(!valid, Variant(), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	// A 32-bit member reads back as 0.20000000298023224; the value is 0.2.
	return snap_property_value(settings.ptr(), p_name, value);
}

Variant SettingsServer::get_applied_value(const StringName &p_name) const {
	_ensure_initialized();
	bool valid = false;
	const Variant value = applied->get(p_name, &valid);
	ERR_FAIL_COND_V_MSG(!valid, Variant(), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	// A 32-bit member reads back as 0.20000000298023224; the value is 0.2.
	return snap_property_value(applied.ptr(), p_name, value);
}

Variant SettingsServer::get_default_value(const StringName &p_name) const {
	_ensure_initialized();
	bool valid = false;
	const Variant value = defaults->get(p_name, &valid);
	ERR_FAIL_COND_V_MSG(!valid, Variant(), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	// A 32-bit member reads back as 0.20000000298023224; the value is 0.2.
	return snap_property_value(defaults.ptr(), p_name, value);
}

/////////////////////////////////////////////////////////////////////////////
// Bindings.

void SettingsServer::bind_setting_property(const StringName &p_name, Object *p_target, const StringName &p_property, BitField<SettingFlags> p_flags) {
	ERR_FAIL_NULL(p_target);
	Binding binding;
	binding.kind = BINDING_OBJECT;
	binding.target = p_target->get_instance_id();
	binding.property = p_property;
	binding.flags = p_flags;
	bindings[p_name] = binding;
}

void SettingsServer::bind_setting_singleton_property(const StringName &p_name, const StringName &p_singleton, const StringName &p_property, BitField<SettingFlags> p_flags) {
	ERR_FAIL_COND(p_singleton == StringName());
	Binding binding;
	binding.kind = BINDING_SINGLETON;
	binding.singleton = p_singleton;
	binding.property = p_property;
	binding.flags = p_flags;
	bindings[p_name] = binding;
}

void SettingsServer::bind_setting_callbacks(const StringName &p_name, const Callable &p_setter, const Callable &p_getter, BitField<SettingFlags> p_flags) {
	ERR_FAIL_COND(!p_setter.is_valid());
	Binding binding;
	binding.kind = BINDING_CALLBACKS;
	binding.setter = p_setter;
	binding.getter = p_getter;
	binding.flags = p_flags;
	bindings[p_name] = binding;
}

void SettingsServer::unbind_setting(const StringName &p_name) {
	bindings.erase(p_name);
}

bool SettingsServer::is_setting_bound(const StringName &p_name) const {
	const Binding *binding = bindings.getptr(p_name);
	return binding != nullptr && binding->kind != BINDING_NONE;
}

void SettingsServer::set_setting_flags(const StringName &p_name, BitField<SettingFlags> p_flags) {
	Binding *binding = bindings.getptr(p_name);
	if (binding != nullptr) {
		binding->flags = p_flags;
		return;
	}
	Binding new_binding;
	new_binding.flags = p_flags;
	bindings[p_name] = new_binding;
}

BitField<SettingsServer::SettingFlags> SettingsServer::get_setting_flags(const StringName &p_name) const {
	const Binding *binding = bindings.getptr(p_name);
	return binding != nullptr ? binding->flags : BitField<SettingFlags>(SETTING_FLAG_NONE);
}

bool SettingsServer::_has_flag(const PackedStringArray &p_names, SettingFlags p_flag) const {
	for (const String &name : p_names) {
		if (get_setting_flags(name).has_flag(p_flag)) {
			return true;
		}
	}
	return false;
}

Ref<Resource> SettingsServer::_push_values(const PackedStringArray &p_names) {
	const Ref<Resource> effective = _effective_settings();
	PackedStringArray unbound;
	for (const String &name : p_names) {
		const Binding *binding = bindings.getptr(name);
		if (binding != nullptr && binding->flags.has_flag(SETTING_FLAG_NO_ENGINE_TARGET)) {
			continue;
		}
		const Variant value = effective->get(name);
		if (binding == nullptr || binding->kind == BINDING_NONE) {
			unbound.push_back(name);
			continue;
		}
		switch (binding->kind) {
			case BINDING_OBJECT: {
				Object *target = ObjectDB::get_instance(binding->target);
				if (target == nullptr) {
					WARN_PRINT(vformat("Settings domain \"%s\": the target of \"%s\" no longer exists.", get_domain(), name));
				} else {
					target->set(binding->property, value);
				}
			} break;
			case BINDING_SINGLETON: {
				Engine *engine = Engine::get_singleton();
				if (!engine->has_singleton(binding->singleton)) {
					WARN_PRINT(vformat("Settings domain \"%s\": the singleton \"%s\" for \"%s\" does not exist (yet).", get_domain(), binding->singleton, name));
				} else {
					engine->get_singleton_object(binding->singleton)->set(binding->property, value);
				}
			} break;
			case BINDING_CALLBACKS: {
				binding->setter.call(value);
			} break;
			default:
				break;
		}
	}
	if (!unbound.is_empty()) {
		_apply_settings(effective, unbound);
	}
	return effective;
}

void SettingsServer::_notify_values_applied(const PackedStringArray &p_names, const Ref<Resource> &p_effective) {
	for (const String &name : p_names) {
		_notify_value_applied(name, snap_property_value(p_effective.ptr(), name, p_effective->get(name)));
	}
}

void SettingsServer::_read_from_engine_into(const Ref<Resource> &p_settings) {
	for (const KeyValue<StringName, Binding> &kv : bindings) {
		const Binding &binding = kv.value;
		if (binding.flags.has_flag(SETTING_FLAG_NO_ENGINE_TARGET) || !_object_has_value(p_settings, kv.key)) {
			continue;
		}
		bool valid = false;
		Variant value;
		switch (binding.kind) {
			case BINDING_OBJECT: {
				Object *target = ObjectDB::get_instance(binding.target);
				if (target != nullptr) {
					value = target->get(binding.property, &valid);
				}
			} break;
			case BINDING_SINGLETON: {
				Engine *engine = Engine::get_singleton();
				if (engine->has_singleton(binding.singleton)) {
					value = engine->get_singleton_object(binding.singleton)->get(binding.property, &valid);
				}
			} break;
			case BINDING_CALLBACKS: {
				if (binding.getter.is_valid()) {
					value = binding.getter.call();
					valid = true;
				}
			} break;
			default:
				break;
		}
		if (valid) {
			p_settings->set(kv.key, value);
		}
	}
	_read_settings_from_engine(p_settings);
	// Engine values and internal conversions (linear volume to dB, ...) have at most three decimals too.
	snap_resource_floats(p_settings);
}

/////////////////////////////////////////////////////////////////////////////
// State.

void SettingsServer::set_apply_mode(ApplyMode p_mode) {
	apply_mode = p_mode;
}

SettingsServer::ApplyMode SettingsServer::get_apply_mode() const {
	return apply_mode;
}

PackedStringArray SettingsServer::_get_changed_names(const Ref<Resource> &p_a, const Ref<Resource> &p_b) const {
	PackedStringArray names;
	LocalVector<PropertyInfo> infos;
	get_value_infos(p_a.ptr(), infos);
	for (const PropertyInfo &info : infos) {
		if (!values_equal(p_a->get(info.name), p_b->get(info.name))) {
			names.push_back(info.name);
		}
	}
	return names;
}

bool SettingsServer::is_dirty() const {
	return !get_dirty_setting_names().is_empty();
}

PackedStringArray SettingsServer::get_dirty_setting_names() const {
	_ensure_initialized();
	return _get_changed_names(settings, applied);
}

PackedStringArray SettingsServer::get_restart_required_names() const {
	return restart_required_names;
}

void SettingsServer::revert() {
	_ensure_initialized();
	const PackedStringArray names = _get_changed_names(settings, applied);
	settings = copy_settings(applied);
	for (const String &name : names) {
		emit_signal(SNAME("value_changed"), StringName(name), snap_property_value(settings.ptr(), name, settings->get(name)));
	}
	_emit_settings_changed(names);
}

void SettingsServer::reset_value(const StringName &p_name) {
	_ensure_initialized();
	ERR_FAIL_COND_MSG(!_object_has_value(defaults, p_name), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	set_value(p_name, copy_value(defaults->get(p_name)));
}

void SettingsServer::reset_to_defaults() {
	_ensure_initialized();
	const PackedStringArray names = _get_changed_names(settings, defaults);
	settings = copy_settings(defaults);
	for (const String &name : names) {
		session_overrides.erase(name);
		emit_signal(SNAME("value_changed"), StringName(name), snap_property_value(settings.ptr(), name, settings->get(name)));
	}
	_emit_settings_changed(names);
	emit_signal(SNAME("reset"));
	if (apply_mode == APPLY_MODE_IMMEDIATE) {
		apply();
	}
}

/////////////////////////////////////////////////////////////////////////////
// Session overrides.

void SettingsServer::set_session_override(const StringName &p_name, const Variant &p_value) {
	_ensure_initialized();
	ERR_FAIL_COND_MSG(!_object_has_value(settings, p_name), vformat("Settings domain \"%s\" has no value \"%s\".", get_domain(), p_name));
	session_overrides[p_name] = _validate(p_name, p_value);
	PackedStringArray names;
	names.push_back(p_name);
	_notify_values_applied(names, _push_values(names));
}

void SettingsServer::clear_session_override(const StringName &p_name) {
	if (!session_overrides.erase(p_name)) {
		return;
	}
	// Back to the applied (stored) value.
	PackedStringArray names;
	names.push_back(p_name);
	const Ref<Resource> pending = settings;
	settings = applied;
	const Ref<Resource> effective = _push_values(names);
	settings = pending;
	_notify_values_applied(names, effective);
}

bool SettingsServer::has_session_override(const StringName &p_name) const {
	return session_overrides.has(p_name);
}

/////////////////////////////////////////////////////////////////////////////
// Engine.

void SettingsServer::_update_restart_required_names(const PackedStringArray &p_names) {
	if (in_startup) {
		return;
	}
	bool changed = false;
	for (const String &name : p_names) {
		if (!get_setting_flags(name).has_flag(SETTING_FLAG_RESTART_REQUIRED)) {
			continue;
		}
		// A value set back to the one the engine started with needs no restart any more.
		const bool needs_restart = restart_baseline.is_null() || !values_equal(applied->get(name), restart_baseline->get(name));
		const int64_t index = restart_required_names.find(name);
		if (needs_restart && index < 0) {
			restart_required_names.push_back(name);
			changed = true;
		} else if (!needs_restart && index >= 0) {
			restart_required_names.remove_at(index);
			changed = true;
		}
	}
	if (changed) {
		emit_signal(SNAME("restart_required"), restart_required_names);
	}
}

Error SettingsServer::apply() {
	_ensure_initialized();
	const PackedStringArray names = _get_changed_names(settings, applied);
	if (names.is_empty()) {
		return OK;
	}
	if (!in_startup && confirmation_active) {
		// The player changed more while the confirmation dialog is open: the pending values are kept first, so a
		// later cancel only reverts what this call applies.
		confirm_changes();
	}
	if (!in_startup && !confirmation_active && _has_flag(names, SETTING_FLAG_CONFIRM)) {
		return apply_with_confirmation();
	}
	const Ref<Resource> effective = _push_values(names);
	applied = copy_settings(settings);
	_update_restart_required_names(names);
	_notify_values_applied(names, effective);
	emit_signal(SNAME("applied"), names);
	if (!in_startup && !confirmation_active) {
		unsaved = true;
		_queue_autosave();
	}
	return OK;
}

Error SettingsServer::apply_with_confirmation(double p_timeout_sec) {
	_ensure_initialized();
	if (in_startup) {
		// The stored state needs no confirmation.
		return apply();
	}
	const PackedStringArray names = _get_changed_names(settings, applied);
	if (names.is_empty()) {
		return OK;
	}
	if (confirmation_active) {
		// Like apply(): the pending confirmation is kept, then this one starts with its own backup and timeout.
		confirm_changes();
	}
	double timeout = p_timeout_sec;
	if (timeout < 0.0) {
		timeout = _get_project_setting(SETTING_CONFIRMATION_TIMEOUT, 15.0);
	}
	confirmation_backup = copy_settings(applied);
	confirmation_active = true;
	confirmation_deadline_msec = OS::get_singleton()->get_ticks_msec() + uint64_t(MAX(timeout, 0.0) * 1000.0);
	const Ref<Resource> effective = _push_values(names);
	applied = copy_settings(settings);
	_update_restart_required_names(names);
	_notify_values_applied(names, effective);
	emit_signal(SNAME("applied"), names);
	_set_confirmation_processing(true);
	emit_signal(SNAME("confirmation_requested"), timeout);
	return OK;
}

void SettingsServer::confirm_changes() {
	if (!confirmation_active) {
		return;
	}
	confirmation_active = false;
	confirmation_backup.unref();
	_set_confirmation_processing(false);
	unsaved = true;
	_queue_autosave();
	emit_signal(SNAME("confirmation_finished"), true);
}

void SettingsServer::cancel_confirmation() {
	if (!confirmation_active) {
		return;
	}
	_set_confirmation_processing(false);
	const Ref<Resource> backup = confirmation_backup;
	confirmation_backup.unref();
	const PackedStringArray names = _get_changed_names(backup, applied);
	settings = copy_settings(backup);
	const Ref<Resource> effective = _push_values(names);
	applied = copy_settings(settings);
	confirmation_active = false;
	_update_restart_required_names(names);
	_notify_values_applied(names, effective);
	for (const String &name : names) {
		emit_signal(SNAME("value_changed"), StringName(name), snap_property_value(settings.ptr(), name, settings->get(name)));
	}
	_emit_settings_changed(names);
	if (!names.is_empty()) {
		emit_signal(SNAME("applied"), names);
	}
	emit_signal(SNAME("confirmation_finished"), false);
}

bool SettingsServer::is_confirmation_pending() const {
	return confirmation_active;
}

double SettingsServer::get_confirmation_time_left() const {
	if (!confirmation_active) {
		return 0.0;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	return now >= confirmation_deadline_msec ? 0.0 : double(confirmation_deadline_msec - now) / 1000.0;
}

void SettingsServer::_set_confirmation_processing(bool p_enabled) {
	MainLoop *main_loop = OS::get_singleton()->get_main_loop();
	// The SceneTree emits `process_frame`; without it the game calls confirm_changes() or cancel_confirmation() itself.
	if (main_loop == nullptr || !main_loop->has_signal(SNAME("process_frame"))) {
		return;
	}
	const Callable callable = callable_mp(this, &SettingsServer::_on_process_frame);
	const bool connected = main_loop->is_connected(SNAME("process_frame"), callable);
	if (p_enabled && !connected) {
		main_loop->connect(SNAME("process_frame"), callable);
	} else if (!p_enabled && connected) {
		main_loop->disconnect(SNAME("process_frame"), callable);
	}
}

void SettingsServer::_on_process_frame() {
	if (confirmation_active && OS::get_singleton()->get_ticks_msec() >= confirmation_deadline_msec) {
		cancel_confirmation();
	}
}

void SettingsServer::read_from_engine() {
	_ensure_initialized();
	const Ref<Resource> previous = copy_settings(settings);
	_read_from_engine_into(settings);
	applied = copy_settings(settings);
	_emit_settings_changed(_get_changed_names(previous, settings));
	emit_signal(SNAME("read_from_engine_finished"));
}

/////////////////////////////////////////////////////////////////////////////
// Storage.

void SettingsServer::set_file_path(const String &p_path) {
	file_path = p_path;
}

String SettingsServer::get_file_path() const {
	if (!file_path.is_empty()) {
		return file_path;
	}
	const StringName domain = get_domain();
	ERR_FAIL_COND_V_MSG(domain == StringName(), String(), "A settings server needs a domain name: implement _get_domain().");
	const String extension = TextValues::get_extension(const_cast<SettingsServer *>(this)->_get_file_format());
	return get_storage_folder().path_join(_get_file_name() + "." + extension);
}

String SettingsServer::_get_file_name() const {
	const StringName domain = get_domain();
	const String key = get_domain_setting_name(domain, SETTING_KEY_FILE_NAME);
	const String file_name = String(_get_project_setting(key, String(domain))).strip_edges();
	if (file_name.is_empty()) {
		return String(domain);
	}
	if (!is_valid_file_name(file_name)) {
		if (file_name_warned != file_name) {
			file_name_warned = file_name;
			ERR_PRINT(vformat("Settings domain \"%s\": \"%s\" in \"%s\" is not a relative file name (no absolute path, no \"..\", no empty folder name); \"%s\" is used.", domain, file_name, key, domain));
		}
		return String(domain);
	}
	return file_name.replace_char('\\', '/');
}

bool SettingsServer::has_unsaved_changes() const {
	return unsaved;
}

Error SettingsServer::load() {
	_ensure_initialized();
	const String path = get_file_path();
	if (path.is_empty()) {
		ERR_PRINT(vformat("Settings domain \"%s\": no file path to load from.", get_domain()));
		emit_signal(SNAME("load_failed"), int(ERR_FILE_BAD_PATH), path);
		return ERR_FILE_BAD_PATH;
	}
	const StringName domain = get_domain();
	// The pending values before the load: settings_changed() names the values the load changed.
	const Ref<Resource> previous = settings;

	// The file that is read: the settings file, or once the file of the old domain name (#243).
	String read_path = path;
	bool legacy = false;
	legacy_file_loaded = false;
	if (!FileAccess::exists(path)) {
		const String legacy_name = _get_legacy_file_name();
		const String legacy_path = legacy_name.is_empty() ? String() : path.get_base_dir().path_join(legacy_name + "." + path.get_extension());
		if (!legacy_path.is_empty() && legacy_path != path && FileAccess::exists(legacy_path)) {
			print_verbose(vformat("Settings domain \"%s\": no file at \"%s\" yet; the file of the old domain name \"%s\" is read.", domain, path, legacy_path));
			read_path = legacy_path;
			legacy = true;
		} else {
			// The normal first start: the defaults stay. Not a failure.
			print_verbose(vformat("Settings domain \"%s\": no file at \"%s\" yet; the defaults are used.", domain, path));
			settings = copy_settings(defaults);
			_emit_settings_changed(_get_changed_names(previous, settings));
			emit_signal(SNAME("loaded"));
			return ERR_FILE_NOT_FOUND;
		}
	}

	Error err = OK;
	String text = FileAccess::get_file_as_string(read_path, &err);
	String error;
	Ref<Resource> loaded;
	PackedStringArray present;
	// The extension decides; an unknown extension is read in the format of the domain.
	const TextValues::Format format = _get_format_for_path(read_path);
	if (err == OK && format != TextValues::FORMAT_CSV) {
		text = _rename_type_names(text, _get_legacy_type_names(text));
	}
	const String type_name = _get_storage_type_for_text(text, format);

	if (err != OK) {
		error = vformat("can't read the file (%s)", error_names[err]);
	} else if (format == TextValues::FORMAT_CSV) {
		err = ResourceTreeMapper::parse_csv(text, type_name, ResourceTreeMapper::get_default_options(), loaded, error);
		if (err == OK) {
			// CSV holds only the list; the other values keep their defaults.
			LocalVector<PropertyInfo> infos;
			get_value_infos(loaded.ptr(), infos);
			for (const PropertyInfo &info : infos) {
				if (info.type == Variant::ARRAY) {
					present.push_back(info.name);
				}
			}
		}
	} else {
		Dictionary tree;
		if (format == TextValues::FORMAT_JSON) {
			Ref<JSON> json;
			json.instantiate();
			err = json->parse(text);
			if (err != OK) {
				// Godot counts the lines of a JSON error from 0, the other formats from 1.
				error = vformat("JSON parse error on line %d: %s", json->get_error_line() + 1, json->get_error_message());
			} else if (json->get_data().get_type() != Variant::DICTIONARY) {
				err = ERR_INVALID_DATA;
				error = "the JSON must contain an object";
			} else {
				tree = json->get_data();
			}
		} else if (format == TextValues::FORMAT_INI || format == TextValues::FORMAT_MAX) {
			err = ResourceTreeMapper::parse_ini_tree(text, tree, error);
		} else {
			// XML, TOML, YAML: the format gives the tree of the file. A value the file does not hold keeps its default.
			if (format == TextValues::FORMAT_XML) {
				Variant values;
				err = ResourceTreeMapper::read_xml_tree(text, values, error);
				tree = values;
			} else {
				Variant values;
				err = TextValues::read(format, text, values, error);
				if (err == OK && values.get_type() != Variant::DICTIONARY) {
					err = ERR_INVALID_DATA;
					error = "the file must hold one mapping of keys";
				} else {
					tree = values;
				}
			}
		}
		if (err == OK) {
			const String version_key = String("metadata/") + META_SETTINGS_VERSION;
			const int current_version = get_format_version();
			int version = current_version;
			if (tree.has(version_key)) {
				version = int(tree[version_key]);
				tree.erase(version_key);
			}
			if (legacy) {
				// The old file names the class of the settings before the rename: read it as the current class.
				tree.erase("$type");
			}
			String decode_type = type_name;
			if (version < current_version) {
				const String old_type = tree.get("$type", String());
				tree = _migrate_settings(version, tree);
				// A migration may convert the stored type (version 2 rows into version 3 records): the converted
				// tree is read as the type the migration wrote, not as the type found in the old text.
				const String new_type = tree.get("$type", String());
				if (!new_type.is_empty() && new_type != old_type) {
					decode_type = new_type;
				}
			} else if (version > current_version) {
				WARN_PRINT(vformat("Settings domain \"%s\": \"%s\" was written with version %d; this game reads version %d.", domain, read_path, version, current_version));
			}
			for (const KeyValue<Variant, Variant> &kv : tree) {
				const String key = kv.key;
				if (!key.begins_with("$") && !key.begins_with("metadata/")) {
					present.push_back(key);
				}
			}
			err = ResourceTreeMapper::decode_resource(tree, decode_type, loaded, error);
		}
	}
	if (err == OK && loaded.is_valid()) {
		// The storage form has the value names of the settings resource.
		loaded = _settings_from_storage(loaded);
		if (loaded.is_null()) {
			err = ERR_INVALID_DATA;
			error = "the stored values can't be converted to the settings";
		}
	}

	if (err != OK || loaded.is_null()) {
		// The file is kept as it is until the next save().
		WARN_PRINT(vformat("Settings domain \"%s\": can't load \"%s\" (%s); the defaults are used and the file is not overwritten until the next save.", domain, read_path, error));
		const Error result_error = err != OK ? err : ERR_FILE_CORRUPT;
		settings = copy_settings(defaults);
		emit_signal(SNAME("load_failed"), int(result_error), read_path);
		_emit_settings_changed(_get_changed_names(previous, settings));
		emit_signal(SNAME("loaded"));
		return result_error;
	}

	Ref<Resource> result = copy_settings(defaults);
	for (const String &name : present) {
		if (_object_has_value(result, name)) {
			result->set(name, copy_value(loaded->get(name)));
		}
	}
	settings = result;
	// Clamp hand-edited values.
	for (const String &name : present) {
		if (_object_has_value(settings, name)) {
			settings->set(name, _validate(name, settings->get(name)));
		}
	}
	_validate_loaded_settings(settings);
	legacy_file_loaded = legacy;
	_emit_settings_changed(_get_changed_names(previous, settings));
	emit_signal(SNAME("loaded"));
	return OK;
}

Error SettingsServer::save() {
	_ensure_initialized();
	save_queued = false;
	const String path = get_file_path();
	if (path.is_empty()) {
		ERR_PRINT(vformat("Settings domain \"%s\": no file path to save to.", get_domain()));
		emit_signal(SNAME("save_failed"), int(ERR_FILE_BAD_PATH), path);
		return ERR_FILE_BAD_PATH;
	}
	const StringName domain = get_domain();
	// While a confirmation is pending, the confirmed state is saved.
	const Ref<Resource> data = confirmation_active ? confirmation_backup : applied;

	ResourceTreeMapper::Options options = ResourceTreeMapper::get_default_options();
	const TextValues::Format format = _get_format_for_path(path);
	String text;
	String error;
	Error err = OK;
	// The storage form has the value names of the settings resource (see _settings_to_storage()).
	const Ref<Resource> storage = _settings_to_storage_for_format(data, format);
	if (storage.is_null()) {
		err = ERR_INVALID_DATA;
		error = "the settings can't be converted to their storage form";
	} else if (format == TextValues::FORMAT_CSV) {
		err = ResourceTreeMapper::write_csv(storage, options, text, error);
	} else {
		Ref<Resource> copy = storage == data ? data->duplicate(false) : storage;
		copy->set_meta(META_SETTINGS_VERSION, get_format_version());
		const bool tree_format = format == TextValues::FORMAT_JSON || format == TextValues::FORMAT_INI || format == TextValues::FORMAT_MAX;
		// Only JSON and INI are read back as a tree with the missing values taken from the defaults.
		if (tree_format && bool(_get_project_setting(SETTING_ONLY_CHANGED, true))) {
			// The serializer compares a value with its default by `==`, which compares the resources of a list by
			// identity. A value equal to its default by its stored properties (values_equal()) is put into the
			// compared defaults as the very same value, so it is skipped like an unchanged single value.
			const Ref<Resource> storage_defaults = _settings_to_storage_for_format(defaults, format);
			Ref<Resource> compared_defaults = storage_defaults.is_valid() ? storage_defaults->duplicate(false) : Ref<Resource>();
			LocalVector<PropertyInfo> infos;
			get_value_infos(data.ptr(), infos);
			for (const PropertyInfo &info : infos) {
				if (compared_defaults.is_valid() && values_equal(data->get(info.name), defaults->get(info.name))) {
					compared_defaults->set(info.name, storage->get(info.name));
				}
			}
			options.defaults = compared_defaults;
		}
		if (format == TextValues::FORMAT_JSON) {
			err = ResourceTreeMapper::write_json(copy, options, text, error);
		} else if (tree_format) {
			// Plain INI: players and other tools can edit it.
			options.ini_plain_values = true;
			err = ResourceTreeMapper::write_ini(copy, options, text, error);
		} else {
			Dictionary tree;
			err = ResourceTreeMapper::encode_resource(copy, options, true, tree, error);
			if (err == OK && format == TextValues::FORMAT_XML) {
				err = ResourceTreeMapper::write_xml_tree(tree, options.indent, text, error);
			} else if (err == OK) {
				err = TextValues::write(format, tree, options.indent, text, error);
			}
		}
	}
	String message;
	if (err != OK) {
		message = vformat("can't write \"%s\": %s", path, error);
	} else {
		const String folder = path.get_base_dir();
		if (!folder.is_empty() && !DirAccess::dir_exists_absolute(folder)) {
			err = DirAccess::make_dir_recursive_absolute(folder);
			if (err != OK) {
				message = vformat("can't create the folder \"%s\"", folder);
			}
		}
	}
	if (err == OK) {
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
		if (file.is_null()) {
			if (err == OK) {
				err = ERR_FILE_CANT_OPEN;
			}
			message = vformat("can't open \"%s\" for writing", path);
		} else if (!file->store_string(text)) {
			err = ERR_FILE_CANT_WRITE;
			message = vformat("can't write \"%s\"", path);
		}
	}
	if (err != OK) {
		ERR_PRINT(vformat("Settings domain \"%s\": %s.", domain, message));
		emit_signal(SNAME("save_failed"), int(err), path);
		return err;
	}
	unsaved = false;
	emit_signal(SNAME("saved"));
	return OK;
}

void SettingsServer::_queue_autosave() {
	if (save_queued || !bool(_get_project_setting(SETTING_AUTOSAVE, true))) {
		return;
	}
	save_queued = true;
	// Once per frame at most, and before the Web export syncs `user://` to IndexedDB.
	callable_mp(this, &SettingsServer::flush_autosave).call_deferred();
}

void SettingsServer::flush_autosave() {
	if (save_queued) {
		save();
	}
}

/////////////////////////////////////////////////////////////////////////////
// Startup.

void SettingsServer::startup() {
	if (started) {
		return;
	}
	started = true;
	in_startup = true;
	// Captures the defaults now: the engine state after the project settings, before the player's file.
	_initialize();
	load();
	apply();
	// The engine runs with these values now: nothing waits for a restart.
	restart_baseline = copy_settings(applied);
	restart_required_names.clear();
	if (legacy_file_loaded) {
		// The values came from the file of the old domain name: written once under the new name (the old file stays).
		legacy_file_loaded = false;
		save();
	}
	in_startup = false;
}

bool SettingsServer::is_started() const {
	return started;
}

/////////////////////////////////////////////////////////////////////////////
// Bindings.

Viewport *SettingsServer::_get_root() {
	SceneTree *tree = SceneTree::get_singleton();
	return tree != nullptr ? tree->get_root().ptr() : nullptr;
}

LocalVector<Viewport *> SettingsServer::_get_target_viewports(ViewportTargets &r_targets) {
	LocalVector<Viewport *> targets;
	if (Viewport *root = _get_root()) {
		targets.push_back(root);
	}
	for (uint32_t i = 0; i < r_targets.extra.size();) {
		Viewport *viewport = ObjectDB::get_instance<Viewport>(r_targets.extra[i]);
		if (viewport == nullptr) {
			r_targets.extra.remove_at_unordered(i); // Freed without remove_viewport().
			continue;
		}
		if (!targets.has(viewport)) {
			targets.push_back(viewport);
		}
		i++;
	}
	if (r_targets.mode == VIEWPORT_TARGET_ALL_VIEWPORTS) {
		ViewportServer *viewport_server = ViewportServer::get_singleton();
		const TypedArray<Viewport> viewports = viewport_server != nullptr ? viewport_server->get_viewports() : TypedArray<Viewport>();
		for (int i = 0; i < viewports.size(); i++) {
			Viewport *viewport = Object::cast_to<Viewport>(viewports[i]);
			if (viewport != nullptr && !targets.has(viewport)) {
				targets.push_back(viewport);
			}
		}
	} else if (r_targets.mode == VIEWPORT_TARGET_GROUP && SceneTree::get_singleton() != nullptr) {
		for (Node *node : SceneTree::get_singleton()->get_nodes_in_group(r_targets.group)) {
			Viewport *viewport = Object::cast_to<Viewport>(node);
			if (viewport != nullptr && !targets.has(viewport)) {
				targets.push_back(viewport);
			}
		}
	}
	return targets;
}

void SettingsServer::_add_viewport(ViewportTargets &r_targets, Viewport *p_viewport) {
	ERR_FAIL_NULL(p_viewport);
	if (!_has_viewport(r_targets, p_viewport)) {
		r_targets.extra.push_back(p_viewport->get_instance_id());
		_apply_all_to_viewport(p_viewport);
	}
}

void SettingsServer::_remove_viewport(ViewportTargets &r_targets, Viewport *p_viewport) {
	ERR_FAIL_NULL(p_viewport);
	r_targets.extra.erase(p_viewport->get_instance_id());
}

bool SettingsServer::_has_viewport(const ViewportTargets &p_targets, const Viewport *p_viewport) {
	return p_viewport != nullptr && p_targets.extra.has(p_viewport->get_instance_id());
}

void SettingsServer::_set_viewport_target(ViewportTargets &r_targets, ViewportTargetMode p_mode) {
	ERR_FAIL_INDEX(int(p_mode), int(VIEWPORT_TARGET_ALL_VIEWPORTS) + 1);
	r_targets.mode = p_mode;
	// The viewports that are targets now get the current values; the root has them already.
	const Viewport *root = _get_root();
	for (Viewport *viewport : _get_target_viewports(r_targets)) {
		if (viewport != root) {
			_apply_all_to_viewport(viewport);
		}
	}
	_connect_viewport_added();
}

void SettingsServer::_apply_to_added_viewport(const ViewportTargets &p_targets, Viewport *p_viewport) {
	const bool targeted = p_targets.mode == VIEWPORT_TARGET_ALL_VIEWPORTS || (p_targets.mode == VIEWPORT_TARGET_GROUP && p_viewport->is_in_group(p_targets.group));
	if (targeted && p_viewport != _get_root() && !_has_viewport(p_targets, p_viewport)) {
		_apply_all_to_viewport(p_viewport);
	}
}

void SettingsServer::_connect_viewport_added() {
	ViewportServer *viewport_server = ViewportServer::get_singleton();
	if (viewport_server == nullptr) {
		return;
	}
	// The count makes the registry follow the current SceneTree now: at startup before the autoloads and the main
	// scene enter it, so their viewports are heard, and a game that listens to `node_added` has the last word.
	viewport_server->get_viewport_count();
	const Callable callback = callable_mp(this, &SettingsServer::_on_viewport_added);
	if (!viewport_server->is_connected(SNAME("viewport_added"), callback)) {
		viewport_server->connect(SNAME("viewport_added"), callback);
	}
}

void SettingsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_domain"), &SettingsServer::get_domain);
	ClassDB::bind_method(D_METHOD("get_format_version"), &SettingsServer::get_format_version);
	ClassDB::bind_method(D_METHOD("get_apply_phase"), &SettingsServer::get_apply_phase);

	ClassDB::bind_method(D_METHOD("get_settings"), &SettingsServer::get_settings);
	ClassDB::bind_method(D_METHOD("get_applied_settings"), &SettingsServer::get_applied_settings);
	ClassDB::bind_method(D_METHOD("get_default_settings"), &SettingsServer::get_default_settings);
	ClassDB::bind_method(D_METHOD("get_setting_names"), &SettingsServer::get_setting_names);
	ClassDB::bind_method(D_METHOD("has_setting", "name"), &SettingsServer::has_setting);
	ClassDB::bind_method(D_METHOD("set_value", "name", "value"), &SettingsServer::set_value);
	ClassDB::bind_static_method("SettingsServer", D_METHOD("snap_float", "value", "step", "offset"), &SettingsServer::snap_float, DEFVAL(FLOAT_STEP), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("get_value", "name"), &SettingsServer::get_value);
	ClassDB::bind_method(D_METHOD("get_applied_value", "name"), &SettingsServer::get_applied_value);
	ClassDB::bind_method(D_METHOD("get_default_value", "name"), &SettingsServer::get_default_value);
	ClassDB::bind_method(D_METHOD("is_value_supported", "name"), &SettingsServer::is_value_supported);

	ClassDB::bind_method(D_METHOD("bind_setting_property", "name", "target", "property", "flags"), &SettingsServer::bind_setting_property, DEFVAL(SETTING_FLAG_NONE));
	ClassDB::bind_method(D_METHOD("bind_setting_singleton_property", "name", "singleton", "property", "flags"), &SettingsServer::bind_setting_singleton_property, DEFVAL(SETTING_FLAG_NONE));
	ClassDB::bind_method(D_METHOD("bind_setting_callbacks", "name", "setter", "getter", "flags"), &SettingsServer::bind_setting_callbacks, DEFVAL(SETTING_FLAG_NONE));
	ClassDB::bind_method(D_METHOD("unbind_setting", "name"), &SettingsServer::unbind_setting);
	ClassDB::bind_method(D_METHOD("is_setting_bound", "name"), &SettingsServer::is_setting_bound);
	ClassDB::bind_method(D_METHOD("set_setting_flags", "name", "flags"), &SettingsServer::set_setting_flags);
	ClassDB::bind_method(D_METHOD("get_setting_flags", "name"), &SettingsServer::get_setting_flags);

	ClassDB::bind_method(D_METHOD("set_apply_mode", "mode"), &SettingsServer::set_apply_mode);
	ClassDB::bind_method(D_METHOD("get_apply_mode"), &SettingsServer::get_apply_mode);
	ClassDB::bind_method(D_METHOD("is_dirty"), &SettingsServer::is_dirty);
	ClassDB::bind_method(D_METHOD("get_dirty_setting_names"), &SettingsServer::get_dirty_setting_names);
	ClassDB::bind_method(D_METHOD("get_restart_required_names"), &SettingsServer::get_restart_required_names);
	ClassDB::bind_method(D_METHOD("revert"), &SettingsServer::revert);
	ClassDB::bind_method(D_METHOD("reset_value", "name"), &SettingsServer::reset_value);
	ClassDB::bind_method(D_METHOD("reset_to_defaults"), &SettingsServer::reset_to_defaults);

	ClassDB::bind_method(D_METHOD("set_session_override", "name", "value"), &SettingsServer::set_session_override);
	ClassDB::bind_method(D_METHOD("clear_session_override", "name"), &SettingsServer::clear_session_override);
	ClassDB::bind_method(D_METHOD("has_session_override", "name"), &SettingsServer::has_session_override);

	ClassDB::bind_method(D_METHOD("apply"), &SettingsServer::apply);
	ClassDB::bind_method(D_METHOD("apply_with_confirmation", "timeout_sec"), &SettingsServer::apply_with_confirmation, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("confirm_changes"), &SettingsServer::confirm_changes);
	ClassDB::bind_method(D_METHOD("cancel_confirmation"), &SettingsServer::cancel_confirmation);
	ClassDB::bind_method(D_METHOD("is_confirmation_pending"), &SettingsServer::is_confirmation_pending);
	ClassDB::bind_method(D_METHOD("get_confirmation_time_left"), &SettingsServer::get_confirmation_time_left);
	ClassDB::bind_method(D_METHOD("read_from_engine"), &SettingsServer::read_from_engine);

	ClassDB::bind_method(D_METHOD("load"), &SettingsServer::load);
	ClassDB::bind_method(D_METHOD("save"), &SettingsServer::save);
	ClassDB::bind_method(D_METHOD("set_file_path", "path"), &SettingsServer::set_file_path);
	ClassDB::bind_method(D_METHOD("get_file_path"), &SettingsServer::get_file_path);
	ClassDB::bind_method(D_METHOD("has_unsaved_changes"), &SettingsServer::has_unsaved_changes);
	ClassDB::bind_method(D_METHOD("is_started"), &SettingsServer::is_started);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "apply_mode", PROPERTY_HINT_ENUM, "Immediate,Manual"), "set_apply_mode", "get_apply_mode");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "file_path", PROPERTY_HINT_NONE, ""), "set_file_path", "get_file_path");

	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::STRING_NAME, "name"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("settings_changed", PropertyInfo(Variant::PACKED_STRING_ARRAY, "names")));
	ADD_SIGNAL(MethodInfo("applied", PropertyInfo(Variant::PACKED_STRING_ARRAY, "names")));
	ADD_SIGNAL(MethodInfo("read_from_engine_finished"));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("saved"));
	ADD_SIGNAL(MethodInfo("load_failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error"), PropertyInfo(Variant::STRING, "path")));
	ADD_SIGNAL(MethodInfo("save_failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error"), PropertyInfo(Variant::STRING, "path")));
	ADD_SIGNAL(MethodInfo("reset"));
	ADD_SIGNAL(MethodInfo("confirmation_requested", PropertyInfo(Variant::FLOAT, "timeout_sec")));
	ADD_SIGNAL(MethodInfo("confirmation_finished", PropertyInfo(Variant::BOOL, "kept")));
	ADD_SIGNAL(MethodInfo("restart_required", PropertyInfo(Variant::PACKED_STRING_ARRAY, "names")));

	BIND_ENUM_CONSTANT(TEXT_FORMAT_JSON);
	BIND_ENUM_CONSTANT(TEXT_FORMAT_INI);
	BIND_ENUM_CONSTANT(TEXT_FORMAT_CSV);
	BIND_ENUM_CONSTANT(TEXT_FORMAT_XML);
	BIND_ENUM_CONSTANT(TEXT_FORMAT_TOML);

	BIND_ENUM_CONSTANT(APPLY_MODE_IMMEDIATE);
	BIND_ENUM_CONSTANT(APPLY_MODE_MANUAL);

	BIND_ENUM_CONSTANT(APPLY_PHASE_NONE);
	BIND_ENUM_CONSTANT(APPLY_PHASE_PRE_DISPLAY);
	BIND_ENUM_CONSTANT(APPLY_PHASE_SERVERS);
	BIND_ENUM_CONSTANT(APPLY_PHASE_SCENE);
	BIND_ENUM_CONSTANT(APPLY_PHASE_MAX);

	BIND_ENUM_CONSTANT(VIEWPORT_TARGET_ROOT_ONLY);
	BIND_ENUM_CONSTANT(VIEWPORT_TARGET_GROUP);
	BIND_ENUM_CONSTANT(VIEWPORT_TARGET_ALL_VIEWPORTS);

	BIND_BITFIELD_FLAG(SETTING_FLAG_NONE);
	BIND_BITFIELD_FLAG(SETTING_FLAG_RESTART_REQUIRED);
	BIND_BITFIELD_FLAG(SETTING_FLAG_CONFIRM);
	BIND_BITFIELD_FLAG(SETTING_FLAG_NO_ENGINE_TARGET);

	GDVIRTUAL_BIND(_get_domain);
	GDVIRTUAL_BIND(_get_format_version);
	GDVIRTUAL_BIND(_get_apply_phase);
	GDVIRTUAL_BIND(_create_settings);
	GDVIRTUAL_BIND(_apply, "settings", "names");
	GDVIRTUAL_BIND(_read_from_engine, "settings");
	GDVIRTUAL_BIND(_validate_value, "name", "value");
	GDVIRTUAL_BIND(_migrate, "from_version", "data");
	GDVIRTUAL_BIND(_is_value_supported, "name");
	GDVIRTUAL_BIND(_value_applied, "name", "value");
}

SettingsServer::SettingsServer() {
}

SettingsServer::~SettingsServer() {
	SettingsServerManager *manager = SettingsServerManager::get_singleton();
	if (manager != nullptr) {
		manager->remove_server(this);
	}
}
