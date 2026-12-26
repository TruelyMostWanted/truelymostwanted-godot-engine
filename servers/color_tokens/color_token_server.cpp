/**************************************************************************/
/*  color_token_server.cpp                                                */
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

#include "color_token_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"
#include "servers/settings/accessibility_settings_server.h"

ColorTokenServer *ColorTokenServer::singleton = nullptr;

ColorTokens::Appearance ColorTokenServer::_find_appearance() const {
	if (preview >= 0) {
		return ColorTokens::Appearance(preview);
	}
	const AccessibilitySettingsServer *accessibility = AccessibilitySettingsServer::get_singleton();
	const Ref<AccessibilityColorScheme> scheme = accessibility ? accessibility->get_active_color_scheme() : Ref<AccessibilityColorScheme>();
	if (scheme.is_valid()) {
		bool is_scheme_dark = accessibility->get_applied_color_scheme() == AccessibilitySettingsServer::COLOR_SCHEME_HIGH_CONTRAST_DARK;
		if (accessibility->get_applied_color_scheme() == AccessibilitySettingsServer::COLOR_SCHEME_CUSTOM) {
			is_scheme_dark = scheme->get_surface_color().get_luminance() < scheme->get_text_color().get_luminance();
		}
		return is_scheme_dark ? ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK : ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT;
	}

	Mode wanted = mode;
	if (wanted == MODE_SYSTEM) {
		const DisplayServer *display_server = DisplayServer::get_singleton();
		if (display_server && display_server->has_dark_mode_preference()) {
			wanted = display_server->is_dark_mode() ? MODE_DARK : MODE_LIGHT;
		} else {
			wanted = Mode(int(GLOBAL_GET(SETTING_DEFAULT_MODE)));
		}
	}
	return wanted == MODE_LIGHT ? ColorTokens::APPEARANCE_LIGHT : ColorTokens::APPEARANCE_DARK;
}

bool ColorTokenServer::_has_same_colors(const HashMap<StringName, Color> &p_a, const HashMap<StringName, Color> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (const KeyValue<StringName, Color> &kv : p_a) {
		const Color *other = p_b.getptr(kv.key);
		if (!other || *other != kv.value) {
			return false;
		}
	}
	return true;
}

void ColorTokenServer::update_colors() {
	appearance = _find_appearance();

	const Ref<ColorTokens> common = ColorTokens::create_default();
	const Ref<ColorTokens> source = tokens.is_valid() ? tokens : common;
	HashMap<StringName, Color> colors;
	for (const String &token : source->get_token_names()) {
		const StringName token_name = token;
		// An own name with colors for high contrast only has no color in the other looks.
		if (common->has_token(token_name) || source->has_color(token_name, appearance) || source->has_color(token_name, ColorTokens::APPEARANCE_LIGHT) || source->has_color(token_name, ColorTokens::APPEARANCE_DARK)) {
			colors.insert(token_name, source->get_color(token_name, appearance));
		}
	}
	for (const String &token : common->get_token_names()) {
		const StringName token_name = token;
		if (!colors.has(token_name)) {
			colors.insert(token_name, source->get_color(token_name, appearance));
		}
	}

	AccessibilitySettingsServer *accessibility = AccessibilitySettingsServer::get_singleton();
	if (preview < 0 && accessibility && accessibility->get_applied_color_scheme() == AccessibilitySettingsServer::COLOR_SCHEME_CUSTOM && accessibility->get_active_color_scheme().is_valid()) {
		// The scheme of the player wins over the project, for all names that have a color in it.
		const Ref<AccessibilityColorScheme> scheme = accessibility->get_active_color_scheme();
		for (KeyValue<StringName, Color> &kv : colors) {
			const StringName role = ColorTokens::get_scheme_role(kv.key);
			if (!role.is_empty()) {
				kv.value = scheme->get_role_color(role);
			}
		}
	}

	if (!change_queued && !_has_same_colors(colors, current_colors)) {
		previous_colors = current_colors;
		change_queued = true;
	}
	current_colors = colors;
	shader_parameters_queued = true; // Also without a new color: `tokens` can come or go.
	if (accessibility && singleton == this) {
		accessibility->update_project_colors(); // Last: its signal reaches the game, which reads the new colors.
	}
}

