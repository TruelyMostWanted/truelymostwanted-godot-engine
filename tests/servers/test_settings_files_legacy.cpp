/**************************************************************************/
/*  test_settings_files_legacy.cpp                                        */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_settings_files_legacy)

#include "core/config/project_settings.h"
#include "core/config/settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/object/class_db.h"
#include "core/variant/typed_array.h"
#include "servers/settings/record_settings_server.h"
#include "servers/settings/settings_server.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For toml and yaml.

// Settings files written by the code before the text serializer was removed (#879). The fixtures are the bytes
// that code wrote; reading them must give the same values, and writing with the default settings must give the same bytes.
namespace TestSettingsFilesLegacy {

class LegacyEntry : public Resource {
	GDCLASS(LegacyEntry, Resource);

	String entry_name;
	int64_t level = 1;
	int64_t kind = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_entry_name", "value"), &LegacyEntry::set_entry_name);
		ClassDB::bind_method(D_METHOD("get_entry_name"), &LegacyEntry::get_entry_name);
		ClassDB::bind_method(D_METHOD("set_level", "value"), &LegacyEntry::set_level);
		ClassDB::bind_method(D_METHOD("get_level"), &LegacyEntry::get_level);
		ClassDB::bind_method(D_METHOD("set_kind", "value"), &LegacyEntry::set_kind);
		ClassDB::bind_method(D_METHOD("get_kind"), &LegacyEntry::get_kind);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "entry_name"), "set_entry_name", "get_entry_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "level", PROPERTY_HINT_RANGE, "0,10"), "set_level", "get_level");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_kind", "get_kind");
	}

public:
	void set_entry_name(const String &p_value) { entry_name = p_value; }
	String get_entry_name() const { return entry_name; }
	void set_level(int64_t p_value) { level = p_value; }
	int64_t get_level() const { return level; }
	void set_kind(int64_t p_value) { kind = p_value; }
	int64_t get_kind() const { return kind; }
};

class LegacyDomainSettings : public Settings {
	GDCLASS(LegacyDomainSettings, Settings);

	double volume = 0.5;
	int quality = 1;
	String player_name = "Player";
	Vector2 window = Vector2(1280, 720);
	Dictionary bindings;
	TypedArray<LegacyEntry> entries;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_volume", "value"), &LegacyDomainSettings::set_volume);
		ClassDB::bind_method(D_METHOD("get_volume"), &LegacyDomainSettings::get_volume);
		ClassDB::bind_method(D_METHOD("set_quality", "value"), &LegacyDomainSettings::set_quality);
		ClassDB::bind_method(D_METHOD("get_quality"), &LegacyDomainSettings::get_quality);
		ClassDB::bind_method(D_METHOD("set_player_name", "value"), &LegacyDomainSettings::set_player_name);
		ClassDB::bind_method(D_METHOD("get_player_name"), &LegacyDomainSettings::get_player_name);
		ClassDB::bind_method(D_METHOD("set_window", "value"), &LegacyDomainSettings::set_window);
		ClassDB::bind_method(D_METHOD("get_window"), &LegacyDomainSettings::get_window);
		ClassDB::bind_method(D_METHOD("set_bindings", "value"), &LegacyDomainSettings::set_bindings);
		ClassDB::bind_method(D_METHOD("get_bindings"), &LegacyDomainSettings::get_bindings);
		ClassDB::bind_method(D_METHOD("set_entries", "value"), &LegacyDomainSettings::set_entries);
		ClassDB::bind_method(D_METHOD("get_entries"), &LegacyDomainSettings::get_entries);
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_volume", "get_volume");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_quality", "get_quality");
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "player_name"), "set_player_name", "get_player_name");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "window"), "set_window", "get_window");
		ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "bindings"), "set_bindings", "get_bindings");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, "LegacyEntry"), "set_entries", "get_entries");
	}

public:
	void set_volume(double p_value) { volume = p_value; }
	double get_volume() const { return volume; }
	void set_quality(int p_value) { quality = p_value; }
	int get_quality() const { return quality; }
	void set_player_name(const String &p_value) { player_name = p_value; }
	String get_player_name() const { return player_name; }
	void set_window(const Vector2 &p_value) { window = p_value; }
	Vector2 get_window() const { return window; }
	void set_bindings(const Dictionary &p_value) { bindings = p_value; }
	Dictionary get_bindings() const { return bindings; }
	void set_entries(const TypedArray<LegacyEntry> &p_value) { entries = p_value; }
	TypedArray<LegacyEntry> get_entries() const { return entries; }
};

