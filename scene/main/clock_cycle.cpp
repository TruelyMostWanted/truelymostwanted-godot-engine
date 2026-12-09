/**************************************************************************/
/*  clock_cycle.cpp                                                       */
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

#include "clock_cycle.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/animation/animation_player.h"
#include "scene/main/time_server.h"

AnimationPlayer *ClockCycle::_get_player() const {
	if (!is_inside_tree() || animation_player.is_empty()) {
		return nullptr;
	}
	return Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
}

void ClockCycle::_seek(double p_progress) {
	AnimationPlayer *player = _get_player();
	if (!player || !player->has_animation(animation)) {
		return;
	}
	const double length = player->get_animation(animation)->get_length();
	if (player->get_assigned_animation() != animation) {
		player->set_assigned_animation(animation);
	}
	player->seek(p_progress * length, true);
	seeked = p_progress;
}

void ClockCycle::_update() {
	const TimeServer *server = TimeServer::get_singleton();
	if (!server || !server->has_clock(clock)) {
		return;
	}
	progress = server->clock_get_progress(clock, period);
	if (progress != seeked) {
		_seek(progress);
	}
}

void ClockCycle::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "clock") {
		p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
		p_property.hint_string = TimeServer::get_clock_suggestions();
	} else if (p_property.name == "animation") {
		const AnimationPlayer *player = _get_player();
		if (player) {
			LocalVector<StringName> names;
			player->get_animation_list(&names);
			String list;
			for (const StringName &name : names) {
				list += (list.is_empty() ? "" : ",") + String(name);
			}
			p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
			p_property.hint_string = list;
		}
	} else if (p_property.name == "preview_progress") {
		// Only the editor moves the animation by hand; the value is never stored in the scene.
		p_property.usage = Engine::get_singleton()->is_editor_hint() ? PROPERTY_USAGE_EDITOR : PROPERTY_USAGE_NONE;
	}
}

void ClockCycle::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			seeked = -1.0;
			set_process(!Engine::get_singleton()->is_editor_hint());
			if (!Engine::get_singleton()->is_editor_hint()) {
				_update();
			}
		} break;
		case NOTIFICATION_PROCESS: {
			_update();
		} break;
	}
}

void ClockCycle::set_clock(const StringName &p_clock) {
	clock = p_clock;
	seeked = -1.0;
}

void ClockCycle::set_period(Clock::ClockUnit p_period) {
	ERR_FAIL_INDEX(p_period, Clock::CLOCK_UNIT_MAX);
	period = p_period;
	seeked = -1.0;
}

void ClockCycle::set_animation_player(const NodePath &p_path) {
	animation_player = p_path;
	seeked = -1.0;
	notify_property_list_changed();
}

void ClockCycle::set_animation(const StringName &p_animation) {
	animation = p_animation;
	seeked = -1.0;
}

void ClockCycle::set_preview_progress(double p_progress) {
	preview_progress = CLAMP(p_progress, 0.0, 1.0);
	if (Engine::get_singleton()->is_editor_hint()) {
		_seek(preview_progress);
	}
}

void ClockCycle::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_progress"), &ClockCycle::get_progress);
	ClassDB::bind_method(D_METHOD("set_clock", "clock"), &ClockCycle::set_clock);
	ClassDB::bind_method(D_METHOD("get_clock"), &ClockCycle::get_clock);
	ClassDB::bind_method(D_METHOD("set_period", "period"), &ClockCycle::set_period);
	ClassDB::bind_method(D_METHOD("get_period"), &ClockCycle::get_period);
	ClassDB::bind_method(D_METHOD("set_animation_player", "path"), &ClockCycle::set_animation_player);
	ClassDB::bind_method(D_METHOD("get_animation_player"), &ClockCycle::get_animation_player);
	ClassDB::bind_method(D_METHOD("set_animation", "animation"), &ClockCycle::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &ClockCycle::get_animation);
	ClassDB::bind_method(D_METHOD("set_preview_progress", "progress"), &ClockCycle::set_preview_progress);
	ClassDB::bind_method(D_METHOD("get_preview_progress"), &ClockCycle::get_preview_progress);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "clock", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_clock", "get_clock");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "period", PROPERTY_HINT_ENUM, "Second,Minute,Hour,Day,Month,Year"), "set_period", "get_period");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "animation_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_animation_player", "get_animation_player");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation", PROPERTY_HINT_ENUM_SUGGESTION, ""), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "preview_progress", PROPERTY_HINT_RANGE, "0,1,0.001", PROPERTY_USAGE_EDITOR), "set_preview_progress", "get_preview_progress");
}
