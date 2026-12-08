/**************************************************************************/
/*  achievement.cpp                                                       */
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

#include "achievement.h"

#include "core/object/class_db.h"

void Achievement::set_id(const StringName &p_id) {
	id = p_id;
	emit_changed();
}

void Achievement::set_display_name(const String &p_display_name) {
	display_name = p_display_name;
	emit_changed();
}

void Achievement::set_description(const String &p_description) {
	description = p_description;
	emit_changed();
}

void Achievement::set_icon(const Ref<Texture2D> &p_icon) {
	icon = p_icon;
	emit_changed();
}

void Achievement::set_icon_locked(const Ref<Texture2D> &p_icon_locked) {
	icon_locked = p_icon_locked;
	emit_changed();
}

void Achievement::set_hidden(bool p_hidden) {
	hidden = p_hidden;
	emit_changed();
}

void Achievement::set_hidden_text(const String &p_hidden_text) {
	hidden_text = p_hidden_text;
	emit_changed();
}

void Achievement::set_category(const String &p_category) {
	category = p_category;
	emit_changed();
}

void Achievement::set_order(int p_order) {
	order = p_order;
	emit_changed();
}

void Achievement::set_conditions(const TypedArray<AchievementCondition> &p_conditions) {
	conditions = p_conditions;
	emit_changed();
}

void Achievement::set_match_mode(Match p_match_mode) {
	ERR_FAIL_INDEX(int(p_match_mode), 2);
	match_mode = p_match_mode;
	emit_changed();
}

void Achievement::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_id", "id"), &Achievement::set_id);
	ClassDB::bind_method(D_METHOD("get_id"), &Achievement::get_id);
	ClassDB::bind_method(D_METHOD("set_display_name", "display_name"), &Achievement::set_display_name);
	ClassDB::bind_method(D_METHOD("get_display_name"), &Achievement::get_display_name);
	ClassDB::bind_method(D_METHOD("set_description", "description"), &Achievement::set_description);
	ClassDB::bind_method(D_METHOD("get_description"), &Achievement::get_description);
	ClassDB::bind_method(D_METHOD("set_icon", "icon"), &Achievement::set_icon);
	ClassDB::bind_method(D_METHOD("get_icon"), &Achievement::get_icon);
	ClassDB::bind_method(D_METHOD("set_icon_locked", "icon_locked"), &Achievement::set_icon_locked);
	ClassDB::bind_method(D_METHOD("get_icon_locked"), &Achievement::get_icon_locked);
	ClassDB::bind_method(D_METHOD("set_hidden", "hidden"), &Achievement::set_hidden);
	ClassDB::bind_method(D_METHOD("is_hidden"), &Achievement::is_hidden);
	ClassDB::bind_method(D_METHOD("set_hidden_text", "hidden_text"), &Achievement::set_hidden_text);
	ClassDB::bind_method(D_METHOD("get_hidden_text"), &Achievement::get_hidden_text);
	ClassDB::bind_method(D_METHOD("set_category", "category"), &Achievement::set_category);
	ClassDB::bind_method(D_METHOD("get_category"), &Achievement::get_category);
	ClassDB::bind_method(D_METHOD("set_order", "order"), &Achievement::set_order);
	ClassDB::bind_method(D_METHOD("get_order"), &Achievement::get_order);
	ClassDB::bind_method(D_METHOD("set_conditions", "conditions"), &Achievement::set_conditions);
	ClassDB::bind_method(D_METHOD("get_conditions"), &Achievement::get_conditions);
	ClassDB::bind_method(D_METHOD("set_match_mode", "match_mode"), &Achievement::set_match_mode);
	ClassDB::bind_method(D_METHOD("get_match_mode"), &Achievement::get_match_mode);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "description", PROPERTY_HINT_MULTILINE_TEXT), "set_description", "get_description");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "icon", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_icon", "get_icon");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "icon_locked", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_icon_locked", "get_icon_locked");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hidden"), "set_hidden", "is_hidden");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "hidden_text"), "set_hidden_text", "get_hidden_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "category"), "set_category", "get_category");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "order"), "set_order", "get_order");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "conditions", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("AchievementCondition")), "set_conditions", "get_conditions");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "match_mode", PROPERTY_HINT_ENUM, "All,Any"), "set_match_mode", "get_match_mode");

	BIND_ENUM_CONSTANT(MATCH_ALL);
	BIND_ENUM_CONSTANT(MATCH_ANY);
}
