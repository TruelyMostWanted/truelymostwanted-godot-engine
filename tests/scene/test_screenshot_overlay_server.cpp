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
#include "core/io/dir_access.h"
#include "core/io/image.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/screenshot_overlay_box.h"
#include "scene/main/screenshot_overlay_scene.h"
#include "scene/main/screenshot_overlay_server.h"
#include "scene/main/screenshot_server.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/packed_scene.h"
#include "scene/theme/default_theme.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"
#include "tests/scene/test_screenshot_overlay_tools.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // IWYU pragma: keep. Needed for MODULE_TEXT_SERVER_FB_ENABLED and MODULE_TEXT_SERVER_ADV_ENABLED definitions.

#ifndef ADVANCED_GUI_DISABLED
#include "scene/gui/rich_text_label.h"
#endif // ADVANCED_GUI_DISABLED

#ifdef TOOLS_ENABLED
#include "editor/themes/builtin_fonts.gen.h"
#endif // TOOLS_ENABLED

namespace TestScreenshotOverlayServer {

using TestScreenshotOverlay::has_text_server;
using TestScreenshotOverlay::MessageRecorder;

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

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-2: Every name has the value of its own part of the computer") {
	OS *os = OS::get_singleton();
	OwnServer server;
	const String processor = os->get_processor_name();
	CHECK(server->get_value("cpu") == (processor.is_empty() ? String() : processor + " (" + itos(os->get_processor_count()) + " threads)"));
	CHECK(server->get_value("gpu") == RenderingServer::get_singleton()->get_video_adapter_name());
	const int64_t memory = os->get_memory_info()["physical"];
	CHECK(server->get_value("ram") == (memory > 0 ? String::humanize_size(memory) + " memory" : String()));
	CHECK(server->get_value("os").begins_with(os->get_distribution_name().is_empty() ? os->get_name() : os->get_distribution_name()));

