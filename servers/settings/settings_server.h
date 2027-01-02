/**************************************************************************/
/*  settings_server.h                                                     */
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

#include "core/io/resource.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/text_values.h"
#include "core/object/gdvirtual.gen.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

// SettingsServer::ApplyPhase is declared outside the class (like AudioServerEnums) so that the virtual
// _get_apply_phase() can return it: GDVIRTUAL needs the type info of its return type before the class ends.
namespace SettingsServerEnums {

// When SettingsServerManager applies the stored settings at startup (main/main.cpp).
enum ApplyPhase {
	APPLY_PHASE_NONE = -1, // No phase: SettingsServerManager has not started yet.
	APPLY_PHASE_PRE_DISPLAY, // After the servers are registered, before the DisplayServer exists.
	APPLY_PHASE_SERVERS, // After all servers and script languages are initialized.
	APPLY_PHASE_SCENE, // After the SceneTree and the root window exist, before the main scene is loaded.
	APPLY_PHASE_MAX,
};

} // namespace SettingsServerEnums

VARIANT_ENUM_CAST_EXT(SettingsServerEnums::ApplyPhase, SettingsServer::ApplyPhase);

class Viewport;

// Base of all settings servers (one engine singleton per domain: audio, language, video, ...).
// Keeps three copies of the domain's settings resource: the defaults, the applied state and the
// pending (edited) state. Loads and saves the player's file in `user://settings/`, pushes changed
// values to the engine and reads them back. Domains derive from it in C++, GDScript, C# or GDExtension
// and register with SettingsServerManager, which applies them at startup.
// Main-thread API: call it from the main thread only; signals are emitted on the main thread.
class SettingsServer : public Object {
	GDCLASS(SettingsServer, Object);

public:
	// The text formats of project.godot (`settings/general/default_format`, `settings/<domain>/format`). The numbers are the ones of the
	// removed `Format` enum of the old text serializer. A file path with the extension .yaml or .yml is read and written as YAML as well.
	enum TextFormat {
		TEXT_FORMAT_JSON = 0,
		TEXT_FORMAT_INI = 1,
		TEXT_FORMAT_CSV = 2,
		TEXT_FORMAT_XML = 3,
		TEXT_FORMAT_TOML = 4,
	};

	enum ApplyMode {
		APPLY_MODE_IMMEDIATE,
		APPLY_MODE_MANUAL,
	};

	using ApplyPhase = SettingsServerEnums::ApplyPhase;
	static constexpr ApplyPhase APPLY_PHASE_NONE = SettingsServerEnums::APPLY_PHASE_NONE;
	static constexpr ApplyPhase APPLY_PHASE_PRE_DISPLAY = SettingsServerEnums::APPLY_PHASE_PRE_DISPLAY;
	static constexpr ApplyPhase APPLY_PHASE_SERVERS = SettingsServerEnums::APPLY_PHASE_SERVERS;
	static constexpr ApplyPhase APPLY_PHASE_SCENE = SettingsServerEnums::APPLY_PHASE_SCENE;
	static constexpr ApplyPhase APPLY_PHASE_MAX = SettingsServerEnums::APPLY_PHASE_MAX;

	// The finest step of a [float] setting: at most three decimals.
	static constexpr double FLOAT_STEP = 0.001;

	// The viewports a graphics settings server with per-viewport values gives them to (#251). The root viewport and
	// the viewports passed to add_viewport() get them with every target.
	enum ViewportTargetMode {
		VIEWPORT_TARGET_ROOT_ONLY,
		VIEWPORT_TARGET_GROUP, // Also the viewports in the server's group.
		VIEWPORT_TARGET_ALL_VIEWPORTS, // Also every viewport in ViewportServer.
	};

	enum SettingFlags {
		SETTING_FLAG_NONE = 0,
		SETTING_FLAG_RESTART_REQUIRED = 1, // The engine reads the value only at startup.
		SETTING_FLAG_CONFIRM = 2, // Changes go through apply_with_confirmation().
		SETTING_FLAG_NO_ENGINE_TARGET = 4, // Stored for the game only; never pushed to the engine.
	};

private:
	enum BindingKind {
		BINDING_NONE,
		BINDING_OBJECT,
		BINDING_SINGLETON,
		BINDING_CALLBACKS,
	};

	struct Binding {
		BindingKind kind = BINDING_NONE;
		ObjectID target;
		StringName singleton;
		StringName property;
		Callable setter;
		Callable getter;
		BitField<SettingFlags> flags = SETTING_FLAG_NONE;
	};

	HashMap<StringName, Binding> bindings;
	HashMap<StringName, Variant> session_overrides;

