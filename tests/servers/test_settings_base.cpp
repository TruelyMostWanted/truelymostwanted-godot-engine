/**************************************************************************/
/*  test_settings_base.cpp                                                */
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

TEST_FORCE_LINK(test_settings_base)

#include "core/config/project_settings.h"
#include "core/config/settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "servers/settings/settings_server.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // MODULE_TEXTURE_STREAMING_ENABLED, MODULE_OPENXR_ENABLED.

namespace TestSettingsBase {

// A domain whose resource extends Resource, like an older script domain: it keeps working, with a warning.
class PlainResourceSettings : public Resource {
	GDCLASS(PlainResourceSettings, Resource);

	double volume = 0.5;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_volume", "value"), &PlainResourceSettings::set_volume);
		ClassDB::bind_method(D_METHOD("get_volume"), &PlainResourceSettings::get_volume);
		ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume"), "set_volume", "get_volume");
	}

public:
	void set_volume(double p_value) { volume = p_value; }
	double get_volume() const { return volume; }
};

class PlainResourceServer : public SettingsServer {
	GDCLASS(PlainResourceServer, SettingsServer);

protected:
	static void _bind_methods() {}

	virtual Ref<Resource> _create_default_settings() const override {
		Ref<PlainResourceSettings> default_settings;
		default_settings.instantiate();
		return default_settings;
	}

public:
	virtual StringName get_domain() const override { return "plain_resource_domain"; }
};

static const char *DOMAINS[] = {
	"AccessibilitySettings",
	"AudioBusSettings",
	"AudioDeviceSettings",
#ifndef _3D_DISABLED
	"Camera3DSettings", // Registered only with 3D, like its server.
#endif
	"EngineSettings",
	"GraphicsPresetSettings",
	"InputMapSettings",
	"InputSettings",
	"LanguageSettings",
	"RenderEffectSettings",
	"RenderQualitySettings",
	"ShadowSettings",
	"TextureSettings",
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	"TextureStreamingSettings", // Registered only with the texture_streaming module, like its server.
#endif
	"TTSPersonaSettings",
	"WindowSettings",
#if defined(MODULE_OPENXR_ENABLED) && !defined(XR_DISABLED)
	"XRSettings", // Registered only with the openxr module, like its server.
#endif
};

TEST_CASE("[Settings] Settings is a virtual base that scripts can extend") {
	CHECK(ClassDB::class_exists("Settings"));
	CHECK(ClassDB::get_parent_class("Settings") == "Resource");
	CHECK(ClassDB::is_virtual("Settings"));
}

TEST_CASE("[Settings] The domain resources of this build inherit Settings, the records do not") {
	for (const char *domain : DOMAINS) {
		INFO(domain);
		CHECK(ClassDB::get_parent_class(domain) == "Settings");
	}
	// The resource of the input_map domain is InputActions (InputMapSettings is its storage form in the file).
	CHECK(ClassDB::get_parent_class("InputActions") == "Settings");
	CHECK(ClassDB::get_parent_class("AudioBusSetting") == "Resource");
	CHECK(ClassDB::get_parent_class("TTSPersonaSetting") == "Resource");
	CHECK(ClassDB::get_parent_class("GraphicsPreset") == "Resource");
	CHECK(ClassDB::get_parent_class("InputMapSettingsAction") == "Resource");
}

TEST_CASE("[Settings] A .tres file written before the base class loads as Settings") {
	const String path = TestUtils::get_temp_path("settings_base").path_join("old_language_settings.tres");
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("[gd_resource type=\"LanguageSettings\" format=3]\n\n[resource]\n");
	file.unref();

	const Ref<Resource> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_class() == "LanguageSettings");
	CHECK(Object::cast_to<Settings>(loaded.ptr()) != nullptr);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Settings] A domain whose resource extends Resource keeps working") {
	static bool registered = false;
	if (!registered) {
		GDREGISTER_CLASS(PlainResourceSettings);
		GDREGISTER_CLASS(PlainResourceServer);
		registered = true;
	}
	ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
	PlainResourceServer *server = memnew(PlainResourceServer);
	ERR_PRINT_OFF; // The warning "extend Settings to show it under Settings".
	CHECK(double(server->get_default_value("volume")) == doctest::Approx(0.5));
	ERR_PRINT_ON;
	server->set_value("volume", 0.25);
	CHECK(double(server->get_value("volume")) == doctest::Approx(0.25));
	memdelete(server);
	ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
}

} // namespace TestSettingsBase