class LegacyDomainServer : public SettingsServer {
	GDCLASS(LegacyDomainServer, SettingsServer);

protected:
	static void _bind_methods() {}

	virtual Ref<Resource> _create_default_settings() const override {
		Ref<LegacyDomainSettings> default_settings;
		default_settings.instantiate();
		return default_settings;
	}

	virtual void _apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names) override {}

public:
	virtual StringName get_domain() const override { return "legacy_files"; }
	virtual int get_format_version() const override { return 1; }
	virtual ApplyPhase get_apply_phase() const override { return APPLY_PHASE_SERVERS; }
};

class LegacySlotsSettings : public Settings {
	GDCLASS(LegacySlotsSettings, Settings);

	Dictionary slots;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_slots", "value"), &LegacySlotsSettings::set_slots);
		ClassDB::bind_method(D_METHOD("get_slots"), &LegacySlotsSettings::get_slots);
		ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "slots", PROPERTY_HINT_DICTIONARY_TYPE, "String;LegacyEntry"), "set_slots", "get_slots");
	}

public:
	void set_slots(const Dictionary &p_value) { slots = p_value; }
	Dictionary get_slots() const { return slots; }
};

// Resources in a dictionary: their INI sections have a key with `/`, `]` and `%` in the section path.
class LegacySlotsServer : public SettingsServer {
	GDCLASS(LegacySlotsServer, SettingsServer);

protected:
	static void _bind_methods() {}

	virtual Ref<Resource> _create_default_settings() const override {
		Ref<LegacySlotsSettings> default_settings;
		default_settings.instantiate();
		return default_settings;
	}

	virtual void _apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names) override {}

public:
	virtual StringName get_domain() const override { return "legacy_slots"; }
	virtual int get_format_version() const override { return 1; }
	virtual ApplyPhase get_apply_phase() const override { return APPLY_PHASE_SERVERS; }
};

class LegacyListSettings : public Settings {
	GDCLASS(LegacyListSettings, Settings);

	TypedArray<LegacyEntry> entries;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_entries", "value"), &LegacyListSettings::set_entries);
		ClassDB::bind_method(D_METHOD("get_entries"), &LegacyListSettings::get_entries);
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, "LegacyEntry"), "set_entries", "get_entries");
	}

public:
	void set_entries(const TypedArray<LegacyEntry> &p_value) { entries = p_value; }
	TypedArray<LegacyEntry> get_entries() const { return entries; }
};

class LegacyListServer : public RecordSettingsServer {
	GDCLASS(LegacyListServer, RecordSettingsServer);

protected:
	static void _bind_methods() {}

	virtual Ref<Resource> _create_default_settings() const override {
		Ref<LegacyListSettings> default_settings;
		default_settings.instantiate();
		return default_settings;
	}

	virtual void _apply_settings(const Ref<Resource> &p_settings, const PackedStringArray &p_names) override {}

public:
	virtual StringName get_domain() const override { return "legacy_list"; }
	virtual StringName get_record_key() const override { return "entry_name"; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(LegacyEntry);
		GDREGISTER_CLASS(LegacyDomainSettings);
		GDREGISTER_CLASS(LegacyDomainServer);
		GDREGISTER_CLASS(LegacySlotsSettings);
		GDREGISTER_CLASS(LegacySlotsServer);
		GDREGISTER_CLASS(LegacyListSettings);
		GDREGISTER_CLASS(LegacyListServer);
		registered = true;
	}
}

// The text format settings of the project and the options of the settings files, put back when the case ends.
struct LegacySetup {
	LegacySetup() {
		register_test_classes();
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
		ProjectSettings::get_singleton()->set_setting("settings/general/only_changed_values", false);
	}
	~LegacySetup() {
		ProjectSettings *settings = ProjectSettings::get_singleton();
		settings->set_setting("settings/general/autosave", true);
		settings->set_setting("settings/general/only_changed_values", true);
		settings->set_setting("settings/general/default_format", 1);
		settings->set_setting("filesystem/resources/text_formats/indent", "  ");
		settings->set_setting("filesystem/resources/text_formats/enums_as_names", true);
		settings->set_setting("filesystem/resources/text_formats/sort_keys", false);
		settings->set_setting("filesystem/resources/text_formats/full_precision_floats", false);
		settings->set_setting("filesystem/resources/text_formats/csv_delimiter", ",");
	}
};

