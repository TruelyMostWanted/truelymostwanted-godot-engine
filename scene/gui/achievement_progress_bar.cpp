/**************************************************************************/
/*  achievement_progress_bar.cpp                                          */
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

#include "achievement_progress_bar.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/achievements_server.h"

void AchievementProgressBar::_update() {
	AchievementsServer *server = AchievementsServer::get_singleton();
	double max = 1.0;
	double current = 0.0;
	if (server && server->has_achievement(achievement)) {
		const int count = server->get_achievement(achievement)->get_conditions().size();
		if (condition_index < 0) {
			if (count > 0) {
				max = count;
				current = Math::round(server->get_progress(achievement) * count);
			} else {
				current = server->is_unlocked(achievement) ? 1.0 : 0.0;
			}
		} else if (condition_index < count) {
			const PackedFloat64Array progress = server->get_condition_progress(achievement, condition_index);
			if (progress[1] > 0.0) {
				max = progress[1];
				current = progress[0];
			} else {
				// A goal of 0 or below (such as "deaths == 0") has no scale: full when met.
				current = progress[0] == progress[1] ? 1.0 : 0.0;
			}
		}
	}
	set_min(0.0);
	set_max(max);
	set_value(current);
}

void AchievementProgressBar::_achievement_changed(const StringName &p_id) {
	if (p_id == achievement) {
		_update();
	}
}

void AchievementProgressBar::_connect_server(bool p_connect) {
	AchievementsServer *server = AchievementsServer::get_singleton();
	if (!server) {
		return;
	}
	const Callable changed = callable_mp(this, &AchievementProgressBar::_achievement_changed);
	const Callable update = callable_mp(this, &AchievementProgressBar::_update);
	if (p_connect) {
		server->connect(SNAME("achievement_progress_changed"), changed);
		server->connect(SNAME("achievement_reset"), changed);
		server->connect(SNAME("achievement_unlocked"), changed.unbind(1));
		server->connect(SNAME("achievements_loaded"), update.unbind(1));
		server->connect(SNAME("achievements_unloaded"), update.unbind(1));
		server->connect(SNAME("loaded"), update);
	} else {
		server->disconnect(SNAME("achievement_progress_changed"), changed);
		server->disconnect(SNAME("achievement_reset"), changed);
		server->disconnect(SNAME("achievement_unlocked"), changed.unbind(1));
		server->disconnect(SNAME("achievements_loaded"), update.unbind(1));
		server->disconnect(SNAME("achievements_unloaded"), update.unbind(1));
		server->disconnect(SNAME("loaded"), update);
	}
}

void AchievementProgressBar::_validate_property(PropertyInfo &p_property) const {
	// The range comes from the achievement: neither edited nor stored in the scene.
	if (p_property.name == "min_value" || p_property.name == "max_value" || p_property.name == "value") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void AchievementProgressBar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_connect_server(true);
			_update();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_connect_server(false);
		} break;
	}
}

void AchievementProgressBar::set_achievement(const StringName &p_achievement) {
	achievement = p_achievement;
	if (is_inside_tree()) {
		_update();
	}
}

void AchievementProgressBar::set_condition_index(int p_index) {
	condition_index = MAX(-1, p_index);
	if (is_inside_tree()) {
		_update();
	}
}

void AchievementProgressBar::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_achievement", "achievement"), &AchievementProgressBar::set_achievement);
	ClassDB::bind_method(D_METHOD("get_achievement"), &AchievementProgressBar::get_achievement);
	ClassDB::bind_method(D_METHOD("set_condition_index", "index"), &AchievementProgressBar::set_condition_index);
	ClassDB::bind_method(D_METHOD("get_condition_index"), &AchievementProgressBar::get_condition_index);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "achievement"), "set_achievement", "get_achievement");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "condition_index", PROPERTY_HINT_RANGE, "-1,64,1,or_greater"), "set_condition_index", "get_condition_index");
}
