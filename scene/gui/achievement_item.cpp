/**************************************************************************/
/*  achievement_item.cpp                                                  */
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

#include "achievement_item.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "scene/gui/achievement_progress_bar.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/achievements_server.h"
#include "scene/theme/theme_db.h"

void AchievementItem::_update() {
	AchievementsServer *server = AchievementsServer::get_singleton();
	const Ref<Achievement> definition = server ? server->get_achievement(achievement) : Ref<Achievement>();
	if (definition.is_null()) {
		icon_rect->set_texture(Ref<Texture2D>());
		name_label->set_text(String(achievement));
		description_label->hide();
		progress_bar->hide();
		date_label->hide();
		return;
	}
	const bool unlocked = server->is_unlocked(achievement);
	const bool secret = definition->is_hidden() && !unlocked;

	Ref<Texture2D> icon = definition->get_icon();
	Color icon_modulate(1, 1, 1);
	if (!unlocked) {
		if (definition->get_icon_locked().is_valid()) {
			icon = definition->get_icon_locked();
		} else {
			icon_modulate = theme_cache.icon_locked_modulate;
		}
	}
	icon_rect->set_texture(icon);
	icon_rect->set_self_modulate(icon_modulate);

	const String display_name = definition->get_display_name().is_empty() ? String(achievement) : definition->get_display_name();
	name_label->set_text(secret ? atr(definition->get_hidden_text()) : atr(display_name));
	description_label->set_text(secret ? String() : atr(definition->get_description()));
	description_label->set_visible(!description_label->get_text().is_empty());

	progress_bar->set_visible(!unlocked && !secret && !definition->get_conditions().is_empty());

	date_label->set_visible(unlocked);
	if (unlocked) {
		const Dictionary zone = Time::get_singleton()->get_time_zone_from_system();
		const int64_t local_time = server->get_unlock_time(achievement) + int64_t(zone.get("bias", 0)) * 60;
		date_label->set_text(vformat(atr(TTRC("Unlocked %s")), Time::get_singleton()->get_date_string_from_unix_time(local_time)));
	}
}

void AchievementItem::_achievement_changed(const StringName &p_id) {
	if (p_id == achievement) {
		_update();
	}
}

void AchievementItem::_connect_server(bool p_connect) {
	AchievementsServer *server = AchievementsServer::get_singleton();
	if (!server) {
		return;
	}
	const Callable changed = callable_mp(this, &AchievementItem::_achievement_changed);
	const Callable update = callable_mp(this, &AchievementItem::_update);
	if (p_connect) {
		server->connect(SNAME("achievement_unlocked"), changed.unbind(1));
		server->connect(SNAME("achievement_reset"), changed);
		server->connect(SNAME("achievements_loaded"), update.unbind(1));
		server->connect(SNAME("achievements_unloaded"), update.unbind(1));
		server->connect(SNAME("loaded"), update);
	} else {
		server->disconnect(SNAME("achievement_unlocked"), changed.unbind(1));
		server->disconnect(SNAME("achievement_reset"), changed);
		server->disconnect(SNAME("achievements_loaded"), update.unbind(1));
		server->disconnect(SNAME("achievements_unloaded"), update.unbind(1));
		server->disconnect(SNAME("loaded"), update);
	}
}

void AchievementItem::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_connect_server(true);
			_update();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_connect_server(false);
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			icon_rect->set_custom_minimum_size(Size2(theme_cache.icon_size, theme_cache.icon_size));
			row->add_theme_constant_override(SNAME("separation"), theme_cache.separation);
			description_label->add_theme_color_override(SceneStringName(font_color), theme_cache.description_color);
			date_label->add_theme_color_override(SceneStringName(font_color), theme_cache.description_color);
			if (is_inside_tree()) {
				_update();
			}
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			if (is_inside_tree()) {
				_update();
			}
		} break;
	}
}

void AchievementItem::set_achievement(const StringName &p_achievement) {
	achievement = p_achievement;
	progress_bar->set_achievement(p_achievement);
	if (is_inside_tree()) {
		_update();
	}
}

void AchievementItem::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_achievement", "achievement"), &AchievementItem::set_achievement);
	ClassDB::bind_method(D_METHOD("get_achievement"), &AchievementItem::get_achievement);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "achievement"), "set_achievement", "get_achievement");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, AchievementItem, icon_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, AchievementItem, separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AchievementItem, icon_locked_modulate);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AchievementItem, description_color);
}

AchievementItem::AchievementItem() {
	row = memnew(HBoxContainer);
	add_child(row, false, INTERNAL_MODE_FRONT);

	icon_rect = memnew(TextureRect);
	icon_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	icon_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	icon_rect->set_v_size_flags(SIZE_SHRINK_CENTER);
	row->add_child(icon_rect);

	VBoxContainer *column = memnew(VBoxContainer);
	column->set_h_size_flags(SIZE_EXPAND_FILL);
	column->set_v_size_flags(SIZE_SHRINK_CENTER);
	column->add_theme_constant_override(SNAME("separation"), 0);
	row->add_child(column);

	name_label = memnew(Label);
	name_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Translated with atr() in _update().
	column->add_child(name_label);

	description_label = memnew(Label);
	description_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	description_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	column->add_child(description_label);

	progress_bar = memnew(AchievementProgressBar);
	column->add_child(progress_bar);

	date_label = memnew(Label);
	date_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	column->add_child(date_label);
}