	Ref<Resource> settings; // Pending: what set_value() changes.
	Ref<Resource> applied; // What the engine has now.
	Ref<Resource> defaults;
	Ref<Resource> restart_baseline; // The applied state at startup: what the engine read when it started.

	ApplyMode apply_mode = APPLY_MODE_IMMEDIATE;
	String file_path;
	PackedStringArray restart_required_names;

	bool initialized = false;
	bool started = false;
	bool in_startup = false;
	bool save_queued = false;
	bool unsaved = false;
	bool format_warned = false;
	bool legacy_file_loaded = false; // load() read the file of the old domain name: startup() writes the new file.
	String format_warned_path; // The last path whose extension gave no usable format (warned once).
	mutable String file_name_warned; // The last invalid `settings/<domain>/file_name` (warned once).

	bool confirmation_active = false;
	Ref<Resource> confirmation_backup;
	uint64_t confirmation_deadline_msec = 0;

	void _ensure_initialized() const;
	void _initialize();
	Ref<Resource> _effective_settings() const;
	bool _object_has_value(const Ref<Resource> &p_settings, const StringName &p_name) const;
	// Pushes the values to the engine. Returns the effective values that were pushed (pending values with the session overrides).
	Ref<Resource> _push_values(const PackedStringArray &p_names);
	// Calls _notify_value_applied() once per name with its value in `p_effective`.
	void _notify_values_applied(const PackedStringArray &p_names, const Ref<Resource> &p_effective);
	void _read_from_engine_into(const Ref<Resource> &p_settings);
	Variant _validate(const StringName &p_name, const Variant &p_value) const;
	bool _has_flag(const PackedStringArray &p_names, SettingFlags p_flag) const;
	PackedStringArray _get_changed_names(const Ref<Resource> &p_a, const Ref<Resource> &p_b) const;
	void _update_restart_required_names(const PackedStringArray &p_names);
	void _queue_autosave();
	void _set_confirmation_processing(bool p_enabled);
	void _on_process_frame();
	// `settings/<domain>/file_name` (a relative path without extension); the domain name if empty or invalid.
	String _get_file_name() const;
	// The format of a settings file from its extension; the global format if the extension is unknown or not available.
	TextValues::Format _get_format_for_path(const String &p_path);
	void _emit_settings_changed(const PackedStringArray &p_names);

protected:
	static void _bind_methods();

