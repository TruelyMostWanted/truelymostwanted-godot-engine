/**************************************************************************/
/*  test_toast_message.cpp                                                */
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

#include "core/object/class_db.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_toast_message)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/toast_message.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestToastMessage {

static Ref<ToastMessage> make_toast(const String &p_text) {
	Ref<ToastMessage> toast;
	toast.instantiate();
	toast->set_text(p_text);
	return toast;
}

TEST_CASE("[ToastMessage] Every property has the default of the class reference") {
	Ref<ToastMessage> toast;
	toast.instantiate();
	CHECK(toast->get_title() == "");
	CHECK(toast->get_text() == "");
	CHECK(toast->get_icon().is_null());
	CHECK(toast->get_color() == Color(0, 0, 0, 0));
	CHECK(toast->get_kind() == ToastMessage::KIND_INFO);
	CHECK(toast->get_priority() == ToastMessage::PRIORITY_NORMAL);
	CHECK(toast->get_duration() == TimeSpan());
	CHECK_FALSE(toast->is_persistent());
	CHECK(toast->is_blank());

	CHECK(int(ToastMessage::KIND_MAX) == 4);
	CHECK(int(ToastMessage::PRIORITY_NORMAL) == 1);
	CHECK(int(ToastMessage::PRIORITY_MAX) == 3);
}

TEST_CASE("[ToastMessage] REQ-2: a message has a title, an icon, a color, a lifetime and a priority") {
	Ref<PlaceholderTexture2D> icon;
	icon.instantiate();
	Ref<ToastMessage> toast;
	toast.instantiate();

	// By property name, as a script and the inspector do it.
	toast->set("title", "Storage almost full");
	toast->set("text", "Only 8 of 100 places are free.");
	toast->set("icon", icon);
	toast->set("color", Color(1, 0, 1));
	toast->set("kind", ToastMessage::KIND_WARNING);
	toast->set("priority", ToastMessage::PRIORITY_HIGH);
	toast->set("duration", TimeSpan::from_seconds(6));
	toast->set("persistent", true);

	CHECK(toast->get("title") == Variant("Storage almost full"));
	CHECK(toast->get("text") == Variant("Only 8 of 100 places are free."));
	CHECK(toast->get_icon() == icon);
	CHECK(toast->get_color() == Color(1, 0, 1));
	CHECK(toast->get_kind() == ToastMessage::KIND_WARNING);
	CHECK(toast->get_priority() == ToastMessage::PRIORITY_HIGH);
	CHECK(toast->get_duration() == TimeSpan::from_seconds(6));
	CHECK(toast->is_persistent());
	CHECK_FALSE(toast->is_blank());
}

TEST_CASE("[ToastMessage] Invalid input gives an error and changes nothing") {
	Ref<ToastMessage> toast = make_toast("Game saved");
	toast->set_kind(ToastMessage::KIND_SUCCESS);
	toast->set_priority(ToastMessage::PRIORITY_LOW);
	toast->set_duration(TimeSpan::from_seconds(2));

	SIGNAL_WATCH(toast.ptr(), CoreStringName(changed));
	ERR_PRINT_OFF;
	toast->set_kind(ToastMessage::Kind(-1));
	toast->set_kind(ToastMessage::KIND_MAX);
	toast->set_priority(ToastMessage::Priority(-1));
	toast->set_priority(ToastMessage::PRIORITY_MAX);
	toast->set_duration(TimeSpan::from_seconds(-4));
	ERR_PRINT_ON;
	SIGNAL_CHECK_FALSE(CoreStringName(changed));
	SIGNAL_UNWATCH(toast.ptr(), CoreStringName(changed));

	CHECK(toast->get_kind() == ToastMessage::KIND_SUCCESS);
	CHECK(toast->get_priority() == ToastMessage::PRIORITY_LOW);
	CHECK(toast->get_duration() == TimeSpan::from_seconds(2));
}