	const String driver = os->get_current_rendering_driver_name();
	const String method = os->get_current_rendering_method();
	const OS::RenderingSource driver_source = os->get_current_rendering_driver_name_source();
	const OS::RenderingSource method_source = os->get_current_rendering_method_source();
	const char *renderers[][3] = {
		{ "vulkan", "forward_plus", "Vulkan (Forward+)" },
		{ "d3d12", "mobile", "Direct3D 12 (Mobile)" },
		{ "metal", "forward_plus", "Metal (Forward+)" },
		{ "opengl3_angle", "gl_compatibility", "OpenGL ES 3/ANGLE (Compatibility)" },
		{ "opengl3_es", "gl_compatibility", "OpenGL ES 3 (Compatibility)" },
		{ "dummy", "gl_compatibility", "" },
	};
	for (const char *const(&renderer)[3] : renderers) {
		os->set_current_rendering_driver_name(renderer[0], driver_source);
		os->set_current_rendering_method(renderer[1], method_source);
		CHECK(server->get_value("renderer") == renderer[2]);
	}
	os->set_current_rendering_driver_name(driver, driver_source);
	os->set_current_rendering_method(method, method_source);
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
	SUBCASE("A method of the engine that needs a parameter, alone and with a bound one") { // Release templates do not check it.
		server->line_set("Position", Callable(&player, "has_method"));
		server->line_set("Level", callable_mp(&player, &Player::ask_with_argument).bind(7));
		server->line_set("Name", Callable(&player, "tr").bind("Farm")); // The second parameter has a default.
		server->line_set("Unbound", callable_mp(&player, &Player::ask_with_argument).bind(7).unbind(1).bind(8));
		server->line_set("Missing", callable_mp(&player, &Player::ask_with_argument).unbind(1).bind(8));
		ERR_PRINT_OFF;
		CHECK(server->make_overlay_text() == "Static: static\nLevel: 7\nName: Farm\nUnbound: 7");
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
	// The name of a processor may hold one: "Intel(R) Xeon(R) CPU @ 2.30GHz".
	const String processor = OS::get_singleton()->get_processor_name();
	CHECK_FALSE((processor.is_empty() ? text : text.replace(processor, String())).contains_char('@'));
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

static Ref<Image> _make_picture(int p_width, int p_height, const Color &p_color) {
	Ref<Image> image = Image::create_empty(p_width, p_height, false, Image::FORMAT_RGBA8);
	image->fill(p_color);
	return image;
}

static Ref<Image> _make_noise(int p_width, int p_height) {
	Ref<Image> image = Image::create_empty(p_width, p_height, false, Image::FORMAT_RGBA8);
	RandomPCG random(959);
	uint8_t *pixels = image->ptrw();
	for (int i = 0; i < p_width * p_height * 4; i++) {
		pixels[i] = i % 4 == 3 ? 255 : random.rand() % 256;
	}
	return image;
}

// The part of an RGBA8 picture that is not the same any more.
static Rect2i _get_changed_rect(const Ref<Image> &p_before, const Ref<Image> &p_after) {
	const uint32_t *before = (const uint32_t *)p_before->ptr();
	const uint32_t *after = (const uint32_t *)p_after->ptr();
	const int width = p_before->get_width();
	Point2i begin(width, p_before->get_height());
	Point2i end;
	for (int y = 0; y < p_before->get_height(); y++) {
		for (int x = 0; x < width; x++) {
			if (before[y * width + x] != after[y * width + x]) {
				begin = begin.min(Point2i(x, y));
				end = end.max(Point2i(x + 1, y + 1));
			}
		}
	}
	return end.x > begin.x ? Rect2i(begin, end - begin) : Rect2i();
}

// What has to be true instead of a box in a build without a text server.
static void _check_no_overlay(const OwnServer &p_server, const Ref<Image> &p_image) {
	const Ref<Image> before = p_image->duplicate();
	MessageRecorder recorder;
	ERR_PRINT_OFF;
	CHECK(p_server->draw_overlay(p_image) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;
	CHECK_MESSAGE(recorder.has_only_text_server_message(), recorder.messages);
	CHECK(p_image->get_format() == before->get_format());
	CHECK(p_image->has_mipmaps() == before->has_mipmaps());
	CHECK_MESSAGE(p_image->get_data() == before->get_data(), "The picture stays as it was.");
}

// Without a text server, a text has no letters and no size.
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
static int _count_white_pixels(const Ref<Image> &p_image, const Rect2i &p_rect) {
	int count = 0;
	for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
		for (int x = p_rect.position.x; x < p_rect.get_end().x; x++) {
			const Color color = p_image->get_pixel(x, y);
			count += MIN(color.r, MIN(color.g, color.b)) > 0.9f;
		}
	}
	return count;
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

static void _set_eight_lines(const OwnServer &p_server) {
	p_server->set_text("Carrot Farm 1.4.2\nTruely 0.4.0, Godot 4.8-stable\nAMD Ryzen 7 7800X3D 8-Core Processor (16 threads)\nNVIDIA GeForce RTX 4070\n31.15 GiB memory\n2026-12-20 18:44:07");
	p_server->line_set("Level", "Forest");
	p_server->line_set("Seed", 48151623);
}

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
static Vector<String> _make_row_texts(const Vector<String> &p_lines, int p_font_size, bool p_one_line, const Size2 &p_max_size) {
	Vector<String> texts;
	const LocalVector<ScreenshotOverlayBox::Row> rows = ScreenshotOverlayBox::make_rows(p_lines, make_built_in_font(), p_font_size, p_one_line, p_max_size);
	for (const ScreenshotOverlayBox::Row &row : rows) {
		CHECK_MESSAGE(row.line->get_size().x <= p_max_size.x + 1.0f, row.text);
		texts.push_back(row.text);
	}
	return texts;
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
TEST_CASE("[ScreenshotOverlayServer] A build with a text server runs all checks of the letters") {
	CHECK(has_text_server());
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

TEST_CASE("[ScreenshotOverlayServer] REQ-9: The letters are readable on every background") {
	OwnServer server;
	_set_eight_lines(server);
	for (const Ref<Image> &picture : { _make_picture(1280, 720, Color(1, 1, 1)), _make_picture(1280, 720, Color(0, 0, 0)), _make_noise(1280, 720) }) {
		const Ref<Image> image = picture->duplicate();
		if (!has_text_server()) {
			_check_no_overlay(server, image);
			continue;
		}
		REQUIRE(server->draw_overlay(image) == OK);

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
		// The box is at the bottom left with a margin of 8 pixels. Its lowest rows have no letters.
		const int y = 720 - 8 - 1;
		float brightest = 0.0;
		for (int x = 8; x < 100; x++) {
			const Color color = image->get_pixel(x, y);
			const Color before = picture->get_pixel(x, y);
			CHECK(Math::abs(color.r - before.r * 0.25f) < 0.01f);
			brightest = MAX(brightest, color.srgb_to_linear().get_luminance());
		}
		CHECK_MESSAGE(1.05f / (brightest + 0.05f) >= 7.0f, "The contrast of white letters.");
		CHECK_MESSAGE(_count_white_pixels(image, Rect2i(16, 540, 300, 160)) > 100, "The letters are white.");
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED
	}
}

TEST_CASE("[ScreenshotOverlayServer] REQ-10: The letters follow the size of the picture") {
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(1280, 720), 1.0) == 16);
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(720, 1280), 1.0) == 16);
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(1920, 1080), 1.0) == 24);
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(3840, 2160), 1.0) == 48);
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(320, 180), 1.0) == 8);
	CHECK(ScreenshotOverlayBox::get_font_size(Size2i(320, 180), 0.5) == 8);

	OwnServer server;
	_set_eight_lines(server);
	for (const Size2i &size : { Size2i(320, 180), Size2i(180, 320), Size2i(1280, 720), Size2i(720, 1280), Size2i(3840, 2160), Size2i(96, 96), Size2i(4000, 96) }) {
		const Ref<Image> before = _make_picture(size.x, size.y, Color(0.3, 0.5, 0.2));
		const Ref<Image> image = before->duplicate();
		if (!has_text_server()) {
			_check_no_overlay(server, image);
			continue;
		}
		CHECK(server->draw_overlay(image) == OK);
		CHECK(image->get_size() == size);
		const Rect2i rect = _get_changed_rect(before, image);
		CHECK_MESSAGE(rect.has_area(), size);
		CHECK_MESSAGE(rect.size.y <= size.y * 2 / 3, size);
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
		CHECK_MESSAGE(_count_white_pixels(image, rect) > 10, size);
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED
	}
}

