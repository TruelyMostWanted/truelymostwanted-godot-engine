/**************************************************************************/
/*  test_screenshot_overlay_server.cpp                                    */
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

TEST_FORCE_LINK(test_screenshot_overlay_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/main/screenshot_overlay_server.h"
#include "scene/main/screenshot_server.h"
#include "tests/test_tools.h"

namespace TestScreenshotOverlayServer {

// Every test has a server of its own, so nothing has to be set back.
class OwnServer {
	ScreenshotOverlayServer *server = memnew(ScreenshotOverlayServer);

public:
	ScreenshotOverlayServer *operator->() const { return server; }
	~OwnServer() { memdelete(server); }
};

class ScopedSetting {
	String name;
	Variant old_value;

public:
	ScopedSetting(const String &p_name, const Variant &p_value) {
		name = p_name;
		old_value = ProjectSettings::get_singleton()->get_setting(name);
		ProjectSettings::get_singleton()->set_setting(name, p_value);
	}
	~ScopedSetting() { ProjectSettings::get_singleton()->set_setting(name, old_value); }
};

class Player : public Object {
public:
	int calls = 0;
	Variant answer = Vector2(3, 4);
	OwnServer *server = nullptr;

	Variant ask() {
		calls++;
		return answer;
	}
	Variant ask_and_remove_all() {
		(*server)->line_remove_all();
		return "asked";
	}
	Variant ask_for_all_lines() {
		calls++;
		return "[" + (*server)->make_overlay_text() + "]";
	}
	Variant ask_with_argument(int p_value) { return p_value; }
};

static Variant _ask_without_object() {
	return "static";
}

static ScreenshotOverlayServer::Values _make_values() {
	ScreenshotOverlayServer::Values values;
	values.engine["project"] = "Farm";
	values.engine["version"] = "";
	values.engine["os"] = "";
	values.engine["gpu"] = "Card";
	values.engine["cpu"] = "";
	values.engine["ram"] = "";
	values.lines["Level"] = "Forest";
	values.lines["Quest"] = "";
	values.lines["gpu"] = "Line";
	return values;
}

static String _fill(const String &p_text, bool p_for_scene = false) {
	return String("\n").join(ScreenshotOverlayServer::fill_placeholders(p_text, _make_values(), p_for_scene));
}

TEST_CASE("[ScreenshotOverlayServer] REQ-1: Off at first, the project settings are the start values") {
	CHECK(ScreenshotOverlayServer::get_singleton() != nullptr);
	CHECK(Engine::get_singleton()->has_singleton("ScreenshotOverlayServer"));
	{
		OwnServer server;
		CHECK_FALSE(server->is_enabled());
		CHECK(server->get_text() == "{project} {version}\n{engine}\n{cpu}\n{gpu}\n{ram}\n{year}-{month}-{day} {hour}:{minute}:{second}");
		CHECK(server->get_layout() == ScreenshotOverlayServer::LAYOUT_BOX);
		CHECK(server->get_corner() == CORNER_BOTTOM_LEFT);
		CHECK(server->get_text_scale() == 1.0f);
		CHECK(server->get_scene().is_null());
	}
	const ScopedSetting enabled("display/screenshots/overlay/enabled", true);
	const ScopedSetting text("display/screenshots/overlay/text", "{fps}");
	const ScopedSetting layout("display/screenshots/overlay/layout", 1);
	const ScopedSetting corner("display/screenshots/overlay/corner", 1);
	const ScopedSetting text_scale("display/screenshots/overlay/text_scale", 2.5);
	OwnServer server;
	CHECK(server->is_enabled());
	CHECK(server->get_text() == "{fps}");
	CHECK(server->get_layout() == ScreenshotOverlayServer::LAYOUT_LINE);
	CHECK(server->get_corner() == CORNER_TOP_RIGHT);
	CHECK(server->get_text_scale() == 2.5f);
}

TEST_CASE("[ScreenshotOverlayServer] Invalid properties give an error and change nothing") {
	OwnServer server;
	server->set_text_scale(2.0);
	server->set_corner(CORNER_TOP_LEFT);
	server->set_layout(ScreenshotOverlayServer::LAYOUT_LINE);
	ERR_PRINT_OFF;
	server->set_text_scale(12.0);
	server->set_text_scale(0.4);
	server->set_text_scale(NAN);
	server->set_corner(Corner(4));
	server->set_corner(Corner(-1));
	server->set_layout(ScreenshotOverlayServer::LAYOUT_MAX);
	server->set_layout(ScreenshotOverlayServer::Layout(-1));
	ERR_PRINT_ON;
	CHECK(server->get_text_scale() == 2.0f);
	CHECK(server->get_corner() == CORNER_TOP_LEFT);
	CHECK(server->get_layout() == ScreenshotOverlayServer::LAYOUT_LINE);
	server->set_text_scale(0.5);
	CHECK(server->get_text_scale() == 0.5f);
	server->set_text_scale(4.0);
	CHECK(server->get_text_scale() == 4.0f);
}

TEST_CASE("[ScreenshotOverlayServer] REQ-2: The six lines of the engine in their order") {
	const ScopedSetting project("application/config/name", "Carrot Farm");
	const ScopedSetting version("application/config/version", "1.4.2");
	OwnServer server;
	const PackedStringArray lines = server->make_overlay_text().split("\n");

	// What this computer does not know has no line.
	PackedStringArray expected = { "Carrot Farm 1.4.2", server->get_value("engine") };
	for (const char *name : { "cpu", "gpu", "ram" }) {
		if (!server->get_value(name).is_empty()) {
			expected.push_back(server->get_value(name));
		}
	}
	REQUIRE(lines.size() == expected.size() + 1);
	for (int i = 0; i < expected.size(); i++) {
		CHECK(lines[i] == expected[i]);
	}
	CHECK(server->get_value("engine").begins_with("Truely "));
	CHECK(server->get_value("engine").contains(", Godot 4."));
	// 2026-12-20 18:44:07
	const String date = lines[lines.size() - 1];
	REQUIRE(date.length() == 19);
	CHECK(date[4] == '-');
	CHECK(date[10] == ' ');
	CHECK(date[16] == ':');
}

TEST_CASE("[ScreenshotOverlayServer] REQ-3: Own lines with all placeholders of the file name") {
	const ScopedSetting project("application/config/name", "Farm {year}");
	// 5 November 2026, 07:03:09 and 42 milliseconds. The local time depends on this computer.
	const double unix_time = 1793862189.0425;
	const HashMap<String, String> values = ScreenshotServer::make_file_name_values(unix_time);
	CHECK(values["millisecond"] == "042");
	CHECK(values["unix"] == "1793862189");
	CHECK(values["project"] == "Farm {year}");
	CHECK(values["year"] == "2026");
	CHECK(values["second"] == "09");

	OwnServer server;
	for (const KeyValue<String, String> &E : values) {
		server->set_text("<{" + E.key + "}>");
		const String line = server->make_overlay_text();
		CHECK_MESSAGE(line.begins_with("<"), E.key);
		CHECK_MESSAGE(!line.contains("{" + E.key + "}"), E.key);
	}
	server->set_text("{project}");
	CHECK_MESSAGE(server->make_overlay_text() == "Farm {year}", "Braces in a value are text.");
	server->set_text("{physics_frame} frames, [b]{fps}[/b]");
	CHECK(server->make_overlay_text() == vformat("%d frames, [b]%d[/b]", Engine::get_singleton()->get_physics_frames(), int(Math::round(Engine::get_singleton()->get_frames_per_second()))));

	CHECK_MESSAGE(_fill("Level: {Levelx}") == "Level: {Levelx}", "A mistake stays visible.");
	CHECK(_fill("{Levelx} {cpu}") == "{Levelx}");
	CHECK(_fill("{{project}} {") == "{Farm} {");
	CHECK_MESSAGE(_fill("{Level}, {lines}") == "{Level}, {lines}", "Only a scene has the lines of the game as placeholders.");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-4: An unknown value leaves no gap") {
	CHECK(_fill("{project} {version}") == "Farm");
	CHECK(_fill("{project}, {os}, {gpu}") == "Farm, Card");
	CHECK_MESSAGE(_fill("{os}, {gpu}") == "Card", "No comma at the beginning.");
	CHECK_MESSAGE(_fill("{project}\n{cpu}\nRAM: {ram}, {cpu}\n{gpu}") == "Farm\nCard", "Lines with only empty values are left out.");
	CHECK_MESSAGE(_fill("Hello\n\n{gpu}") == "Hello\n\nCard", "A line without values stays.");
	CHECK(_fill("{project}\r\n{gpu}") == "Farm\nCard");
	CHECK(ScreenshotOverlayServer::fill_placeholders("", _make_values()).is_empty());

	CHECK(_fill("{Level}{Quest}: {gpu}", true) == "Forest: Card");
	CHECK_MESSAGE(_fill("{Quest}", true).is_empty(), "A line without a value is empty in a scene.");
	CHECK(_fill("{Levelx}", true) == "{Levelx}");
	CHECK(_fill("{project}\n{lines}", true) == "Farm\nLevel: Forest\ngpu: Line");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-5: The game adds, changes and removes its lines") {
	OwnServer server;
	server->set_text("");
	CHECK(server->make_overlay_text().is_empty());
	server->line_set("Level", "Forest");
	server->line_set("Seed", 48151623);
	server->line_set("seed", Vector2(1, 2));
	CHECK(server->make_overlay_text() == "Level: Forest\nSeed: 48151623\nseed: (1.0, 2.0)");

	server->line_set("Level", "Cave");
	CHECK_MESSAGE(server->make_overlay_text().begins_with("Level: Cave\nSeed"), "A changed line keeps its place.");
	server->line_set("Level", Variant());
	server->line_set("Seed", "");
	server->line_set("seed", Callable());
	CHECK(server->make_overlay_text().is_empty());
	server->line_set("Level", "Lake");
	server->line_set("Seed", 7);
	CHECK(server->make_overlay_text() == "Level: Lake\nSeed: 7");

	server->line_remove("Level");
	server->line_remove("Nothing");
	CHECK(server->make_overlay_text() == "Seed: 7");
	ERR_PRINT_OFF;
	server->line_set("", "No name");
	ERR_PRINT_ON;
	CHECK(server->make_overlay_text() == "Seed: 7");
	server->set_text("Farm");
	CHECK(server->make_overlay_text() == "Farm\nSeed: 7");
	server->line_remove_all();
	CHECK(server->make_overlay_text() == "Farm");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-6: A line asks the game for its value") {
	OwnServer server;
	server->set_text("");
	Player player;
	player.server = &server;
	server->line_set("Position", callable_mp(&player, &Player::ask));
	server->line_set("Static", callable_mp_static(&_ask_without_object));
	CHECK_MESSAGE(player.calls == 0, "Not before a text is made.");
	CHECK(server->make_overlay_text() == "Position: (3.0, 4.0)\nStatic: static");
	player.answer = 5;
	CHECK(server->get_value("Position") == "5");
	CHECK(player.calls == 2);
	CHECK(server->get_value("Static") == "static");
	CHECK(server->get_value("fps") != "");
	CHECK_MESSAGE(player.calls == 2, "Asking for one value asks no other line.");
	player.answer = Variant();
	CHECK_MESSAGE(server->make_overlay_text() == "Static: static", "Left out this time.");
	player.answer = "back";
	CHECK(server->make_overlay_text() == "Position: back\nStatic: static");

	SUBCASE("A method that needs a parameter") {
		server->line_set("Position", callable_mp(&player, &Player::ask_with_argument));
		ERR_PRINT_OFF;
		CHECK(server->make_overlay_text() == "Static: static");
		ERR_PRINT_ON;
	}
	SUBCASE("A method that removes the lines") {
		server->line_set("Position", callable_mp(&player, &Player::ask_and_remove_all));
		CHECK(server->make_overlay_text() == "Position: asked\nStatic: static");
		CHECK(server->make_overlay_text().is_empty());
	}
	SUBCASE("A method that asks for all lines") {
		player.calls = 0;
		server->line_set("Level", "Forest");
		server->line_set("Position", callable_mp(&player, &Player::ask_for_all_lines));
		CHECK(server->make_overlay_text() == "Position: [Level: Forest]\nStatic: static\nLevel: Forest");
		CHECK(player.calls == 1);
	}
}

TEST_CASE("[ScreenshotOverlayServer] REQ-7: A line whose object is gone is removed without an error") {
	OwnServer server;
	server->set_text("");
	Player *player = memnew(Player);
	server->line_set("Position", callable_mp(player, &Player::ask));
	server->line_set("Level", "Forest");
	CHECK(server->make_overlay_text() == "Position: (3.0, 4.0)\nLevel: Forest");
	memdelete(player);

	ErrorDetector detector;
	CHECK(server->make_overlay_text() == "Level: Forest");
	CHECK(server->get_value("Position").is_empty());
	CHECK_FALSE(detector.has_error);
	server->line_set("Position", "new");
	CHECK_MESSAGE(server->make_overlay_text() == "Level: Forest\nPosition: new", "The old line was removed, not only hidden.");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-13: Nothing names the player, the computer, the device or a folder") {
	CHECK(ScreenshotOverlayServer::make_system_name("Windows", "11 (build 26200)", "") == "Windows 11 (build 26200)");
	CHECK(ScreenshotOverlayServer::make_system_name("Android", "14 (SDK 34 build eng.jane.20260101)", "") == "Android 14 (SDK 34)");
	CHECK(ScreenshotOverlayServer::make_system_name("Arch Linux", "", "wayland") == "Arch Linux on Wayland");
	CHECK(ScreenshotOverlayServer::make_system_name("Ubuntu", "24.04", "x11") == "Ubuntu 24.04 on X11");
	CHECK(ScreenshotOverlayServer::make_system_name("Ubuntu", "24.04", "tty") == "Ubuntu 24.04");
	CHECK(ScreenshotOverlayServer::make_system_name("FreeBSD", "FreeBSD 14 jane@workshop:/usr/src", "") == "FreeBSD");
	CHECK(ScreenshotOverlayServer::make_system_name("Web", "Firefox 140", "") == "Web");

	const ScopedSetting project("application/config/name", "Farm");
	OwnServer server;
	server->set_text("{project} {version} {engine} {os} {gpu} {cpu} {ram} {renderer} {fps} {physics_frame} {unix}");
	const String text = server->make_overlay_text();
	CHECK_FALSE(text.contains_char('{'));
	CHECK_FALSE(text.contains_char('@'));
	for (const char *variable : { "USERNAME", "USER", "COMPUTERNAME", "HOSTNAME", "USERPROFILE", "HOME" }) {
		const String value = OS::get_singleton()->get_environment(variable);
		if (value.length() >= 4) { // A shorter name can be a part of any word.
			CHECK_MESSAGE(!text.containsn(value), variable);
		}
	}
	const String model = OS::get_singleton()->get_model_name();
	if (model != "GenericDevice") {
		CHECK_FALSE(text.contains(model));
	}
	CHECK_FALSE(text.contains(OS::get_singleton()->get_user_data_dir()));
}

TEST_CASE("[ScreenshotOverlayServer] REQ-16: The lines as text, also if the switch is off") {
	OwnServer server;
	server->set_text("Farm {version_of_nothing}");
	String long_text = "a";
	for (int i = 0; i < 500; i++) {
		long_text += " word";
	}
	server->line_set("Long", long_text);
	for (int i = 0; i < 100; i++) {
		server->line_set("Chest " + itos(i), i);
	}
	const PackedStringArray lines = server->make_overlay_text().split("\n");
	REQUIRE_MESSAGE(lines.size() == 102, "Nothing is cut.");
	CHECK(lines[0] == "Farm {version_of_nothing}");
	CHECK(lines[1] == "Long: " + long_text);
	CHECK(lines[101] == "Chest 99: 99");

	CHECK(server->get_value("Chest 7") == "7");
	CHECK(server->get_value("Chest").is_empty());
	CHECK(server->get_value("").is_empty());
	server->line_set("engine", "mine");
	CHECK_MESSAGE(server->get_value("engine") != "mine", "A name of the engine goes first.");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-17: A script switches the lines on and off") {
	OwnServer server;
	server->set("enabled", true);
	CHECK(server->is_enabled());
	CHECK(bool(server->get("enabled")));
	server->set("enabled", false);
	CHECK_FALSE(server->is_enabled());
}

} // namespace TestScreenshotOverlayServer