static String temp_file(const String &p_name) {
	const String path = TestUtils::get_temp_path("settings_files_legacy").path_join(p_name);
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	return path;
}

static Ref<LegacyEntry> make_entry(const String &p_name, int64_t p_level, int64_t p_kind) {
	Ref<LegacyEntry> entry;
	entry.instantiate();
	entry->set_entry_name(p_name);
	entry->set_level(p_level);
	entry->set_kind(p_kind);
	return entry;
}

static TypedArray<LegacyEntry> make_entries() {
	TypedArray<LegacyEntry> entries;
	entries.push_back(make_entry("sword", 3, 2));
	entries.push_back(make_entry("bow", 1, 0));
	return entries;
}

// The values every fixture holds (the defaults are volume 0.5, quality 1, "Player", 1280x720, no bindings, no entries).
static void fill_domain(LegacyDomainServer *p_server) {
	p_server->set_value("volume", 0.1);
	p_server->set_value("quality", 2);
	p_server->set_value("player_name", "Ann");
	p_server->set_value("window", Vector2(1920, 1080.5));
	Dictionary bindings;
	bindings["ui/accept"] = "Enter";
	bindings["ui/cancel"] = "Escape";
	p_server->set_value("bindings", bindings);
	p_server->set_value("entries", make_entries());
}

static void check_domain(LegacyDomainServer *p_server, const String &p_what) {
	INFO(p_what);
	CHECK(double(p_server->get_value("volume")) == doctest::Approx(0.1));
	CHECK(int(p_server->get_value("quality")) == 2);
	CHECK(String(p_server->get_value("player_name")) == "Ann");
	CHECK(Vector2(p_server->get_value("window")) == Vector2(1920, 1080.5));
	const Dictionary bindings = p_server->get_value("bindings");
	CHECK(bindings.size() == 2);
	CHECK(String(bindings.get("ui/accept", "")) == "Enter");
	CHECK(String(bindings.get("ui/cancel", "")) == "Escape");
	const Array entries = p_server->get_value("entries");
	REQUIRE(entries.size() == 2);
	const Ref<LegacyEntry> sword = entries[0];
	const Ref<LegacyEntry> bow = entries[1];
	REQUIRE(sword.is_valid());
	REQUIRE(bow.is_valid());
	CHECK(sword->get_entry_name() == "sword");
	CHECK(sword->get_level() == 3);
	CHECK(sword->get_kind() == 2);
	CHECK(bow->get_entry_name() == "bow");
	CHECK(bow->get_level() == 1);
	CHECK(bow->get_kind() == 0);
}

static Dictionary make_slots() {
	Dictionary slots;
	slots["a/b"] = make_entry("sword", 3, 2);
	slots["c]d%e"] = make_entry("bow", 1, 0);
	return slots;
}

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

static void set_variant(const String &p_variant) {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (p_variant == "numbers") {
		settings->set_setting("filesystem/resources/text_formats/enums_as_names", false);
	} else if (p_variant == "sorted") {
		settings->set_setting("filesystem/resources/text_formats/sort_keys", true);
	} else if (p_variant == "precise") {
		settings->set_setting("filesystem/resources/text_formats/full_precision_floats", true);
	} else if (p_variant == "tab") {
		settings->set_setting("filesystem/resources/text_formats/indent", "\t");
	} else if (p_variant == "semicolon") {
		settings->set_setting("filesystem/resources/text_formats/csv_delimiter", ";");
	}
}

struct Fixture {
	const char *extension;
	const char *variant;
	const char *text;
};

