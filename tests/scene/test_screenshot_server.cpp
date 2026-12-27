/**************************************************************************/
/*  test_screenshot_server.cpp                                            */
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

TEST_FORCE_LINK(test_screenshot_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "scene/main/screenshot_overlay_server.h"
#include "scene/main/screenshot_server.h"
#include "tests/scene/test_screenshot_overlay_tools.h"
#include "tests/test_utils.h"

namespace TestScreenshotServer {

using TestScreenshotOverlay::has_text_server;
using TestScreenshotOverlay::MessageRecorder;

TEST_CASE("[ScreenshotServer] Singleton and settings") {
	CHECK(ScreenshotServer::get_singleton() != nullptr);
	CHECK(Engine::get_singleton()->has_singleton("ScreenshotServer"));
	CHECK(String(GLOBAL_GET("display/screenshots/folder")) == "user://screenshots");
	CHECK(String(GLOBAL_GET("display/screenshots/format")) == "png");
}

TEST_CASE("[ScreenshotServer] File name pattern") {
	Dictionary datetime;
	datetime["year"] = 2026;
	datetime["month"] = 11;
	datetime["day"] = 5;
	datetime["hour"] = 7;
	datetime["minute"] = 3;
	datetime["second"] = 9;
	CHECK(ScreenshotServer::format_file_name("Screenshot {year}-{month}-{day} {hour}-{minute}-{second}", datetime, 42, 1790000000, "Game") == "Screenshot 2026-11-05 07-03-09");
	CHECK(ScreenshotServer::format_file_name("{project}_{unix}_{millisecond}", datetime, 42, 1790000000, "Game") == "Game_1790000000_042");
	// Characters that are invalid in file names become '-'.
	CHECK(ScreenshotServer::format_file_name("{hour}:{minute}:{second} a/b?", datetime, 0, 0, "") == "07-03-09 a-b-");
	CHECK(ScreenshotServer::format_file_name("   ", datetime, 0, 0, "") == "Screenshot");
}

TEST_CASE("[ScreenshotServer] Saving in every format, never overwriting") {
	ScreenshotServer *server = ScreenshotServer::get_singleton();
	Ref<Image> image = Image::create_empty(16, 8, false, Image::FORMAT_RGBA8);
	image->fill(Color(0.2, 0.6, 1.0));

	const String folder = TestUtils::get_temp_path("screenshots_test");
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	for (const char *extension : { "png", "jpg", "webp" }) {
		// Minimal builds (e.g. without the jpg or webp module) cannot save every format.
		const bool available = (String(extension) == "png" && Image::save_png_func) ||
				(String(extension) == "jpg" && Image::save_jpg_func) ||
				(String(extension) == "webp" && Image::save_webp_func);
		if (!available) {
			continue;
		}
		const String path = folder.path_join(String("shot.") + extension);
		if (FileAccess::exists(path)) {
			dir->remove(path);
		}
		CHECK(server->save_screenshot(image, path) == path);
		CHECK(FileAccess::exists(path));
		Ref<Image> loaded = Image::load_from_file(path);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_size() == Vector2i(16, 8));
	}

	ERR_PRINT_OFF;
	CHECK(server->save_screenshot(image, folder.path_join("shot.bmp2")).is_empty());
	CHECK(server->save_screenshot(Ref<Image>(), folder.path_join("shot.png")).is_empty());
	ERR_PRINT_ON;

	// Generated paths come from the settings and are unique.
	const Variant old_folder = GLOBAL_GET("display/screenshots/folder");
	ProjectSettings::get_singleton()->set_setting("display/screenshots/folder", folder.path_join("auto"));
	ProjectSettings::get_singleton()->set_setting("display/screenshots/file_name", "same name");
	const String first = server->save_screenshot(image);
	const String second = server->save_screenshot(image);
	CHECK(first.ends_with("same name.png"));
	CHECK(second.ends_with("same name (2).png"));
	CHECK(FileAccess::exists(first));
	CHECK(FileAccess::exists(second));
	CHECK(ScreenshotServer::make_unique_path(first) == folder.path_join("auto").path_join("same name (3).png"));
	dir->remove(first);
	dir->remove(second);
	ProjectSettings::get_singleton()->set_setting("display/screenshots/folder", old_folder);
	ProjectSettings::get_singleton()->set_setting("display/screenshots/file_name", "Screenshot {year}-{month}-{day} {hour}-{minute}-{second}");
}

// Headless there is no picture of a viewport: the check with a window is in the test project (screenshots, scenes/hdr_*.tscn).
TEST_CASE("[ScreenshotServer] A picture with HDR 2D is saved with the colors of the screen") {
	const Color screen_color(0.5, 0.25, 0.75);
	const String folder = TestUtils::get_temp_path("screenshots_hdr_test");
	for (const Image::Format format : { Image::FORMAT_RGBAH, Image::FORMAT_RGBH }) {
		const Ref<Image> image = Image::create_empty(16, 8, false, format);
		image->fill(screen_color.srgb_to_linear());
		ScreenshotServer::convert_to_screen_colors(image, true);
		for (const char *extension : { "png", "jpg", "webp" }) {
			const bool available = (String(extension) == "png" && Image::save_png_func) ||
					(String(extension) == "jpg" && Image::save_jpg_func) ||
					(String(extension) == "webp" && Image::save_webp_func);
			if (!available) {
				continue;
			}
			const String path = folder.path_join(String("hdr.") + extension);
			REQUIRE(ScreenshotServer::get_singleton()->save_screenshot(image, path) == path);
			const Ref<Image> loaded = Image::load_from_file(path);
			DirAccess::remove_absolute(path);
			REQUIRE(loaded.is_valid());
			const Color color = loaded->get_pixel(8, 4);
			CHECK_MESSAGE(color.r == doctest::Approx(screen_color.r).epsilon(0.03), extension);
			CHECK_MESSAGE(color.g == doctest::Approx(screen_color.g).epsilon(0.03), extension);
			CHECK_MESSAGE(color.b == doctest::Approx(screen_color.b).epsilon(0.03), extension);
		}
	}
}

TEST_CASE("[ScreenshotServer] A picture without HDR 2D keeps its colors") {
	const Ref<Image> image = Image::create_empty(16, 8, false, Image::FORMAT_RGBA8);
	image->fill(Color(0.5, 0.25, 0.75));
	const Vector<uint8_t> data = image->get_data();
	ScreenshotServer::convert_to_screen_colors(image, false);
	CHECK(image->get_data() == data);
}

// Saves into a folder of its own, and sets the settings and the overlay back.
class ScopedOverlay {
	Variant old_folder = GLOBAL_GET("display/screenshots/folder");
	Variant old_file_name = GLOBAL_GET("display/screenshots/file_name");
	Variant old_format = GLOBAL_GET("display/screenshots/format");
	String old_text = ScreenshotOverlayServer::get_singleton()->get_text();
	Vector<String> paths;

public:
	ScopedOverlay(const String &p_text) {
		ProjectSettings::get_singleton()->set_setting("display/screenshots/folder", TestUtils::get_temp_path("screenshots_overlay_test"));
		ProjectSettings::get_singleton()->set_setting("display/screenshots/file_name", "{unix} {second} {millisecond}");
		ScreenshotOverlayServer::get_singleton()->set_enabled(true);
		ScreenshotOverlayServer::get_singleton()->set_text(p_text);
	}
	String save(const Ref<Image> &p_image, double p_unix_time) {
		const String path = ScreenshotServer::get_singleton()->save_taken_image(p_image, p_unix_time);
		if (!path.is_empty()) {
			paths.push_back(path);
		}
		return path;
	}
	// For a picture that gets lines. Without a text server, there is one message instead, and the picture is saved anyway.
	String save_with_lines(const Ref<Image> &p_image, double p_unix_time) {
		if (has_text_server()) {
			return save(p_image, p_unix_time);
		}
		MessageRecorder recorder;
		ERR_PRINT_OFF;
		const String path = save(p_image, p_unix_time);
		ERR_PRINT_ON;
		CHECK_MESSAGE(recorder.has_only_text_server_message(), recorder.messages);
		return path;
	}
	~ScopedOverlay() {
		for (const String &path : paths) {
			DirAccess::remove_absolute(path);
		}
		ProjectSettings::get_singleton()->set_setting("display/screenshots/folder", old_folder);
		ProjectSettings::get_singleton()->set_setting("display/screenshots/file_name", old_file_name);
		ProjectSettings::get_singleton()->set_setting("display/screenshots/format", old_format);
		ScreenshotOverlayServer::get_singleton()->set_enabled(false);
		ScreenshotOverlayServer::get_singleton()->set_text(old_text);
	}
};

static Ref<Image> _make_picture(int p_width, int p_height) {
	Ref<Image> image = Image::create_empty(p_width, p_height, false, Image::FORMAT_RGB8);
	image->fill(Color(0.2, 0.6, 1.0));
	return image;
}

static Ref<Image> saved_image;

static void _keep_saved_image(const String &p_path, const Ref<Image> &p_image) {
	saved_image = p_image;
}

TEST_CASE("[ScreenshotServer] REQ-1 and REQ-8: Only a picture that is taken gets the lines of the overlay") {
	if (!Image::save_png_func) {
		return;
	}
	const Ref<Image> clean = _make_picture(320, 180);
	ScopedOverlay overlay("Farm");
	ScreenshotServer *server = ScreenshotServer::get_singleton();

	const Callable keep = callable_mp_static(&_keep_saved_image);
	server->connect("screenshot_saved", keep);
	const Ref<Image> image = clean->duplicate();
	const String path = overlay.save_with_lines(image, 1793862189.0425);
	server->disconnect("screenshot_saved", keep);
	REQUIRE(!path.is_empty());
	const Ref<Image> loaded = Image::load_from_file(path);
	REQUIRE(loaded.is_valid());
	if (has_text_server()) {
		CHECK(loaded->get_data() != clean->get_data());
	} else {
		CHECK_MESSAGE(loaded->get_data() == clean->get_data(), "The picture stays as it was.");
	}
	CHECK_MESSAGE(saved_image == image, "The signal has the picture with the lines.");
	CHECK(saved_image->get_data() == loaded->get_data());
	saved_image.unref();

	// Capturing and saving in two calls stays clean.
	const String clean_path = path.get_base_dir().path_join("clean.png");
	const Ref<Image> by_hand = clean->duplicate();
	CHECK(server->save_screenshot(by_hand, clean_path) == clean_path);
	CHECK(Image::load_from_file(clean_path)->get_data() == clean->get_data());
	DirAccess::remove_absolute(clean_path);

	ScreenshotOverlayServer::get_singleton()->set_enabled(false);
	const String off_path = overlay.save(clean->duplicate(), 1793862190.0);
	CHECK_MESSAGE(Image::load_from_file(off_path)->get_data() == clean->get_data(), "Off: the file is as before.");
}

TEST_CASE("[ScreenshotServer] REQ-15: Picture and file name show the same time") {
	if (!Image::save_png_func) {
		return;
	}
	ScopedOverlay overlay("{unix} {second} {millisecond}");
	const double unix_time = 1793862189.0425;
	const String path = overlay.save_with_lines(_make_picture(320, 180), unix_time);
	CHECK(path.get_file() == "1793862189 09 042.png");
	CHECK_MESSAGE(overlay.save_with_lines(_make_picture(320, 180), unix_time).get_file() == "1793862189 09 042 (2).png", "Nothing is overwritten.");

	const Ref<Image> expected = _make_picture(320, 180);
	ScreenshotOverlayServer::get_singleton()->set_text("1793862189 09 042");
	if (has_text_server()) { // Otherwise the saved picture has no lines.
		REQUIRE(ScreenshotOverlayServer::get_singleton()->draw_overlay(expected) == OK);
	}
	CHECK(Image::load_from_file(path)->get_data() == expected->get_data());
}

TEST_CASE("[ScreenshotServer] REQ-19 and REQ-20: Lines in every format, a picture without lines is saved, too") {
	ScopedOverlay overlay("Farm");
	for (const char *format : { "png", "jpg", "webp" }) {
		const bool available = (String(format) == "png" && Image::save_png_func) ||
				(String(format) == "jpg" && Image::save_jpg_func) ||
				(String(format) == "webp" && Image::save_webp_func);
		if (!available) {
			continue;
		}
		ProjectSettings::get_singleton()->set_setting("display/screenshots/format", format);
		const String path = overlay.save_with_lines(_make_picture(320, 180), 1793862189.0);
		REQUIRE_MESSAGE(!path.is_empty(), format);
		CHECK(path.get_extension() == format);
		const Ref<Image> loaded = Image::load_from_file(path);
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_size() == Size2i(320, 180));
		if (has_text_server()) {
			CHECK_MESSAGE(loaded->get_pixel(6, 180 - 6).b < 0.5f, "The box is dark.");
		} else {
			CHECK_MESSAGE(loaded->get_pixel(6, 180 - 6).b > 0.9f, "The picture stays as it was.");
		}
		CHECK(loaded->get_pixel(300, 10).b > 0.9f);

		ERR_PRINT_OFF; // 64 x 64 is too small for text.
		const String small_path = overlay.save(_make_picture(64, 64), 1793862190.0);
		ERR_PRINT_ON;
		CHECK_MESSAGE(!small_path.is_empty(), format);
	}
}

} // namespace TestScreenshotServer
