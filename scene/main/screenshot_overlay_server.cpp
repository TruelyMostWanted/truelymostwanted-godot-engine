/**************************************************************************/
/*  screenshot_overlay_server.cpp                                         */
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

#include "screenshot_overlay_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/os/os.h"
#include "core/truely_version.h"
#include "core/variant/callable_bind.h"
#include "scene/main/node.h"
#include "scene/main/screenshot_overlay_box.h"
#include "scene/main/screenshot_overlay_scene.h"
#include "scene/main/screenshot_server.h"
#include "scene/resources/font.h"
#include "scene/theme/default_theme.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

static const char *SCREENSHOT_OVERLAY_DEFAULT_TEXT = "{project} {version}\n{engine}\n{cpu}\n{gpu}\n{ram}\n{year}-{month}-{day} {hour}:{minute}:{second}";

ScreenshotOverlayServer *ScreenshotOverlayServer::singleton = nullptr;

ScreenshotOverlayServer *ScreenshotOverlayServer::get_singleton() {
	return singleton;
}

void ScreenshotOverlayServer::set_enabled(bool p_enabled) {
	enabled = p_enabled;
}

bool ScreenshotOverlayServer::is_enabled() const {
	return enabled;
}

void ScreenshotOverlayServer::set_text(const String &p_text) {
	text = p_text;
}

String ScreenshotOverlayServer::get_text() const {
	return text;
}

void ScreenshotOverlayServer::set_layout(Layout p_layout) {
	ERR_FAIL_COND_MSG(int(p_layout) < 0 || int(p_layout) >= LAYOUT_MAX, vformat("The layout of the screenshot overlay must be 0 or 1, not %d. Nothing changed.", int(p_layout)));
	layout = p_layout;
}

ScreenshotOverlayServer::Layout ScreenshotOverlayServer::get_layout() const {
	return layout;
}

void ScreenshotOverlayServer::set_corner(Corner p_corner) {
	ERR_FAIL_COND_MSG(int(p_corner) < CORNER_TOP_LEFT || int(p_corner) > CORNER_BOTTOM_LEFT, vformat("The corner of the screenshot overlay must be between 0 and 3, not %d. Nothing changed.", int(p_corner)));
	corner = p_corner;
}

Corner ScreenshotOverlayServer::get_corner() const {
	return corner;
}

void ScreenshotOverlayServer::set_text_scale(float p_text_scale) {
	// Written so that NAN is refused, too.
	ERR_FAIL_COND_MSG(!(p_text_scale >= 0.5f && p_text_scale <= 4.0f), vformat("The text scale of the screenshot overlay must be between 0.5 and 4, not %s. Nothing changed.", String::num(p_text_scale, 3)));
	text_scale = p_text_scale;
}

float ScreenshotOverlayServer::get_text_scale() const {
	return text_scale;
}

void ScreenshotOverlayServer::set_scene(const Ref<PackedScene> &p_scene) {
	scene = p_scene;
	scene_path = String();
	broken_scene_path = String();
	told_messages = 0;
}

Ref<PackedScene> ScreenshotOverlayServer::get_scene() {
	_load_scene();
	return scene;
}

void ScreenshotOverlayServer::_load_scene() {
	if (scene_path.is_empty()) {
		return;
	}
	const String path = scene_path;
	scene_path = String(); // One try.
	if (ResourceLoader::exists(path)) {
		scene = ResourceLoader::load(path, "PackedScene");
	}
	if (scene.is_null()) {
		broken_scene_path = path;
	}
}

bool ScreenshotOverlayServer::_is_first(SceneMessage p_message) {
	const uint32_t bit = 1u << p_message;
	const bool is_first = (told_messages & bit) == 0;
	told_messages |= bit;
	return is_first;
}

int ScreenshotOverlayServer::_find_line(const String &p_name) const {
	for (uint32_t i = 0; i < lines.size(); i++) {
		if (lines[i].name == p_name) {
			return int(i);
		}
	}
	return -1;
}