TEST_CASE("[ScreenshotOverlayServer] REQ-11: Four corners and the size of the letters") {
	OwnServer server;
	server->set_text("Farm\nForest");
	const Ref<Image> before = _make_noise(640, 720);
	Size2i size;
	for (int i = 0; i < 4; i++) {
		server->set_corner(Corner(i));
		const Ref<Image> image = before->duplicate();
		if (!has_text_server()) {
			_check_no_overlay(server, image);
			continue;
		}
		REQUIRE(server->draw_overlay(image) == OK);
		const Rect2i rect = _get_changed_rect(before, image);
		const int margin = 7; // 8 pixels for a shorter side of 720, here it is 640.
		const bool is_right = i == CORNER_TOP_RIGHT || i == CORNER_BOTTOM_RIGHT;
		const bool is_bottom = i == CORNER_BOTTOM_LEFT || i == CORNER_BOTTOM_RIGHT;
		CHECK((is_right ? 640 - rect.get_end().x : rect.position.x) == margin);
		CHECK((is_bottom ? 720 - rect.get_end().y : rect.position.y) == margin);
		size = rect.size;
	}
	server->set_text_scale(2.0);
	const Ref<Image> image = before->duplicate();
	if (!has_text_server()) {
		_check_no_overlay(server, image);
		return;
	}
	REQUIRE(server->draw_overlay(image) == OK);
	const Rect2i rect = _get_changed_rect(before, image);
	CHECK(rect.size.x > size.x * 3 / 2);
	CHECK(rect.size.y > size.y * 3 / 2);
}

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
TEST_CASE("[ScreenshotOverlayServer] REQ-12: Long lines go on in the next row, too many end with dots") {
	const Vector<String> eight_lines = { "Carrot Farm 1.4.2", "Truely 0.4.0, Godot 4.8-stable", "AMD Ryzen 7 7800X3D 8-Core Processor (16 threads)", "NVIDIA GeForce RTX 4070", "31.15 GiB memory", "2026-12-20 18:44:07", "Level: Forest", "Seed: 48151623" };
	const Size2i small_size(320, 180);
	const int small_font_size = ScreenshotOverlayBox::get_font_size(small_size, 1.0);
	CHECK_MESSAGE(_make_row_texts(eight_lines, small_font_size, false, ScreenshotOverlayBox::get_max_text_size(small_size, small_font_size)) == eight_lines, "Eight lines fit into 320 x 180.");

	const String quest = "Quest: Bring twelve carrots, three pumpkins and one bag of wheat to the trader";
	const Vector<String> wrapped = _make_row_texts({ quest, "Seed: 7" }, 16, false, Size2(200, 400));
	REQUIRE(wrapped.size() > 3);
	CHECK(wrapped[wrapped.size() - 1] == "Seed: 7");
	CHECK_MESSAGE(String(" ").join(wrapped) == quest + " Seed: 7", "No word is lost.");
	const String long_word = String("m").repeat(100);
	CHECK_MESSAGE(String("").join(_make_row_texts({ long_word }, 16, false, Size2(200, 4000))) == long_word, "A word without a space is broken, too.");
	CHECK(_make_row_texts({ "Note: a\nb", "", "c" }, 16, false, Size2(200, 400)) == Vector<String>({ "Note: a", "b", "", "c" }));

	Vector<String> many_lines;
	for (int i = 0; i < 100; i++) {
		many_lines.push_back("Chest " + itos(i));
	}
	const Vector<String> cut = _make_row_texts(many_lines, 16, false, Size2(200, 100));
	REQUIRE(cut.size() >= 3);
	CHECK(cut.size() <= 5);
	CHECK(cut[0] == "Chest 0");
	CHECK(cut[cut.size() - 1] == "Chest " + itos(cut.size() - 1) + " ...");
	const Vector<String> cut_word = _make_row_texts({ long_word }, 16, false, Size2(200, 60));
	CHECK_MESSAGE(cut_word[cut_word.size() - 1].ends_with("m ..."), "The dots fit into the row.");
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

TEST_CASE("[ScreenshotOverlayServer] REQ-14 and REQ-21: A script draws on any picture, without a window") {
	OwnServer server;
	_set_eight_lines(server);
	CHECK_FALSE(server->is_enabled());
	const Ref<Image> before = _make_noise(640, 360);
	const Ref<Image> image = before->duplicate();
	if (!has_text_server()) {
		_check_no_overlay(server, image);
		_check_no_overlay(server, _make_picture(320, 180, Color(0, 0, 0, 0)));
		ERR_PRINT_OFF;
		CHECK(Error(int(server->call("draw_overlay", image))) == ERR_UNAVAILABLE);
		ERR_PRINT_ON;
		CHECK_FALSE(_get_changed_rect(before, image).has_area());
		return;
	}
	CHECK(Error(int(server->call("draw_overlay", image))) == OK);
	CHECK(_get_changed_rect(before, image).has_area());

	const Ref<Image> second = image->duplicate();
	CHECK(server->draw_overlay(second) == OK);
	CHECK_MESSAGE(_get_changed_rect(image, second).has_area(), "Two calls draw two boxes.");

	server->line_remove_all();
	server->set_text("");
	const Ref<Image> clean = before->duplicate();
	CHECK_MESSAGE(server->draw_overlay(clean) == OK, "No line is no error.");
	CHECK_FALSE(_get_changed_rect(before, clean).has_area());

	const Ref<Image> transparent = _make_picture(320, 180, Color(0, 0, 0, 0));
	server->set_text("Farm");
	CHECK(server->draw_overlay(transparent) == OK);
	CHECK(Math::is_equal_approx(transparent->get_pixel(4, 180 - 4 - 1).a, 191.0f / 255.0f));
	CHECK(transparent->get_pixel(300, 10).a == 0.0f);
}

TEST_CASE("[ScreenshotOverlayServer] REQ-18: Letters of other languages") {
	OwnServer server;
	const Ref<Image> before = _make_picture(640, 360, Color(0, 0, 0));
	if (!has_text_server()) {
		for (const char *text : { "Grunberg", "Grünberg", "緑の丘 😀 🥕 مزرعة الجزر" }) {
			server->set_text(String::utf8(text));
			_check_no_overlay(server, before->duplicate());
		}
		return;
	}
	server->set_text("Grunberg");
	const Ref<Image> plain = before->duplicate();
	REQUIRE(server->draw_overlay(plain) == OK);
	server->set_text(String::utf8("Grünberg"));
	const Ref<Image> umlaut = before->duplicate();
	REQUIRE(server->draw_overlay(umlaut) == OK);
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
	CHECK(_get_changed_rect(plain, umlaut).has_area());
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

	// Which of these letters are there depends on the fonts of this computer.
	ErrorDetector detector;
	server->set_text(String::utf8("緑の丘 😀 🥕 مزرعة الجزر"));
	CHECK(server->draw_overlay(before->duplicate()) == OK);
	CHECK_FALSE(detector.has_error);

	if (TS->has_feature(TextServer::FEATURE_BIDI_LAYOUT)) {
		const LocalVector<ScreenshotOverlayBox::Row> rows = ScreenshotOverlayBox::make_rows({ String::utf8("مزرعة Carrots Carrots Carrots Carrots") }, make_built_in_font(), 16, false, Size2(100, 400));
		REQUIRE(rows.size() > 1);
		CHECK_MESSAGE(rows[rows.size() - 1].line->get_inferred_direction() == TextServer::DIRECTION_RTL, "Every row has the direction of its line.");
	}
}

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
static int _count_red_pixels(const Ref<Image> &p_image) {
	int count = 0;
	for (int y = 0; y < p_image->get_height(); y++) {
		for (int x = 0; x < p_image->get_width(); x++) {
			const Color color = p_image->get_pixel(x, y);
			count += color.r > 0.9f && color.g < 0.1f;
		}
	}
	return count;
}

TEST_CASE("[ScreenshotOverlayServer] REQ-18: Letters of a second font and colored letters are in the picture") {
#ifdef TOOLS_ENABLED
	if (TS->has_feature(TextServer::FEATURE_FONT_DYNAMIC)) {
		struct Letters {
			const char *text;
			const unsigned char *data;
			int size;
		};
		const Letters all_letters[] = {
			{ "山丘", _font_DroidSansFallback, _font_DroidSansFallback_size },
			{ "ราห", _font_NotoSansThai_Regular, _font_NotoSansThai_Regular_size },
			{ "مزرعة", _font_Vazirmatn_Regular, _font_Vazirmatn_Regular_size },
		};
		for (const Letters &letters : all_letters) {
			Ref<FontFile> second_font;
			second_font.instantiate();
			second_font->set_data_ptr(letters.data, letters.size);
			second_font->set_allow_system_fallback(false);
			const Ref<FontFile> font = make_built_in_font();
			REQUIRE(font.is_valid());
			font->set_allow_system_fallback(false); // The fonts of this computer do not count.
			const Vector<String> lines = { String::utf8(letters.text) };

			const Ref<Image> without = _make_picture(640, 360, Color(0, 0, 0));
			ScreenshotOverlayBox::draw(without, lines, font, 4.0, false, CORNER_TOP_LEFT);
			CHECK_MESSAGE(_count_white_pixels(without, Rect2i(0, 0, 640, 360)) == 0, "The built-in font does not have them.");

			TypedArray<Font> fallbacks;
			fallbacks.push_back(second_font);
			font->set_fallbacks(fallbacks);
			const Ref<Image> with = _make_picture(640, 360, Color(0, 0, 0));
			ScreenshotOverlayBox::draw(with, lines, font, 4.0, false, CORNER_TOP_LEFT);
			CHECK_MESSAGE(_count_white_pixels(with, Rect2i(0, 0, 640, 360)) > 50, lines[0]);
		}
	}
#endif // TOOLS_ENABLED

	// A font made of images, with one red letter of 16 x 16 pixels.
	const Vector2i size(16, 0);
	const int64_t letter = 'X';
	Ref<FontFile> image_font;
	image_font.instantiate();
	image_font->set_fixed_size(size.x);
	image_font->set_allow_system_fallback(false);
	image_font->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_DISABLED);
	image_font->set_texture_image(0, size, 0, _make_picture(16, 16, Color(1, 0, 0)));
	image_font->set_glyph_advance(0, size.x, letter, Vector2(16, 0));
	image_font->set_glyph_offset(0, size, letter, Vector2(0, -8));
	image_font->set_glyph_size(0, size, letter, Vector2(16, 16));
	image_font->set_glyph_uv_rect(0, size, letter, Rect2(0, 0, 16, 16));
	image_font->set_glyph_texture_idx(0, size, letter, 0);
	image_font->set_cache_ascent(0, size.x, 8);
	image_font->set_cache_descent(0, size.x, 8);
	const Ref<Image> colored = _make_picture(1280, 720, Color(0, 0, 0));
	ScreenshotOverlayBox::draw(colored, { "XX" }, image_font, 1.0, false, CORNER_TOP_LEFT);
	CHECK_MESSAGE(_count_red_pixels(colored) == 2 * 16 * 16, "Colored letters keep their colors.");
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

TEST_CASE("[ScreenshotOverlayServer] REQ-19: Size, format, mipmaps and HDR colors stay") {
	OwnServer server;
	server->set_text("Farm");
	for (const Image::Format format : { Image::FORMAT_L8, Image::FORMAT_RGB8, Image::FORMAT_RGBA8, Image::FORMAT_RGB565, Image::FORMAT_RGBAH, Image::FORMAT_RGBAF }) {
		Ref<Image> image = Image::create_empty(320, 180, false, format);
		image->fill(Color(1, 1, 1));
		if (!has_text_server()) {
			_check_no_overlay(server, image);
			continue;
		}
		CHECK_MESSAGE(server->draw_overlay(image) == OK, Image::get_format_name(format));
		CHECK_MESSAGE(image->get_format() == format, Image::get_format_name(format));
		CHECK(image->get_size() == Size2i(320, 180));
		CHECK_MESSAGE(image->get_pixel(4, 180 - 4 - 1).r < 0.3f, Image::get_format_name(format));
	}

	if (!has_text_server()) {
		Ref<Image> with_mipmaps = _make_picture(256, 256, Color(1, 1, 1));
		with_mipmaps->generate_mipmaps();
		_check_no_overlay(server, with_mipmaps);
		return;
	}

	Ref<Image> bright = Image::create_empty(320, 180, false, Image::FORMAT_RGBAF);
	bright->fill(Color(4, 4, 4));
	REQUIRE(server->draw_overlay(bright) == OK);
	CHECK_MESSAGE(bright->get_pixel(300, 10).r == 4.0f, "Only the pixels below the box lose what is brighter than white.");

	Ref<Image> image = _make_picture(256, 256, Color(1, 1, 1));
	image->generate_mipmaps();
	const int mipmap_count = image->get_mipmap_count();
	REQUIRE(server->draw_overlay(image) == OK);
	CHECK(image->get_mipmap_count() == mipmap_count);
	CHECK_MESSAGE(image->get_image_from_mipmap(1)->get_pixel(3, 128 - 4).r < 0.9f, "The mipmaps show the box, too.");
}

TEST_CASE("[ScreenshotOverlayServer] REQ-20: Wrong pictures give an error and stay as they were") {
	OwnServer server;
	server->set_text("Farm");
	const Ref<Image> before = _make_noise(95, 300);
	const Ref<Image> small = before->duplicate();
	ERR_PRINT_OFF;
	CHECK(server->draw_overlay(Ref<Image>()) == ERR_INVALID_PARAMETER);
	CHECK(server->draw_overlay(memnew(Image)) == ERR_INVALID_PARAMETER);
	CHECK(server->draw_overlay(Image::create_empty(128, 128, false, Image::FORMAT_DXT1)) == ERR_UNAVAILABLE);
	CHECK(server->draw_overlay(small) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;
	CHECK_FALSE(_get_changed_rect(before, small).has_area());
}

#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
TEST_CASE("[ScreenshotOverlayServer] REQ-24: One line from left to right") {
	const Vector<String> values = { "Carrot Farm 1.4.2", "", "NVIDIA GeForce RTX 4070", "2026-12-20 18:44:07", "Level: Forest" };
	CHECK(_make_row_texts(values, 16, true, Size2(1248, 464)) == Vector<String>({ "Carrot Farm 1.4.2 | NVIDIA GeForce RTX 4070 | 2026-12-20 18:44:07 | Level: Forest" }));

	const Vector<String> rows = _make_row_texts(values, 16, true, Size2(360, 464));
	CHECK(rows.size() > 1);
	CHECK_MESSAGE(String(" | ").join(rows) == "Carrot Farm 1.4.2 | NVIDIA GeForce RTX 4070 | 2026-12-20 18:44:07 | Level: Forest", "A new row starts between two values.");
	CHECK_MESSAGE(_make_row_texts({ "One two three four five six" }, 16, true, Size2(100, 464)).size() > 1, "A value that is too long alone goes on in the next row.");

	Vector<String> many_values;
	for (int i = 0; i < 1000; i++) {
		many_values.push_back("Chest " + itos(i));
	}
	const Vector<String> cut = _make_row_texts(many_values, 16, true, Size2(300, 100));
	CHECK(cut.size() <= 5);
	CHECK(cut[cut.size() - 1].ends_with(" ..."));

	OwnServer server;
	_set_eight_lines(server);
	const Ref<Image> before = _make_noise(1280, 720);
	const Ref<Image> box = before->duplicate();
	const Ref<Image> line = before->duplicate();
	REQUIRE(server->draw_overlay(box) == OK);
	server->set_layout(ScreenshotOverlayServer::LAYOUT_LINE);
	REQUIRE(server->draw_overlay(line) == OK);
	const Rect2i box_rect = _get_changed_rect(before, box);
	const Rect2i line_rect = _get_changed_rect(before, line);
	CHECK(line_rect.size.x > box_rect.size.x);
	CHECK(line_rect.size.y < box_rect.size.y);
}
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED

// A scene with a script that asks for values and takes a screenshot, as early as a script can.
class TestScreenshotOverlayRoot : public Control {
	GDCLASS(TestScreenshotOverlayRoot, Control);

public:
	static inline OwnServer *server = nullptr;
	static inline Ref<Image> nested_image;
	static inline String seen_position;
	static inline String seen_unknown;

	TestScreenshotOverlayRoot() {
		if (server) {
			seen_position = (*server)->get_value("Position");
			seen_unknown = (*server)->get_value("Levelx");
			if (nested_image.is_valid()) {
				CHECK((*server)->draw_overlay(nested_image) == OK);
			}
		}
	}
};

static Ref<PackedScene> _pack_scene(Node *p_root) {
	Ref<PackedScene> scene;
	scene.instantiate();
	p_root->set_name("Overlay");
	CHECK(scene->pack(p_root) == OK);
	memdelete(p_root);
	return scene;
}

// Draws and tells whether there was a message.
static bool _draw_with_message(const OwnServer &p_server, const Ref<Image> &p_image) {
	ErrorDetector detector;
	ERR_PRINT_OFF;
	CHECK(p_server->draw_overlay(p_image) == OK);
	ERR_PRINT_ON;
	return detector.has_error;
}

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-26: A scene gets all values, with and without a script") {
	CHECK(ScreenshotOverlayScene::get_scene_size(Size2i(1280, 720)) == Size2i(1280, 720));
	CHECK(ScreenshotOverlayScene::get_scene_size(Size2i(3840, 2160)) == Size2i(1280, 720));
	CHECK(ScreenshotOverlayScene::get_scene_size(Size2i(320, 180)) == Size2i(1280, 720));
	CHECK(ScreenshotOverlayScene::get_scene_size(Size2i(1080, 1920)) == Size2i(720, 1280));

	SUBCASE("Placeholders") {
		ScreenshotOverlayServer::Values values = _make_values();
		values.lines["Mood"] = "[happy]";
		Control *root = memnew(Control);
		Label *label = memnew(Label);
		label->set_text("{project} {version}, {gpu}\n{Level}, {Levelx}\n{cpu}\n{lines}");
		root->add_child(label);
#ifndef ADVANCED_GUI_DISABLED
		RichTextLabel *rich_label = memnew(RichTextLabel);
		rich_label->set_use_bbcode(true);
		rich_label->set_text("[b]{Level}[/b] {Mood}");
		label->add_child(rich_label);
#endif // ADVANCED_GUI_DISABLED
		Label *plain_label = memnew(Label);
		plain_label->set_text("No value");
		root->add_child(plain_label);

		ScreenshotOverlayScene::fill_texts(root, values);
		CHECK(label->get_text() == "Farm, Card\nForest, {Levelx}\nLevel: Forest\ngpu: Line\nMood: [happy]");
#ifndef ADVANCED_GUI_DISABLED
		CHECK_MESSAGE(rich_label->get_text() == "[b]Forest[/b] [lb]happy]", "A value is no tag.");
		CHECK(rich_label->get_parsed_text() == "Forest [happy]");
#endif // ADVANCED_GUI_DISABLED
		CHECK(plain_label->get_text() == "No value");
		memdelete(root);
	}

	SUBCASE("A script asks for the values of the picture") {
		GDREGISTER_CLASS(TestScreenshotOverlayRoot);
		OwnServer server;
		server->set_text("Farm");
		Player player;
		server->line_set("Position", callable_mp(&player, &Player::ask));
		server->set_scene(_pack_scene(memnew(TestScreenshotOverlayRoot)));
		if (!has_text_server()) {
			_check_no_overlay(server, _make_picture(320, 180, Color(1, 1, 1)));
			CHECK_MESSAGE(player.calls == 0, "Without an overlay, no line is asked.");
			CHECK(server->get_value("Position") == "(3.0, 4.0)");
			CHECK(player.calls == 1);
			return;
		}

		TestScreenshotOverlayRoot::server = &server;
		TestScreenshotOverlayRoot::nested_image = _make_picture(320, 180, Color(1, 1, 1));
		_draw_with_message(server, _make_picture(320, 180, Color(1, 1, 1)));
		CHECK(TestScreenshotOverlayRoot::seen_position == "(3.0, 4.0)");
		CHECK(TestScreenshotOverlayRoot::seen_unknown.is_empty());
		CHECK_MESSAGE(TestScreenshotOverlayRoot::nested_image->get_pixel(4, 180 - 4 - 1).r < 0.3f, "A picture that the scene takes itself gets the box.");
		TestScreenshotOverlayRoot::nested_image.unref();
		player.calls = 0;
		_draw_with_message(server, _make_picture(320, 180, Color(1, 1, 1)));
		CHECK_MESSAGE(player.calls == 1, "A line is asked once for each picture.");
		TestScreenshotOverlayRoot::server = nullptr;
		CHECK_MESSAGE(server->get_value("Position") == "(3.0, 4.0)", "Afterwards, the line is asked again.");
		CHECK(player.calls == 2);
	}
}

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-28: A scene that cannot be drawn gives one message, then the box") {
	OwnServer server;
	_set_eight_lines(server);
	const Ref<Image> before = _make_noise(640, 360);
	const Ref<Image> box = before->duplicate();
	const bool has_letters = has_text_server();
	if (has_letters) {
		REQUIRE(server->draw_overlay(box) == OK);
	} else {
		_check_no_overlay(server, box);
	}

	SUBCASE("No window, wrong root, empty scene") {
		Ref<PackedScene> empty_scene;
		empty_scene.instantiate();
		// The unit tests have no window, so the first two are right, but cannot be drawn.
		for (const Ref<PackedScene> &scene : { _pack_scene(memnew(Control)), _pack_scene(memnew(Node2D)), _pack_scene(memnew(Node)), empty_scene }) {
			server->set_scene(scene);
			if (!has_letters) { // The scene is not tried, so its message would be wrong.
				_check_no_overlay(server, before->duplicate());
				continue;
			}
			for (int i = 0; i < 3; i++) {
				const Ref<Image> image = before->duplicate();
				CHECK_MESSAGE(_draw_with_message(server, image) == (i == 0), "One message, not one for each picture.");
				CHECK_MESSAGE(image->get_data() == box->get_data(), "The picture has the box.");
			}
		}
		server->set_scene(Ref<PackedScene>());
		if (has_letters) {
			CHECK_FALSE(_draw_with_message(server, before->duplicate()));
		}
	}

	SUBCASE("The file of the project setting is missing") {
		const ScopedSetting setting("display/screenshots/overlay/scene", "res://missing_overlay.tscn");
		OwnServer own_server;
		_set_eight_lines(own_server);
		const Ref<Image> image = before->duplicate();
		if (has_letters) {
			CHECK(_draw_with_message(own_server, image));
			CHECK(image->get_data() == box->get_data());
			CHECK_FALSE(_draw_with_message(own_server, before->duplicate()));
		} else {
			_check_no_overlay(own_server, image);
		}
		CHECK(own_server->get_scene().is_null());
	}

	SUBCASE("REQ-14, REQ-20 and REQ-21 with a scene") {
		server->set_scene(_pack_scene(memnew(Control)));
		CHECK_FALSE(server->is_enabled());
		const Ref<Image> small = _make_noise(95, 300);
		ERR_PRINT_OFF;
		CHECK(server->draw_overlay(Ref<Image>()) == ERR_INVALID_PARAMETER);
		CHECK(server->draw_overlay(Image::create_empty(128, 128, false, Image::FORMAT_DXT1)) == ERR_UNAVAILABLE);
		CHECK(server->draw_overlay(small) == ERR_UNAVAILABLE);
		ERR_PRINT_ON;
		CHECK(small->get_data() == _make_noise(95, 300)->get_data());
		const Ref<Image> image = before->duplicate();
		if (has_letters) {
			_draw_with_message(server, image);
			CHECK_MESSAGE(_get_changed_rect(before, image).has_area(), "By hand, without a window, and the switch is off.");
		} else {
			_check_no_overlay(server, image);
		}
	}

	SUBCASE("REQ-8: Saving by hand stays clean with a scene") {
		server->set_scene(_pack_scene(memnew(Control)));
		server->set_enabled(true);
		if (Image::save_png_func) {
			const String path = TestUtils::get_temp_path("screenshot_overlay_clean.png");
			const Ref<Image> image = before->duplicate();
			CHECK(ScreenshotServer::get_singleton()->save_screenshot(image, path) == path);
			CHECK(image->get_data() == before->get_data());
			DirAccess::remove_absolute(path);
		}
	}
}