void ColorTokenServer::_load_project_tokens() {
	const String path = GLOBAL_GET(SETTING_TOKENS);
	if (path.is_empty()) {
		return;
	}
	Ref<ColorTokens> project_tokens;
	if (ResourceLoader::exists(path)) { // Loading a missing file would print more errors.
		project_tokens = ResourceLoader::load(path);
	}
	ERR_FAIL_COND_MSG(project_tokens.is_null(), vformat("ColorTokenServer: cannot load \"%s\". The default colors are used.", path));
	set_tokens(project_tokens);
}

void ColorTokenServer::update_shader_parameters() {
	shader_parameters_queued = false;
	RenderingServer *rendering_server = RenderingServer::get_singleton();
	const DisplayServer *display_server = DisplayServer::get_singleton();
	if (!rendering_server || !display_server) {
		return;
	}
	// A headless editor needs them: it compiles the shaders, and an export would lose the values of their materials.
	if (display_server->get_name() == "headless" && !Engine::get_singleton()->is_editor_hint()) {
		return;
	}

	HashMap<StringName, Color> parameters;
	if (tokens.is_valid()) {
		for (const KeyValue<StringName, Color> &kv : current_colors) {
			const String parameter = "token_" + String(kv.key);
			// Only the editor may ask the rendering server for its parameters.
			if (!ProjectSettings::get_singleton()->has_setting("shader_globals/" + parameter)) {
				parameters.insert(parameter, kv.value);
			} else if (!shader_conflicts.has(parameter)) {
				shader_conflicts.insert(parameter);
				ERR_PRINT(vformat("ColorTokenServer: the project has its own global shader parameter \"%s\". The color of the token is not used for it.", parameter));
			}
		}
	}

	for (const KeyValue<StringName, Color> &kv : shader_parameters) {
		if (!parameters.has(kv.key)) {
			// Its place in the buffer keeps the value, and a shader without its parameter reads the first place.
			rendering_server->global_shader_parameter_set(kv.key, Color(0, 0, 0, 1));
			rendering_server->global_shader_parameter_remove(kv.key);
		}
	}
	for (const KeyValue<StringName, Color> &kv : parameters) {
		const Color *before = shader_parameters.getptr(kv.key);
		if (!before) {
			rendering_server->global_shader_parameter_add(kv.key, RSE::GLOBAL_VAR_TYPE_COLOR, kv.value);
		} else if (*before != kv.value) {
			rendering_server->global_shader_parameter_set(kv.key, kv.value);
		}
	}
	shader_parameters = parameters;
}

void ColorTokenServer::set_mode(Mode p_value) {
	ERR_FAIL_INDEX(p_value, MODE_MAX);
	if (mode == p_value) {
		return;
	}
	mode = p_value;
	update_colors();
}

void ColorTokenServer::set_preview(int p_appearance) {
	ERR_FAIL_COND(p_appearance < -1 || p_appearance >= ColorTokens::APPEARANCE_MAX);
	if (preview == p_appearance) {
		return;
	}
	preview = p_appearance;
	update_colors();
}

void ColorTokenServer::set_tokens(const Ref<ColorTokens> &p_value) {
	if (tokens == p_value) {
		return;
	}
	const Callable update = callable_mp(this, &ColorTokenServer::update_colors);
	if (tokens.is_valid()) {
		tokens->disconnect_changed(update);
	}
	tokens = p_value;
	if (tokens.is_valid()) {
		tokens->connect_changed(update);
	}
	update_colors();
}

Color ColorTokenServer::get_color(const StringName &p_token, const Color &p_default) const {
	const Color *color = current_colors.getptr(p_token);
	if (color) {
		return *color;
	}
	// Who passes an own default expects that the name can be missing.
	if (p_default == Color(1, 0, 1, 1) && !unknown_names.has(p_token)) {
		unknown_names.insert(p_token);
		WARN_PRINT(vformat("ColorTokenServer: no token \"%s\". The default color is used.", p_token));
	}
	return p_default;
}

PackedStringArray ColorTokenServer::get_token_names() const {
	PackedStringArray result;
	result.reserve(current_colors.size());
	for (const KeyValue<StringName, Color> &kv : current_colors) {
		result.push_back(kv.key);
	}
	return result;
}

bool ColorTokenServer::is_dark() const {
	return appearance == ColorTokens::APPEARANCE_DARK || appearance == ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK;
}

