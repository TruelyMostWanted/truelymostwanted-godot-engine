/**************************************************************************/
/*  color_token_theme.cpp                                                 */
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

#include "color_token_theme.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/thread.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"
#include "servers/color_tokens/color_token_server.h"

// The color properties of StyleBoxFlat, StyleBoxLine and StyleBoxTexture.
static const char *const STYLE_PROPERTIES[] = { "bg_color", "border_color", "shadow_color", "color", "modulate_color" };

bool ColorTokenTheme::_parse_path(const String &p_path, Link &r_link) {
	const Vector<String> parts = p_path.split("/");
	if (parts.size() != 3 || parts[0].is_empty() || !is_valid_type_name(parts[0])) {
		return false;
	}
	r_link.type = parts[0];
	r_link.property = StringName();
	if (parts[1] == "colors") {
		r_link.item = parts[2];
		return is_valid_item_name(parts[2]);
	}
	if (parts[1] != "styles") {
		return false;
	}
	const Vector<String> style = parts[2].split(":");
	if (style.size() != 2 || !is_valid_item_name(style[0])) {
		return false;
	}
	r_link.item = style[0];
	for (const char *property : STYLE_PROPERTIES) {
		if (style[1] == property) {
			r_link.property = property;
			return true;
		}
	}
	return false;
}

Vector<StringName> ColorTokenTheme::_get_type_chain(const StringName &p_type) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	Vector<StringName> types;
	StringName type = p_type;
	while (!type.is_empty() && !types.has(type)) {
		types.push_back(type);
		StringName base = source.is_valid() ? source->get_type_variation_base(type) : StringName();
		if (base.is_empty() && default_theme.is_valid()) {
			base = default_theme->get_type_variation_base(type);
		}
		type = base;
	}
	Vector<StringName> classes;
	ThemeDB::get_singleton()->get_native_type_dependencies(types[types.size() - 1], classes);
	for (const StringName &class_name : classes) {
		if (!types.has(class_name)) {
			types.push_back(class_name);
		}
	}
	return types;
}

Ref<StyleBox> ColorTokenTheme::_find_style(const Link &p_link) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	for (const StringName &type : _get_type_chain(p_link.type)) {
		if (source.is_valid() && source->has_stylebox(p_link.item, type)) {
			return source->get_stylebox(p_link.item, type);
		}
		if (default_theme.is_valid() && default_theme->has_stylebox(p_link.item, type)) {
			return default_theme->get_stylebox(p_link.item, type);
		}
	}
	return Ref<StyleBox>();
}

bool ColorTokenTheme::_is_known_color(const Link &p_link) const {
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	for (const StringName &type : _get_type_chain(p_link.type)) {
		if (source.is_valid() && source->has_color(p_link.item, type)) {
			return true;
		}
		if (default_theme.is_valid() && default_theme->has_color(p_link.item, type)) {
			return true;
		}
	}
	return false;
}

void ColorTokenTheme::_queue_change() {
	if (change_queued) {
		return;
	}
	change_queued = true;
	callable_mp(this, &ColorTokenTheme::_update_deferred).call_deferred();
}

void ColorTokenTheme::_update_deferred() {
	if (!Thread::is_main_thread()) {
		// Loaded in a thread, which calls this when the whole file is read. The colors belong to the main thread.
		MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &ColorTokenTheme::_update_deferred));
		return;
	}
	update();
}

void ColorTokenTheme::update() {
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (!is_listening && server) {
		server->add_listener(callable_mp(this, &ColorTokenTheme::_on_colors_changed));
		is_listening = true;
	}
	const Ref<ColorTokenTheme> token_source = source;
	if (token_source.is_valid()) {
		token_source->update(); // Its signal can build this theme already.
	}
	if (change_queued) {
		_build();
	}
}

void ColorTokenTheme::_build() {
	change_queued = false;
	_block_emit_changed(); // One signal for all items.

	clear();
	set_default_base_scale(0.0);
	set_default_font(Ref<Font>());
	set_default_font_size(-1);
	color_targets.clear();
	style_targets.clear();
	merge_with(source);

	HashMap<String, Ref<StyleBox>> own_styles;
	for (const KeyValue<Variant, Variant> &kv : color_links) {
		_add_link(kv.key, kv.value, own_styles);
	}
	_set_target_colors();

	_unblock_emit_changed();
}