// Looks around when it is ready inside of the hidden viewport.
class TestScreenshotHiddenRoot : public Control {
	GDCLASS(TestScreenshotHiddenRoot, Control);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_READY) {
			ready_count++;
			seen_window = get_window();
			seen_viewport_has_parent = get_viewport()->get_parent() != nullptr;
			seen_size = get_size();
			seen_auto_translate = can_auto_translate();
			callable_mp(this, &TestScreenshotHiddenRoot::_do_later).call_deferred();
		}
	}
	void _do_later() { deferred_count++; }

public:
	static inline int ready_count = 0;
	static inline int deferred_count = 0;
	static inline int added_count = 0;
	static inline Window *seen_window = nullptr;
	static inline bool seen_viewport_has_parent = true;
	static inline Size2 seen_size;
	static inline bool seen_auto_translate = false;

	static void count_added(Node *p_node) {
		added_count += Object::cast_to<TestScreenshotHiddenRoot>(p_node) != nullptr;
	}
};

// The unit tests have no graphics card, so there is no picture. Everything before that is the same as in a game.
static String _draw_hidden(const Ref<Image> &p_image, Node *p_root) {
	MessageRecorder recorder;
	ERR_PRINT_OFF;
	CHECK_FALSE_MESSAGE(ScreenshotOverlayScene::draw(p_image, p_root), "No graphics card, no picture.");
	ERR_PRINT_ON;
	return recorder.messages;
}

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-25: The scene lives in a hidden viewport without a message") {
	GDREGISTER_CLASS(TestScreenshotHiddenRoot);
	SceneTree *tree = SceneTree::get_singleton();
	const int node_count = tree->get_node_count();
	tree->connect("node_added", callable_mp_static(&TestScreenshotHiddenRoot::count_added));
	const Ref<Image> before = _make_noise(640, 360);

	for (const bool is_translated : { true, false }) {
		tree->get_root()->set_auto_translate_mode(is_translated ? Node::AUTO_TRANSLATE_MODE_ALWAYS : Node::AUTO_TRANSLATE_MODE_DISABLED);
		TestScreenshotHiddenRoot::ready_count = 0;
		TestScreenshotHiddenRoot::deferred_count = 0;
		TestScreenshotHiddenRoot::added_count = 0;
		TestScreenshotHiddenRoot *root = memnew(TestScreenshotHiddenRoot);
		const ObjectID root_id = root->get_instance_id();
		const Ref<Image> image = before->duplicate();
		const String messages = _draw_hidden(image, root);

		CHECK_MESSAGE(!messages.contains("root node"), messages);
		CHECK(TestScreenshotHiddenRoot::ready_count == 1);
		CHECK_MESSAGE(TestScreenshotHiddenRoot::deferred_count == 1, "What the scene puts off is done in the same call.");
		CHECK_MESSAGE(TestScreenshotHiddenRoot::added_count == 1, "LocalizedText finds the nodes of the scene by this signal.");
		CHECK(TestScreenshotHiddenRoot::seen_window == tree->get_root());
		CHECK_FALSE(TestScreenshotHiddenRoot::seen_viewport_has_parent);
		CHECK(TestScreenshotHiddenRoot::seen_size == Size2(1280, 720));
		CHECK_MESSAGE(TestScreenshotHiddenRoot::seen_auto_translate == is_translated, "As the root window of the game.");
		CHECK_MESSAGE(ObjectDB::get_instance(root_id) == nullptr, "The scene is freed.");
		CHECK(tree->get_node_count() == node_count);
		CHECK_MESSAGE(image->get_data() == before->get_data(), "Without a picture of the scene, nothing is changed.");
	}
	tree->disconnect("node_added", callable_mp_static(&TestScreenshotHiddenRoot::count_added));
	TestScreenshotHiddenRoot::seen_window = nullptr;
}