void ColorTokenServer::add_listener(const Callable &p_callback) {
	ERR_FAIL_COND(!p_callback.is_valid());
	ERR_FAIL_COND_MSG(listeners.has(p_callback), "The listener was added already.");
	listeners.push_back(p_callback);
}

void ColorTokenServer::remove_listener(const Callable &p_callback) {
	const int64_t index = listeners.find(p_callback);
	ERR_FAIL_COND_MSG(index < 0, "There is no such listener.");
	listeners.remove_at(uint32_t(index)); // Keeps the order.
}

void ColorTokenServer::start() {
	set_mode(Mode(int(GLOBAL_GET(SETTING_DEFAULT_MODE))));
	_load_project_tokens();

	DisplayServer *display_server = DisplayServer::get_singleton();
	if (display_server) {
		window_focused = display_server->window_is_focused();
		// There is only one callback and the editor needs it: there the focus has to do.
		// Linux without a desktop portal prints an error if it is set without support.
		if (!Engine::get_singleton()->is_editor_hint() && display_server->is_dark_mode_supported()) {
			display_server->set_system_theme_change_callback(callable_mp(this, &ColorTokenServer::update_colors));
		}
	}
	update_colors();
	update_shader_parameters(); // The shaders of the first scene compile before the first flush().
}

bool ColorTokenServer::flush() {
	const DisplayServer *display_server = DisplayServer::get_singleton();
	if (display_server) {
		const bool focused = display_server->window_is_focused();
		if (focused && !window_focused) {
			update_colors();
		}
		window_focused = focused;
	}

	if (shader_parameters_queued) {
		update_shader_parameters();
	}
	if (!change_queued) {
		return false;
	}
	change_queued = false;
	const bool is_same = _has_same_colors(current_colors, previous_colors);
	previous_colors.clear();
	flush_count++;

	// Also if the colors changed and changed back: a theme that was built in between has the others.
	// A listener that was freed in a thread could not remove itself.
	for (uint32_t i = listeners.size(); i > 0; i--) {
		if (!listeners[i - 1].is_valid()) {
			listeners.remove_at(i - 1);
		}
	}
	const LocalVector<Callable> callbacks(listeners); // A listener may remove itself.
	for (const Callable &callback : callbacks) {
		if (callback.is_valid()) {
			callback.call();
		}
	}
	if (is_same) {
		return false;
	}
	emit_signal(SNAME("tokens_changed"));
	return true;
}

void ColorTokenServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &ColorTokenServer::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &ColorTokenServer::get_mode);
	ClassDB::bind_method(D_METHOD("set_tokens", "value"), &ColorTokenServer::set_tokens);
	ClassDB::bind_method(D_METHOD("get_tokens"), &ColorTokenServer::get_tokens);
	ClassDB::bind_method(D_METHOD("get_appearance"), &ColorTokenServer::get_appearance);
	ClassDB::bind_method(D_METHOD("get_color", "token", "default"), &ColorTokenServer::get_color, DEFVAL(Color(1, 0, 1, 1)));
	ClassDB::bind_method(D_METHOD("get_token_names"), &ColorTokenServer::get_token_names);
	ClassDB::bind_method(D_METHOD("is_dark"), &ColorTokenServer::is_dark);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "System,Light,Dark"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tokens", PROPERTY_HINT_RESOURCE_TYPE, "ColorTokens"), "set_tokens", "get_tokens");

	ADD_SIGNAL(MethodInfo("tokens_changed"));

	BIND_ENUM_CONSTANT(MODE_SYSTEM);
	BIND_ENUM_CONSTANT(MODE_LIGHT);
	BIND_ENUM_CONSTANT(MODE_DARK);
	BIND_ENUM_CONSTANT(MODE_MAX);
}

ColorTokenServer::ColorTokenServer() {
	if (!singleton) {
		singleton = this;
	}
	// Not PROPERTY_HINT_FILE: that stores a UID, and the error for a missing file could not name the file.
	GLOBAL_DEF(PropertyInfo(Variant::STRING, SETTING_TOKENS, PROPERTY_HINT_FILE_PATH, "*.tres,*.res"), "");
	GLOBAL_DEF(PropertyInfo(Variant::INT, SETTING_DEFAULT_MODE, PROPERTY_HINT_ENUM, "System,Light,Dark"), MODE_SYSTEM);
	update_colors();
	change_queued = false; // Nobody knows older colors.
	previous_colors.clear();
}

ColorTokenServer::~ColorTokenServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