void ColorTokenTheme::_add_link(const String &p_path, const StringName &p_token, HashMap<String, Ref<StyleBox>> &r_own_styles) {
	Link link;
	ERR_FAIL_COND(!_parse_path(p_path, link));
	// The project theme is loaded before the default theme exists, and is built again then.
	const bool can_report = ThemeDB::get_singleton()->get_default_theme().is_valid() && !reported_links.has(p_path);

	if (link.property.is_empty()) {
		if (can_report && !_is_known_color(link)) {
			reported_links.insert(p_path);
			WARN_PRINT(vformat("ColorTokenTheme: no theme has the color item \"%s\". It is created, but may be a typo.", p_path));
		}
		color_targets.push_back({ link.type, link.item, p_token });
		return;
	}

	const String style_key = String(link.type) + "/" + String(link.item);
	Ref<StyleBox> *own_style = r_own_styles.getptr(style_key);
	const Ref<StyleBox> style = own_style ? *own_style : _find_style(link);
	if (style.is_null()) {
		if (can_report) {
			reported_links.insert(p_path);
			ERR_PRINT(vformat("ColorTokenTheme: there is no style box for the link \"%s\", neither in the source nor in the default theme.", p_path));
		}
		return;
	}
	bool has_property = false;
	style->get(link.property, &has_property);
	if (!has_property) {
		if (can_report) {
			reported_links.insert(p_path);
			ERR_PRINT(vformat("ColorTokenTheme: the style box of the link \"%s\" is a %s, which has no \"%s\".", p_path, style->get_class(), link.property));
		}
		return;
	}
	if (own_style) {
		style_targets.push_back({ style, link.property, p_token });
		return;
	}
	const Ref<StyleBox> copy = style->duplicate();
	set_stylebox(link.item, link.type, copy);
	r_own_styles.insert(style_key, copy);
	style_targets.push_back({ copy, link.property, p_token });
}

void ColorTokenTheme::_set_target_colors() {
	const ColorTokenServer *server = ColorTokenServer::get_singleton();
	if (!server) {
		return;
	}
	for (const ColorTarget &target : color_targets) {
		set_color(target.item, target.type, server->get_color(target.token));
	}
	for (const StyleTarget &target : style_targets) {
		target.style->set(target.property, server->get_color(target.token));
	}
}

void ColorTokenTheme::_on_source_changed() {
	const Ref<ColorTokenTheme> token_source = source;
	if (token_source.is_valid() && Thread::is_main_thread()) {
		// It is finished with its own change, and this one belongs to the same frame.
		change_queued = true;
		update();
		return;
	}
	_queue_change();
}

void ColorTokenTheme::_on_colors_changed() {
	if (change_queued) {
		update();
		return;
	}
	_block_emit_changed();
	_set_target_colors();
	_unblock_emit_changed();
}

void ColorTokenTheme::reset_state() {
	Theme::reset_state();
	_queue_change(); // The items are gone, also if all properties get the values they have.
}

void ColorTokenTheme::set_source(const Ref<Theme> &p_value) {
	if (source == p_value) {
		return;
	}
	for (Ref<ColorTokenTheme> theme = p_value; theme.is_valid(); theme = theme->source) {
		ERR_FAIL_COND_MSG(theme.ptr() == this, "ColorTokenTheme: the source leads back to this theme. The old source stays.");
	}
	const Callable callback = callable_mp(this, &ColorTokenTheme::_on_source_changed);
	if (source.is_valid()) {
		source->disconnect_changed(callback);
	}
	source = p_value;
	if (source.is_valid()) {
		source->connect_changed(callback);
	}
	reported_links.clear();
	_queue_change();
}