// Making a viewport active that already is gives an error. That is the only way to ask.
static bool _is_viewport_active(const Viewport *p_viewport) {
	ErrorDetector detector;
	RenderingServer::get_singleton()->viewport_set_active(p_viewport->get_viewport_rid(), true);
	return detector.has_error;
}

static SubViewport *probed_viewport = nullptr;
static SubViewport *freed_viewport = nullptr;
static bool was_active_while_drawing = false;

static void _probe_while_drawing() {
	was_active_while_drawing = _is_viewport_active(probed_viewport);
	memdelete(freed_viewport);
	freed_viewport = nullptr;
}

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-31: All viewports of the game rest while the scene is drawn") {
	Window *root_window = SceneTree::get_singleton()->get_root();
	probed_viewport = memnew(SubViewport);
	freed_viewport = memnew(SubViewport);
	root_window->add_child(probed_viewport);
	root_window->add_child(freed_viewport);
	Window *invisible_window = memnew(Window);
	invisible_window->set_visible(false);
	root_window->add_child(invisible_window);

	was_active_while_drawing = true;
	RenderingServer::get_singleton()->request_frame_drawn_callback(callable_mp_static(&_probe_while_drawing));
	const String messages = _draw_hidden(_make_noise(320, 180), memnew(Control));
	CHECK_FALSE(was_active_while_drawing);
	CHECK_MESSAGE(freed_viewport == nullptr, "The method was called.");
	CHECK_MESSAGE(!messages.contains("viewport"), messages);

	ERR_PRINT_OFF;
	CHECK_MESSAGE(_is_viewport_active(probed_viewport), "Afterwards, it goes on.");
	CHECK(_is_viewport_active(root_window) == root_window->is_visible());
	CHECK_FALSE_MESSAGE(_is_viewport_active(invisible_window), "What did not draw before does not draw now.");
	ERR_PRINT_ON;
	RenderingServer::get_singleton()->viewport_set_active(invisible_window->get_viewport_rid(), false);

	memdelete(invisible_window);
	memdelete(probed_viewport);
	probed_viewport = nullptr;
}

static int drawing_calls = 0;
static int next_calls = 0;

static void _count_next_call() {
	next_calls++;
}

static void _draw_while_drawing() {
	drawing_calls++;
	if (drawing_calls == 1) { // As a screenshot with a scene does.
		RenderingServer::get_singleton()->draw(false);
		RenderingServer::get_singleton()->request_frame_drawn_callback(callable_mp_static(&_count_next_call));
	}
}

TEST_CASE("[SceneTree][ScreenshotOverlayServer] REQ-25: A picture that is taken when a frame is drawn calls each method once") {
	drawing_calls = 0;
	next_calls = 0;
	RenderingServer::get_singleton()->request_frame_drawn_callback(callable_mp_static(&_draw_while_drawing));
	RenderingServer::get_singleton()->draw(false);
	CHECK(drawing_calls == 1);
	CHECK_MESSAGE(next_calls == 1, "A method that waits is not lost.");
	RenderingServer::get_singleton()->draw(false);
	CHECK(drawing_calls == 1);
	CHECK(next_calls == 1);
}

} // namespace TestScreenshotOverlayServer