	// Overridable in C++. The default implementations call the script and GDExtension virtuals below.
	virtual Ref<Resource> _create_default_settings() const;
	virtual void _apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names);
	virtual void _read_settings_from_engine(const Ref<Resource> &p_settings);
	virtual Variant _validate_setting(const StringName &p_name, const Variant &p_value) const;
	virtual Dictionary _migrate_settings(int p_from_version, const Dictionary &p_data);
	// Text format of the file when no file path is set: _get_configured_format(), or INI if the domain can't use it
	// (CSV is only for RecordSettingsServer, a format whose module is missing).
	virtual TextValues::Format _get_file_format();
	// `settings/<domain>/format` with `settings/<domain>/override_format`, otherwise `settings/general/default_format`.
	TextValues::Format _get_configured_format() const;
	// Storage form (#172): the resource that is written to the settings file and read back from it. By default the
	// settings resource itself. A domain whose settings hold values without a readable text form (sub-resources such
	// as input events) returns a resource with the same value names and plain values, and converts it back.
	virtual Ref<Resource> _settings_to_storage(const Ref<Resource> &p_settings) const { return p_settings; }
	virtual Ref<Resource> _settings_from_storage(const Ref<Resource> &p_storage) const { return p_storage; }
	// The storage form for one text format (#193): a domain whose list does not fit CSV as it is (nested records)
	// returns flat rows for FORMAT_CSV. By default _settings_to_storage() for every format.
	virtual Ref<Resource> _settings_to_storage_for_format(const Ref<Resource> &p_settings, TextValues::Format p_format) const { return _settings_to_storage(p_settings); }
	// The type name of the storage form that a file with this text is read as (a CSV header of an older layout can
	// name another type). By default the type of _settings_to_storage_for_format() of the defaults.
	virtual String _get_storage_type_for_text(const String &p_text, TextValues::Format p_format) const;
	// The file name (without extension) the domain used before it was renamed (#243). If the settings file does not
	// exist yet, load() reads this file from the same folder once; startup() then writes the new file. Empty: none.
	virtual String _get_legacy_file_name() const { return String(); }
	// The type names that older files of the domain use, old name -> current name (#499). load() renames these
	// names as whole words in a file of a text format with a type tag before it reads it, so an old file loads
	// without the "unknown type" warning. The text is given for a domain whose old names mean something else in the
	// current layout. Empty: none. CSV has no type tag and is not renamed.
	virtual Dictionary _get_legacy_type_names(const String &p_text) const { return Dictionary(); }
	static String _rename_type_names(const String &p_text, const Dictionary &p_names);

	GDVIRTUAL0RC(StringName, _get_domain)
	GDVIRTUAL0RC(int, _get_format_version)
	GDVIRTUAL0RC(ApplyPhase, _get_apply_phase)
	GDVIRTUAL0RC(Ref<Resource>, _create_settings)
	GDVIRTUAL2(_apply, Ref<Resource>, PackedStringArray)
	GDVIRTUAL1(_read_from_engine, Ref<Resource>)
	GDVIRTUAL2RC(Variant, _validate_value, StringName, Variant)
	GDVIRTUAL2R(Dictionary, _migrate, int, Dictionary)
	GDVIRTUAL1RC(bool, _is_value_supported, StringName)
	GDVIRTUAL2(_value_applied, StringName, Variant)

	// Called once per value after it reached the engine and the applied state is updated: on apply() (also at startup
	// after the file is loaded, and after reset_to_defaults() in APPLY_MODE_IMMEDIATE), apply_with_confirmation(),
	// cancel_confirmation() (the restored values) and when a session override is set or cleared. Not called for pending
	// changes in APPLY_MODE_MANUAL. Domains emit their typed signals here. The default calls the script virtual _value_applied().
	virtual void _notify_value_applied(const StringName &p_name, const Variant &p_value);

	// For RecordSettingsServer: the pending value was changed in place; emits `value_changed` and applies it in APPLY_MODE_IMMEDIATE.
	void notify_value_changed(const StringName &p_name);
	// Pending settings without starting the lazy initialization again.
	Ref<Resource> get_pending_settings() const;
	// Checks a value against the range or enum hint of the property `p_name` of `p_object`. Returns the clamped
	// value, or the current value of the property if the value is not one of the enum values.
	Variant validate_property_value(const Object *p_object, const StringName &p_name, const Variant &p_value) const;
	// Called by load() after the values of the file are set on `p_settings` and validated (RecordSettingsServer validates its records).
	virtual void _validate_loaded_settings(const Ref<Resource> &p_settings) {}

	// For the graphics settings servers with per-viewport values: which viewports get them, next to the root viewport.
	struct ViewportTargets {
		StringName group;
		ViewportTargetMode mode = VIEWPORT_TARGET_GROUP;
		LocalVector<ObjectID> extra; // Passed to add_viewport().

		explicit ViewportTargets(const StringName &p_group) :
				group(p_group) {}
	};

	static Viewport *_get_root();
	// Each target once, the root first. Freed viewports are removed from `extra`.
	static LocalVector<Viewport *> _get_target_viewports(ViewportTargets &r_targets);
	// What the methods of the same name of these servers do.
	void _add_viewport(ViewportTargets &r_targets, Viewport *p_viewport);
	static void _remove_viewport(ViewportTargets &r_targets, Viewport *p_viewport);
	static bool _has_viewport(const ViewportTargets &p_targets, const Viewport *p_viewport);
	void _set_viewport_target(ViewportTargets &r_targets, ViewportTargetMode p_mode);
	// For _on_viewport_added(): the values for a target that is neither the root nor an extra viewport (these have them).
	void _apply_to_added_viewport(const ViewportTargets &p_targets, Viewport *p_viewport);
	virtual void _apply_all_to_viewport(Viewport *p_viewport) {}

	// From now on _on_viewport_added() gets every viewport that enters the tree, before `viewport_added` is emitted. A second call changes nothing.
	void _connect_viewport_added();
	virtual void _on_viewport_added(Viewport *p_viewport) {}