void ScreenshotOverlayServer::line_set(const String &p_name, const Variant &p_value) {
	ERR_FAIL_COND_MSG(p_name.is_empty(), "A line of the screenshot overlay needs a name. Nothing changed.");
	// Only a method is kept as it is. Text instead of an object, so that a line keeps nothing of the game in memory.
	Variant value;
	if (p_value.get_type() == Variant::CALLABLE && !Callable(p_value).is_null()) {
		value = p_value;
	} else if (p_value.get_type() == Variant::NIL || p_value.get_type() == Variant::CALLABLE) {
		value = String();
	} else {
		value = p_value.stringify();
	}
	const int index = _find_line(p_name);
	if (index >= 0) {
		lines[index].value = value;
		return;
	}
	ScreenshotOverlayLine line;
	line.name = p_name;
	line.value = value;
	lines.push_back(line);
}

void ScreenshotOverlayServer::line_remove(const String &p_name) {
	const int index = _find_line(p_name);
	if (index >= 0) {
		lines.remove_at(index); // Keeps the order.
	}
}

void ScreenshotOverlayServer::line_remove_all() {
	lines.clear();
}

String ScreenshotOverlayServer::make_system_name(const String &p_system, const String &p_version, const String &p_session) {
	if (p_system == "Web") {
		return p_system; // The version would be the name of the browser.
	}
	String version = p_version;
	const int sdk = version.find("(SDK ");
	const int build = version.find(" build ");
	if (sdk >= 0 && build > sdk) { // Android: "14 (SDK 34 build ...)".
		version = version.substr(0, build) + ")";
	}
	String name = p_system;
	if (!version.is_empty() && !version.contains_char('@') && !version.contains_char('/')) {
		name += " " + version;
	}
	if (p_session == "wayland") {
		name += " on Wayland";
	} else if (p_session == "x11") {
		name += " on X11";
	}
	return name;
}

// The words are those of `EditorNode::_get_system_info()`.
void ScreenshotOverlayServer::_read_system_values() {
	OS *os = OS::get_singleton();
	String system = os->get_distribution_name();
	if (system.is_empty()) {
		system = os->get_name();
	}
	String session;
#ifdef LINUXBSD_ENABLED
	session = os->get_environment("XDG_SESSION_TYPE").to_lower();
#endif // LINUXBSD_ENABLED
	system_values["os"] = make_system_name(system, os->get_version_alias(), session);

	const String processor = os->get_processor_name();
	system_values["cpu"] = processor.is_empty() ? String() : vformat("%s (%d threads)", processor, os->get_processor_count());

	RenderingServer *rendering_server = RenderingServer::get_singleton();
	system_values["gpu"] = rendering_server ? rendering_server->get_video_adapter_name() : String();

	const int64_t memory = os->get_memory_info()["physical"];
	system_values["ram"] = memory > 0 ? vformat("%s memory", String::humanize_size(memory)) : String();
}

static String _get_overlay_renderer_name() {
	String driver = OS::get_singleton()->get_current_rendering_driver_name().to_lower();
	if (driver.is_empty() || driver == "dummy") {
		return String();
	}
	if (driver == "vulkan") {
		driver = "Vulkan";
	} else if (driver == "d3d12") {
		driver = "Direct3D 12";
	} else if (driver == "opengl3_angle") {
		driver = "OpenGL ES 3/ANGLE";
	} else if (driver == "opengl3_es") {
		driver = "OpenGL ES 3";
	} else if (driver == "opengl3") {
		driver = OS::get_singleton()->get_gles_over_gl() ? "OpenGL 3" : "OpenGL ES 3";
	} else if (driver == "metal") {
		driver = "Metal";
	}
	String method = OS::get_singleton()->get_current_rendering_method().to_lower();
	if (method == "forward_plus") {
		method = "Forward+";
	} else if (method == "mobile") {
		method = "Mobile";
	} else if (method == "gl_compatibility") {
		method = "Compatibility";
	}
	return method.is_empty() ? driver : vformat("%s (%s)", driver, method);
}

