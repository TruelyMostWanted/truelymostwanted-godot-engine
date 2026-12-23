/**************************************************************************/
/*  screenshot_overlay_server.h                                           */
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

#include "core/math/math_defs.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "scene/resources/packed_scene.h"

class Font;
class Image;

// Info lines for saved pictures (#959), such as version, graphics card and level. The start values are the project
// settings `display/screenshots/overlay/*`. Main thread only, because a line can call a method of the game.
class ScreenshotOverlayServer : public Object {
	GDCLASS(ScreenshotOverlayServer, Object);

public:
	enum Layout {
		LAYOUT_BOX,
		LAYOUT_LINE,
		LAYOUT_MAX,
	};

	// All values of one picture, from one clock reading. An empty text is a value that is not shown.
	struct Values {
		HashMap<String, String> engine; // Placeholder without braces -> value.
		HashMap<String, String> lines; // Name of a line of the game -> value, in the order in which they were added.
	};

private:
	static ScreenshotOverlayServer *singleton;

	struct ScreenshotOverlayLine {
		String name;
		Variant value; // String, or the Callable that gives the text.
	};

	String text;
	Ref<PackedScene> scene;
	LocalVector<ScreenshotOverlayLine> lines;
	float text_scale = 1.0;
	Layout layout = LAYOUT_BOX;
	Corner corner = CORNER_BOTTOM_LEFT;
	bool enabled = false;

	String scene_path; // From the project settings, until the scene is loaded for the first picture.
	HashMap<String, String> system_values; // Read once: system, processor, graphics card, memory.
	Ref<Font> font; // The built-in one, from the first picture on.
	const Values *picture_values = nullptr; // While a scene is drawn, `get_value()` gives the values of its picture.
	String broken_scene_path; // The scene of the project settings, if it could not be loaded.
	uint32_t told_messages = 0; // Bits of `SceneMessage`, until another scene is set.
	bool collecting = false; // A method of the game runs for a line.

	// One of each kind is enough, not one for every picture.
	enum SceneMessage {
		SCENE_MESSAGE_MISSING,
		SCENE_MESSAGE_BROKEN,
		SCENE_MESSAGE_WRONG_ROOT,
		SCENE_MESSAGE_NO_WINDOW,
		SCENE_MESSAGE_TOO_LARGE,
		SCENE_MESSAGE_NESTED,
		SCENE_MESSAGE_NOT_DRAWN,
	};
	bool _is_first(SceneMessage p_message);
	void _load_scene();

	int _find_line(const String &p_name) const;
	void _read_system_values();
	String _call_line(const String &p_name, const Callable &p_callable, bool &r_is_gone) const;
	Ref<Font> _get_font();
	Values _collect_values(double p_unix_time, const String &p_only = String());

protected:
	static void _bind_methods();

public:
	static ScreenshotOverlayServer *get_singleton();

	void set_enabled(bool p_enabled);
	bool is_enabled() const;
	void set_text(const String &p_text);
	String get_text() const;
	void set_layout(Layout p_layout);
	Layout get_layout() const;
	void set_corner(Corner p_corner);
	Corner get_corner() const;
	void set_text_scale(float p_text_scale);
	float get_text_scale() const;
	void set_scene(const Ref<PackedScene> &p_scene);
	Ref<PackedScene> get_scene();

	void line_set(const String &p_name, const Variant &p_value);
	void line_remove(const String &p_name);
	void line_remove_all();

	String get_value(const String &p_name) const;
	String make_overlay_text();
	Error draw_overlay(const Ref<Image> &p_image);
	// With the time of the file name, so that picture and name show the same second.
	Error draw_overlay(const Ref<Image> &p_image, double p_unix_time);

	// The version of the system without what can name a person: the build of Android, and every version with `@` or `/`.
	static String make_system_name(const String &p_system, const String &p_version, const String &p_session);
	// Every line of `p_text` with its placeholders filled. A line whose values are all empty is left out. With
	// `p_for_scene`, `{lines}` and the names of the lines of the game are placeholders, too.
	static Vector<String> fill_placeholders(const String &p_text, const Values &p_values, bool p_for_scene = false);
	// The lines of the game as "name: value", without the empty ones.
	static Vector<String> make_game_lines(const Values &p_values);

	// Releases font, methods and scene of the game while the script languages still exist.
	void finish();

	ScreenshotOverlayServer();
	~ScreenshotOverlayServer();
};

VARIANT_ENUM_CAST(ScreenshotOverlayServer::Layout);