public:
	// Stored values of a settings resource (no `resource_*`, `script` or `metadata/*`).
	static void get_value_infos(const Object *p_object, LocalVector<PropertyInfo> &r_infos);
	static Variant copy_value(const Variant &p_value);
	static bool values_equal(const Variant &p_a, const Variant &p_b);
	static Ref<Resource> copy_settings(const Ref<Resource> &p_settings);

	// Float values have at most three decimals: snapped to `p_step` (at least 0.001) relative to `p_offset`, then to
	// 0.001; -0.0 becomes 0.0. Non-finite values are returned unchanged.
	static double snap_float(double p_value, double p_step = FLOAT_STEP, double p_offset = 0.0);
	// The step and offset (range minimum) of a [float] property: the step of its PROPERTY_HINT_RANGE if it is at
	// least FLOAT_STEP, else FLOAT_STEP and no offset.
	static void get_float_step(const PropertyInfo &p_info, double &r_step, double &r_offset);
	// `p_value` of the property `p_name` of `p_object`, a [float] property snapped to its step (other values unchanged).
	static Variant snap_property_value(const Object *p_object, const StringName &p_name, const Variant &p_value);
	// Snaps every [float] value of a settings resource and of the resources in its Array values (list records).
	static void snap_resource_floats(const Ref<Resource> &p_resource);

	static void register_settings();
	// The project settings `settings/general/folder` and `settings/general/default_format`. Bound on SettingsServerManager.
	static String get_storage_folder();
	static TextFormat get_storage_format();
	// True if the format has an implementation: CSV is always there, the others when their module is in the build.
	static bool _is_format_available(TextValues::Format p_format);
	// `settings/<domain>/<key>`: a project setting of one domain (`file_name`, `override_format`, `format`).
	static String get_domain_setting_name(const StringName &p_domain, const String &p_key);
	// Defines `settings/<domain>/file_name`, `override_format` and `format` (called by SettingsServerManager::register_server()).
	static void register_domain_settings(const StringName &p_domain, bool p_csv);
	// A relative file name for `settings/<domain>/file_name`: not empty, not absolute, no `..`, `.` or empty folder name.
	static bool is_valid_file_name(const String &p_file_name);

	// Identity. C++ domains override these; scripts implement _get_domain() and the others.
	virtual StringName get_domain() const;
	virtual int get_format_version() const;
	virtual ApplyPhase get_apply_phase() const;

	// Values.
	Ref<Resource> get_settings() const;
	Ref<Resource> get_applied_settings() const;
	Ref<Resource> get_default_settings() const;
	PackedStringArray get_setting_names() const;
	bool has_setting(const StringName &p_name) const;
	void set_value(const StringName &p_name, const Variant &p_value);
	Variant get_value(const StringName &p_name) const;
	Variant get_applied_value(const StringName &p_name) const;
	Variant get_default_value(const StringName &p_name) const;
	virtual bool is_value_supported(const StringName &p_name) const;

	// Bindings: setting -> engine target.
	void bind_setting_property(const StringName &p_name, Object *p_target, const StringName &p_property, BitField<SettingFlags> p_flags = SETTING_FLAG_NONE);
	void bind_setting_singleton_property(const StringName &p_name, const StringName &p_singleton, const StringName &p_property, BitField<SettingFlags> p_flags = SETTING_FLAG_NONE);
	void bind_setting_callbacks(const StringName &p_name, const Callable &p_setter, const Callable &p_getter, BitField<SettingFlags> p_flags = SETTING_FLAG_NONE);
	void unbind_setting(const StringName &p_name);
	bool is_setting_bound(const StringName &p_name) const;
	void set_setting_flags(const StringName &p_name, BitField<SettingFlags> p_flags);
	BitField<SettingFlags> get_setting_flags(const StringName &p_name) const;

	// State.
	void set_apply_mode(ApplyMode p_mode);
	ApplyMode get_apply_mode() const;
	bool is_dirty() const;
	PackedStringArray get_dirty_setting_names() const;
	PackedStringArray get_restart_required_names() const;
	void revert();
	void reset_value(const StringName &p_name);
	void reset_to_defaults();

	// Session overrides (for example from the command line): pushed to the engine, never saved.
	void set_session_override(const StringName &p_name, const Variant &p_value);
	void clear_session_override(const StringName &p_name);
	bool has_session_override(const StringName &p_name) const;

	// Engine.
	Error apply();
	Error apply_with_confirmation(double p_timeout_sec = -1.0);
	void confirm_changes();
	void cancel_confirmation();
	bool is_confirmation_pending() const;
	double get_confirmation_time_left() const;
	void read_from_engine();

	// Storage.
	Error load();
	Error save();
	void set_file_path(const String &p_path);
	String get_file_path() const;
	bool has_unsaved_changes() const;

	// Called by SettingsServerManager at startup: captures the defaults, loads the file and applies it.
	void startup();
	bool is_started() const;
	// Runs a save queued by autosave now (SettingsServerManager calls it on exit).
	void flush_autosave();

	SettingsServer();
	~SettingsServer();
};

VARIANT_ENUM_CAST(SettingsServer::TextFormat);
VARIANT_ENUM_CAST(SettingsServer::ApplyMode);
VARIANT_ENUM_CAST(SettingsServer::ViewportTargetMode);
VARIANT_BITFIELD_CAST(SettingsServer::SettingFlags);