// How many arguments are missing in a call with `p_count`. A C++ method checks this only in builds with `DEBUG_ENABLED`; in
// a release template it reads the missing argument and crashes. Methods of scripts check it in every build.
static int get_missing_argument_count(const Callable &p_callable, int p_count) {
	if (p_callable.is_custom()) {
		CallableCustom *custom = p_callable.get_custom();
		if (CallableCustomBind *bound = dynamic_cast<CallableCustomBind *>(custom)) {
			return get_missing_argument_count(bound->get_callable(), p_count + bound->get_binds().size());
		}
		if (CallableCustomUnbind *unbound = dynamic_cast<CallableCustomUnbind *>(custom)) {
			return get_missing_argument_count(unbound->get_callable(), MAX(0, p_count - unbound->get_unbinds()));
		}
		return dynamic_cast<CallableCustomMethodPointerBase *>(custom) ? MAX(0, p_callable.get_argument_count() - p_count) : 0;
	}
	const Object *object = p_callable.get_object();
	const StringName method = p_callable.get_method();
	if (object == nullptr || (object->get_script_instance() && object->get_script_instance()->has_method(method))) {
		return 0;
	}
	const MethodBind *bind = ClassDB::get_method(object->get_class_name(), method);
	if (bind == nullptr || bind->is_vararg()) {
		return 0;
	}
	return MAX(0, bind->get_argument_count() - bind->get_default_argument_count() - p_count);
}

String ScreenshotOverlayServer::_call_line(const String &p_name, const Callable &p_callable, bool &r_is_gone) const {
	r_is_gone = !p_callable.is_valid() && p_callable.get_object() == nullptr; // A static method has no object, but is valid.
	if (r_is_gone) {
		return String();
	}
	Variant result;
	Callable::CallError error;
	const int missing_count = get_missing_argument_count(p_callable, 0);
	if (missing_count > 0) {
		error.error = Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		error.expected = missing_count;
	} else {
		p_callable.callp(nullptr, 0, result, error);
	}
	ERR_FAIL_COND_V_MSG(error.error != Callable::CallError::CALL_OK, String(), vformat("The method of the line \"%s\" of the screenshot overlay cannot be called: %s. The line is left out.", p_name, Variant::get_callable_error_text(p_callable, nullptr, 0, error)));
	return result.get_type() == Variant::NIL ? String() : result.stringify();
}

// The only place that reads the values of a picture and calls the methods of the lines. With `p_only`, only the line with
// this name is asked.
ScreenshotOverlayServer::Values ScreenshotOverlayServer::_collect_values(double p_unix_time, const String &p_only) {
	Values values;
	values.engine = ScreenshotServer::make_file_name_values(p_unix_time);
	values.engine["version"] = GLOBAL_GET("application/config/version");
	values.engine["engine"] = TRUELY_VERSION_NAME " " TRUELY_VERSION_NUMBER ", Godot " GODOT_VERSION_NUMBER "-" GODOT_VERSION_STATUS;
	if (system_values.is_empty()) {
		_read_system_values();
	}
	for (const KeyValue<String, String> &E : system_values) {
		values.engine[E.key] = E.value;
	}
	values.engine["renderer"] = _get_overlay_renderer_name();
	values.engine["fps"] = String::num_int64(Math::round(Engine::get_singleton()->get_frames_per_second()));
	values.engine["physics_frame"] = String::num_uint64(Engine::get_singleton()->get_physics_frames());
	if (!p_only.is_empty() && values.engine.has(p_only)) {
		return values;
	}

	// A copy, because a method of the game can set and remove lines.
	const LocalVector<ScreenshotOverlayLine> asked_lines(lines);
	for (const ScreenshotOverlayLine &line : asked_lines) {
		if (!p_only.is_empty() && line.name != p_only) {
			continue;
		}
		if (line.value.get_type() != Variant::CALLABLE) {
			values.lines[line.name] = line.value;
			continue;
		}
		if (collecting) { // A method that asks for the lines itself would never end.
			values.lines[line.name] = String();
			continue;
		}
		bool is_gone = false;
		collecting = true;
		const String value = _call_line(line.name, line.value, is_gone);
		collecting = false;
		if (!is_gone) {
			values.lines[line.name] = value;
			continue;
		}
		const int index = _find_line(line.name);
		if (index >= 0 && lines[index].value == line.value) {
			lines.remove_at(index);
		}
	}
	return values;
}

Vector<String> ScreenshotOverlayServer::make_game_lines(const Values &p_values) {
	Vector<String> game_lines;
	for (const KeyValue<String, String> &E : p_values.lines) {
		if (!E.value.is_empty()) {
			game_lines.push_back(E.key + ": " + E.value);
		}
	}
	return game_lines;
}