static const Fixture FIXTURES[] = {
	{ "json", "changed", R"LEGACY({
  "quality": "High",
  "metadata/settings_version": 1
}
)LEGACY" },
	{ "json", "default", R"LEGACY({
  "volume": 0.1,
  "quality": "High",
  "player_name": "Ann",
  "window": [
    1920.0,
    1080.5
  ],
  "bindings": {
    "ui/accept": "Enter",
    "ui/cancel": "Escape"
  },
  "entries": [
    {
      "entry_name": "sword",
      "level": 3,
      "kind": "High"
    },
    {
      "entry_name": "bow",
      "level": 1,
      "kind": "Low"
    }
  ],
  "metadata/settings_version": 1
}
)LEGACY" },
	{ "json", "numbers", R"LEGACY({
  "volume": 0.1,
  "quality": 2,
  "player_name": "Ann",
  "window": [
    1920.0,
    1080.5
  ],
  "bindings": {
    "ui/accept": "Enter",
    "ui/cancel": "Escape"
  },
  "entries": [
    {
      "entry_name": "sword",
      "level": 3,
      "kind": 2
    },
    {
      "entry_name": "bow",
      "level": 1,
      "kind": 0
    }
  ],
  "metadata/settings_version": 1
}
)LEGACY" },
	{ "json", "sorted", R"LEGACY({
  "bindings": {
    "ui/accept": "Enter",
    "ui/cancel": "Escape"
  },
  "entries": [
    {
      "entry_name": "sword",
      "kind": "High",
      "level": 3
    },
    {
      "entry_name": "bow",
      "kind": "Low",
      "level": 1
    }
  ],
  "metadata/settings_version": 1,
  "player_name": "Ann",
  "quality": "High",
  "volume": 0.1,
  "window": [
    1920.0,
    1080.5
  ]
}
)LEGACY" },
	{ "json", "tab", R"LEGACY({
	"volume": 0.1,
	"quality": "High",
	"player_name": "Ann",
	"window": [
		1920.0,
		1080.5
	],
	"bindings": {
		"ui/accept": "Enter",
		"ui/cancel": "Escape"
	},
	"entries": [
		{
			"entry_name": "sword",
			"level": 3,
			"kind": "High"
		},
		{
			"entry_name": "bow",
			"level": 1,
			"kind": "Low"
		}
	],
	"metadata/settings_version": 1
}
)LEGACY" },
	{ "ini", "changed", R"LEGACY([root]
quality=High
metadata/settings_version=1
)LEGACY" },
	{ "ini", "default", R"LEGACY([root]
volume=0.1
quality=High
player_name=Ann
window=1920.0, 1080.5
bindings={"ui/accept":"Enter","ui/cancel":"Escape"}
metadata/settings_version=1

[root/entries/0]
entry_name=sword
level=3
kind=High

[root/entries/1]
entry_name=bow
level=1
kind=Low
)LEGACY" },
	{ "ini", "numbers", R"LEGACY([root]
volume=0.1
quality=2
player_name=Ann
window=1920.0, 1080.5
bindings={"ui/accept":"Enter","ui/cancel":"Escape"}
metadata/settings_version=1

[root/entries/0]
entry_name=sword
level=3
kind=2

[root/entries/1]
entry_name=bow
level=1
kind=0
)LEGACY" },
	{ "ini", "sorted", R"LEGACY([root]
bindings={"ui/accept":"Enter","ui/cancel":"Escape"}
metadata/settings_version=1
player_name=Ann
quality=High
volume=0.1
window=1920.0, 1080.5

[root/entries/0]
entry_name=sword
kind=High
level=3

[root/entries/1]
entry_name=bow
kind=Low
level=1
)LEGACY" },
	{ "ini", "tab", R"LEGACY([root]
volume=0.1
quality=High
player_name=Ann
window=1920.0, 1080.5
bindings={"ui/accept":"Enter","ui/cancel":"Escape"}
metadata/settings_version=1

[root/entries/0]
entry_name=sword
level=3
kind=High

[root/entries/1]
entry_name=bow
level=1
kind=Low
)LEGACY" },
#ifdef MODULE_XML_ENABLED
	{ "xml", "changed", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
  <volume>0.5</volume>
  <quality>High</quality>
  <player_name>Player</player_name>
  <window kind="array">1280.0, 720.0</window>
  <bindings kind="dictionary"/>
  <entries kind="array"/>
  <entry key="metadata/settings_version">1</entry>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_XML_ENABLED
	{ "xml", "default", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
  <volume>0.1</volume>
  <quality>High</quality>
  <player_name>Ann</player_name>
  <window kind="array">1920.0, 1080.5</window>
  <bindings>
    <entry key="ui/accept">Enter</entry>
    <entry key="ui/cancel">Escape</entry>
  </bindings>
  <entries kind="array">
    <item>
      <entry_name>sword</entry_name>
      <level>3</level>
      <kind>High</kind>
    </item>
    <item>
      <entry_name>bow</entry_name>
      <level>1</level>
      <kind>Low</kind>
    </item>
  </entries>
  <entry key="metadata/settings_version">1</entry>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_XML_ENABLED
	{ "xml", "numbers", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
  <volume>0.1</volume>
  <quality>2</quality>
  <player_name>Ann</player_name>
  <window kind="array">1920.0, 1080.5</window>
  <bindings>
    <entry key="ui/accept">Enter</entry>
    <entry key="ui/cancel">Escape</entry>
  </bindings>
  <entries kind="array">
    <item>
      <entry_name>sword</entry_name>
      <level>3</level>
      <kind>2</kind>
    </item>
    <item>
      <entry_name>bow</entry_name>
      <level>1</level>
      <kind>0</kind>
    </item>
  </entries>
  <entry key="metadata/settings_version">1</entry>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_XML_ENABLED
	{ "xml", "sorted", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
  <bindings>
    <entry key="ui/accept">Enter</entry>
    <entry key="ui/cancel">Escape</entry>
  </bindings>
  <entries kind="array">
    <item>
      <entry_name>sword</entry_name>
      <kind>High</kind>
      <level>3</level>
    </item>
    <item>
      <entry_name>bow</entry_name>
      <kind>Low</kind>
      <level>1</level>
    </item>
  </entries>
  <entry key="metadata/settings_version">1</entry>
  <player_name>Ann</player_name>
  <quality>High</quality>
  <volume>0.1</volume>
  <window kind="array">1920.0, 1080.5</window>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_XML_ENABLED
	{ "xml", "tab", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
	<volume>0.1</volume>
	<quality>High</quality>
	<player_name>Ann</player_name>
	<window kind="array">1920.0, 1080.5</window>
	<bindings>
		<entry key="ui/accept">Enter</entry>
		<entry key="ui/cancel">Escape</entry>
	</bindings>
	<entries kind="array">
		<item>
			<entry_name>sword</entry_name>
			<level>3</level>
			<kind>High</kind>
		</item>
		<item>
			<entry_name>bow</entry_name>
			<level>1</level>
			<kind>Low</kind>
		</item>
	</entries>
	<entry key="metadata/settings_version">1</entry>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "changed", R"LEGACY(volume = 0.5
quality = "High"
player_name = "Player"
window = [1280.0, 720.0]
entries = []
"metadata/settings_version" = 1

[bindings]
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "default", R"LEGACY(volume = 0.1
quality = "High"
player_name = "Ann"
window = [1920.0, 1080.5]
"metadata/settings_version" = 1

[bindings]
"ui/accept" = "Enter"
"ui/cancel" = "Escape"

[[entries]]
entry_name = "sword"
level = 3
kind = "High"

[[entries]]
entry_name = "bow"
level = 1
kind = "Low"
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "numbers", R"LEGACY(volume = 0.1
quality = 2
player_name = "Ann"
window = [1920.0, 1080.5]
"metadata/settings_version" = 1

[bindings]
"ui/accept" = "Enter"
"ui/cancel" = "Escape"

[[entries]]
entry_name = "sword"
level = 3
kind = 2

[[entries]]
entry_name = "bow"
level = 1
kind = 0
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "sorted", R"LEGACY("metadata/settings_version" = 1
player_name = "Ann"
quality = "High"
volume = 0.1
window = [1920.0, 1080.5]

[bindings]
"ui/accept" = "Enter"
"ui/cancel" = "Escape"

[[entries]]
entry_name = "sword"
kind = "High"
level = 3

[[entries]]
entry_name = "bow"
kind = "Low"
level = 1
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "tab", R"LEGACY(volume = 0.1
quality = "High"
player_name = "Ann"
window = [1920.0, 1080.5]
"metadata/settings_version" = 1

[bindings]
"ui/accept" = "Enter"
"ui/cancel" = "Escape"

[[entries]]
entry_name = "sword"
level = 3
kind = "High"

[[entries]]
entry_name = "bow"
level = 1
kind = "Low"
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "changed", R"LEGACY(volume: 0.5
quality: High
player_name: Player
window:
  - 1280.0
  - 720.0
bindings: {}
entries: []
metadata/settings_version: 1
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "default", R"LEGACY(volume: 0.1
quality: High
player_name: Ann
window:
  - 1920.0
  - 1080.5
bindings:
  ui/accept: Enter
  ui/cancel: Escape
entries:
  - entry_name: sword
    level: 3
    kind: High
  - entry_name: bow
    level: 1
    kind: Low
metadata/settings_version: 1
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "numbers", R"LEGACY(volume: 0.1
quality: 2
player_name: Ann
window:
  - 1920.0
  - 1080.5
bindings:
  ui/accept: Enter
  ui/cancel: Escape
entries:
  - entry_name: sword
    level: 3
    kind: 2
  - entry_name: bow
    level: 1
    kind: 0
metadata/settings_version: 1
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "sorted", R"LEGACY(bindings:
  ui/accept: Enter
  ui/cancel: Escape
entries:
  - entry_name: sword
    kind: High
    level: 3
  - entry_name: bow
    kind: Low
    level: 1
metadata/settings_version: 1
player_name: Ann
quality: High
volume: 0.1
window:
  - 1920.0
  - 1080.5
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "tab", R"LEGACY(volume: 0.1
quality: High
player_name: Ann
window:
    - 1920.0
    - 1080.5
bindings:
    ui/accept: Enter
    ui/cancel: Escape
entries:
    - entry_name: sword
      level: 3
      kind: High
    - entry_name: bow
      level: 1
      kind: Low
metadata/settings_version: 1
)LEGACY" },
#endif
	{ "csv", "default", R"LEGACY(entry_name,level,kind
sword,3,High
bow,1,Low
)LEGACY" },
	{ "csv", "numbers", R"LEGACY(entry_name,level,kind
sword,3,2
bow,1,0
)LEGACY" },
	{ "csv", "semicolon", R"LEGACY(entry_name;level;kind
sword;3;High
bow;1;Low
)LEGACY" },
	{ "json", "slots", R"LEGACY({
  "slots": {
    "a/b": {
      "$type": "LegacyEntry",
      "entry_name": "sword",
      "level": 3,
      "kind": "High"
    },
    "c]d%e": {
      "$type": "LegacyEntry",
      "entry_name": "bow",
      "level": 1,
      "kind": "Low"
    }
  },
  "metadata/settings_version": 1
}
)LEGACY" },
	{ "ini", "slots", R"LEGACY([root]
metadata/settings_version=1

[root/slots/a%2Fb]
$type=LegacyEntry
entry_name=sword
level=3
kind=High

[root/slots/c%5Dd%25e]
$type=LegacyEntry
entry_name=bow
level=1
kind=Low
)LEGACY" },
#ifdef MODULE_XML_ENABLED
	{ "xml", "slots", R"LEGACY(<?xml version="1.0" encoding="UTF-8"?>
<resource>
  <slots>
    <entry key="a/b" type="LegacyEntry">
      <entry_name>sword</entry_name>
      <level>3</level>
      <kind>High</kind>
    </entry>
    <entry key="c]d%e" type="LegacyEntry">
      <entry_name>bow</entry_name>
      <level>1</level>
      <kind>Low</kind>
    </entry>
  </slots>
  <entry key="metadata/settings_version">1</entry>
</resource>
)LEGACY" },
#endif
#ifdef MODULE_TOML_ENABLED
	{ "toml", "slots", R"LEGACY("metadata/settings_version" = 1

[slots]

[slots."a/b"]
"$type" = "LegacyEntry"
entry_name = "sword"
level = 3
kind = "High"

[slots."c]d%e"]
"$type" = "LegacyEntry"
entry_name = "bow"
level = 1
kind = "Low"
)LEGACY" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "yaml", "slots", R"LEGACY(slots:
  a/b:
    $type: LegacyEntry
    entry_name: sword
    level: 3
    kind: High
  c]d%e:
    $type: LegacyEntry
    entry_name: bow
    level: 1
    kind: Low
metadata/settings_version: 1
)LEGACY" },
#endif
};

static String read_fixture_file(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

// Writes the fixture's settings with the project settings of its variant and returns the file text.
static String write_domain_file(const String &p_extension, const String &p_variant) {
	set_variant(p_variant);
	ProjectSettings::get_singleton()->set_setting("settings/general/only_changed_values", p_variant == "changed");
	const String path = temp_file("write_" + p_variant + "." + p_extension);
	LegacyDomainServer *server = memnew(LegacyDomainServer);
	server->set_file_path(path);
	if (p_variant == "changed") {
		server->set_value("quality", 2);
	} else {
		fill_domain(server);
	}
	CHECK(server->save() == OK);
	memdelete(server);
	return read_fixture_file(path);
}

static String write_slots_file(const String &p_extension) {
	const String path = temp_file("write_slots." + p_extension);
	LegacySlotsServer *server = memnew(LegacySlotsServer);
	server->set_file_path(path);
	server->set_value("slots", make_slots());
	CHECK(server->save() == OK);
	memdelete(server);
	return read_fixture_file(path);
}

static String write_list_file(const String &p_variant) {
	set_variant(p_variant);
	const String path = temp_file("write_list_" + p_variant + ".csv");
	LegacyListServer *server = memnew(LegacyListServer);
	server->set_file_path(path);
	server->add_record(make_entry("sword", 3, 2));
	server->add_record(make_entry("bow", 1, 0));
	CHECK(server->save() == OK);
	memdelete(server);
	return read_fixture_file(path);
}

static const Fixture *find_fixture(const String &p_extension, const String &p_variant) {
	for (const Fixture &fixture : FIXTURES) {
		if (p_extension == fixture.extension && p_variant == fixture.variant) {
			return &fixture;
		}
	}
	return nullptr;
}

// The files of the project settings that stay (indent, csv_delimiter) are written as before; the others are the defaults.
TEST_CASE("[SettingsServer][LegacyFiles] The bytes written with the default settings do not change") {
	LegacySetup setup;
	Vector<String> extensions = { "json", "ini" };
#ifdef MODULE_XML_ENABLED
	extensions.push_back("xml");
#endif
#ifdef MODULE_TOML_ENABLED
	extensions.push_back("toml");
#endif
#ifdef MODULE_YAML_ENABLED
	extensions.push_back("yaml");
#endif
	for (const String &extension : extensions) {
		const Fixture *slots_fixture = find_fixture(extension, "slots");
		if (slots_fixture != nullptr) {
			// Section paths with `/`, `]` and `%` in a key (INI: `[root/slots/a%2Fb]`).
			LegacySetup inner;
			const String what = extension + " slots";
			INFO(what);
			CHECK(write_slots_file(extension) == String(slots_fixture->text));
		}
		for (const String &variant : { String("default"), String("changed"), String("tab") }) {
			const Fixture *fixture = find_fixture(extension, variant);
			if (fixture == nullptr) {
				continue; // The module of the format is not in this build.
			}
			LegacySetup inner;
			const String what = extension + " " + variant;
			INFO(what);
			CHECK(write_domain_file(extension, variant) == String(fixture->text));
		}
	}
	for (const String &variant : { String("default"), String("semicolon") }) {
		const Fixture *fixture = find_fixture("csv", variant);
		REQUIRE(fixture != nullptr);
		LegacySetup inner;
		const String what = "csv " + variant;
		INFO(what);
		CHECK(write_list_file(variant) == String(fixture->text));
	}
}

TEST_CASE("[SettingsServer][LegacyFiles] Old settings files read the same values") {
	LegacySetup setup;
	for (const Fixture &fixture : FIXTURES) {
		const String extension = fixture.extension;
		const String what = extension + " " + fixture.variant;
		const String path = temp_file("read_" + String(fixture.variant) + "." + extension);
		write_text(path, fixture.text);
		if (extension == "csv") {
			// The delimiter is a Project Setting that stays.
			LegacySetup delimiter_setup;
			set_variant(fixture.variant);
			LegacyListServer *server = memnew(LegacyListServer);
			server->set_file_path(path);
			CHECK_MESSAGE(server->load() == OK, what);
			REQUIRE_MESSAGE(server->get_record_count() == 2, what);
			CHECK_MESSAGE(String(server->get_record_value(0, "entry_name")) == "sword", what);
			CHECK_MESSAGE(int64_t(server->get_record_value(0, "level")) == 3, what);
			CHECK_MESSAGE(int64_t(server->get_record_value(0, "kind")) == 2, what);
			CHECK_MESSAGE(String(server->get_record_value(1, "entry_name")) == "bow", what);
			CHECK_MESSAGE(int64_t(server->get_record_value(1, "kind")) == 0, what);
			memdelete(server);
			continue;
		}
		if (String(fixture.variant) == "slots") {
			LegacySlotsServer *slots_server = memnew(LegacySlotsServer);
			slots_server->set_file_path(path);
			CHECK_MESSAGE(slots_server->load() == OK, what);
			const Dictionary slots = slots_server->get_value("slots");
			REQUIRE_MESSAGE(slots.size() == 2, what);
			const Ref<LegacyEntry> sword = slots.get("a/b", Variant());
			const Ref<LegacyEntry> bow = slots.get("c]d%e", Variant());
			REQUIRE_MESSAGE(sword.is_valid(), what);
			REQUIRE_MESSAGE(bow.is_valid(), what);
			CHECK_MESSAGE(sword->get_entry_name() == "sword", what);
			CHECK_MESSAGE(sword->get_kind() == 2, what);
			CHECK_MESSAGE(bow->get_entry_name() == "bow", what);
			CHECK_MESSAGE(bow->get_level() == 1, what);
			memdelete(slots_server);
			continue;
		}
		LegacyDomainServer *server = memnew(LegacyDomainServer);
		server->set_file_path(path);
		CHECK_MESSAGE(server->load() == OK, what);
		if (String(fixture.variant) == "changed") {
			CHECK_MESSAGE(int(server->get_value("quality")) == 2, what);
			CHECK_MESSAGE(double(server->get_value("volume")) == doctest::Approx(0.5), what);
			CHECK_MESSAGE(String(server->get_value("player_name")) == "Player", what);
			CHECK_MESSAGE(Dictionary(server->get_value("bindings")).is_empty(), what);
		} else {
			check_domain(server, what);
		}
		memdelete(server);
	}
}

TEST_CASE("[SettingsServer][LegacyFiles] A setting file is read the same whatever the text format settings of the project say") {
	LegacySetup setup;
	// The files written with other options are read with the default ones, and the other way round.
	for (const String &variant : { String("numbers"), String("sorted"), String("tab") }) {
		LegacySetup inner;
		set_variant(variant);
		for (const Fixture &fixture : FIXTURES) {
			if (String(fixture.extension) == "csv" || String(fixture.variant) != "default") {
				continue;
			}
			const String path = temp_file("setting_read_" + variant + "." + String(fixture.extension));
			write_text(path, fixture.text);
			LegacyDomainServer *server = memnew(LegacyDomainServer);
			server->set_file_path(path);
			const String what = String(fixture.extension) + " with " + variant;
			CHECK_MESSAGE(server->load() == OK, what);
			check_domain(server, what);
			memdelete(server);
		}
	}
}

TEST_CASE("[SettingsServer][LegacyFiles] Enums are read by name and by number") {
	LegacySetup setup;
	struct Case {
		const char *extension;
		const char *text;
	};
	const Case cases[] = {
		{ "json", "{\"quality\": \"High\", \"metadata/settings_version\": 1}" },
		{ "json", "{\"quality\": 2, \"metadata/settings_version\": 1}" },
		{ "json", "{\"quality\": \"high\", \"metadata/settings_version\": 1}" },
		{ "ini", "[root]\nquality=High\nmetadata/settings_version=1\n" },
		{ "ini", "[root]\nquality=2\nmetadata/settings_version=1\n" },
		{ "ini", "[root]\nquality=\"High\"\nmetadata/settings_version=1\n" },
		{ "ini", "[root]\nquality=high\nmetadata/settings_version=1\n" },
#ifdef MODULE_XML_ENABLED
		{ "xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<resource>\n  <quality>High</quality>\n  <entry key=\"metadata/settings_version\">1</entry>\n</resource>\n" },
		{ "xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<resource>\n  <quality>2</quality>\n  <entry key=\"metadata/settings_version\">1</entry>\n</resource>\n" },
#endif
	};
	int index = 0;
	for (const Case &test_case : cases) {
		const String what = vformat("%s case %d", test_case.extension, index);
		const String path = temp_file(vformat("enum_%d.%s", index, test_case.extension));
		index++;
		write_text(path, test_case.text);
		LegacyDomainServer *server = memnew(LegacyDomainServer);
		server->set_file_path(path);
		CHECK_MESSAGE(server->load() == OK, what);
		CHECK_MESSAGE(int(server->get_value("quality")) == 2, what);
		memdelete(server);
	}
}

} // namespace TestSettingsFilesLegacy