void ColorTokenTheme::set_color_links(const TypedDictionary<String, StringName> &p_value) {
	TypedDictionary<String, StringName> links;
	for (const KeyValue<Variant, Variant> &kv : p_value) {
		Link link;
		ERR_CONTINUE_MSG(!_parse_path(kv.key, link), vformat("ColorTokenTheme: \"%s\" is no path of a color, such as \"Label/colors/font_color\" or \"Button/styles/normal:bg_color\". The link is left out.", kv.key));
		links.set(kv.key, kv.value);
	}
	color_links = links;
	color_links.make_read_only();
	reported_links.clear();
	_queue_change();
}

void ColorTokenTheme::set_built_in_links(bool p_value) {
	if (built_in_links == p_value) {
		return;
	}
	built_in_links = p_value;
	_queue_change();
}

void ColorTokenTheme::set_color_link(const String &p_path, const StringName &p_token) {
	Link link;
	ERR_FAIL_COND_MSG(!_parse_path(p_path, link), vformat("ColorTokenTheme: \"%s\" is no path of a color, such as \"Label/colors/font_color\" or \"Button/styles/normal:bg_color\".", p_path));
	TypedDictionary<String, StringName> links = color_links.duplicate();
	links.set(p_path, p_token);
	color_links = links;
	color_links.make_read_only();
	reported_links.erase(p_path);
	_queue_change();
}

void ColorTokenTheme::clear_color_link(const String &p_path) {
	if (!color_links.has(p_path)) {
		return;
	}
	TypedDictionary<String, StringName> links = color_links.duplicate();
	links.erase(p_path);
	color_links = links;
	color_links.make_read_only();
	reported_links.erase(p_path);
	_queue_change();
}

StringName ColorTokenTheme::get_color_link(const String &p_path) const {
	const Variant *token = color_links.getptr(p_path);
	return token ? StringName(*token) : StringName();
}

void ColorTokenTheme::_get_property_list(List<PropertyInfo> *p_list) const {
	// The list has the items of Theme already. They are built from the links and never saved.
	List<PropertyInfo>::Element *E = p_list->front();
	while (E) {
		List<PropertyInfo>::Element *next = E->next();
		const PropertyInfo &info = E->get();
		const bool is_item = info.name.get_slice_count("/") > 1;
		const bool is_type_group = info.usage == PROPERTY_USAGE_GROUP && info.hint_string.ends_with("/");
		if (is_item || is_type_group) {
			p_list->erase(E);
		}
		E = next;
	}
}

void ColorTokenTheme::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "default_base_scale" || p_property.name == "default_font" || p_property.name == "default_font_size") {
		p_property.usage = PROPERTY_USAGE_NONE; // They come from the source.
	}
}

void ColorTokenTheme::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "value"), &ColorTokenTheme::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &ColorTokenTheme::get_source);
	ClassDB::bind_method(D_METHOD("set_color_links", "value"), &ColorTokenTheme::set_color_links);
	ClassDB::bind_method(D_METHOD("get_color_links"), &ColorTokenTheme::get_color_links);
	ClassDB::bind_method(D_METHOD("set_built_in_links", "value"), &ColorTokenTheme::set_built_in_links);
	ClassDB::bind_method(D_METHOD("is_built_in_links"), &ColorTokenTheme::is_built_in_links);

	ClassDB::bind_method(D_METHOD("set_color_link", "path", "token"), &ColorTokenTheme::set_color_link);
	ClassDB::bind_method(D_METHOD("clear_color_link", "path"), &ColorTokenTheme::clear_color_link);
	ClassDB::bind_method(D_METHOD("get_color_link", "path"), &ColorTokenTheme::get_color_link);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source", PROPERTY_HINT_RESOURCE_TYPE, Theme::get_class_static()), "set_source", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "built_in_links"), "set_built_in_links", "is_built_in_links");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "color_links", PROPERTY_HINT_DICTIONARY_TYPE, "String;StringName"), "set_color_links", "get_color_links");
}

ColorTokenTheme::ColorTokenTheme() {
	color_links.make_read_only();
	_queue_change();
}

ColorTokenTheme::~ColorTokenTheme() {
	if (is_listening && ColorTokenServer::get_singleton() && Thread::is_main_thread()) {
		ColorTokenServer::get_singleton()->remove_listener(callable_mp(this, &ColorTokenTheme::_on_colors_changed));
	}
}