Vector<String> ScreenshotOverlayServer::fill_placeholders(const String &p_text, const Values &p_values, bool p_for_scene) {
	Vector<String> filled_lines;
	if (p_text.is_empty()) {
		return filled_lines;
	}
	const auto is_separator = [](char32_t p_char) { return p_char == ' ' || p_char == ','; };

	for (const String &line : p_text.replace("\r\n", "\n").split("\n")) {
		String filled;
		bool has_empty_value = false;
		bool has_value = false; // A name that nobody knows counts, too: it has to be seen.
		int from = 0;
		while (from < line.length()) {
			const int open = line.find_char('{', from);
			const int close = open < 0 ? -1 : line.find_char('}', open + 1);
			if (close < 0) {
				filled += line.substr(from);
				break;
			}
			filled += line.substr(from, open - from);
			const String name = line.substr(open + 1, close - open - 1);
			String value;
			if (const String *engine_value = p_values.engine.getptr(name)) {
				value = *engine_value;
			} else if (p_for_scene && name == "lines") {
				value = String("\n").join(make_game_lines(p_values));
			} else if (p_for_scene && p_values.lines.has(name)) {
				value = p_values.lines[name];
			} else {
				// Not a placeholder. The next one can start behind this brace.
				has_value = has_value || (!name.is_empty() && !name.contains_char('{'));
				filled += "{";
				from = open + 1;
				continue;
			}
			from = close + 1;
			if (!value.is_empty()) {
				has_value = true;
				filled += value;
				continue;
			}
			has_empty_value = true;
			int end = filled.length();
			while (end > 0 && is_separator(filled[end - 1])) {
				end--;
			}
			filled = filled.substr(0, end);
			if (filled.is_empty()) { // The first value: the gap is behind it.
				while (from < line.length() && is_separator(line[from])) {
					from++;
				}
			}
		}
		if (has_value || !has_empty_value) {
			filled_lines.push_back(filled);
		}
	}
	return filled_lines;
}

String ScreenshotOverlayServer::get_value(const String &p_name) const {
	if (p_name.is_empty()) {
		return String();
	}
	// Asking a line can remove it, if its object is gone.
	const Values values = picture_values ? *picture_values : const_cast<ScreenshotOverlayServer *>(this)->_collect_values(OS::get_singleton()->get_unix_time(), p_name);
	const String *value = values.engine.getptr(p_name);
	if (value == nullptr) {
		value = values.lines.getptr(p_name);
	}
	return value ? *value : String();
}

String ScreenshotOverlayServer::make_overlay_text() {
	const Values values = _collect_values(OS::get_singleton()->get_unix_time());
	Vector<String> all_lines = fill_placeholders(text, values);
	all_lines.append_array(make_game_lines(values));
	return String("\n").join(all_lines);
}

// The built-in font, then the one of the project. The text server asks the system for what both do not have.
Ref<Font> ScreenshotOverlayServer::_get_font() {
	const Ref<Font> project_font = ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_fallback_font() : Ref<Font>();
	if (font.is_null()) {
		font = make_built_in_font();
		if (font.is_null()) {
			return project_font;
		}
	}
	TypedArray<Font> fallbacks;
	if (project_font.is_valid()) {
		fallbacks.push_back(project_font);
	}
	if (font->get_fallbacks() != fallbacks) {
		font->set_fallbacks(fallbacks);
	}
	return font;
}

Error ScreenshotOverlayServer::draw_overlay(const Ref<Image> &p_image) {
	return draw_overlay(p_image, OS::get_singleton()->get_unix_time());
}