TEST_CASE("[ToastMessage] Every change emits changed, the same value again does not") {
	Ref<PlaceholderTexture2D> icon;
	icon.instantiate();
	Dictionary values;
	values["title"] = "Storage";
	values["text"] = "Full";
	values["icon"] = icon;
	values["color"] = Color(1, 0, 0);
	values["kind"] = ToastMessage::KIND_ERROR;
	values["priority"] = ToastMessage::PRIORITY_HIGH;
	values["duration"] = TimeSpan::from_seconds(1);
	values["persistent"] = true;

	Ref<ToastMessage> toast;
	toast.instantiate();
	SIGNAL_WATCH(toast.ptr(), CoreStringName(changed));
	Array one_emission;
	one_emission.push_back(Array());
	for (const KeyValue<Variant, Variant> &E : values) {
		INFO(String(E.key));
		toast->set(E.key, E.value);
		SIGNAL_CHECK(CoreStringName(changed), one_emission);
		toast->set(E.key, E.value);
		SIGNAL_CHECK_FALSE(CoreStringName(changed));
	}
	SIGNAL_UNWATCH(toast.ptr(), CoreStringName(changed));
}

TEST_CASE("[ToastMessage] Messages look equal with the same title, text, kind, icon and color") {
	Ref<PlaceholderTexture2D> icon;
	icon.instantiate();
	Ref<ToastMessage> first = make_toast("Carrot harvested");
	Ref<ToastMessage> second = make_toast("Carrot harvested");
	CHECK(first->looks_equal(**second));

	// Time and priority do not count.
	second->set_duration(TimeSpan::from_seconds(9));
	second->set_priority(ToastMessage::PRIORITY_HIGH);
	second->set_persistent(true);
	CHECK(first->looks_equal(**second));

	second->set_title("Farm");
	CHECK_FALSE(first->looks_equal(**second));
	second->set_title("");
	second->set_text("Pumpkin harvested");
	CHECK_FALSE(first->looks_equal(**second));
	second->set_text("Carrot harvested");
	second->set_kind(ToastMessage::KIND_SUCCESS);
	CHECK_FALSE(first->looks_equal(**second));
	second->set_kind(ToastMessage::KIND_INFO);
	second->set_icon(icon);
	CHECK_FALSE(first->looks_equal(**second));
	second->set_icon(Ref<Texture2D>());
	second->set_color(Color(1, 0, 1));
	CHECK_FALSE(first->looks_equal(**second));
	second->set_color(Color(0, 0, 0, 0));
	CHECK(first->looks_equal(**second));
}

TEST_CASE("[ToastMessage] A message can be loaded from a file and saved again") {
	const String path = TestUtils::get_temp_path("storage_full.tres");
	const String content = R"([gd_resource type="ToastMessage" format=3]

[resource]
title = "Storage almost full"
text = "Only 8 of 100 places are free."
kind = 2
duration = TimeSpan(0, 0, 0, 6, 0)
)";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(content);
	}

	Ref<ToastMessage> loaded = ResourceLoader::load(path, "ToastMessage", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_title() == "Storage almost full");
	CHECK(loaded->get_text() == "Only 8 of 100 places are free.");
	CHECK(loaded->get_kind() == ToastMessage::KIND_WARNING);
	CHECK(loaded->get_duration() == TimeSpan::from_seconds(6));
	CHECK(loaded->get_priority() == ToastMessage::PRIORITY_NORMAL);
	CHECK_FALSE(loaded->is_persistent());

	// Only values that differ from the default are in the file.
	const String saved_path = TestUtils::get_temp_path("storage_full_saved.tres");
	REQUIRE(ResourceSaver::save(loaded, saved_path) == OK);
	const String saved = FileAccess::get_file_as_string(saved_path);
	CHECK(saved.contains("title = \"Storage almost full\""));
	CHECK(saved.contains("text = \"Only 8 of 100 places are free.\""));
	CHECK(saved.contains("kind = 2"));
	CHECK(saved.contains("duration = TimeSpan(0, 0, 0, 6, 0)"));
	CHECK_FALSE(saved.contains("icon"));
	CHECK_FALSE(saved.contains("color"));
	CHECK_FALSE(saved.contains("priority"));
	CHECK_FALSE(saved.contains("persistent"));
}

} // namespace TestToastMessage