Error ScreenshotOverlayServer::draw_overlay(const Ref<Image> &p_image, double p_unix_time) {
	ERR_FAIL_COND_V_MSG(p_image.is_null() || p_image->is_empty(), ERR_INVALID_PARAMETER, "The screenshot overlay needs a picture. This one is null or empty.");
	ERR_FAIL_COND_V_MSG(p_image->is_compressed(), ERR_UNAVAILABLE, "The screenshot overlay cannot be drawn on a compressed picture. Call Image.decompress() first.");
	if (MIN(p_image->get_width(), p_image->get_height()) < ScreenshotOverlayBox::MIN_IMAGE_SIDE) {
		WARN_PRINT(vformat("The picture is %d x %d pixels. The screenshot overlay needs at least %d x %d. The picture has no overlay.", p_image->get_width(), p_image->get_height(), ScreenshotOverlayBox::MIN_IMAGE_SIDE, ScreenshotOverlayBox::MIN_IMAGE_SIDE));
		return ERR_UNAVAILABLE;
	}
	const TextServerManager *text_server_manager = TextServerManager::get_singleton();
	const Ref<TextServer> text_server = text_server_manager ? text_server_manager->get_primary_interface() : Ref<TextServer>();
	ERR_FAIL_COND_V_MSG(text_server.is_null() || !text_server->has_feature(TextServer::FEATURE_SIMPLE_LAYOUT), ERR_UNAVAILABLE, "The screenshot overlay needs a text server, and this engine was built without one. The picture has no overlay.");

	const Values values = _collect_values(p_unix_time);

	_load_scene();
	if (!broken_scene_path.is_empty() && _is_first(SCENE_MESSAGE_MISSING)) {
		ERR_PRINT(vformat("The scene of the screenshot overlay is missing: \"%s\". The box of the engine is used.", broken_scene_path));
	}
	if (scene.is_valid() && picture_values != nullptr) {
		if (_is_first(SCENE_MESSAGE_NESTED)) {
			WARN_PRINT("The scene of the screenshot overlay takes a screenshot itself. That picture gets the box of the engine.");
		}
	} else if (scene.is_valid()) {
		const Ref<PackedScene> drawn_scene = scene; // A script of the scene can set another one.
		const String scene_name = drawn_scene->get_path().is_empty() ? String("the scene") : "\"" + drawn_scene->get_path() + "\"";
		const Size2i maximum_size = ScreenshotOverlayScene::get_maximum_size();
		bool is_drawn = false;
		picture_values = &values;
		Node *root = drawn_scene->can_instantiate() ? drawn_scene->instantiate() : nullptr;
		if (root == nullptr) {
			if (_is_first(SCENE_MESSAGE_BROKEN)) {
				ERR_PRINT(vformat("The screenshot overlay cannot make %s, because it is empty or broken. The box of the engine is used.", scene_name));
			}
		} else if (!ScreenshotOverlayScene::is_usable_root(root)) {
			if (_is_first(SCENE_MESSAGE_WRONG_ROOT)) {
				ERR_PRINT(vformat("The root of %s is a %s. The screenshot overlay needs a Control or a Node2D. The box of the engine is used.", scene_name, root->get_class()));
			}
		} else if (maximum_size.x <= 0 || maximum_size.y <= 0) {
			if (_is_first(SCENE_MESSAGE_NO_WINDOW)) {
				WARN_PRINT("Without a window, the scene of the screenshot overlay cannot be drawn. The box of the engine is used.");
			}
		} else if (p_image->get_width() > maximum_size.x || p_image->get_height() > maximum_size.y) {
			if (_is_first(SCENE_MESSAGE_TOO_LARGE)) {
				WARN_PRINT(vformat("The picture is %d x %d pixels. That is too large for the graphics card, so the scene of the screenshot overlay cannot be drawn. The box of the engine is used.", p_image->get_width(), p_image->get_height()));
			}
		} else {
			ScreenshotOverlayScene::fill_texts(root, values);
			is_drawn = ScreenshotOverlayScene::draw(p_image, root);
			root = nullptr; // Freed.
			if (!is_drawn && _is_first(SCENE_MESSAGE_NOT_DRAWN)) {
				WARN_PRINT("The graphics card gave no picture of the scene of the screenshot overlay. The box of the engine is used.");
			}
		}
		if (root != nullptr) {
			memdelete(root);
		}
		picture_values = nullptr;
		if (is_drawn) {
			return OK;
		}
	}

	Vector<String> all_lines = fill_placeholders(text, values);
	all_lines.append_array(make_game_lines(values));
	if (!all_lines.is_empty()) {
		ScreenshotOverlayBox::draw(p_image, all_lines, _get_font(), text_scale, layout == LAYOUT_LINE, corner);
	}
	return OK;
}

void ScreenshotOverlayServer::finish() {
	lines.clear();
	font.unref();
	scene.unref();
	scene_path = String();
	broken_scene_path = String();
}

void ScreenshotOverlayServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "value"), &ScreenshotOverlayServer::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &ScreenshotOverlayServer::is_enabled);
	ClassDB::bind_method(D_METHOD("set_text", "value"), &ScreenshotOverlayServer::set_text);
	ClassDB::bind_method(D_METHOD("get_text"), &ScreenshotOverlayServer::get_text);
	ClassDB::bind_method(D_METHOD("set_layout", "value"), &ScreenshotOverlayServer::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &ScreenshotOverlayServer::get_layout);
	ClassDB::bind_method(D_METHOD("set_corner", "value"), &ScreenshotOverlayServer::set_corner);
	ClassDB::bind_method(D_METHOD("get_corner"), &ScreenshotOverlayServer::get_corner);
	ClassDB::bind_method(D_METHOD("set_text_scale", "value"), &ScreenshotOverlayServer::set_text_scale);
	ClassDB::bind_method(D_METHOD("get_text_scale"), &ScreenshotOverlayServer::get_text_scale);
	ClassDB::bind_method(D_METHOD("set_scene", "value"), &ScreenshotOverlayServer::set_scene);
	ClassDB::bind_method(D_METHOD("get_scene"), &ScreenshotOverlayServer::get_scene);

	ClassDB::bind_method(D_METHOD("line_set", "name", "value"), &ScreenshotOverlayServer::line_set);
	ClassDB::bind_method(D_METHOD("line_remove", "name"), &ScreenshotOverlayServer::line_remove);
	ClassDB::bind_method(D_METHOD("line_remove_all"), &ScreenshotOverlayServer::line_remove_all);
	ClassDB::bind_method(D_METHOD("get_value", "name"), &ScreenshotOverlayServer::get_value);
	ClassDB::bind_method(D_METHOD("make_overlay_text"), &ScreenshotOverlayServer::make_overlay_text);
	ClassDB::bind_method(D_METHOD("draw_overlay", "image"), static_cast<Error (ScreenshotOverlayServer::*)(const Ref<Image> &)>(&ScreenshotOverlayServer::draw_overlay));

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layout", PROPERTY_HINT_ENUM, "Box,One Line"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "corner", PROPERTY_HINT_ENUM, "Top Left,Top Right,Bottom Right,Bottom Left"), "set_corner", "get_corner");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "text_scale", PROPERTY_HINT_RANGE, "0.5,4,0.05"), "set_text_scale", "get_text_scale");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_scene", "get_scene");

	// For the class reference, which cannot create an abstract class.
	ADD_PROPERTY_DEFAULT("enabled", false);
	ADD_PROPERTY_DEFAULT("text", SCREENSHOT_OVERLAY_DEFAULT_TEXT);
	ADD_PROPERTY_DEFAULT("layout", LAYOUT_BOX);
	ADD_PROPERTY_DEFAULT("corner", CORNER_BOTTOM_LEFT);
	ADD_PROPERTY_DEFAULT("text_scale", 1.0);

	BIND_ENUM_CONSTANT(LAYOUT_BOX);
	BIND_ENUM_CONSTANT(LAYOUT_LINE);
	BIND_ENUM_CONSTANT(LAYOUT_MAX);
}

ScreenshotOverlayServer::ScreenshotOverlayServer() {
	if (singleton == nullptr) { // The unit tests make more of them.
		singleton = this;
	}
	set_enabled(GLOBAL_DEF_BASIC("display/screenshots/overlay/enabled", false));
	set_text(GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, "display/screenshots/overlay/text", PROPERTY_HINT_MULTILINE_TEXT), SCREENSHOT_OVERLAY_DEFAULT_TEXT));
	set_layout(Layout(int(GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "display/screenshots/overlay/layout", PROPERTY_HINT_ENUM, "Box,One Line"), LAYOUT_BOX))));
	set_corner(Corner(int(GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "display/screenshots/overlay/corner", PROPERTY_HINT_ENUM, "Top Left,Top Right,Bottom Right,Bottom Left"), CORNER_BOTTOM_LEFT))));
	set_text_scale(GLOBAL_DEF_BASIC(PropertyInfo(Variant::FLOAT, "display/screenshots/overlay/text_scale", PROPERTY_HINT_RANGE, "0.5,4,0.05"), 1.0));
	scene_path = String(GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, "display/screenshots/overlay/scene", PROPERTY_HINT_FILE, "*.tscn,*.scn"), "")).strip_edges();
}

ScreenshotOverlayServer::~ScreenshotOverlayServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
